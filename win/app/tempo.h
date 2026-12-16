#pragma once
#include <windows.h>
/// Orologio monotono, in secondi.
inline double adesso() {
    static const double f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return double(x.QuadPart); }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return double(t.QuadPart) / f;
}
