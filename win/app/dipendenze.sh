#!/usr/bin/env bash
# Prepara le parti di terzi per i codificatori H.264 diretti (tutte non GPL), usate da ffmpeg.sh:
#   AMF (AMD, MIT, solo intestazioni), nv-codec-headers (NVIDIA, MIT, solo intestazioni),
#   libvpl (Intel Quick Sync, MIT, compilata qui come libreria statica),
#   OpenH264 (Cisco, BSD, solo intestazioni + ponte che carica la DLL al bisogno: la DLL di Cisco
#   non si distribuisce, l'app la usa solo se l'utente la mette accanto all'exe).
# I pacchetti sono in win/terzi/scaricati (vedi NOTICE per fonti e impronte SHA-256).
set -euo pipefail
cd "$(dirname "$0")/.."
W=$PWD
export PATH="$W/strumenti/llvm-mingw-20261202-ucrt-macos-universal/bin:$PATH"
S=$W/terzi/scaricati
D=$W/terzi/deps
controlla() { [ "$(shasum -a 256 "$S/$1" | cut -d' ' -f1)" = "$2" ] || { echo "File assente o diverso: $S/$1"; exit 1; }; }
controlla AMF-headers-v1.5.3.tar.gz 0f521ad98041f8001147cded4a660127f18b1c27a801a5cd691bda1fa48381be
controlla nv-codec-headers-12.1.14.1.tar.gz 043e46265517855f13bcb98b3a225b2761b2a83983b1645fa1d05876f1c3a781
controlla libvpl-2.17.0.tar.gz 4de3e2faf1e8307fb282e4a43f443191810f6a6b0a484fffa7995ba1c814c6ec
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
rm -rf "$D"; mkdir -p "$D/include" "$D/lib/pkgconfig"

# AMF: FFmpeg cerca <AMF/core/Version.h>
tar xf "$S/AMF-headers-v1.5.3.tar.gz" -C "$T"
cp -R "$T/amf-headers-v1.5.3/AMF" "$D/include/"

# nv-codec-headers 12.1 (driver NVIDIA 530 o più recenti)
tar xf "$S/nv-codec-headers-12.1.14.1.tar.gz" -C "$T"
make -C "$T/nv-codec-headers-12.1.14.1" PREFIX="$D" install >/dev/null

# libvpl: con mingw la macro wcscpy_s del dispatcher scatta per errore (_MSC_VER assente)
tar xf "$S/libvpl-2.17.0.tar.gz" -C "$T"
sed -i '' 's/^#if _MSC_VER < 1400/#if defined(_MSC_VER) \&\& _MSC_VER < 1400/' \
  "$T/libvpl-2.17.0/libvpl/src/windows/mfx_dispatcher_defs.h"
cmake -S "$T/libvpl-2.17.0" -B "$T/vpl" -G Ninja -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_C_COMPILER=x86_64-w64-mingw32-clang -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-clang++ \
  -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
  -DBUILD_TESTS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TOOLS=OFF -DINSTALL_EXAMPLES=OFF \
  -DCMAKE_INSTALL_PREFIX="$D" >"$T/vpl.txt" 2>&1 || { tail -20 "$T/vpl.txt"; exit 1; }
cmake --build "$T/vpl" -j8 >>"$T/vpl.txt" 2>&1 || { grep -A5 error "$T/vpl.txt" | head -30; exit 1; }
cmake --install "$T/vpl" >/dev/null
# libvpl è C++: la sua parte di libreria standard va dentro avcodec, così non serve libc++.dll
sed -i '' 's/-lvpl /-lvpl -l:libc++.a -l:libunwind.a /' "$D/lib/pkgconfig/vpl.pc"
cp "$T/libvpl-2.17.0/LICENSE" "$D/libvpl-LICENSE.txt"

# OpenH264: intestazioni e un piccolo "ponte" statico al posto della libreria d'importazione:
# carica la DLL di Cisco solo quando serve. Se la DLL manca, FFmpeg riceve un errore e l'app
# passa al codificatore successivo (senza ponte avcodec-62.dll non partirebbe proprio).
mkdir -p "$D/include/wels"
cp "$S"/openh264-2.7.0-api/wels/*.h "$D/include/wels/"
cat >"$T/ponte.c" <<'EOF2'
#include <windows.h>
#include <wels/codec_api.h>
static HMODULE dll(void) {
    static HMODULE h; static int provato;
    if (!provato) { provato = 1; h = LoadLibraryW(L"openh264-2.7.0-win64.dll"); }
    return h;
}
int WelsCreateSVCEncoder(ISVCEncoder **e) {
    typedef int (*F)(ISVCEncoder **);
    F f = dll() ? (F)(void *)GetProcAddress(dll(), "WelsCreateSVCEncoder") : 0;
    if (!f) { if (e) *e = 0; return 1; }
    return f(e);
}
void WelsDestroySVCEncoder(ISVCEncoder *e) {
    typedef void (*F)(ISVCEncoder *);
    F f = dll() ? (F)(void *)GetProcAddress(dll(), "WelsDestroySVCEncoder") : 0;
    if (f && e) f(e);
}
void WelsGetCodecVersionEx(OpenH264Version *v) {
    typedef void (*F)(OpenH264Version *);
    F f = dll() ? (F)(void *)GetProcAddress(dll(), "WelsGetCodecVersionEx") : 0;
    if (f) f(v); else if (v) { v->uMajor = 0; v->uMinor = 0; v->uRevision = 0; v->uReserved = 0; }
}
OpenH264Version WelsGetCodecVersion(void) { OpenH264Version v; WelsGetCodecVersionEx(&v); return v; }
EOF2
x86_64-w64-mingw32-clang -O2 -I"$D/include" -c "$T/ponte.c" -o "$T/ponte.o"
llvm-ar rcs "$D/lib/libopenh264.a" "$T/ponte.o"
cat >"$D/lib/pkgconfig/openh264.pc" <<EOF
prefix=$D
Name: openh264
Description: OpenH264 (DLL Cisco caricata al bisogno)
Version: 2.7.0
Cflags: -I\${prefix}/include
Libs: -L\${prefix}/lib -lopenh264
EOF
cp "$S/openh264-2.7.0-LICENSE" "$D/openh264-LICENSE.txt"
echo "Dipendenze pronte in $D"
