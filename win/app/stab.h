#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// Stima del movimento per la stabilizzazione (vedi stab.c).
#include <stdint.h>

typedef struct { double x, y, a, s; int punti; } iml_moto;   // unità: mezza altezza; y verso il basso
typedef struct iml_stab iml_stab;
iml_stab *iml_stab_new(int w, int h);
void iml_stab_free(iml_stab *s);
void iml_stab_reset(iml_stab *s);
/// Movimento del contenuto dall'immagine precedente a questa. 0 = non misurabile.
/// `grigio` punta al primo campione, `riga` byte tra le righe, `passo` byte tra i pixel.
int iml_stab_misura(iml_stab *s, const uint8_t *grigio, int riga, int passo, iml_moto *m);
/// Lente: T = tangente del semicampo verticale, mezza = scala dell'immagine d'analisi. T = 0: piatta.
void iml_stab_lente(iml_stab *s, double T, double mezza);
#ifdef __cplusplus
}
#endif
