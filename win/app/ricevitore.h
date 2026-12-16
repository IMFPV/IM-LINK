// Ricezione UDP dai Goggles 3 (Share Liveview): copia fedele di mac/app/Ricevitore.swift.
// In più, come IM-LINK Mac 0.10/0.11: sorgente IM-TAP, un flusso H.264 o H.265 Annex-B su TCP
// (porta 5901) dai goggles con IM-TAP. L'app legge e basta: non manda niente ai goggles.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

enum class Stato { senzaRete, attesa, muto, video };
enum class Cavo { nessuno, senzaIndirizzo, pronto };   // goggles collegati col cavo USB-C?

struct Statistiche {
    Stato stato = Stato::senzaRete;
    bool usb = false;                // il video passa dal cavo
    Cavo cavo = Cavo::nessuno;
    unsigned long cavoIndice = 0;    // numero della scheda di rete del cavo, per darle l'indirizzo
    uint64_t byte = 0, persi = 0, ricevuti = 0, salti = 0;   // totali dall'avvio dell'app
    bool imtap = false;              // sorgente IM-TAP attiva
    std::string codec;               // IM-TAP: "H.264" o "H.265", visto nel flusso
    std::string imtapDove;           // IM-TAP: indirizzo collegato, o l'ultimo provato
};

class Ricevitore {
public:
    using Dati = std::vector<uint8_t>;
    /// fisso: si parla solo con ip:porta (prove), senza cercare il cavo.
    Ricevitore(std::string ip, uint16_t porta, bool fisso) : ip_(std::move(ip)), porta_(porta), fisso_(fisso) {}
    /// Dati, "c'è stato un salto", ora di arrivo. Chiamata dal thread di decodifica.
    std::function<void(const Dati &, bool, double)> consuma;
    void parti();                 // i thread vivono fino alla chiusura del programma
    /// IM-TAP acceso o spento; indirizzo "HOST:PORTA" oppure "auto" (cavo, Wi-Fi dei goggles, adb).
    void imtap(bool si, const std::string &indirizzo);
    bool imtapAcceso() const { return imtap_; }
    /// Decoder da usare: 0 liveview DJI (H.264, un thread), 1 IM-TAP H.265, 2 IM-TAP H.264 (thread per slice).
    int modoDecoder();
    /// IM-TAP: chiude e si ricollega subito (a ogni nuova connessione il tap manda un fotogramma chiave).
    void ricollega() { ricollegaOra_ = true; }
    Statistiche statistiche() { std::lock_guard<std::mutex> l(lucchetto_); return st_; }

private:
    struct Pezzo { Dati dati; bool salto; double arrivo; };
    void ricevi();
    void svuota();
    void metti(Dati d, double t);
    void riceviImtap();

    const std::string ip_;
    const uint16_t porta_;
    const bool fisso_;
    std::mutex lucchetto_;
    Statistiche st_;
    std::mutex mcoda_;
    std::condition_variable coda_;
    std::deque<Pezzo> pezzi_;
    size_t arretrato_ = 0;
    std::optional<double> inLavoro_;   // ora di arrivo del pezzo che si sta decodificando
    bool cercaSPS_ = true, salto_ = false;
    std::atomic<bool> imtap_{ false }, ricollegaOra_{ false };
    std::string imtapIndirizzo_ = "auto";            // protetto da lucchetto_
    bool codaTap_ = false, flussoH265_ = false;      // protetti da mcoda_: i pezzi in coda vengono da IM-TAP
};
