// Perché non VideoToolbox: i goggles mandano una sola immagine intera all'inizio, poi
// aggiornamenti a strisce. libavcodec con SHOW_ALL ricompone l'immagine anche a metà.
// Un solo thread: ogni thread in più aggiunge un fotogramma di ritardo (M1: 217 fps con uno).
#include "decoder.h"
#include <libavcodec/avcodec.h>
#include <VideoToolbox/VideoToolbox.h>
#include <stdlib.h>
#include <string.h>

struct iml_decoder {
    AVCodecContext *c;
    AVCodecParserContext *p;
    AVPacket *pkt;
    AVFrame *f;
    uint8_t *buf;
    int cap;
    iml_frame_cb cb;
    void *ctx;
    CVPixelBufferPoolRef pool;
    int w, h, full;
    int hevc;          // 0 = H.264 (liveview DJI), 1 = H.265 (IM-TAP)
    int hw;            // IM-TAP H.265: decodifica hardware
    int fette;         // IM-TAP H.264: libavcodec con un thread per slice (5 per immagine)
    // IM-TAP: libavcodec qui fa solo da parser. In software, su M1 (dic 2026): H.265 a 60 Mbit/s
    // 6 fps, H.264 1440x1080 a 64 Mbit/s 44 fps. Troppo poco: VideoToolbox.
    VTDecompressionSessionRef vt;
    CMVideoFormatDescriptionRef fmt;
    uint8_t ps[3][1024]; int psl[3];   // H.265: VPS, SPS, PPS; H.264: SPS, PPS
    uint8_t *camp; int campCap;        // fotogramma in formato "lunghezza + NAL"
    iml_packet_cb pcb; void *pctx;     // registrazione dell'originale senza ricompressione
};

void iml_decoder_set_packet_cb(iml_decoder *d, iml_packet_cb cb, void *ctx) { d->pcb = cb; d->pctx = ctx; }

static int apri(iml_decoder *d) {
    const AVCodec *codec = avcodec_find_decoder_by_name(d->hevc ? "hevc" : "h264");
    if (!codec) return -1;
    d->p = av_parser_init(d->hevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264);
    d->c = avcodec_alloc_context3(codec);
    if (!d->p || !d->c) return -1;
    // Il flusso nativo H.264 non ha mai immagini intere (rinfresco a strisce): VideoToolbox
    // non dà niente, libavcodec con SHOW_ALL sì. Un thread per slice: 77 → 244 fps a 64 Mbit/s
    // su M1, senza il fotogramma di ritardo dei thread per immagine (prova col tap, 12 dic 2026).
    d->c->thread_count = d->fette ? 5 : 1;
    if (d->fette) d->c->thread_type = FF_THREAD_SLICE;
    d->c->flags |= AV_CODEC_FLAG_OUTPUT_CORRUPT;
    d->c->flags2 |= AV_CODEC_FLAG2_SHOW_ALL;
    return avcodec_open2(d->c, codec, NULL);
}

iml_decoder *iml_decoder_new(iml_frame_cb cb, void *ctx) {
    av_log_set_level(AV_LOG_QUIET);
    iml_decoder *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->cb = cb;
    d->ctx = ctx;
    d->pkt = av_packet_alloc();
    d->f = av_frame_alloc();
    if (!d->pkt || !d->f || apri(d) < 0) return NULL;
    return d;
}

void iml_decoder_reset(iml_decoder *d) {
    // Solo il parser: le immagini di riferimento restano, così lo schermo non torna grigio.
    av_parser_close(d->p);
    d->p = av_parser_init(d->hevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264);
}

int iml_decoder_set_hevc(iml_decoder *d, int modo) {
    int hevc = modo == 1, hw = modo == 1, fette = modo == 2;
    if (hevc == d->hevc && hw == d->hw && fette == d->fette) return 0;
    d->hw = hw; d->fette = fette;
    av_parser_close(d->p); d->p = NULL;
    avcodec_free_context(&d->c);
    if (d->vt) { VTDecompressionSessionInvalidate(d->vt); CFRelease(d->vt); d->vt = NULL; }
    if (d->fmt) { CFRelease(d->fmt); d->fmt = NULL; }
    memset(d->psl, 0, sizeof d->psl);
    d->hevc = hevc;
    return apri(d);
}

static void vt_uscita(void *ref, void *fr, OSStatus st, VTDecodeInfoFlags fl, CVImageBufferRef img, CMTime pts, CMTime dur) {
    iml_decoder *d = ref;
    (void)fr; (void)fl; (void)pts; (void)dur;
    if (st == noErr && img) d->cb(d->ctx, img);
}

static void vt_apri(iml_decoder *d) {
    if (d->vt) { VTDecompressionSessionInvalidate(d->vt); CFRelease(d->vt); d->vt = NULL; }
    if (d->fmt) { CFRelease(d->fmt); d->fmt = NULL; }
    const uint8_t *p[3] = { d->ps[0], d->ps[1], d->ps[2] };
    size_t l[3] = { (size_t)d->psl[0], (size_t)d->psl[1], (size_t)d->psl[2] };
    OSStatus e = d->hevc ? CMVideoFormatDescriptionCreateFromHEVCParameterSets(NULL, 3, p, l, 4, NULL, &d->fmt)
                         : CMVideoFormatDescriptionCreateFromH264ParameterSets(NULL, 2, p, l, 4, &d->fmt);
    if (e != noErr) { d->fmt = NULL; return; }
    int32_t pf = kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
    CFNumberRef nf = CFNumberCreate(NULL, kCFNumberSInt32Type, &pf);
    CFDictionaryRef io = CFDictionaryCreate(NULL, NULL, NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    const void *k[] = { kCVPixelBufferPixelFormatTypeKey, kCVPixelBufferIOSurfacePropertiesKey, kCVPixelBufferMetalCompatibilityKey };
    const void *v[] = { nf, io, kCFBooleanTrue };
    CFDictionaryRef a = CFDictionaryCreate(NULL, k, v, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    VTDecompressionOutputCallbackRecord cb = { vt_uscita, d };
    if (VTDecompressionSessionCreate(NULL, d->fmt, NULL, a, &cb, &d->vt) != noErr) d->vt = NULL;
    else VTSessionSetProperty(d->vt, kVTDecompressionPropertyKey_RealTime, kCFBooleanTrue);
    CFRelease(a); CFRelease(io); CFRelease(nf);
}

/// Un fotogramma Annex-B (dal parser): parametri → sessione, il resto → VideoToolbox.
static void vt_fotogramma(iml_decoder *d, const uint8_t *b, int n) {
    if (n + 64 > d->campCap) { uint8_t *c = realloc(d->camp, n + 65536); if (!c) return; d->camp = c; d->campCap = n + 65536; }
    int out = 0, nuovi = 0, i = 0;
    while (i + 3 < n) {
        if (!(b[i] == 0 && b[i + 1] == 0 && b[i + 2] == 1)) { i++; continue; }
        int s = i + 3, e = s;
        while (e + 2 < n && !(b[e] == 0 && b[e + 1] == 0 && (b[e + 2] == 1 || (b[e + 2] == 0 && e + 3 < n && b[e + 3] == 1)))) e++;
        if (e + 2 >= n) e = n;
        int len = e - s, t = d->hevc ? (b[s] >> 1) & 0x3f : b[s] & 0x1f;
        int k = d->hevc ? (t >= 32 && t <= 34 ? t - 32 : -1) : (t == 7 ? 0 : t == 8 ? 1 : -1);
        if (k >= 0) {
            if (len <= 1024 && (d->psl[k] != len || memcmp(d->ps[k], b + s, len))) { memcpy(d->ps[k], b + s, len); d->psl[k] = len; nuovi = 1; }
        } else if (t != (d->hevc ? 35 : 9) && len > 0) {   // AUD: non serve
            d->camp[out] = len >> 24; d->camp[out + 1] = len >> 16; d->camp[out + 2] = len >> 8; d->camp[out + 3] = len;
            memcpy(d->camp + out + 4, b + s, len); out += 4 + len;
        }
        i = e;
    }
    if (nuovi && d->psl[0] && d->psl[1] && (d->psl[2] || !d->hevc)) vt_apri(d);
    if (!d->vt || out == 0) return;
    CMBlockBufferRef bb = NULL; CMSampleBufferRef sb = NULL;
    if (CMBlockBufferCreateWithMemoryBlock(NULL, d->camp, out, kCFAllocatorNull, NULL, 0, out, 0, &bb) != noErr) return;
    size_t dim = out;
    if (CMSampleBufferCreateReady(NULL, bb, d->fmt, 1, 0, NULL, 1, &dim, &sb) == noErr) {
        VTDecompressionSessionDecodeFrame(d->vt, sb, 0, NULL, NULL);   // sincrono: l'immagine esce subito
        CFRelease(sb);
    }
    CFRelease(bb);
}

static void consegna(iml_decoder *d) {
    AVFrame *f = d->f;
    if (f->format != AV_PIX_FMT_YUV420P && f->format != AV_PIX_FMT_YUVJ420P) return;
    int full = f->format == AV_PIX_FMT_YUVJ420P || f->color_range == AVCOL_RANGE_JPEG;
    if (!d->pool || d->w != f->width || d->h != f->height || d->full != full) {
        if (d->pool) CVPixelBufferPoolRelease(d->pool);
        d->pool = NULL;
        d->w = f->width; d->h = f->height; d->full = full;
        int32_t fmt = full ? kCVPixelFormatType_420YpCbCr8BiPlanarFullRange
                           : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
        CFNumberRef nf = CFNumberCreate(NULL, kCFNumberSInt32Type, &fmt);
        CFNumberRef nw = CFNumberCreate(NULL, kCFNumberIntType, &d->w);
        CFNumberRef nh = CFNumberCreate(NULL, kCFNumberIntType, &d->h);
        CFDictionaryRef io = CFDictionaryCreate(NULL, NULL, NULL, 0, &kCFTypeDictionaryKeyCallBacks,
                                                &kCFTypeDictionaryValueCallBacks);
        const void *k[] = { kCVPixelBufferPixelFormatTypeKey, kCVPixelBufferWidthKey,
                            kCVPixelBufferHeightKey, kCVPixelBufferIOSurfacePropertiesKey,
                            kCVPixelBufferMetalCompatibilityKey };
        const void *v[] = { nf, nw, nh, io, kCFBooleanTrue };
        CFDictionaryRef a = CFDictionaryCreate(NULL, k, v, 5, &kCFTypeDictionaryKeyCallBacks,
                                               &kCFTypeDictionaryValueCallBacks);
        CVPixelBufferPoolCreate(NULL, NULL, a, &d->pool);
        CFRelease(a); CFRelease(io); CFRelease(nf); CFRelease(nw); CFRelease(nh);
        if (!d->pool) return;
    }
    CVPixelBufferRef pb = NULL;
    if (CVPixelBufferPoolCreatePixelBuffer(NULL, d->pool, &pb) != kCVReturnSuccess) return;
    CVPixelBufferLockBaseAddress(pb, 0);
    uint8_t *y = CVPixelBufferGetBaseAddressOfPlane(pb, 0);
    uint8_t *uv = CVPixelBufferGetBaseAddressOfPlane(pb, 1);
    size_t sy = CVPixelBufferGetBytesPerRowOfPlane(pb, 0), suv = CVPixelBufferGetBytesPerRowOfPlane(pb, 1);
    for (int i = 0; i < f->height; i++)
        memcpy(y + i * sy, f->data[0] + (ptrdiff_t)i * f->linesize[0], f->width);
    for (int i = 0; i < f->height / 2; i++) {
        const uint8_t *u = f->data[1] + (ptrdiff_t)i * f->linesize[1];
        const uint8_t *v = f->data[2] + (ptrdiff_t)i * f->linesize[2];
        uint8_t *o = uv + i * suv;
        for (int x = 0; x < f->width / 2; x++) { o[2 * x] = u[x]; o[2 * x + 1] = v[x]; }
    }
    CVPixelBufferUnlockBaseAddress(pb, 0);
    CVBufferSetAttachment(pb, kCVImageBufferYCbCrMatrixKey, kCVImageBufferYCbCrMatrix_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(pb, kCVImageBufferColorPrimariesKey, kCVImageBufferColorPrimaries_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(pb, kCVImageBufferTransferFunctionKey, kCVImageBufferTransferFunction_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
    d->cb(d->ctx, pb);
    CVPixelBufferRelease(pb);
}

void iml_decoder_feed(iml_decoder *d, const uint8_t *data, int len) {
    if (len + AV_INPUT_BUFFER_PADDING_SIZE > d->cap) {
        int cap = len + AV_INPUT_BUFFER_PADDING_SIZE + 4096;
        uint8_t *b = realloc(d->buf, cap);
        if (!b) return;
        d->buf = b; d->cap = cap;
    }
    memcpy(d->buf, data, len);
    memset(d->buf + len, 0, AV_INPUT_BUFFER_PADDING_SIZE);
    const uint8_t *q = d->buf;
    while (len > 0) {
        uint8_t *out = NULL; int n = 0;
        int used = av_parser_parse2(d->p, d->c, &out, &n, q, len, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
        if (used < 0) return;
        q += used; len -= used;
        if (n > 0 && d->pcb) d->pcb(d->pctx, out, n);
        if (n > 0 && d->hw) {
            vt_fotogramma(d, out, n);
        } else if (n > 0) {
            d->pkt->data = out; d->pkt->size = n;
            avcodec_send_packet(d->c, d->pkt);   // un errore riguarda solo questo fotogramma
            while (avcodec_receive_frame(d->c, d->f) >= 0) { consegna(d); av_frame_unref(d->f); }
        } else if (used == 0) return;
    }
}

int iml_trova_parametri(const uint8_t *d, int n, int hevc) {
    for (int i = 0; i + 3 < n; i++) {
        const uint8_t *z = memchr(d + i, 0, n - i - 3);
        if (!z) return -1;
        i = (int)(z - d);
        if (d[i + 1] == 0 && d[i + 2] == 1) {
            int t = hevc ? (d[i + 3] >> 1) & 0x3f : d[i + 3] & 0x1f;
            if (t == (hevc ? 32 : 7)) return i > 0 && d[i - 1] == 0 ? i - 1 : i;
        }
    }
    return -1;
}

int iml_trova_flusso(const uint8_t *d, int n, int *hevc) {
    for (int i = 0; i + 4 < n; i++) {
        const uint8_t *z = memchr(d + i, 0, n - i - 4);
        if (!z) return -1;
        i = (int)(z - d);
        if (d[i + 1] == 0 && d[i + 2] == 1) {
            uint8_t a = d[i + 3], b = d[i + 4];
            int h264 = (a & 0x9f) == 0x07 && (b == 66 || b == 77 || b == 88 || b == 100 || b == 110 || b == 122 || b == 244);
            int h265 = a == 0x40 && b == 0x01;   // VPS
            if (h264 || h265) { *hevc = h265; return i > 0 && d[i - 1] == 0 ? i - 1 : i; }
        }
    }
    return -1;
}

int iml_au_converti(const uint8_t *b, int n, int hevc, uint8_t *out, int cap, iml_au *au) {
    memset(au, 0, sizeof *au);
    int o = 0, i = 0;
    while (i + 3 < n) {
        if (!(b[i] == 0 && b[i + 1] == 0 && b[i + 2] == 1)) { i++; continue; }
        int s = i + 3, e = s;
        while (e + 2 < n && !(b[e] == 0 && b[e + 1] == 0 && (b[e + 2] == 1 || (b[e + 2] == 0 && e + 3 < n && b[e + 3] == 1)))) e++;
        if (e + 2 >= n) e = n;
        int len = e - s;
        if (len <= 0) { i = e; continue; }
        int t = hevc ? (b[s] >> 1) & 0x3f : b[s] & 0x1f;
        int k = hevc ? (t >= 32 && t <= 34 ? t - 32 : -1) : (t == 7 ? 0 : t == 8 ? 1 : -1);
        if (k >= 0) { au->pso[k] = s; au->psl[k] = len; }
        else if (t != (hevc ? 35 : 9)) {     // AUD: non serve nel file
            if (hevc ? t <= 31 : (t >= 1 && t <= 5)) au->fette++;
            if (hevc ? (t >= 16 && t <= 21) : t == 5) au->chiave = 1;
            if (o + 4 + len > cap) return -1;
            out[o] = len >> 24; out[o + 1] = len >> 16; out[o + 2] = len >> 8; out[o + 3] = len;
            memcpy(out + o + 4, b + s, len); o += 4 + len;
        }
        i = e;
    }
    return o;
}
