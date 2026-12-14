// Goggles 3 col cavo USB-C: scheda di rete RNDIS gestita dall'app (macOS non ha il driver).
// Riferimento: DJI Goggles Bridge by Baptiste Hutteau and contributors (CC BY 4.0), vedi NOTICE.
#include <stdint.h>

typedef struct iml_usb iml_usb;
iml_usb *iml_usb_new(void);
/// I goggles (2ca3:0020, "OTG Wired Connection to Computer") sono collegati?
int iml_usb_presente(void);
/// Apre la scheda di rete USB. 1 = pronta; 0 = errore (testo in iml_usb_errore).
int iml_usb_apri(iml_usb *u);
void iml_usb_chiudi(iml_usb *u);
int iml_usb_aperto(iml_usb *u);
/// Manda un datagramma UDP ai goggles (192.168.60.2:9003).
void iml_usb_manda(iml_usb *u, const uint8_t *d, int n);
/// Prossimo datagramma dai goggles. >0 byte, 0 = niente entro `ms`, -1 = cavo staccato o errore.
int iml_usb_ricevi(iml_usb *u, uint8_t *buf, int cap, int ms);
const char *iml_usb_errore(iml_usb *u);
/// Datagrammi buttati perché la coda era piena (per le prove).
int iml_usb_scartati(iml_usb *u);
