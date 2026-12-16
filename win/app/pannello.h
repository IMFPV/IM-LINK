// Pannello laterale come IM-LINK Mac (310 punti a destra): comandi, registrazione, diretta, OBS, stabilizzazione,
// lente e inquadratura, colore, logo, secondo schermo. Disegnato con GDI in un'immagine che il thread del
// disegno mette a schermo; i clic arrivano dalla finestra. Si usa solo dal thread della finestra.
#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "impostazioni.h"
#include "schermo.h"

class Pannello {
public:
    enum Azione { nulla = 0, cambiate = 1, rec = 2, replay = 4, intero = 8, ridisegna = 16, vai = 32, chiave = 64,
                  rallenty = 128,
    };
    static int larghezza(int dpi) { return MulDiv(310, dpi, 96); }
    Impostazioni imp;
    bool registrando = false;
    int provaScorri = 0;                              // solo prove: scorrimento iniziale (px)
    bool rallentando = false;                    // per la scritta del pulsante
    int secondi = 0;
    std::vector<std::wstring> schermi;           // schermi esterni collegati (nomi), dalla finestra
    std::vector<std::pair<std::wstring, std::wstring>> microfoni;   // (identificativo, nome)
    bool inDiretta = false, inOnda = false;      // diretta avviata / trasmette davvero
    std::wstring statoDiretta = L"Off";
    float livello = 0;                           // audio della diretta, 0…1
    Cartello disegna(int w, int h, int dpi);
    /// Mouse nelle coordinate del pannello. ruota: scatti della rotella (WM_MOUSEWHEEL). Ritorna Azione.
    int mouse(HWND f, UINT msg, int x, int y, int ruota = 0);

private:
    enum Id {
        kRec, kSalva, kRaw, kOut, kIntero, kRegistra, kReplay, kStab, kIntensita, kFish, kCampo, kZoom, kFormato,
        kInquadra, kLum, kCon, kSat, kAzzera, kLut, kLutForza, kLogo, kAngolo, kLogoImg, kLogoDim, kObs, kHdmi,
        kHdmiSorgente, kVai, kSorgente, kTapIndirizzo, kServizio, kChiave, kQualita, kMic, kMicVol, kMusica, kMusicaVol,
        kRallenty, kLogoScegli,
    };
    enum Tipo { pulsante, casella, tendina, cursore };
    struct Zona { Id id; Tipo tipo; RECT r; bool attivo; };
    bool attivo(Id id) const;
    double valore(Id id, double &min, double &max) const;
    void metti(Id id, double v);
    std::vector<std::wstring> voci(Id id) const;
    int scelta(Id id) const;
    int scegli(HWND f, Id id, int k);            // ritorna Azione
    void cursoreA(const Zona &z, int x);
    std::wstring scegliFile(HWND f, int tipo);   // 0 LUT, 1 immagine, 2 audio

    std::vector<Zona> zone_;
    int scorri_ = 0, alto_ = 0, h_ = 0, dpi_ = 96;
    int preso_ = -1;                             // cursore che si sta trascinando
};
