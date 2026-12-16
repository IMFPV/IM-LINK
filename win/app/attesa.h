// Schermata d'attesa come IM-LINK Mac (Animazione.swift e Apertura.swift): logo IMFPV, "IM-LINK Win",
// versione, disegno animato goggles → PC (Wi-Fi o cavo), titolo e spiegazione.
// All'avvio l'apertura: compare il logo, arriva "IM-LINK" e poi "Win", il logo va al suo posto (2,8 s).
// Disegnata con GDI+ (parte di Windows), solo mentre non c'è video. Si usa dal thread del disegno.
#pragma once
#include <windows.h>
#include <string>
#include "schermo.h"

namespace attesa {
constexpr double kApertura = 2.8;             // durata dell'apertura (s)
enum Modo { cerca = 0, wifi = 1, cavo = 2 };   // cerca: nessun collegamento, mostra i due modi a turno

struct Testi {
    std::wstring titolo, aiuto, avviso, tasti;
    COLORREF colore = RGB(255, 255, 255);
};

bool avvia();                                 // GDI+ (una volta, dal thread della finestra)
void chiudi();
/// tScena: secondi da quando la scena è visibile; tAp: secondi dall'avvio dell'apertura (>= kApertura + 0.6: finita).
Cartello disegna(int w, int h, int dpi, const Testi &t, Modo modo, double tScena, double tAp);
}
