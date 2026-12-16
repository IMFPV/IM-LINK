// Impostazioni dell'uscita (OBS, secondo schermo, registrazione, replay), come in IM-LINK Mac. Salvate tra un avvio e l'altro
// in %APPDATA%\IM-LINK Win\settings.ini. La finestra per il pilota resta col video grezzo, salvo "Output".
#pragma once
#include <string>

struct Impostazioni {
    int stab = 0;                    // 0 spenta, 1 subito (Instant), 2 morbida (Smooth)
    double intensita = 0.5;          // 0…1
    bool fisheye = false;
    double campoLente = 155;         // gradi, diagonale (O3/O4 ~155°)
    double zoom = 1;                 // 1…2
    int formato = 0;                 // 0 4:3, 1 16:9, 2 9:16, 3 1:1
    double inquadratura = 0;         // -1 (sinistra) … +1 (destra)
    bool logo = false, logoMio = false;
    std::wstring logoFile, logoNome; // copia in %APPDATA%; nome originale da mostrare
    double logoDim = 1;              // 0,5…2
    int angoloLogo = 1;              // 0 alto sx, 1 alto dx, 2 basso sx, 3 basso dx
    double luminosita = 0, contrasto = 1, saturazione = 1;
    std::wstring lut;                // file .cube; vuoto = nessuna
    double lutForza = 1;
    int registra = 0;                // 0 uscita, 1 originale dei goggles, 2 entrambi, 3 finestra intera
    bool replay = true;
    bool mostraUscita = false;       // la finestra mostra l'uscita invece del video grezzo
    bool obs = true;                 // uscita a OBS e ad altri programmi con Spout (nome "Goggles")
    std::wstring hdmiSchermo;        // nome dello schermo esterno; vuoto = spento
    bool hdmiUscita = true;          // true: uscita elaborata; false: video grezzo
    // sorgente video: liveview DJI oppure IM-TAP (flusso H.264/H.265 su TCP dai goggles con IM-TAP)
    bool imtap = false;
    std::string imtapIndirizzo = "auto";   // "auto" (cavo, Wi-Fi dei goggles, adb) o "HOST:PORTA"
    // diretta (la chiave NON è qui: sta nel Gestione credenziali di Windows)
    int servizio = 0;                // 0 YouTube, 1 Twitch, 2 Facebook, 3 Custom
    int kbit = 6000;                 // 3000, 4500, 6000, 9000
    std::wstring serverMio;          // server per "Custom"
    std::wstring mic;                // identificativo del microfono; vuoto = spento
    double micVol = 1, musicaVol = 0.3;
    std::wstring musica;             // file audio; vuoto = spenta

    static Impostazioni carica();
    void salva() const;
    static std::wstring cartella();  // %APPDATA%\IM-LINK Win, creata se manca
};

inline void dimensioni(int formato, int &w, int &h) {
    static const int d[4][2] = { { 1440, 1080 }, { 1920, 1080 }, { 1080, 1920 }, { 1080, 1080 } };
    const int f = formato >= 0 && formato < 4 ? formato : 0;
    w = d[f][0]; h = d[f][1];
}

inline const wchar_t *nomeFormato(int f) {
    static const wchar_t *n[4] = { L"4:3 (original)", L"16:9 (YouTube)", L"9:16 (Reels, vertical)", L"1:1 (square)" };
    return n[f >= 0 && f < 4 ? f : 0];
}
