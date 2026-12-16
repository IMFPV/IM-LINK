// Codificatori H.264 (registrazione e diretta), tutti non GPL. Ordine di prova: H.264 di Windows con la
// scheda video, AMD AMF, NVIDIA NVENC, Intel Quick Sync, H.264 di Windows sul processore, OpenH264 di
// Cisco (solo se la sua DLL è accanto all'exe) e, come ultima risorsa, MPEG-4.
#pragma once
#include <cstdint>
#include <string>
struct AVCodecContext;
struct AVFrame;

/// Apre il primo codificatore che funziona. formato/gamma: AVPixelFormat e AVColorRange delle immagini.
/// dice: nome per la scritta gialla ("H.264, graphics card (Windows)"). chi: per il registro ("registratore").
/// soloH264: niente MPEG-4 (le dirette RTMP vogliono H.264).
AVCodecContext *apriH264(int w, int h, int formato, int gamma, int fps, int64_t bitrate, int gop, bool soloH264,
                         const char *chi, std::wstring &dice);
/// Converte sul posto l'immagine nel formato che vuole il codificatore (NV12 <-> YUV420P), se serve.
void adatta(const AVCodecContext *enc, AVFrame *f);
