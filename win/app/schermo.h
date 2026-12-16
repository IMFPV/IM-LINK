// Disegno con Direct3D 11. Si usa da un solo thread (quello del disegno).
// La finestra è fatta di strati: video (grezzo o uscita) e "cartelli" disegnati con GDI (pannello, dati, attesa).
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_5.h>
#include <vector>
#include "uscita.h"
struct AVFrame;

/// Immagine BGRA preparata con GDI (scritte, pannello).
struct Cartello { int w = 0, h = 0; std::vector<uint32_t> px; };

struct Strato {
    enum Tipo { grezzo, uscita, cartello } tipo;
    int slot;            // per i cartelli
    RECT r;              // dove, in pixel della finestra
};

class Schermo {
public:
    static constexpr int kSlot = 4;
    ~Schermo() { chiudi(); }
    HRESULT apri(HWND f);
    void chiudi();
    bool carica(const AVFrame *f);                  // copia l'immagine dei goggles nella scheda video
    /// L'immagine caricata con carica() in BGRA (per Spout mentre si rivedono gli ultimi secondi). nullptr se non c'è.
    ID3D11Texture2D *grezzoBGRA();
    void caricaCartello(int slot, const Cartello &c);
    HRESULT disegna(int w, int h, const std::vector<Strato> &strati, Cartello *copia = nullptr);
    bool haVideo() const { return pronta_; }
    ID3D11Device *dispositivo() const { return dev_; }
    // Secondo schermo (HDMI): una seconda finestra senza bordi, solo video a tutto schermo.
    HRESULT apriEsterno(HWND f);
    void chiudiEsterno();
    bool esternoAperto() const { return sc2_ != nullptr; }
    HRESULT disegnaEsterno(bool uscita);
    Uscita &uscita() { return uscita_; }
private:
    HRESULT prepara();
    bool tessitura(int w, int h, DXGI_FORMAT fmt, ID3D11Texture2D **t, ID3D11ShaderResourceView **v);
    bool scrivi(ID3D11Texture2D *t, const uint8_t *src, int riga, int byte, int h);
    void video(ID3D11ShaderResourceView *const *srv, int n, ID3D11PixelShader *ps, int vw, int vh, const RECT &r);
    ID3D11Device *dev_ = nullptr;
    ID3D11DeviceContext *ctx_ = nullptr;
    IDXGISwapChain1 *sc_ = nullptr, *sc2_ = nullptr;
    HWND f2_ = nullptr;
    int w2_ = 0, h2_ = 0;
    IDXGIFactory2 *fabbrica() const;
    ID3D11VertexShader *vs_ = nullptr;
    ID3D11PixelShader *psVideo_ = nullptr, *psPiatto_ = nullptr;
    ID3D11SamplerState *sam_ = nullptr;
    ID3D11Buffer *cb_ = nullptr;
    ID3D11Texture2D *tv_[3] = {};
    ID3D11ShaderResourceView *sv_[3] = {};
    ID3D11Texture2D *tc_[kSlot] = {};
    ID3D11ShaderResourceView *scv_[kSlot] = {};
    int cw_[kSlot] = {}, ch_[kSlot] = {};
    int vw_ = 0, vh_ = 0, w_ = 0, h_ = 0;
    bool pieno_ = false, pronta_ = false;
    Uscita uscita_;
    ID3D11Texture2D *tg_ = nullptr;                  // grezzoBGRA()
    ID3D11RenderTargetView *rtg_ = nullptr;
    int gw_ = 0, gh_ = 0;
};
