# MK SIGNAL DIV V2.1 (`2.1.0-navrh01-33langs`) — Release Notes & Complete Audit Verification (EN / CS)

This package contains the complete enhanced firmware source code and verified **ESP32-S3 (`16 MB Flash`)** binaries for **MK SIGNAL DIV V2.1 (`240 × 320 / RGB565`)**, preserving **100% of all original device menus and wireless/RF/NFC/IR/GPS/game functions** (`86/86` original entry points intact).

---

## Part I — English Summary (For GitHub Maintainers & Code Reviewers)

### 1. Verified Binaries & Memory Footprint (`dist/`)
Compiled cleanly with **PlatformIO Core 6.2.0** (`espressif32@6.9.0`, `toolchain-xtensa-esp32s3@8.4.0`, `framework-arduinoespressif32@2.0.10`, target `mk-signal-div-v2-1-stable`):
- `dist/ESP32-DIV-2.1.0-navrh01-33langs-DIV-V2.1-full.bin` (+ `.sha256`) — Full 16 MB flash image (`0x0`: bootloader + partitions + `boot_app0` + application).
- `dist/ESP32-DIV-2.1.0-navrh01-33langs-DIV-V2.1-ota.bin` (+ `.sha256`) — Standalone application image (`0x10000`) for Wi-Fi Web OTA updates.
- Legacy 8-language upstream reference images (`v1.81`, `v1.90`) are isolated in `dist/legacy-upstream-8langs/` with `dist/README.md`.
- **ESP32-S3 Memory Usage:** **RAM `59.3%`** (`194,340 / 327,680 B`), **Flash `85.1%`** (`2,675,777 / 3,145,728 B`).

### 2. Core Enhancements
1. **33 UI Languages & Open-Source 2-bpp `GlyphAtlas` (SIL OFL 1.1):**
   - `578 keys × 33 languages = 19,074` localized UTF-8 strings (`Language.h/.cpp`, `StrId.h`).
   - `2,451 × 2` (`12px` & `16px`) 2-bpp anti-aliased glyphs rasterized exclusively from **SIL Open Font License 1.1 (OFL-1.1) Google Noto Sans** fonts (`LICENSES/OFL-1.1-Noto-Fonts.txt`, `build-tools/fetch_ofl_fonts.py`, `build-tools/i18n_compile.py`, `UnicodeGlyphAssets.h`), including Arabic RTL shaping & Devanagari reordering (`UnicodeTextRenderer.cpp`).
   - `LocalizedTFT::RawTextScope` / `printRaw` prevents accidental translation of user keyboard input and SD filenames, with codepoint-safe UTF-8 clipping/ellipsizing (`LocalizedTFT.h`, `KeyboardUI.cpp`, `utils.cpp`).
2. **NÁVRH 01 Visual System (`001–148`, Dark & Light Themes):**
   - Unified *Midnight Mint & Slate* Dark (`#090E16` / `#121B28` / `#3CE8B5`) and contrast-adapted Light (`#EEF3F7` / `#F8FAFC` / `#0F7B60`) themes across all system screens, menus, IR circular controller, 3-card GNSS skyplot, all 10 games (`293 px` height above the `27 px` touch nav bar), and all V2.1 tools.
   - Offline-ready interactive simulator (`simulator/esp32_div_v2_simulator.html`) and catalog (`docs/esp32_div_design_02_catalog.html`, `docs/ESP32-DIV-Design-02-Complete.pdf`) with zero external CDN dependencies.
3. **35 National HID Keyboard Layouts + Wired `USB-HID` + `3×3 Macro Pad` (`DuckyLayouts.h`, `ducky.cpp`):**
   - All 9 original V1.90 layouts preserved, with 3 intentional fixes for real German/French keyboards: German `^` emits dead-key + space (`{KEY_GRAVE, 0, KEY_SPACE, 0}`) so literal `^` types cleanly, and French AZERTY adds missing `!` (`{KEY_SLASH, 0}`) and `|` (`{KEY_6, MOD_RALT}`).
4. **Six V2.1 Diagnostic & Productivity Packs + Hardened Storage/Hardware Contracts:**
   - **Atomic SD Persistence & `.bak` Recovery (`SdAtomicWrite.h`):** Because Arduino-ESP32 `FS::File::getWriteError()` does not report short writes when a FAT32 SD card fills up, every SD writer (`SettingsStore.cpp`, `gps.cpp`, `ir.cpp`, `rfid.cpp`, `subghz.cpp`, `SystemEnhancements.cpp`) checks exact byte counts on every write (`ir.cpp` streams directly via `SdAtomic::formatIrParsedEntry` with strict `>= 64 B` buffer verification so 52/56/64-bit AC hex codes such as `0xFEDCBA9876543210` never truncate), verifies the closed temporary file's on-disk byte size (and read-back FNV-1a raw-byte hash for `/config/settings.json`), and performs an atomic `.tmp` -> `.bak` -> target swap (`keepBackup = false`, removing stale `.bak` upon verified commit while recovering interrupted mid-swap `.bak` files via `recoverOrphanBackup()` on next load in `SettingsStore`, `gps.cpp`, and `ir.cpp`). Web SD uploads stage through hidden `.__div_upload.part` / `.__div_upload.bak` paths so user `*.bak` files are never touched. `SettingsStore.cpp` isolates `StaticJsonDocument<1024>` into dedicated `noinline` parse/serialize frames (reducing peak FatFS write stack depth by ~1.8 KB), distinguishes `SavedNvsOnlySdFailed` on a full/faulty SD card so Settings UI warns about SD while exiting cleanly with authoritative NVS intact, and immediately re-mirrors authoritative NVS (with fallback `sdHash` synchronization on full/read-only SD cards) whenever an older `settings.bak` is recovered so stale backups never downgrade NVS on the 1st, 2nd, or 3rd boot.
   - **PN532 Hardware Wakeup Contract (`rfid.cpp`, `ESP32-DIV.ino`):** Preserves upstream `powerDown(0x20)` (SPI NSS wakeup bit 5 per NXP PN532 manual §7.2.11) and wraps **all 9 NFC tools including `NDEF & QR Studio`** in `beginGuardedSession()` / `ensureTagReadBeforeExit()` (`rfidGuardExitNotice()`). `NdefStudio` dynamically reads up to `231` pages based on Capability Container `CC[2]` (full NTAG213 / NTAG215 / NTAG216), guards 32-bit `payloadLen` bounds against unsigned wraparound, backslash-escapes Wi-Fi QR special characters (`\ ; , " :`), and exports complete Flipper Zero `.nfc` v4 MfUltralight/NTAG files (`Device type: NTAG/Ultralight`, `ATQA: 00 44`, `Data format version: 2`, `NTAG/Ultralight type: NTAG213|NTAG215|NTAG216|Mifare Ultralight`, `Signature`, `Mifare version`, `Counter`/`Tearing 0..2`, `Pages read`).
   - **Strict GNSS / In-Place GPX Closure / Waypoint Safety (`RfAndGpsTools.cpp`, `gps.cpp`):** `parseRmcUtcToUnix` requires active status `'A'` and valid calendar dates (`2024..2050` with leap-year check); GPS fix freshness is bounded to `<= 5000 ms` via `lastValidFixMs`; `GpsTrackLogger` pre-allocates a `512 B` FAT cluster reserve and closes interrupted tracks **in-place via `"r+"` seek + XML whitespace overwrite** (`SdAtomic::closeGpxInPlace`) so even `20 KB..229 KB+` tracks close with valid `</trkseg></trk></gpx>` on a 100%-full SD card without copying the track; `GpsWaypointCompass` starts with `0` saved waypoints.
   - **Web/USB SD Drive & Power/Screen (`SystemEnhancements.cpp`):** `UsbMscSectorBridge` handles arbitrary sub-sector lengths (`128 B`, `768 B`) and offsets; active host-mounted USB MSC requires safe host eject (or explicit second-press confirmation) before disconnect and blocks concurrent background `.bmp` screenshots; Web SD manager safely encodes apostrophes/quotes via `data-*` URI encoding and flags truncated `>256` directory listings; `Bmp24Writer::unswapSpiRgb565` corrects `TFT_eSPI::readRect` SPI byte order.

### 3. Upstream PR & Hardware Verification Note (`CONTRIBUTING.md`)
- Note on target branch: `CONTRIBUTING.md` (inherited from `cifertech/ESP32-DIV`) references `dev`, whereas in `K-Spade/ESP32-DIV` `main` (`725701c`, V1.90) and `dev` (`e860eca`) do not share recent history; coordinate target branch (`main` vs split feature PRs) with the maintainer and complete physical bench testing on DIV V2.1 hardware (repeated NFC entry/exit, USB-OTG MSC mount/eject, TFT themes, RF shield) prior to final merge.

---

## Část II — Český přehled (Opravy všech 3 kol auditu: 32 + 19 + 22 nálezů)

### Kompletní řešení všech 22 bodů výstupního Re-Auditu (Claude Code)

| # | Nález Re-Auditu | Stav a řešení v kódu |
|---|---|---|
| **1** | Buzení PN532 (`powerDown(0x00)` vs `0x20`) a chybějící `rfidGuardExitNotice` | **Opraveno (`rfid.cpp`):** Vráceno `powerDown(0x20)` (SPI NSS wakeup dle manuálu NXP §7.2.11) a obnovena hardwarově ověřená pojistka `rfidGuardExitNotice()` / `ensureTagReadBeforeExit()` pro případy, kdy byl PN532 aktivován bez načtení tagu. |
| **2** | `File::getWriteError()` na SD nehlásí plnou kartu + `remove` před `rename` ničil data | **Opraveno (`SdAtomicWrite.h` + všechny SD moduly):** Každý zápis ověřuje přesný počet zapsaných bajtů, po `close()` znovu otevírá `.tmp` a kontroluje `vf.size() == expectedBytes`, starý soubor přesouvá na `.bak` a při selhání `rename` jej automaticky obnoví. |
| **3** | Po zaplnění SD karty se po restartu vrátilo staré nastavení ze zálohy | **Opraveno (`SettingsStore.cpp`):** `sdHash` se do NVS zapíše až po úspěšném atomickém zápisu a kontrolním zpětném přečtení souboru `/config/settings.json` (ověřeno přímým C++17 testem s injekcí 40 B volného místa). |
| **4** | 32bitové přetečení `rpos + payloadLen` při `0xFFFFFFF0` na vadném NFC tagu | **Opraveno (`NdefCodec.cpp`):** Všechny kontroly mezí převedeny na bezpečné odečítání `payloadLen > (uint32_t)(msgLen - rpos)` s odmítnutím vadného záznamu (ověřeno C++17 testem). |
| **5** | Pravidla `CONTRIBUTING.md` (větev `main` vs `dev`, velikost PR, test na desce) | **Zdokumentováno výše v sekci 3 (EN) i níže:** Historie `main` (`725701c`) a `dev` (`e860eca`) v `K-Spade/ESP32-DIV` je oddělená; před ostrým začleněním doporučena domluva s autorem a fyzický test na desce. |
| **6** | `settingsSave()` vracelo `true` i při selhání zápisu na přítomnou SD kartu | **Opraveno (`SettingsStore.cpp`):** Pokud je SD karta vložena (`isSDCardAvailable()`) a zápis/ověření selže, `settingsSave()` vrací `false` (ověřeno C++17 testem). |
| **7** | Nezměněný JSON bez klíče `"language"` přepsal novější jas v NVS (`200 -> 90`) | **Opraveno (`SettingsStore.cpp`):** `sdHash` se počítá ze surových bajtů souboru před `deserializeJson(const char*)`, `sdCandidate` vychází z továrních hodnot a u externí úpravy na PC se přepíšou jen přítomné klíče (ověřeno C++17 testem). |
| **8** | Wi-Fi QR neescapovalo znaky `; : , \ "` (např. `Doma;2.4`) | **Opraveno (`NdefCodec.cpp`):** Znaky `\ ; , " :` jsou v SSID i hesle escapovány zpětným lomítkem (ověřeno C++17 testem). |
| **9** | Export `.nfc` měl obrácené `ATQA` a chyběly klíče Flipper `mf_ultralight` | **Opraveno (`NdefCodec.cpp`):** Emituje `ATQA: 00 44`, `Data format version: 2`, `Signature`, `Mifare version`, `Counter 0..2`, `Tearing 0..2`, `Pages total` i `Pages read` (ověřeno C++17 testem). |
| **10** | `NdefStudio` četlo jen 48 stran (neúplné NTAG215 / NTAG216) | **Opraveno (`rfid.cpp`):** Buffer rozšířen na `231` stran a počet stran se dynamicky řídí podle `CC[2]` (`16` / `45` / `135` / `231` stran). |
| **11** | `rfid.cpp` a `subghz.cpp` ignorovaly výsledek zápisu na SD | **Opraveno (`rfid.cpp`, `subghz.cpp`):** Oba moduly zapisují přes `SdAtomic::writeBufferAtomic` s kontrolou velikosti na disku. |
| **12** | `parseRmcUtcToUnix` přijímalo stav `V` a rok `2080` | **Opraveno (`RfAndGpsTools.cpp`):** Vyžadován aktivní stav `'A'` a rozsah roků `2024..2050` (ověřeno C++17 testem). |
| **13** | Poloha GPS neměla kontrolu stáří po výpadku signálu | **Opraveno (`gps.cpp`):** Přidán `lastValidFixMs` a kontrola `hasFreshGpsFix(5000UL)` (`<= 5 s`). |
| **14** | Po chybě zápisu pokračoval záznam GPX a nechával neuzavřené XML | **Opraveno (`gps.cpp`):** Předalokována `512 B` rezerva `.gpx_rsv`; při chybě zápisu se záznam ihned zastaví, uvolní rezervu a čistě uzavře XML patičku `</trkseg></trk></gpx>`. |
| **15** | `verify_cpp_modules.cpp` nepřekládal skutečný `SettingsStore.cpp` | **Opraveno (`build-tools/verify_cpp_modules.cpp`, `build-tools/host_mocks/`):** Skutečný `ESP32-DIV/SettingsStore.cpp` se přímo kompiluje a testuje v 10. sadě C++17 testů. |
| **16** | Soukromá cesta v `build-tools/audit_verify_all.py` | **Opraveno (`audit_verify_all.py`):** Cesta odstraněna a skript kontroluje nepřítomnost soukromých cest v celém repozitáři. |
| **17** | Web SD nesmazal soubor s apostrofem `'` a tiše ořezával výpis na 96 položek | **Opraveno (`SystemEnhancements.cpp`):** Cesty předávány přes `data-*` + `encodeURIComponent`, limit zvýšen na `256` položek s explicitním příznakem `truncated` v UI. |
| **18** | USB disk šel odpojit bez varování hostitele a kolidoval s 3s snímkem `.bmp` | **Opraveno (`SystemEnhancements.cpp`):** `captureScreenshotToSd` se nespustí při aktivním USB MSC a odchod z připojeného USB MSC vyžaduje vysunutí na PC (nebo druhé potvrzovací stisknutí). |
| **19** | Externí skript `gstatic.com` v simulátoru a HTML katalogu | **Opraveno (`simulator/esp32_div_v2_simulator.html`, `docs/esp32_div_design_02_catalog.html`):** Všechny CSS styly jsou vložené přímo v `<style>` (100% offline provoz bez externích URL). |
| **20** | `README.md` uváděl 8 jazyků, `CHANGELOG` byl jen česky a `build-full.ps1` negeneroval `-ota.bin` | **Opraveno (`README.md`, `CHANGELOG_REVIEW_V2_1.md`, `build-tools/build-full.ps1`):** `README.md` aktualizován na 33 jazyků, `CHANGELOG` je bilingvní (EN + CS) a `build-full.ps1` generuje `-full.bin` i `-ota.bin` včetně `.sha256`. |
| **21** | Ukázkové body (`Prague Center` aj.) se ukládaly mezi skutečné waypointy | **Opraveno (`gps.cpp`):** Pole waypointů začíná prázdné (`wpCount = 0`), takže se na SD ukládají výhradně skutečné body uživatele. |
| **22** | Generátor glyfů upřednostňoval proprietární fonty Windows | **Opraveno (`build-tools/fetch_ofl_fonts.py`, `i18n_compile.py`, `UnicodeGlyphAssets.h`):** Všech `2 451 × 2` glyfů je vygenerováno výhradně z open-source písem **Google Noto Sans (SIL Open Font License 1.1)**. |

---

## Verification & Build Commands

```bash
# 1. Static audit across all firmware sources, HTML offline bundle & ESP32-S3 binaries:
python build-tools/audit_verify_all.py

# 2. Native C++17 verification suite (10 suites including REAL SettingsStore.cpp & ArduinoJson):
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

# 3. Full ESP32-S3 firmware build (-full.bin + -ota.bin + .sha256):
powershell -ExecutionPolicy Bypass -File build-tools/build-full.ps1
```
