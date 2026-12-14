// IM-LINK Mac — decodifica H.264 / H.265 tollerante (libavcodec, un solo thread).
#ifndef IMLINK_DECODER_H
#define IMLINK_DECODER_H
#include <CoreVideo/CoreVideo.h>
#include <stdint.h>
typedef void (*iml_frame_cb)(void *ctx, CVPixelBufferRef pb);
/// Ogni fotogramma intero (Annex-B) così com'è arrivato, prima di decodificarlo.
typedef void (*iml_packet_cb)(void *ctx, const uint8_t *data, int len);
typedef struct iml_decoder iml_decoder;
iml_decoder *iml_decoder_new(iml_frame_cb cb, void *ctx);
void iml_decoder_feed(iml_decoder *d, const uint8_t *data, int len);
void iml_decoder_reset(iml_decoder *d);   // dopo un salto: riparte dal prossimo SPS
/// 0 = H.264 in software (liveview DJI), 1 = H.265 hardware, 2 = H.264 software con thread per slice (IM-TAP).
/// Da chiamare dal thread di decodifica.
int iml_decoder_set_hevc(iml_decoder *d, int modo);
/// Posizione del primo SPS (H.264) o VPS (H.265), start code compreso; -1 se manca.
int iml_trova_parametri(const uint8_t *d, int n, int hevc);
/// IM-TAP: primo SPS H.264 o VPS H.265, quale viene prima; *hevc dice quale. -1 se manca.
int iml_trova_flusso(const uint8_t *d, int n, int *hevc);
void iml_decoder_set_packet_cb(iml_decoder *d, iml_packet_cb cb, void *ctx);
/// Un fotogramma Annex-B diviso per il file MP4 senza ricompressione.
typedef struct {
    int chiave;      // IDR (H.264) o IRAP (H.265)
    int fette;       // NAL di immagine (slice)
    int pso[3];      // posizione nel fotogramma di SPS e PPS (H.264) o VPS, SPS e PPS (H.265)
    int psl[3];      // e loro lunghezza (0 = non c'è)
} iml_au;
/// Scrive in out i NAL con 4 byte di lunghezza davanti, senza parametri né AUD.
/// Ritorna i byte scritti, -1 se out è troppo piccolo (basta n + 4 * numero di NAL).
int iml_au_converti(const uint8_t *b, int n, int hevc, uint8_t *out, int cap, iml_au *au);
#endif
