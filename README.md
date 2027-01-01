<div align="center">

  <img src="docs/images/navrh01-hero-showcase.png" alt="ESP32-DIV V2 / V2.1 — NÁVRH 01 33-Language & V2.1 Diagnostic Suite" width="100%" />

  <br />
  <br />

  <h1>ESP32-DIV V2 &amp; MK SIGNAL V2.1 — Enhanced 33-Language Edition</h1>
  <p><strong>Unified NÁVRH 01 Dark &amp; Light UI • 33 Languages (19,074 Strings, SIL OFL Noto 2-bpp Glyphs) • 35 USB/BLE HID Keyboard Layouts • 6 New Diagnostic &amp; Productivity Packs • 100% Original Functions Preserved</strong></p>

  <p>
    <img src="https://img.shields.io/badge/MCU-ESP32--S3%20(16%20MB)-3CE8B5?logo=espressif&logoColor=white" alt="ESP32-S3 16 MB" />
    <img src="https://img.shields.io/badge/Boards-DIV%20V2%20%26%20MK%20SIGNAL%20V2.1-38BDF8" alt="DIV V2 & V2.1" />
    <img src="https://img.shields.io/badge/Languages-33%20(19%2C074%20Strings)-A78BFA" alt="33 Languages" />
    <img src="https://img.shields.io/badge/HID%20Layouts-35%20(USB%20%2B%20BLE)-FBBF24" alt="35 HID Layouts" />
    <img src="https://img.shields.io/badge/UI-N%C3%81VRH%2001%20Dark%20%26%20Light-0F7B60" alt="NÁVRH 01 UI" />
    <img src="https://img.shields.io/badge/License-MIT%20%2B%20SIL%20OFL%201.1-orange" alt="MIT License" />
  </p>

</div>

---

## 📖 Overview

This release builds directly upon [**K-Spade/ESP32-DIV**](https://github.com/K-Spade/ESP32-DIV) (`MK SIGNAL DIV V2.1 v1.90`) and the original [**cifertech/ESP32-DIV**](https://github.com/cifertech/ESP32-DIV) (`MIT` License).

Every single one of the **86 original device menus, tools, and 10 built-in games** is **100% preserved**, while expanding the firmware into a globally localized, corruption-hardened **V2 / V2.1** suite tested on physical **ESP32-DIV V2 (`ESP32-S3 16 MB`)** hardware and verified by **10 native C++17 test suites** + reproducible **PlatformIO** builds.

> [!WARNING]
> **Educational & Authorized Research Use Only:** This project is intended strictly for educational use, signal diagnostics, and security research on devices and networks you own or have explicit written permission to test.

---

## ✨ What's New at a Glance (`2.1.0-navrh01-33langs`)

| Area | Original `1.7.2` | `MK SIGNAL v1.90` | 🆕 **`2.1.0-navrh01-33langs` (This Build)** |
|---|---|---|---|
| **UI Languages** | English only (`1`) | `8` languages | **33 languages** (`578 keys × 33 = 19,074` strings) + paged modal picker |
| **Font Rendering** | Built-in bitmap | Subset bitmap | **2-bpp anti-aliased `GlyphAtlas`** (`2,451 × 2` glyphs @ `12px` & `16px`) from open-source **Google Noto Sans (`SIL OFL 1.1`)**, incl. **RTL Arabic**, Devanagari, Cyrillic, Greek, Thai & CJK |
| **Visual Design** | Classic Dark/Orange | Cyber-Mecha Dark/Light | **NÁVRH 01 (*Midnight Mint & Slate*)** across all **148 screen states** in both **Dark** (`#090E16` / `#3CE8B5`) and outdoor **Light** (`#EEF3F7` / `#0F7B60`) themes |
| **Rubber Ducky HID** | Basic BLE | `9` BLE layouts | **35 national layouts**, **Wired `USB-HID` + `BLE-HID`** toggle, dead-key accents, and **Touch `3×3 Macro Pad`** |
| **2.4 GHz & Sub-GHz** | Scanner / Jammer / Replay | + Supervisor & Jamming Detector | + **`2.4 GHz RF Waterfall`** (128-ch spectrogram + Peak Hold + Wi-Fi Ch 1/6/11 overlay) & **`Sub-GHz Pulse Analyzer`** (OOK oscilloscope + PT2262/EV1527/Came/Nice decoder) |
| **Infrared (IR)** | Record / Saved / Universal | AC raw timing fix | + **`4-Room × 12-Button IR Learning Remote`** (Flipper-style `.ir` files, full **52–64-bit AC hex codes** without truncation) |
| **RFID / NFC (`PN532`)** | Basic UID / Clone / Dump | V2.1 PN532 bus handoff | + **`NDEF & QR Studio`** (URL, Text, Wi-Fi, vCard + on-screen QR ISO/IEC 18004 + **Flipper Zero `.nfc` v4** NTAG213/215/216 full-page export) with `powerDown(0x20)` guard |
| **GPS / GNSS** | Wardriver / Satellites | V2.1 UART GNSS | + **`GPX 1.1 Track Logger`** (in-place XML closure even on 100%-full SD cards) & **`360° Waypoint Compass`** (fresh-fix guard `<= 5 s`) |
| **SD & Power Tools** | Basic SD Browser | Battery icon | + **`Web / USB-MSC SD Drive`** (PIN-protected Wi-Fi browser manager with QR + wired USB Mass Storage), **`Power & Screen`** (auto-dim + **24-bit `.BMP` screenshots**), & **`Favorites`** (8 CRC16 quick-launch slots) |
| **Storage Safety** | Raw `File::print` | NVS + SD JSON | **Atomic `.tmp` → `.bak` → target SD writes (`SdAtomicWrite.h`)** with exact on-disk size/hash verification, orphan `.bak` recovery, and reduced stack depth (`~912 B`) |

<br />

<div align="center">
  <img src="docs/images/navrh01-v21-features-grid.png" alt="V2.1 Diagnostic & Productivity Packs" width="100%" />
</div>

---

## 🌍 All 33 Supported UI Languages

Accessible via **Settings → Language** (paged 2-column modal picker; persisted atomically in internal NVS and mirrored to `/config/settings.json`):

| # | Language | Native Label | Script / Shaping | # | Language | Native Label | Script / Shaping |
|---:|---|---|---|---:|---|---|---|
| 1 | English | `English` | Latin | 18 | Indonesian | `Bahasa Indonesia` | Latin |
| 2 | Chinese (Simplified) | `简体中文` | CJK | 19 | Malay | `Bahasa Melayu` | Latin |
| 3 | Spanish | `Español` | Latin | 20 | Swedish | `Svenska` | Latin |
| 4 | Russian | `Русский` | Cyrillic | 21 | Danish | `Dansk` | Latin |
| 5 | Portuguese | `Português` | Latin | 22 | Norwegian | `Norsk` | Latin |
| 6 | Japanese | `日本語` | Kana + Kanji | 23 | Finnish | `Suomi` | Latin |
| 7 | Thai | `ไทย` | Thai + Combining | 24 | Hungarian | `Magyar` | Latin |
| 8 | Korean | `한국어` | Hangul | 25 | Romanian | `Română` | Latin |
| 9 | **Czech** | `Čeština` | Latin Extended | 26 | Ukrainian | `Українська` | Cyrillic (`Ґ/ґ`) |
| 10 | **Slovak** | `Slovenčina` | Latin Extended | 27 | Bulgarian | `Български` | Cyrillic |
| 11 | **Polish** | `Polski` | Latin Extended | 28 | Croatian | `Hrvatski` | Latin Extended |
| 12 | **German** | `Deutsch` | Latin (`ß/ẞ`) | 29 | Serbian | `Srpski` | Latin Extended |
| 13 | **French** | `Français` | Latin Extended | 30 | Greek | `Ελληνικά` | Greek |
| 14 | **Italian** | `Italiano` | Latin | 31 | **Arabic** | `العربية` | **RTL Contextual + Lam-Alef** |
| 15 | **Dutch** | `Nederlands` | Latin | 32 | **Hindi** | `हिन्दी` | **Devanagari Matra Reordering** |
| 16 | **Turkish** | `Türkçe` | Latin (`Ğ/İ/Ş`) | 33 | Chinese (Traditional) | `繁體中文` | CJK Traditional |
| 17 | **Vietnamese** | `Tiếng Việt` | Latin + Stacked Tones | | | | |

All `2,451 × 2` (`12px` & `16px`) glyphs in [`ESP32-DIV/UnicodeGlyphAssets.h`](ESP32-DIV/UnicodeGlyphAssets.h) are generated deterministically from **Google Noto Sans** under the **SIL Open Font License 1.1** ([`LICENSES/OFL-1.1-Noto-Fonts.txt`](LICENSES/OFL-1.1-Noto-Fonts.txt)).

---

## ⌨️ 35 National HID Keyboard Layouts (`USB-HID` + `BLE-HID` + `3×3 Macro Pad`)

In **Bluetooth → BLE Rubber Ducky**, switch seamlessly between wireless **`BLE-HID`** and wired **`USB-HID`** (native ESP32-S3 TinyUSB) or open the touch **`3×3 Macro Pad`**:

`US` • `UK` • `DE (QWERTZ)` • `FR (AZERTY)` • `ES` • `IT` • `PT-PT` • `PT-BR (ABNT2)` • `TR-Q` • `CZ (QWERTZ)` • `CZ (QWERTY)` • `SK (QWERTZ)` • `PL` • `HU` • `RO` • `HR/SI/BA` • `SR (Latin)` • `NL` • `BE (AZERTY)` • `CH-DE` • `CH-FR` • `SE/FI` • `NO` • `DK` • `CA-FR` • `LATAM` • `IE` • `IS` • `EE` • `LV` • `LT` • `Dvorak` • `Colemak` • `US-Intl` • `TR-F`

---

## ⚡ Quick Flash (Ready-to-Flash ESP32-S3 Binaries in `dist/`)

Pre-built, SHA-256-verified binaries compiled from this exact source tree are located in [`dist/`](dist/README.md):

| Binary File | Offset | Size | Purpose |
|---|---|---:|---|
| [`dist/ESP32-DIV-2.1.0-navrh01-33langs-DIV-V2.1-full.bin`](dist/ESP32-DIV-2.1.0-navrh01-33langs-DIV-V2.1-full.bin) | `0x0` | `2,741,728 B` | Full flash image (`bootloader` + `partitions` + `boot_app0` + `app`) for USB flashing via `esptool.py` or Web Flasher |
| [`dist/ESP32-DIV-2.1.0-navrh01-33langs-DIV-V2.1-ota.bin`](dist/ESP32-DIV-2.1.0-navrh01-33langs-DIV-V2.1-ota.bin) | `0x10000` | `2,676,192 B` | Application-only image for wireless **Wi-Fi → Update Firmware** OTA upgrades |

### Flash via `esptool.py` (Works on both **ESP32-DIV V2** & **MK SIGNAL DIV V2.1**)
```bash
# Optional — back up your current 16 MB flash first:
esptool.py --chip esp32s3 --port COM4 --baud 921600 read_flash 0x0 0x1000000 backup-16MB.bin

# Flash the complete 33-language V2 / V2.1 image:
esptool.py --chip esp32s3 --port COM4 --baud 921600 write_flash --flash_size detect 0x0 dist/ESP32-DIV-2.1.0-navrh01-33langs-DIV-V2.1-full.bin
```

> **Note on DIV V2 vs. DIV V2.1 boards:** Both boards share the same **ESP32-S3** mainboard (`ILI9341` TFT, `XPT2046` touch, `PCF8574` buttons, `IP5306`, `WS2812B`, microSD). At boot, `NrfSupervisor` automatically detects whether your RF shield fits **2× NRF24 + IR (`VS1838B`)** or **3× NRF24**, and missing V2.1 `PN532` NFC / `GPS` modules are handled gracefully without blocking any other feature.

---

## 🧰 Complete Feature Matrix (100% Preserved + New V2.1 Tools)

<details open>
<summary><strong>🆕 V2.1 Diagnostic &amp; Productivity Suite (New)</strong></summary>

- **Tools → Favorites:** Pin and instant-launch up to 8 tools from anywhere in the firmware (CRC16-validated persistence).
- **Tools → Power & Screen:** Real-time `IP5306` / voltage battery telemetry, configurable auto-dim timeout, and **24-bit `.BMP` screen capture** to SD (3-second timer or `LEFT + RIGHT` shortcut) with SPI RGB565 byte-order correction.
- **Tools → Web/USB SD Drive:**
  - **Wi-Fi Web SD Manager:** Temporary AP + 6-digit session PIN + scannable Wi-Fi/URL QR code on TFT; upload, download, delete, and inspect SD files from any phone/PC browser with atomic staging.
  - **USB Mass Storage (`USB-MSC`):** Mount the microSD card directly on a PC over USB-OTG with sub-sector bridge and safe host-eject guard.
- **2.4GHz → RF Waterfall:** Real-time 128-channel thermal spectrogram (`2400–2525 MHz`), Peak-Hold envelope, and Wi-Fi Ch 1 / 6 / 11 congestion bar.
- **Sub-GHz → Pulse Analyzer:** Live OOK/ASK digital pulse oscilloscope (`CC1101`) with `Te` base period measurement and automatic protocol matching (`PT2262`, `EV1527`, `Came`, `Nice`).
- **More → IR → Learning Remote:** 4-room × 12-button customizable touchscreen IR remote streamed atomically to `/ir_profiles/learned_room_*.ir` (supports full **64-bit AC codes**).
- **More → RFID/NFC → NDEF & QR Studio:** Read, compose, and write NDEF `URL`, `Text`, `Wi-Fi`, and `vCard` tags, render scannable QR codes on the TFT, and export full **Flipper Zero `.nfc` v4** (`NTAG213` / `NTAG215` / `NTAG216` / `Mifare Ultralight`) files.
- **More → GPS → GPX Track Logger & Waypoint Compass:** Standalone GPX 1.1 route recorder (pre-allocated FAT cluster reserve + in-place `"r+"` XML closure even when the SD card reaches `0 B` free) and a 360° vector bearing compass to up to 12 saved waypoints.

</details>

<details>
<summary><strong>📡 Wi-Fi, 🔵 Bluetooth, 📶 2.4 GHz, 📻 Sub-GHz, 📺 IR, 🧲 NFC, 🛰️ GPS &amp; 🎮 10 Games (All Original Tools Intact)</strong></summary>

- **Wi-Fi (12 tools):** Packet Monitor (+ PCAP), Beacon Spammer, WiFi Deauther, Probe Request Flood, Deauth Detector, WiFi Scanner, Captive Portal, Hidden SSID Revealer, WPS Scanner, ARP Scanner, Karma Attack, Web OTA Update Firmware.
- **Bluetooth (12 tools):** BLE Jammer, BLE Spoofer, BLE Spam All (10 payload families), Apple Juice, Sour Apple, AirTag Spoofer, AirTag Sniffer, FindMy Attacks, BLE Sniffer, BLE Scanner, **BLE/USB Rubber Ducky (35 layouts + 3×3 Macro Pad)**, Skimmer Detect.
- **2.4 GHz / NRF24 (7 tools + NRF Tuning):** 128-ch Scanner, **RF Waterfall**, Proto Kill, ESB Sniffer, ESB Replay, MouseJack Scan, MouseJack Inject, plus **Tools → NRF Tuning** (`2 radios` vs `ALL`).
- **Sub-GHz / CC1101 (6 tools):** Replay Attack, **Pulse Analyzer**, SubGHz Jammer, De Bruijn / Brute, Jamming Detector (receive-only RSSI & event monitor), Saved Profile (`.sub` rename/delete).
- **Infrared (4 tools):** Record (IR Replay incl. long-frame AC), Saved Profile, Circular Universal Controller, **4-Room Learning Remote**.
- **RFID / NFC (9 tools):** Card Reader, Card Clone, Erase, Dump, Decode Access, **NDEF & QR Studio**, Jam Reader, Tag Disrupt, Disrupt Emulate.
- **GPS / GNSS (4 tools):** Wardriver (WiGLE CSV), Satellite Skyplot Scanner, **GPX Track Logger**, **Waypoint Compass**.
- **Games (10 titles in More → Games):** Snake, Pong, Tetris, Breakout, Space Invaders, Missile Command, Connect Four, Blackjack, Five Card Draw, 8 Ball Pool (all adapted to `293 px` active playfield above the touch nav bar).
- **System & Security:** Salted SHA-256 **Boot PIN Device Lock**, 4-corner **Touch Calibrate**, **Serial Monitor**, **SD File Manager**, **Favorites**, **Power & Screen**, **Web/USB SD Drive**, and **Settings**.

</details>

---

## 🖥️ Interactive Offline HTML Simulator & Visual Design Catalog

Want to preview all **33 languages**, **Dark & Light NÁVRH 01 themes**, and **all V2.1 screens** directly in your browser without flashing hardware?
- **Interactive Simulator (100% offline, zero external CDN dependencies):** [`simulator/esp32_div_v2_simulator.html`](simulator/esp32_div_v2_simulator.html)
- **Visual Design Catalog (HTML + 13-page A4 PDF, screens `101–148`):** [`docs/esp32_div_design_02_catalog.html`](docs/esp32_div_design_02_catalog.html) & [`docs/ESP32-DIV-Design-02-Complete.pdf`](docs/ESP32-DIV-Design-02-Complete.pdf)
- **Detailed Release & Audit Notes (EN / CS):** [`CHANGELOG_REVIEW_V2_1.md`](CHANGELOG_REVIEW_V2_1.md)

---

## 🛠️ Reproducible Build & Automated C++17 Verification

### 1. Build ESP32-S3 Firmware (`-full.bin` + `-ota.bin` + LF `.sha256`)
Requires **PlatformIO Core 6.2+** (`espressif32@6.9.0`, `framework-arduinoespressif32@2.0.10`). On Windows, [`build-tools/build-full.ps1`](build-tools/build-full.ps1) automatically maps short temporary drive aliases so deep checkout paths never hit Windows command-line limits:

```powershell
powershell -ExecutionPolicy Bypass -File .\build-tools\build-full.ps1
```
- **ESP32-S3 Footprint:** **RAM `59.3%`** (`194,340 / 327,680 B`), **Flash `85.1%`** (`2,675,777 / 3,145,728 B`).

### 2. Run Static & 10-Suite Native C++17 Verification
```bash
# Static preprocessor, glyph coverage, binary string & SHA-256 verification:
python build-tools/audit_verify_all.py

# 10 native C++17 unit & fault-injection suites (including real SettingsStore.cpp,
# full-SD atomic rollback, multi-boot .bak recovery, in-place 229 KB GPX closure,
# 64-bit IR formatting, 32-bit NDEF bounds, Flipper .nfc v4, and 35 HID layouts):
g++ -std=c++17 -O2 -Wall -Wextra -DDIV_HOST_UNIT_TEST \
  -Ibuild-tools/host_mocks -Ilib/ArduinoJson/src -IESP32-DIV \
  build-tools/verify_cpp_modules.cpp \
  ESP32-DIV/SettingsStore.cpp \
  ESP32-DIV/Language.cpp \
  ESP32-DIV/UnicodeTextRenderer.cpp \
  ESP32-DIV/QrCodeMini.cpp \
  ESP32-DIV/NdefCodec.cpp \
  ESP32-DIV/RfAndGpsTools.cpp \
  ESP32-DIV/SystemEnhancements.cpp \
  -o verify_cpp_modules && ./verify_cpp_modules
```

---

## 📜 Credits & Licenses

- **Original Hardware & Firmware:** [CiferTech (`cifertech/ESP32-DIV`)](https://github.com/cifertech/ESP32-DIV) — MIT License.
- **MK SIGNAL DIV V2 / V2.1 Base (`v1.90`):** [K-Spade (`K-Spade/ESP32-DIV`)](https://github.com/K-Spade/ESP32-DIV) — MIT License ([`LICENSE`](LICENSE)).
- **Multilingual Glyph Fonts:** [Google Noto Fonts](https://notofonts.github.io/) — SIL Open Font License 1.1 ([`LICENSES/OFL-1.1-Noto-Fonts.txt`](LICENSES/OFL-1.1-Noto-Fonts.txt)).
