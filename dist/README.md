# Firmware Binaries (`dist/`)

## Ověřené 33jazykové obrazy vydání `2.1.0-navrh01-33langs` (ESP32-S3, 16 MB Flash)

Oba níže uvedené obrazy byly zkompilovány přímo z přiložených zdrojových kódů pomocí **PlatformIO Core 6.2.0 (`espressif32@6.9.0`, `toolchain-xtensa-esp32s3@8.4.0`, `framework-arduinoespressif32@2.0.10`)** a automaticky zkontrolovány skriptem `build-tools/audit_verify_all.py` na přítomnost všech **33 jazyků**, `19 074` překladů (`578` klíčů), všech 6 balíčků V2.1, grafiky **NÁVRH 01** a platného otisku SHA-256:

| Soubor v `dist/` | Účel | Využití paměti čipu |
|---|---|---|
| `ESP32-DIV-2.1.0-navrh01-33langs-DIV-V2.1-full.bin` (+ `.sha256`) | Kompletní obraz od adresy `0x0` (`bootloader` + `partitions` + `boot_app0` + `firmware`, `2 742 144 B`) pro přímé nahrání přes USB (`esptool.py`) | **RAM:** `59,3 %` (`194 348 / 327 680 B`)<br>**Flash:** `85,1 %` (`2 676 193 / 3 145 728 B`) |
| `ESP32-DIV-2.1.0-navrh01-33langs-DIV-V2.1-ota.bin` (+ `.sha256`) | Samostatný aplikační obraz (`0x10000`, `2 676 608 B`) pro bezdrátovou aktualizaci přes **Wi-Fi -> Web OTA** | Totéž (`33` jazyků + `NÁVRH 01`) |

### Nahrání plného obrazu přes USB (`esptool`)
```bash
esptool.py --chip esp32s3 --port COM4 --baud 921600 write_flash 0x0 dist/ESP32-DIV-2.1.0-navrh01-33langs-DIV-V2.1-full.bin
```

### Opětovné sestavení ze zdrojového kódu
```powershell
powershell -ExecutionPolicy Bypass -File .\build-tools\build-full.ps1
```

---

### Archivované referenční obrazy původní 8jazykové větve (`dist/legacy-upstream-8langs/`)

Původní obrazy `v1.81` a `v1.90` jsou odděleny v podsložce `legacy-upstream-8langs/` pouze jako historická záloha původního 8jazykového firmwaru:

| Soubor v `legacy-upstream-8langs/` | Velikost | Verze / Jazyky |
|---|---:|---|
| `ESP32-DIV-1.7.2-stable-by_MK_SIGNAL_v1.81-DIV-V2.1-full.bin` | 2 585 664 B | Původní V1.81 (8 jazyků) |
| `ESP32-DIV-1.7.2-stable-by_MK_SIGNAL_v1.90-DIV-V2.1-full.bin` | 2 620 128 B | Původní V1.90 (8 jazyků) |
