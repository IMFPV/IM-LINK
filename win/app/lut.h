#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// Lettura dei file LUT 3D ".cube" (formato Adobe/IRIDAS).
#include <stdint.h>
/// Ritorna N*N*N campioni RGBA a 16 bit float (rosso che varia più in fretta), da liberare con free().
/// NULL se il file non va: il motivo (in inglese, per l'interfaccia) è in `errore`.
uint16_t *iml_lut_leggi(const char *file, int *n, float minimo[3], float massimo[3], char *errore, int cap);
#ifdef __cplusplus
}
#endif
