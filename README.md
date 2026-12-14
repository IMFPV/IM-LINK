![IM-LINK](docs/cover.png)

# IM-LINK

**Live video from DJI Goggles 3 on your computer.** Over the goggles' Wi-Fi or a USB-C cable.
Watch, record, replay, stream and send it to OBS or a TV, all from one app.

Free · open source (MIT) · by **IMFPV** · Instagram @imfpv

---

## Download

| | Version | Download | Needs |
|---|---|---|---|
| **IM-LINK Mac** | 0.12 | [**IM-LINK-Mac-0.12.dmg**](../../releases/download/mac-v0.12/IM-LINK-Mac-0.12.dmg) | macOS 14+, Apple Silicon (M1 or later) |
| IM-LINK Win | — | coming soon | Windows |
| IM-LINK Linux | — | coming soon | Linux |

All versions: [Releases](../../releases).

---

# IM-LINK Mac

## Install on Mac (read this, it takes 1 minute)

1. Open the `.dmg` and drag **IM-LINK Mac** onto **Applications**.
2. IM-LINK Mac is not notarized by Apple (that needs a paid Apple developer account),
   so the first time macOS blocks it, sometimes saying the app **"is damaged"**. It is not.
   Open **Terminal** (Applications › Utilities › Terminal), paste this line and press **Return**:

   ```bash
   xattr -dr com.apple.quarantine "/Applications/IM-LINK Mac.app"
   ```

   Then open IM-LINK Mac again. You only do this once (and again after installing a new version).
3. If macOS asks for access to the **local network**, click **Allow**.

> **Italiano:** trascina l'app in Applicazioni, poi apri il Terminale, incolla
> `xattr -dr com.apple.quarantine "/Applications/IM-LINK Mac.app"` e premi Invio.
> Serve una volta sola, anche se il Mac dice che l'app è danneggiata.

The full manual (English + Italian) is in the `.dmg` and in [docs/manuale](docs/manuale/IM-LINK-Mac-Manuale.pdf).

## Connect the goggles

Turn on the goggles and the drone, close DJI Fly on your phone, then pick one:

| | Wi-Fi | USB-C cable |
|---|---|---|
| On the goggles | **Share Liveview to Mobile Device via Wi-Fi** | Same, plus **Settings › About › OTG Wired Connection to Computer** |
| On the Mac | Join the **DJI-GOGGLES3-…** Wi-Fi with the goggles' password | Plug in the cable (Apple's charging cable works) |
| Internet on the Mac | No, while on the goggles' network | Yes, Wi-Fi stays free |

Open IM-LINK Mac: the video starts by itself.

## Features

- **R** records, **S** saves the last 30 seconds (replay). Files go to *Movies › IM-LINK Mac*.
- **Stabilization**: Instant (no added delay) or Smooth.
- **Fisheye fix** and framing: 4:3, 16:9, **9:16 for Reels/TikTok**, 1:1.
- **Color**: brightness, contrast, saturation and any **.cube LUT** with an amount slider.
- **Your logo** (PNG) in any corner.
- **Live streaming** to YouTube, Twitch or any RTMP server, with microphone and music.
  The stream key is kept only in the Mac's Keychain.
- **OBS** through Syphon (add a *Syphon Client* source).
- **HDMI / second screen** in clean full screen.
- About **6 ms** from the network to the screen on the Mac.

## Video quality

- **Stock DJI Goggles 3**: the DJI "Share Liveview" stream, about **10 Mbit/s**. Works as it is,
  nothing to install on the goggles. Choose **DJI liveview** as video source.
- **IM-TAP** (a separate goggles modification, not part of IM-LINK): the drone's native H.264,
  1440×1080 at 50/60 fps, up to **60 Mbit/s**, no OSD, **over the USB-C cable only**.
  IM-LINK only reads that stream, and can record the **original file bit-exact**, without re-encoding.

IM-LINK Mac itself never changes anything on the goggles or the drone.

> Always fly with the goggles: the Mac picture is for watching, recording and streaming.

## Tested with

DJI Goggles 3, firmware 01.00.16.00. Other goggles have not been tested.
DJI firmware updates can change how the goggles share video.

## Build from source

Needs only the Xcode command line tools (`xcode-select --install`).

1. Download `ffmpeg-8.1.1.tar.xz` from <https://ffmpeg.org/releases/> (or from this project's release assets)
   into `mac/terzi/ffmpeg-src/`.
2. Run:

   ```bash
   mac/app/costruisci.sh --dmg
   ```

The script builds a reduced FFmpeg (H.264/HEVC decoders only, LGPL), the app in `mac/IM-LINK Mac.app`
and the `.dmg`.

## Privacy

No account, no ads, no tracking. The app talks only to the goggles and, while live, to the
streaming service you chose.

## License and credits

IM-LINK Mac code: [MIT](LICENSE). Third-party software and references, with their licenses: [NOTICE](NOTICE).

- [FFmpeg](https://ffmpeg.org) (LGPL 2.1+) for H.264/H.265 decoding, as separate, replaceable libraries.
- [Syphon Framework](https://github.com/Syphon/Syphon-Framework) (BSD) for OBS output.
- [DJI Goggles Bridge](https://github.com/Evols/dji-goggles-bridge) by Baptiste Hutteau and contributors
  (CC BY 4.0), reference for the USB-C cable input.
- [dji_protocol](https://github.com/samuelsadok/dji_protocol) by Samuel Sadok, reference for the Wi-Fi input.

DJI and DJI Goggles are trademarks of SZ DJI Technology Co., Ltd.
IM-LINK is an independent project, not made, endorsed or affiliated with DJI.
