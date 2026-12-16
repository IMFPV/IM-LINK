// Rivedere gli ultimi secondi dalla memoria del replay (pacchetti già compressi), come IM-LINK Mac:
// - Rallenty (tasto M, Rallenty.swift): gli ultimi 10 s più lenti, fattore = fps / 25 (almeno 2×);
// Le immagini (YUV 4:2:0, misura dell'uscita) vanno a schermo, HDMI, OBS, diretta e registrazione dell'uscita;
// il dal vivo intanto continua a riempire il replay. Decodifica con libavcodec, in un thread proprio.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "registratore.h"
struct AVFrame;
struct AVCodecContext;
struct AVPacket;

/// Decodificatore dei pacchetti del replay: uno alla volta, in ordine (niente B-frame).
class DecRivedi {
public:
    ~DecRivedi();
    bool apri(const CopiaReplay &c);
    AVFrame *decodifica(const AVPacket *p);      // immagine nuova (da liberare) o nullptr
    void azzera();                               // prima di ripartire da un fotogramma chiave
private:
    AVCodecContext *c_ = nullptr;
};

class Rallenty {
public:
    static constexpr double kSecondi = 10;
    static double fattore(int fps);
    std::function<void(const AVFrame *)> mostra;                 // dal thread del rallentatore
    std::function<void(int mostrate, double secondi)> fine;      // dal thread del rallentatore
    bool avvia(std::unique_ptr<CopiaReplay> c, double fattore);  // false: niente da decodificare
    void ferma() { ferma_ = true; }
    bool attivo() const { return attivo_; }
    ~Rallenty();
private:
    std::atomic<bool> attivo_{ false }, ferma_{ false };
    std::thread th_;
};
