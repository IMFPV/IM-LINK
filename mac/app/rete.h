// Rete minima sopra RNDIS (USB) per parlare coi Goggles 3 collegati col cavo.
// I goggles in "OTG Wired Connection to Computer" sono una scheda di rete USB (RNDIS):
// loro 192.168.60.2, noi 192.168.60.1. Sopra passa lo stesso protocollo UDP (porta 9003) del Wi-Fi.
// Riferimento: DJI Goggles Bridge by Baptiste Hutteau and contributors (CC BY 4.0), vedi NOTICE.
// Qui solo formati standard: messaggi RNDIS (specifica Microsoft), Ethernet, ARP, IPv4, UDP.
#include <stdint.h>

#define IML_IP_NOSTRO   0xC0A83C01u   // 192.168.60.1
#define IML_IP_GOGGLES  0xC0A83C02u   // 192.168.60.2
#define IML_PORTA_NOSTRA  12346
#define IML_PORTA_GOGGLES 9003

typedef struct {
    uint8_t mio_mac[6], suo_mac[6];
    int suo_noto;
    uint16_t ip_id;
    // ricomposizione dei frammenti IP (uno alla volta: i goggles mandano in ordine)
    uint16_t fr_id; int fr_tot, fr_ricevuti; uint8_t fr_buf[65536];
    // contatori per le prove
    int n_eth, n_arp, n_udp, n_scarti;
} iml_rete;

void iml_rete_init(iml_rete *r);
/// Messaggio RNDIS (PACKET_MSG) con dentro Ethernet+IPv4+UDP verso i goggles. Ritorna i byte scritti (0 se non c'è spazio).
int iml_rete_udp(iml_rete *r, const uint8_t *dati, int n, uint8_t *out, int cap);
/// Messaggio RNDIS con una richiesta ARP "chi ha 192.168.60.2?".
int iml_rete_arp_richiesta(iml_rete *r, uint8_t *out, int cap);
/// Analizza un trasferimento ricevuto (può contenere più messaggi RNDIS). Per ogni datagramma UDP
/// dalla porta 9003 chiama `udp`; se serve rispondere (ARP) chiama `invia` col messaggio pronto.
void iml_rete_analizza(iml_rete *r, const uint8_t *in, int n,
                       void (*udp)(void *ctx, const uint8_t *d, int n),
                       void (*invia)(void *ctx, const uint8_t *d, int n), void *ctx);
