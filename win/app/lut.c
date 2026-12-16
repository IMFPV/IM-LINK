// Vedi lut.h.
#include "lut.h"
// Copiato da mac/app/lut.c. Su Windows (x86) il tipo a 16 bit si chiama _Float16.
#if defined(__aarch64__)
typedef __fp16 mezzo;
#else
typedef _Float16 mezzo;
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#ifdef _WIN32
#include <windows.h>
#endif

uint16_t *iml_lut_leggi(const char *file, int *n, float mn[3], float mx[3], char *err, int cap) {
    for (int i = 0; i < 3; i++) { mn[i] = 0; mx[i] = 1; }
    #ifdef _WIN32
    // Su Windows il nome del file arriva in UTF-8: si apre con la versione "larga" (accenti, cartelle con nomi non inglesi).
    wchar_t wf[1024];
    FILE *f = MultiByteToWideChar(CP_UTF8, 0, file, -1, wf, 1024) > 0 ? _wfopen(wf, L"r") : NULL;
#else
    FILE *f = fopen(file, "r");
#endif
    if (!f) { snprintf(err, cap, "file not found"); return NULL; }
    char r[512];
    int N = 0; long k = 0, tot = 0;
    uint16_t *d = NULL;
    const char *perche = NULL;
    while (!perche && fgets(r, sizeof r, f)) {
        char *p = r;
        if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;   // BOM
        while (isspace((unsigned char)*p)) p++;
        if (!*p || *p == '#') continue;
        float a, b, c;
        if (!strncmp(p, "LUT_3D_SIZE", 11)) {
            if (d || sscanf(p + 11, "%d", &N) != 1 || N < 2 || N > 128) { perche = "unsupported LUT size"; break; }
            tot = (long)N * N * N;
            d = malloc(tot * 8);
            if (!d) perche = "not enough memory";
        } else if (!strncmp(p, "LUT_1D_SIZE", 11)) perche = "this is a 1D LUT: a 3D LUT is needed";
        else if (!strncmp(p, "LUT_3D_INPUT_RANGE", 18)) {
            if (sscanf(p + 18, "%f %f", &a, &b) == 2) for (int i = 0; i < 3; i++) { mn[i] = a; mx[i] = b; }
        } else if (!strncmp(p, "DOMAIN_MIN", 10)) { if (sscanf(p + 10, "%f %f %f", &a, &b, &c) == 3) { mn[0] = a; mn[1] = b; mn[2] = c; } }
        else if (!strncmp(p, "DOMAIN_MAX", 10)) { if (sscanf(p + 10, "%f %f %f", &a, &b, &c) == 3) { mx[0] = a; mx[1] = b; mx[2] = c; } }
        else if (isalpha((unsigned char)*p)) continue;                     // TITLE e altre parole chiave
        else {
            if (!d || sscanf(p, "%f %f %f", &a, &b, &c) != 3 || !isfinite(a) || !isfinite(b) || !isfinite(c)) perche = "not a valid .cube file";
            else if (k >= tot) perche = "too many values in the file";
            else { mezzo v[4] = { a, b, c, 1 }; memcpy(d + k * 4, v, 8); k++; }
        }
    }
    fclose(f);
    if (!perche && (!d || k != tot)) perche = "not a valid .cube file";
    for (int i = 0; i < 3; i++) if (!perche && !(mx[i] > mn[i])) perche = "invalid range in the file";
    if (perche) { snprintf(err, cap, "%s", perche); free(d); return NULL; }
    *n = N;
    return d;
}
