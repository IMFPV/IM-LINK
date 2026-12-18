<p align="center">
  <img src="docs/img/icon.png" width="120" alt="IM-LINK icon">
</p>

<h1 align="center">IM-LINK</h1>

<p align="center">
  <b>Live video from DJI Goggles 3 on your computer.</b><br>
  Wi-Fi or USB-C · record · 30 s replay · slow-mo · OBS · live streaming · HDMI
</p>

<p align="center">
  <a href="../../releases/download/mac-v0.13/IM-LINK-Mac-0.13.dmg"><img src="https://img.shields.io/badge/Download%20for%20Mac-v0.13-fed401?style=for-the-badge&logo=apple&logoColor=white&labelColor=111111" alt="Download for Mac"></a>
  <a href="../../releases/download/win-v0.9/IM-LINK-Win-0.9.zip"><img src="https://img.shields.io/badge/Download%20for%20Windows-v0.9-fed401?style=for-the-badge&logo=windows&logoColor=white&labelColor=111111" alt="Download for Windows"></a>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/macOS-14%2B%20·%20Apple%20Silicon-111111?logo=apple&logoColor=white" alt="macOS 14+, Apple Silicon">
  <img src="https://img.shields.io/badge/Windows-10%20·%2011%20(64--bit)-111111?logo=windows&logoColor=white" alt="Windows 10/11 64-bit">
  <img src="https://img.shields.io/badge/price-free-fed401?labelColor=111111" alt="Free">
  <a href="https://buymeacoffee.com/imfpv"><img src="https://img.shields.io/badge/Buy%20me%20a%20coffee-%E2%98%95-fed401?logo=buymeacoffee&logoColor=white&labelColor=111111" alt="Buy me a coffee"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-fed401?labelColor=111111" alt="MIT license"></a>
  <a href="https://www.instagram.com/_ivanmole_/"><img src="https://img.shields.io/badge/by-IMFPV-fed401?logo=instagram&logoColor=white&labelColor=111111" alt="by IMFPV"></a>
</p>

![IM-LINK with the live view of a DJI Goggles 3](docs/cover.png)

<table>
  <tr>
    <td><img src="docs/img/slide-02.jpg" alt="Connect"></td>
    <td><img src="docs/img/slide-03.jpg" alt="IM-TAP"></td>
    <td><img src="docs/img/slide-04.jpg" alt="Record and replay"></td>
    <td><img src="docs/img/slide-06.jpg" alt="Look and logo"></td>
    <td><img src="docs/img/slide-07.jpg" alt="Live, OBS, TV"></td>
  </tr>
</table>

## Download

| | Version | Download | Needs |
|---|---|---|---|
| 🍎 **IM-LINK Mac** | 0.13 | [**IM-LINK-Mac-0.13.dmg**](../../releases/download/mac-v0.13/IM-LINK-Mac-0.13.dmg) | macOS 14+, Apple Silicon (M1 or later) |
| 🪟 **IM-LINK Win** | 0.9 | [**IM-LINK-Win-0.9.zip**](../../releases/download/win-v0.9/IM-LINK-Win-0.9.zip) | Windows 10/11, 64-bit |
| 🐧 IM-LINK Linux | — | coming soon | Linux |

All versions: [Releases](../../releases).

> **First public version.** This is the first public release of IM-LINK. If something doesn't work
> on your setup, or you have ideas and requests, please open an [Issue](../../issues)
> or write to [@\_ivanmole\_](https://www.instagram.com/_ivanmole_/) on Instagram.

---

## Install

### 🍎 Mac

1. Open the `.dmg` and drag **IM-LINK Mac** onto **Applications**.
2. The app is free and not notarized by Apple, so the first time macOS blocks it,
   sometimes saying it **"is damaged"**. It is not. Open **Terminal**
   (Applications › Utilities), paste this line and press **Return**:

   ```bash
   xattr -dr com.apple.quarantine "/Applications/IM-LINK Mac.app"
   ```

   Needed once, and again after installing a new version.
3. If macOS asks for access to the **local network**, click **Allow**.

Manual (English, then Italian): inside the `.dmg` and in [docs/manuale](docs/manuale/IM-LINK-Mac-Manuale.pdf).

### 🪟 Windows

1. Right-click the `.zip` › **Properties** › tick **Unblock** › OK. Then **Extract All…**.
   There is no installer: keep the files of the folder together.
2. Open **IM-LINK Win.exe**. The app is free and not signed with a paid certificate,
   so Windows may say **"Windows protected your PC"**: click **More info › Run anyway**.
   (With *Smart App Control* on, see the manual, chapter 3.)
3. With the USB-C cable, the first time Windows asks for permission to set up the
   connection: click **Yes**.

Manual: **Manual.html** inside the zip (opens in your browser). More in [win/README.md](win/README.md).

> **Italiano.** Mac: trascina l'app in Applicazioni, poi nel Terminale incolla la riga sopra e premi Invio
> (serve anche se il Mac dice che l'app è danneggiata). Windows: tasto destro sullo zip › Proprietà › Sblocca,
> poi Estrai tutto; se Windows avvisa: Ulteriori informazioni › Esegui comunque.

## Connect the goggles

Turn on the goggles and the drone, close DJI Fly on your phone, then pick one:

| | Wi-Fi | USB-C cable |
|---|---|---|
| On the goggles | **Share Liveview to Mobile Device via Wi-Fi** | Same, plus **Settings › About › OTG Wired Connection to Computer** |
| On the computer | Join the **DJI-GOGGLES3-…** Wi-Fi with the goggles' password | Plug in a USB-C data cable |
| Internet on the computer | No, while on the goggles' network | Yes, Wi-Fi stays free |

Open IM-LINK: the video starts by itself.

<p align="center"><img src="docs/img/connect-cable.png" width="560" alt="Goggles connected to the computer with a USB-C cable"></p>

## Features

Same features on Mac and Windows.

<img src="docs/img/panel.png" width="230" align="right" alt="IM-LINK side panel">

- **R** records, **S** saves the last 30 seconds (replay).
  Files go to *Movies › IM-LINK Mac* on Mac, *Videos › IM-LINK Win* on Windows.
- **M** slow-mo: the last 10 seconds again in slow motion, in the window, OBS and the live stream.
- **Stabilization** (no gyro needed, it reads the motion from the picture):
  Instant (no added delay) or Smooth (steadier, 0.1–0.2 s later).
- **Framing**: 4:3, 16:9, **9:16 for Reels/TikTok**, 1:1, plus zoom.
- **Color**: brightness, contrast, saturation and any **.cube LUT** with an amount slider.
- **Your logo** (PNG) in any corner.
- **Live streaming** to YouTube, Twitch, Facebook or any RTMP server, with microphone and music.
  The stream key is kept only in the Mac's Keychain or in Windows Credential Manager, never in a file.
- **OBS**: Syphon on Mac (*Syphon Client* source), Spout on Windows
  (free [Spout2 plugin](https://github.com/Off-World-Live/obs-spout2-plugin/releases), then a *Spout2 Capture* source).
- **HDMI / second screen** in clean full screen.
- Keys: **F** full screen, **D** panel, **U** raw video / output.

<br clear="right">

## Video quality

- **Stock DJI Goggles 3**: the DJI "Share Liveview" stream, about **10 Mbit/s**. Works as it is,
  nothing to install on the goggles. Choose **DJI liveview** as video source.
- **IM-TAP** (coming soon, a separate goggles modification, not part of IM-LINK): the drone's native video,
  **H.264 or H.265** depending on the O4 video mode (4K 60 → H.264, 1080p 100 → H.265), 1440×1080,
  up to **100 fps** and over **60 Mbit/s**, no OSD, **over the USB-C cable only**. IM-LINK recognizes the codec by itself.
  IM-LINK only reads that stream, and can record the **original file bit-exact**, without re-encoding.
  IM-TAP video is fisheye: **Correct the lens** in the panel straightens it. The DJI liveview is already
  straight, so leave that off with stock goggles.

> **IM-TAP disclaimer.** IM-TAP is not released yet. It is a root modification of the goggles:
> using it is at your own risk. It may void your warranty and could damage the device.
> IMFPV accepts no responsibility for any damage or loss.
> IM-LINK itself works with stock goggles and never changes anything on them.

> Always fly with the goggles: the computer picture is for watching, recording and streaming.

## Tested with

DJI Goggles 3, firmware 01.00.14.00 and 01.00.16.00, with O4 air units, on a Mac with Apple Silicon
and a Windows 11 PC. Other goggles have not been tested.
DJI firmware updates can change how the goggles share video.

## Build from source

- **Mac**: needs only the Xcode command line tools (`xcode-select --install`).
  Put `ffmpeg-8.1.1.tar.xz` (from <https://ffmpeg.org/releases/> or this project's release assets)
  into `mac/terzi/ffmpeg-src/`, then run `mac/app/costruisci.sh --dmg`.
  It builds a reduced FFmpeg (H.264/HEVC decoders only, LGPL), the app and the `.dmg`.
- **Windows**: cross-compiled on a Mac with llvm-mingw. Steps in [win/README.md](win/README.md#build-from-source).

## Privacy

No account, no ads, no tracking. The app talks only to the goggles and, while live, to the
streaming service you chose.

## Support

IM-LINK is free. I build it in my spare time, between flights and test benches.
If it helps your flying, you can [buy me a coffee ☕](https://buymeacoffee.com/imfpv): it helps me keep it going and add new features.

## License and credits

IM-LINK code: [MIT](LICENSE). Third-party software and references, with their licenses:
[NOTICE](NOTICE) (Mac: [mac/NOTICE](mac/NOTICE), Windows: [win/NOTICE](win/NOTICE)).

- [FFmpeg](https://ffmpeg.org) (LGPL 2.1+) for H.264/H.265 decoding, as separate, replaceable libraries.
  Source: `ffmpeg-8.1.1.tar.xz` in the [Mac 0.13](../../releases/tag/mac-v0.13) and [Win 0.9](../../releases/tag/win-v0.9) releases.
- [Syphon Framework](https://github.com/Syphon/Syphon-Framework) (BSD) for OBS output on Mac.
- [DJI Goggles Bridge](https://github.com/Evols/dji-goggles-bridge) by Baptiste Hutteau and contributors
  (CC BY 4.0), reference for the USB-C cable input.
- [dji_protocol](https://github.com/samuelsadok/dji_protocol) by Samuel Sadok, reference for the Wi-Fi input.

DJI and DJI Goggles are trademarks of SZ DJI Technology Co., Ltd.
IM-LINK is an independent project, not made, endorsed or affiliated with DJI.

IM-LINK is provided "as is", without warranty of any kind (see [LICENSE](LICENSE)).
Use it only for watching, recording and streaming: always fly with the goggles.
