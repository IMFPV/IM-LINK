#include "diretta.h"
#include <windows.h>
#include <objbase.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "codifica.h"
#include "tempo.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
}

namespace {

std::wstring largo(const std::string &u) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, u.c_str(), -1, nullptr, 0);
    std::wstring w(size_t(std::max(n, 1)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, u.c_str(), -1, w.data(), n);
    w.resize(size_t(std::max(n - 1, 0)));
    return w;
}

std::string errore(int e) {
    if (e == AVERROR(ECONNREFUSED)) return "the server refused the connection";
    if (e == AVERROR(ETIMEDOUT)) return "no answer from the server";
    char t[128];
    av_strerror(e, t, sizeof t);
    return std::strncmp(t, "Error number", 12) == 0 ? "error " + std::to_string(e) : std::string(t);
}

/// SPS e PPS (con i codici d'inizio) dal primo fotogramma chiave, se il codificatore non li dà a parte.
std::vector<uint8_t> intestazioneDa(const AVPacket *p) {
    std::vector<uint8_t> o;
    const uint8_t *d = p->data, *f = p->data + p->size;
    auto inizio = [&](const uint8_t *x) { return x + 3 <= f && x[0] == 0 && x[1] == 0 && (x[2] == 1 || (x + 4 <= f && x[2] == 0 && x[3] == 1)); };
    const uint8_t *x = d;
    while (x < f) {
        while (x < f && !inizio(x)) x++;
        if (x >= f) break;
        const uint8_t *nal = x + (x[2] == 1 ? 3 : 4), *y = nal;
        while (y < f && !inizio(y)) y++;
        const int tipo = nal < f ? (nal[0] & 0x1f) : 0;
        if (tipo == 7 || tipo == 8) { const uint8_t sc[4] = { 0, 0, 0, 1 }; o.insert(o.end(), sc, sc + 4); o.insert(o.end(), nal, y); }
        x = y;
    }
    return o;
}

/// Spedizione su un thread a parte: la rete può bloccare, la compressione no.
class Invio {
public:
    std::atomic<bool> collegato{ false }, pronto{ false }, caduto{ false };
    std::atomic<int64_t> inVolo{ 0 }, inviati{ 0 };
    std::atomic<double> ultimoProgresso{ 0 };
    std::string guasto;                                     // da leggere solo dopo caduto

    Invio(const std::string &url, const AVCodecContext *v, const AVCodecContext *a) {
        pv_ = avcodec_parameters_alloc(); pa_ = avcodec_parameters_alloc();
        avcodec_parameters_from_context(pv_, v);
        avcodec_parameters_from_context(pa_, a);
        url_ = url;
        ultimoProgresso = adesso();
        th_ = std::thread(&Invio::lavora, this);
    }
    ~Invio() {
        fine_ = true;
        cv_.notify_one();
        if (th_.joinable()) th_.join();
        for (auto &q : coda_) av_packet_free(&q);
        avcodec_parameters_free(&pv_); avcodec_parameters_free(&pa_);
    }
    /// stream 0 video, 1 audio; tempi in millisecondi
    void manda(AVPacket *p, int stream) {
        p->stream_index = stream;
        inVolo += p->size;
        std::lock_guard<std::mutex> l(m_);
        coda_.push_back(p);
        cv_.notify_one();
    }

private:
    static int interrompi(void *p) {
        auto *i = static_cast<Invio *>(p);
        return i->fine_ || (i->scadenza_ > 0 && adesso() > i->scadenza_);
    }
    void cade(const std::string &t) { guasto = t; caduto = true; }

    void lavora() {
        AVFormatContext *oc = nullptr;
        if (avformat_alloc_output_context2(&oc, nullptr, "flv", nullptr) < 0) return cade("the stream could not start");
        AVStream *sv = avformat_new_stream(oc, nullptr), *sa = avformat_new_stream(oc, nullptr);
        avcodec_parameters_copy(sv->codecpar, pv_); sv->codecpar->codec_tag = 0; sv->time_base = { 1, 1000 };
        avcodec_parameters_copy(sa->codecpar, pa_); sa->codecpar->codec_tag = 0; sa->time_base = { 1, 1000 };
        oc->interrupt_callback = { &Invio::interrompi, this };
        scadenza_inizio_ = adesso();
        scadenza_ = adesso() + 15;                          // collegamento: al massimo 15 s
        AVDictionary *o = nullptr;
        av_dict_set(&o, "tcp_nodelay", "1", 0);
        int r = avio_open2(&oc->pb, url_.c_str(), AVIO_FLAG_WRITE, &oc->interrupt_callback, &o);
        av_dict_free(&o);
        scadenza_ = 0;
        fprintf(stderr, "diretta: collegamento %s (%.1f s)\n", r < 0 ? errore(r).c_str() : "riuscito", adesso() - (scadenza_inizio_));
        if (r < 0) {
            avformat_free_context(oc);
            if (!fine_) cade(r == AVERROR_EXIT ? "the server did not answer" : "cannot connect (" + errore(r) + "). Check the internet connection, the server and the stream key");
            return;
        }
        collegato = true;
        bool intestato = false;
        int64_t zero = 0;
        while (!fine_) {
            AVPacket *p = nullptr;
            {
                std::unique_lock<std::mutex> l(m_);
                cv_.wait_for(l, std::chrono::milliseconds(100), [this] { return !coda_.empty() || fine_; });
                if (!coda_.empty()) { p = coda_.front(); coda_.pop_front(); }
            }
            if (!p) continue;
            inVolo -= p->size;
            if (!intestato) {
                // si parte dal primo fotogramma chiave; prima, niente (nemmeno l'audio)
                if (p->stream_index != 0 || !(p->flags & AV_PKT_FLAG_KEY)) { av_packet_free(&p); continue; }
                if (sv->codecpar->extradata_size == 0) {
                    const std::vector<uint8_t> x = intestazioneDa(p);
                    sv->codecpar->extradata = static_cast<uint8_t *>(av_mallocz(x.size() + AV_INPUT_BUFFER_PADDING_SIZE));
                    if (sv->codecpar->extradata) { std::memcpy(sv->codecpar->extradata, x.data(), x.size()); sv->codecpar->extradata_size = int(x.size()); }
                }
                scadenza_ = adesso() + 15;
                r = avformat_write_header(oc, nullptr);
                scadenza_ = 0;
                if (r < 0) { av_packet_free(&p); if (!fine_) cade("the server refused the stream (" + errore(r) + ")"); break; }
                intestato = true;
                zero = p->pts;
                pronto = true;
            }
            if (p->pts < zero) { av_packet_free(&p); continue; }
            p->pts -= zero; p->dts = p->pts;
            const int64_t n = p->size;
            scadenza_ = adesso() + 10;                     // una scrittura ferma da 10 s = collegamento morto
            r = av_write_frame(oc, p);
            scadenza_ = 0;
            av_packet_free(&p);
            if (r < 0) { if (!fine_) cade(r == AVERROR_EXIT ? "the connection is stuck" : "the connection dropped (" + errore(r) + ")"); break; }
            inviati += n;
            ultimoProgresso = adesso();
        }
        if (intestato && !caduto) { scadenza_ = adesso() + 2; av_write_trailer(oc); }
        avio_closep(&oc->pb);
        avformat_free_context(oc);
    }

    std::string url_;
    AVCodecParameters *pv_ = nullptr, *pa_ = nullptr;
    std::thread th_;
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<AVPacket *> coda_;
    std::atomic<bool> fine_{ false };
    std::atomic<double> scadenza_{ 0 };
    double scadenza_inizio_ = 0;
};

}  // namespace

void Diretta::avvia(const std::string &server, const std::string &chiave, int kbit, int w, int h, const ImpAudio &a) {
    {
        std::lock_guard<std::mutex> l(m_);
        if (!th_.joinable()) th_ = std::thread(&Diretta::lavora, this);
        comandi_.push_back({ 1, server, chiave, kbit, w, h, a });
        st_ = Stato{ true, false, L"Connecting…" };
    }
    attiva_ = true;
    cv_.notify_one();
}

void Diretta::ferma() {
    std::lock_guard<std::mutex> l(m_);
    comandi_.push_back({ 0, {}, {}, 0, 0, 0, {} });
    cv_.notify_one();
}

void Diretta::audioCambiato(const ImpAudio &a) {
    std::lock_guard<std::mutex> l(m_);
    comandi_.push_back({ 2, {}, {}, 0, 0, 0, a });
    cv_.notify_one();
}

void Diretta::aggiungi(const AVFrame *f) {
    if (!attiva_) return;
    AVFrame *c = av_frame_clone(f);
    if (!c) return;
    std::lock_guard<std::mutex> l(m_);
    immagini_.push_back({ c, adesso() });
    while (immagini_.size() > 4) { av_frame_free(&immagini_.front().first); immagini_.pop_front(); }   // compressione indietro
    cv_.notify_one();
}

Diretta::Stato Diretta::stato() {
    std::lock_guard<std::mutex> l(m_);
    return st_;
}

void Diretta::chiudi() {
    {
        std::lock_guard<std::mutex> l(m_);
        fine_ = true;
    }
    cv_.notify_one();
    if (th_.joinable()) th_.join();
    for (auto &i : immagini_) av_frame_free(&i.first);
    immagini_.clear();
}

void Diretta::lavora() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);         // microfono e Media Foundation
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    bool voluta = false, maiInOnda = true, inOnda = false;
    std::string url;
    int kbitMax = 6000, w = 1920, h = 1080, saltati = 0;
    double kbit = 6000, inizio = 0, t0 = 0, tUltima = 0, tByte = 0, tCambio = 0, riprova = 0, mbit = 0;
    int64_t byte0 = 0, blocchi = 0, ultimoTs = -1, ultimoPts = -1, ultimaChiave = -1000000;
    bool salto = false, forzaChiave = false, nuovaTesta = false, partito = false;
    std::wstring codifica;
    AVCodecContext *ve = nullptr, *ae = nullptr;
    AVFrame *ultima = nullptr, *af = nullptr;
    Invio *invio = nullptr;
    AVPacket *pkt = av_packet_alloc();

    auto pubblica = [&](const std::wstring &t) {
        std::lock_guard<std::mutex> l(m_);
        st_ = Stato{ voluta, inOnda, t, maiInOnda ? 0 : int(adesso() - inizio), mbit, saltati };
    };
    auto chiudiCodifiche = [&] {
        avcodec_free_context(&ve);
        avcodec_free_context(&ae);
        av_frame_free(&af);
    };
    auto apriVideo = [&](bool parla) -> bool {
        avcodec_free_context(&ve);
        std::wstring d;
        ve = apriH264(w, h, ultima ? ultima->format : 23 /* NV12 */, 1 /* MPEG */, 60, int64_t(kbit * 1000), 120, true, "diretta", d);
        if (ve && parla && d != codifica && avviso) avviso(L"Live: " + d);
        if (ve) codifica = d;
        ultimoPts = -1;
        nuovaTesta = invio != nullptr;                      // codificatore riaperto a metà: nuova intestazione
        return ve != nullptr;
    };
    auto apriAudio = [&]() -> bool {
        const AVCodec *c = avcodec_find_encoder(AV_CODEC_ID_AAC);
        if (!c || !(ae = avcodec_alloc_context3(c))) return false;
        ae->sample_rate = 48000;
        ae->sample_fmt = AV_SAMPLE_FMT_FLTP;
        ae->ch_layout = AV_CHANNEL_LAYOUT_STEREO;
        ae->bit_rate = 128000;
        ae->time_base = { 1, 48000 };
        ae->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        if (avcodec_open2(ae, c, nullptr) < 0) { avcodec_free_context(&ae); return false; }
        af = av_frame_alloc();
        af->format = AV_SAMPLE_FMT_FLTP;
        af->ch_layout = ae->ch_layout;
        af->sample_rate = 48000;
        af->nb_samples = Audio::kBlocco;
        return av_frame_get_buffer(af, 0) >= 0;
    };
    auto spegni = [&](const std::wstring &perche) {
        voluta = false; inOnda = false;
        delete invio; invio = nullptr;
        chiudiCodifiche();
        av_frame_free(&ultima);
        std::fill(url.begin(), url.end(), '\0'); url.clear();   // la chiave non resta in memoria
        audio.ferma();
        mbit = 0;
        pubblica(perche);
        attiva_ = false;
        std::lock_guard<std::mutex> l(m_);
        st_.attiva = false;
    };
    auto collega = [&]() -> bool {
        delete invio; invio = nullptr;
        chiudiCodifiche();
        kbit = kbitMax;
        if (!apriVideo(true)) { spegni(L"Off"); if (fallita) fallita(L"this PC has no H.264 encoder for live streaming"); return false; }
        if (!apriAudio()) { spegni(L"Off"); if (fallita) fallita(L"the audio encoder could not start"); return false; }
        invio = new Invio(url, ve, ae);
        partito = false;
        inOnda = false;
        t0 = adesso(); blocchi = 0; ultimoTs = -1; ultimoPts = -1; ultimaChiave = -1000000; salto = false; forzaChiave = false; nuovaTesta = false;
        byte0 = 0; tByte = t0; tCambio = t0;
        pubblica(maiInOnda ? L"Connecting…" : L"Reconnecting…");
        return true;
    };
    auto mandaPacchetti = [&](AVCodecContext *c, int stream, AVRational tb) {
        while (avcodec_receive_packet(c, pkt) == 0) {
            if (!invio) { av_packet_unref(pkt); continue; }
            AVPacket *q = av_packet_clone(pkt);
            av_packet_unref(pkt);
            if (!q) continue;
            if (stream == 0 && nuovaTesta && c->extradata_size > 0) {
                if (uint8_t *x = av_packet_new_side_data(q, AV_PKT_DATA_NEW_EXTRADATA, size_t(c->extradata_size)))
                    std::memcpy(x, c->extradata, size_t(c->extradata_size));
            }
            if (stream == 0) nuovaTesta = false;
            av_packet_rescale_ts(q, tb, AVRational{ 1, 1000 });
            invio->manda(q, stream);
        }
    };
    auto comprimi = [&](AVFrame *f, double t, bool ripetuta) {
        if (!ve || !invio || !invio->collegato || t < t0) return;
        const double secondo = kbit * 125;                  // byte in un secondo
        if (salto) {
            if (double(invio->inVolo) > secondo * 0.3) { saltati++; return; }
            salto = false; forzaChiave = true;
        } else if (double(invio->inVolo) > secondo * 1.5) {
            // rete lenta: si saltano immagini finché la coda si svuota, poi si riparte più leggeri
            salto = true; saltati++; tCambio = t;
            kbit = std::max(1000.0, kbit * 0.7);
            apriVideo(false);
            return;
        }
        if (f->width != ve->width || f->height != ve->height) return;
        AVFrame *c = av_frame_clone(f);
        if (!c) return;
        adatta(ve, c);
        int64_t ts = int64_t((t - t0) * 1000);
        if (ts <= ultimoTs) ts = ultimoTs + 1;
        ultimoTs = ts;
        if (ts - ultimaChiave >= 2000) forzaChiave = true;    // un fotogramma chiave ogni 2 s, come chiedono YouTube e Twitch
        if (forzaChiave) ultimaChiave = ts;
        c->pts = av_rescale_q(ts, AVRational{ 1, 1000 }, ve->time_base);
        if (c->pts <= ultimoPts) c->pts = ultimoPts + 1;   // il codificatore vuole tempi sempre crescenti
        ultimoPts = c->pts;
        c->pict_type = forzaChiave ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_NONE;
        if (forzaChiave) c->flags |= AV_FRAME_FLAG_KEY;
        forzaChiave = false;
        (void)ripetuta;
        if (avcodec_send_frame(ve, c) >= 0) mandaPacchetti(ve, 0, ve->time_base);
        av_frame_free(&c);
    };
    auto mandaAudio = [&] {
        if (!ae || !af) return;
        if (av_frame_make_writable(af) < 0) return;
        audio.prossimo(reinterpret_cast<float *>(af->data[0]), reinterpret_cast<float *>(af->data[1]));
        af->pts = blocchi * Audio::kBlocco;
        blocchi++;
        if (avcodec_send_frame(ae, af) >= 0) mandaPacchetti(ae, 1, ae->time_base);
    };
    auto nera = [&]() -> AVFrame * {
        AVFrame *f = av_frame_alloc();
        f->format = AV_PIX_FMT_NV12; f->width = w; f->height = h;
        if (av_frame_get_buffer(f, 32) < 0) { av_frame_free(&f); return nullptr; }
        for (int y = 0; y < h; y++) std::memset(f->data[0] + ptrdiff_t(y) * f->linesize[0], 16, size_t(w));
        for (int y = 0; y < h / 2; y++) std::memset(f->data[1] + ptrdiff_t(y) * f->linesize[1], 128, size_t(w));
        return f;
    };

    while (true) {
        Comando cmd{ -1, {}, {}, 0, 0, 0, {} };
        std::deque<std::pair<AVFrame *, double>> nuove;
        {
            std::unique_lock<std::mutex> l(m_);
            cv_.wait_for(l, std::chrono::milliseconds(10), [this] { return !comandi_.empty() || !immagini_.empty() || fine_; });
            if (fine_) break;
            if (!comandi_.empty()) { cmd = comandi_.front(); comandi_.pop_front(); }
            nuove.swap(immagini_);
        }
        const double ora = adesso();
        if (cmd.tipo == 1 && !voluta) {
            url = cmd.server;
            if (!cmd.chiave.empty()) {
                if (!url.empty() && url.back() != '/') url += '/';
                url += cmd.chiave;
            }
            std::fill(cmd.chiave.begin(), cmd.chiave.end(), '\0');
            kbitMax = cmd.kbit; kbit = kbitMax; w = cmd.w; h = cmd.h;
            voluta = true; maiInOnda = true; saltati = 0; mbit = 0; riprova = 0;
            audio.errore = [this](const std::wstring &e) { if (avviso) avviso(e); };
            audio.aggiorna(cmd.a);
            collega();
        } else if (cmd.tipo == 0 && voluta) {
            spegni(L"Off");
        } else if (cmd.tipo == 2 && voluta) {
            audio.aggiorna(cmd.a);
        }
        for (auto &[f, t] : nuove) {
            if (voluta) {
                av_frame_free(&ultima);
                ultima = f; tUltima = t;
                comprimi(f, t, false);
            } else av_frame_free(&f);
        }
        if (!voluta) continue;
        if (riprova > 0) {                                  // in attesa di ricollegarsi
            if (ora >= riprova) { riprova = 0; collega(); }
            continue;
        }
        if (!invio) continue;
        if (invio->caduto) {
            const std::wstring m = largo(invio->guasto);
            inOnda = false; mbit = 0;
            if (maiInOnda) {                                // mai partita: si dice perché e si spegne
                fprintf(stderr, "diretta: non partita: %ls\n", m.c_str());
                spegni(L"Off");
                if (fallita) fallita(m);
                continue;
            }
            fprintf(stderr, "diretta: %ls, riprovo\n", m.c_str());
            delete invio; invio = nullptr;
            chiudiCodifiche();
            riprova = ora + 3;
            pubblica(L"Reconnecting…");
            continue;
        }
        if (invio->collegato && !partito) {
            // collegati: il tempo parte da qui, con un fotogramma chiave subito
            partito = true;
            t0 = ora; blocchi = 0; ultimoTs = -1; ultimaChiave = -1000000; forzaChiave = true; byte0 = 0; tByte = ora; tCambio = ora;
        }
        if (!partito) continue;
        if (invio->pronto && !inOnda) {
            inOnda = true;
            if (maiInOnda) { maiInOnda = false; inizio = ora; }
            pubblica(L"On air");
        }
        while (double(blocchi * Audio::kBlocco) / 48000 <= ora - t0) mandaAudio();
        // goggles fermi o scollegati: la diretta resta viva con l'ultima immagine (o nero), 10 al secondo
        if (ora - tUltima > 0.5 && !salto) {
            if (!ultima) ultima = nera();
            if (ultima) { comprimi(ultima, ora, true); tUltima = ora - 0.4; }
        }
        if (ora - tByte >= 1) {
            const int64_t n = invio->inviati;
            mbit = double(n - byte0) * 8 / (ora - tByte) / 1e6;
            byte0 = n; tByte = ora;
            pubblica(inOnda ? L"On air" : maiInOnda ? L"Connecting…" : L"Reconnecting…");
            // rete tornata buona: piano piano si risale verso la qualità scelta
            if (!salto && kbit < kbitMax && ora - tCambio > 20) { tCambio = ora; kbit = std::min(double(kbitMax), kbit * 1.15); apriVideo(false); }
        }
    }
    if (voluta) spegni(L"Off");
    av_packet_free(&pkt);
    CoUninitialize();
}
