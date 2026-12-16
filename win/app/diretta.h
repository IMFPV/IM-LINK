// Diretta, come mac/app/Diretta.swift: prende le immagini dell'uscita, le comprime in H.264 (scheda video,
// stessi codificatori della registrazione), aggiunge l'audio (AAC, microfono + musica) e le manda via RTMP
// o RTMPS (YouTube, Twitch, Facebook, server proprio) con FFmpeg. Se la rete rallenta salta fotogrammi e
// abbassa la qualità; se cade si ricollega da sola. Se i goggles si fermano la diretta resta viva con
// l'ultima immagine. La chiave non si scrive mai da nessuna parte (sta nel Gestione credenziali, vedi chiavi.h).
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include "audio.h"
struct AVFrame;

struct Servizio { const wchar_t *nome; const char *server; };      // server vuoto = lo scrive l'utente
inline const Servizio kServizi[4] = { { L"YouTube", "rtmps://a.rtmps.youtube.com:443/live2" },
                                      { L"Twitch", "rtmp://live.twitch.tv/app" },
                                      { L"Facebook", "rtmps://live-api-s.facebook.com:443/rtmp" },
                                      { L"Custom", "" } };
inline const int kQualitaKbit[4] = { 3000, 4500, 6000, 9000 };           // kbit/s, come sul Mac

class Diretta {
public:
    struct Stato {
        bool attiva = false, inOnda = false;
        std::wstring testo = L"Off";
        int secondi = 0;
        double mbit = 0;
        int saltati = 0;
    };
    Audio audio;
    std::function<void(const std::wstring &)> fallita;         // dal thread della diretta
    std::function<void(const std::wstring &)> avviso;          // codificatore in uso, ecc.

    ~Diretta() { chiudi(); }
    void avvia(const std::string &server, const std::string &chiave, int kbit, int w, int h, const ImpAudio &a);
    void ferma();
    void audioCambiato(const ImpAudio &a);
    /// Un'immagine NV12 dell'uscita (si tiene un riferimento). Dal thread del disegno; non blocca.
    void aggiungi(const AVFrame *f);
    Stato stato();
    bool attiva() const { return attiva_; }
    void chiudi();                                             // all'uscita dall'app

private:
    struct Comando { int tipo; std::string server, chiave; int kbit, w, h; ImpAudio a; };
    void lavora();
    std::thread th_;
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<Comando> comandi_;
    std::deque<std::pair<AVFrame *, double>> immagini_;
    std::atomic<bool> attiva_{ false }, fine_{ false };
    Stato st_;
};
