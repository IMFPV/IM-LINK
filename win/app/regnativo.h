// IM-TAP: il file "originale" è il flusso del drone copiato così com'è (H.264 o H.265, fino a 60 Mbit/s)
// dentro un MP4, come mac/app/RegNativo.swift. Niente ricompressione: qualità identica al drone e PC a riposo.
// Un file deve cominciare da un fotogramma chiave. Nel flusso del tap ne arrivano quasi mai, ma il tap ne
// manda uno a ogni nuova connessione: se manca, l'app si ricollega (main.cpp).
// L'immagine grigia che il tap manda per prima (un solo NAL da ~2,4 MB) non vale come inizio.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class RegNativo {
public:
    void parti();
    void chiudi();
    void registra(bool si);                      // avvia o ferma
    bool vuoleRegistrare() const { return vuole_; }
    /// Avviata ma ancora senza fotogramma chiave per cominciare.
    bool aspettaChiave() const { return vuole_ && !aperto_; }
    double avviata() const { return avviata_; }
    double secondi() const { return secondi_; }
    /// Dal thread di decodifica, per ogni fotogramma intero (Annex-B). Copia i byte e torna subito.
    /// w, h: misura del video (dal decoder). Torna true se è un fotogramma chiave vero (non il grigio del tap).
    bool pacchetto(const uint8_t *p, int n, bool hevc, int w, int h, double t);

private:
    struct Voce { std::vector<uint8_t> dati; bool hevc, chiave, grigio; int w, h; double t; std::vector<uint8_t> ps[3]; };
    void lavora();
    std::thread th_;
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<Voce> coda_;
    size_t inCoda_ = 0;
    std::atomic<bool> vuole_{ false }, aperto_{ false }, fine_{ false };
    std::atomic<double> avviata_{ 0 }, secondi_{ 0 };
};
