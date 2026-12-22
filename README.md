<p align="center"><img src="assets/vara.png" width="96" alt="Vara Phone Remote"></p>

# 🪄 Vara — Phone Remote
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)

Use your phone as a remote for your PC, from the sofa or across the room. 🛋️  
Open Vara, scan its QR code with your phone and a page opens in its browser. **Point the phone at the screen** and the pointer follows, like a game console's motion remote. Or use it as a **touchpad and keyboard**, with media keys and the arrows, without getting up.

**Nothing to install on the phone**, no accounts, no cloud: the phone talks straight to the PC on your home network.

<p align="center"><img src="assets/screenshots/screenshot-1.png" width="330" alt="Vara on the PC"></p>

---

## 🚀 Features

- 🎯 **Pointer mode**: aim the top of the phone at the screen and the pointer goes where you point, like a game console's motion remote
  - Big **A** button to click (hold it to drag), **B** for right click, a strip to scroll with your thumb
  - Point past an edge and back, and the pointer stays lined up with the phone. **Center** lines them up again if needed
  - A five-point **calibration** the first time: point at the middle and at each edge of the screen. Vara learns how your phone's gyroscope reports its axes (phones and browsers don't agree) and how far you like to turn to reach each edge
  - Reach, inverted axes, and "move only while touching A" in the pointer settings
- 🔴 **Presentations**: a red **laser** dot or a **spotlight** that dims the rest of the screen, moved by the phone, plus ◀ ▶ for slides. The mouse cursor stays where it was
- 🖐️ **Touchpad mode**: one finger moves, tap to click, tap then hold to drag, two fingers to scroll or tap for right click, with Esc, Alt+Tab, Start and Enter at hand
- ⌨️ **Keyboard**: type on the phone and the text appears on the PC as you write, in any language and with emoji. Backspace, Enter, the arrows, Tab, F5, full screen, show desktop and close window
- 🎵 **Media and volume**: play/pause, previous, next, volume up and down, mute
- 💤 **This PC**: lock, turn the screen off, sleep, restart or shut down (with a confirmation on the phone, and a switch on the PC to turn it off)
- 🔒 **Private by design**
  - A **new phone must be allowed on the PC** the first time it connects; Vara remembers it after that
  - Every connection needs the secret key in the QR code. **New link** changes it at once
  - Encrypted (HTTPS) with a certificate Vara makes for itself on your PC
  - Only devices on your private network (home Wi-Fi) can connect, and only Vara's own page can send commands
- 🏠 **A link that lasts**: it uses the PC's name (`vara-<your-pc>.local`) instead of its IP, so a page saved to your home screen keeps working when the router gives the PC another address
- 📱 **The page stays awake** while you use it, and the phone vibrates lightly on every button (Android)
- 🌙 Clean Windows 11 look that follows your light or dark theme; the phone page follows the phone's theme too
- 🪶 Tiny: a ~0.9 MB program, a ~2.5 MB installer, no .NET or Visual C++ runtime needed

---

## 📦 Install

Download `VaraSetup.exe` from [Releases](https://github.com/VitomDev/Vara-Phone-Remote/releases/latest) and run it.

> 🧰 **Recommended:** install it with [Vitool Box](https://github.com/VitomDev/Vitool-Box), which keeps all VitomDev apps in one place and installs or removes them with a switch.

- Per-user install, no admin rights needed. Vara starts with Windows (you can turn it off in Settings), so the phone can connect whenever the PC is on
- 🛡️ The first time Vara starts, **Windows Firewall** asks whether it may use the network: allow it on **Private networks** (home Wi-Fi). If your Wi-Fi is set as a *Public* network in Windows, switch it to *Private* or the phone can't connect

Uninstalling (Settings → Apps) removes Vara, its settings and its certificate.

---

## 🖱️ Usage

| Action | How |
| --- | --- |
| Connect the phone | Scan the QR code with the camera (same Wi-Fi as the PC) |
| The "connection isn't private" warning | Only the first time: tap **Advanced** → **Proceed** (Chrome) or **Show Details** → **visit this website** (Safari) |
| Allow the phone | Choose **Allow** on the PC when Vara asks. Once per phone |
| Point at the screen | **Pointer** tab → **Start pointer** (iPhone asks for motion access: allow it) |
| Calibrate the pointer | The first time: point at the middle, top, bottom, left and right of the screen, tapping **Next** at each. Again from **Pointer settings** → **Calibrate again** |
| Click / drag / right click | **A** / hold **A** / **B** |
| Pointer out of line with the phone | Point at the middle of the screen and tap **Center** |
| Laser or spotlight | **Laser** or **Spot** at the top of the Pointer tab; **Cursor** turns it off |
| Use it as a touchpad | **Touchpad** tab |
| Type, media keys, power | **Keys** tab |
| Keep it one tap away | Add the page to the phone's home screen |
| Invalidate the old QR code | **New link** |
| Forget the allowed phones | **Settings** → **Forget phones** |

💡 Hold the phone in portrait with the top edge towards the screen. The gyroscope measures turning, not direction, so after a long while the pointer can slowly drift out of line: aim at the middle and press **Center**.

⚠️ Windows doesn't let any app control programs running as administrator, UAC prompts or the lock screen, so Vara can't either.

---

## ⚡ Performance

Measured on the development PC (Windows 11), idle with the server running:

| | |
| --- | --- |
| Idle CPU (60 s) | ~16 ms |
| Idle memory | 16 MB working set, 2.7 MB private |
| Network | a few KB/s while a phone is pointing |
| `Vara.exe` / installer | 0.9 MB / 2.5 MB |

---

## 🔧 Build

Requirements: Visual Studio 2022 or newer with the C++ x64 tools and Inno Setup 6 (`winget install JRSoftware.InnoSetup`).

```powershell
.\build.ps1
```

It downloads the pinned build dependencies into `.deps/` (Windows SDK, CMake, Ninja and ZXing-C++, all verified by hash), builds everything, runs the tests and writes the installer to `dist/VaraSetup.exe`.

`.\build.ps1 -SkipTests` and `.\build.ps1 -SkipInstaller` skip those steps.

---

## 📚 Dependencies

- [ZXing-C++](https://github.com/zxing-cpp/zxing-cpp) — creating the QR code
- Windows Sockets and Schannel — the small built-in HTTPS and WebSocket server, no HTTP or TLS library
- Windows CNG — Vara's own certificate, its key kept in your user's key store
- `SendInput` — the mouse and keyboard input

See [third-party notices](THIRD-PARTY-NOTICES.md) for licenses.

---

## 🪟 Compatibility

Windows 10 (version 1809 or newer) and Windows 11, 64-bit.  
Phones: Safari on iPhone (iOS 15 or newer) and Chrome on Android. Pointer mode needs a phone with a gyroscope; the touchpad and keys work on any phone, tablet or laptop browser on the same network.

---

## 🧪 Project Status

🚧 In development.  
The first version works; more features are on the way.

---

## 📄 License

[MIT](LICENSE) © VitomDev

The names and logos are not covered by the license: see [TRADEMARKS.md](TRADEMARKS.md). 💸 Vara is free: if you paid for it, you were scammed. Get it only from GitHub or Vitool Box.

---

## 📲 Contact

Feel free to reach out or follow me:

- 🐙 GitHub: [@VitomDev](https://github.com/VitomDev)
- 🐦 Twitter/X: [@VitomDev](https://twitter.com/VitomDev)
- 🎮 Twitch: [@VitomDev](https://www.twitch.tv/VitomDev)
- 💼 LinkedIn: [VitomDev](https://www.linkedin.com/in/víctor-escós-batalla/)
