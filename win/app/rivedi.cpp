#include "rivedi.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include "tempo.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
}

// --- decodificatore

DecRivedi::~DecRivedi() { avcodec_free_context(&c_); }

bool DecRivedi::apri(const CopiaReplay &c) {
    avcodec_free_context(&c_);
    const AVCodec *d = c.par ? avcodec_find_decoder(c.par->codec_id) : nullptr;
    if (!d || !(c_ = avcodec_alloc_context3(d))) return false;
    if (avcodec_parameters_to_context(c_, c.par) < 0) { avcodec_free_context(&c_); return false; }
    c_->thread_count = 1;                        // un'immagine alla volta, subito (niente ritardo dei thread)
    c_->flags |= AV_CODEC_FLAG_LOW_DELAY;
    if (avcodec_open2(c_, d, nullptr) < 0) { avcodec_free_context(&c_); return false; }
    return true;
}

AVFrame *DecRivedi::decodifica(const AVPacket *p) {
    if (!c_ || avcodec_send_packet(c_, p) < 0) return nullptr;
    AVFrame *f = av_frame_alloc(), *ultima = nullptr;
    while (f && avcodec_receive_frame(c_, f) >= 0) {
        av_frame_free(&ultima);
        ultima = f;
        f = av_frame_alloc();
    }
    av_frame_free(&f);
    if (ultima && ultima->format == AV_PIX_FMT_YUVJ420P) ultima->format = AV_PIX_FMT_YUV420P;
    return ultima;
}

void DecRivedi::azzera() { if (c_) avcodec_flush_buffers(c_); }

// --- rallentatore

double Rallenty::fattore(int fps) { return std::max(2.0, std::round(fps / 25.0)); }

Rallenty::~Rallenty() {
    ferma_ = true;
    if (th_.joinable()) th_.join();
}

bool Rallenty::avvia(std::unique_ptr<CopiaReplay> c, double fattore) {
    if (attivo_ || !c || c->pacchetti.size() < 10) return false;
    if (th_.joinable()) th_.join();                       // il giro di prima è finito
    auto dec = std::make_shared<DecRivedi>();
    if (!dec->apri(*c)) return false;
    ferma_ = false;
    attivo_ = true;
    th_ = std::thread([this, dec, fattore, c = std::shared_ptr<CopiaReplay>(std::move(c))] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        const double inizio = adesso();
        const int64_t pts0 = c->pacchetti.front()->pts;
        int mostrate = 0;
        for (const AVPacket *p : c->pacchetti) {
            if (ferma_) break;
            AVFrame *f = dec->decodifica(p);
            if (!f) continue;
            // si vedono solo i fotogrammi che arrivano davvero: a 100 fps rallentato 4× sono 25 fps fluidi
            const double quando = inizio + double(p->pts - pts0) / c->fps * fattore;
            while (!ferma_ && adesso() < quando - 0.002) Sleep(DWORD(std::clamp((quando - adesso()) * 1000, 1.0, 20.0)));
            if (!ferma_ && mostra) { mostra(f); mostrate++; }
            av_frame_free(&f);
        }
        attivo_ = false;
        if (fine) fine(mostrate, adesso() - inizio);
    });
    return true;
}
