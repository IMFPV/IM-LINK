#include "pannello.h"
#include "diretta.h"

namespace {
const char *const kIndirizziTap[4] = { "auto", "192.168.60.2:5901", "192.168.2.1:5901", "127.0.0.1:5901" };
int indiceTap(const std::string &a) {
    for (int i = 0; i < 4; i++) if (a == kIndirizziTap[i]) return i;
    return -1;
}
}  // namespace
#include <commdlg.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

constexpr COLORREF kGiallo = RGB(0xfe, 0xd4, 0x01), kSfondo = RGB(23, 23, 23), kControllo = RGB(58, 58, 60),
                   kScelto = RGB(99, 99, 102), kBianco = RGB(255, 255, 255), kSecondario = RGB(152, 152, 157),
                   kTerziario = RGB(110, 110, 115), kSpento = RGB(80, 80, 84), kLinea = RGB(50, 50, 52),
                   kRosso = RGB(0xff, 0x45, 0x3a), kRossoScuro = RGB(140, 0, 0);

struct Penna {
    HDC dc;
    int dpi;
    int k(int n) const { return MulDiv(n, dpi, 96); }
    void testo(RECT r, const std::wstring &t, int pt, int peso, COLORREF c, UINT come) const {
        HFONT f = CreateFontW(-k(pt), 0, 0, 0, peso, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        HGDIOBJ v = SelectObject(dc, f);
        SetTextColor(dc, c);
        DrawTextW(dc, t.c_str(), -1, &r, come | DT_NOPREFIX);
        SelectObject(dc, v);
        DeleteObject(f);
    }
    int altezzaTesto(int w, const std::wstring &t, int pt) const {
        RECT r = { 0, 0, w, 0 };
        HFONT f = CreateFontW(-k(pt), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        HGDIOBJ v = SelectObject(dc, f);
        DrawTextW(dc, t.c_str(), -1, &r, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
        SelectObject(dc, v);
        DeleteObject(f);
        return r.bottom;
    }
    void tondo(RECT r, int raggio, COLORREF c) const {
        HBRUSH b = CreateSolidBrush(c);
        HGDIOBJ vb = SelectObject(dc, b), vp = SelectObject(dc, GetStockObject(NULL_PEN));
        RoundRect(dc, r.left, r.top, r.right + 1, r.bottom + 1, raggio, raggio);
        SelectObject(dc, vp); SelectObject(dc, vb);
        DeleteObject(b);
    }
};

std::wstring nomeDi(const std::wstring &p) { return p.substr(p.find_last_of(L"\\/") + 1); }

}  // namespace

bool Pannello::attivo(Id id) const {
    switch (id) {
    case kSalva: case kRallenty: return imp.replay;
    case kIntensita: return imp.stab != 0;
    case kCampo: return imp.fisheye;
    case kInquadra: return imp.formato != 0 || imp.zoom > 1;
    case kAzzera: return imp.luminosita != 0 || imp.contrasto != 1 || imp.saturazione != 1;
    case kLutForza: return !imp.lut.empty();
    case kAngolo: case kLogoDim: return imp.logo;
    case kHdmiSorgente: return !imp.hdmiSchermo.empty();
    case kServizio: case kQualita: case kChiave: case kFormato: return !inDiretta;   // non si cambiano in onda
    case kMicVol: return !imp.mic.empty();
    case kTapIndirizzo: return imp.imtap;
    case kMusicaVol: return !imp.musica.empty();
    default: return true;
    }
}

double Pannello::valore(Id id, double &mn, double &mx) const {
    mn = 0; mx = 1;
    switch (id) {
    case kIntensita: return imp.intensita;
    case kCampo: mn = 120; mx = 175; return imp.campoLente;
    case kZoom: mn = 1; mx = 2; return imp.zoom;
    case kInquadra: mn = -1; return imp.inquadratura;
    case kLum: mn = -1; return imp.luminosita;
    case kCon: mx = 2; return imp.contrasto;
    case kSat: mx = 2; return imp.saturazione;
    case kLutForza: return imp.lutForza;
    case kLogoDim: mn = 0.5; mx = 2; return imp.logoDim;
    case kMicVol: mx = 2; return imp.micVol;
    case kMusicaVol: return imp.musicaVol;
    default: return 0;
    }
}

void Pannello::metti(Id id, double v) {
    const double c = std::round(v * 100) / 100;        // passi dell'1%: così si torna esattamente a "com'è"
    switch (id) {
    case kIntensita: imp.intensita = v; break;
    case kCampo: imp.campoLente = std::round(v); break;
    case kZoom: imp.zoom = c; break;
    case kInquadra: imp.inquadratura = v; break;
    case kLum: imp.luminosita = c; break;
    case kCon: imp.contrasto = c; break;
    case kSat: imp.saturazione = c; break;
    case kLutForza: imp.lutForza = v; break;
    case kLogoDim: imp.logoDim = c; break;
    case kMicVol: imp.micVol = c; break;
    case kMusicaVol: imp.musicaVol = c; break;
    default: break;
    }
}

std::vector<std::wstring> Pannello::voci(Id id) const {
    switch (id) {
    case kRegistra: return { L"Output (as set here)", L"Original from goggles", L"Both (two files)", L"Whole window (with panel)" };
    case kStab: return { L"Off", L"Instant (no delay)", L"Smooth (+0.1–0.2 s)" };
    case kFormato: return { nomeFormato(0), nomeFormato(1), nomeFormato(2), nomeFormato(3) };
    case kAngolo: return { L"Top left", L"Top right", L"Bottom left", L"Bottom right" };
    case kLut: {
        std::vector<std::wstring> v = { L"Off" };
        if (!imp.lut.empty()) v.push_back(nomeDi(imp.lut));
        v.push_back(L"Choose .cube file…");
        return v;
    }
    case kHdmiSorgente: return { L"Output (clean, as set here)", L"Raw video (lowest delay)" };
    case kSorgente: return { L"DJI liveview (~10 Mbit/s)", L"IM-TAP stream (up to 60 Mbit/s)" };
    case kTapIndirizzo: {
        std::vector<std::wstring> v = { L"Auto (cable, Wi-Fi, adb)", L"192.168.60.2:5901 (USB-C cable)",
                                        L"192.168.2.1:5901 (goggles Wi-Fi)", L"127.0.0.1:5901 (adb)" };
        if (indiceTap(imp.imtapIndirizzo) < 0) v.push_back(std::wstring(imp.imtapIndirizzo.begin(), imp.imtapIndirizzo.end()));
        return v;
    }
    case kServizio: return { kServizi[0].nome, kServizi[1].nome, kServizi[2].nome, kServizi[3].nome };
    case kQualita: {
        std::vector<std::wstring> v;
        for (int q : kQualitaKbit) { wchar_t t[32]; swprintf(t, 32, L"%g Mbit/s", q / 1000.0); v.push_back(t); }
        return v;
    }
    case kMic: {
        std::vector<std::wstring> v = { L"Off" };
        bool trovato = false;
        for (const auto &m : microfoni) { v.push_back(m.second); trovato |= m.first == imp.mic; }
        if (!imp.mic.empty() && !trovato) v.push_back(L"Not connected");
        return v;
    }
    case kMusica: {
        std::vector<std::wstring> v = { L"Off" };
        if (!imp.musica.empty()) v.push_back(nomeDi(imp.musica));
        v.push_back(L"Choose audio file…");
        return v;
    }
    case kHdmi: {
        std::vector<std::wstring> v = { L"Off" };
        if (schermi.empty()) v.push_back(L"No external screen");
        for (const std::wstring &n : schermi) v.push_back(n);
        if (!imp.hdmiSchermo.empty() && std::find(schermi.begin(), schermi.end(), imp.hdmiSchermo) == schermi.end())
            v.push_back(imp.hdmiSchermo + L" (not connected)");
        return v;
    }
    case kLogoImg: {
        std::vector<std::wstring> v = { L"IMFPV" };
        if (!imp.logoFile.empty()) v.push_back(imp.logoNome);
        v.push_back(L"Choose image…");
        return v;
    }
    default: return {};
    }
}

int Pannello::scelta(Id id) const {
    switch (id) {
    case kRegistra: return imp.registra;
    case kStab: return imp.stab;
    case kFormato: return imp.formato;
    case kAngolo: return imp.angoloLogo;
    case kLut: return imp.lut.empty() ? 0 : 1;
    case kLogoImg: return imp.logoMio && !imp.logoFile.empty() ? 1 : 0;
    case kHdmiSorgente: return imp.hdmiUscita ? 0 : 1;
    case kSorgente: return imp.imtap ? 1 : 0;
    case kTapIndirizzo: { const int i = indiceTap(imp.imtapIndirizzo); return i < 0 ? 4 : i; }
    case kServizio: return imp.servizio;
    case kQualita: for (int i = 0; i < 4; i++) if (kQualitaKbit[i] == imp.kbit) return i; return 2;
    case kMic: {
        if (imp.mic.empty()) return 0;
        for (size_t i = 0; i < microfoni.size(); i++) if (microfoni[i].first == imp.mic) return int(i) + 1;
        return int(microfoni.size()) + 1;                          // "Not connected"
    }
    case kMusica: return imp.musica.empty() ? 0 : 1;
    case kHdmi: {
        if (imp.hdmiSchermo.empty()) return 0;
        const auto i = std::find(schermi.begin(), schermi.end(), imp.hdmiSchermo);
        if (i != schermi.end()) return int(i - schermi.begin()) + 1;
        return int(voci(kHdmi).size()) - 1;                        // "(not connected)"
    }
    default: return 0;
    }
}

std::wstring Pannello::scegliFile(HWND f, int tipo) {
    wchar_t nome[MAX_PATH] = L"";
    OPENFILENAMEW o = { sizeof o };
    o.hwndOwner = f;
    static const wchar_t *filtri[3] = { L"3D LUT (*.cube)\0*.cube\0", L"Images (PNG, JPG, BMP)\0*.png;*.jpg;*.jpeg;*.bmp\0",
                                        L"Audio (MP3, M4A, AAC, WAV, FLAC, OGG)\0*.mp3;*.m4a;*.aac;*.wav;*.flac;*.ogg\0" };
    static const wchar_t *titoli[3] = { L"Choose a 3D LUT (.cube) for the output video",
                                        L"Choose your logo. A PNG with a transparent background works best.",
                                        L"Choose music for the live stream (it loops)" };
    o.lpstrFilter = filtri[tipo];
    o.lpstrFile = nome;
    o.nMaxFile = MAX_PATH;
    o.lpstrTitle = titoli[tipo];
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    return GetOpenFileNameW(&o) ? std::wstring(nome) : std::wstring();
}

int Pannello::scegli(HWND f, Id id, int k) {
    const int n = int(voci(id).size());
    switch (id) {
    case kRegistra: imp.registra = k; break;
    case kStab: imp.stab = k; break;
    case kFormato: imp.formato = k; break;
    case kAngolo: imp.angoloLogo = k; break;
    case kHdmiSorgente: imp.hdmiUscita = k == 0; break;
    case kSorgente: imp.imtap = k == 1; break;
    case kTapIndirizzo: if (k < 4) imp.imtapIndirizzo = kIndirizziTap[k]; break;
    case kServizio: imp.servizio = std::clamp(k, 0, 3); break;
    case kQualita: imp.kbit = kQualitaKbit[std::clamp(k, 0, 3)]; break;
    case kMic:
        if (k == 0) imp.mic.clear();
        else if (k - 1 < int(microfoni.size())) imp.mic = microfoni[size_t(k - 1)].first;
        else return nulla;
        break;
    case kMusica:
        if (k == n - 1) {
            const std::wstring s = scegliFile(f, 2);
            if (s.empty()) return nulla;
            imp.musica = s;
        } else if (k == 0) imp.musica.clear();
        break;
    case kHdmi: {
        if (k == 0) imp.hdmiSchermo.clear();
        else if (!schermi.empty() && k - 1 < int(schermi.size())) imp.hdmiSchermo = schermi[size_t(k - 1)];
        else return nulla;                                         // "No external screen" o "(not connected)"
        break;
    }
    case kLut:
        if (k == n - 1) {
            const std::wstring s = scegliFile(f, 0);
            if (s.empty()) return nulla;
            imp.lut = s; imp.lutForza = 1;
        } else if (k == 0) imp.lut.clear();
        break;
    case kLogoImg:
        if (k == n - 1) {
            const std::wstring s = scegliFile(f, 1);
            if (s.empty()) return nulla;
            // se ne tiene una copia: il logo resta anche se poi sposti o cancelli il file originale
            const size_t p = s.find_last_of(L'.');
            const std::wstring est = p == std::wstring::npos ? L".png" : s.substr(p);
            const std::wstring copia = Impostazioni::cartella() + L"\\logo-" + std::to_wstring(GetTickCount64()) + est;
            if (!CopyFileW(s.c_str(), copia.c_str(), FALSE)) return nulla;
            const std::wstring vecchio = imp.logoFile;
            imp.logoFile = copia; imp.logoNome = nomeDi(s); imp.logoMio = true; imp.logo = true;
            if (!vecchio.empty() && vecchio.rfind(Impostazioni::cartella(), 0) == 0) DeleteFileW(vecchio.c_str());
        } else imp.logoMio = k == 1;
        break;
    default: return nulla;
    }
    return cambiate;
}

void Pannello::cursoreA(const Zona &z, int x) {
    double mn, mx;
    valore(z.id, mn, mx);
    const int m = MulDiv(7, dpi_, 96);
    const double t = std::clamp(double(x - z.r.left - m) / std::max(1L, z.r.right - z.r.left - 2 * m), 0.0, 1.0);
    metti(z.id, mn + t * (mx - mn));
}

int Pannello::mouse(HWND f, UINT msg, int x, int y, int ruota) {
    if (msg == WM_MOUSEWHEEL) {
        scorri_ = std::clamp(scorri_ - ruota * MulDiv(60, dpi_, 96), 0, std::max(0, alto_ - h_));
        return ridisegna;
    }
    if (msg == WM_MOUSEMOVE) {
        if (preso_ < 0 || preso_ >= int(zone_.size())) return nulla;
        cursoreA(zone_[size_t(preso_)], x);
        return cambiate;
    }
    if (msg == WM_LBUTTONUP) {
        const bool era = preso_ >= 0;
        preso_ = -1;
        if (era) ReleaseCapture();
        return nulla;
    }
    if (msg != WM_LBUTTONDOWN && msg != WM_LBUTTONDBLCLK) return nulla;
    for (size_t i = 0; i < zone_.size(); i++) {
        const Zona &z = zone_[i];
        if (!z.attivo || !PtInRect(&z.r, POINT{ x, y })) continue;
        switch (z.tipo) {
        case cursore:
            preso_ = int(i);
            SetCapture(f);
            cursoreA(z, x);
            return cambiate;
        case casella:
            if (z.id == kReplay) imp.replay = !imp.replay;
            if (z.id == kFish) imp.fisheye = !imp.fisheye;
            if (z.id == kLogo) imp.logo = !imp.logo;
            if (z.id == kObs) imp.obs = !imp.obs;
            return cambiate;
        case tendina: {
            const std::vector<std::wstring> v = voci(z.id);
            HMENU m = CreatePopupMenu();
            for (size_t k = 0; k < v.size(); k++) {
                const bool grigia = z.id == kHdmi && k > 0 && (schermi.empty() ? k == 1 : k > schermi.size());
                AppendMenuW(m, MF_STRING | (int(k) == scelta(z.id) ? MF_CHECKED : 0) | (grigia ? MF_GRAYED : 0), k + 1, v[k].c_str());
            }
            POINT p = { z.r.left, z.r.bottom };
            ClientToScreen(f, &p);
            RECT c;
            GetClientRect(f, &c);
            p.x += c.right - larghezza(dpi_);        // il pannello sta a destra
            const int k = int(TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, f, nullptr));
            DestroyMenu(m);
            return k > 0 ? scegli(f, z.id, k - 1) : nulla;
        }
        case pulsante:
            switch (z.id) {
            case kRec: return rec;
            case kVai: return vai;
            case kChiave: return chiave;
            case kSalva: return replay;
            case kRallenty: return rallenty;
            case kLogoScegli: return Azione(scegli(f, kLogoImg, int(voci(kLogoImg).size()) - 1) | ridisegna);
            case kIntero: return intero;
            case kRaw: imp.mostraUscita = false; return cambiate;
            case kOut: imp.mostraUscita = true; return cambiate;
            case kAzzera: imp.luminosita = 0; imp.contrasto = 1; imp.saturazione = 1; return cambiate;
            default: return nulla;
            }
        }
    }
    return nulla;
}

Cartello Pannello::disegna(int w, int h, int dpi) {
    Cartello c;
    dpi_ = dpi; h_ = h;
    zone_.clear();
    if (w < 1 || h < 1) return c;
    BITMAPINFO bi = {};
    bi.bmiHeader = { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
    void *px = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &px, nullptr, 0);
    if (!b) { DeleteDC(dc); return c; }
    HGDIOBJ vecchia = SelectObject(dc, b);
    SetBkMode(dc, TRANSPARENT);
    const Penna p{ dc, dpi };
    auto k = [&](int n) { return p.k(n); };
    RECT tutto = { 0, 0, w, h };
    HBRUSH sf = CreateSolidBrush(kSfondo);
    FillRect(dc, &tutto, sf);
    DeleteObject(sf);
    // bordo sinistro, come il separatore del Mac
    RECT bordo = { 0, 0, 1, h };
    HBRUSH bl = CreateSolidBrush(kLinea);
    FillRect(dc, &bordo, bl);
    DeleteObject(bl);

    const int sx = k(16), interno = w - 2 * k(16), etichetta = k(82);
    if (provaScorri) { scorri_ = provaScorri; provaScorri = 0; }
    int y = k(14) - scorri_;
    auto zona = [&](Id id, Tipo t, RECT r) { zone_.push_back({ id, t, r, attivo(id) }); return attivo(id); };
    auto sezione = [&](const wchar_t *t) {
        std::wstring s(t);
        std::transform(s.begin(), s.end(), s.begin(), ::towupper);
        p.testo({ sx, y, sx + interno, y + k(16) }, s, 11, FW_BOLD, kGiallo, DT_SINGLELINE | DT_VCENTER);
        y += k(16) + k(7);
    };
    auto nota = [&](const wchar_t *t) {
        const int a = p.altezzaTesto(interno, t, 10);
        p.testo({ sx, y, sx + interno, y + a }, t, 10, FW_NORMAL, kTerziario, DT_WORDBREAK);
        y += a + k(7);
    };
    auto linea = [&] {
        y += k(4);
        RECT r = { sx, y, sx + interno, y + 1 };
        HBRUSH l = CreateSolidBrush(kLinea);
        FillRect(dc, &r, l);
        DeleteObject(l);
        y += 1 + k(10);
    };
    auto bottone = [&](Id id, RECT r, const std::wstring &t, COLORREF sfondo, int peso = FW_SEMIBOLD) {
        const bool on = zona(id, pulsante, r);
        p.tondo(r, k(10), on ? sfondo : RGB(40, 40, 42));
        p.testo(r, t, 13, peso, on ? kBianco : kSpento, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    };
    auto etichettaRiga = [&](const wchar_t *t, int alto) {
        p.testo({ sx, y, sx + etichetta, y + alto }, t, 12, FW_NORMAL, kSecondario, DT_SINGLELINE | DT_VCENTER);
    };
    auto tendinaIn = [&](Id id, RECT r) {
        const bool on = zona(id, tendina, r);
        p.tondo(r, k(8), on ? kControllo : RGB(40, 40, 42));
        const std::vector<std::wstring> v = voci(id);
        const int s = std::clamp(scelta(id), 0, int(v.size()) - 1);
        RECT t = { r.left + k(9), r.top, r.right - k(22), r.bottom };
        p.testo(t, v.empty() ? L"" : v[size_t(s)], 12, FW_NORMAL, on ? kBianco : kSpento, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        RECT f = { r.right - k(20), r.top, r.right - k(6), r.bottom };
        p.testo(f, L"▾", 12, FW_NORMAL, on ? kSecondario : kSpento, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    };
    auto rigaTendina = [&](const wchar_t *t, Id id) {
        const int a = k(26);
        etichettaRiga(t, a);
        tendinaIn(id, { sx + etichetta, y, sx + interno, y + a });
        y += a + k(7);
    };
    auto casellaIn = [&](Id id, int x0, const wchar_t *t, bool v, int x1) {
        const int a = k(22), q = k(16);
        RECT r = { x0, y, x1, y + a };
        const bool on = zona(id, casella, r);
        RECT b = { x0, y + (a - q) / 2, x0 + q, y + (a - q) / 2 + q };
        p.tondo(b, k(5), v ? (on ? kGiallo : kSpento) : kControllo);
        if (v) p.testo(b, L"✓", 11, FW_BOLD, RGB(20, 20, 20), DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        p.testo({ x0 + q + k(8), y, x1, y + a }, t, 12, FW_NORMAL, on ? kBianco : kSpento, DT_SINGLELINE | DT_VCENTER);
    };
    auto rigaCursore = [&](const wchar_t *t, Id id, const wchar_t *formato, double scala) {
        const int a = k(22), valW = k(46);
        etichettaRiga(t, a);
        double mn, mx;
        const double v = valore(id, mn, mx);
        RECT r = { sx + etichetta, y, sx + interno - valW, y + a };
        const bool on = zona(id, cursore, r);
        const int m = k(7), cy = y + a / 2;
        const int px0 = r.left + m, px1 = r.right - m;
        const int pos = px0 + int(std::lround((v - mn) / (mx - mn) * (px1 - px0)));
        p.tondo({ px0, cy - k(2), px1, cy + k(2) }, k(4), kControllo);
        p.tondo({ px0, cy - k(2), pos, cy + k(2) }, k(4), on ? kGiallo : kSpento);
        HBRUSH bb = CreateSolidBrush(on ? kBianco : kSpento);
        HGDIOBJ vb = SelectObject(dc, bb), vp = SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, pos - m, cy - m, pos + m + 1, cy + m + 1);
        SelectObject(dc, vp); SelectObject(dc, vb);
        DeleteObject(bb);
        wchar_t s[32];
        swprintf(s, 32, formato, v * scala);
        p.testo({ sx + interno - valW, y, sx + interno, y + a }, s, 11, FW_NORMAL, kSecondario, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
        y += a + k(7);
    };

    // --- comandi
    sezione(L"Controls");
    {
        const int a = k(34), g = k(8), m = (interno - g) / 2;
        wchar_t t[32];
        if (registrando) swprintf(t, 32, L"■ Stop  %d:%02d", secondi / 60, secondi % 60);
        else wcscpy(t, L"● Record");
        bottone(kRec, { sx, y, sx + m, y + a }, t, registrando ? kRossoScuro : kRosso, FW_BOLD);
        bottone(kSalva, { sx + m + g, y, sx + interno, y + a }, L"Save replay", kControllo);
        y += a + k(8);
    }
    {   // rivedere gli ultimi secondi
        const int a = k(28), g = k(8);
        (void)g;
        bottone(kRallenty, { sx, y, sx + interno, y + a }, rallentando ? L"■ Back to live (M)" : L"Slow-mo: last 10 s (M)",
                rallentando ? kRossoScuro : kControllo, FW_NORMAL);
        y += a + k(10);
    }
    {
        const int a = k(26), g = k(8), seg = interno * 62 / 100, sm = seg / 2;
        RECT r = { sx, y, sx + seg, y + a };
        p.tondo(r, k(8), kControllo);
        RECT r0 = { sx, y, sx + sm, y + a }, r1 = { sx + sm, y, sx + seg, y + a };
        p.tondo(imp.mostraUscita ? r1 : r0, k(8), kScelto);
        zona(kRaw, pulsante, r0); zona(kOut, pulsante, r1);
        p.testo(r0, L"Raw video", 12, imp.mostraUscita ? FW_NORMAL : FW_SEMIBOLD, imp.mostraUscita ? kSecondario : kBianco, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        p.testo(r1, L"Output", 12, imp.mostraUscita ? FW_SEMIBOLD : FW_NORMAL, imp.mostraUscita ? kBianco : kSecondario, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        RECT ri = { sx + seg + g, y, sx + interno, y + a };
        zona(kIntero, pulsante, ri);
        p.tondo(ri, k(8), kControllo);
        p.testo(ri, L"Full screen", 12, FW_NORMAL, kBianco, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        y += a + k(7);
    }
    nota(L"Fly with Raw video: it has the lowest delay. Output is what OBS, recording and replay get.");
    linea();
    sezione(L"Video source");
    rigaTendina(L"Video from", kSorgente);
    rigaTendina(L"Address", kTapIndirizzo);
    nota(L"IM-TAP: needs goggles running IM-TAP. Auto tries the USB-C cable, the goggles’ Wi-Fi and adb (127.0.0.1, needs adb.exe).");
    linea();
    sezione(L"Recording and replay");
    rigaTendina(L"R records", kRegistra);
    casellaIn(kReplay, sx, L"Keep the last 30 s (S saves)", imp.replay, sx + interno);
    y += k(22) + k(7);
    nota(L"Slow-mo (M) uses the last 30 s kept in memory.");
    linea();
    sezione(L"Live streaming");
    {
        const int a = k(30), bw = k(118);
        bottone(kVai, { sx, y, sx + bw, y + a }, inDiretta ? L"■ End live" : L"Go live", inDiretta ? kRossoScuro : kControllo, FW_BOLD);
        p.testo({ sx + bw + k(10), y, sx + interno, y + a }, statoDiretta, 12, FW_SEMIBOLD, inOnda ? kRosso : kSecondario,
                DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        y += a + k(9);
    }
    {
        const int a = k(26), cw = k(96);
        etichettaRiga(L"Service", a);
        tendinaIn(kServizio, { sx + etichetta, y, sx + interno - cw - k(6), y + a });
        bottone(kChiave, { sx + interno - cw, y, sx + interno, y + a }, L"Stream key…", kControllo, FW_NORMAL);
        y += a + k(7);
    }
    rigaTendina(L"Quality", kQualita);
    rigaTendina(L"Microphone", kMic);
    rigaCursore(L"Mic volume", kMicVol, L"%.0f%%", 100);
    rigaTendina(L"Music", kMusica);
    rigaCursore(L"Music volume", kMusicaVol, L"%.0f%%", 100);
    {
        const int a = k(22), m = k(7), cy = y + a / 2;
        etichettaRiga(L"Audio level", a);
        const int x0 = sx + etichetta + m, x1 = sx + interno - k(46) - m;
        p.tondo({ x0, cy - k(4), x1, cy + k(4) }, k(4), kControllo);
        const float v = std::clamp(livello, 0.f, 1.f);
        if (v > 0.005f)
            p.tondo({ x0, cy - k(4), x0 + int(std::lround(v * (x1 - x0))), cy + k(4) }, k(4),
                    v > 0.97f ? kRosso : v > 0.8f ? kGiallo : RGB(0x32, 0xd7, 0x4b));
        y += a + k(7);
    }
    nota(L"The stream key is kept in Windows Credential Manager, never in a file. Microphone and music go out only while live.");
    linea();
    sezione(L"OBS");
    casellaIn(kObs, sx, L"Send Output to OBS (Spout: \u201cGoggles\u201d)", imp.obs, sx + interno);
    y += k(22) + k(7);
    nota(L"In OBS add a \u201cSpout2 Capture\u201d source and pick \u201cGoggles\u201d. It needs the free Spout2 plugin for OBS (see README).");
    linea();
    sezione(L"Stabilization");
    rigaTendina(L"Mode", kStab);
    rigaCursore(L"Strength", kIntensita, L"%.0f%%", 100);
    nota(L"More strength = more crop = bigger shakes corrected. Smooth is steadier but reaches OBS up to 0.2 s later.");
    linea();
    sezione(L"Lens and framing");
    casellaIn(kFish, sx, L"Correct the lens (fisheye)", imp.fisheye, sx + interno);
    y += k(22) + k(7);
    rigaCursore(L"Lens FOV", kCampo, L"%.0f°", 1);
    rigaCursore(L"Zoom", kZoom, L"%.2f×", 1);
    rigaTendina(L"Format", kFormato);
    rigaCursore(L"Framing", kInquadra, L"%+.0f%%", 100);
    linea();
    sezione(L"Color");
    rigaCursore(L"Brightness", kLum, L"%+.0f%%", 100);
    rigaCursore(L"Contrast", kCon, L"%.0f%%", 100);
    rigaCursore(L"Saturation", kSat, L"%.0f%%", 100);
    {
        const int a = k(24);
        bottone(kAzzera, { sx + etichetta, y, sx + etichetta + k(110), y + a }, L"Reset color", kControllo, FW_NORMAL);
        y += a + k(7);
    }
    rigaTendina(L"LUT", kLut);
    rigaCursore(L"Amount", kLutForza, L"%.0f%%", 100);
    linea();
    sezione(L"Logo");
    {
        const int a = k(26), cw = k(118);
        casellaIn(kLogo, sx, L"Show logo", imp.logo, sx + cw);
        tendinaIn(kAngolo, { sx + cw, y - (a - k(22)) / 2, sx + interno, y - (a - k(22)) / 2 + a });
        y += k(22) + k(9);
    }
    rigaTendina(L"Image", kLogoImg);
    {
        const int a = k(26);
        bottone(kLogoScegli, { sx + etichetta, y, sx + interno, y + a }, L"Choose your logo image…", kControllo, FW_NORMAL);
        y += a + k(7);
    }
    rigaCursore(L"Size", kLogoDim, L"%.0f%%", 100);
    linea();
    sezione(L"HDMI / second screen");
    rigaTendina(L"Screen", kHdmi);
    rigaTendina(L"Shows", kHdmiSorgente);
    nota(L"Only the clean video goes there, full screen: no panel, no stats. Connect a TV or monitor to the PC first.");
    linea();
    nota(L"Settings are saved automatically.");
    alto_ = y + scorri_ + k(8);
    if (alto_ > h) {                                 // barra di scorrimento sottile, come sul Mac
        const int bh = std::max(k(30), h * h / alto_), by = (h - bh) * scorri_ / std::max(1, alto_ - h);
        p.tondo({ w - k(6), by + k(2), w - k(2), by + bh - k(2) }, k(4), RGB(85, 85, 88));
    } else scorri_ = 0;
    GdiFlush();
    c.w = w; c.h = h;
    c.px.assign(static_cast<uint32_t *>(px), static_cast<uint32_t *>(px) + size_t(w) * h);
    SelectObject(dc, vecchia);
    DeleteObject(b);
    DeleteDC(dc);
    return c;
}
