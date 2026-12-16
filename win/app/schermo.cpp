#include "schermo.h"
#include <d3dcompiler.h>
#include <algorithm>
#include <cstring>
extern "C" {
#include <libavutil/frame.h>
}

namespace {

template <class T> void rilascia(T *&p) { if (p) { p->Release(); p = nullptr; } }

// Da YUV BT.709 a RGB, sulla scheda video. "pieno" = valori 0-255 invece di 16-235.
const char kShader[] = R"(
Texture2D<float> ty : register(t0); Texture2D<float> tu : register(t1); Texture2D<float> tv : register(t2);
Texture2D tc : register(t0);
SamplerState s : register(s0);
cbuffer c : register(b0) { float pieno; float3 vuoto; };
struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };
V vs(uint i : SV_VertexID) { V o; o.uv = float2((i << 1) & 2, i & 2); o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1); return o; }
float4 video(V i) : SV_Target {
    float y = ty.Sample(s, i.uv), u = tu.Sample(s, i.uv) - 128.0 / 255, v = tv.Sample(s, i.uv) - 128.0 / 255;
    if (pieno < 0.5) { y = (y - 16.0 / 255) * 255.0 / 219; u *= 255.0 / 224; v *= 255.0 / 224; }
    return float4(saturate(float3(y + 1.5748 * v, y - 0.1873 * u - 0.4681 * v, y + 1.8556 * u)), 1);
}
float4 piatto(V i) : SV_Target { return float4(tc.Sample(s, i.uv).rgb, 1); }
)";

HRESULT compila(const char *nome, const char *tipo, ID3DBlob **b) {
    ID3DBlob *e = nullptr;
    const HRESULT hr = D3DCompile(kShader, sizeof kShader - 1, nullptr, nullptr, nullptr, nome, tipo,
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, b, &e);
    rilascia(e);
    return hr;
}

}  // namespace

HRESULT Schermo::apri(HWND f) {
    chiudi();
    const D3D_FEATURE_LEVEL livelli[] = { D3D_FEATURE_LEVEL_11_0 };
    HRESULT hr = E_FAIL;
    // Prima la scheda video; se non c'è (per esempio in una macchina virtuale) quella software.
    for (D3D_DRIVER_TYPE tipo : { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP }) {
        hr = D3D11CreateDevice(nullptr, tipo, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, livelli, 1,
                               D3D11_SDK_VERSION, &dev_, nullptr, &ctx_);
        if (SUCCEEDED(hr)) break;
    }
    IDXGIDevice1 *dd = nullptr;
    IDXGIAdapter *ad = nullptr;
    IDXGIFactory2 *fa = nullptr;
    if (SUCCEEDED(hr)) hr = dev_->QueryInterface(IID_PPV_ARGS(&dd));
    if (SUCCEEDED(hr)) { dd->SetMaximumFrameLatency(1); hr = dd->GetAdapter(&ad); }
    if (SUCCEEDED(hr)) hr = ad->GetParent(IID_PPV_ARGS(&fa));
    if (SUCCEEDED(hr)) {
        RECT r;
        GetClientRect(f, &r);
        DXGI_SWAP_CHAIN_DESC1 d = {};
        d.Width = w_ = std::max<int>(r.right, 1);
        d.Height = h_ = std::max<int>(r.bottom, 1);
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount = 3;                              // con Present(0) il disegno non aspetta lo schermo
        d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        hr = fa->CreateSwapChainForHwnd(dev_, f, &d, nullptr, nullptr, &sc_);
    }
    // Lo schermo intero lo gestiamo noi (finestra senza bordi), non DXGI con Alt+Invio.
    if (SUCCEEDED(hr)) fa->MakeWindowAssociation(f, DXGI_MWA_NO_ALT_ENTER);
    rilascia(fa); rilascia(ad); rilascia(dd);
    if (SUCCEEDED(hr)) hr = prepara();
    if (SUCCEEDED(hr)) hr = uscita_.apri(dev_, ctx_);
    if (FAILED(hr)) chiudi();
    return hr;
}

HRESULT Schermo::prepara() {
    ID3DBlob *b = nullptr;
    HRESULT hr = compila("vs", "vs_4_0", &b);
    if (SUCCEEDED(hr)) hr = dev_->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &vs_);
    rilascia(b);
    if (SUCCEEDED(hr)) hr = compila("video", "ps_4_0", &b);
    if (SUCCEEDED(hr)) hr = dev_->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &psVideo_);
    rilascia(b);
    if (SUCCEEDED(hr)) hr = compila("piatto", "ps_4_0", &b);
    if (SUCCEEDED(hr)) hr = dev_->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &psPiatto_);
    rilascia(b);
    if (FAILED(hr)) return hr;
    D3D11_SAMPLER_DESC s = {};
    s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    s.MaxLOD = D3D11_FLOAT32_MAX;
    hr = dev_->CreateSamplerState(&s, &sam_);
    if (FAILED(hr)) return hr;
    D3D11_BUFFER_DESC d = {};
    d.ByteWidth = 16;
    d.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    return dev_->CreateBuffer(&d, nullptr, &cb_);
}

void Schermo::chiudi() {
    chiudiEsterno();
    uscita_.chiudi();
    if (ctx_) ctx_->ClearState();
    for (int i = 0; i < 3; i++) { rilascia(sv_[i]); rilascia(tv_[i]); }
    rilascia(rtg_); rilascia(tg_); gw_ = gh_ = 0;
    for (int i = 0; i < kSlot; i++) { rilascia(scv_[i]); rilascia(tc_[i]); cw_[i] = ch_[i] = 0; }
    rilascia(cb_); rilascia(sam_);
    rilascia(psPiatto_); rilascia(psVideo_); rilascia(vs_);
    rilascia(sc_); rilascia(ctx_); rilascia(dev_);
    vw_ = vh_ = 0;
    pronta_ = false;
}

bool Schermo::tessitura(int w, int h, DXGI_FORMAT fmt, ID3D11Texture2D **t, ID3D11ShaderResourceView **v) {
    rilascia(*v); rilascia(*t);
    D3D11_TEXTURE2D_DESC d = {};
    d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = 1;
    d.Format = fmt; d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DYNAMIC;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(dev_->CreateTexture2D(&d, nullptr, t)) &&
           SUCCEEDED(dev_->CreateShaderResourceView(*t, nullptr, v));
}

bool Schermo::scrivi(ID3D11Texture2D *t, const uint8_t *src, int riga, int byte, int h) {
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ctx_->Map(t, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
    for (int y = 0; y < h; y++)
        std::memcpy(static_cast<uint8_t *>(m.pData) + size_t(y) * m.RowPitch, src + ptrdiff_t(y) * riga, size_t(byte));
    ctx_->Unmap(t, 0);
    return true;
}

bool Schermo::carica(const AVFrame *f) {
    if (!dev_ || (f->format != AV_PIX_FMT_YUV420P && f->format != AV_PIX_FMT_YUVJ420P)) return false;
    const int cw = (f->width + 1) / 2, ch = (f->height + 1) / 2;
    if (vw_ != f->width || vh_ != f->height) {
        pronta_ = false;
        vw_ = vh_ = 0;
        for (int i = 0; i < 3; i++)
            if (!tessitura(i ? cw : f->width, i ? ch : f->height, DXGI_FORMAT_R8_UNORM, &tv_[i], &sv_[i])) return false;
        vw_ = f->width; vh_ = f->height;
    }
    pieno_ = f->format == AV_PIX_FMT_YUVJ420P || f->color_range == AVCOL_RANGE_JPEG;
    for (int i = 0; i < 3; i++)
        if (!scrivi(tv_[i], f->data[i], f->linesize[i], i ? cw : f->width, i ? ch : f->height)) return false;
    pronta_ = true;
    return true;
}

void Schermo::caricaCartello(int k, const Cartello &c) {
    if (!dev_ || k < 0 || k >= kSlot || c.w <= 0 || c.h <= 0) return;
    if (cw_[k] != c.w || ch_[k] != c.h) {
        cw_[k] = ch_[k] = 0;
        if (!tessitura(c.w, c.h, DXGI_FORMAT_B8G8R8A8_UNORM, &tc_[k], &scv_[k])) return;
        cw_[k] = c.w; ch_[k] = c.h;
    }
    scrivi(tc_[k], reinterpret_cast<const uint8_t *>(c.px.data()), c.w * 4, c.w * 4, c.h);
}

ID3D11Texture2D *Schermo::grezzoBGRA() {
    if (!dev_ || !pronta_) return nullptr;
    if (gw_ != vw_ || gh_ != vh_) {
        rilascia(rtg_); rilascia(tg_);
        gw_ = gh_ = 0;
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = UINT(vw_); d.Height = UINT(vh_); d.MipLevels = d.ArraySize = 1;
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(dev_->CreateTexture2D(&d, nullptr, &tg_)) || FAILED(dev_->CreateRenderTargetView(tg_, nullptr, &rtg_))) {
            rilascia(rtg_); rilascia(tg_);
            return nullptr;
        }
        gw_ = vw_; gh_ = vh_;
    }
    ctx_->OMSetRenderTargets(1, &rtg_, nullptr);
    ctx_->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    ctx_->RSSetState(nullptr);
    ctx_->IASetInputLayout(nullptr);
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->VSSetShader(vs_, nullptr, 0);
    ctx_->PSSetSamplers(0, 1, &sam_);
    const float c[4] = { pieno_ ? 1.f : 0.f, 0, 0, 0 };
    ctx_->UpdateSubresource(cb_, 0, nullptr, c, 0, 0);
    ctx_->PSSetConstantBuffers(0, 1, &cb_);
    video(sv_, 3, psVideo_, vw_, vh_, RECT{ 0, 0, vw_, vh_ });
    ID3D11ShaderResourceView *nessuna[3] = {};
    ctx_->PSSetShaderResources(0, 3, nessuna);
    ID3D11RenderTargetView *nessuno = nullptr;
    ctx_->OMSetRenderTargets(1, &nessuno, nullptr);
    return tg_;
}

/// Immagine intera, centrata nel rettangolo, con le proporzioni giuste.
void Schermo::video(ID3D11ShaderResourceView *const *srv, int n, ID3D11PixelShader *ps, int vw, int vh, const RECT &r) {
    const int w = r.right - r.left, h = r.bottom - r.top;
    if (w < 1 || h < 1 || vw < 1 || vh < 1) return;
    const float k = std::min(float(w) / vw, float(h) / vh);
    D3D11_VIEWPORT vp = { r.left + (w - vw * k) / 2, r.top + (h - vh * k) / 2, vw * k, vh * k, 0, 1 };
    ctx_->PSSetShader(ps, nullptr, 0);
    ctx_->PSSetShaderResources(0, UINT(n), srv);
    ctx_->RSSetViewports(1, &vp);
    ctx_->Draw(3, 0);
}

HRESULT Schermo::disegna(int w, int h, const std::vector<Strato> &strati, Cartello *copia) {
    if (!sc_) return E_FAIL;
    if (w < 1 || h < 1) return S_OK;
    if (w != w_ || h != h_) {
        ctx_->ClearState();
        ctx_->Flush();
        const HRESULT r = sc_->ResizeBuffers(0, UINT(w), UINT(h), DXGI_FORMAT_UNKNOWN, 0);
        if (FAILED(r)) return r;
        w_ = w; h_ = h;
    }
    ID3D11Texture2D *t = nullptr;
    HRESULT hr = sc_->GetBuffer(0, IID_PPV_ARGS(&t));
    if (FAILED(hr)) return hr;
    ID3D11RenderTargetView *rt = nullptr;
    hr = dev_->CreateRenderTargetView(t, nullptr, &rt);
    if (FAILED(hr)) { rilascia(t); return hr; }

    const float nero[4] = { 0, 0, 0, 1 };
    ctx_->ClearRenderTargetView(rt, nero);
    ctx_->OMSetRenderTargets(1, &rt, nullptr);
    ctx_->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    ctx_->RSSetState(nullptr);
    ctx_->IASetInputLayout(nullptr);
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->VSSetShader(vs_, nullptr, 0);
    ctx_->PSSetSamplers(0, 1, &sam_);
    for (const Strato &s : strati) {
        if (s.tipo == Strato::grezzo && pronta_) {
            const float c[4] = { pieno_ ? 1.f : 0.f, 0, 0, 0 };
            ctx_->UpdateSubresource(cb_, 0, nullptr, c, 0, 0);
            ctx_->PSSetConstantBuffers(0, 1, &cb_);
            video(sv_, 3, psVideo_, vw_, vh_, s.r);
        } else if (s.tipo == Strato::uscita) {
            int uw, uh;
            ID3D11ShaderResourceView *v = uscita_.vista(uw, uh);
            if (v) video(&v, 1, psPiatto_, uw, uh, s.r);
        } else if (s.tipo == Strato::cartello && s.slot >= 0 && s.slot < kSlot && scv_[s.slot]) {
            // il cartello si prepara già alla misura del suo rettangolo: si disegna pixel per pixel
            D3D11_VIEWPORT vp = { float(s.r.left), float(s.r.top), float(cw_[s.slot]), float(ch_[s.slot]), 0, 1 };
            ctx_->RSSetViewports(1, &vp);
            ctx_->PSSetShader(psPiatto_, nullptr, 0);
            ctx_->PSSetShaderResources(0, 1, &scv_[s.slot]);
            ctx_->Draw(3, 0);
        }
    }
    ID3D11ShaderResourceView *nessuna[3] = {};
    ctx_->PSSetShaderResources(0, 3, nessuna);
    if (copia) {                                        // solo prove: fotografia della finestra
        D3D11_TEXTURE2D_DESC d;
        t->GetDesc(&d);
        d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0;
        ID3D11Texture2D *q = nullptr;
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(dev_->CreateTexture2D(&d, nullptr, &q))) {
            ctx_->CopyResource(q, t);
            if (SUCCEEDED(ctx_->Map(q, 0, D3D11_MAP_READ, 0, &m))) {
                copia->w = w; copia->h = h; copia->px.resize(size_t(w) * h);
                for (int y = 0; y < h; y++)
                    std::memcpy(&copia->px[size_t(y) * w], static_cast<uint8_t *>(m.pData) + size_t(y) * m.RowPitch, size_t(w) * 4);
                ctx_->Unmap(q, 0);
            }
            rilascia(q);
        }
    }
    hr = sc_->Present(0, 0);      // subito: Windows mostra sempre l'immagine più recente, senza strappi
    rilascia(rt); rilascia(t);
    return hr;
}

IDXGIFactory2 *Schermo::fabbrica() const {
    IDXGIDevice1 *dd = nullptr;
    IDXGIAdapter *ad = nullptr;
    IDXGIFactory2 *fa = nullptr;
    if (dev_ && SUCCEEDED(dev_->QueryInterface(IID_PPV_ARGS(&dd))) && SUCCEEDED(dd->GetAdapter(&ad)))
        ad->GetParent(IID_PPV_ARGS(&fa));
    rilascia(ad); rilascia(dd);
    return fa;
}

HRESULT Schermo::apriEsterno(HWND f) {
    chiudiEsterno();
    if (!dev_ || !f) return E_FAIL;
    IDXGIFactory2 *fa = fabbrica();
    if (!fa) return E_FAIL;
    RECT r;
    GetClientRect(f, &r);
    DXGI_SWAP_CHAIN_DESC1 d = {};
    d.Width = w2_ = std::max<int>(r.right, 1);
    d.Height = h2_ = std::max<int>(r.bottom, 1);
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 3;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    HRESULT hr = fa->CreateSwapChainForHwnd(dev_, f, &d, nullptr, nullptr, &sc2_);
    if (SUCCEEDED(hr)) fa->MakeWindowAssociation(f, DXGI_MWA_NO_ALT_ENTER);
    rilascia(fa);
    if (SUCCEEDED(hr)) f2_ = f;
    return hr;
}

void Schermo::chiudiEsterno() {
    if (!sc2_) return;
    if (ctx_) { ctx_->ClearState(); ctx_->Flush(); }
    rilascia(sc2_);
    f2_ = nullptr;
    w2_ = h2_ = 0;
}

HRESULT Schermo::disegnaEsterno(bool uscita) {
    if (!sc2_) return S_OK;
    RECT c;
    GetClientRect(f2_, &c);
    const int w = c.right, h = c.bottom;
    if (w < 1 || h < 1) return S_OK;
    if (w != w2_ || h != h2_) {
        ctx_->ClearState();
        ctx_->Flush();
        const HRESULT r = sc2_->ResizeBuffers(0, UINT(w), UINT(h), DXGI_FORMAT_UNKNOWN, 0);
        if (FAILED(r)) return r;
        w2_ = w; h2_ = h;
    }
    ID3D11Texture2D *t = nullptr;
    HRESULT hr = sc2_->GetBuffer(0, IID_PPV_ARGS(&t));
    if (FAILED(hr)) return hr;
    ID3D11RenderTargetView *rt = nullptr;
    hr = dev_->CreateRenderTargetView(t, nullptr, &rt);
    if (FAILED(hr)) { rilascia(t); return hr; }
    const float nero[4] = { 0, 0, 0, 1 };
    ctx_->ClearRenderTargetView(rt, nero);
    ctx_->OMSetRenderTargets(1, &rt, nullptr);
    ctx_->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    ctx_->RSSetState(nullptr);
    ctx_->IASetInputLayout(nullptr);
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->VSSetShader(vs_, nullptr, 0);
    ctx_->PSSetSamplers(0, 1, &sam_);
    const RECT tutto = { 0, 0, w, h };
    int uw = 0, uh = 0;
    ID3D11ShaderResourceView *v = uscita ? uscita_.vista(uw, uh) : nullptr;
    if (v) video(&v, 1, psPiatto_, uw, uh, tutto);
    else if (pronta_) {                                  // video grezzo (o uscita non ancora pronta)
        const float k[4] = { pieno_ ? 1.f : 0.f, 0, 0, 0 };
        ctx_->UpdateSubresource(cb_, 0, nullptr, k, 0, 0);
        ctx_->PSSetConstantBuffers(0, 1, &cb_);
        video(sv_, 3, psVideo_, vw_, vh_, tutto);
    }
    ID3D11ShaderResourceView *nessuna[3] = {};
    ctx_->PSSetShaderResources(0, 3, nessuna);
    hr = sc2_->Present(0, 0);
    rilascia(rt); rilascia(t);
    return hr;
}
