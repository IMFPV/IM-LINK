// Stessa logica e stessi byte di mac/app/Ricevitore.swift e bin/glz-wifi-rx, copiati dalla cattura
// DJI Fly del 7 dic 2026: cambiano solo sessione e contatori. Nessun comando ai goggles: solo avvio
// e conferme.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <mstcpip.h>
#include <windows.h>
#include <algorithm>
#include <array>
#include <map>
#include <random>
#include <cstdio>
#include <thread>
#include "ricevitore.h"
#include "tempo.h"

#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

namespace {

constexpr std::array<uint8_t, 48> kAvvio = {
    0x30, 0x80, 0xf3, 0x7f, 0x00, 0x00, 0x00, 0x3c, 0x98, 0xff, 0x64, 0x00, 0x64, 0x00, 0xc0, 0x05,
    0x14, 0x00, 0x00, 0x64, 0x00, 0x00, 0x01, 0x90, 0x01, 0xc0, 0x05, 0x14, 0x00, 0x00, 0x64, 0x00,
    0x14, 0x00, 0x64, 0x00, 0xc0, 0x05, 0x14, 0x00, 0x00, 0x64, 0x00, 0x01, 0x01, 0x04, 0x01, 0x02 };
constexpr std::array<uint8_t, 34> kConferma = {
    0x22, 0x80, 0xf3, 0x7f, 0x00, 0x00, 0x04, 0x2a, 0x18, 0x00, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x98, 0xff, 0x98, 0xff, 0x00, 0x00, 0x00, 0x00, 0x98, 0xff, 0x98, 0xff, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00 };
constexpr uint16_t kSeme = 0xff98;
constexpr double kAttesaBuco = 0.080;        // attesa di un pacchetto mancante prima di saltarlo
constexpr double kMaxAttesa = 0.4;           // decodifica più indietro di così: si riparte dal prossimo SPS
constexpr size_t kMaxArretrato = 6000000;    // byte, solo per non riempire la memoria

uint16_t u16(const uint8_t *p) { return uint16_t(p[0] | p[1] << 8); }

uint8_t xor7(const uint8_t *p) {
    uint8_t x = 0;
    for (int i = 0; i < 7; i++) x ^= p[i];
    return x;
}

template <size_t N> std::array<uint8_t, N> completa(std::array<uint8_t, N> p, uint16_t sessione) {
    p[2] = uint8_t(sessione); p[3] = uint8_t(sessione >> 8);
    p[7] = xor7(p.data());
    return p;
}

/// "a" viene dopo "b" (o è uguale), con i contatori a 16 bit che ripartono da zero.
bool dopo(uint16_t a, uint16_t b) { return uint16_t(a - b) < 0x8000; }

std::optional<size_t> trovaSPS(const std::vector<uint8_t> &d) {
    for (size_t i = 0; i + 5 <= d.size(); i++)
        if (!d[i] && !d[i + 1] && !d[i + 2] && d[i + 3] == 1 && (d[i + 4] & 0x1f) == 7) return i;
    return std::nullopt;
}

/// IM-TAP: inizio del primo SPS H.264 (con un profilo noto) o VPS H.265, come iml_trova_flusso del Mac.
std::optional<size_t> trovaFlusso(const std::vector<uint8_t> &d, bool &hevc) {
    for (size_t i = 0; i + 5 < d.size(); i++) {
        if (d[i] || d[i + 1] || d[i + 2] != 1) continue;
        const uint8_t a = d[i + 3], b = d[i + 4];
        const bool h264 = (a & 0x9f) == 0x07 && (b == 66 || b == 77 || b == 88 || b == 100 || b == 110 || b == 122 || b == 244);
        const bool h265 = a == 0x40 && b == 0x01;
        if (h264 || h265) { hevc = h265; return i > 0 && d[i - 1] == 0 ? i - 1 : i; }
    }
    return std::nullopt;
}

}  // namespace

void Ricevitore::parti() {
    // Due thread: se la decodifica rallenta, le conferme ai goggles continuano.
    std::thread([this] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        ricevi();
    }).detach();
    std::thread([this] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        svuota();
    }).detach();
    std::thread([this] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        riceviImtap();
    }).detach();
}

void Ricevitore::imtap(bool si, const std::string &indirizzo) {
    {
        std::lock_guard<std::mutex> l(lucchetto_);
        imtapIndirizzo_ = indirizzo.empty() ? "auto" : indirizzo;
        if (si != imtap_) { st_.imtap = si; st_.stato = Stato::senzaRete; st_.codec.clear(); }
    }
    std::lock_guard<std::mutex> l(mcoda_);
    if (si != codaTap_) {
        codaTap_ = si;
        for (const Pezzo &p : pezzi_) arretrato_ -= p.dati.size();
        pezzi_.clear();
        cercaSPS_ = true;
    }
    imtap_ = si;
}

int Ricevitore::modoDecoder() {
    std::lock_guard<std::mutex> l(mcoda_);
    return codaTap_ ? (flussoH265_ ? 1 : 2) : 0;
}

// --- coda verso la decodifica

void Ricevitore::svuota() {
    for (;;) {
        Pezzo p;
        {
            std::unique_lock<std::mutex> l(mcoda_);
            coda_.wait(l, [this] { return !pezzi_.empty(); });
            p = std::move(pezzi_.front());
            pezzi_.pop_front();
            inLavoro_ = p.arrivo;
        }
        if (consuma) consuma(p.dati, p.salto, p.arrivo);
        std::lock_guard<std::mutex> l(mcoda_);
        arretrato_ -= p.dati.size();
        inLavoro_.reset();
    }
}

void Ricevitore::metti(Dati d, double t) {
    std::lock_guard<std::mutex> l(mcoda_);
    const double vecchio = inLavoro_ ? t - *inLavoro_ : pezzi_.empty() ? 0 : t - pezzi_.front().arrivo;
    if ((vecchio > kMaxAttesa || arretrato_ > kMaxArretrato) && !cercaSPS_) {
        for (const Pezzo &p : pezzi_) arretrato_ -= p.dati.size();
        pezzi_.clear();
        cercaSPS_ = true;
        std::lock_guard<std::mutex> s(lucchetto_);
        st_.salti++;
    }
    if (cercaSPS_) {                        // si parte (o riparte) solo da un SPS
        bool h = false;
        const auto i = codaTap_ ? trovaFlusso(d, h) : trovaSPS(d);
        if (!i) return;
        if (codaTap_) {                     // IM-TAP: H.264 (flusso nativo del drone) o H.265, lo dice il flusso
            flussoH265_ = h;
            std::lock_guard<std::mutex> s(lucchetto_);
            if (st_.codec != (h ? "H.265" : "H.264")) fprintf(stderr, "IM-TAP: flusso %s\n", h ? "H.265" : "H.264");
            st_.codec = h ? "H.265" : "H.264";
        }
        d.erase(d.begin(), d.begin() + ptrdiff_t(*i));
        cercaSPS_ = false;
        salto_ = true;
    }
    arretrato_ += d.size();
    pezzi_.push_back({ std::move(d), salto_, t });
    salto_ = false;
    coda_.notify_one();
}

// --- rete

namespace {

// Cavo USB-C: i goggles sono una scheda di rete RNDIS (USB 2CA3:0020) che Windows riconosce da solo.
// Non danno l'indirizzo al PC: il PC deve avere 192.168.60.1, i goggles sono 192.168.60.2:9003
// (vedi mac/app/usb.m e NOTICE). Provato a mano sul PC l'11 dic 2026.
constexpr char kCavoGoggles[] = "192.168.60.2";
constexpr uint16_t kCavoPorta = 9003;
constexpr uint32_t kCavoRete = 0xc0a83c00;      // 192.168.60.0/24

struct Scheda { unsigned long indice; std::string nome; std::vector<uint32_t> ip; };   // ip in ordine dell'host

std::vector<Scheda> schede() {
    std::vector<Scheda> v;
    ULONG n = 32 << 10, r = ERROR_BUFFER_OVERFLOW;
    std::vector<uint8_t> b;
    const ULONG opz = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    for (int i = 0; i < 3 && r == ERROR_BUFFER_OVERFLOW; i++) {
        b.resize(n);
        r = GetAdaptersAddresses(AF_INET, opz, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES *>(b.data()), &n);
    }
    if (r != NO_ERROR) return v;
    for (auto *a = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(b.data()); a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp) continue;
        Scheda s{ a->IfIndex, a->AdapterName, {} };
        for (auto *u = a->FirstUnicastAddress; u; u = u->Next) {
            const auto *x = reinterpret_cast<const sockaddr_in *>(u->Address.lpSockaddr);
            if (x->sin_family == AF_INET) s.ip.push_back(ntohl(x->sin_addr.s_addr));
        }
        v.push_back(std::move(s));
    }
    return v;
}

/// La scheda di rete è dei goggles? Lo dice l'identificativo USB del dispositivo (2CA3 = DJI).
/// Così non si tocca mai la scheda di un telefono Android collegato per condividere internet.
bool deiGoggles(const std::string &nome) {
    const std::string k = "SYSTEM\\CurrentControlSet\\Control\\Network\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\" + nome + "\\Connection";
    char v[512];
    DWORD n = sizeof v;
    if (RegGetValueA(HKEY_LOCAL_MACHINE, k.c_str(), "PnPInstanceId", RRF_RT_REG_SZ, nullptr, v, &n) != ERROR_SUCCESS) return false;
    std::string id(v);
    for (char &c : id) c = char(toupper(static_cast<unsigned char>(c)));
    return id.find("VID_2CA3") != std::string::npos;
}

}  // namespace

void Ricevitore::ricevi() {
    WSADATA wd;
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) return;
    const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    for (int mb : { 8, 4, 2, 1 }) {
        const int n = mb << 20;
        if (setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char *>(&n), sizeof n) == 0) break;
    }
    // Windows darebbe errore in ricezione se i goggles non sono ancora in ascolto: non ci interessa.
    BOOL no = FALSE;
    DWORD nb = 0;
    WSAIoctl(s, SIO_UDP_CONNRESET, &no, sizeof no, nullptr, 0, &nb, nullptr, nullptr);

    in_addr wifi = {};
    inet_pton(AF_INET, ip_.c_str(), &wifi);
    const uint32_t reteWifi = ntohl(wifi.s_addr) & 0xffffff00;
    sockaddr_in dest = {};
    dest.sin_family = AF_INET;
    bool usb = false;
    auto punta = [&](bool cavo) {
        usb = cavo;
        dest.sin_port = htons(cavo ? kCavoPorta : porta_);
        inet_pton(AF_INET, cavo ? kCavoGoggles : ip_.c_str(), &dest.sin_addr);
    };
    punta(false);
    auto manda = [&](const auto &p) {       // se la rete è giù l'errore si ignora: si riprova
        sendto(s, reinterpret_cast<const char *>(p.data()), int(p.size()), 0,
               reinterpret_cast<const sockaddr *>(&dest), sizeof dest);
    };
    auto cambia = [&](auto f) { std::lock_guard<std::mutex> l(lucchetto_); f(st_); };

    std::mt19937 caso{ std::random_device{}() };
    uint16_t sessione = 0;
    bool risposto = false, rete = false;
    std::optional<uint16_t> atteso;
    std::map<uint16_t, std::pair<double, Dati>> inAnticipo;
    uint16_t inizio = kSeme, fine = kSeme;
    double ultimoAvvio = 0, ultimoVideo = 0, ultimaConferma = 0, ultimoControllo = -10, sessioneDa = 0;

    auto nuovaSessione = [&](double ora) {
        sessione = uint16_t(std::uniform_int_distribution<int>(0x1000, 0xfff0)(caso) & 0xfff8);
        risposto = false; atteso.reset(); inAnticipo.clear();
        inizio = fine = kSeme;
        { std::lock_guard<std::mutex> l(mcoda_); cercaSPS_ = true; }
        manda(completa(kAvvio, sessione));
        ultimoAvvio = ultimoVideo = sessioneDa = ora;
    };

    std::vector<uint8_t> b(65536);
    for (;;) {
        double ora = adesso();
        if (ora - ultimoControllo > 1) {
            ultimoControllo = ora;
            // Il cavo ha la precedenza sul Wi-Fi. Per il Wi-Fi basta un indirizzo nella rete dei goggles.
            bool wifiOk = fisso_ && ip_.rfind("127.", 0) == 0;
            Cavo cavo = Cavo::nessuno;
            unsigned long indice = 0;
            for (const Scheda &x : schede()) {
                bool sua = false;
                for (uint32_t a : x.ip) {
                    if ((a & 0xffffff00) == reteWifi) wifiOk = true;
                    if ((a & 0xffffff00) == kCavoRete) sua = true;
                }
                if (fisso_ || cavo == Cavo::pronto || !deiGoggles(x.nome)) continue;
                cavo = sua ? Cavo::pronto : Cavo::senzaIndirizzo;
                indice = x.indice;
            }
            const bool viaCavo = cavo == Cavo::pronto;
            if (viaCavo != usb) { punta(viaCavo); rete = false; }   // cambio di strada: sessione nuova
            const bool c = (viaCavo || wifiOk) && !imtap_;          // con IM-TAP il liveview DJI resta chiuso
            if (c && !rete) nuovaSessione(ora);
            rete = c;
            cambia([&](Statistiche &x) { x.usb = viaCavo; x.cavo = cavo; x.cavoIndice = indice; });
            if (!c && !imtap_) cambia([](Statistiche &x) { x.stato = Stato::senzaRete; });
        }
        if (!rete) { Sleep(200); continue; }

        // Video fermo da 2 s, oppure nessun video da 10 s nonostante gli avvii: sessione nuova.
        if (atteso && ora - ultimoVideo > 2) {
            nuovaSessione(ora);
            cambia([](Statistiche &x) { x.stato = Stato::attesa; });
        } else if (!atteso && ora - sessioneDa > 10) {
            const Stato n = risposto ? Stato::muto : Stato::attesa;
            nuovaSessione(ora);
            cambia([n](Statistiche &x) { x.stato = n; });
        } else if (!atteso) {
            cambia([](Statistiche &x) { if (x.stato == Stato::senzaRete) x.stato = Stato::attesa; });
        }

        // Si aspetta al massimo 5 ms (SO_RCVTIMEO di Windows non è abbastanza preciso).
        fd_set fs;
        FD_ZERO(&fs);
        FD_SET(s, &fs);
        timeval tv = { 0, 5000 };
        int n = 0;
        if (select(0, &fs, nullptr, nullptr, &tv) > 0) n = recv(s, reinterpret_cast<char *>(b.data()), int(b.size()), 0);
        ora = adesso();
        const uint8_t *p = b.data();
        if (n >= 8 && (u16(p) & 0x7fff) == n && xor7(p) == p[7] &&
            (p[6] == 0 || u16(p + 2) == sessione || !risposto)) {
            if (p[6] == 0) {
                risposto = true;
            } else if (p[6] == 2 && n > 0x14) {
                const uint16_t seq = u16(p + 4) & 0xfff8;       // bit bassi = ritrasmissione
                if (!atteso) atteso = seq;
                if (dopo(seq, *atteso) && !inAnticipo.count(seq)) {
                    inAnticipo.emplace(seq, std::make_pair(ora, Dati(p + 0x14, p + n)));
                    if (dopo(seq, fine)) fine = seq;
                }
            }
        }
        while (atteso && !inAnticipo.empty()) {
            const uint16_t a = *atteso;
            const auto i = inAnticipo.find(a);
            if (i != inAnticipo.end()) {
                const size_t q = i->second.second.size();
                metti(std::move(i->second.second), i->second.first);
                inAnticipo.erase(i);
                inizio = a; ultimoVideo = ora;
                atteso = uint16_t(a + 8);
                cambia([q](Statistiche &x) { x.stato = Stato::video; x.byte += q; x.ricevuti++; });
            } else {
                double primo = ora;
                for (const auto &x : inAnticipo) primo = std::min(primo, x.second.first);
                if (ora - primo <= kAttesaBuco) break;
                atteso = uint16_t(a + 8);
                cambia([](Statistiche &x) { x.persi++; });
            }
        }
        if (ora - ultimaConferma >= 0.025) {
            auto c = kConferma;
            c[8] = uint8_t(inizio); c[9] = uint8_t(inizio >> 8);
            c[10] = uint8_t(fine); c[11] = uint8_t(fine >> 8);
            manda(completa(c, sessione));
            ultimaConferma = ora;
        }
        if (!atteso && ora - ultimoAvvio > 1) {
            manda(completa(kAvvio, sessione));
            ultimoAvvio = ora;
        }
    }
}

// --- IM-TAP (TCP, H.264 o H.265)

namespace {

/// Connessione TCP con attesa massima di 2 s. INVALID_SOCKET se non risponde.
SOCKET collega(const std::string &host, uint16_t porta) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return s;
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(porta);
    if (inet_pton(AF_INET, host.c_str(), &a.sin_addr) != 1) { closesocket(s); return INVALID_SOCKET; }
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    if (connect(s, reinterpret_cast<const sockaddr *>(&a), sizeof a) != 0) {
        if (WSAGetLastError() != WSAEWOULDBLOCK) { closesocket(s); return INVALID_SOCKET; }
        fd_set w, e;
        FD_ZERO(&w); FD_SET(s, &w);
        FD_ZERO(&e); FD_SET(s, &e);
        timeval tv = { 2, 0 };
        if (select(0, nullptr, &w, &e, &tv) != 1 || FD_ISSET(s, &e)) { closesocket(s); return INVALID_SOCKET; }
    }
    nb = 0;
    ioctlsocket(s, FIONBIO, &nb);
    DWORD ms = 500;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&ms), sizeof ms);
    BOOL uno = TRUE;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&uno), sizeof uno);
    int mb = 4 << 20;
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char *>(&mb), sizeof mb);
    return s;
}

/// adb.exe se c'è: accanto all'exe, nel PATH o nell'Android SDK. Vuoto se manca.
std::wstring trovaAdb() {
    wchar_t p[MAX_PATH];
    if (GetModuleFileNameW(nullptr, p, MAX_PATH)) {
        std::wstring d(p);
        d = d.substr(0, d.rfind(L'\\') + 1);
        for (const wchar_t *x : { L"adb.exe", L"platform-tools\\adb.exe" })
            if (GetFileAttributesW((d + x).c_str()) != INVALID_FILE_ATTRIBUTES) return d + x;
    }
    if (SearchPathW(nullptr, L"adb.exe", nullptr, MAX_PATH, p, nullptr)) return p;
    if (DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", p, MAX_PATH); n > 0 && n < MAX_PATH) {
        const std::wstring s = std::wstring(p) + L"\\Android\\Sdk\\platform-tools\\adb.exe";
        if (GetFileAttributesW(s.c_str()) != INVALID_FILE_ATTRIBUTES) return s;
    }
    return {};
}

void esegui(const std::wstring &adb, const std::wstring &argomenti) {
    std::wstring riga = L"\"" + adb + L"\" " + argomenti;
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, riga.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return;
    if (WaitForSingleObject(pi.hProcess, 5000) == WAIT_TIMEOUT) TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
}

/// "adb forward tcp:P tcp:P": il flusso dei goggles sul cavo arriva a 127.0.0.1. Non cambia niente sui goggles.
void adbForward(uint16_t porta, bool rifai) {
    static const std::wstring adb = trovaAdb();
    if (adb.empty()) return;
    const std::wstring p = L"tcp:" + std::to_wstring(porta);
    if (rifai) esegui(adb, L"forward --remove " + p);
    esegui(adb, L"forward " + p + L" " + p);
}

bool haIndirizzoIn(uint32_t rete) {
    for (const Scheda &x : schede())
        for (uint32_t a : x.ip) if ((a & 0xffffff00) == rete) return true;
    return false;
}

}  // namespace

void Ricevitore::riceviImtap() {
    WSADATA wd;
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) return;
    auto cambia = [&](auto f) { std::lock_guard<std::mutex> l(lucchetto_); f(st_); };
    double adbProvato = -10;
    size_t prossimo = 0;                             // "auto": quale indirizzo provare
    std::vector<char> buf(256 << 10);
    for (;;) {
        if (!imtap_) { Sleep(300); continue; }
        std::string a;
        { std::lock_guard<std::mutex> l(lucchetto_); a = imtapIndirizzo_; }
        // "auto": cavo (Windows ha già il driver della scheda di rete dei goggles), Wi-Fi dei goggles, adb
        std::string host = "127.0.0.1";
        uint16_t porta = 5901;
        if (a == "auto") {
            std::vector<const char *> prove;
            if (haIndirizzoIn(0xc0a83c00)) prove.push_back("192.168.60.2");   // cavo: 192.168.60.0/24
            if (haIndirizzoIn(0xc0a80200)) prove.push_back("192.168.2.1");    // Wi-Fi dei goggles
            prove.push_back("127.0.0.1");                                     // adb forward
            host = prove[prossimo % prove.size()];
        } else {
            const size_t d = a.find(':');
            host = a.substr(0, d);
            if (d != std::string::npos) porta = uint16_t(std::max(1, std::min(65535, atoi(a.c_str() + d + 1))));
        }
        const std::string dove = host + ":" + std::to_string(porta);
        const SOCKET s = collega(host, porta);
        if (s == INVALID_SOCKET) {
            cambia([&](Statistiche &x) { x.stato = Stato::senzaRete; x.imtapDove = dove; });
            if (host.rfind("127.", 0) == 0 && adesso() - adbProvato > 5) { adbProvato = adesso(); adbForward(porta, false); }
            prossimo++;                              // "auto": la prossima volta il prossimo indirizzo
            Sleep(a == "auto" ? 300 : 1000);
            continue;
        }
        fprintf(stderr, "IM-TAP: collegato a %s\n", dove.c_str());
        cambia([&](Statistiche &x) { x.stato = Stato::attesa; x.imtapDove = dove; });
        { std::lock_guard<std::mutex> l(mcoda_); cercaSPS_ = true; }
        // I pezzi TCP vanno così come sono al decoder: è il parser di libavcodec a ricomporre i fotogrammi.
        double ultimoDato = adesso();
        size_t datiQui = 0;
        bool chiesto = false;
        ricollegaOra_ = false;
        for (;;) {
            std::string ora_a;
            { std::lock_guard<std::mutex> l(lucchetto_); ora_a = imtapIndirizzo_; }
            if (!imtap_ || ora_a != a) break;
            if (ricollegaOra_.exchange(false)) { chiesto = true; break; }
            const int n = recv(s, buf.data(), int(buf.size()), 0);
            const double ora = adesso();
            if (n > 0) {
                metti(Dati(buf.begin(), buf.begin() + n), ora);
                ultimoDato = ora; datiQui += size_t(n);
                cambia([n](Statistiche &x) { x.stato = Stato::video; x.byte += uint64_t(n); x.ricevuti++; });
            } else if (n == 0 || WSAGetLastError() != WSAETIMEDOUT || ora - ultimoDato > 3) {
                break;                               // chiuso, errore o niente dati da 3 s: si ricollega
            }
        }
        closesocket(s);
        fprintf(stderr, chiesto ? "IM-TAP: ricollego per un fotogramma chiave\n" : "IM-TAP: scollegato\n");
        if (chiesto) continue;
        // Cavo staccato e riattaccato: il vecchio "adb forward" può restare in ascolto ma non portare più
        // ai goggles (si collega e si chiude subito, zero byte). Lo si rifà.
        if (datiQui == 0 && host.rfind("127.", 0) == 0 && adesso() - adbProvato > 3) { adbProvato = adesso(); adbForward(porta, true); }
        Sleep(500);
    }
}
