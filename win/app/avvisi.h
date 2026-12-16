// Messaggi brevi da mostrare qualche secondo (registrazione salvata, file non valido…), da qualsiasi thread.
#pragma once
#include <windows.h>
#include <cstdio>
#include <mutex>
#include <string>
#include "tempo.h"

namespace avvisi {
inline std::mutex &m() { static std::mutex x; return x; }
inline std::wstring &testo() { static std::wstring x; return x; }
inline double &fino() { static double x = 0; return x; }
}

inline void avviso(const std::wstring &t, double secondi = 4) {
    char u[512];                                          // visibile solo nelle prove (stderr)
    const int n = WideCharToMultiByte(CP_UTF8, 0, t.c_str(), -1, u, sizeof u, nullptr, nullptr);
    fprintf(stderr, "avviso: %s\n", n > 0 ? u : "?");
    std::lock_guard<std::mutex> l(avvisi::m());
    avvisi::testo() = t;
    avvisi::fino() = adesso() + secondi;
}

inline std::wstring avvisoAttuale() {
    std::lock_guard<std::mutex> l(avvisi::m());
    return adesso() < avvisi::fino() ? avvisi::testo() : std::wstring();
}
