#!/usr/bin/env bash
# FFmpeg ridotto per Windows: decodifica H.264, codifica H.264 con Media Foundation (la scheda video
# del PC), scrittura MP4. Solo parti LGPL, in DLL separate. Lo chiama costruisci.sh.
# Dirette: RTMP/RTMPS (TLS di Windows, Schannel), FLV, AAC; musica: MP3, M4A/AAC, WAV, FLAC, OGG.
# Codificatori H.264 provati dall'app: Media Foundation, AMD AMF, NVIDIA NVENC, Intel Quick Sync,
# OpenH264 (Cisco) e MPEG-4 come ultima risorsa. Le parti di terzi le prepara dipendenze.sh.
# Il sorgente è quello già usato da IM-LINK Mac (si legge soltanto).
set -euo pipefail
cd "$(dirname "$0")"
V=8.1.1
SHA=b6863adde98898f42602017462871b5f6333e65aec803fdd7a6308639c52edf3   # vedi NOTICE
SRC="$(cd ../.. && pwd)/mac/terzi/ffmpeg-src/ffmpeg-$V.tar.xz"
DEST="$(cd .. && pwd)/terzi/ffmpeg-h264"
DEP="$(cd .. && pwd)/terzi/deps"
PKG="$(pwd)/pkg-config-mini.py"
[ -f "$DEP/lib/libvpl.a" ] || ./dipendenze.sh
[ "$(shasum -a 256 "$SRC" | cut -d' ' -f1)" = "$SHA" ] || { echo "Sorgente FFmpeg assente o diverso: $SRC"; exit 1; }
# Con nasm la decodifica usa le istruzioni veloci del processore; senza funziona, ma è più lenta.
ASM=--disable-x86asm
if command -v nasm >/dev/null; then ASM=--enable-x86asm; fi
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
tar xf "$SRC" -C "$T"
cd "$T/ffmpeg-$V"
P=x86_64-w64-mingw32-
./configure --prefix="$DEST" --enable-cross-compile --target-os=mingw32 --arch=x86_64 \
  --cross-prefix=$P --cc=${P}clang --cxx=${P}clang++ --host-cc=/usr/bin/clang $ASM \
  --disable-everything --enable-decoder=h264,hevc,mpeg4 --enable-parser=h264,hevc,mpeg4video \
  --enable-mediafoundation --enable-d3d11va --enable-encoder=h264_mf,h264_amf,h264_nvenc,h264_qsv,libopenh264,mpeg4,aac \
  --enable-amf --enable-ffnvcodec --enable-nvenc --enable-libvpl --enable-libopenh264 \
  --pkg-config="$PKG" --extra-cflags="-I$DEP/include" --enable-muxer=mp4,flv --enable-protocol=file,tcp,tls,rtmp,rtmps --enable-schannel --enable-network \
  --enable-demuxer=mp3,mov,wav,flac,ogg,aac --enable-decoder=mp3float,mp3,aac,alac,flac,vorbis,pcm_s16le,pcm_s24le,pcm_f32le \
  --enable-parser=aac,mpegaudio,flac,vorbis --enable-swresample \
  --disable-programs --disable-doc --disable-avdevice \
  --disable-swscale --disable-avfilter --disable-autodetect \
  --enable-w32threads --enable-shared --disable-static >configure.txt 2>&1 || { tail -20 configure.txt; exit 1; }
make -j8 >make.txt 2>&1 || { tail -30 make.txt; exit 1; }
rm -rf "$DEST"
make install >/dev/null 2>&1
cp COPYING.LGPLv2.1 "$DEST/FFmpeg-LGPL.txt"
echo "$ASM" >"$DEST/asm.txt"
echo "FFmpeg pronto ($ASM)"
