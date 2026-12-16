#include "audio.h"
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <algorithm>
#include <cmath>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

namespace {

template <class T> void rilascia(T *&p) { if (p) { p->Release(); p = nullptr; } }

std::string utf8(const std::wstring &w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string u(size_t(std::max(n, 1)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, u.data(), n, nullptr, nullptr);
    u.resize(size_t(std::max(n - 1, 0)));
    return u;
}

// oltre 0,8 si comprime dolcemente invece di gracchiare (come sul Mac)
float morbido(float x) {
    const float a = std::fabs(x);
    return a <= 0.8f ? x : (x < 0 ? -1 : 1) * (0.8f + 0.2f * std::tanh((a - 0.8f) / 0.2f));
}

}  // namespace

std::vector<std::pair<std::wstring, std::wstring>> Audio::microfoni() {
    std::vector<std::pair<std::wstring, std::wstring>> v;
    IMMDeviceEnumerator *en = nullptr;
    IMMDeviceCollection *c = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en)))) return v;
    if (SUCCEEDED(en->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &c))) {
        UINT n = 0;
        c->GetCount(&n);
        for (UINT i = 0; i < n; i++) {
            IMMDevice *d = nullptr;
            if (FAILED(c->Item(i, &d))) continue;
            LPWSTR id = nullptr;
            IPropertyStore *ps = nullptr;
            PROPVARIANT nome;
            PropVariantInit(&nome);
            if (SUCCEEDED(d->GetId(&id)) && SUCCEEDED(d->OpenPropertyStore(STGM_READ, &ps)) &&
                SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &nome)) && nome.vt == VT_LPWSTR)
                v.push_back({ id, nome.pwszVal });
            PropVariantClear(&nome);
            CoTaskMemFree(id);
            rilascia(ps);
            rilascia(d);
        }
    }
    rilascia(c);
    rilascia(en);
    return v;
}

void Audio::aggiorna(const ImpAudio &n) {
    const ImpAudio p = imp_;
    imp_ = n;
    if (n.mic != p.mic) apriMic(n.mic);
    if (n.musica != p.musica) { chiudiMusica(); musica_.clear(); musicaGuasta_ = false; }
}

void Audio::ferma() {
    aggiorna(ImpAudio{});
    picco_ = 0;
}

// --- microfono

void Audio::chiudiMic() {
    fineMic_ = true;
    if (thMic_.joinable()) thMic_.join();
    fineMic_ = false;
    std::lock_guard<std::mutex> l(m_);
    fifo_.clear();
    micPronto_ = false;
}

void Audio::apriMic(const std::wstring &id) {
    chiudiMic();
    if (!id.empty()) thMic_ = std::thread(&Audio::catturaMic, this, id);
}

void Audio::catturaMic(std::wstring id) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *en = nullptr;
    IMMDevice *d = nullptr;
    IAudioClient *ac = nullptr;
    IAudioCaptureClient *cc = nullptr;
    // Windows converte da solo nel formato che ci serve: 48 kHz, mono, float
    WAVEFORMATEX f = {};
    f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    f.nChannels = 1;
    f.nSamplesPerSec = 48000;
    f.wBitsPerSample = 32;
    f.nBlockAlign = 4;
    f.nAvgBytesPerSec = 48000 * 4;
    bool ok = SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) &&
              SUCCEEDED(en->GetDevice(id.c_str(), &d)) &&
              SUCCEEDED(d->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void **>(&ac))) &&
              SUCCEEDED(ac->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                       AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                       200 * 10000, 0, &f, nullptr)) &&
              SUCCEEDED(ac->GetService(IID_PPV_ARGS(&cc))) && SUCCEEDED(ac->Start());
    if (!ok) {
        if (errore) errore(L"Microphone not available");
    } else {
        while (!fineMic_) {
            Sleep(5);
            UINT32 n = 0;
            while (SUCCEEDED(cc->GetNextPacketSize(&n)) && n > 0) {
                BYTE *dati = nullptr;
                DWORD flags = 0;
                if (FAILED(cc->GetBuffer(&dati, &n, &flags, nullptr, nullptr))) break;
                std::lock_guard<std::mutex> l(m_);
                const float *x = reinterpret_cast<const float *>(dati);
                if (flags & AUDCLNT_BUFFERFLAGS_SILENT) fifo_.insert(fifo_.end(), n, 0.f);
                else fifo_.insert(fifo_.end(), x, x + n);
                // oltre 0,25 s di arretrato: si torna a 60 ms
                if (fifo_.size() > 12000) fifo_.erase(fifo_.begin(), fifo_.end() - 2880);
                cc->ReleaseBuffer(n);
            }
        }
        ac->Stop();
    }
    rilascia(cc); rilascia(ac); rilascia(d); rilascia(en);
    CoUninitialize();
}

bool Audio::microfono(float *m) {
    const int n = kBlocco;
    if (provaMic) {
        for (int k = 0; k < n; k++) { fase_ += 2 * 3.14159265358979 * 440 / 48000; m[k] = float(std::sin(fase_) * 0.3); }
        return true;
    }
    std::lock_guard<std::mutex> l(m_);
    if (!micPronto_) { if (fifo_.size() < 2880) return false; micPronto_ = true; }
    if (fifo_.size() < size_t(n)) { micPronto_ = false; return false; }
    std::copy(fifo_.begin(), fifo_.begin() + n, m);
    fifo_.erase(fifo_.begin(), fifo_.begin() + n);
    return true;
}

// --- musica

struct Audio::Lettore {
    AVFormatContext *fc = nullptr;
    AVCodecContext *dc = nullptr;
    SwrContext *swr = nullptr;
    AVPacket *pkt = av_packet_alloc();
    AVFrame *fr = av_frame_alloc();
    int flusso = -1;
    ~Lettore() {
        swr_free(&swr);
        avcodec_free_context(&dc);
        avformat_close_input(&fc);
        av_packet_free(&pkt);
        av_frame_free(&fr);
    }
};

bool Audio::apriMusica() {
    auto *l = new Lettore;
    const AVCodec *c = nullptr;
    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    bool ok = avformat_open_input(&l->fc, utf8(imp_.musica).c_str(), nullptr, nullptr) >= 0 &&
              avformat_find_stream_info(l->fc, nullptr) >= 0 &&
              (l->flusso = av_find_best_stream(l->fc, AVMEDIA_TYPE_AUDIO, -1, -1, &c, 0)) >= 0 && c &&
              (l->dc = avcodec_alloc_context3(c)) &&
              avcodec_parameters_to_context(l->dc, l->fc->streams[l->flusso]->codecpar) >= 0 &&
              avcodec_open2(l->dc, c, nullptr) >= 0 &&
              swr_alloc_set_opts2(&l->swr, &stereo, AV_SAMPLE_FMT_FLT, 48000, &l->dc->ch_layout, l->dc->sample_fmt,
                                  l->dc->sample_rate, 0, nullptr) >= 0 &&
              swr_init(l->swr) >= 0;
    if (!ok) { delete l; return false; }
    lett_ = l;
    return true;
}

void Audio::chiudiMusica() {
    delete lett_;
    lett_ = nullptr;
}

bool Audio::brano(float *s) {
    const size_t n = size_t(kBlocco) * 2;
    if (imp_.musica.empty() || musicaGuasta_) return false;
    int riavvii = 0, giri = 0;
    while (musica_.size() < n) {
        if (++giri > 2000) return false;                       // file strano: mai bloccare la diretta
        if (!lett_) {
            if (++riavvii > 2 || !apriMusica()) {
                musicaGuasta_ = true;
                if (errore) errore(L"Cannot play this audio file");
                return false;
            }
        }
        Lettore &l = *lett_;
        int r = avcodec_receive_frame(l.dc, l.fr);
        if (r == 0) {
            const int max = swr_get_out_samples(l.swr, l.fr->nb_samples);
            std::vector<float> o(size_t(std::max(max, 0)) * 2);
            uint8_t *dst = reinterpret_cast<uint8_t *>(o.data());
            const int k = swr_convert(l.swr, &dst, max, const_cast<const uint8_t **>(l.fr->extended_data), l.fr->nb_samples);
            if (k > 0) { musica_.insert(musica_.end(), o.begin(), o.begin() + ptrdiff_t(k) * 2); riavvii = 0; }
            continue;
        }
        if (r != AVERROR(EAGAIN)) { chiudiMusica(); continue; }  // finita: ricomincia
        r = av_read_frame(l.fc, l.pkt);
        if (r < 0) { avcodec_send_packet(l.dc, nullptr); continue; }
        if (l.pkt->stream_index == l.flusso) avcodec_send_packet(l.dc, l.pkt);
        av_packet_unref(l.pkt);
    }
    std::copy(musica_.begin(), musica_.begin() + ptrdiff_t(n), s);
    musica_.erase(musica_.begin(), musica_.begin() + ptrdiff_t(n));
    return true;
}

void Audio::prossimo(float *sx, float *dx) {
    const int n = kBlocco;
    float m[kBlocco], b[kBlocco * 2];
    const bool hm = microfono(m), hb = brano(b);
    const float gm = float(imp_.micVol), gb = float(imp_.musicaVol);
    float p = 0;
    for (int k = 0; k < n; k++) {
        float x = 0, y = 0;
        if (hm) { x = m[k] * gm; y = x; }
        if (hb) { x += b[2 * k] * gb; y += b[2 * k + 1] * gb; }
        x = morbido(x); y = morbido(y);
        sx[k] = x; dx[k] = y;
        p = std::max({ p, std::fabs(x), std::fabs(y) });
    }
    picco_ = std::max(p, picco_ * 0.9f);
}
