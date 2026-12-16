// Registrazione della finestra intera (video + pannello + dati), 30 fps, come mac/app/RegFinestra.swift.
// Legge solo la propria finestra: l'immagine che IM-LINK ha appena disegnato (thread del disegno),
// mai lo schermo. Misura decisa all'avvio: se poi la finestra cambia, l'immagine si adatta con bande nere.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>
#include "registratore.h"

class RegFinestra {
public:
    Registratore reg{ "finestra", false };
    void parti();
    void avvia();                     // dal thread della finestra
    void ferma();
    bool vuoleRegistrare() const { return attiva_; }
    /// Thread del disegno: è ora di un'altra immagine? (30 al secondo)
    bool tocca(double ora);
    /// Thread del disegno: l'immagine della finestra appena disegnata (BGRA, righe da w pixel).
    void consegna(std::vector<uint32_t> &&px, int w, int h, double t);
    void chiudi();

private:
    void lavora();
    std::atomic<bool> attiva_{ false }, fine_{ false };
    double prossima_ = 0;
    std::mutex m_;
    std::condition_variable cv_;
    std::vector<uint32_t> px_;
    int w_ = 0, h_ = 0, ow_ = 0, oh_ = 0;    // immagine in arrivo; misura del file
    double t_ = 0;
    bool nuova_ = false;
    std::thread th_;
};
