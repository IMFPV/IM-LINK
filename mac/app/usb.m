// Vedi usb.h. IOUSBHost (macOS 10.15+), nessun driver né kext.
// Dai goggles servono solo due interfacce: controllo RNDIS (classe E0/01/03, oppure 02/02/FF) e dati
// (classe 0A, due endpoint bulk). Non si resetta il dispositivo e non si cambia configurazione:
// i goggles espongono anche la memoria, che macOS può aver montato.
// Messaggi di controllo RNDIS (specifica Microsoft): INITIALIZE, SET packet filter, KEEPALIVE, HALT.
#import <Foundation/Foundation.h>
#import <IOUSBHost/IOUSBHost.h>
#include "usb.h"
#include "rete.h"
#include <pthread.h>
#include <sys/time.h>

#define VID 0x2CA3
#define PID 0x0020
#define CODA 4096

static double ora(void) { return CFAbsoluteTimeGetCurrent(); }
static void w32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static uint32_t r32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

@interface IMLUsb : NSObject {
@public
    IOUSBHostInterface *ctrl, *dati;
    IOUSBHostPipe *in, *out;
    dispatch_queue_t q;
    uint8_t numCtrl;
    iml_rete rete;
    pthread_mutex_t m; pthread_cond_t c;
    pthread_mutex_t mInvio;
    uint8_t *coda[CODA]; int lung[CODA]; int testa, quanti;
    volatile int aperto, guasto;
    uint32_t richiesta;
    double ultimoKeep, ultimoArp;
    volatile int scartati, keepInCorso;
    uint32_t maxTrasf;
    char errore[256];
}
@end
@implementation IMLUsb
@end

static void errore(IMLUsb *u, NSString *s, NSError *e) {
    NSString *t = e ? [NSString stringWithFormat:@"%@ (%@)", s, e.localizedDescription] : s;
    strlcpy(u->errore, t.UTF8String, sizeof u->errore);
}

iml_usb *iml_usb_new(void) {
    IMLUsb *u = [IMLUsb new];
    pthread_mutex_init(&u->m, NULL); pthread_cond_init(&u->c, NULL); pthread_mutex_init(&u->mInvio, NULL);
    u->q = dispatch_queue_create("usb-goggles", DISPATCH_QUEUE_SERIAL);
    dispatch_set_target_queue(u->q, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0));
    return (__bridge_retained iml_usb *)u;
}

const char *iml_usb_errore(iml_usb *p) { return ((__bridge IMLUsb *)p)->errore; }
int iml_usb_aperto(iml_usb *p) { IMLUsb *u = (__bridge IMLUsb *)p; return u->aperto && !u->guasto; }

static CFMutableDictionaryRef cercaDispositivo(void) {
    CFMutableDictionaryRef d = IOServiceMatching("IOUSBHostDevice");
    int v = VID, p = PID;
    CFNumberRef nv = CFNumberCreate(NULL, kCFNumberIntType, &v), np = CFNumberCreate(NULL, kCFNumberIntType, &p);
    CFDictionarySetValue(d, CFSTR("idVendor"), nv); CFDictionarySetValue(d, CFSTR("idProduct"), np);
    CFRelease(nv); CFRelease(np);
    return d;
}

int iml_usb_presente(void) {
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, cercaDispositivo());
    if (s) { IOObjectRelease(s); return 1; }
    return 0;
}

static int proprieta(io_service_t s, CFStringRef k) {
    CFTypeRef v = IORegistryEntryCreateCFProperty(s, k, NULL, 0);
    int x = -1;
    if (v && CFGetTypeID(v) == CFNumberGetTypeID()) CFNumberGetValue(v, kCFNumberIntType, &x);
    if (v) CFRelease(v);
    return x;
}

// --- controllo RNDIS (SEND_ENCAPSULATED_COMMAND / GET_ENCAPSULATED_RESPONSE)

static int comando(IMLUsb *u, uint8_t *msg, int n, uint32_t risposta, uint8_t *resp, int cap) {
    NSError *e = nil;
    IOUSBDeviceRequest r = { .bmRequestType = 0x21, .bRequest = 0, .wValue = 0, .wIndex = u->numCtrl, .wLength = (uint16_t)n };
    NSMutableData *d = [NSMutableData dataWithBytes:msg length:n];
    if (![u->ctrl sendDeviceRequest:r data:d bytesTransferred:NULL completionTimeout:0.25 error:&e]) {
        errore(u, @"RNDIS: comando rifiutato", e); return -1;
    }
    if (!risposta) return 0;
    uint32_t id = r32(msg + 8);
    double fine = ora() + 0.5;
    while (ora() < fine) {
        IOUSBDeviceRequest g = { .bmRequestType = 0xA1, .bRequest = 1, .wValue = 0, .wIndex = u->numCtrl, .wLength = 4096 };
        NSMutableData *b = [NSMutableData dataWithLength:4096];
        NSUInteger k = 0;
        if ([u->ctrl sendDeviceRequest:g data:b bytesTransferred:&k completionTimeout:0.1 error:nil] && k >= 16) {
            const uint8_t *p = b.bytes;
            if (r32(p) == risposta && r32(p + 8) == id) {
                int m = (int)MIN((NSUInteger)cap, k);
                memcpy(resp, p, m);
                return m;
            }
        }
        usleep(5000);
    }
    errore(u, @"RNDIS: nessuna risposta dai goggles", nil);
    return -1;
}

// --- dati

static void mettiInCoda(void *ctx, const uint8_t *d, int n) {
    IMLUsb *u = (__bridge IMLUsb *)ctx;
    pthread_mutex_lock(&u->m);
    if (u->quanti < CODA) {
        int i = (u->testa + u->quanti) % CODA;
        u->coda[i] = malloc(n); memcpy(u->coda[i], d, n); u->lung[i] = n;
        u->quanti++;
        pthread_cond_signal(&u->c);
    } else u->scartati++;
    pthread_mutex_unlock(&u->m);
}

static void inviaGrezzo(void *ctx, const uint8_t *d, int n) {
    IMLUsb *u = (__bridge IMLUsb *)ctx;
    if (!u->out) return;
    pthread_mutex_lock(&u->mInvio);
    NSMutableData *b = [NSMutableData dataWithBytes:d length:n];
    NSError *e = nil;
    if (![u->out sendIORequestWithData:b bytesTransferred:NULL completionTimeout:0.2 error:&e]) {
        if (e.code != kIOReturnTimeout) u->guasto = 1;
    }
    pthread_mutex_unlock(&u->mInvio);
}

static void leggi(IMLUsb *u) {
    NSMutableData *b = [u->dati ioDataWithCapacity:u->maxTrasf error:nil];
    if (!b) b = [NSMutableData dataWithLength:u->maxTrasf];
    else if (b.length != u->maxTrasf) @try { b.length = u->maxTrasf; } @catch (NSException *x) {}
    NSError *e = nil;
    BOOL ok = [u->in enqueueIORequestWithData:b completionTimeout:0 error:&e completionHandler:^(IOReturn st, NSUInteger n) {
        if (st != kIOReturnSuccess) { if (st != kIOReturnAborted) u->guasto = 1; return; }
        iml_rete_analizza(&u->rete, b.bytes, (int)n, mettiInCoda, inviaGrezzo, (__bridge void *)u);
        if (u->aperto && !u->guasto) leggi(u);
    }];
    if (!ok) u->guasto = 1;
}

int iml_usb_apri(iml_usb *p) {
    IMLUsb *u = (__bridge IMLUsb *)p;
    @autoreleasepool {
        iml_usb_chiudi(p);
        u->guasto = 0; u->errore[0] = 0;
        iml_rete_init(&u->rete);
        // interfacce dei goggles
        // le regole di ricerca di Apple per le interfacce vogliono anche numero e configurazione:
        // prendo tutte le interfacce USB e filtro io per VID/PID
        CFMutableDictionaryRef d = IOServiceMatching("IOUSBHostInterface");
        io_iterator_t it = 0;
        if (IOServiceGetMatchingServices(kIOMainPortDefault, d, &it) != KERN_SUCCESS) { errore(u, @"Goggles USB non trovati", nil); return 0; }
        io_service_t sCtrl = 0, sDati = 0, s;
        while ((s = IOIteratorNext(it))) {
            if (proprieta(s, CFSTR("idVendor")) != VID || proprieta(s, CFSTR("idProduct")) != PID) { IOObjectRelease(s); continue; }
            int cl = proprieta(s, CFSTR("bInterfaceClass")), sc = proprieta(s, CFSTR("bInterfaceSubClass")),
                pr = proprieta(s, CFSTR("bInterfaceProtocol"));
            if (!sCtrl && ((cl == 0xE0 && sc == 1 && pr == 3) || (cl == 2 && sc == 2 && pr == 0xFF))) { sCtrl = s; continue; }
            if (!sDati && cl == 0x0A) { sDati = s; continue; }
            IOObjectRelease(s);
        }
        IOObjectRelease(it);
        if (!sCtrl || !sDati) {
            if (sCtrl) IOObjectRelease(sCtrl);
            if (sDati) IOObjectRelease(sDati);
            errore(u, @"I goggles sono collegati ma senza scheda di rete USB: attiva OTG Wired Connection to Computer", nil);
            return 0;
        }
        NSError *e = nil;
        IOUSBHostInterestHandler staccato = ^(IOUSBHostObject *o, uint32_t tipo, void *arg) {
            if (tipo == kIOMessageServiceIsTerminated) { u->guasto = 1; pthread_cond_broadcast(&u->c); }
        };
        u->ctrl = [[IOUSBHostInterface alloc] initWithIOService:sCtrl options:IOUSBHostObjectInitOptionsNone queue:u->q error:&e interestHandler:staccato];
        IOObjectRelease(sCtrl);
        if (!u->ctrl) { IOObjectRelease(sDati); errore(u, @"Non riesco ad aprire il controllo USB dei goggles", e); return 0; }
        u->dati = [[IOUSBHostInterface alloc] initWithIOService:sDati options:IOUSBHostObjectInitOptionsNone queue:u->q error:&e interestHandler:staccato];
        IOObjectRelease(sDati);
        if (!u->dati) { errore(u, @"Non riesco ad aprire i dati USB dei goggles", e); iml_usb_chiudi(p); return 0; }
        u->numCtrl = u->ctrl.interfaceDescriptor->bInterfaceNumber;

        // endpoint bulk dell'interfaccia dati (scelgo l'impostazione alternativa che li ha)
        const IOUSBConfigurationDescriptor *cd = u->dati.configurationDescriptor;
        uint8_t num = u->dati.interfaceDescriptor->bInterfaceNumber;
        int alt = -1, epIn = 0, epOut = 0;
        const IOUSBInterfaceDescriptor *id = NULL;
        while ((id = IOUSBGetNextInterfaceDescriptor(cd, (const IOUSBDescriptorHeader *)id))) {
            if (id->bInterfaceNumber != num) continue;
            int a = 0, b = 0;
            const IOUSBEndpointDescriptor *ep = NULL;
            while ((ep = IOUSBGetNextEndpointDescriptor(cd, id, (const IOUSBDescriptorHeader *)ep))) {
                if ((ep->bmAttributes & 3) != 2) continue;
                if (ep->bEndpointAddress & 0x80) a = ep->bEndpointAddress; else b = ep->bEndpointAddress;
            }
            if (a && b) { alt = id->bAlternateSetting; epIn = a; epOut = b; break; }
        }
        if (alt < 0) { errore(u, @"Interfaccia dati USB senza endpoint bulk", nil); iml_usb_chiudi(p); return 0; }
        if (alt != u->dati.interfaceDescriptor->bAlternateSetting && ![u->dati selectAlternateSetting:alt error:&e]) {
            errore(u, @"Non riesco a scegliere l'impostazione dati USB", e); iml_usb_chiudi(p); return 0;
        }
        u->in = [u->dati copyPipeWithAddress:epIn error:&e];
        u->out = [u->dati copyPipeWithAddress:epOut error:&e];
        if (!u->in || !u->out) { errore(u, @"Non riesco ad aprire gli endpoint USB", e); iml_usb_chiudi(p); return 0; }

        // RNDIS: INITIALIZE (versione 1.0, trasferimenti fino a 16 KiB), poi filtro pacchetti
        uint8_t msg[32], resp[256];
        u->richiesta = 1;
        w32(msg, 2); w32(msg + 4, 24); w32(msg + 8, u->richiesta++); w32(msg + 12, 1); w32(msg + 16, 0); w32(msg + 20, 0x4000);
        int k = comando(u, msg, 24, 0x80000002, resp, sizeof resp);
        if (k < 40 || r32(resp + 12) != 0) { if (k >= 0) errore(u, @"RNDIS: inizializzazione rifiutata", nil); iml_usb_chiudi(p); return 0; }
        uint32_t mt = r32(resp + 36);
        u->maxTrasf = (mt >= 2048 && mt <= 65536) ? mt : 16384;
        // SET OID_GEN_CURRENT_PACKET_FILTER = DIRECTED | BROADCAST
        w32(msg, 5); w32(msg + 4, 32); w32(msg + 8, u->richiesta++); w32(msg + 12, 0x0001010E);
        w32(msg + 16, 4); w32(msg + 20, 20); w32(msg + 24, 0); w32(msg + 28, 0x9);
        k = comando(u, msg, 32, 0x80000005, resp, sizeof resp);
        if (k < 16 || r32(resp + 12) != 0) { if (k >= 0) errore(u, @"RNDIS: filtro pacchetti rifiutato", nil); iml_usb_chiudi(p); return 0; }

        u->aperto = 1;
        for (int i = 0; i < 4; i++) leggi(u);
        uint8_t a[128];
        int n = iml_rete_arp_richiesta(&u->rete, a, sizeof a);
        inviaGrezzo((__bridge void *)u, a, n);
        u->ultimoArp = u->ultimoKeep = ora();
        return u->guasto ? 0 : 1;
    }
}

void iml_usb_chiudi(iml_usb *p) {
    IMLUsb *u = (__bridge IMLUsb *)p;
    @autoreleasepool {
        int eraAperto = u->aperto;
        u->aperto = 0;
        if (eraAperto && u->ctrl && !u->guasto) {        // HALT, cortesia verso i goggles
            uint8_t msg[12]; w32(msg, 3); w32(msg + 4, 12); w32(msg + 8, u->richiesta++);
            comando(u, msg, 12, 0, NULL, 0);
        }
        [u->in abortWithOption:IOUSBHostAbortOptionSynchronous error:nil];
        [u->out abortWithOption:IOUSBHostAbortOptionSynchronous error:nil];
        u->in = nil; u->out = nil;
        [u->dati destroy]; [u->ctrl destroy];
        u->dati = nil; u->ctrl = nil;
        pthread_mutex_lock(&u->m);
        while (u->quanti) { free(u->coda[u->testa]); u->testa = (u->testa + 1) % CODA; u->quanti--; }
        pthread_mutex_unlock(&u->m);
    }
}

void iml_usb_manda(iml_usb *p, const uint8_t *d, int n) {
    IMLUsb *u = (__bridge IMLUsb *)p;
    if (!u->aperto || u->guasto) return;
    uint8_t m[2048];
    int k = iml_rete_udp(&u->rete, d, n, m, sizeof m);
    if (k) @autoreleasepool { inviaGrezzo((__bridge void *)u, m, k); }
}

int iml_usb_ricevi(iml_usb *p, uint8_t *buf, int cap, int ms) {
    IMLUsb *u = (__bridge IMLUsb *)p;
    if (!u->aperto || u->guasto) return -1;
    double t = ora();
    @autoreleasepool {
        if (!u->rete.suo_noto && t - u->ultimoArp > 0.5) {          // chi è 192.168.60.2?
            uint8_t a[128]; int n = iml_rete_arp_richiesta(&u->rete, a, sizeof a);
            inviaGrezzo((__bridge void *)u, a, n); u->ultimoArp = t;
        }
        if (t - u->ultimoKeep > 3 && !u->keepInCorso) {             // KEEPALIVE RNDIS ogni 3 s,
            u->ultimoKeep = t; u->keepInCorso = 1;                   // a parte: la ricezione non si ferma
            uint32_t id = u->richiesta++;
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                @autoreleasepool {
                    uint8_t msg[12], resp[64]; w32(msg, 8); w32(msg + 4, 12); w32(msg + 8, id);
                    if (u->aperto && !u->guasto) comando(u, msg, 12, 0x80000008, resp, sizeof resp);
                    u->keepInCorso = 0;
                }
            });
        }
    }
    pthread_mutex_lock(&u->m);
    if (!u->quanti && !u->guasto) {
        struct timespec ts; struct timeval tv; gettimeofday(&tv, NULL);
        long ns = (tv.tv_usec + (long)ms * 1000) * 1000;
        ts.tv_sec = tv.tv_sec + ns / 1000000000; ts.tv_nsec = ns % 1000000000;
        pthread_cond_timedwait(&u->c, &u->m, &ts);
    }
    int n = 0;
    if (u->quanti) {
        n = MIN(u->lung[u->testa], cap);
        memcpy(buf, u->coda[u->testa], n);
        free(u->coda[u->testa]);
        u->testa = (u->testa + 1) % CODA; u->quanti--;
    } else if (u->guasto) n = -1;
    pthread_mutex_unlock(&u->m);
    return n;
}

int iml_usb_scartati(iml_usb *p) { return ((__bridge IMLUsb *)p)->scartati; }
