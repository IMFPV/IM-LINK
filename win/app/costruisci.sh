#!/usr/bin/env bash
# Costruisce la cartella "win/IM-LINK Win" (Windows 10/11 a 64 bit) dal Mac, e il suo .zip.
# Compilatore: llvm-mingw dentro win/strumenti/, oppure mingw-w64 di Homebrew.
set -euo pipefail
cd "$(dirname "$0")"
# Funzioni non ancora pubbliche (come mac/app/costruisci.sh): NOME (flag #if NOME) e il suo file.
# Senza opzioni: build di Ivan con tutto, in "win/IM-LINK Win". Con --pubblica: senza queste funzioni,
# in "win/pubblica/IM-LINK Win" (zip da caricare nella Release); manuale e README senza le parti private.
PRIVATE=()
PUBBLICA=0
for a in "$@"; do case "$a" in --pubblica) PUBBLICA=1 ;; esac; done
FLAG=(); EXTRA=()
if [ $PUBBLICA = 0 ]; then
  for p in ${PRIVATE[@]+"${PRIVATE[@]}"}; do FLAG+=(-D "${p%%:*}=1"); EXTRA+=("${p#*:}"); done
fi
for d in ../strumenti/llvm-mingw*/bin; do
  if [ -d "$d" ]; then PATH="$(cd "$d" && pwd):$PATH"; fi
done
P=x86_64-w64-mingw32
command -v $P-g++ >/dev/null && command -v $P-windres >/dev/null ||
  { echo "Manca il compilatore per Windows (vedi win/LEGGIMI.md)."; exit 1; }

FF=../terzi/ffmpeg-h264
[ -f "$FF/bin/avformat-62.dll" ] || ./ffmpeg.sh

if [ $PUBBLICA = 1 ]; then BASE=../pubblica; mkdir -p "$BASE"; else BASE=..; fi
OUT="$BASE/IM-LINK Win"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
[ -f icona.ico ] || python3 icona.py ../../mac/icona/app.png icona.ico
# logo IMFPV (tondo) dentro l'exe: app/logo.jpg (copia di web/logo.jpg del progetto)
cp logo.jpg "$T/logo.jpg"
$P-windres -c 65001 -I"$T" imlink.rc -O coff -o "$T/imlink.o"
# stabilizzatore e LUT: stesso codice C di IM-LINK Mac
$P-gcc -std=c11 -O3 -Wall -c stab.c -o "$T/stab.o"
$P-gcc -std=c11 -O2 -Wall -c lut.c -o "$T/lut.o"
# Spout2 2.007.018 (BSD, per OBS): sorgenti ufficiali in terzi/scaricati, compilati così come sono
SP=../terzi/scaricati/spout2-2.007.018
mkdir -p "$T/spout"
cp "$SP"/SpoutGL/*.cpp "$SP"/SpoutGL/*.h "$SP"/SpoutDirectX/SpoutDX/*.cpp "$SP"/SpoutDirectX/SpoutDX/*.h "$T/spout/"
SPO=()
for f in "$T"/spout/*.cpp; do
  o="${f%.cpp}.o"
  $P-g++ -std=c++17 -O2 -w -mssse3 -D_WIN32_WINNT=0x0A00 -DNOMINMAX -c "$f" -o "$o"   # SSSE3: tutti i PC a 64 bit con Windows 10/11
  SPO+=("$o")
done
# -static: il codice del compilatore sta dentro l'exe. 0x0A00 = Windows 10.
$P-g++ -std=c++17 -O2 -Wall -Wextra -Wno-missing-field-initializers -Wno-unknown-pragmas -DUNICODE -D_UNICODE \
  -D_WIN32_WINNT=0x0A00 -DNOMINMAX -DWIN32_LEAN_AND_MEAN -I"$FF/include" -municode -mwindows -static \
  ${FLAG[@]+"${FLAG[@]}"} -I"$T/spout" main.cpp ricevitore.cpp decoder.cpp schermo.cpp registratore.cpp uscita.cpp pannello.cpp impostazioni.cpp \
  spout.cpp codifica.cpp audio.cpp diretta.cpp chiavi.cpp regnativo.cpp attesa.cpp regfinestra.cpp rivedi.cpp ${EXTRA[@]+"${EXTRA[@]}"} "${SPO[@]}" "$T/stab.o" "$T/lut.o" "$T/imlink.o" -o "$T/app.exe" \
  "$FF/lib/libavformat.dll.a" "$FF/lib/libavcodec.dll.a" "$FF/lib/libavutil.dll.a" "$FF/lib/libswresample.dll.a" \
  -ld3d11 -ldxgi -ldxguid -ld3dcompiler -lws2_32 -liphlpapi -lwinmm -lshell32 -luser32 -lgdi32 -ladvapi32 -lole32 -luuid -lwindowscodecs -lcomdlg32 -lshlwapi -lpsapi -lversion -lcomctl32 -lgdiplus -lmfplat -lmf -lmfreadwrite -lmfuuid -s
# Controllo: deve essere davvero un programma Windows a 64 bit (PE32+, x86-64, finestra).
python3 - "$T/app.exe" <<'C'
import struct, sys
b = open(sys.argv[1], "rb").read()
pe = struct.unpack_from("<I", b, 0x3c)[0]
assert b[:2] == b"MZ" and b[pe:pe + 4] == b"PE\0\0", "non è un exe"
assert struct.unpack_from("<H", b, pe + 4)[0] == 0x8664, "non è x86-64"
assert struct.unpack_from("<H", b, pe + 24)[0] == 0x20b, "non è a 64 bit"
assert struct.unpack_from("<H", b, pe + 24 + 68)[0] == 2, "non è un programma a finestra"
C
rm -rf "$OUT"                         # niente file vecchi rimasti dalle versioni prima
mkdir -p "$OUT"
cp "$T/app.exe" "$OUT/IM-LINK Win.exe"
cp "$FF/bin/avcodec-62.dll" "$FF/bin/avformat-62.dll" "$FF/bin/avutil-60.dll" "$FF/bin/swresample-6.dll" "$OUT/"
# testi con a-capo di Windows (CRLF), per il Blocco note
crlf() { python3 -c 'import sys; d=open(sys.argv[1],"rb").read().replace(b"\r\n",b"\n").replace(b"\n",b"\r\n"); open(sys.argv[2],"wb").write(d)' "$1" "$2"; }
crlf "$FF/FFmpeg-LGPL.txt" "$OUT/FFmpeg-LGPL.txt"
crlf ../NOTICE "$OUT/NOTICE.txt"
crlf ../THIRD-PARTY-LICENSES.txt "$OUT/THIRD-PARTY-LICENSES.txt"
# parti private di manuale e README tra "<!-- PRIVATA -->" e "<!-- /PRIVATA -->" (README: righe "#PRIVATA" e "#/PRIVATA")
filtra() { python3 - "$1" "$2" $PUBBLICA <<'F'
import re, sys
s = open(sys.argv[1], encoding="utf-8").read()
if sys.argv[3] == "1":
    s = re.sub(r"<!-- PRIVATA -->.*?<!-- /PRIVATA -->\n?", "", s, flags=re.S)
    s = re.sub(r"^#PRIVATA\n.*?^#/PRIVATA\n", "", s, flags=re.S | re.M)
else:
    s = re.sub(r"<!-- /?PRIVATA -->\n?", "", s)
    s = re.sub(r"^#/?PRIVATA\n", "", s, flags=re.M)
s = re.sub(r"<!-- PUBBLICA -->(.*?)<!-- /PUBBLICA -->\n?", lambda m: m.group(1) if sys.argv[3] == "1" else "", s, flags=re.S)
s = re.sub(r"^#PUBBLICA\n(.*?)^#/PUBBLICA\n", lambda m: m.group(1) if sys.argv[3] == "1" else "", s, flags=re.S | re.M)
open(sys.argv[2], "w", encoding="utf-8").write(s)
F
}
filtra ../README.txt "$T/README.txt"
crlf "$T/README.txt" "$OUT/README.txt"
filtra ../Manual.html "$OUT/Manual.html"
V=$(sed -n 's/^#define IML_VERSIONE *"\(.*\)"/\1/p' versione.h)
Z="IM-LINK-Win-$V.zip"
rm -f "$BASE/IM-LINK-Win.zip" "$BASE/$Z"
( cd "$BASE" && zip -qrX "$Z" "IM-LINK Win" -x "*.DS_Store" )
echo "Fatto: $(cd "$BASE" && pwd)/$Z"
echo "SHA-256: $(shasum -a 256 "$BASE/$Z" | cut -d' ' -f1)"
