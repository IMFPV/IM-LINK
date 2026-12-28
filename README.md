<p align="center">
  <img src="docs/img/icon.png" width="120" alt="IM-LINK icon">
</p>

<h1 align="center">IM-LINK</h1>

<p align="center">
  <b>Live video from your DJI Goggles 3 on your computer.</b><br>
  Wi-Fi or USB-C · record · replay · slow-mo · QR to phones · OBS · live streaming · HDMI
</p>

<p align="center">
  <a href="../../releases"><img src="https://img.shields.io/github/v/release/IMFPV/IM-LINK?filter=mac-v*&style=for-the-badge&logo=apple&logoColor=white&label=Download%20for%20Mac&labelColor=111111&color=fed401" alt="Download for Mac"></a>
  <a href="../../releases"><img src="https://img.shields.io/github/v/release/IMFPV/IM-LINK?filter=win-v*&style=for-the-badge&logo=windows&logoColor=white&label=Download%20for%20Windows&labelColor=111111&color=fed401" alt="Download for Windows"></a>
  <a href="https://molex6.gumroad.com/l/galqlz"><img src="https://img.shields.io/badge/IM--LINK%20Pro-all%20new%20features-ff8c00?style=for-the-badge&labelColor=111111" alt="IM-LINK Pro"></a>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/macOS-14%2B%20·%20Apple%20Silicon-111111?logo=apple&logoColor=white" alt="macOS 14+, Apple Silicon">
  <img src="https://img.shields.io/badge/Windows-10%20·%2011%20(64--bit)-111111?logo=windows&logoColor=white" alt="Windows 10/11 64-bit">
  <img src="https://img.shields.io/badge/price-free-fed401?labelColor=111111" alt="Free">
  <a href="https://buymeacoffee.com/imfpv"><img src="https://img.shields.io/badge/Buy%20me%20a%20coffee-%E2%98%95-fed401?logo=buymeacoffee&logoColor=white&labelColor=111111" alt="Buy me a coffee"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-fed401?labelColor=111111" alt="MIT license"></a>
  <a href="https://www.instagram.com/_ivanmole_/"><img src="https://img.shields.io/badge/by-IMFPV-fed401?logo=instagram&logoColor=white&labelColor=111111" alt="by IMFPV"></a>
</p>

> **IM-LINK is free and open source.** I build it on my own (IMFPV): it takes a lot of my time, plus the
> gear and subscriptions that make it possible. If IM-LINK is useful to you and you'd like it to keep growing,
> you can [buy me a coffee ☕](https://buymeacoffee.com/imfpv). Thank you!

> ⭐ **PRO VERSION — all the new features.** The drone's **native video on Goggles 3, N3 and Integra** plus the creator tools (Reel, trick markers, pilot PIP, frame-by-frame), one app, no OBS, no scripts. → **[Get IM-LINK Pro ↗](https://molex6.gumroad.com/l/galqlz)**

<!-- cover rimossa: la vecchia promette IM-TAP/nativo/60 Mbit (sono Pro, non Lite). Da rifare per la Lite. -->


## Download

| | Version | Download | Needs |
|---|---|---|---|
| 🍎 **IM-LINK Mac** | ![](https://img.shields.io/github/v/release/IMFPV/IM-LINK?filter=mac-v*&label=&color=fed401) | [**Download ↗**](../../releases) | macOS 14+, Apple Silicon (M1 or later) |
| 🪟 **IM-LINK Win** | ![](https://img.shields.io/github/v/release/IMFPV/IM-LINK?filter=win-v*&label=&color=fed401) | [**Download ↗**](../../releases) | Windows 10/11, 64-bit |
| 🐧 IM-LINK Linux | — | coming soon | Linux |

All versions: [Releases](../../releases).

> ⭐ **Want the drone's native feed on Goggles 3 · N3 · Integra, plus the creator tools?** That's **[IM-LINK Pro ↗](https://molex6.gumroad.com/l/galqlz)** — Mac + Windows. The downloads above are the free Lite app.

> **New in 0.14** — a fresh look and sharing to phones:
> a **redesigned side panel**, **share the live video to phones with a QR code**, and the
> **Control Room** view with a replay strip (10/20/30/60 s, save clip). In 0.14.1, Replay is an on-air rewind. See [all changes](../../releases/tag/mac-v0.14.1).
>
> If something doesn't work on your setup, or you have ideas and requests, please open an
> [Issue](../../issues) or write to [@\_ivanmole\_](https://www.instagram.com/_ivanmole_/) on Instagram.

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

Turn on the Goggles 3 and the drone, close DJI Fly on your phone, then pick one:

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

- **Video source**: **Auto (USB)** for stock Goggles 3 on the cable, or **DJI liveview** for Wi-Fi.
- **R** records, **S** saves the last seconds as a replay (**10, 20, 30 or 60 s**).
  Files go to *Movies › IM-LINK Mac* on Mac, *Videos › IM-LINK Win* on Windows.
- **M** slow-mo: the last seconds again in slow motion, in the window, OBS and the live stream.
- **Control Room** (key **W**): raw and output side by side, a replay strip with flags, big buttons,
  and *Save clip* to export just the part you marked.
- **Phones**: tick *Share video to phones* and a **QR code** appears — scan it with a phone on the
  same Wi-Fi and it watches the live video in the browser.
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

- **DJI Goggles 3**: the DJI "Share Liveview" stream, about **10 Mbit/s**, over Wi-Fi or the USB-C cable.
  Works as it is, nothing to install on the goggles. Choose **Auto (USB)** on the cable or **DJI liveview** on Wi-Fi.

> Always fly with the goggles: the computer picture is for watching, recording and streaming.
> IM-LINK works with stock goggles and never changes anything on them.

## IM-LINK Pro

The free Lite app streams stock Goggles 3. **IM-LINK Pro** is the complete, all-in-one app for pilots and creators — the full setup in one place, no OBS, no scripts, no fiddling:

- 🎬 **Creator tools** — Reel button, trick markers, pilot PIP, instant replay, frame-by-frame step.
- 📱 **Share & direct** — QR to phones and tablets, Control Room (Regia) view, clean HDMI out, low latency, many viewers at once.
- 🎥 **Native video, built in** — reads the free, open [IM-TAP](https://github.com/IMFPV/IM-TAP) mod automatically for the drone's native stream on **Goggles 3, N3 and Integra** — cleaner than the stock liveview, up to 100 fps and 60+ Mbit/s.
- ♻️ **Auto-update** and support.

One app that just works: open it, pick your source, go. Mac + Windows, yours to keep — the core stays free and open. → **[Get IM-LINK Pro ↗](https://molex6.gumroad.com/l/galqlz)**

> The native pipeline needs the free **[IM-TAP](https://github.com/IMFPV/IM-TAP)** mod installed on your goggles first — download and step-by-step guides (Mac + Windows): **[IM-TAP latest release ↗](https://github.com/IMFPV/IM-TAP/releases/latest)**. Pro reads it automatically; the creator tools and auto-update work without it.

## Troubleshooting

Quick fixes below; full list in the **[FAQ & Troubleshooting](docs/FAQ.md)** (English + Italiano).

**The app won't open.**
- *Mac*: macOS blocks unsigned apps, sometimes saying it is *"damaged"*. Run the `xattr` line in [Install](#install) once. If it still won't open, right-click the app › **Open**, or allow it in **System Settings › Privacy & Security › Open anyway**.
- *Windows*: on *"Windows protected your PC"* click **More info › Run anyway**. Keep the extracted folder together — there is no installer.

**No video / goggles not detected.**
- Turn the goggles and the drone on, and **close DJI Fly** on your phone.
- Use a **USB-C *data* cable** (some cables are charge-only), and turn on **Settings › About › OTG Wired Connection to Computer**.
- Pick the right **source**: *Auto (USB)* over the cable, or *DJI liveview* for Wi-Fi.
- *Mac*: if asked for **local network** access, click **Allow**.

**Share to phones (QR) doesn't work.** The phone must be on the **same Wi-Fi** as the computer. On Windows, allow IM-LINK through the **firewall** the first time (choose *Allow*).

**Still stuck?** Open an [Issue](../../issues) or write to [@\_ivanmole\_](https://www.instagram.com/_ivanmole_/).

## Tested with

DJI **Goggles 3** (firmware 01.00.14.00 and 01.00.16.00) with O3/O4 air units,
on a Mac with Apple Silicon and a Windows 11 PC. Other goggles have not been tested.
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

IM-LINK is free. I build it in my spare time, between flights and test benches, and I buy the goggles
I add support for.
If it helps your flying, you can [buy me a coffee ☕](https://buymeacoffee.com/imfpv): it helps me keep it going and add new features.

## License and credits

IM-LINK code: [MIT](LICENSE). Third-party software and references, with their licenses:
[NOTICE](NOTICE) (Mac: [mac/NOTICE](mac/NOTICE), Windows: [win/NOTICE](win/NOTICE)).

- [FFmpeg](https://ffmpeg.org) (LGPL 2.1+) for H.264/H.265 decoding, as separate, replaceable libraries.
  Source: `ffmpeg-8.1.1.tar.xz`, attached to each [release](../../releases).
- [Syphon Framework](https://github.com/Syphon/Syphon-Framework) (BSD) for OBS output on Mac.
- [DJI Goggles Bridge](https://github.com/Evols/dji-goggles-bridge) by Baptiste Hutteau and contributors
  (CC BY 4.0), reference for the USB-C cable input.
- [dji_protocol](https://github.com/samuelsadok/dji_protocol) by Samuel Sadok, reference for the Wi-Fi input.

DJI and DJI Goggles are trademarks of SZ DJI Technology Co., Ltd.
IM-LINK is an independent project, not made, endorsed or affiliated with DJI.

IM-LINK is provided "as is", without warranty of any kind (see [LICENSE](LICENSE)).
Use it only for watching, recording and streaming: always fly with the goggles.
