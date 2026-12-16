#include "uscita.h"
#include <d3dcompiler.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include "avvisi.h"
#include "lut.h"
#include "tempo.h"
extern "C" {
#include <libavutil/frame.h>
}

namespace {

template <class T> void rilascia(T *&p) { if (p) { p->Release(); p = nullptr; } }
constexpr double kPi = 3.14159265358979323846;
constexpr int kAW = 320, kAH = 240;     // immagine d'analisi per la stabilizzazione

// Riportato da mac/app/Uscita.swift (Metal), stessi parametri:
// p[0] = uscita L,A, sorgente L,A
// p[1] = mezza altezza finestra, spostamento x, fisheye 0/1, mezzo campo diagonale lente (rad)
// p[2], p[5], p[6] = righe della rotazione 3D della camera (stabilizzazione), applicata al raggio (q*T, 1)
// p[3] = T (tangente del bordo verticale), range pieno 0/1, logo 0/1
// p[4] = logo: centro x,y e mezza larghezza, mezza altezza (px)
// p[7] = LUT: forza (0 = spenta), lato N;  p[8], p[9] = minimo e massimo d'ingresso
// p[10] = luminosità (0 = com'è), contrasto e saturazione (1 = com'è); prima della LUT
const char kShader[] = R"(
Texture2D<float> ty : register(t0); Texture2D<float> tu : register(t1); Texture2D<float> tv : register(t2);
Texture2D tl : register(t3);
Texture3D tlut : register(t4);
)"
R"(Texture2D ts : register(t0);
SamplerState sl : register(s0);
cbuffer c : register(b0) { float4 p[14]; };
float4 vs(uint i : SV_VertexID) : SV_Position { float2 uv = float2((i << 1) & 2, i & 2); return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }
float4 elabora(float4 pos : SV_Position) : SV_Target {
    float2 osz = p[0].xy, isz = p[0].zw;
    float2 g = pos.xy;
    float2 q = (g - osz * 0.5) / (osz.y * 0.5) * p[1].x;
    q.x += p[1].y;
    float T = p[3].x;
    float3 raggio = float3(q * T, 1.0);
    float3 v = float3(dot(p[2].xyz, raggio), dot(p[5].xyz, raggio), dot(p[6].xyz, raggio));
    float2 r = v.z > 1e-3 ? v.xy / (v.z * T) : float2(1e4, 1e4);
    float2 s = r;
    if (p[1].z > 0.5) {
        float lr = length(r);
        float th = atan(lr * T);
        s = lr > 1e-6 ? r / lr * (th / p[1].w * (5.0 / 3.0)) : float2(0, 0);
    }
    float2 px = s * (isz.y * 0.5) + isz * 0.5;
    float3 rgb = float3(0, 0, 0);
    if (px.x >= 0 && px.y >= 0 && px.x < isz.x && px.y < isz.y) {
        float2 uv = px / isz;
        float y = ty.SampleLevel(sl, uv, 0);
        float2 cc = float2(tu.SampleLevel(sl, uv, 0), tv.SampleLevel(sl, uv, 0)) - 128.0 / 255.0;
        if (p[3].y < 0.5) { y = (y - 16.0 / 255.0) * (255.0 / 219.0); cc *= 255.0 / 224.0; }
        rgb = float3(y + 1.5748 * cc.y, y - 0.1873 * cc.x - 0.4681 * cc.y, y + 1.8556 * cc.x);
        rgb = (rgb - 0.5) * p[10].y + 0.5 + p[10].x;
        rgb = lerp(dot(rgb, float3(0.2126, 0.7152, 0.0722)).xxx, rgb, p[10].z);
    }
    if (p[7].x > 0) {
        float3 i3 = saturate(rgb);
        float3 q3 = saturate((i3 - p[8].xyz) / (p[9].xyz - p[8].xyz));
        rgb = lerp(i3, tlut.SampleLevel(sl, (q3 * (p[7].y - 1.0) + 0.5) / p[7].y, 0).rgb, p[7].x);
    }
    if (p[3].z > 0.5) {
        float2 d = g - p[4].xy;
        float2 m = p[4].zw;
        if (abs(d.x) < m.x && abs(d.y) < m.y) {
            float lw, lh, nl;
            tl.GetDimensions(0, lw, lh, nl);
            float lod = max(0.0, log2(lw / (2.0 * m.x)));
            float4 lg = tl.SampleLevel(sl, d / m * 0.5 + 0.5, lod);   // colori già moltiplicati per la trasparenza
            rgb = saturate(rgb) * (1.0 - lg.a) + lg.rgb;
        }
    }
)"
R"(    return float4(saturate(rgb), 1.0);
}
// Da RGB a NV12 (BT.709, valori 16-235) per il codificatore.
float luma(float4 pos : SV_Position) : SV_Target {
    float3 c = ts.Load(int3(pos.xy, 0)).rgb;
    return 16.0 / 255.0 + dot(c, float3(0.2126, 0.7152, 0.0722)) * 219.0 / 255.0;
}
float2 croma(float4 pos : SV_Position) : SV_Target {
    float w, h, n;
    ts.GetDimensions(0, w, h, n);
    float3 c = ts.SampleLevel(sl, pos.xy * 2.0 / float2(w, h), 0).rgb;      // media dei 4 pixel
    float y = dot(c, float3(0.2126, 0.7152, 0.0722));
    return float2(128.0 / 255.0 + (c.b - y) / 1.8556 * 224.0 / 255.0, 128.0 / 255.0 + (c.r - y) / 1.5748 * 224.0 / 255.0);
}
)";

HRESULT compila(const char *nome, const char *tipo, ID3DBlob **b) {
    ID3DBlob *e = nullptr;
    const HRESULT hr = D3DCompile(kShader, sizeof kShader - 1, nullptr, nullptr, nullptr, nome, tipo,
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, b, &e);
    if (e) { fprintf(stderr, "shader %s: %s\n", nome, static_cast<const char *>(e->GetBufferPointer())); e->Release(); }
    return hr;
}

bool tessitura2D(ID3D11Device *d, int w, int h, DXGI_FORMAT f, UINT bind, D3D11_USAGE uso, UINT cpu, ID3D11Texture2D **t) {
    D3D11_TEXTURE2D_DESC x = {};
    x.Width = UINT(w); x.Height = UINT(h); x.MipLevels = x.ArraySize = 1;
    x.Format = f; x.SampleDesc.Count = 1;
    x.Usage = uso; x.BindFlags = bind; x.CPUAccessFlags = cpu;
    return SUCCEEDED(d->CreateTexture2D(&x, nullptr, t));
}

std::string utf8(const std::wstring &w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string u(size_t(std::max(n, 1)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, u.data(), n, nullptr, nullptr);
    u.resize(u.size() - 1);
    return u;
}

/// Legge un'immagine (PNG, JPG, BMP…) con WIC entro 512 px, BGRA con colori moltiplicati per la trasparenza.
/// tondo: ritaglio circolare (logo IMFPV, come sul Mac).
bool leggiImmagine(const std::wstring &file, const void *mem, size_t n, bool tondo, std::vector<uint8_t> &px, int &w, int &h) {
    IWICImagingFactory *f = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return false;
    IWICBitmapDecoder *dec = nullptr;
    IWICStream *st = nullptr;
    HRESULT hr;
    if (mem) {
        hr = f->CreateStream(&st);
        if (SUCCEEDED(hr)) hr = st->InitializeFromMemory(static_cast<BYTE *>(const_cast<void *>(mem)), DWORD(n));
        if (SUCCEEDED(hr)) hr = f->CreateDecoderFromStream(st, nullptr, WICDecodeMetadataCacheOnDemand, &dec);
    } else {
        hr = f->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec);
    }
    IWICBitmapFrameDecode *fr = nullptr;
    IWICBitmapScaler *sc = nullptr;
    IWICFormatConverter *cv = nullptr;
    UINT W = 0, H = 0;
    if (SUCCEEDED(hr)) hr = dec->GetFrame(0, &fr);
    if (SUCCEEDED(hr)) hr = fr->GetSize(&W, &H);
    if (SUCCEEDED(hr) && (!W || !H)) hr = E_FAIL;
    if (SUCCEEDED(hr)) {
        const double k = std::min(1.0, 512.0 / std::max(W, H));
        w = std::max(1, int(std::lround(W * k))); h = std::max(1, int(std::lround(H * k)));
        hr = f->CreateBitmapScaler(&sc);
    }
    if (SUCCEEDED(hr)) hr = sc->Initialize(fr, UINT(w), UINT(h), WICBitmapInterpolationModeFant);
    if (SUCCEEDED(hr)) hr = f->CreateFormatConverter(&cv);
    if (SUCCEEDED(hr)) hr = cv->Initialize(sc, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr)) {
        px.resize(size_t(w) * h * 4);
        hr = cv->CopyPixels(nullptr, UINT(w * 4), UINT(px.size()), px.data());
    }
    rilascia(cv); rilascia(sc); rilascia(fr); rilascia(dec); rilascia(st); rilascia(f);
    if (FAILED(hr)) return false;
    if (tondo) {
        const double cx = w * 0.5, cy = h * 0.5, r = std::min(w, h) * 0.5;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const double d = std::hypot(x + 0.5 - cx, y + 0.5 - cy);
                const double k = std::clamp(r - d + 0.5, 0.0, 1.0);    // bordo morbido
                uint8_t *p = &px[(size_t(y) * w + x) * 4];
                for (int c = 0; c < 4; c++) p[c] = uint8_t(std::lround(p[c] * k));
            }
    }
    return true;
}

}  // namespace

HRESULT Uscita::apri(ID3D11Device *dev, ID3D11DeviceContext *ctx) {
    chiudi();
    dev_ = dev; ctx_ = ctx;
    ID3DBlob *b = nullptr;
    HRESULT hr = compila("vs", "vs_4_0", &b);
    if (SUCCEEDED(hr)) hr = dev_->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &vs_);
    rilascia(b);
    struct { const char *n; ID3D11PixelShader **ps; } ps[] = { { "elabora", &psElabora_ }, { "luma", &psLuma_ }, { "croma", &psCroma_ } };
    for (auto &x : ps) {
        if (SUCCEEDED(hr)) hr = compila(x.n, "ps_4_0", &b);
        if (SUCCEEDED(hr)) hr = dev_->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, x.ps);
        rilascia(b);
    }
    D3D11_SAMPLER_DESC s = {};
    s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    s.MaxLOD = D3D11_FLOAT32_MAX;
    if (SUCCEEDED(hr)) hr = dev_->CreateSamplerState(&s, &sam_);
    D3D11_BUFFER_DESC d = {};
    d.ByteWidth = 14 * 16;
    d.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (SUCCEEDED(hr)) hr = dev_->CreateBuffer(&d, nullptr, &cb_);
    if (SUCCEEDED(hr)) { stimatore_ = iml_stab_new(kAW, kAH); grigio_.resize(size_t(kAW) * kAH); }
    if (FAILED(hr)) chiudi();
    logoCaricato_ = L"?";
    lutCaricata_.clear();
    return hr;
}

void Uscita::chiudi() {
    for (auto &a : attesa_) av_frame_free(&a.f);
    attesa_.clear();
    inVolo_.clear();
    for (int i = 0; i < 3; i++) { rilascia(sin_[i]); rilascia(tin_[i]); }
    for (int i = 0; i < kGiro; i++) { rilascia(copiaY_[i]); rilascia(copiaC_[i]); }
    rilascia(srvOut_); rilascia(rtOut_); rilascia(rtLuma_); rilascia(rtCroma_);
    rilascia(out_); rilascia(luma_); rilascia(croma_);
    rilascia(srvLogo_); rilascia(logo_); rilascia(srvLut_); rilascia(lut_);
    rilascia(cb_); rilascia(sam_); rilascia(psCroma_); rilascia(psLuma_); rilascia(psElabora_); rilascia(vs_);
    if (stimatore_) { iml_stab_free(stimatore_); stimatore_ = nullptr; }
    iw_ = ih_ = ow_ = oh_ = 0;
    pronta_ = false;
    dev_ = nullptr; ctx_ = nullptr;
}

void Uscita::imposta(const Impostazioni &n) {
    if (n.stab != imp_.stab || n.fisheye != imp_.fisheye || n.campoLente != imp_.campoLente) {
        if (stimatore_) iml_stab_reset(stimatore_);
        azzeraFiltri();
    }
    imp_ = n;
    if (!dev_) return;
    const std::wstring lf = imp_.logoMio ? imp_.logoFile : L"";
    if (lf != logoCaricato_) { logoCaricato_ = lf; caricaLogo(); }
    if (imp_.lut != lutCaricata_) { lutCaricata_ = imp_.lut; caricaLut(); }
}

void Uscita::azzera() {
    if (stimatore_) iml_stab_reset(stimatore_);
    azzeraFiltri();
    tPrec_ = 0;
}

void Uscita::azzeraFiltri() {
    for (auto &a : attesa_) av_frame_free(&a.f);
    attesa_.clear();
    storia_.clear();
    scelte_.clear();
    scelta_ = 0;
    camPronta_ = false;
}

void Uscita::caricaLogo() {
    rilascia(srvLogo_); rilascia(logo_);
    std::vector<uint8_t> px;
    int w = 0, h = 0;
    bool ok = false;
    if (!logoCaricato_.empty()) {
        ok = leggiImmagine(logoCaricato_, nullptr, 0, false, px, w, h);
        if (!ok) avviso(L"Cannot use this logo image: try a PNG or JPG file");
    }
    if (!ok) {                                       // logo IMFPV, dentro l'exe
        HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(2), MAKEINTRESOURCEW(10));   // RT_RCDATA
        HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
        if (g) ok = leggiImmagine(L"", LockResource(g), SizeofResource(nullptr, r), true, px, w, h);
    }
    if (!ok) { px = { 0x01, 0xd4, 0xfe, 0xff }; w = h = 1; }   // 1 pixel giallo
    D3D11_TEXTURE2D_DESC d = {};
    d.Width = UINT(w); d.Height = UINT(h); d.MipLevels = 0; d.ArraySize = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    if (FAILED(dev_->CreateTexture2D(&d, nullptr, &logo_)) || FAILED(dev_->CreateShaderResourceView(logo_, nullptr, &srvLogo_))) {
        rilascia(logo_); return;
    }
    ctx_->UpdateSubresource(logo_, 0, nullptr, px.data(), UINT(w * 4), 0);
    ctx_->GenerateMips(srvLogo_);
    lw_ = w; lh_ = h;
}

void Uscita::caricaLut() {
    rilascia(srvLut_); rilascia(lut_);
    lutN_ = 0;
    if (lutCaricata_.empty()) return;
    int n = 0;
    char err[128] = "";
    uint16_t *d = iml_lut_leggi(utf8(lutCaricata_).c_str(), &n, lutMin_, lutMax_, err, sizeof err);
    if (!d) {
        std::wstring e(err, err + strlen(err));
        avviso(L"LUT: " + e);
        return;
    }
    D3D11_TEXTURE3D_DESC x = {};
    x.Width = x.Height = x.Depth = UINT(n);
    x.MipLevels = 1;
    x.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    x.Usage = D3D11_USAGE_IMMUTABLE;
    x.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA s = { d, UINT(n * 8), UINT(n * n * 8) };
    if (SUCCEEDED(dev_->CreateTexture3D(&x, &s, &lut_)) && SUCCEEDED(dev_->CreateShaderResourceView(lut_, nullptr, &srvLut_)))
        lutN_ = n;
    else rilascia(lut_);
    free(d);
}

// --- geometria e stabilizzazione (come Uscita.swift)

void Uscita::margini(double &mx, double &my, double &mezza, double &spost) const {
    int w, h;
    dimensioni(imp_.formato, w, h);
    const double asp = double(w) / h;
    // margine riservato alla stabilizzazione, in mezze altezze del sorgente (0,10 … 0,40)
    const double m = imp_.stab == 0 ? 0.0 : 0.10 + 0.30 * imp_.intensita;
    mezza = std::min(1.0 - m, (4.0 / 3 - m) / asp) / imp_.zoom;
    const double maxSpost = std::max(0.0, 4.0 / 3 - m - asp * mezza);
    spost = imp_.inquadratura * maxSpost;
    mx = std::max(0.0, 4.0 / 3 - std::abs(spost) - asp * mezza) * 0.9;
    my = std::max(0.0, 1 - mezza) * 0.9;
}

/// Limiti della correzione: spostamenti x, y e rollio. Margine diviso: 60% agli spostamenti,
/// 40% al rollio, così gli angoli non escono mai insieme.
Uscita::Limiti Uscita::limiti() const {
    double mx, my, mezza, spost;
    margini(mx, my, mezza, spost);
    int w, h;
    dimensioni(imp_.formato, w, h);
    const double diag = mezza * std::sqrt(1 + std::pow(double(w) / h, 2));
    const double ra = std::min(0.20, 0.4 * std::min(mx, my) / std::max(diag, 0.1));
    return { 0.6 * mx, 0.6 * my, ra };
}

/// Quanto la correzione si avvicina al limite (1 = al limite), sull'asse più vicino.
double Uscita::occupazione(const Moto &c, const Limiti &L) {
    return std::max({ std::abs(c.x) / std::max(L.x, 1e-6), std::abs(c.y) / std::max(L.y, 1e-6), std::abs(c.a) / std::max(L.a, 1e-6) });
}

Moto Uscita::limita(const Moto &c, const Limiti &L) {
    auto m = [](double v, double l) { return l > 1e-6 ? l * std::tanh(v / l) : 0.0; };   // limite morbido
    return { m(c.x, L.x), m(c.y, L.y), m(c.a, L.a), m(c.s, 0.03) };
}

/// "Smooth": correzione per l'immagine i di storia_ (con D immagini dopo di lei), retta ai minimi quadrati
/// pesata con una campana larga sg immagini; il futuro pesa un po' meno.
Moto Uscita::rettaCentrata(int i, int D, double sg) const {
    const int K = int(std::ceil(2.5 * sg));
    double S0 = 0, S1 = 0, S2 = 0;
    Moto T0, T1;
    for (int j = std::max(-K, -i); j <= D; j++) {
        const int k = i + j;
        if (k >= int(storia_.size())) break;
        double w = std::exp(-0.5 * double(j) * j / (sg * sg));
        if (j > 0) w *= 1 - double(j) / (D + 1) * 0.5;
        const Moto d = storia_[size_t(k)] - storia_[size_t(i)];
        const double x = j;
        S0 += w; S1 += w * x; S2 += w * x * x;
        T0 = T0 + d * w; T1 = T1 + d * (w * x);
    }
    const double det = S0 * S2 - S1 * S1;
    if (det <= 1e-9) return {};
    Moto c = (T0 * S2 - T1 * S1) * (-1 / det);       // percorso - liscio
    c.s = 0;
    return c;
}

void Uscita::parametri(float *p, int ow, int oh, int iw, int ih, double mezza, double spost, const Moto &c, bool logo,
                       bool pieno, bool colore) const {
    const double k = std::exp(c.s);
    const double teta = imp_.campoLente / 2 * kPi / 180;
    const double T = std::tan(teta * 0.6);           // bordo verticale: 1/(5/3) del raggio diagonale
    // Correzione come rotazione della camera: spostamento al centro -> imbardata/beccheggio, a -> rollio, s -> zoom.
    const double yaw = c.x * T, pitch = c.y * T;
    const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch), ca = std::cos(c.a), sa = std::sin(c.a);
    const double Ry[3][3] = { { cy, 0, sy }, { 0, 1, 0 }, { -sy, 0, cy } };
    const double Rx[3][3] = { { 1, 0, 0 }, { 0, cp, sp }, { 0, -sp, cp } };
    const double Rz[3][3] = { { ca * k, -sa * k, 0 }, { sa * k, ca * k, 0 }, { 0, 0, 1 } };
    double A[3][3] = {}, H[3][3] = {};
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) for (int q = 0; q < 3; q++) A[i][j] += Ry[i][q] * Rx[q][j];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) for (int q = 0; q < 3; q++) H[i][j] += A[i][q] * Rz[q][j];
    const double corto = std::min(ow, oh);
    // stessa area per ogni forma: un logo largo viene più basso, uno quadrato resta com'è
    const double R = corto * 0.09 * imp_.logoDim, marg = corto * 0.03;
    const double forma = std::sqrt(double(lw_) / lh_);
    const double entra = std::min({ 1.0, (ow / 2.0 - marg) / (R * forma), (oh / 2.0 - marg) / (R / forma) });
    const double mw = R * forma * entra, mh = R / forma * entra;
    const double lx = imp_.angoloLogo % 2 == 1 ? ow - marg - mw : marg + mw;
    const double ly = imp_.angoloLogo >= 2 ? oh - marg - mh : marg + mh;
    const bool u = colore && srvLut_;
    const float v[44] = {
        float(ow), float(oh), float(iw), float(ih),
        float(mezza), float(spost), imp_.fisheye ? 1.f : 0.f, float(teta),
        float(H[0][0]), float(H[0][1]), float(H[0][2]), 0,
        float(T), pieno ? 1.f : 0.f, logo && srvLogo_ ? 1.f : 0.f, 0,
        float(lx), float(ly), float(mw), float(mh),
        float(H[1][0]), float(H[1][1]), float(H[1][2]), 0,
        float(H[2][0]), float(H[2][1]), float(H[2][2]), 0,
        u ? float(imp_.lutForza) : 0.f, u ? float(lutN_) : 2.f, 0, 0,
        u ? lutMin_[0] : 0.f, u ? lutMin_[1] : 0.f, u ? lutMin_[2] : 0.f, 0,
        u ? lutMax_[0] : 1.f, u ? lutMax_[1] : 1.f, u ? lutMax_[2] : 1.f, 0,
        colore ? float(imp_.luminosita * 0.5) : 0.f, colore ? float(imp_.contrasto) : 1.f, colore ? float(imp_.saturazione) : 1.f, 0,
    };
    std::memcpy(p, v, sizeof v);
}

/// Immagine piccola (320×240) nello stesso spazio geometrico dell'uscita, senza stabilizzazione: sul Mac
/// la fa lo shader; qui il processore, dalla luminanza, così la misura è pronta senza aspettare la scheda video.
Moto Uscita::misura(const AVFrame *f) {
    const double t0 = adesso();
    const int iw = f->width, ih = f->height;
    if (mappaW_ != iw || mappaH_ != ih || mappaFish_ != imp_.fisheye || mappaCampo_ != imp_.campoLente) {
        mappaW_ = iw; mappaH_ = ih; mappaFish_ = imp_.fisheye; mappaCampo_ = imp_.campoLente;
        mappa_.resize(size_t(kAW) * kAH * 2);
        const double teta = imp_.campoLente / 2 * kPi / 180, T = std::tan(teta * 0.6);
        for (int y = 0; y < kAH; y++)
            for (int x = 0; x < kAW; x++) {
                double sx = (x + 0.5 - kAW * 0.5) / (kAH * 0.5), sy = (y + 0.5 - kAH * 0.5) / (kAH * 0.5);
                if (imp_.fisheye) {
                    const double lr = std::hypot(sx, sy), th = std::atan(lr * T);
                    const double k = lr > 1e-6 ? th / teta * (5.0 / 3.0) / lr : 0;
                    sx *= k; sy *= k;
                }
                mappa_[(size_t(y) * kAW + x) * 2] = float(sx * (ih * 0.5) + iw * 0.5 - 0.5);
                mappa_[(size_t(y) * kAW + x) * 2 + 1] = float(sy * (ih * 0.5) + ih * 0.5 - 0.5);
            }
    }
    const uint8_t *Y = f->data[0];
    const int L = f->linesize[0];
    for (size_t i = 0; i < size_t(kAW) * kAH; i++) {
        const float x = mappa_[i * 2], y = mappa_[i * 2 + 1];
        if (x < 0 || y < 0 || x > iw - 1.001f || y > ih - 1.001f) { grigio_[i] = 0; continue; }
        const int ix = int(x), iy = int(y);
        const float fx = x - ix, fy = y - iy;
        const uint8_t *p = Y + ptrdiff_t(iy) * L + ix;
        grigio_[i] = uint8_t((p[0] * (1 - fx) + p[1] * fx) * (1 - fy) + (p[L] * (1 - fx) + p[L + 1] * fx) * fy + 0.5f);
    }
    iml_moto m = {};
    Moto r;
    if (iml_stab_misura(stimatore_, grigio_.data(), kAW, 1, &m)) {
        r = { m.x, m.y, m.a, m.s };
        if (std::abs(r.x) > 0.4 || std::abs(r.y) > 0.4 || std::abs(r.a) > 0.35 || std::abs(r.s) > 0.2) r = {};
    }
    msAnalisi = msAnalisi * 0.95 + (adesso() - t0) * 1000 * 0.05;
    return r;
}

void Uscita::elabora(const AVFrame *f, double t) {
    if (!dev_ || (f->format != AV_PIX_FMT_YUV420P && f->format != AV_PIX_FMT_YUVJ420P)) return;
    if (imp_.stab == 0) { disegna(f, t, {}); return; }
    iml_stab_lente(stimatore_, std::tan(imp_.campoLente / 2 * kPi / 180 * 0.6), 1);
    percorso_ = percorso_ + misura(f);
    if (tPrec_ > 0) dtMedio_ += (std::min(1.0 / 15, std::max(1.0 / 120, t - tPrec_)) - dtMedio_) * 0.05;
    tPrec_ = t;
    const Limiti L = limiti();
    const double q = imp_.intensita;
    // Come mac/app/Uscita.swift (16 dic 2026, provata con mac/banco): le virate e il volo dritto non restano
    // indietro, quindi il margine resta libero per il tremolio. Lo zoom non si corregge: in FPV viene dal
    // volo in avanti (la scena si allarga), non da una scossa.
    if (imp_.stab == 2) {
        // "Smooth": si mostra l'immagine di D fotogrammi prima, e il movimento voluto è una retta ai minimi
        // quadrati pesata sul passato e su quei D fotogrammi futuri: una virata resta dritta e senza ritardo,
        // il tremolio si media su molte immagini.
        const double anticipo = 0.08 + 0.14 * q;                     // s (max 0,22)
        const int D = int(std::lround(anticipo / dtMedio_));
        const double sg0 = (0.12 + 0.30 * q) / dtMedio_;             // larghezza della campana (immagini)
        const int Kmax = int(std::ceil(2.5 * sg0));
        AVFrame *c = av_frame_clone(f);
        if (!c) return;
        attesa_.push_back({ c, t, percorso_ });
        while (int(attesa_.size()) > D + 1) { av_frame_free(&attesa_.front().f); attesa_.pop_front(); }
        storia_.push_back(percorso_);
        while (int(storia_.size()) > Kmax + D + 1) storia_.pop_front();
        if (int(attesa_.size()) <= D) return;
        const int i = int(storia_.size()) - 1 - D;
        // Più larghezze, dalla più morbida alla più stretta: si usa la più morbida che non porta la
        // correzione oltre il 70% del margine; si stringe subito, si riallarga piano.
        static constexpr double kFrazioni[] = { 1, 0.75, 0.55, 0.4, 0.28, 0.2 };
        constexpr int nf = 6;
        std::vector<Moto> cs;
        int lv = nf - 1;
        for (int k = 0; k < nf; k++) {
            const Moto r = rettaCentrata(i, D, sg0 * kFrazioni[k]);
            cs.push_back(r);
            if (occupazione(r, L) <= 0.7) { lv = k; break; }
        }
        scelte_.push_back(lv);
        while (int(scelte_.size()) > D + 1) scelte_.pop_front();
        const double m = *std::max_element(scelte_.begin(), scelte_.end());
        scelta_ += (m - scelta_) * (m > scelta_ ? 0.5 : 1 - std::exp(-dtMedio_ / 0.25));
        int f0 = int(scelta_);
        double fr = scelta_ - f0;
        if (f0 >= nf - 1) { f0 = nf - 2; fr = 1; }
        while (int(cs.size()) <= f0 + 1) cs.push_back(rettaCentrata(i, D, sg0 * kFrazioni[cs.size()]));
        const Moto cc = cs[size_t(f0)] * (1 - fr) + cs[size_t(f0 + 1)] * fr;
        disegna(attesa_.front().f, attesa_.front().t, limita(cc, L));
    } else {
        // "Instant": lisciamento doppio esponenziale (Brown, livello + velocità). Segue una virata a velocità
        // costante senza restare indietro. Se la correzione resta a lungo vicina al bordo, il filtro diventa
        // più svelto (deciso sulla parte lenta, non sul tremolio).
        if (!camPronta_) { livelloCam_ = percorso_; velCam_ = {}; occupato_ = 0; camPronta_ = true; }
        const double tau = 0.08 + 0.20 * q;
        const Moto previsto = livelloCam_ + velCam_ * dtMedio_;
        Moto e = percorso_ - previsto;
        e.s = 0;
        occupato_ += (occupazione(e, L) - occupato_) * (1 - std::exp(-dtMedio_ / 0.12));
        const double te = tau * (1 - 0.5 * std::min(1.0, std::max(0.0, (occupato_ - 0.45) / 0.55)));
        const double th = std::exp(-dtMedio_ / te);
        livelloCam_ = previsto + e * (1 - th * th);
        velCam_ = velCam_ + e * ((1 - th) * (1 - th) / dtMedio_);
        Moto c = percorso_ - livelloCam_;
        c.s = 0;
        disegna(f, t, limita(c, L));
    }
}

// --- disegno sulla scheda video

bool Uscita::superfici(int w, int h) {
    if (w == ow_ && h == oh_ && out_) return true;
    leggi(true);                                     // le copie vecchie hanno l'altra misura
    inVolo_.clear();
    rilascia(srvOut_); rilascia(rtOut_); rilascia(rtLuma_); rilascia(rtCroma_);
    rilascia(out_); rilascia(luma_); rilascia(croma_);
    for (int i = 0; i < kGiro; i++) { rilascia(copiaY_[i]); rilascia(copiaC_[i]); }
    ow_ = oh_ = 0;
    pronta_ = false;
    const UINT rt = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    bool ok = tessitura2D(dev_, w, h, DXGI_FORMAT_B8G8R8A8_UNORM, rt, D3D11_USAGE_DEFAULT, 0, &out_) &&
              tessitura2D(dev_, w, h, DXGI_FORMAT_R8_UNORM, D3D11_BIND_RENDER_TARGET, D3D11_USAGE_DEFAULT, 0, &luma_) &&
              tessitura2D(dev_, w / 2, h / 2, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET, D3D11_USAGE_DEFAULT, 0, &croma_) &&
              SUCCEEDED(dev_->CreateRenderTargetView(out_, nullptr, &rtOut_)) &&
              SUCCEEDED(dev_->CreateShaderResourceView(out_, nullptr, &srvOut_)) &&
              SUCCEEDED(dev_->CreateRenderTargetView(luma_, nullptr, &rtLuma_)) &&
              SUCCEEDED(dev_->CreateRenderTargetView(croma_, nullptr, &rtCroma_));
    for (int i = 0; ok && i < kGiro; i++)
        ok = tessitura2D(dev_, w, h, DXGI_FORMAT_R8_UNORM, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ, &copiaY_[i]) &&
             tessitura2D(dev_, w / 2, h / 2, DXGI_FORMAT_R8G8_UNORM, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ, &copiaC_[i]);
    if (ok) { ow_ = w; oh_ = h; }
    return ok;
}

/// Legge le copie già pronte (senza aspettare la scheda video, salvo `aspetta`) e le passa al codificatore.
void Uscita::leggi(bool aspetta) {
    while (!inVolo_.empty()) {
        const int i = inVolo_.front().first;
        const double t = inVolo_.front().second;
        const bool tutte = aspetta || int(inVolo_.size()) >= kGiro;
        const UINT fl = tutte ? 0 : D3D11_MAP_FLAG_DO_NOT_WAIT;
        D3D11_MAPPED_SUBRESOURCE my, mc;
        HRESULT hr = ctx_->Map(copiaY_[i], 0, D3D11_MAP_READ, fl, &my);
        if (hr == DXGI_ERROR_WAS_STILL_DRAWING) return;
        if (FAILED(hr)) { inVolo_.pop_front(); continue; }
        if (FAILED(ctx_->Map(copiaC_[i], 0, D3D11_MAP_READ, 0, &mc))) { ctx_->Unmap(copiaY_[i], 0); inVolo_.pop_front(); continue; }
        inVolo_.pop_front();
        AVFrame *o = prodotta ? av_frame_alloc() : nullptr;
        if (o) {
            o->format = AV_PIX_FMT_NV12;
            o->width = ow_; o->height = oh_;
            o->color_range = AVCOL_RANGE_MPEG;
            o->colorspace = AVCOL_SPC_BT709;
            o->color_primaries = AVCOL_PRI_BT709;
            o->color_trc = AVCOL_TRC_BT709;
            if (av_frame_get_buffer(o, 32) >= 0) {
                for (int y = 0; y < oh_; y++)
                    std::memcpy(o->data[0] + ptrdiff_t(y) * o->linesize[0], static_cast<uint8_t *>(my.pData) + size_t(y) * my.RowPitch, size_t(ow_));
                for (int y = 0; y < oh_ / 2; y++)
                    std::memcpy(o->data[1] + ptrdiff_t(y) * o->linesize[1], static_cast<uint8_t *>(mc.pData) + size_t(y) * mc.RowPitch, size_t(ow_ / 2 * 2));
                prodotta(o, t);
            }
            av_frame_free(&o);
        }
        ctx_->Unmap(copiaC_[i], 0);
        ctx_->Unmap(copiaY_[i], 0);
    }
}


void Uscita::disegna(const AVFrame *f, double t, const Moto &c) {
    int ow, oh;
    dimensioni(imp_.formato, ow, oh);
    if (!superfici(ow, oh)) return;
    // immagine dei goggles nelle tessiture dell'uscita
    const int cw = (f->width + 1) / 2, ch = (f->height + 1) / 2;
    if (iw_ != f->width || ih_ != f->height) {
        for (int i = 0; i < 3; i++) { rilascia(sin_[i]); rilascia(tin_[i]); }
        iw_ = ih_ = 0;
        for (int i = 0; i < 3; i++)
            if (!tessitura2D(dev_, i ? cw : f->width, i ? ch : f->height, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE,
                             D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE, &tin_[i]) ||
                FAILED(dev_->CreateShaderResourceView(tin_[i], nullptr, &sin_[i]))) return;
        iw_ = f->width; ih_ = f->height;
    }
    for (int i = 0; i < 3; i++) {
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(ctx_->Map(tin_[i], 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
        const int w = i ? cw : f->width, h = i ? ch : f->height;
        for (int y = 0; y < h; y++)
            std::memcpy(static_cast<uint8_t *>(m.pData) + size_t(y) * m.RowPitch, f->data[i] + ptrdiff_t(y) * f->linesize[i], size_t(w));
        ctx_->Unmap(tin_[i], 0);
    }
    double mx, my, mezza, spost;
    margini(mx, my, mezza, spost);
    const bool pieno = f->format == AV_PIX_FMT_YUVJ420P || f->color_range == AVCOL_RANGE_JPEG;
    float p[56];
    parametri(p, ow, oh, f->width, f->height, mezza, spost, c, imp_.logo, pieno, true);
    for (int i = 44; i < 56; i++) p[i] = 0;
    ctx_->UpdateSubresource(cb_, 0, nullptr, p, 0, 0);

    ID3D11ShaderResourceView *nessuna[6] = {};
    ctx_->PSSetShaderResources(0, 6, nessuna);
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->IASetInputLayout(nullptr);
    ctx_->VSSetShader(vs_, nullptr, 0);
    ctx_->PSSetSamplers(0, 1, &sam_);
    ctx_->PSSetConstantBuffers(0, 1, &cb_);
    ctx_->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    ctx_->RSSetState(nullptr);
    D3D11_VIEWPORT vp = { 0, 0, float(ow), float(oh), 0, 1 };
    ctx_->RSSetViewports(1, &vp);
    ctx_->OMSetRenderTargets(1, &rtOut_, nullptr);
    ID3D11ShaderResourceView *srv[6] = { sin_[0], sin_[1], sin_[2], srvLogo_, srvLut_, nullptr };
    ctx_->PSSetShaderResources(0, 6, srv);
    ctx_->PSSetShader(psElabora_, nullptr, 0);
    ctx_->Draw(3, 0);
    pronta_ = true;

    if (!prodotta) return;
    // NV12 per il codificatore
    ctx_->PSSetShaderResources(0, 6, nessuna);
    ctx_->OMSetRenderTargets(1, &rtLuma_, nullptr);
    ctx_->PSSetShaderResources(0, 1, &srvOut_);
    ctx_->PSSetShader(psLuma_, nullptr, 0);
    ctx_->Draw(3, 0);
    D3D11_VIEWPORT v2 = { 0, 0, float(ow / 2), float(oh / 2), 0, 1 };
    ctx_->RSSetViewports(1, &v2);
    ctx_->OMSetRenderTargets(1, &rtCroma_, nullptr);
    ctx_->PSSetShader(psCroma_, nullptr, 0);
    ctx_->Draw(3, 0);
    ctx_->PSSetShaderResources(0, 6, nessuna);
    ctx_->OMSetRenderTargets(0, nullptr, nullptr);
    if (int(inVolo_.size()) >= kGiro) leggi(true);
    const int i = prossima_;
    prossima_ = (prossima_ + 1) % kGiro;
    ctx_->CopyResource(copiaY_[i], luma_);
    ctx_->CopyResource(copiaC_[i], croma_);
    inVolo_.emplace_back(i, t);
    leggi(false);
}
