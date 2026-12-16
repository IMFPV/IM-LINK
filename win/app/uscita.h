// Uscita elaborata (registrazione, replay, finestra in modo "Output"), come mac/app/Uscita.swift:
// un solo passaggio sulla scheda video fa formato/inquadratura, zoom, correzione fisheye, stabilizzazione,
// colori, LUT e logo; poi un secondo passaggio prepara l'NV12 per il codificatore.
// La stabilizzazione stima il movimento tra un'immagine e la successiva (stab.c, nessun giroscopio nel
// flusso) e lo liscia: "subito" senza ritardo, "morbida" guardando avanti (fino a 0,22 s, solo sull'uscita).
// Si usa solo dal thread del disegno.
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <deque>
#include <functional>
#include <string>
#include <vector>
#include "impostazioni.h"
#include "stab.h"
struct AVFrame;

/// Movimento tra due immagini, in unità di mezza altezza del sorgente (y verso il basso).
struct Moto {
    double x = 0, y = 0, a = 0, s = 0;
    Moto operator+(const Moto &o) const { return { x + o.x, y + o.y, a + o.a, s + o.s }; }
    Moto operator-(const Moto &o) const { return { x - o.x, y - o.y, a - o.a, s - o.s }; }
    Moto operator*(double k) const { return { x * k, y * k, a * k, s * k }; }
};

class Uscita {
public:
    ~Uscita() { chiudi(); }
    HRESULT apri(ID3D11Device *dev, ID3D11DeviceContext *ctx);
    void chiudi();
    void imposta(const Impostazioni &i);
    void azzera();                                   // il flusso è saltato (nuova sessione)
    void elabora(const AVFrame *f, double t);        // una nuova immagine dei goggles
    ID3D11ShaderResourceView *vista(int &w, int &h) const { w = ow_; h = oh_; return pronta_ ? srvOut_ : nullptr; }
    ID3D11Texture2D *tessitura() const { return pronta_ ? out_ : nullptr; }   // per Spout (BGRA)
    /// Ogni immagine d'uscita in NV12 col tempo d'arrivo dell'originale. La libera chi chiama dopo la chiamata.
    std::function<void(AVFrame *, double)> prodotta;
    double msAnalisi = 0;                            // tempo della stima del movimento (media)

private:
    struct Attesa { AVFrame *f; double t; Moto percorso; };
    void disegna(const AVFrame *f, double t, const Moto &c);
    Moto misura(const AVFrame *f);
    struct Limiti { double x, y, a; };
    Limiti limiti() const;
    static double occupazione(const Moto &c, const Limiti &L);
    static Moto limita(const Moto &c, const Limiti &L);
    Moto rettaCentrata(int i, int D, double sg) const;
    void azzeraFiltri();
    void margini(double &mx, double &my, double &mezza, double &spost) const;
    void parametri(float *p, int ow, int oh, int iw, int ih, double mezza, double spost, const Moto &c, bool logo,
                   bool pieno, bool colore) const;
    void caricaLogo();
    void caricaLut();
    bool superfici(int w, int h);
    void leggi(bool aspetta);

    ID3D11Device *dev_ = nullptr;
    ID3D11DeviceContext *ctx_ = nullptr;
    ID3D11VertexShader *vs_ = nullptr;
    ID3D11PixelShader *psElabora_ = nullptr, *psLuma_ = nullptr, *psCroma_ = nullptr;
    ID3D11SamplerState *sam_ = nullptr;
    ID3D11Buffer *cb_ = nullptr;
    ID3D11Texture2D *tin_[3] = {};                   // Y, U, V dell'immagine da elaborare
    ID3D11ShaderResourceView *sin_[3] = {};
    int iw_ = 0, ih_ = 0;
    ID3D11Texture2D *out_ = nullptr, *luma_ = nullptr, *croma_ = nullptr;
    ID3D11RenderTargetView *rtOut_ = nullptr, *rtLuma_ = nullptr, *rtCroma_ = nullptr;
    ID3D11ShaderResourceView *srvOut_ = nullptr;
    static constexpr int kGiro = 3;                  // copie verso il processore in volo
    ID3D11Texture2D *copiaY_[kGiro] = {}, *copiaC_[kGiro] = {};
    std::deque<std::pair<int, double>> inVolo_;      // copie da leggere: indice e tempo
    int prossima_ = 0;
    int ow_ = 0, oh_ = 0;
    bool pronta_ = false;
    ID3D11Texture2D *logo_ = nullptr;
    ID3D11ShaderResourceView *srvLogo_ = nullptr;
    int lw_ = 1, lh_ = 1;
    std::wstring logoCaricato_ = L"?";
    ID3D11Texture3D *lut_ = nullptr;
    ID3D11ShaderResourceView *srvLut_ = nullptr;
    int lutN_ = 0;
    float lutMin_[3] = { 0, 0, 0 }, lutMax_[3] = { 1, 1, 1 };
    std::wstring lutCaricata_;

    Impostazioni imp_;
    iml_stab *stimatore_ = nullptr;
    std::vector<uint8_t> grigio_;                    // immagine d'analisi 320×240
    std::vector<float> mappa_;                       // da pixel d'analisi a pixel del sorgente
    int mappaW_ = 0, mappaH_ = 0;
    bool mappaFish_ = false;
    double mappaCampo_ = 0;
    Moto percorso_;
    // "Smooth": percorso degli ultimi fotogrammi, scelta della larghezza della campana
    std::deque<Moto> storia_;
    std::deque<int> scelte_;
    double scelta_ = 0;
    // "Instant": doppio esponenziale (livello + velocità della camera voluta)
    bool camPronta_ = false;
    Moto livelloCam_, velCam_;
    double occupato_ = 0;
    std::deque<Attesa> attesa_;
    double tPrec_ = 0, dtMedio_ = 1.0 / 60;
};
