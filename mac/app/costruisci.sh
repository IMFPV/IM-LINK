#!/usr/bin/env bash
# Costruisce "mac/IM-LINK Mac.app" (la versione per Mac, senza Raspberry), autonoma: non serve Homebrew sul Mac che la usa.
# Servono solo gli strumenti da riga di comando di Xcode (xcode-select --install).
set -euo pipefail
cd "$(dirname "$0")"
# Funzioni non ancora pubbliche (decisione di Ivan, 14 dic 2026): la sua versione le ha tutte, quella
# pubblica (--pubblica) ne riceve una nuova per aggiornamento. Ognuna: NOME (flag #if NOME) e il suo file.
# Quando una esce, si toglie da qui e si tolgono i suoi #if.
PRIVATE=()
DMG=0; PUBBLICA=0
for a in "$@"; do case "$a" in --dmg) DMG=1 ;; --pubblica) PUBBLICA=1 ;; esac; done
EXTRA=(); FLAG=()
if [ $PUBBLICA = 0 ]; then
  for p in ${PRIVATE[@]+"${PRIVATE[@]}"}; do FLAG+=(-D "${p%%:*}"); EXTRA+=("${p#*:}"); done
fi
# Versione: cambiala qui quando aggiungi funzioni. La build (data e ora) cambia da sola.
# 0.1 video dal vivo · 0.2 registrazione e Syphon/OBS · 0.3 stabilizzazione, fisheye, formati,
# logo, replay, app autonoma · 0.4 pannello integrato con dati, uscita HDMI pulita, interfaccia in inglese
# 0.5 ingresso dal cavo USB-C (OTG Wired Connection to Computer), oltre al Wi-Fi
# 0.9.1 non resta più bloccata a pochi fotogrammi dopo un rallentamento
# 0.10 sorgente IM-TAP: flusso H.265 su TCP (fino a 60 Mbit/s), decodifica hardware
# 0.11 IM-TAP: anche H.264 nativo del drone (1440x1080, 50-60 fps, ~64 Mbit/s), codec riconosciuto da solo, H.264 con thread per slice; file e replay sulla griglia vera (50 o 60 fps); IM-TAP rifà adb forward dopo stacca/riattacca
# 0.12 IM-TAP: file "originale" copiato dal flusso del drone senza ricompressione (H.264/H.265, fino a 60 Mbit/s); velocità dei file misurata su 3 s uguali; testo di stato più largo
# 0.6 LUT 3D, registrazione della finestra intera, pacchetto .dmg
# 0.13 Slow-mo (tasto M, ultimi 10 s al rallentatore); stabilizzazione nuova (Instant: doppio esponenziale; Smooth: retta pesata con anticipo e larghezza scelta dal margine), niente correzione dello zoom
VERSIONE=0.13
BUILD=$(date +%Y%m%d.%H%M)
# FFmpeg ridotto: solo decodifica H.264 e H.265 (H.265 per IM-TAP), licenza LGPL (niente x264/x265 GPL di Homebrew).
FFV=8.1.1
FF=$(cd ../terzi && pwd)/ffmpeg-h264
if [ ! -f "$FF/.hevc" ]; then
  S=../terzi/ffmpeg-src
  [ -f "$S/ffmpeg-$FFV.tar.xz" ] || { echo "Manca $S/ffmpeg-$FFV.tar.xz (da https://ffmpeg.org/releases/)"; exit 1; }
  ( cd "$S" && rm -rf "ffmpeg-$FFV" && tar xf "ffmpeg-$FFV.tar.xz" && cd "ffmpeg-$FFV" &&
    ./configure --prefix="$FF" --disable-everything --enable-decoder=h264,hevc --enable-parser=h264,hevc \
      --disable-programs --disable-doc --disable-network --disable-avformat --disable-avdevice \
      --disable-swresample --disable-swscale --disable-avfilter --disable-autodetect \
      --enable-shared --disable-static --install-name-dir=@rpath \
      --extra-cflags=-mmacosx-version-min=14.0 --extra-ldflags=-mmacosx-version-min=14.0 >/dev/null &&
    rm -rf "$FF" && make -j8 >/dev/null && make install >/dev/null && touch "$FF/.hevc" )
fi
APP="${APP:-../IM-LINK Mac.app}"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT

clang -O2 -Wall -mmacosx-version-min=14.0 -I"$FF/include" -c decoder.c -o "$T/decoder.o"
clang -O3 -Wall -mmacosx-version-min=14.0 -c stab.c -o "$T/stab.o"
clang -O2 -Wall -mmacosx-version-min=14.0 -c lut.c -o "$T/lut.o"
# Syphon (uscita verso OBS): sorgenti in ../terzi/Syphon-Framework, licenza BSD (vedi NOTICE).
SY=../terzi/Syphon-Framework
mkdir -p ../terzi/include; [ -e ../terzi/include/Syphon ] || ln -s ../Syphon-Framework ../terzi/include/Syphon
for f in "$SY"/*.m "$SY"/*.c; do
  o="$T/sy_$(basename "${f%.*}").o"
  clang -c -O2 -fobjc-arc -mmacosx-version-min=14.0 -DSYPHON_CORE_SHARE -Wno-deprecated-declarations \
    -include "$SY/Syphon_Prefix.pch" -I../terzi/include -I"$SY" "$f" -o "$o"
done
clang -c -O2 -Wall -fobjc-arc -mmacosx-version-min=14.0 -I../terzi/include syphon.m -o "$T/syphon.o"
clang -c -O2 -Wall -mmacosx-version-min=14.0 rete.c -o "$T/rete.o"
clang -c -O2 -Wall -fobjc-arc -mmacosx-version-min=14.0 usb.m -o "$T/usb.o"
# -Onone di proposito: con -O (Swift 5.8) il thread di decodifica restava fermo in attesa e
# il video non partiva. Il lavoro pesante è in libavcodec e decoder.c, già ottimizzati.
swiftc -Onone -target "$(uname -m)-apple-macos14.0" -import-objc-header ponte.h \
  Rtmp.swift Audio.swift Diretta.swift Ricevitore.swift Registratore.swift RegNativo.swift Impostazioni.swift Uscita.swift Replay.swift Rallenty.swift RegFinestra.swift Pannello.swift Animazione.swift Apertura.swift SchermoEsterno.swift ${EXTRA[@]+"${EXTRA[@]}"} main.swift ${FLAG[@]+"${FLAG[@]}"} "$T"/*.o -L"$FF/lib" -lavcodec -lavutil -Xlinker -rpath -Xlinker @executable_path/../Frameworks \
  -framework IOSurface -framework OpenGL -framework Metal -framework VideoToolbox -framework MetalKit -framework IOUSBHost -framework IOKit -o "$T/IM-LINK-Mac"

mkdir "$T/i.iconset"
for s in 16 32 128 256 512; do
  sips -s format png -z $s $s ../icona/app.png --out "$T/i.iconset/icon_${s}x${s}.png" >/dev/null
  sips -s format png -z $((s*2)) $((s*2)) ../icona/app.png --out "$T/i.iconset/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$T/i.iconset" -o "$T/icona.icns"

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" "$APP/Contents/Frameworks"
cp "$T/IM-LINK-Mac" "$APP/Contents/MacOS/"
cp "$FF/lib/libavcodec.62.dylib" "$FF/lib/libavutil.60.dylib" "$APP/Contents/Frameworks/"
tar xOf ../terzi/ffmpeg-src/ffmpeg-$FFV.tar.xz ffmpeg-$FFV/COPYING.LGPLv2.1 > "$APP/Contents/Resources/FFmpeg-LGPL.txt"
cp "$T/icona.icns" ../../docs/manuale/logo.jpg "$APP/Contents/Resources/"
cp "$SY/License.txt" "$APP/Contents/Resources/Syphon-License.txt"
cp ../NOTICE "$APP/Contents/Resources/NOTICE.txt"
cat > "$APP/Contents/Info.plist" <<'P'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>IM-LINK Mac</string>
<key>CFBundleDisplayName</key><string>IM-LINK Mac</string>
<key>CFBundleIdentifier</key><string>it.imfpv.imlink</string>
<key>CFBundleExecutable</key><string>IM-LINK-Mac</string>
<key>CFBundleIconFile</key><string>icona</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>VERSIONE</string>
<key>CFBundleVersion</key><string>BUILD</string>
<key>LSMinimumSystemVersion</key><string>14.0</string>
<key>NSHighResolutionCapable</key><true/>
<key>NSLocalNetworkUsageDescription</key><string>IM-LINK Mac receives the live video from DJI goggles over Wi-Fi.</string>
<key>NSMicrophoneUsageDescription</key><string>IM-LINK Mac uses the microphone for your commentary during live streams.</string>
<key>CFBundleDevelopmentRegion</key><string>en</string>
</dict></plist>
P
plutil -replace CFBundleShortVersionString -string "$VERSIONE" "$APP/Contents/Info.plist"
plutil -replace CFBundleVersion -string "$BUILD" "$APP/Contents/Info.plist"
# chiavi in più di Info.plist chieste dai file delle funzioni private: righe "// plist: CHIAVE TIPO VALORE"
for f in ${EXTRA[@]+"${EXTRA[@]}"}; do
  { grep '^// plist: ' "$f" || true; } | while read -r _ _ k t v; do plutil -insert "$k" -"$t" "$v" "$APP/Contents/Info.plist"; done
done
for f in "$APP"/Contents/Frameworks/*.dylib; do codesign --force --sign - "$f"; done
codesign --force --sign - "$APP"
echo "Fatto: $APP  (versione $VERSIONE, build $BUILD)"

# Pacchetto da dare ad altri: ./costruisci.sh --dmg
if [ $DMG = 1 ]; then
  D="$T/dmg"; mkdir -p "$D"
  cp -R "$APP" "$D/"
  ln -s /Applications "$D/Applications"
  cp ../NOTICE "$D/NOTICE.txt"
  cp ../../docs/manuale/IM-LINK-Mac-Manuale.pdf "$D/Manuale - User Manual.pdf"
  cat > "$D/README.txt" <<'R'
IM-LINK Mac - live video from DJI Goggles 3 (Wi-Fi or USB-C cable)

Requires: Mac with Apple Silicon (M1 or later), macOS 14 or later.

1. Drag "IM-LINK Mac" onto "Applications".
2. Open it. macOS blocks it the first time because it is not notarized by Apple
   (it may even say the app "is damaged"). Fix it once with Terminal
   (Applications > Utilities > Terminal), paste this line and press Return:

   xattr -dr com.apple.quarantine "/Applications/IM-LINK Mac.app"

   Then open IM-LINK Mac again. (Alternative: System Settings >
   Privacy & Security, scroll down, click "Open Anyway".)
3. On the goggles turn on Share Liveview to Mobile Device via Wi-Fi.
   With the cable, also turn on Settings > About > OTG Wired Connection to Computer.
R
  DMG="../IM-LINK-Mac-$VERSIONE.dmg"
  hdiutil create -quiet -ov -volname "IM-LINK Mac" -srcfolder "$D" -format UDZO "$DMG"
  echo "Pacchetto: $(cd .. && pwd)/IM-LINK-Mac-$VERSIONE.dmg"
fi
