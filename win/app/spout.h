// Uscita per OBS e altri programmi video con Spout (l'equivalente Windows di Syphon su IM-LINK Mac).
// Pubblica l'uscita elaborata col nome "Goggles"; in OBS serve il plugin "Spout2 plugin for OBS".
// Spout2 (BSD 2 clausole, Lynn Jarvis) è in win/terzi/scaricati. Si usa solo dal thread del disegno.
#pragma once
#include <d3d11.h>

class Spout {
public:
    ~Spout() { chiudi(); }
    bool apri(ID3D11Device *dev);                 // dopo ogni (ri)apertura della scheda video
    void chiudi();
    void invia(ID3D11Texture2D *t);               // una nuova immagine d'uscita (BGRA)
    void ferma();                                 // smette di pubblicare (OBS spento nel pannello)
    bool attivo() const { return inviato_; }
    bool fallito() const { return fallito_; }     // la scheda video non condivide le immagini (macchine virtuali)
private:
    void *sx_ = nullptr;                          // spoutDX (tenuto fuori dall'intestazione)
    bool inviato_ = false, fallito_ = false;
    unsigned long long riprova_ = 0;              // dopo un errore si riprova ogni 2 s, non a ogni immagine
};
