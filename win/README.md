# IM-LINK Win

Live video from DJI Goggles 3 on a Windows PC, over Wi-Fi or a USB-C cable: record, 30 s replay,
slow-mo, OBS (Spout), HDMI / second screen, live streaming (YouTube, Twitch, Facebook, custom RTMP). Free.

Needs Windows 10 or 11, 64-bit.

> **First public version.** This is the first public release of IM-LINK Win. If something doesn't work
> on your setup, or you have ideas and requests, please open an [Issue](../../../issues)
> or write to [@\_ivanmole\_](https://www.instagram.com/_ivanmole_/) on Instagram.

## Install and start

1. Download **IM-LINK-Win-0.9.zip** from the [Releases](../../../releases) page.
2. Right-click the zip › **Properties** › tick **Unblock** › OK. Then **Extract All…**.
   Keep all the files of the folder together: there is no installer, the folder is the program.
3. Open **IM-LINK Win.exe**. The app is not signed with a paid certificate, so Windows SmartScreen
   may show **"Windows protected your PC"**. Click **More info**, then **Run anyway**.
   (If *Smart App Control* is on, Windows may block the app without that button: see the manual, chapter 3.)
4. On the goggles turn on **Share Liveview to Mobile Device**, then:
   - **Wi-Fi**: on the PC join the `DJI-GOGGLES3-…` network (it has no internet: stay connected), or
   - **USB-C cable**: on the goggles turn on *Settings › About › OTG Wired Connection to Computer*
     and connect a USB-C data cable. The first time, Windows asks for permission: choose **Yes**.
5. Close DJI Fly on your phone. The video starts by itself.

Keys: **F** full screen, **D** panel, **U** raw/output, **R** record, **S** save replay,
**M** slow-mo: the last 10 seconds again in slow motion, in the window, OBS and the live stream.
Recordings go to *Videos › IM-LINK Win*. Full guide: **Manual.html** (in the zip, opens in your browser).

IM-LINK Win never changes anything on the goggles or the drone.
Always fly with the goggles: the PC picture is for watching, recording and streaming.

## Tested with

DJI Goggles 3, firmware 01.00.14.00 and 01.00.16.00, with O4 air units, on a Windows 11 PC (AMD graphics). Other goggles have not been tested.
DJI firmware updates can change how the goggles share video.

## Build from source

The app is cross-compiled on a Mac with [llvm-mingw](https://github.com/mstorsjo/llvm-mingw).

1. Unpack `llvm-mingw-20261202-ucrt-macos-universal` into `win/strumenti/`.
   You also need `cmake`, `ninja` and `python3` (for example from Homebrew).
2. Put `ffmpeg-8.1.1.tar.xz` (from <https://ffmpeg.org/releases/> or this project's release assets)
   into `mac/terzi/ffmpeg-src/`.
3. Put `libvpl-2.17.0.tar.gz` (from <https://github.com/intel/libvpl/releases>, v2.17.0 source)
   into `win/terzi/scaricati/`. The other third-party parts are already there.
4. Run:

   ```bash
   win/app/costruisci.sh
   ```

The script builds a reduced FFmpeg (LGPL only, no GPL parts, separate DLLs: `app/ffmpeg.sh`), the encoder
dependencies (`app/dipendenze.sh`, checked by SHA-256), the app, and `win/IM-LINK-Win-<version>.zip`.

## License

IM-LINK is MIT licensed (see `LICENSE` at the top of the repository).
IM-LINK is provided "as is", without warranty of any kind.
Third-party software and its licenses: [NOTICE](NOTICE), [THIRD-PARTY-LICENSES.txt](THIRD-PARTY-LICENSES.txt).
