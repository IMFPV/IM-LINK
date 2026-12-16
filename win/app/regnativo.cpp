#include "regnativo.h"
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "avvisi.h"
#include "cadenza.h"
#include "registratore.h"
#include "tempo.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace {
constexpr size_t kMaxCoda = 64u << 20;          // byte in attesa del disco: oltre si scarta (disco lento)
}

void RegNativo::parti() {
    th_ = std::thread([this] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        lavora();
    });
}

void RegNativo::chiudi() {
    vuole_ = false;
    fine_ = true;
    cv_.notify_one();
    if (th_.joinable()) th_.join();
}

void RegNativo::registra(bool si) {
    if (si && !vuole_) avviata_ = adesso();
    vuole_ = si;
    cv_.notify_one();
}

bool RegNativo::pacchetto(const uint8_t *b, int n, bool hevc, int w, int h, double t) {
    if (!vuole_ || n <= 0) return false;
    Voce v{ {}, hevc, false, false, w, h, t, {} };
    int fette = 0;
    // I NAL del fotogramma: parametri (H.264 SPS/PPS, H.265 VPS/SPS/PPS), fette, fotogramma chiave.
    int i = 0;
    while (i + 3 < n) {
        if (!(b[i] == 0 && b[i + 1] == 0 && b[i + 2] == 1)) { i++; continue; }
        const int s = i + 3;
        int e = s;
        while (e + 2 < n && !(b[e] == 0 && b[e + 1] == 0 && (b[e + 2] == 1 || (b[e + 2] == 0 && e + 3 < n && b[e + 3] == 1)))) e++;
        if (e + 2 >= n) e = n;
        if (e <= s) { i = e; continue; }
        const int tipo = hevc ? (b[s] >> 1) & 0x3f : b[s] & 0x1f;
        const int k = hevc ? (tipo >= 32 && tipo <= 34 ? tipo - 32 : -1) : (tipo == 7 ? 0 : tipo == 8 ? 1 : -1);
        if (k >= 0) {
            static const uint8_t sc[4] = { 0, 0, 0, 1 };
            v.ps[k].assign(sc, sc + 4);
            v.ps[k].insert(v.ps[k].end(), b + s, b + e);
        } else {
            if (hevc ? tipo <= 31 : (tipo >= 1 && tipo <= 5)) fette++;
            if (hevc ? (tipo >= 16 && tipo <= 21) : tipo == 5) v.chiave = true;
        }
        i = e;
    }
    v.grigio = v.chiave && fette == 1 && n > 1000000;
    if (v.grigio) { v.chiave = false; for (auto &p : v.ps) p.clear(); }   // i suoi parametri non sono quelli del drone
    v.dati.assign(b, b + n);
    const bool chiave = v.chiave;
    {
        std::lock_guard<std::mutex> l(m_);
        if (inCoda_ + size_t(n) > kMaxCoda) return chiave;
        inCoda_ += size_t(n);
        coda_.push_back(std::move(v));
    }
    cv_.notify_one();
    return chiave;
}

void RegNativo::lavora() {
    AVFormatContext *oc = nullptr;
    AVStream *st = nullptr;
    std::string nome;
    std::vector<uint8_t> ps[3];                 // ultimi parametri visti
    bool hevcFile = false, salta = false;
    int fps = 0, griglia = 0, wFile = 0, hFile = 0;     // griglia: velocità del file aperto (fissa)
    int64_t ultimo = -1;
    double inizio = 0;
    std::deque<double> arrivi;                  // per la velocità vera della sorgente

    auto chiudiFile = [&](bool parla) {
        if (!oc) return;
        av_write_trailer(oc);
        avio_closep(&oc->pb);
        avformat_free_context(oc);
        oc = nullptr; st = nullptr; aperto_ = false;
        if (parla) avviso(L"Recording saved in Videos › IM-LINK Win");
    };
    auto apriFile = [&](const Voce &v) -> bool {
        nome = nomeFileVideo("originale");
        if (nome.empty() || avformat_alloc_output_context2(&oc, nullptr, "mp4", nome.c_str()) < 0) return false;
        st = avformat_new_stream(oc, nullptr);
        AVCodecParameters *p = st->codecpar;
        p->codec_type = AVMEDIA_TYPE_VIDEO;
        p->codec_id = v.hevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264;
        p->width = v.w; p->height = v.h;
        // parametri in Annex-B: il muxer MP4 di FFmpeg li converte (avcC / hvcC) e converte anche i fotogrammi
        std::vector<uint8_t> x;
        for (int k = 0; k < (v.hevc ? 3 : 2); k++) x.insert(x.end(), ps[k].begin(), ps[k].end());
        p->extradata = static_cast<uint8_t *>(av_mallocz(x.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        if (!p->extradata) { avformat_free_context(oc); oc = nullptr; return false; }
        std::memcpy(p->extradata, x.data(), x.size());
        p->extradata_size = int(x.size());
        griglia = fps;
        st->time_base = { 1, griglia };
        st->avg_frame_rate = { griglia, 1 };
        AVDictionary *o = nullptr;
        // frammenti di 1 s: se l'app si chiude male il file resta leggibile (i fotogrammi chiave sono rari)
        av_dict_set(&o, "frag_duration", "1000000", 0);
        av_dict_set(&o, "movflags", "empty_moov+default_base_moof", 0);
        const bool ok = avio_open(&oc->pb, nome.c_str(), AVIO_FLAG_WRITE) >= 0 && avformat_write_header(oc, &o) >= 0;
        av_dict_free(&o);
        if (!ok) { if (oc->pb) avio_closep(&oc->pb); avformat_free_context(oc); oc = nullptr; return false; }
        hevcFile = v.hevc; wFile = v.w; hFile = v.h; inizio = v.t; ultimo = -1;
        aperto_ = true;
        fprintf(stderr, "originale: %s copiato senza ricompressione, %d fps\n", v.hevc ? "H.265" : "H.264", fps);
        avviso(std::wstring(L"Recording: original ") + (v.hevc ? L"H.265" : L"H.264") + L" from IM-TAP (copied, no re-encoding)");
        return true;
    };

    for (;;) {
        Voce v;
        bool presa = false;
        {
            std::unique_lock<std::mutex> l(m_);
            cv_.wait_for(l, std::chrono::milliseconds(200), [this] { return !coda_.empty() || fine_ || (!vuole_ && aperto_); });
            if (!coda_.empty()) { v = std::move(coda_.front()); coda_.pop_front(); inCoda_ -= v.dati.size(); presa = true; }
        }
        if (!vuole_) {
            chiudiFile(!fine_);
            if (fine_) break;
            arrivi.clear(); fps = 0; for (auto &p : ps) p.clear();
            continue;
        }
        if (!presa) continue;
        arrivi.push_back(v.t);
        while (arrivi.size() > 2 && arrivi.back() - arrivi.front() > 2) arrivi.pop_front();
        fps = velocitaDa(arrivi, fps);
        // Dopo un ricollegamento il tap manda l'immagine grigia e, ~1 s dopo, un fotogramma chiave vero:
        // in mezzo ci sono immagini costruite sul grigio. Nel file non le metto: resta una pausa.
        if (v.grigio) { salta = true; continue; }
        if (v.chiave) salta = false; else if (salta) continue;
        for (int k = 0; k < 3; k++) if (!v.ps[k].empty()) ps[k] = v.ps[k];
        if (oc && (v.hevc != hevcFile || (v.w && v.h && (v.w != wFile || v.h != hFile))) && v.chiave) {
            chiudiFile(false);                      // codec o misura cambiati: nuovo file dal fotogramma chiave
            for (int k = 0; k < 3; k++) if (!v.ps[k].empty()) ps[k] = v.ps[k];
        }
        if (!oc) {
            const bool completi = !ps[0].empty() && !ps[1].empty() && (!v.hevc || !ps[2].empty());
            if (!v.chiave || !completi || !fps || !v.w || !v.h) continue;
            if (!apriFile(v)) { avviso(L"Cannot create the recording file in Videos › IM-LINK Win"); vuole_ = false; continue; }
        }
        int64_t passo = llround((v.t - inizio) * griglia);
        if (passo <= ultimo) passo = ultimo + 1;
        ultimo = passo;
        AVPacket *pk = av_packet_alloc();
        if (!pk || av_new_packet(pk, int(v.dati.size())) < 0) { av_packet_free(&pk); continue; }
        std::memcpy(pk->data, v.dati.data(), v.dati.size());
        pk->pts = pk->dts = av_rescale_q(passo, AVRational{ 1, griglia }, st->time_base);
        pk->duration = av_rescale_q(1, AVRational{ 1, griglia }, st->time_base);
        if (v.chiave) pk->flags |= AV_PKT_FLAG_KEY;
        pk->stream_index = st->index;
        const int r = av_write_frame(oc, pk);
        av_packet_free(&pk);
        secondi_ = double(passo) / griglia;
        if (r < 0) {
            char e[128];
            av_strerror(r, e, sizeof e);
            fprintf(stderr, "originale: scrittura fallita al passo %lld (%s)\n", (long long)passo, e);
            chiudiFile(false); vuole_ = false; avviso(L"Recording of the original stopped: the disk may be full");
        }
    }
}
