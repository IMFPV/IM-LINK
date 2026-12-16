// Copiato senza modifiche da mac/app/stab.c.
// Stima del movimento tra due immagini piccole (grigio 8 bit), per la stabilizzazione.
// Metodo classico: punti su una griglia con abbastanza dettaglio, inseguiti con Lucas-Kanade
// piramidale (andata e ritorno per scartare gli errori), poi similitudine (spostamento,
// rotazione, scala) ai minimi quadrati, togliendo i punti che non tornano (oggetti in movimento).
#include "stab.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define LIV 3
#define MAXP 256

typedef struct { int w, h; float *px; } img;

struct iml_stab {
    int w, h;
    img prec[LIV], cur[LIV];
    int pronta;
    double T, mezza;     // lente (vedi iml_stab_lente); T = 0: immagine piatta
};

void iml_stab_lente(iml_stab *s, double T, double mezza) { s->T = T; s->mezza = mezza > 0 ? mezza : 1; }

/// Pixel -> coordinate angolari (longitudine, latitudine del raggio) riportate in pixel: una rotazione
/// della camera diventa quasi uno spostamento uniforme anche ai bordi di una lente larga.
static void angolare(const iml_stab *s, float *x, float *y) {
    if (s->T <= 0) return;
    double u = s->h * 0.5, k = s->mezza * s->T;
    double X = (*x - s->w * 0.5) / u * k, Y = (*y - s->h * 0.5) / u * k;
    double lon = atan(X), lat = atan(Y);     // angoli attorno ai due assi della camera
    *x = (float)(s->w * 0.5 + lon / k * u);
    *y = (float)(s->h * 0.5 + lat / k * u);
}

static void piramide(img *p, const uint8_t *g, int w, int h, int riga, int passo) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) p[0].px[y * w + x] = g[(size_t)y * riga + (size_t)x * passo];
    for (int l = 1; l < LIV; l++) {
        img *a = &p[l - 1], *b = &p[l];
        for (int y = 0; y < b->h; y++)
            for (int x = 0; x < b->w; x++) {
                const float *s = a->px + (2 * y) * a->w + 2 * x;
                b->px[y * b->w + x] = 0.25f * (s[0] + s[1] + s[a->w] + s[a->w + 1]);
            }
    }
}

static inline float campiona(const img *m, float x, float y) {
    if (x < 0) x = 0; if (y < 0) y = 0;
    if (x > m->w - 1.001f) x = m->w - 1.001f;
    if (y > m->h - 1.001f) y = m->h - 1.001f;
    int ix = (int)x, iy = (int)y;
    float fx = x - ix, fy = y - iy;
    const float *p = m->px + iy * m->w + ix;
    return (p[0] * (1 - fx) + p[1] * fx) * (1 - fy) + (p[m->w] * (1 - fx) + p[m->w + 1] * fx) * fy;
}

#define R 5   /* finestra 11×11 */

/// Insegue il punto (x,y) da A a B. Restituisce 0 se fallisce.
static int lk(const img *A, const img *B, float x, float y, float *ox, float *oy) {
    float gx = 0, gy = 0;   // spostamento stimato al livello corrente
    for (int l = LIV - 1; l >= 0; l--) {
        float sc = 1.0f / (1 << l);
        float px = x * sc, py = y * sc;
        const img *a = &A[l], *b = &B[l];
        float Ixx = 0, Ixy = 0, Iyy = 0;
        float Ix[(2 * R + 1) * (2 * R + 1)], Iy[(2 * R + 1) * (2 * R + 1)], Ia[(2 * R + 1) * (2 * R + 1)];
        int k = 0;
        for (int j = -R; j <= R; j++)
            for (int i = -R; i <= R; i++, k++) {
                float u = px + i, v = py + j;
                Ix[k] = 0.5f * (campiona(a, u + 1, v) - campiona(a, u - 1, v));
                Iy[k] = 0.5f * (campiona(a, u, v + 1) - campiona(a, u, v - 1));
                Ia[k] = campiona(a, u, v);
                Ixx += Ix[k] * Ix[k]; Ixy += Ix[k] * Iy[k]; Iyy += Iy[k] * Iy[k];
            }
        float det = Ixx * Iyy - Ixy * Ixy;
        if (det < 1e-3f) return 0;
        for (int it = 0; it < 10; it++) {
            float bx = 0, by = 0;
            k = 0;
            for (int j = -R; j <= R; j++)
                for (int i = -R; i <= R; i++, k++) {
                    float d = campiona(b, px + gx + i, py + gy + j) - Ia[k];
                    bx += d * Ix[k]; by += d * Iy[k];
                }
            float dx = -(Iyy * bx - Ixy * by) / det, dy = -(Ixx * by - Ixy * bx) / det;
            gx += dx; gy += dy;
            if (dx * dx + dy * dy < 0.0004f) break;
        }
        if (l > 0) { gx *= 2; gy *= 2; }
    }
    *ox = x + gx; *oy = y + gy;
    return isfinite(*ox) && isfinite(*oy);
}

/// Dettaglio intorno al punto: autovalore minore del tensore di struttura (Shi-Tomasi).
static float dettaglio(const img *a, int x, int y) {
    float Ixx = 0, Ixy = 0, Iyy = 0;
    for (int j = -3; j <= 3; j++)
        for (int i = -3; i <= 3; i++) {
            const float *p = a->px + (y + j) * a->w + x + i;
            float ix = 0.5f * (p[1] - p[-1]), iy = 0.5f * (p[a->w] - p[-a->w]);
            Ixx += ix * ix; Ixy += ix * iy; Iyy += iy * iy;
        }
    float t = 0.5f * (Ixx + Iyy), d = sqrtf(0.25f * (Ixx - Iyy) * (Ixx - Iyy) + Ixy * Ixy);
    return t - d;
}

iml_stab *iml_stab_new(int w, int h) {
    iml_stab *s = calloc(1, sizeof *s);
    s->w = w; s->h = h;
    for (int l = 0; l < LIV; l++) {
        int lw = w >> l, lh = h >> l;
        s->prec[l] = (img){ lw, lh, calloc((size_t)lw * lh, sizeof(float)) };
        s->cur[l] = (img){ lw, lh, calloc((size_t)lw * lh, sizeof(float)) };
    }
    return s;
}

void iml_stab_free(iml_stab *s) {
    if (!s) return;
    for (int l = 0; l < LIV; l++) { free(s->prec[l].px); free(s->cur[l].px); }
    free(s);
}

void iml_stab_reset(iml_stab *s) { s->pronta = 0; }

static int cmpf(const void *a, const void *b) { float x = *(const float *)a, y = *(const float *)b; return (x > y) - (x < y); }

int iml_stab_misura(iml_stab *s, const uint8_t *grigio, int riga, int passo, iml_moto *m) {
    piramide(s->cur, grigio, s->w, s->h, riga, passo);
    int ok = 0;
    if (s->pronta) {
        const img *a = &s->prec[0];
        // punti candidati su griglia 16×12, tengo quelli con più dettaglio
        float px[MAXP], py[MAXP], qx[MAXP], qy[MAXP], forza[MAXP];
        int n = 0;
        int marg = 20;
        for (int gy = 0; gy < 12; gy++)
            for (int gx = 0; gx < 16; gx++) {
                int x = marg + gx * (s->w - 2 * marg) / 15, y = marg + gy * (s->h - 2 * marg) / 11;
                float f = dettaglio(a, x, y);
                if (f > 50.0f && n < MAXP) { px[n] = x; py[n] = y; forza[n] = f; n++; }
            }
        (void)forza;
        int k = 0;
        for (int i = 0; i < n; i++) {
            float x1, y1, x0, y0;
            if (!lk(s->prec, s->cur, px[i], py[i], &x1, &y1)) continue;
            if (!lk(s->cur, s->prec, x1, y1, &x0, &y0)) continue;
            if ((x0 - px[i]) * (x0 - px[i]) + (y0 - py[i]) * (y0 - py[i]) > 1.0f) continue;   // andata ≠ ritorno
            px[k] = px[i]; py[k] = py[i]; qx[k] = x1; qy[k] = y1; k++;
        }
        n = k;
        for (int i = 0; i < n; i++) { angolare(s, &px[i], &py[i]); angolare(s, &qx[i], &qy[i]); }
        // similitudine: q = [a -b; b a] p + t, coordinate rispetto al centro
        float cx = s->w * 0.5f, cy = s->h * 0.5f;
        int usa[MAXP]; for (int i = 0; i < n; i++) usa[i] = 1;
        double A = 1, B = 0, TX = 0, TY = 0;
        int nusati = n;
        for (int giro = 0; giro < 4 && nusati >= 8; giro++) {
            double sx = 0, sy = 0, sqx = 0, sqy = 0, N = 0;
            for (int i = 0; i < n; i++) if (usa[i]) { sx += px[i] - cx; sy += py[i] - cy; sqx += qx[i] - cx; sqy += qy[i] - cy; N++; }
            double mx = sx / N, my = sy / N, mqx = sqx / N, mqy = sqy / N;
            double num_a = 0, num_b = 0, den = 0;
            for (int i = 0; i < n; i++) if (usa[i]) {
                double x = px[i] - cx - mx, y = py[i] - cy - my, u = qx[i] - cx - mqx, v = qy[i] - cy - mqy;
                num_a += x * u + y * v; num_b += x * v - y * u; den += x * x + y * y;
            }
            if (den < 1e-6) break;
            A = num_a / den; B = num_b / den;
            TX = mqx - (A * mx - B * my); TY = mqy - (B * mx + A * my);
            // residui e soglia
            float res[MAXP]; int nr = 0; float tutti[MAXP];
            for (int i = 0; i < n; i++) {
                double x = px[i] - cx, y = py[i] - cy;
                double ex = A * x - B * y + TX - (qx[i] - cx), ey = B * x + A * y + TY - (qy[i] - cy);
                tutti[i] = (float)sqrt(ex * ex + ey * ey);
                if (usa[i]) res[nr++] = tutti[i];
            }
            qsort(res, nr, sizeof(float), cmpf);
            float soglia = fmaxf(0.75f, 2.5f * res[nr / 2]);
            nusati = 0;
            for (int i = 0; i < n; i++) { usa[i] = tutti[i] <= soglia; nusati += usa[i]; }
        }
        if (nusati >= 8) {
            double unita = s->h * 0.5;
            m->x = TX / unita; m->y = TY / unita;
            m->a = atan2(B, A); m->s = log(sqrt(A * A + B * B));
            m->punti = nusati;
            ok = 1;
        }
    }
    for (int l = 0; l < LIV; l++) { img t = s->prec[l]; s->prec[l] = s->cur[l]; s->cur[l] = t; }
    s->pronta = 1;
    return ok;
}
