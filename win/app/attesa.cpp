// Schermata d'attesa e apertura: stessi disegni e tempi di mac/app/Animazione.swift e Apertura.swift.
// Le coordinate della scena sono quelle del Mac (440×170, y verso l'alto): una matrice le capovolge.
#include "attesa.h"
#include <algorithm>
#include <cmath>
namespace Gdiplus { using std::min; using std::max; }
#include <objidl.h>
#include <shlwapi.h>
#include <gdiplus.h>
#include "versione.h"

using namespace Gdiplus;

namespace attesa {
namespace {

ULONG_PTR g_token = 0;
Bitmap *g_logo = nullptr;                    // logo IMFPV (risorsa 2, logo.jpg)
constexpr double kLargo = 440, kAlto = 170;  // scena, in punti del Mac
constexpr double kPi = 3.14159265358979;

double dolce(double t, double da, double a) {
    const double x = std::min(1.0, std::max(0.0, (t - da) / (a - da)));
    return x * x * (3 - 2 * x);
}

void caricaLogo() {
    if (g_logo) return;
    HMODULE m = GetModuleHandleW(nullptr);
    HRSRC r = FindResourceW(m, MAKEINTRESOURCEW(2), MAKEINTRESOURCEW(10));   // RT_RCDATA
    if (!r) return;
    HGLOBAL g = LoadResource(m, r);
    const void *p = g ? LockResource(g) : nullptr;
    if (!p) return;
    IStream *s = SHCreateMemStream(static_cast<const BYTE *>(p), UINT(SizeofResource(m, r)));
    if (!s) return;
    Bitmap *b = Bitmap::FromStream(s);
    s->Release();
    if (b && b->GetLastStatus() == Ok) g_logo = b; else delete b;
}

/// Disegno con una trasparenza generale (come c.setAlpha del Mac).
struct Pennello {
    Graphics &g;
    double A = 1;
    Color col(double grigio, double a = 1) const { return col(grigio, grigio, grigio, a); }
    Color col(double r, double v, double b, double a) const {
        auto c = [](double x) { return BYTE(std::lround(std::min(1.0, std::max(0.0, x)) * 255)); };
        return Color(c(a * A), c(r), c(v), c(b));
    }
};

const double kG[3] = { 0xfe / 255.0, 0xd4 / 255.0, 0x01 / 255.0 };   // giallo IMFPV

GraphicsPath *rettangoloTondo(double x, double y, double w, double h, double r) {
    auto *p = new GraphicsPath();
    const REAL d = REAL(2 * r);
    p->AddArc(REAL(x), REAL(y), d, d, 180, 90);
    p->AddArc(REAL(x + w) - d, REAL(y), d, d, 270, 90);
    p->AddArc(REAL(x + w) - d, REAL(y + h) - d, d, d, 0, 90);
    p->AddArc(REAL(x), REAL(y + h) - d, d, d, 90, 90);
    p->CloseFigure();
    return p;
}

void riempiTraccia(Pennello &q, GraphicsPath *p, Color riempi, Color bordo, double spessore) {
    SolidBrush b(riempi);
    q.g.FillPath(&b, p);
    if (spessore > 0) {
        Pen n(bordo, REAL(spessore));
        n.SetLineJoin(LineJoinRound);
        q.g.DrawPath(&n, p);
    }
}

void cerchio(Pennello &q, double x, double y, double r, Color c) {
    SolidBrush b(c);
    q.g.FillEllipse(&b, REAL(x - r), REAL(y - r), REAL(2 * r), REAL(2 * r));
}

// --- scena (coordinate del Mac, y verso l'alto: la matrice della Graphics le capovolge)

void goggles(Pennello &q, double t) {
    for (double x : { -74.0, 66.0 }) {                                  // antenne ai lati
        GraphicsPath *p = rettangoloTondo(x, -12, 8, 30, 4);
        riempiTraccia(q, p, q.col(0.2), q.col(0.75), 1.6);
        delete p;
    }
    auto corpo = [] {
        auto *p = new GraphicsPath();
        auto c = [&](double x1, double y1, double x2, double y2, double x3, double y3, double x0, double y0) {
            p->AddBezier(REAL(x0), REAL(y0), REAL(x1), REAL(y1), REAL(x2), REAL(y2), REAL(x3), REAL(y3));
        };
        c(-25, 36, 25, 36, 54, 29, -54, 29);
        c(65, 27, 68, 14, 67, -2, 54, 29);
        c(66, -24, 57, -34, 40, -33, 67, -2);
        c(18, -32, 16, -20, 0, -20, 40, -33);
        c(-16, -20, -18, -32, -40, -33, 0, -20);
        c(-57, -34, -66, -24, -67, -2, -40, -33);
        c(-68, 14, -65, 27, -54, 29, -67, -2);
        p->CloseFigure();
        return p;
    };
    GraphicsPath *p = corpo();
    riempiTraccia(q, p, q.col(0.2), q.col(0.92), 2.4);
    delete p;
    p = corpo();
    Matrix m(0.84f, 0, 0, 0.76f, 0, 1);                                  // come CGAffineTransform(0,1).scaledBy
    p->Transform(&m);
    riempiTraccia(q, p, q.col(0.07), Color(), 0);
    delete p;
    for (double x : { -26.0, 26.0 }) {                                  // telecamere frontali
        cerchio(q, x, 0, 9, q.col(0.16));
        Pen n(q.col(0.6), 1.4f);
        q.g.DrawEllipse(&n, REAL(x - 9), -9.f, 18.f, 18.f);
        cerchio(q, x, 0, 3, q.col(kG[0], kG[1], kG[2], 0.65 + 0.35 * std::sin(t * 2.5)));
    }
}

/// Il volo sullo schermo del PC: orizzonte che si inclina, terreno che scorre, porte da attraversare.
void volo(Pennello &q, double qx, double qy, double qw, double qh, double t, double alfa) {
    const double A0 = q.A;
    q.A *= alfa;
    SolidBrush cielo(q.col(0.13, 0.2, 0.3, 1));
    q.g.FillRectangle(&cielo, REAL(qx), REAL(qy), REAL(qw), REAL(qh));
    GraphicsState st = q.g.Save();
    q.g.TranslateTransform(REAL(qx + qw / 2), REAL(qy + qh / 2 + 4 * std::sin(t * 1.1)));
    q.g.RotateTransform(REAL(0.22 * std::sin(t * 1.4) * 180 / kPi));
    SolidBrush terra(q.col(0.1, 0.12, 0.1, 1));
    q.g.FillRectangle(&terra, -120.f, -120.f, 240.f, 120.f);
    Pen righe(q.col(kG[0], kG[1], kG[2], 0.45), 0.8f);
    for (int k = -6; k <= 6; k++) q.g.DrawLine(&righe, 0.f, 0.f, REAL(k * 40), -70.f);
    for (int k = 0; k < 6; k++) {
        const double z = k + 1 - std::fmod(t * 1.6, 1.0);
        const double y = -14 / std::max(0.12, z);
        q.g.DrawLine(&righe, -140.f, REAL(y), 140.f, REAL(y));
    }
    Pen orizzonte(q.col(1, 0.8), 1.f);
    q.g.DrawLine(&orizzonte, -140.f, 0.f, 140.f, 0.f);
    const double z = 1 - std::fmod(t / 1.5, 1.0);                       // porta che si avvicina
    const double l = 6 / std::max(0.06, z);
    Pen porta(q.col(kG[0], kG[1], kG[2], std::min(1.0, (1 - z) * 2)), REAL(std::max(1.0, l * 0.12)));
    q.g.DrawRectangle(&porta, REAL(-l), REAL(-l * 0.7), REAL(l * 2), REAL(l * 1.7));
    q.g.Restore(st);
    q.A = A0;
}

void pc(Pennello &q, double t, double video) {
    const double fx = -58, fy = 60, fw = 116, fh = 78;
    GraphicsPath *p = rettangoloTondo(fx, fy, fw, fh, 7);
    riempiTraccia(q, p, q.col(0.16), q.col(0.92), 2.4);
    delete p;
    const double dx = fx + 5, dy = fy + 5, dw = fw - 10, dh = fh - 10;
    GraphicsState st = q.g.Save();
    p = rettangoloTondo(dx, dy, dw, dh, 3);
    q.g.SetClip(p, CombineModeIntersect);
    delete p;
    SolidBrush nero(q.col(0.04));
    q.g.FillRectangle(&nero, REAL(dx), REAL(dy), REAL(dw), REAL(dh));
    if (video < 1)                                                      // in attesa: tre puntini
        for (int k = 0; k < 3; k++) {
            const double a = (0.25 + 0.6 * std::max(0.0, std::sin(t * 4 - k * 0.9))) * (1 - video);
            cerchio(q, (k - 1) * 13, dy + dh / 2, 2.5, q.col(1, a));
        }
    if (video > 0) volo(q, dx, dy, dw, dh, t, video);
    q.g.Restore(st);
    auto *b = new GraphicsPath();                                       // base del portatile
    b->AddLine(-74.f, 59.f, 74.f, 59.f);
    b->AddBezier(74.f, 59.f, 74.f, 53.f, 70.f, 50.f, 64.f, 50.f);
    b->AddLine(64.f, 50.f, -64.f, 50.f);
    b->AddBezier(-64.f, 50.f, -70.f, 50.f, -74.f, 53.f, -74.f, 59.f);
    b->CloseFigure();
    riempiTraccia(q, b, q.col(0.2), q.col(0.92), 2.4);
    delete b;
    p = rettangoloTondo(-13, 56, 26, 3, 1.5);
    riempiTraccia(q, p, q.col(0.92), Color(), 0);
    delete p;
}

/// Tre puntini gialli che vanno dai goggles al PC.
template <class F> void corrono(Pennello &q, double u, F p) {
    for (int k = 0; k < 3; k++) {
        const double s = std::fmod(u * 0.6 + k / 3.0, 1.0);
        const PointF c = p(s);
        cerchio(q, c.X, c.Y, 4.2, Color(BYTE(128 * q.A), 0, 0, 0));
        cerchio(q, c.X, c.Y, 3.2, q.col(kG[0], kG[1], kG[2], std::sin(s * kPi)));
    }
}

void wifi(Pennello &q, double u) {
    const double x = 223, y = 84;
    const double passo = std::fmod(u * 1.3, 1.0) * 4;
    cerchio(q, x, y, 4, q.col(kG[0], kG[1], kG[2], 1));
    for (int k = 0; k < 3; k++) {
        const double a = 0.22 + 0.78 * std::max(0.0, 1 - std::fabs(passo - k - 0.8));
        Pen n(q.col(kG[0], kG[1], kG[2], a), 4.5f);
        n.SetStartCap(LineCapRound); n.SetEndCap(LineCapRound);
        const double r = 14 + 11.0 * k;
        q.g.DrawArc(&n, REAL(x - r), REAL(y - r), REAL(2 * r), REAL(2 * r), 45, 90);   // verso l'alto (y capovolta)
    }
    corrono(q, u, [](double s) { return PointF(REAL(182 + 80 * s), 66); });
}

void ilCavo(Pennello &q, double u) {
    auto p = [](double s) {
        const double r = 1 - s, ka = r * r * r, kb = 3 * r * r * s, kd = 3 * r * s * s, ke = s * s * s;
        return PointF(REAL(174 * ka + 222 * kb + 212 * kd + 262 * ke), REAL(82 * ka + 84 * kb + 20 * kd + 55 * ke));
    };
    const double fin = dolce(u, 0.1, 1.2);
    PointF pt[41];
    for (int k = 0; k <= 40; k++) pt[k] = p(k / 40.0 * fin);
    Pen n(q.col(0.85), 4.5f);
    n.SetStartCap(LineCapRound); n.SetEndCap(LineCapRound); n.SetLineJoin(LineJoinRound);
    q.g.DrawLines(&n, pt, 41);
    for (const PointF &c : { p(0), p(fin) }) {                          // spine
        GraphicsPath *r = rettangoloTondo(c.X - 7, c.Y - 4.5, 14, 9, 2.5);
        riempiTraccia(q, r, q.col(kG[0], kG[1], kG[2], 1), Color(), 0);
        delete r;
    }
    if (u > 1.2) corrono(q, u, p);
}

/// Scritta della scena, dritta (fuori dalla matrice capovolta): x centro e y della base in punti della scena.
void scritta(Graphics &g, const Matrix &m, double k, const wchar_t *s, double x, Color c, const FontFamily &fam) {
    Font f(&fam, REAL(12 * k), FontStyleBold, UnitPixel);
    PointF a(REAL(x), 8);
    m.TransformPoints(&a);                                              // punto in basso, al centro
    StringFormat sf;
    sf.SetAlignment(StringAlignmentCenter);
    sf.SetLineAlignment(StringAlignmentFar);
    SolidBrush b(c);
    g.DrawString(s, -1, &f, a, &sf, &b);
}

void scena(Graphics &g, double sx, double sy, double sw, Modo modo, double t, double A, const FontFamily &fam) {
    const double k = sw / kLargo;
    Matrix m(REAL(k), 0, 0, REAL(-k), REAL(sx), REAL(sy + kAlto * k));  // y del Mac verso l'alto
    const double entra = dolce(t, 0, 0.9), ciclo = 5, tl = std::max(0.0, t - 0.7);
    double u = tl, vis = dolce(u, 0, 0.4), video = 0;
    bool cavo = modo == attesa::cavo;
    if (modo == cerca) {
        cavo = int(tl / ciclo) % 2 == 1;
        u = std::fmod(tl, ciclo);
        vis = dolce(u, 0, 0.4) * (1 - dolce(u, 4.5, 5));
        video = dolce(u, 1.5, 2.1) * (1 - dolce(u, 4.4, 4.9));
    }
    Pennello q{ g, A * entra };
    GraphicsState st = g.Save();
    g.SetTransform(&m);
    g.TranslateTransform(REAL(95 - 40 * (1 - entra)), 88);
    goggles(q, t);
    g.SetTransform(&m);
    g.TranslateTransform(REAL(345 + 40 * (1 - entra)), 0);
    pc(q, t, video);
    g.SetTransform(&m);
    q.A = A * entra * vis;
    if (cavo) ilCavo(q, u); else wifi(q, u);
    g.Restore(st);
    Pennello d{ g, A * entra };
    scritta(g, m, k, L"Goggles", 95, d.col(0.55), fam);
    scritta(g, m, k, L"PC", 345, d.col(0.55), fam);
    d.A = A * entra * vis;
    scritta(g, m, k, cavo ? L"USB-C cable" : L"Wi-Fi", 223, d.col(kG[0], kG[1], kG[2], 1), fam);
}

/// Logo tondo nel cerchio (x, y, r), bordi lisciati.
void logoTondo(Graphics &g, double x, double y, double r, double alfa) {
    if (r < 1) return;
    SolidBrush nero(Color(BYTE(255 * alfa), 0, 0, 0));
    g.FillEllipse(&nero, REAL(x - r), REAL(y - r), REAL(2 * r), REAL(2 * r));
    if (!g_logo) return;
    ImageAttributes ia;
    ColorMatrix cm = { { { 1, 0, 0, 0, 0 }, { 0, 1, 0, 0, 0 }, { 0, 0, 1, 0, 0 }, { 0, 0, 0, REAL(alfa), 0 }, { 0, 0, 0, 0, 1 } } };
    ia.SetColorMatrix(&cm);
    const RectF dove(REAL(x - r), REAL(y - r), REAL(2 * r), REAL(2 * r));
    TextureBrush tb(g_logo, RectF(0, 0, REAL(g_logo->GetWidth()), REAL(g_logo->GetHeight())), &ia);
    tb.ScaleTransform(dove.Width / REAL(g_logo->GetWidth()), dove.Height / REAL(g_logo->GetHeight()), MatrixOrderAppend);
    tb.TranslateTransform(dove.X, dove.Y, MatrixOrderAppend);
    g.FillEllipse(&tb, dove);
}

SizeF misura(Graphics &g, const wchar_t *s, const Font &f) {
    RectF r;
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces);
    g.MeasureString(s, -1, &f, PointF(0, 0), &sf, &r);
    return SizeF(r.Width, r.Height);
}

void testoA(Graphics &g, const wchar_t *s, const Font &f, double x, double y, Color c) {
    SolidBrush b(c);
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces);
    g.DrawString(s, -1, &f, PointF(REAL(x), REAL(y)), &sf, &b);
}

/// "IM-LINK" giallo e " Win" bianco; a2: trasparenza e scorrimento di " Win" (apertura).
void nome(Graphics &g, const Font &f, double cx, double top, double a1, double a2, double scivola) {
    const SizeF l1 = misura(g, L"IM-LINK", f), l2 = misura(g, L" Win", f);
    const double x = cx - (l1.Width + l2.Width * a2) * 0.5;
    testoA(g, L"IM-LINK", f, x, top + scivola * (1 - a1), Color(BYTE(255 * a1), 0xfe, 0xd4, 0x01));
    if (a2 > 0) testoA(g, L" Win", f, x + l1.Width + 40 * (1 - a2) * (f.GetSize() / 34), top, Color(BYTE(255 * a2), 255, 255, 255));
}

const FontFamily &famiglia(const wchar_t *nome, const wchar_t *riserva) {
    // famiglie create una volta (thread del disegno); se manca "Segoe UI Black" ecc. si usa la riserva
    struct Voce { std::wstring n; FontFamily *f; };
    static Voce v[4];
    for (Voce &x : v) if (x.f && x.n == nome) return *x.f;
    for (Voce &x : v) if (!x.f) {
        x.n = nome;
        x.f = new FontFamily(nome);
        if (!x.f->IsAvailable()) { delete x.f; x.f = new FontFamily(riserva); }
        if (!x.f->IsAvailable()) { delete x.f; x.f = FontFamily::GenericSansSerif()->Clone(); }
        return *x.f;
    }
    static FontFamily ultima(riserva);
    return ultima;
}

}  // namespace

bool avvia() {
    GdiplusStartupInput in;
    return GdiplusStartup(&g_token, &in, nullptr) == Ok;
}

void chiudi() {
    delete g_logo; g_logo = nullptr;
    if (g_token) GdiplusShutdown(g_token);
    g_token = 0;
}

Cartello disegna(int w, int h, int dpi, const Testi &tx, Modo modo, double tScena, double tAp) {
    Cartello c;
    if (w < 1 || h < 1) return c;
    caricaLogo();
    c.w = w; c.h = h;
    c.px.assign(size_t(w) * h, 0xff000000u);
    Bitmap bm(w, h, w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE *>(c.px.data()));
    Graphics g(&bm);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    const double k = dpi / 96.0;
    const FontFamily &pesante = famiglia(L"Segoe UI Black", L"Segoe UI"), &semi = famiglia(L"Segoe UI Semibold", L"Segoe UI"),
                     &normale = famiglia(L"Segoe UI", L"Arial");
    WCHAR nf[LF_FACESIZE] = {};
    pesante.GetFamilyName(nf);
    Font fNome(&pesante, REAL(34 * k), wcscmp(nf, L"Segoe UI Black") == 0 ? FontStyleRegular : FontStyleBold, UnitPixel);
    WCHAR ns[LF_FACESIZE] = {};
    semi.GetFamilyName(ns);
    Font fTitolo(&semi, REAL(19 * k), wcscmp(ns, L"Segoe UI Semibold") == 0 ? FontStyleRegular : FontStyleBold, UnitPixel);
    Font fAiuto(&normale, REAL(14 * k), FontStyleRegular, UnitPixel);
    Font fVer(&normale, REAL(11 * k), FontStyleRegular, UnitPixel);
    Font fTasti(&normale, REAL(12 * k), FontStyleRegular, UnitPixel);

    // colonna centrata come sul Mac: logo, nome, versione, scena, titolo, spiegazione
    const double basso = 34 * k;                                        // riga dei tasti in fondo
    const double logo = 90 * k;
    const double hNome = misura(g, L"IM-LINK Win", fNome).Height;
    const wchar_t *ver = L"version " IML_VERSIONE_W;
    const double hVer = misura(g, ver, fVer).Height;
    double sw = std::min({ 0.46 * w, 0.9 * w, 0.34 * h * kLargo / kAlto });
    const double sh = sw * kAlto / kLargo;
    const double la = std::min(440 * k, w - 40 * k);
    const double hTit = misura(g, tx.titolo.c_str(), fTitolo).Height;
    RectF rAiuto;
    StringFormat centro;
    centro.SetAlignment(StringAlignmentCenter);
    g.MeasureString(tx.aiuto.c_str(), -1, &fAiuto, RectF(0, 0, REAL(std::max(10.0, la)), 10000), &centro, &rAiuto);
    const double hAiuto = tx.aiuto.empty() ? 0 : rAiuto.Height;
    const double tot = logo + 10 * k + hNome + 2 * k + hVer + 20 * k + sh + 20 * k + hTit + 10 * k + hAiuto;
    double y = std::max(8 * k, (h - basso - tot) / 2);
    const double cx = w / 2.0;
    const double yLogo = y + logo / 2;
    const double yNome = y + logo + 10 * k;
    const double yVer = yNome + hNome + 2 * k;
    const double yScena = yVer + hVer + 20 * k;
    const double yTit = yScena + sh + 20 * k;
    const double yAiuto = yTit + hTit + 10 * k;

    const bool apertura = tAp >= 0 && tAp < kApertura;
    const double resto = tAp < 0 ? 1 : dolce(tAp, kApertura, kApertura + 0.6);   // le altre parti compaiono dopo
    if (apertura) {
        const double t = tAp, raggio = std::min(w, h) * 0.18;
        const double va = dolce(t, 2.0, kApertura);
        auto fra = [&](double a, double b) { return a + (b - a) * va; };
        const double x = fra(cx, cx), yy = fra(h * 0.44, yLogo);
        const double r = fra(raggio * (0.85 + 0.15 * dolce(t, 0, 1.4)), logo / 2);
        logoTondo(g, x, yy, r, dolce(t, 0.1, 0.8));
        const double a1 = dolce(t, 0.8, 1.2), a2 = dolce(t, 1.3, 1.7);
        if (a1 > 0) {
            const double grande = std::max(1.0, std::min({ w / k / 420, h / k / 420, 1.6 })), s = fra(grande, 1);
            Font fGrande(&pesante, REAL(34 * k * s), fNome.GetStyle(), UnitPixel);
            const double hg = misura(g, L"IM-LINK", fGrande).Height;
            const double centroY = fra(h * 0.44 + raggio * 1.5, yNome + hNome / 2);
            nome(g, fGrande, fra(cx, cx), centroY - hg / 2, a1, a2, 18 * k);
        }
    } else {
        logoTondo(g, cx, yLogo, logo / 2, 1);
        nome(g, fNome, cx, yNome, 1, 1, 0);
    }
    if (resto > 0 && !apertura) {
        const BYTE a = BYTE(255 * resto);
        const SizeF lv = misura(g, ver, fVer);
        testoA(g, ver, fVer, cx - lv.Width / 2, yVer, Color(a, 128, 128, 128));
        if (sh > 20 * k) scena(g, cx - sw / 2, yScena, sw, modo, tScena, resto, normale);
        const SizeF lt = misura(g, tx.titolo.c_str(), fTitolo);
        testoA(g, tx.titolo.c_str(), fTitolo, cx - lt.Width / 2, yTit,
               Color(a, GetRValue(tx.colore), GetGValue(tx.colore), GetBValue(tx.colore)));
        SolidBrush grigio(Color(a, 158, 158, 158));
        g.DrawString(tx.aiuto.c_str(), -1, &fAiuto, RectF(REAL(cx - la / 2), REAL(yAiuto), REAL(la), REAL(std::max(0.0, h - basso - yAiuto))),
                     &centro, &grigio);
    }
    // in fondo: avviso del momento e tasti
    if (!tx.avviso.empty()) {
        Font fAvv(&semi, REAL(14 * k), fTitolo.GetStyle(), UnitPixel);
        SolidBrush giallo(Color(255, 0xfe, 0xd4, 0x01));
        g.DrawString(tx.avviso.c_str(), -1, &fAvv, RectF(0, REAL(h - 58 * k), REAL(w), REAL(24 * k)), &centro, &giallo);
    }
    SolidBrush grigioT(Color(255, 160, 160, 160));
    g.DrawString(tx.tasti.c_str(), -1, &fTasti, RectF(0, REAL(h - 26 * k), REAL(w), REAL(22 * k)), &centro, &grigioT);
    g.Flush(FlushIntentionSync);
    return c;
}

}  // namespace attesa
