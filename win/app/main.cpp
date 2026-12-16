// IM-LINK Win — finestra, pannello, stato del collegamento, schermo intero.
// Tasti: F, F11 o doppio clic schermo intero; D pannello e dati; U video grezzo / uscita; R registra;
// S salva il replay; Esc esce dallo schermo intero.
// Prove: "IM-LINK Win.exe" --goggles 127.0.0.1:9003 [--prova SECONDI FILE]  (scrive FILE e FILE.bmp)
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <commdlg.h>
#include <timeapi.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "attesa.h"
#include "avvisi.h"
#include "chiavi.h"
#include "decoder.h"
#include "diretta.h"
#include "impostazioni.h"
#include "pannello.h"
#include "registratore.h"
#include "regfinestra.h"
#include "regnativo.h"
#include "ricevitore.h"
#include "rivedi.h"
#include "schermo.h"
#include "spout.h"
#include "tempo.h"
#include "versione.h"
extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/frame.h>
}

namespace {

constexpr wchar_t kTitolo[] = L"IM-LINK Win " IML_VERSIONE_W;
constexpr COLORREF kGiallo = RGB(0xfe, 0xd4, 0x01), kVerde = RGB(0x32, 0xd7, 0x4b), kRosso = RGB(0xff, 0x45, 0x3a),
                   kArancio = RGB(0xff, 0x9f, 0x0a), kBianco = RGB(255, 255, 255), kGrigio = RGB(0xa0, 0xa0, 0xa0);
constexpr UINT kErrore = WM_APP + 1, kFineProva = WM_APP + 2, kImpostaCavo = WM_APP + 3, kEsternoLibero = WM_APP + 4,
               kDirettaFallita = WM_APP + 5;
constexpr UINT_PTR kOrologio = 1;

// --- dati scambiati fra i thread

HWND g_finestra;
HANDLE g_sveglia;                        // c'è qualcosa da ridisegnare
std::atomic<int> g_w{ 0 }, g_h{ 0 }, g_dpi{ 96 };
std::atomic<bool> g_barra{ true }, g_intero{ false }, g_fine{ false };   // g_barra: pannello e dati (D)
std::atomic<uint64_t> g_decodificate{ 0 };
// Indirizzo del cavo: 0 = da chiedere, 1 = Windows sta chiedendo il permesso, 2 = rifiutato o non riuscito (tasto C)
std::atomic<int> g_permesso{ 0 };
Registratore g_regU("volo", true);       // uscita elaborata, con il replay
Registratore g_regO("originale", false); // originale dei goggles (se scelto in "R records")
RegFinestra g_regF;                     // "Whole window (with panel)"
Rallenty g_rallenty;                     // tasto M: ultimi 10 s al rallentatore
std::mutex g_mRivedi;                    // ultima immagine rivista (ultimi secondi), non ancora a schermo
AVFrame *g_rivedi = nullptr;
bool rivediAttivo() { return g_rallenty.attivo(); }
void consegnaRivedi(const AVFrame *f) {
    {
        std::lock_guard<std::mutex> l(g_mRivedi);
        av_frame_unref(g_rivedi);
        if (av_frame_ref(g_rivedi, f) < 0) return;
    }
    SetEvent(g_sveglia);
}
RegNativo g_regN;                        // IM-TAP: originale copiato senza ricompressione
std::atomic<double> g_nascondiFino{ 0 }; // ricollegamento chiesto: lo schermo resta sull'ultima immagine buona
Ricevitore *g_rx = nullptr;
bool g_tapProva = false;                 // solo prove: --imtap HOST:PORTA
std::string g_tapIndirizzo;
Diretta g_diretta;                       // diretta RTMP (uscita + audio)
ImpAudio audioDa(const Impostazioni &i) { return ImpAudio{ i.mic, i.micVol, i.musica, i.musicaVol }; }



std::mutex g_mImp;                       // impostazioni: le cambia il pannello, le usa il disegno
Impostazioni g_imp;
std::atomic<int> g_impVer{ 0 };
std::mutex g_mPan;                       // immagine del pannello pronta per lo schermo
Cartello g_cartPan;
bool g_panNuovo = false;

std::atomic<HWND> g_esterno{ nullptr };  // finestra sul secondo schermo voluta (la crea la finestra, la usa il disegno)

std::mutex g_mImmagine;                  // ultima immagine decodificata, non ancora a schermo
AVFrame *g_immagine = nullptr;
double g_arrivo = 0;

double g_prova = 0;                      // solo prove: durata in secondi
bool g_provaApertura = false;            // solo prove: apertura anche con --prova
bool g_hdmiProva = false;                // solo prove: lo schermo principale conta come "secondo schermo"
std::wstring g_provaFile;

// --- scritte (GDI): si rifanno solo quando cambiano

struct Scritte {
    Stato stato = Stato::senzaRete;
    Cavo cavo = Cavo::nessuno;
    int permesso = 0;
    bool rec = false;
    std::wstring testo, avviso;
    bool persiTanti = false;
    int w = 0, h = 0, dpi = 96;
    std::wstring tap;                    // IM-TAP: indirizzo provato; vuoto = liveview DJI
    bool operator==(const Scritte &o) const {
        return tap == o.tap && stato == o.stato && rec == o.rec && avviso == o.avviso && cavo == o.cavo && permesso == o.permesso && testo == o.testo && persiTanti == o.persiTanti && w == o.w && h == o.h && dpi == o.dpi;
    }
};

// Striscia dei dati sotto il video, come IM-LINK Mac.
struct Striscia {
    COLORREF colore = 0;
    std::wstring stato, valori[8], avviso;
    bool persiTanti = false;
    int w = 0, h = 0, dpi = 96;
    bool operator==(const Striscia &o) const {
        for (int i = 0; i < 8; i++) if (valori[i] != o.valori[i]) return false;
        return colore == o.colore && stato == o.stato && avviso == o.avviso && persiTanti == o.persiTanti && w == o.w && h == o.h && dpi == o.dpi;
    }
};

void rigaDiTesto(HDC dc, RECT r, const wchar_t *t, int altezza, int peso, COLORREF c, UINT come) {
    HFONT f = CreateFontW(-altezza, 0, 0, 0, peso, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
    HGDIOBJ v = SelectObject(dc, f);
    SetTextColor(dc, c);
    DrawTextW(dc, t, -1, &r, come | DT_NOPREFIX);
    SelectObject(dc, v);
    DeleteObject(f);
}

/// Titolo e spiegazione della schermata d'attesa secondo lo stato del collegamento.
attesa::Testi testiAttesa(const Scritte &s) {
    attesa::Testi x;
    x.colore = kGiallo;
    if (!s.tap.empty() && s.stato == Stato::senzaRete) {
        x.colore = kRosso;
        x.titolo = L"Waiting for the IM-TAP stream";
        x.aiuto = L"IM-TAP must be running on the goggles. Address “Auto” tries the USB-C cable (192.168.60.2:5901), "
                  L"the goggles’ Wi-Fi (192.168.2.1:5901) and adb (127.0.0.1:5901: needs adb.exe, the app runs adb forward by itself). "
                  L"To go back to the normal DJI video choose Video source › DJI liveview in the panel.\n\nNo stream on " + s.tap;
    } else if (!s.tap.empty() && s.stato == Stato::attesa) {
        x.titolo = L"IM-TAP connected: waiting for video…";
        x.aiuto = L"The goggles’ IM-TAP answered. The picture starts with the next key frame.";
    } else if (s.cavo == Cavo::senzaIndirizzo) {
        x.titolo = L"USB cable found: setting it up";
        x.aiuto = s.permesso == 2
            ? L"The PC needs the address 192.168.60.1 on the goggles’ cable connection, and Windows must allow it. "
              L"Press C to try again (Windows asks for permission: choose Yes). It is needed only once."
            : L"The PC needs the address 192.168.60.1 on the goggles’ cable connection. Windows asks for permission "
              L"(only the first time): choose Yes.";
    } else if (s.stato == Stato::senzaRete) {
        x.colore = kBianco;
        x.titolo = L"Connect the goggles: Wi‑Fi or USB‑C cable";
        x.aiuto = L"Turn on Share Liveview to Mobile Device via Wi‑Fi on the goggles, then choose the "
                  L"DJI‑GOGGLES3‑… network from the Windows Wi‑Fi menu. Or plug in a USB‑C data cable and turn on "
                  L"Settings › About › OTG Wired Connection to Computer. The video starts by itself.";
    } else if (s.stato == Stato::attesa) {
        x.titolo = L"Waiting for video from the goggles…";
        x.aiuto = L"Make sure the drone is on and DJI Fly is closed on your phone. If Windows Firewall asks, choose Allow.";
    } else {
        x.titolo = L"The goggles answer but send no video";
        x.aiuto = L"Turn Share Liveview off and on again on the goggles, then reconnect the Wi‑Fi.";
    }
    x.avviso = s.avviso;
    x.tasti = L"IMFPV  ·  F full screen  ·  D panel  ·  U raw / output  ·  R record  ·  S save replay  ·  M slow-mo";
    return x;
}

Cartello scriviStriscia(const Striscia &s) {
    Cartello c;
    BITMAPINFO bi = {};
    bi.bmiHeader = { sizeof(BITMAPINFOHEADER), s.w, -s.h, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
    void *px = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &px, nullptr, 0);
    if (!b) { DeleteDC(dc); return c; }
    HGDIOBJ v = SelectObject(dc, b);
    SetBkMode(dc, TRANSPARENT);
    const auto k = [&](int n) { return MulDiv(n, s.dpi, 96); };
    RECT tutto = { 0, 0, s.w, s.h };
    HBRUSH sfondo = CreateSolidBrush(RGB(33, 33, 33));
    FillRect(dc, &tutto, sfondo);
    DeleteObject(sfondo);
    RECT bordo = { 0, 0, s.w, 1 };
    HBRUSH bl = CreateSolidBrush(RGB(55, 55, 57));
    FillRect(dc, &bordo, bl);
    DeleteObject(bl);
    HBRUSH p = CreateSolidBrush(s.colore);
    HGDIOBJ vp = SelectObject(dc, p), vn = SelectObject(dc, GetStockObject(NULL_PEN));
    const int d = k(10), y = (s.h - d) / 2;
    Ellipse(dc, k(16), y, k(16) + d, y + d);
    SelectObject(dc, vn); SelectObject(dc, vp); DeleteObject(p);
    // a destra l'avviso del momento; i dati spariscono prima di sovrapporsi, dagli ultimi
    int destra = s.w - k(16);
    if (!s.avviso.empty()) {
        HFONT f = CreateFontW(-k(13), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        HGDIOBJ vf = SelectObject(dc, f);
        SIZE z;
        GetTextExtentPoint32W(dc, s.avviso.c_str(), int(s.avviso.size()), &z);
        SelectObject(dc, vf);
        DeleteObject(f);
        const int largo = std::min<int>(z.cx, s.w - k(260));
        rigaDiTesto(dc, { destra - largo, 0, destra, s.h }, s.avviso.c_str(), k(13), FW_SEMIBOLD, kGiallo, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
        destra -= largo + k(16);
    }
    rigaDiTesto(dc, { k(34), 0, k(16) + k(205), s.h }, s.stato.c_str(), k(13), FW_SEMIBOLD, kBianco, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    static const wchar_t *voci[8] = { L"Bitrate", L"Frame rate", L"Lost", L"Live", L"Delay (PC)", L"OBS", L"Replay", L"Stabilizer" };
    int x = k(16) + k(205) + k(11);
    for (int i = 0; i < 8; i++) {
        const int l = k(i == 3 || i == 5 ? 84 : i == 0 || i == 4 ? 78 : 64);
        if (x + l > destra) break;
        rigaDiTesto(dc, { x, s.h / 2 - k(16), x + l, s.h / 2 - k(2) }, voci[i], k(10), FW_NORMAL, kGrigio, DT_SINGLELINE | DT_BOTTOM);
        rigaDiTesto(dc, { x, s.h / 2, x + l, s.h / 2 + k(17) }, s.valori[i].c_str(), k(12), FW_SEMIBOLD,
                    i == 2 && s.persiTanti ? kArancio : kBianco, DT_SINGLELINE | DT_TOP);
        x += l + k(11);
    }
    GdiFlush();
    c.w = s.w; c.h = s.h;
    c.px.assign(static_cast<uint32_t *>(px), static_cast<uint32_t *>(px) + size_t(s.w) * s.h);
    SelectObject(dc, v);
    DeleteObject(b);
    DeleteDC(dc);
    return c;
}

// --- prove

void salvaBmp(const std::wstring &nome, const Cartello &c) {
    FILE *f = _wfopen(nome.c_str(), L"wb");
    if (!f) return;
    const DWORD n = DWORD(c.px.size() * 4);
    BITMAPFILEHEADER a = { 0x4d42, DWORD(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)) + n, 0, 0,
                           sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) };
    BITMAPINFOHEADER b = { sizeof b, c.w, -c.h, 1, 32, BI_RGB, n, 0, 0, 0, 0 };
    fwrite(&a, sizeof a, 1, f); fwrite(&b, sizeof b, 1, f); fwrite(c.px.data(), 4, c.px.size(), f);
    fclose(f);
}

struct Misure { std::vector<double> schermo, decodifica; std::mutex m; } g_misure;

double quantile(std::vector<double> v, double q) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, size_t(q * double(v.size())))];
}

void scriviProva(const Statistiche &s, uint64_t disegnate, double durata, int vw, int vh) {
    FILE *f = _wfopen(g_provaFile.c_str(), L"w");
    if (!f) return;
    std::lock_guard<std::mutex> l(g_misure.m);
    const auto &r = g_misure.schermo, &d = g_misure.decodifica;
    fprintf(f, "stato %d, video %dx%d, durata %.1f s\n", int(s.stato), vw, vh, durata);
    fprintf(f, "pacchetti %llu, persi %llu, salti %llu, %.1f MB\n", (unsigned long long)s.ricevuti,
            (unsigned long long)s.persi, (unsigned long long)s.salti, double(s.byte) / 1e6);
    fprintf(f, "immagini decodificate %llu, a schermo %llu\n", (unsigned long long)g_decodificate.load(), (unsigned long long)disegnate);
    fprintf(f, "ritardo pacchetto-schermo ms: mediana %.1f  95%% %.1f  max %.1f\n", quantile(r, .5) * 1e3, quantile(r, .95) * 1e3, quantile(r, 1) * 1e3);
    fprintf(f, "tempo di decodifica per immagine ms: mediana %.1f  95%% %.1f\n", quantile(d, .5) * 1e3, quantile(d, .95) * 1e3);
    fclose(f);
}

// --- thread del disegno

// Ogni immagine d'uscita (thread del disegno). Mentre si rivedono gli ultimi secondi la diretta riceve le loro
// immagini; la registrazione dell'uscita, se è accesa, le riceve al ritmo del dal vivo (così il file non cambia
// velocità), altrimenti il replay continua a riempirsi dal vivo.
AVFrame *g_rivUltima = nullptr;          // ultima immagine rivista (thread del disegno)
void prodotta(AVFrame *o, double t) {
    if (rivediAttivo()) {
        if (!g_regU.vuoleRegistrare()) g_regU.immagine(o, t);
        else if (g_rivUltima && g_rivUltima->buf[0]) g_regU.immagine(g_rivUltima, t);
        return;
    }
    g_regU.immagine(o, t);
    g_diretta.aggiungi(o);
}

void disegno(Ricevitore *rx) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    g_rivUltima = av_frame_alloc();
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);       // WIC, per il logo
    Schermo schermo;
    HRESULT hr = schermo.apri(g_finestra);
    if (FAILED(hr)) { PostMessageW(g_finestra, kErrore, WPARAM(hr), 0); return; }
    schermo.uscita().prodotta = prodotta;
    Spout spout;
    spout.apri(schermo.dispositivo());
    HWND esterno = nullptr;                              // finestra del secondo schermo in uso

    AVFrame *f = av_frame_alloc();
    Striscia fattaS;
    std::wstring valori[8];
    bool persiTanti = false;
    const double via = adesso();
    double primaConto = via, ritardo = 0;
    uint64_t primaByte = 0, primaImm = 0, disegnate = 0, salti = 0;
    Stato stato = Stato::senzaRete;
    int vw = 0, vh = 0, ver = -1;
    Impostazioni imp;

    // apertura all'avvio (non nelle prove, salvo --prova-apertura, né con le animazioni di Windows spente)
    BOOL animazioni = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animazioni, 0);
    double aperturaDa = (g_prova == 0 || g_provaApertura) && animazioni ? adesso() : -1, scenaDa = -1;
    DWORD attendi = 100;
    while (!g_fine) {
        WaitForSingleObject(g_sveglia, attendi);
        attendi = 100;
        if (g_fine) break;
        if (g_impVer != ver) {
            std::lock_guard<std::mutex> l(g_mImp);
            ver = g_impVer;
            imp = g_imp;
            schermo.uscita().imposta(imp);
        }
        {
            std::lock_guard<std::mutex> l(g_mPan);
            if (g_panNuovo) { schermo.caricaCartello(2, g_cartPan); g_panNuovo = false; }
        }
        const Statistiche s = rx->statistiche();
        if (s.salti != salti) { salti = s.salti; schermo.uscita().azzera(); }   // nuova sessione: si riparte da capo
        double ora = adesso();
        const double dt = ora - primaConto;
        if (dt >= 0.5) {
            const uint64_t im = g_decodificate;
            const uint64_t tot = s.persi + s.ricevuti;
            const double perc = tot ? double(s.persi) * 100 / double(tot) : 0;
            const bool v = s.stato == Stato::video;
            wchar_t t[64];
            swprintf(t, 64, L"%.1f Mbit/s", double(s.byte - primaByte) * 8 / dt / 1e6); valori[0] = v ? t : L"—";
            swprintf(t, 64, L"%.0f fps", double(im - primaImm) / dt); valori[1] = v ? t : L"—";
            swprintf(t, 64, L"%.2f%%", perc); valori[2] = t;
            const Diretta::Stato ds = g_diretta.stato();
            swprintf(t, 64, L"%.1f Mbit/s", ds.mbit); valori[3] = !ds.attiva ? L"off" : ds.inOnda ? t : ds.testo;
            swprintf(t, 64, L"%.0f ms", ritardo * 1e3); valori[4] = v ? t : L"—";
            valori[5] = !imp.obs ? L"off" : spout.attivo() ? L"Spout on" : spout.fallito() ? L"not available" : L"—";
            swprintf(t, 64, L"%.0f s", g_regU.stato().replay); valori[6] = imp.replay ? t : L"off";
            swprintf(t, 64, L"%.1f ms", schermo.uscita().msAnalisi); valori[7] = imp.stab ? t : L"off";
            persiTanti = perc > 1;
            primaConto = ora; primaByte = s.byte; primaImm = im;
        }
        // Schermo acceso e PC sveglio solo mentre arriva il video.
        if ((s.stato == Stato::video) != (stato == Stato::video))
            SetThreadExecutionState(ES_CONTINUOUS | (s.stato == Stato::video ? ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : 0));
        stato = s.stato;
        // Cavo senza indirizzo: Windows chiede il permesso una volta sola (se si rifiuta, tasto C).
        int zero = 0;
        if (s.cavo == Cavo::senzaIndirizzo && g_permesso.compare_exchange_strong(zero, 1))
            PostMessageW(g_finestra, kImpostaCavo, WPARAM(s.cavoIndice), 0);

        bool nuova = false;
        double arrivo = 0;
        {
            std::lock_guard<std::mutex> l(g_mImmagine);
            if (g_immagine->buf[0]) {
                av_frame_unref(f);
                av_frame_move_ref(f, g_immagine);
                arrivo = g_arrivo;
                nuova = true;
            }
        }
        const bool riv = rivediAttivo();
        bool nuovaR = false;
        {
            std::lock_guard<std::mutex> l(g_mRivedi);
            if (g_rivedi->buf[0]) { av_frame_unref(g_rivUltima); av_frame_move_ref(g_rivUltima, g_rivedi); nuovaR = true; }
        }
        // secondo schermo: la finestra la crea e la sposta il thread della finestra, qui si disegna
        if (HWND v = g_esterno; v != esterno) {
            if (esterno) { schermo.chiudiEsterno(); PostMessageW(g_finestra, kEsternoLibero, WPARAM(esterno), 0); }
            esterno = v;
            if (esterno && FAILED(schermo.apriEsterno(esterno))) schermo.chiudiEsterno();
        }
        if (nuova && !riv) { vw = f->width; vh = f->height; schermo.carica(f); }
        if (nuovaR) {                                    // immagine rivista: al posto del dal vivo
            schermo.carica(g_rivUltima);
            if (imp.obs) spout.invia(schermo.grezzoBGRA());
            g_diretta.aggiungi(g_rivUltima);
        } else if (nuova && riv && !vw) { vw = f->width; vh = f->height; }
        const int w = g_w, h = g_h, dpi = g_dpi;
        if (w < 1 || h < 1) {                            // finestra ridotta a icona: il secondo schermo continua
            if (nuova && esterno) {
                if (imp.hdmiUscita || imp.obs || g_regU.serve() || g_diretta.attiva()) {
                    schermo.uscita().elabora(f, arrivo);
                    if (imp.obs && !riv) spout.invia(schermo.uscita().tessitura());
                }
            }
            if ((nuova || nuovaR) && esterno) schermo.disegnaEsterno(imp.hdmiUscita && !riv);
            continue;
        }

        // l'uscita si calcola solo se serve: finestra in "Output", OBS, secondo schermo, registrazione o replay
        const bool serveUscita = nuova && (imp.mostraUscita || imp.obs || (esterno && imp.hdmiUscita) || g_regU.serve() ||
                                           g_diretta.attiva());
        if (!imp.obs) spout.ferma();
        if (serveUscita && imp.mostraUscita && !riv) {
            schermo.uscita().elabora(f, arrivo);
            if (imp.obs) spout.invia(schermo.uscita().tessitura());
        }

        // disposizione: video a sinistra, pannello a destra, dati sotto il video
        const bool pannello = g_barra;
        const int pw = pannello ? std::min(w, Pannello::larghezza(dpi)) : 0;
        const std::wstring avv = avvisoAttuale();
        const int sh = pannello || !avv.empty() ? std::min(h, MulDiv(52, dpi, 96)) : 0;
        const RECT area = { 0, 0, w - pw, pannello ? h - sh : h };
        const RECT rStriscia = { 0, h - sh, w - pw, h };

        const bool video = stato == Stato::video && vw;
        const Stato mostra = video ? Stato::video : stato == Stato::video ? Stato::attesa : stato;
        std::vector<Strato> strati;
        if (video) {
            strati.push_back({ imp.mostraUscita && !riv ? Strato::uscita : Strato::grezzo, 0, area });
            aperturaDa = -1;                                 // col video l'apertura si interrompe
            scenaDa = -1;
        } else if (area.right > 0 && area.bottom > 0) {
            Scritte q{ mostra, s.cavo, g_permesso, false, L"", L"", false, int(area.right), int(area.bottom), dpi,
                       s.imtap ? std::wstring(s.imtapDove.begin(), s.imtapDove.end()) : std::wstring() };
            // schermata animata (come il Mac): si ridisegna a ogni giro, solo mentre non c'è video
            const double tAp = aperturaDa < 0 ? -1 : ora - aperturaDa;
            if (tAp >= attesa::kApertura + 0.6) aperturaDa = -1;
            const bool inApertura = tAp >= 0 && tAp < attesa::kApertura;
            if (!inApertura && scenaDa < 0) scenaDa = ora;
            const attesa::Modo modo = s.stato == Stato::senzaRete ? attesa::cerca : s.usb || s.imtap ? attesa::cavo : attesa::wifi;
            schermo.caricaCartello(0, attesa::disegna(q.w, q.h, dpi, testiAttesa(q), modo, inApertura ? 0 : ora - scenaDa, tAp));
            strati.push_back({ Strato::cartello, 0, area });
            attendi = inApertura ? 16 : 33;
        }
        if (sh > 0 && rStriscia.right > 0) {
            const Registratore::Stato ru = g_regU.stato(), ro = g_regO.stato();
            const Registratore::Stato rf = g_regF.reg.stato();
            const bool rec = ru.registra || ro.registra || rf.registra || g_regN.vuoleRegistrare();
            Striscia q;
            const std::wstring viaTap = L"IM-TAP " + std::wstring(s.codec.begin(), s.codec.end());
            const wchar_t *via2 = s.imtap ? viaTap.c_str() : s.usb ? L"USB cable" : L"Wi‑Fi";
            if (rec) {
                const int sec = int(std::max({ ru.secondi, ro.secondi, rf.secondi, g_regN.secondi() }));
                wchar_t t[64];
                swprintf(t, 64, L"REC %d:%02d · %ls", sec / 60, sec % 60, via2);
                q.stato = t; q.colore = kRosso;
            } else if (video) { q.stato = via2; q.colore = kVerde; }
            else if (stato == Stato::senzaRete) { q.stato = s.imtap ? L"IM-TAP: no stream" : L"Not connected"; q.colore = kRosso; }
            else { q.stato = L"Waiting for video"; q.colore = kArancio; }
            for (int i = 0; i < 8; i++) q.valori[i] = valori[i];
            q.avviso = avv; q.persiTanti = persiTanti;
            q.w = rStriscia.right; q.h = sh; q.dpi = dpi;
            if (!(q == fattaS)) { schermo.caricaCartello(1, scriviStriscia(q)); fattaS = q; }
            strati.push_back({ Strato::cartello, 1, rStriscia });
        }
        if (pw > 0) strati.push_back({ Strato::cartello, 2, RECT{ w - pw, 0, w, h } });

        const bool finita = g_prova > 0 && ora - via >= g_prova;
        const bool fotoFinestra = !finita && g_regF.tocca(ora);   // registrazione della finestra: 30 al secondo
        Cartello foto;
        hr = schermo.disegna(w, h, strati, finita || fotoFinestra ? &foto : nullptr);
        if (fotoFinestra && SUCCEEDED(hr)) g_regF.consegna(std::move(foto.px), foto.w, foto.h, ora);
        if (g_regF.vuoleRegistrare()) attendi = std::min<DWORD>(attendi, 15);
        ora = adesso();
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            // scheda video sparita (sospensione, aggiornamento del driver): si riapre
            spout.chiudi();
            hr = schermo.apri(g_finestra);
            if (FAILED(hr)) { PostMessageW(g_finestra, kErrore, WPARAM(hr), 0); break; }
            schermo.uscita().prodotta = prodotta;
            spout.apri(schermo.dispositivo());
            if (esterno && FAILED(schermo.apriEsterno(esterno))) schermo.chiudiEsterno();
            fattaS = {}; ver = -1;
            { std::lock_guard<std::mutex> l(g_mPan); g_panNuovo = true; }
            if (f->buf[0]) schermo.carica(f);
            SetEvent(g_sveglia);
            continue;
        }
        // con il video grezzo a schermo l'uscita si calcola dopo: il pilota non aspetta
        if (serveUscita && (!imp.mostraUscita || riv)) {
            schermo.uscita().elabora(f, arrivo);
            if (imp.obs && !riv) spout.invia(schermo.uscita().tessitura());
        }
        if ((nuova || nuovaR) && esterno) schermo.disegnaEsterno(imp.hdmiUscita && !riv);
        if (nuova && !riv) {
            const double r = ora - arrivo;
            ritardo = ritardo == 0 ? r : ritardo * 0.97 + r * 0.03;
            disegnate++;
            if (g_prova > 0) { std::lock_guard<std::mutex> l(g_misure.m); g_misure.schermo.push_back(r); }
        }
        if (finita) {
            scriviProva(s, disegnate, ora - via, vw, vh);
            salvaBmp(g_provaFile + L".bmp", foto);
            PostMessageW(g_finestra, kFineProva, 0, 0);
            break;
        }
    }
    av_frame_free(&f);
    av_frame_free(&g_rivUltima);
    spout.chiudi();
    schermo.chiudi();
    SetThreadExecutionState(ES_CONTINUOUS);
    CoUninitialize();
}

// --- finestra

Pannello g_pan;                          // solo thread della finestra
bool g_daSalvare = false;
int g_recMostrato = -1;

void aggiornaPannello() {
    if (!g_barra || g_w < 1 || g_h < 1) return;
    Cartello c = g_pan.disegna(std::min<int>(g_w, Pannello::larghezza(g_dpi)), g_h, g_dpi);
    {
        std::lock_guard<std::mutex> l(g_mPan);
        g_cartPan = std::move(c);
        g_panNuovo = true;
    }
    SetEvent(g_sveglia);
}

// --- secondo schermo (HDMI)

struct SchermoEst { std::wstring nome; RECT r; };

/// Nomi "veri" degli schermi (es. "DELL U2720Q"), dal registro dei collegamenti di Windows.
std::wstring nomeAmichevole(const wchar_t *dispositivo) {
    UINT32 np = 0, nm = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) != ERROR_SUCCESS) return L"";
    std::vector<DISPLAYCONFIG_PATH_INFO> pp(np);
    std::vector<DISPLAYCONFIG_MODE_INFO> mm(nm);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, pp.data(), &nm, mm.data(), nullptr) != ERROR_SUCCESS) return L"";
    for (UINT32 i = 0; i < np; i++) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME sn = {};
        sn.header = { DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof sn, pp[i].sourceInfo.adapterId, pp[i].sourceInfo.id };
        if (DisplayConfigGetDeviceInfo(&sn.header) != ERROR_SUCCESS || wcscmp(sn.viewGdiDeviceName, dispositivo) != 0) continue;
        DISPLAYCONFIG_TARGET_DEVICE_NAME tn = {};
        tn.header = { DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof tn, pp[i].targetInfo.adapterId, pp[i].targetInfo.id };
        if (DisplayConfigGetDeviceInfo(&tn.header) == ERROR_SUCCESS && tn.monitorFriendlyDeviceName[0]) return tn.monitorFriendlyDeviceName;
    }
    return L"";
}

/// Schermi collegati tranne quello dove sta la finestra di IM-LINK (come sul Mac).
std::vector<SchermoEst> schermiEsterni() {
    std::vector<std::pair<HMONITOR, RECT>> tutti;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT r, LPARAM p) -> BOOL {
        reinterpret_cast<std::vector<std::pair<HMONITOR, RECT>> *>(p)->push_back({ m, *r });
        return TRUE;
    }, LPARAM(&tutti));
    const HMONITOR mio = MonitorFromWindow(g_finestra, MONITOR_DEFAULTTONEAREST);
    std::vector<SchermoEst> v;
    int n = 1;
    for (const auto &[m, r] : tutti) {
        MONITORINFOEXW mi = {};
        mi.cbSize = sizeof mi;
        GetMonitorInfoW(m, &mi);
        std::wstring nome = nomeAmichevole(mi.szDevice);
        if (nome.empty()) nome = L"Screen " + std::to_wstring(n);
        n++;
        if (m == mio && !g_hdmiProva) continue;
        for (const SchermoEst &e : v) if (e.nome == nome) { nome += L" (" + std::wstring(mi.szDevice + 4) + L")"; break; }
        v.push_back({ nome, mi.rcMonitor });
    }
    return v;
}

LRESULT CALLBACK messaggiEsterno(HWND f, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_SETCURSOR: SetCursor(nullptr); return TRUE;            // niente freccia sopra il video
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: ValidateRect(f, nullptr); SetEvent(g_sveglia); return 0;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_CLOSE: return 0;                                         // si spegne dal pannello
    case WM_KEYDOWN: PostMessageW(g_finestra, m, w, l); return 0;
    }
    return DefWindowProcW(f, m, w, l);
}

HWND g_estFinestra = nullptr;            // solo thread della finestra

/// Apre, sposta o chiude la finestra del secondo schermo secondo il pannello e gli schermi collegati.
void aggiornaEsterno() {
    const std::vector<SchermoEst> v = schermiEsterni();
    std::vector<std::wstring> nomi;
    for (const SchermoEst &e : v) nomi.push_back(e.nome);
    if (g_hdmiProva) for (const SchermoEst &e : v) fprintf(stderr, "schermo: %ls\n", e.nome.c_str());
    if (nomi != g_pan.schermi) { g_pan.schermi = nomi; aggiornaPannello(); }
    const SchermoEst *scelto = nullptr;
    for (const SchermoEst &e : v) if (!g_pan.imp.hdmiSchermo.empty() && e.nome == g_pan.imp.hdmiSchermo) scelto = &e;
    if (!scelto) { g_esterno = nullptr; SetEvent(g_sveglia); return; }   // il disegno la libera (kEsternoLibero)
    const RECT &r = scelto->r;
    if (!g_estFinestra) {
        g_estFinestra = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"IMLINKEsterno", L"IM-LINK Win HDMI",
                                        WS_POPUP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                                        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!g_estFinestra) return;
    }
    SetWindowPos(g_estFinestra, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    g_esterno = g_estFinestra;
    SetEvent(g_sveglia);
}


void applica() {
    {
        std::lock_guard<std::mutex> l(g_mImp);
        g_imp = g_pan.imp;
        g_impVer++;
    }
    g_regU.replay(g_pan.imp.replay);
    if (g_rx && !g_tapProva && (g_pan.imp.imtap != g_rx->imtapAcceso() || g_pan.imp.imtapIndirizzo != g_tapIndirizzo)) {
        g_tapIndirizzo = g_pan.imp.imtapIndirizzo;
        g_rx->imtap(g_pan.imp.imtap, g_tapIndirizzo);
        Registratore::bitrate = g_pan.imp.imtap ? 50000000 : 20000000;
    }
    static ImpAudio audioPrima;
    if (const ImpAudio a = audioDa(g_pan.imp); a != audioPrima) { audioPrima = a; if (g_diretta.attiva()) g_diretta.audioCambiato(a); }
    g_daSalvare = true;                  // si scrive sul disco con calma (orologio), non a ogni passo del cursore
    aggiornaPannello();
    aggiornaEsterno();
}

void premiRec() {
    if (g_regU.vuoleRegistrare() || g_regO.vuoleRegistrare() || g_regN.vuoleRegistrare() || g_regF.vuoleRegistrare()) {
        g_regU.registra(false);
        g_regO.registra(false);
        g_regN.registra(false);
        g_regF.ferma();
        return;
    }
    const int r = g_pan.imp.registra;
    if (r == 3) { g_regF.avvia(); SetEvent(g_sveglia); return; }
    const bool tap = g_rx && g_rx->imtapAcceso();     // IM-TAP: l'originale è il flusso del drone copiato
    if (r == 0 || r == 2) g_regU.registra(true, true);
    if (r == 1 || r == 2) { if (tap) g_regN.registra(true); else g_regO.registra(true, r == 1); }
}

void premiReplay() {
    if (!g_pan.imp.replay) avviso(L"Replay is off: turn on “Keep the last 30 s” in the panel");
    else g_regU.salvaReplay();
}

/// Tasto M: replay al rallentatore degli ultimi 10 s (di nuovo M: dal vivo).
void premiRallenty() {
    if (g_rallenty.attivo()) { g_rallenty.ferma(); return; }
    if (!g_pan.imp.replay) { avviso(L"Slow-mo needs Replay: turn on “Keep the last 30 s” in the panel"); return; }
    auto c = std::make_unique<CopiaReplay>();
    if (!g_regU.ultimi(Rallenty::kSecondi, *c) || c->pacchetti.size() <= 10) { avviso(L"Nothing to replay yet"); return; }
    const int fps = c->fps;
    const double k = Rallenty::fattore(fps);
    g_rallenty.mostra = consegnaRivedi;
    g_rallenty.fine = [k, fps](int n, double d) {
        avviso(L"Live");
        if (g_prova > 0) fprintf(stderr, "rallentatore: %d immagini in %.1f s (%.1f fps mostrati), fattore %.0f, sorgente %d fps\n",
                                 n, d, n / std::max(d, 0.001), k, fps);
        SetEvent(g_sveglia);
    };
    if (!g_rallenty.avvia(std::move(c), k)) { avviso(L"Slow-mo is not available for this video"); return; }
    wchar_t t[120];
    swprintf(t, 120, L"SLOW-MO %.0f× (%d → %.0f fps)  ·  M = back to live", k, fps, fps / k);
    avviso(t);
}






void schermoIntero(HWND f) {
    static WINDOWPLACEMENT posto = { sizeof(WINDOWPLACEMENT) };
    const LONG_PTR stile = GetWindowLongPtrW(f, GWL_STYLE);
    if (!g_intero) {
        MONITORINFO m = { sizeof m };
        if (!GetWindowPlacement(f, &posto) ||
            !GetMonitorInfoW(MonitorFromWindow(f, MONITOR_DEFAULTTONEAREST), &m)) return;
        g_intero = true;
        g_barra = false;                         // a schermo intero solo il video (D lo rimostra)
        SetWindowLongPtrW(f, GWL_STYLE, stile & ~LONG_PTR(WS_OVERLAPPEDWINDOW));
        SetWindowPos(f, HWND_TOP, m.rcMonitor.left, m.rcMonitor.top, m.rcMonitor.right - m.rcMonitor.left,
                     m.rcMonitor.bottom - m.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        g_intero = false;
        g_barra = true;
        SetWindowLongPtrW(f, GWL_STYLE, stile | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(f, &posto);
        SetWindowPos(f, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
}

// --- diretta

std::string g_provaDiretta;              // solo prove: --prova-diretta URL (server locale, chiave finta)

std::string utf8(const std::wstring &w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string u(size_t(std::max(n, 1)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, u.data(), n, nullptr, nullptr);
    u.resize(size_t(std::max(n - 1, 0)));
    return u;
}

/// Finestrella per incollare la chiave (e, per "Custom", il server). La chiave non si mostra mai.
struct FinChiave { HWND server = nullptr, chiave = nullptr; int esito = 0; std::wstring srv; std::string k; };

LRESULT CALLBACK messaggiChiave(HWND f, UINT m, WPARAM w, LPARAM l) {
    auto *d = reinterpret_cast<FinChiave *>(GetWindowLongPtrW(f, GWLP_USERDATA));
    switch (m) {
    case WM_COMMAND:
        if (!d) break;
        if (LOWORD(w) == IDOK || LOWORD(w) == 3) {
            if (d->server) {
                wchar_t t[1024] = L"";
                GetWindowTextW(d->server, t, 1024);
                d->srv = t;
            }
            const int n = GetWindowTextLengthW(d->chiave);
            std::wstring k(size_t(n) + 1, L'\0');
            GetWindowTextW(d->chiave, k.data(), n + 1);
            k.resize(size_t(n));
            while (!k.empty() && iswspace(k.back())) k.pop_back();           // spazi copiati per sbaglio
            while (!k.empty() && iswspace(k.front())) k.erase(k.begin());
            d->k = utf8(k);
            SecureZeroMemory(k.data(), k.size() * sizeof(wchar_t));
            SetWindowTextW(d->chiave, L"");
            d->esito = LOWORD(w) == IDOK ? 1 : 2;                          // 2 = togli la chiave
            DestroyWindow(f);
        } else if (LOWORD(w) == IDCANCEL) DestroyWindow(f);
        return 0;
    case WM_CLOSE: DestroyWindow(f); return 0;
    case WM_CTLCOLORSTATIC: SetBkMode(HDC(w), TRANSPARENT); return LRESULT(GetSysColorBrush(COLOR_WINDOW));
    }
    return DefWindowProcW(f, m, w, l);
}

/// true se salvata o tolta
bool finestraChiave(HWND padre) {
    const int s = g_pan.imp.servizio;
    const bool mio = kServizi[s].server[0] == 0;
    const std::wstring nome = kServizi[s].nome;
    const bool ce = !chiavi::leggi(nome).empty();
    const int dpi = g_dpi;
    auto k = [dpi](int v) { return MulDiv(v, dpi, 96); };
    HFONT font = CreateFontW(-k(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    const int W = k(460), H = k(mio ? 230 : 170);
    RECT pr;
    GetWindowRect(padre, &pr);
    HWND f = CreateWindowExW(WS_EX_DLGMODALFRAME, L"IMLINKChiave", (L"Stream key — " + nome).c_str(),
                             WS_POPUP | WS_CAPTION | WS_SYSMENU, (pr.left + pr.right - W) / 2, (pr.top + pr.bottom - H) / 2,
                             W, H, padre, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!f) { DeleteObject(font); return false; }
    FinChiave d;
    SetWindowLongPtrW(f, GWLP_USERDATA, LONG_PTR(&d));
    RECT cr;
    GetClientRect(f, &cr);
    const int x = k(16), lw = cr.right - 2 * x;
    int y = k(14);
    auto testo = [&](const wchar_t *t, int a) {
        HWND h = CreateWindowExW(0, L"STATIC", t, WS_CHILD | WS_VISIBLE, x, y, lw, a, f, nullptr, nullptr, nullptr);
        SendMessageW(h, WM_SETFONT, WPARAM(font), TRUE);
        y += a;
    };
    auto campo = [&](DWORD stile) {
        HWND h = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | stile,
                                 x, y, lw, k(26), f, nullptr, nullptr, nullptr);
        SendMessageW(h, WM_SETFONT, WPARAM(font), TRUE);
        y += k(26) + k(10);
        return h;
    };
    if (mio) {
        testo(L"Server (rtmp:// or rtmps://):", k(20));
        d.server = campo(0);
        SetWindowTextW(d.server, g_pan.imp.serverMio.c_str());
    }
    testo(ce ? L"A key is saved. Paste a new one to replace it:" : L"Paste the stream key from your live page:", k(20));
    d.chiave = campo(ES_PASSWORD);
    SendMessageW(d.chiave, EM_SETCUEBANNER, TRUE, LPARAM(ce ? L"(saved key kept if left empty)" : L"stream key"));
    testo(L"Kept in Windows Credential Manager only.", k(20));
    y += k(8);
    const int bw = k(96), bh = k(28);
    auto bottone = [&](const wchar_t *t, int id, int bx, DWORD stile) {
        HWND h = CreateWindowExW(0, L"BUTTON", t, WS_CHILD | WS_VISIBLE | WS_TABSTOP | stile, bx, y, bw, bh, f,
                                 HMENU(INT_PTR(id)), nullptr, nullptr);
        SendMessageW(h, WM_SETFONT, WPARAM(font), TRUE);
    };
    bottone(L"Save", IDOK, cr.right - x - 2 * bw - k(8), BS_DEFPUSHBUTTON);
    bottone(L"Cancel", IDCANCEL, cr.right - x - bw, 0);
    if (ce) bottone(L"Remove key", 3, x, 0);
    EnableWindow(padre, FALSE);
    ShowWindow(f, SW_SHOW);
    SetFocus(mio && g_pan.imp.serverMio.empty() ? d.server : d.chiave);
    MSG m;
    while (IsWindow(f) && GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(f, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    EnableWindow(padre, TRUE);
    SetForegroundWindow(padre);
    DeleteObject(font);
    bool fatto = false;
    if (d.esito == 1) {
        if (mio) { g_pan.imp.serverMio = d.srv; g_daSalvare = true; fatto = true; }
        if (!d.k.empty()) {
            if (chiavi::scrivi(nome, d.k)) { avviso(L"Stream key saved for " + nome); fatto = true; }
            else MessageBoxW(padre, L"The key could not be saved in Windows Credential Manager.", kTitolo, MB_OK | MB_ICONERROR);
        }
    } else if (d.esito == 2) {
        chiavi::scrivi(nome, {});
        avviso(L"Stream key removed for " + nome);
        fatto = true;
    }
    SecureZeroMemory(d.k.data(), d.k.size());
    return fatto;
}

void premiVai(HWND f) {
    if (g_diretta.attiva()) {
        if (MessageBoxW(f, L"End the live stream?", kTitolo, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) g_diretta.ferma();
        return;
    }
    const Impostazioni &i = g_pan.imp;
    const std::wstring nome = kServizi[i.servizio].nome;
    std::string server = g_provaDiretta.empty() ? std::string(kServizi[i.servizio].server) : g_provaDiretta;
    if (server.empty()) server = utf8(i.serverMio);
    std::string chiave = g_provaDiretta.empty() ? chiavi::leggi(nome) : std::string();
    if (g_provaDiretta.empty() && (server.empty() || chiave.empty())) {
        if (!finestraChiave(f)) return;
        server = kServizi[i.servizio].server[0] ? std::string(kServizi[i.servizio].server) : utf8(g_pan.imp.serverMio);
        chiave = chiavi::leggi(nome);
        if (server.empty() || chiave.empty()) return;
    }
    if (server.rfind("rtmp://", 0) != 0 && server.rfind("rtmps://", 0) != 0) {
        MessageBoxW(f, L"The server must start with rtmp:// or rtmps://", kTitolo, MB_OK | MB_ICONWARNING);
        return;
    }
    if (g_provaDiretta.empty()) {
        wchar_t t[256];
        swprintf(t, 256, L"Go live on %ls at %g Mbit/s?\n\nEverything shown in Output goes out, with microphone and music if set.",
                 nome.c_str(), i.kbit / 1000.0);
        if (MessageBoxW(f, t, kTitolo, MB_OKCANCEL | MB_ICONQUESTION) != IDOK) { SecureZeroMemory(chiave.data(), chiave.size()); return; }
    }
    int w, h;
    dimensioni(i.formato, w, h);
    g_diretta.avvia(server, chiave, i.kbit, w, h, audioDa(i));
    SecureZeroMemory(chiave.data(), chiave.size());
}

/// Stato della diretta nel pannello; true se è cambiato.
bool statoDiretta() {
    const Diretta::Stato d = g_diretta.stato();
    std::wstring t = d.testo;
    if (d.inOnda) { wchar_t x[64]; swprintf(x, 64, L"● On air %d:%02d", d.secondi / 60, d.secondi % 60); t = x; }
    const float liv = d.attiva ? g_diretta.audio.picco() : 0.f;
    const bool cambiato = d.attiva != g_pan.inDiretta || d.inOnda != g_pan.inOnda || t != g_pan.statoDiretta ||
                          std::fabs(liv - g_pan.livello) > 0.01f;
    g_pan.inDiretta = d.attiva; g_pan.inOnda = d.inOnda; g_pan.statoDiretta = t; g_pan.livello = liv;
    return cambiato;
}

/// Dà al PC l'indirizzo 192.168.60.1 sulla scheda del cavo, con netsh da amministratore (Windows chiede il
/// permesso). Come New-NetIPAddress a mano: resta salvato per quella scheda. Per toglierlo, da amministratore:
/// netsh interface ipv4 set address name=NUMERO source=dhcp
void impostaCavo(HWND f, unsigned long indice) {
    std::thread([f, indice] {
        wchar_t p[160];
        swprintf(p, 160, L"interface ipv4 set address name=%lu source=static address=192.168.60.1 mask=255.255.255.0", indice);
        SHELLEXECUTEINFOW e = { sizeof e };
        e.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
        e.hwnd = f;
        e.lpVerb = L"runas";
        e.lpFile = L"netsh.exe";
        e.lpParameters = p;
        e.nShow = SW_HIDE;
        if (ShellExecuteExW(&e) && e.hProcess) {
            WaitForSingleObject(e.hProcess, 15000);
            CloseHandle(e.hProcess);
            Sleep(5000);           // il ricevitore controlla le schede ogni secondo
        }
        g_permesso = 2;            // se il cavo è pronto non si vede; se no compare "premi C"
        SetEvent(g_sveglia);
    }).detach();
}

LRESULT CALLBACK messaggi(HWND f, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_SIZE:
        g_w = LOWORD(l); g_h = HIWORD(l);
        aggiornaPannello();
        SetEvent(g_sveglia);
        return 0;
    case WM_TIMER: {
        // tempo della registrazione sul pulsante; impostazioni salvate se cambiate
        const Registratore::Stato ru = g_regU.stato(), ro = g_regO.stato();
        const bool rec = g_regU.vuoleRegistrare() || g_regO.vuoleRegistrare() || g_regN.vuoleRegistrare() || g_regF.vuoleRegistrare();
        const int sec = rec ? int(std::max({ ru.secondi, ro.secondi, g_regF.reg.stato().secondi, g_regN.secondi() })) : -1;
        // IM-TAP: il file originale aspetta un fotogramma chiave; nel flusso del drone ne arrivano quasi mai,
        // ma il tap ne manda uno a ogni nuova connessione.
        static double ricollegato = -100;
        if (g_rx && g_rx->imtapAcceso() && g_regN.aspettaChiave() && adesso() - g_regN.avviata() > 1.5 && adesso() - ricollegato > 8) {
            ricollegato = adesso();
            g_nascondiFino = adesso() + 4;
            g_rx->ricollega();
        }
        bool ridisegna = statoDiretta();
        if (g_pan.rallentando != g_rallenty.attivo()) { g_pan.rallentando = g_rallenty.attivo(); ridisegna = true; }
        if (sec != g_recMostrato) {
            g_recMostrato = sec;
            g_pan.registrando = rec;
            g_pan.secondi = std::max(sec, 0);
            ridisegna = true;
        }
        if (ridisegna) aggiornaPannello();
        if (g_daSalvare) { g_pan.imp.salva(); g_daSalvare = false; }
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_MOUSEMOVE: case WM_MOUSEWHEEL: {
        POINT p = { short(LOWORD(l)), short(HIWORD(l)) };
        if (m == WM_MOUSEWHEEL) ScreenToClient(f, &p);
        const int pw = g_barra ? std::min<int>(g_w, Pannello::larghezza(g_dpi)) : 0;
        const int x0 = g_w - pw;
        if (pw == 0 || (p.x < x0 && GetCapture() != f && m != WM_LBUTTONUP)) break;
        const int a = g_pan.mouse(f, m, p.x - x0, p.y, m == WM_MOUSEWHEEL ? GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA : 0);
        if (a & Pannello::cambiate) applica();
        else if (a & Pannello::ridisegna) aggiornaPannello();
        if (a & Pannello::rec) premiRec();
        if (a & Pannello::replay) premiReplay();
        if (a & Pannello::intero) schermoIntero(f);
        if (a & Pannello::vai) premiVai(f);
        if (a & Pannello::chiave) finestraChiave(f);
        if (a & Pannello::rallenty) premiRallenty();
        return 0;
    }
    case WM_PAINT:
        ValidateRect(f, nullptr);
        SetEvent(g_sveglia);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SETCURSOR:
        if (g_intero && !g_barra && LOWORD(l) == HTCLIENT) { SetCursor(nullptr); return TRUE; }
        break;
    case WM_LBUTTONDBLCLK: {
        const int pw = g_barra ? std::min<int>(g_w, Pannello::larghezza(g_dpi)) : 0;
        if (short(LOWORD(l)) < g_w - pw) schermoIntero(f);     // doppio clic sul video, non sul pannello
        else if (g_pan.mouse(f, m, short(LOWORD(l)) - (g_w - pw), short(HIWORD(l))) & Pannello::cambiate) applica();
        return 0;
    }
    case WM_KEYDOWN:
        if (l & (1 << 30)) return 0;                    // tasto tenuto premuto
        if (w == 'F' || w == VK_F11 || (w == VK_ESCAPE && g_intero)) schermoIntero(f);
        if (w == 'M') premiRallenty();
        if (w == 'D') { g_barra = !g_barra; aggiornaPannello(); SetEvent(g_sveglia); }
        if (w == 'U') { g_pan.imp.mostraUscita = !g_pan.imp.mostraUscita; applica(); }
        if (w == 'R') premiRec();
        if (w == 'S') premiReplay();
        if (w == 'C') { int due = 2; g_permesso.compare_exchange_strong(due, 0); SetEvent(g_sveglia); }
        return 0;
    case WM_DPICHANGED: {
        g_dpi = LOWORD(w);
        aggiornaPannello();
        const RECT *r = reinterpret_cast<const RECT *>(l);
        if (!g_intero) SetWindowPos(f, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                                    SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case kErrore: {
        wchar_t t[128];
        wsprintfW(t, L"Direct3D 11 is not available on this PC (error 0x%08lX).", static_cast<unsigned long>(w));
        MessageBoxW(f, t, kTitolo, MB_OK | MB_ICONERROR);
        DestroyWindow(f);
        return 0;
    }
    case kImpostaCavo:
        impostaCavo(f, static_cast<unsigned long>(w));
        return 0;
    case kEsternoLibero:                                // il disegno non la usa più: si può chiudere
        if (HWND e = reinterpret_cast<HWND>(w); e && e != g_esterno.load()) {
            DestroyWindow(e);
            if (e == g_estFinestra) g_estFinestra = nullptr;
        }
        return 0;
    case WM_DISPLAYCHANGE:                              // schermo collegato o staccato
        aggiornaEsterno();
        break;
    case WM_EXITSIZEMOVE:                               // la finestra può essere passata su un altro schermo
        aggiornaEsterno();
        return 0;
    case kDirettaFallita: {
        std::unique_ptr<std::wstring> t(reinterpret_cast<std::wstring *>(l));
        statoDiretta();
        aggiornaPannello();
        MessageBoxW(f, (L"The live stream could not start: " + *t + L".").c_str(), kTitolo, MB_OK | MB_ICONWARNING);
        return 0;
    }
    case WM_DEVICECHANGE:                               // dispositivi collegati o staccati (microfoni…)
        g_pan.microfoni = Audio::microfoni();
        aggiornaPannello();
        break;
    case WM_APP + 9:                                    // --prova-diretta: si parte subito
        premiVai(f);
        return 0;
    case kFineProva:
        DestroyWindow(f);
        return 0;
    case WM_CLOSE:
        // Prima si ferma il disegno, poi si chiude la finestra (vedi wWinMain).
        g_fine = true;
        SetEvent(g_sveglia);
        PostQuitMessage(0);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(f, m, w, l);
}

/// Windows non deve mettere l'app a bassa priorità (EcoQoS) né rallentarle l'orologio.
void pienaVelocita() {
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    PROCESS_POWER_THROTTLING_STATE p = {};
    p.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    p.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &p, sizeof p);
#ifdef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
    p.ControlMask |= PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;   // solo Windows 11
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &p, sizeof p);
#endif
    timeBeginPeriod(1);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE app, HINSTANCE, PWSTR, int mostra) {
    std::string ip = "192.168.2.1";
    int porta = 9003, na = 0;
    bool fisso = false;
    if (LPWSTR *a = CommandLineToArgvW(GetCommandLineW(), &na)) {
        for (int i = 1; i < na; i++) {
            const std::wstring x = a[i];
            if (x == L"--goggles" && i + 1 < na) {
                fisso = true;
                const std::wstring v = a[++i];
                const size_t d = v.find(L':');
                ip.assign(v.begin(), d == std::wstring::npos ? v.end() : v.begin() + ptrdiff_t(d));
                if (d != std::wstring::npos) porta = _wtoi(v.c_str() + d + 1);
            } else if (x == L"--prova-diretta" && i + 1 < na) {
                g_provaDiretta = utf8(a[++i]);
            } else if (x == L"--imtap" && i + 1 < na) {
                g_tapProva = true;
                g_tapIndirizzo = utf8(a[++i]);
            } else if (x == L"--prova-mic") {
                g_diretta.audio.provaMic = true;
            } else if (x == L"--prova-scorri" && i + 1 < na) {   // solo prove: pannello già scorso
                g_pan.provaScorri = _wtoi(a[++i]);
            } else if (x == L"--prova-apertura") {
                g_provaApertura = true;
            } else if (x == L"--hdmi-prova") {
                g_hdmiProva = true;
            } else if (x == L"--prova" && i + 2 < na) {
                g_prova = _wtof(a[i + 1]);
                g_provaFile = a[i + 2];
                i += 2;
            }
        }
        LocalFree(a);
    }
    pienaVelocita();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);   // finestre "Apri file"
    attesa::avvia();                                     // GDI+ per la schermata d'attesa
    g_pan.imp = Impostazioni::carica();
    g_imp = g_pan.imp;
    g_regU.replay(g_pan.imp.replay);
    g_sveglia = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_immagine = av_frame_alloc();
    g_rivedi = av_frame_alloc();

    WNDCLASSEXW c = { sizeof c };
    c.style = CS_DBLCLKS;
    c.lpfnWndProc = messaggi;
    c.hInstance = app;
    c.hIcon = c.hIconSm = LoadIconW(app, MAKEINTRESOURCEW(1));
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.lpszClassName = L"IMLINKWin";
    if (!RegisterClassExW(&c)) return 1;
    WNDCLASSEXW ck = { sizeof ck };
    ck.lpfnWndProc = messaggiChiave;
    ck.hInstance = app;
    ck.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    ck.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    ck.lpszClassName = L"IMLINKChiave";
    RegisterClassExW(&ck);
    WNDCLASSEXW ce = { sizeof ce };
    ce.lpfnWndProc = messaggiEsterno;
    ce.hInstance = app;
    ce.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    ce.lpszClassName = L"IMLINKEsterno";
    RegisterClassExW(&ce);

    // video 960x720 punti (4:3) più pannello a destra e dati sotto, ingranditi secondo la scala dello schermo.
    const UINT dpi = GetDpiForSystem();
    RECT r = { 0, 0, MulDiv(960 + 310, dpi, 96), MulDiv(720 + 52, dpi, 96) };
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    g_finestra = CreateWindowExW(0, c.lpszClassName, kTitolo, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                 r.right - r.left, r.bottom - r.top, nullptr, nullptr, app, nullptr);
    if (!g_finestra) return 1;
    g_dpi = int(GetDpiForWindow(g_finestra));
    // Su uno schermo piccolo o molto ingrandito la finestra uscirebbe dal bordo, nascondendo la barra in basso.
    MONITORINFO mi = { sizeof mi };
    RECT wr;
    if (GetMonitorInfoW(MonitorFromWindow(g_finestra, MONITOR_DEFAULTTONEAREST), &mi) && GetWindowRect(g_finestra, &wr)) {
        const RECT &a = mi.rcWork;
        const int w = std::min(wr.right - wr.left, a.right - a.left), h = std::min(wr.bottom - wr.top, a.bottom - a.top);
        SetWindowPos(g_finestra, nullptr, std::clamp(wr.left, a.left, a.right - w), std::clamp(wr.top, a.top, a.bottom - h),
                     w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    ShowWindow(g_finestra, mostra);

    static Decoder decoder;
    if (!decoder.apri()) {
        MessageBoxW(g_finestra, L"The H.264 decoder could not start.", kTitolo, MB_OK | MB_ICONERROR);
        return 1;
    }
    static double arrivo;                                // solo thread di decodifica
    decoder.immagine = [](const AVFrame *f) {
        if (g_nascondiFino.load() > adesso()) return;    // immagine grigia del tap e quelle costruite sopra
        g_decodificate++;
        g_regO.immagine(f, arrivo);                      // solo se si registra l'originale
        {
            std::lock_guard<std::mutex> l(g_mImmagine);
            av_frame_unref(g_immagine);                  // se lo schermo è indietro si tiene solo l'ultima
            if (av_frame_ref(g_immagine, f) < 0) return;
            g_arrivo = arrivo;
        }
        SetEvent(g_sveglia);
    };
    decoder.pacchetto = [](const uint8_t *p, int n, bool hevc) {
        if (g_regN.pacchetto(p, n, hevc, decoder.larghezza(), decoder.altezza(), arrivo)) g_nascondiFino = 0;
    };
    static Ricevitore rx(ip, uint16_t(porta), fisso);
    g_rx = &rx;
    if (g_tapProva) rx.imtap(true, g_tapIndirizzo);
    else if (g_pan.imp.imtap) { g_tapIndirizzo = g_pan.imp.imtapIndirizzo; rx.imtap(true, g_tapIndirizzo); }
    Registratore::bitrate = rx.imtapAcceso() ? 50000000 : 20000000;
    rx.consuma = [](const Ricevitore::Dati &d, bool salto, double t) {
        arrivo = t;
        decoder.modo(g_rx->modoDecoder());               // liveview DJI H.264, IM-TAP H.264 o H.265
        if (salto) decoder.riparti();
        const uint64_t prima = g_decodificate;
        const double t0 = adesso();
        decoder.dai(d.data(), d.size());
        if (g_prova > 0 && g_decodificate != prima) {
            std::lock_guard<std::mutex> l(g_misure.m);
            g_misure.decodifica.push_back(adesso() - t0);
        }
    };
    g_regU.parti();
    g_regO.parti();
    g_regN.parti();
    g_regF.parti();
    avformat_network_init();
    g_pan.microfoni = Audio::microfoni();
    g_diretta.avviso = [](const std::wstring &t) { avviso(t); };
    g_diretta.fallita = [](const std::wstring &t) { PostMessageW(g_finestra, kDirettaFallita, 0, LPARAM(new std::wstring(t))); };
    if (!g_provaDiretta.empty()) PostMessageW(g_finestra, WM_APP + 9, 0, 0);
    SetTimer(g_finestra, kOrologio, 250, nullptr);
    rx.parti();
    std::thread td(disegno, &rx);
    aggiornaEsterno();                                   // secondo schermo scelto l'ultima volta, se collegato

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    g_fine = true;
    SetEvent(g_sveglia);
    g_rallenty.ferma();
    td.join();
    g_regU.chiudi();                                     // la registrazione in corso si chiude bene
    g_regO.chiudi();
    g_regN.chiudi();
    g_regF.chiudi();
    g_diretta.chiudi();                                  // chiude bene il collegamento
    if (g_daSalvare) g_pan.imp.salva();
    ExitProcess(0);                                      // chiude anche ricezione e decodifica
}
