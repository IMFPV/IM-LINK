#include "codifica.h"
#include <cstdio>
#include <cstring>
#include <string>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
}

AVCodecContext *apriH264(int w, int h, int formato, int gamma, int fps, int64_t bitrate, int gop, bool soloH264,
                         const char *chi, std::wstring &dice) {
    // Ordine: H.264 di Windows con la scheda video (quello già provato sui PC AMD), poi i codificatori
    // diretti delle schede AMD, NVIDIA e Intel, poi H.264 di Windows sul processore, poi OpenH264 di
    // Cisco (solo se la sua DLL è accanto all'exe) e, come ultima risorsa, MPEG-4. Chi non trova il
    // proprio driver o la propria scheda fallisce subito all'apertura e si passa al successivo.
    enum Pix { tutti, soloNV12, soloYUV };
    struct Prova { const char *nome; const char *hw; Pix pix; const wchar_t *dice; };
    static const Prova prove[] = {
        { "h264_mf", "1", tutti, L"H.264, graphics card (Windows)" },
        { "h264_amf", nullptr, tutti, L"H.264, AMD graphics card" },
        { "h264_nvenc", nullptr, tutti, L"H.264, NVIDIA graphics card" },
        { "h264_qsv", nullptr, soloNV12, L"H.264, Intel graphics card" },
        { "h264_mf", "0", tutti, L"H.264, processor (Windows)" },
        { "libopenh264", nullptr, soloYUV, L"H.264, processor (OpenH264 by Cisco)" },
        { "mpeg4", nullptr, soloYUV, L"MPEG-4 (no H.264 encoder on this PC)" },
    };
    for (const Prova &p : prove) {
        const AVCodec *c = avcodec_find_encoder_by_name(p.nome);
        if (!c || (soloH264 && c->id != AV_CODEC_ID_H264)) continue;
        AVCodecContext *enc = avcodec_alloc_context3(c);
        enc->width = w;
        enc->height = h;
        // NV12 (uscita) va diretto a chi lo accetta; per gli altri si converte (vedi converti)
        const bool nv12 = p.pix == soloNV12 || (p.pix == tutti && formato == AV_PIX_FMT_NV12);
        enc->pix_fmt = nv12 ? AV_PIX_FMT_NV12 : AV_PIX_FMT_YUV420P;
        enc->color_range = formato == AV_PIX_FMT_YUVJ420P ? AVCOL_RANGE_JPEG : AVColorRange(gamma);
        enc->color_primaries = AVCOL_PRI_BT709;
        enc->color_trc = AVCOL_TRC_BT709;
        enc->colorspace = AVCOL_SPC_BT709;
        enc->time_base = { 1, fps };
        enc->framerate = { fps, 1 };
        enc->bit_rate = bitrate;
        enc->gop_size = gop;
        enc->max_b_frames = 0;
        enc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        AVDictionary *o = nullptr;
        const std::string n = p.nome;
        if (n == "h264_mf") {
            av_dict_set(&o, "hw_encoding", p.hw, 0);
            av_dict_set(&o, "rate_control", "cbr", 0);
            if (*p.hw == '0') enc->thread_count = 2;
        } else if (n == "h264_amf") {
            av_dict_set(&o, "rc", "cbr", 0);
        } else if (n == "h264_nvenc") {
            av_dict_set(&o, "rc", "cbr", 0);
            av_dict_set(&o, "preset", "p4", 0);
        } else if (n == "h264_qsv") {
            enc->rc_max_rate = enc->bit_rate;   // bitrate costante
        } else if (n == "libopenh264") {
            av_dict_set(&o, "allow_skip_frames", "0", 0);
            enc->thread_count = 2;
        } else {
            enc->thread_count = 2;
        }
        const int r = avcodec_open2(enc, c, &o);
        av_dict_free(&o);
        if (r >= 0) {
            fprintf(stderr, "%s: codificatore %s%s a %d fps, %lld kbit/s\n", chi, p.nome, p.hw ? (*p.hw == '1' ? " (scheda video)" : " (processore)") : "", fps, (long long)(bitrate / 1000));
            dice = p.dice;
            return enc;
        }
        avcodec_free_context(&enc);
    }
    return nullptr;
}

/// Da NV12 a YUV420P sul posto (per OpenH264 e per il codificatore MPEG-4 di riserva).
static void inYUV420P(AVFrame *f) {
    AVFrame *o = av_frame_alloc();
    if (!o) return;
    o->format = AV_PIX_FMT_YUV420P;
    o->width = f->width; o->height = f->height;
    if (av_frame_get_buffer(o, 32) < 0 || av_frame_copy_props(o, f) < 0) { av_frame_free(&o); return; }
    for (int y = 0; y < f->height; y++)
        memcpy(o->data[0] + ptrdiff_t(y) * o->linesize[0], f->data[0] + ptrdiff_t(y) * f->linesize[0], size_t(f->width));
    for (int y = 0; y < f->height / 2; y++) {
        const uint8_t *c = f->data[1] + ptrdiff_t(y) * f->linesize[1];
        uint8_t *u = o->data[1] + ptrdiff_t(y) * o->linesize[1], *v = o->data[2] + ptrdiff_t(y) * o->linesize[2];
        for (int x = 0; x < f->width / 2; x++) { u[x] = c[2 * x]; v[x] = c[2 * x + 1]; }
    }
    av_frame_unref(f);
    av_frame_move_ref(f, o);
    av_frame_free(&o);
}

/// Da YUV420P a NV12 sul posto (solo per Intel Quick Sync, che accetta solo NV12).
static void inNV12(AVFrame *f) {
    AVFrame *o = av_frame_alloc();
    if (!o) return;
    o->format = AV_PIX_FMT_NV12;
    o->width = f->width; o->height = f->height;
    if (av_frame_get_buffer(o, 32) < 0 || av_frame_copy_props(o, f) < 0) { av_frame_free(&o); return; }
    for (int y = 0; y < f->height; y++)
        memcpy(o->data[0] + ptrdiff_t(y) * o->linesize[0], f->data[0] + ptrdiff_t(y) * f->linesize[0], size_t(f->width));
    for (int y = 0; y < f->height / 2; y++) {
        const uint8_t *u = f->data[1] + ptrdiff_t(y) * f->linesize[1], *v = f->data[2] + ptrdiff_t(y) * f->linesize[2];
        uint8_t *c = o->data[1] + ptrdiff_t(y) * o->linesize[1];
        for (int x = 0; x < f->width / 2; x++) { c[2 * x] = u[x]; c[2 * x + 1] = v[x]; }
    }
    av_frame_unref(f);
    av_frame_move_ref(f, o);
    av_frame_free(&o);
}


void adatta(const AVCodecContext *enc, AVFrame *f) {
    if (enc->pix_fmt == AV_PIX_FMT_YUV420P && f->format == AV_PIX_FMT_NV12) inYUV420P(f);
    else if (enc->pix_fmt == AV_PIX_FMT_NV12 && std::strcmp(enc->codec->name, "h264_qsv") == 0 &&
             (f->format == AV_PIX_FMT_YUV420P || f->format == AV_PIX_FMT_YUVJ420P)) inNV12(f);
}
