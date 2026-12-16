#include "regfinestra.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include "tempo.h"
extern "C" {
#include <libavutil/frame.h>
}

void RegFinestra::parti() {
    reg.parti();
    th_ = std::thread([this] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        lavora();
    });
}

void RegFinestra::avvia() {
    {
        std::lock_guard<std::mutex> l(m_);
        ow_ = oh_ = 0;                  // la misura si prende dalla prima immagine
        prossima_ = 0;
    }
    attiva_ = true;
    reg.registra(true, true);
}

void RegFinestra::ferma() {
    attiva_ = false;
    reg.registra(false);
}

bool RegFinestra::tocca(double ora) {
    if (!attiva_ || ora < prossima_) return false;
    prossima_ += 1.0 / 30;
    if (prossima_ < ora) prossima_ = ora + 1.0 / 30;   // indietro (finestra ferma): si riparte da adesso
    return true;
}

void RegFinestra::consegna(std::vector<uint32_t> &&px, int w, int h, double t) {
    if (!attiva_ || w < 2 || h < 2) return;
    std::lock_guard<std::mutex> l(m_);
    px_ = std::move(px);                // se il lavoro è indietro si tiene solo l'ultima
    w_ = w; h_ = h; t_ = t;
    nuova_ = true;
    cv_.notify_one();
}

void RegFinestra::chiudi() {
    attiva_ = false;
    fine_ = true;
    cv_.notify_one();
    if (th_.joinable()) th_.join();
    reg.chiudi();
}

/// BGRA → YUV 4:2:0 (BT.709, gamma limitata) nella misura del file, con bande nere se le proporzioni cambiano.
void RegFinestra::lavora() {
    std::vector<uint32_t> px;
    for (;;) {
        int w, h, ow, oh;
        double t;
        {
            std::unique_lock<std::mutex> l(m_);
            cv_.wait(l, [this] { return nuova_ || fine_; });
            if (fine_) return;
            nuova_ = false;
            px.swap(px_);
            w = w_; h = h_; t = t_;
            if (!ow_) { ow_ = w & ~1; oh_ = h & ~1; }
            ow = ow_; oh = oh_;
        }
        AVFrame *f = av_frame_alloc();
        f->format = AV_PIX_FMT_YUV420P;
        f->width = ow; f->height = oh;
        f->color_range = AVCOL_RANGE_MPEG;
        f->colorspace = AVCOL_SPC_BT709; f->color_primaries = AVCOL_PRI_BT709; f->color_trc = AVCOL_TRC_BT709;
        if (av_frame_get_buffer(f, 32) < 0) { av_frame_free(&f); continue; }
        // dove va l'immagine dentro il file (adattata, centrata)
        const double k = std::min(double(ow) / w, double(oh) / h);
        const int dw = std::max(2, int(std::lround(w * k)) & ~1), dh = std::max(2, int(std::lround(h * k)) & ~1);
        const int dx = ((ow - dw) / 2) & ~1, dy = ((oh - dh) / 2) & ~1;
        std::vector<int> sx(static_cast<size_t>(dw));
        for (int x = 0; x < dw; x++) sx[size_t(x)] = std::min(w - 1, int((x + 0.5) * w / dw));
        for (int y = 0; y < oh; y++) {
            uint8_t *Y = f->data[0] + size_t(y) * f->linesize[0];
            const bool dentroY = y >= dy && y < dy + dh;
            const uint32_t *riga = dentroY ? px.data() + size_t(std::min(h - 1, int((y - dy + 0.5) * h / dh))) * w : nullptr;
            for (int x = 0; x < ow; x++) {
                if (!riga || x < dx || x >= dx + dw) { Y[x] = 16; continue; }
                const uint32_t p = riga[sx[size_t(x - dx)]];
                const int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
                Y[x] = uint8_t(16 + ((47 * r + 157 * g + 16 * b + 128) >> 8));
            }
        }
        for (int y = 0; y < oh / 2; y++) {
            uint8_t *U = f->data[1] + size_t(y) * f->linesize[1], *V = f->data[2] + size_t(y) * f->linesize[2];
            const int yy = y * 2;
            const bool dentroY = yy >= dy && yy < dy + dh;
            const uint32_t *riga = dentroY ? px.data() + size_t(std::min(h - 1, int((yy - dy + 0.5) * h / dh))) * w : nullptr;
            for (int x = 0; x < ow / 2; x++) {
                const int xx = x * 2;
                if (!riga || xx < dx || xx >= dx + dw) { U[x] = V[x] = 128; continue; }
                const uint32_t p = riga[sx[size_t(xx - dx)]];
                const int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
                U[x] = uint8_t(std::clamp(128 + ((-26 * r - 87 * g + 112 * b + 128) >> 8), 16, 240));
                V[x] = uint8_t(std::clamp(128 + ((112 * r - 102 * g - 10 * b + 128) >> 8), 16, 240));
            }
        }
        reg.immagine(f, t);
        av_frame_free(&f);
    }
}
