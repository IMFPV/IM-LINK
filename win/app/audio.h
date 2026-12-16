// Audio della diretta: microfono + musica, mescolati a 48 kHz stereo, come mac/app/Audio.swift.
// Senza sorgenti dà silenzio (YouTube vuole sempre una traccia audio). Il microfono (WASAPI di Windows)
// si accende solo durante la diretta; la musica (MP3, M4A/AAC, WAV, FLAC, OGG) la legge FFmpeg e ricomincia
// quando finisce.
#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

struct ImpAudio {
    std::wstring mic;              // identificativo del microfono; vuoto = spento
    double micVol = 1.0;           // 0…2
    std::wstring musica;           // file; vuoto = spenta
    double musicaVol = 0.3;        // 0…1
    bool operator==(const ImpAudio &o) const { return mic == o.mic && micVol == o.micVol && musica == o.musica && musicaVol == o.musicaVol; }
    bool operator!=(const ImpAudio &o) const { return !(*this == o); }
};

class Audio {
public:
    static constexpr int kBlocco = 1024;           // campioni per blocco (un pacchetto AAC)
    ~Audio() { ferma(); }
    /// Microfoni collegati: (identificativo, nome).
    static std::vector<std::pair<std::wstring, std::wstring>> microfoni();
    void aggiorna(const ImpAudio &n);              // dal thread della diretta
    void ferma();
    /// Il prossimo blocco di kBlocco campioni, sinistra e destra.
    void prossimo(float *sx, float *dx);
    float picco() const { return picco_; }
    bool provaMic = false;                         // solo prove: un fischio a 440 Hz al posto del microfono
    std::function<void(const std::wstring &)> errore;

private:
    void apriMic(const std::wstring &id);
    void chiudiMic();
    void catturaMic(std::wstring id);              // thread del microfono
    bool microfono(float *m);                      // falso se non c'è (ancora) abbastanza
    bool apriMusica();
    void chiudiMusica();
    bool brano(float *s);                          // kBlocco campioni stereo alternati

    ImpAudio imp_;
    std::thread thMic_;
    std::atomic<bool> fineMic_{ false };
    std::mutex m_;
    std::vector<float> fifo_;                      // microfono, mono; protetto da m_
    bool micPronto_ = false;
    double fase_ = 0;
    // musica (FFmpeg)
    struct Lettore;
    Lettore *lett_ = nullptr;
    std::vector<float> musica_;                    // stereo alternato
    bool musicaGuasta_ = false;
    std::atomic<float> picco_{ 0 };
};
