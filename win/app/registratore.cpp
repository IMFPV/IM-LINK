#include "registratore.h"
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>
#include "avvisi.h"
#include "cadenza.h"
#include "codifica.h"
#include "tempo.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
}

namespace {

constexpr double kReplay = 30;          // secondi tenuti in memoria (~75 MB a 20 Mbit/s)
constexpr size_t kMaxCoda = 8;          // immagini in attesa del codificatore: oltre si scartano le più vecchie
/// Cartella Video\IM-LINK Win, creata se manca. Il percorso in UTF-8 per FFmpeg.
std::string cartella() {
    PWSTR v = nullptr;
    std::wstring d;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, KF_FLAG_CREATE, nullptr, &v))) d = v;
    CoTaskMemFree(v);
    if (d.empty()) return {};
    d += L"\\IM-LINK Win";
    CreateDirectoryW(d.c_str(), nullptr);
    const int n = WideCharToMultiByte(CP_UTF8, 0, d.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string u(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, d.c_str(), -1, u.data(), n, nullptr, nullptr);
    u.resize(size_t(n - 1));
    return u;
}

std::string nomeFile(const char *prefisso) {
    SYSTEMTIME s;
    GetLocalTime(&s);
    char n[64];
    snprintf(n, sizeof n, "\\%s_%04d-%02d-%02d_%02d-%02d-%02d.mp4", prefisso, s.wYear, s.wMonth, s.wDay, s.wHour, s.wMinute, s.wSecond);
    const std::string c = cartella();
    return c.empty() ? std::string() : c + n;
}

std::wstring largo(const std::string &u) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, u.c_str(), -1, nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, u.c_str(), -1, w.data(), n);
    w.resize(size_t(n - 1));
    return w;
}

std::wstring soloNome(const std::string &p) { const std::wstring w = largo(p); return w.substr(w.rfind(L'\\') + 1); }

/// File MP4. A frammenti (registrazione): se l'app si chiude male il file resta leggibile.
struct Mp4 {
    AVFormatContext *oc = nullptr;
    AVStream *st = nullptr;
    int64_t zero = AV_NOPTS_VALUE;      // pts del primo fotogramma
    AVRational tb = { 1, 60 };          // griglia dei pts che arrivano

    bool apri(const std::string &nome, const AVCodecContext *enc, bool frammenti) {
        tb = enc->time_base;
        if (nome.empty() || avformat_alloc_output_context2(&oc, nullptr, "mp4", nome.c_str()) < 0) return false;
        st = avformat_new_stream(oc, nullptr);
        if (!st || avcodec_parameters_from_context(st->codecpar, enc) < 0) return chiudi(), false;
        st->time_base = tb;
        AVDictionary *o = nullptr;
        if (frammenti) av_dict_set(&o, "movflags", "frag_keyframe+empty_moov+default_base_moof", 0);
        const bool ok = avio_open(&oc->pb, nome.c_str(), AVIO_FLAG_WRITE) >= 0 && avformat_write_header(oc, &o) >= 0;
        av_dict_free(&o);
        if (!ok) chiudi();
        return ok;
    }
    bool scrivi(const AVPacket *p) {
        AVPacket *q = av_packet_clone(p);
        if (!q) return false;
        if (zero == AV_NOPTS_VALUE) zero = q->pts;
        q->pts -= zero;
        q->dts = q->dts == AV_NOPTS_VALUE ? q->pts : q->dts - zero;
        av_packet_rescale_ts(q, tb, st->time_base);
        q->stream_index = st->index;
        const bool ok = av_interleaved_write_frame(oc, q) >= 0;
        av_packet_free(&q);
        return ok;
    }
    void chiudi() {
        if (!oc) return;
        if (oc->pb) { av_write_trailer(oc); avio_closep(&oc->pb); }
        avformat_free_context(oc);
        oc = nullptr; st = nullptr; zero = AV_NOPTS_VALUE;
    }
};

}  // namespace

CopiaReplay::~CopiaReplay() {
    for (AVPacket *p : pacchetti) av_packet_free(&p);
    avcodec_parameters_free(&par);
}

bool Registratore::ultimi(double secondi, CopiaReplay &c) {
    std::lock_guard<std::mutex> l(mr_);
    if (replay_.size() < 2 || !par_ || fpsRep_ <= 0) return false;
    const int64_t da = replay_.back()->pts - llround(secondi * fpsRep_);
    size_t k = 0;                                   // fotogramma chiave più recente prima di "da"
    for (size_t i = 0; i < replay_.size(); i++) {
        if (replay_[i]->pts > da) break;
        if (replay_[i]->flags & AV_PKT_FLAG_KEY) k = i;
    }
    for (size_t i = k; i < replay_.size(); i++) c.pacchetti.push_back(av_packet_clone(replay_[i]));
    c.par = avcodec_parameters_alloc();
    if (c.par) avcodec_parameters_copy(c.par, par_);
    c.fps = fpsRep_;
    return !c.pacchetti.empty() && c.par;
}

void Registratore::parti() {
    th_ = std::thread([this] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);   // mai davanti al video a schermo
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);                         // Media Foundation
        lavora();
        CoUninitialize();
    });
}

void Registratore::immagine(const AVFrame *f, double t) {
    if (!serve()) return;
    AVFrame *c = av_frame_clone(f);
    if (!c) return;
    std::lock_guard<std::mutex> l(m_);
    coda_.push_back({ c, t });
    while (coda_.size() > kMaxCoda) { av_frame_free(&coda_.front().f); coda_.pop_front(); }
    cv_.notify_one();
}

void Registratore::registra(bool si, bool parla) { if (si) parla_ = parla; vuoleRegistrare_ = si; cv_.notify_one(); }
void Registratore::salvaReplay() { vuoleReplay_ = true; cv_.notify_one(); }

Registratore::Stato Registratore::stato() {
    std::lock_guard<std::mutex> l(m_);
    return st_;
}

void Registratore::chiudi() {
    fine_ = true;
    cv_.notify_one();
    if (th_.joinable()) th_.join();
}

void Registratore::lavora() {
    AVCodecContext *enc = nullptr;
    bool senzaCodifica = false;
    std::wstring codifica;                  // detto all'avvio della registrazione, utile nelle prove
    int64_t ultimoPts = AV_NOPTS_VALUE;
    double t0 = 0, inizioReg = 0;
    std::deque<double> arrivi;              // tempi delle ultime immagini, per misurare la velocità
    int fps = 60, diverse = 0;              // griglia in uso; immagini di fila con una velocità diversa
    Mp4 file;
    AVPacket *pkt = av_packet_alloc();

    std::string nomeAperto;
    auto chiudiFile = [&](bool dire) {
        if (!file.oc) return;
        file.chiudi();
        { std::lock_guard<std::mutex> l(m_); st_.registra = false; st_.secondi = 0; }
        if (dire && parla_) avviso(L"Recording saved in Videos › IM-LINK Win");
        if (dire && salvato) salvato(nomeAperto);
    };
    auto chiudiCodifica = [&] {
        chiudiFile(false);
        {
            std::lock_guard<std::mutex> l(mr_);
            for (AVPacket *p : replay_) av_packet_free(&p);
            replay_.clear();
            avcodec_parameters_free(&par_);
        }
        avcodec_free_context(&enc);
        ultimoPts = AV_NOPTS_VALUE;
    };
    auto apriCodifica = [&](const AVFrame *f) -> bool {
        // 20 Mbit/s come IM-LINK Mac (circa 9 GB all'ora; 50 con IM-TAP), un fotogramma chiave al secondo
        enc = apriH264(f->width, f->height, f->format, f->color_range, fps, bitrate.load(), fps, false, "registratore", codifica);
        if (!enc) return false;
        std::lock_guard<std::mutex> l(mr_);
        avcodec_parameters_free(&par_);
        par_ = avcodec_parameters_alloc();
        if (par_) avcodec_parameters_from_context(par_, enc);
        fpsRep_ = fps;
        return true;
    };

    for (;;) {
        Voce v{ nullptr, 0 };
        {
            std::unique_lock<std::mutex> l(m_);
            cv_.wait_for(l, std::chrono::milliseconds(200), [this] { return !coda_.empty() || fine_; });
            if (!coda_.empty()) { v = coda_.front(); coda_.pop_front(); }
        }
        if (fine_) { if (v.f) av_frame_free(&v.f); break; }

        if (v.f) {
            // velocità dei goggles: si misura prima di aprire il codificatore (bastano ~0,3 s);
            // se cambia davvero (per 2 s di fila) si riapre, e la registrazione prosegue in un file nuovo
            if (!arrivi.empty() && (v.t - arrivi.back() > 1 || v.t < arrivi.back())) arrivi.clear();
            arrivi.push_back(v.t);
            while (arrivi.size() > 2 && arrivi.back() - arrivi.front() > 2) arrivi.pop_front();
            if (!enc && arrivi.back() - arrivi.front() < 1) { av_frame_free(&v.f); continue; }   // 1 s per misurare
            const int misurata = velocitaDa(arrivi, fps);
            if (!enc) fps = misurata;
            else if (misurata != fps && ++diverse > 2 * fps && arrivi.back() - arrivi.front() > 1.9) { chiudiCodifica(); fps = misurata; }
            if (misurata == fps) diverse = 0;
            if (enc && (enc->width != v.f->width || enc->height != v.f->height)) chiudiCodifica();
            if (!enc && !senzaCodifica) {
                if (!apriCodifica(v.f)) {
                    senzaCodifica = true;
                    avviso(L"Recording is not available on this PC");
                } else t0 = v.t;
            }
            if (enc) adatta(enc, v.f);
            if (enc && v.f->format != AV_PIX_FMT_NV12 && v.f->format != AV_PIX_FMT_YUV420P && v.f->format != AV_PIX_FMT_YUVJ420P) {
                av_frame_free(&v.f);                     // formato inatteso: meglio saltare che rompersi
                continue;
            }
            if (enc && enc->pix_fmt == AV_PIX_FMT_NV12 && v.f->format != AV_PIX_FMT_NV12) chiudiCodifica();
            if (enc) {
                int64_t pts = llround((v.t - t0) * fps);
                if (ultimoPts != AV_NOPTS_VALUE && pts <= ultimoPts) pts = ultimoPts + 1;
                ultimoPts = pts;
                v.f->pts = pts;
                if (v.f->format == AV_PIX_FMT_YUVJ420P) v.f->format = AV_PIX_FMT_YUV420P;   // stessi dati
                int r = avcodec_send_frame(enc, v.f);
                for (;;) {
                    const int q = avcodec_receive_packet(enc, pkt);
                    if (q < 0) {
                        if (q == AVERROR(EAGAIN) && r == AVERROR(EAGAIN)) { r = avcodec_send_frame(enc, v.f); continue; }
                        break;
                    }
                    const bool chiave = pkt->flags & AV_PKT_FLAG_KEY;
                    // registrazione: si apre il file al primo fotogramma chiave (al massimo 1 s di attesa)
                    if (vuoleRegistrare_ && !file.oc && chiave) {
                        nomeAperto = nomeFile(prefisso_);
                        if (file.apri(nomeAperto, enc, true)) {
                            inizioReg = adesso();
                            if (parla_) avviso(L"Recording: " + codifica);
                            std::lock_guard<std::mutex> l(m_);
                            st_.registra = true;
                        } else {
                            vuoleRegistrare_ = false;
                            avviso(L"Cannot create the recording file in Videos › IM-LINK Win");
                        }
                    }
                    if (file.oc && !file.scrivi(pkt)) {
                        vuoleRegistrare_ = false;
                        chiudiFile(false);
                        avviso(L"Recording stopped: the disk may be full");
                    }
                    if (file.oc) { std::lock_guard<std::mutex> l(m_); st_.secondi = adesso() - inizioReg; }
                    // replay: si tiene dal fotogramma chiave più recente che sta oltre i 30 s
                    std::lock_guard<std::mutex> lr(mr_);
                    if (replayAcceso_ && (chiave || !replay_.empty())) replay_.push_back(av_packet_clone(pkt));
                    for (;;) {
                        size_t k = 1;
                        while (k < replay_.size() && !(replay_[k]->flags & AV_PKT_FLAG_KEY)) k++;
                        if (k >= replay_.size() || replay_.back()->pts - replay_[k]->pts < llround(kReplay * fps)) break;
                        for (size_t i = 0; i < k; i++) av_packet_free(&replay_[i]);
                        replay_.erase(replay_.begin(), replay_.begin() + ptrdiff_t(k));
                    }
                    av_packet_unref(pkt);
                }
            }
            av_frame_free(&v.f);
        }
        if (!vuoleRegistrare_ && file.oc) chiudiFile(true);
        if (!serve() && enc) { chiudiCodifica(); senzaCodifica = false; }   // niente da fare: la scheda video riposa
        double secReplay = 0;
        bool vuoto;
        {
            std::lock_guard<std::mutex> lr(mr_);
            if (!replayAcceso_ && !replay_.empty()) { for (AVPacket *p : replay_) av_packet_free(&p); replay_.clear(); }
            secReplay = replay_.size() > 1 ? double(replay_.back()->pts - replay_.front()->pts) / fps : 0;
            vuoto = replay_.empty();
        }
        {
            std::lock_guard<std::mutex> l(m_);
            st_.replay = secReplay;
        }
        if (vuoleReplay_.exchange(false)) {
            if (vuoto || !enc) {
                avviso(L"No video for the replay yet");
            } else {
                // si scrive in un altro thread, con una copia dei pacchetti: la codifica non si ferma
                auto *copia = new std::vector<AVPacket *>;
                {
                    std::lock_guard<std::mutex> lr(mr_);
                    for (AVPacket *p : replay_) copia->push_back(av_packet_clone(p));
                }
                AVCodecContext *par = avcodec_alloc_context3(nullptr);
                AVCodecParameters *cp = avcodec_parameters_alloc();
                avcodec_parameters_from_context(cp, enc);
                avcodec_parameters_to_context(par, cp);
                avcodec_parameters_free(&cp);
                par->time_base = { 1, fps };
                const std::string nome = nomeFile("replay");
                std::thread([copia, par, nome] {
                    Mp4 r;
                    bool ok = r.apri(nome, par, false);
                    for (AVPacket *p : *copia) { if (ok) ok = r.scrivi(p); av_packet_free(&p); }
                    r.chiudi();
                    delete copia;
                    AVCodecContext *x = par;
                    avcodec_free_context(&x);
                    avviso(ok ? L"Replay saved: " + soloNome(nome) : L"Cannot save the replay in Videos › IM-LINK Win");
                }).detach();
            }
        }
    }
    chiudiFile(false);
    {
        std::lock_guard<std::mutex> lr(mr_);
        for (AVPacket *p : replay_) av_packet_free(&p);
        replay_.clear();
        avcodec_parameters_free(&par_);
    }
    avcodec_free_context(&enc);
    av_packet_free(&pkt);
}

std::string nomeFileVideo(const char *prefisso) { return nomeFile(prefisso); }
std::wstring soloNomeFile(const std::string &percorso) { return soloNome(percorso); }
