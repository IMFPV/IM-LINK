// Velocità vera della sorgente per la griglia dei file (come Cadenza in mac/app/Registratore.swift):
// 24, 25, 30, 50, 60, 100 o 120 fps (100: O4 in modalità racing). Con una griglia fissa a 60 un video a 50 fps scattava (dic 2026).
#pragma once
#include <cmath>
#include <deque>

/// Contando le immagini arrivate in circa 2 s: contano solo il primo e l'ultimo tempo, quindi gli arrivi a
/// raffica (Wi-Fi, TCP) non sbagliano il conto. Se non torna con nessuna velocità nota (PC che perde
/// molte immagini) resta quella di prima.
inline int velocitaDa(const std::deque<double> &d, int prima) {
    if (d.size() < 2 || d.back() - d.front() < 0.5) return prima;
    const double f = double(d.size() - 1) / (d.back() - d.front());
    int migliore = prima;
    double dist = 1e9;
    for (int g : { 24, 25, 30, 50, 60, 100, 120 })
        if (f >= g * 0.88 && f <= g * 1.1 && std::fabs(f - g) < dist) { dist = std::fabs(f - g); migliore = g; }
    return migliore;
}
