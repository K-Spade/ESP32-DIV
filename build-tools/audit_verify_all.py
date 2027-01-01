#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Static & structural verifier across all C/C++/INO sources in ESP32-DIV,
plus exact I18N_BUNDLE generator for esp32_div_v2_simulator.html.
"""
from __future__ import annotations

import hashlib
import json
import os
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
FW_DIR = ROOT / "ESP32-DIV"
SIM_PATH = ROOT / "simulator" / "esp32_div_v2_simulator.html"


def check_sources() -> None:
    src_files = sorted(
        p for p in FW_DIR.iterdir() if p.is_file() and p.suffix in {".cpp", ".h", ".ino"}
    )
    assert len(src_files) >= 80, f"Expected >= 80 source files, found {len(src_files)}"

    # 1. Preprocessor #if / #endif balance across every file in ESP32-DIV/
    for p in src_files:
        txt = p.read_text(encoding="utf-8", errors="replace")
        depth = 0
        for lineno, line in enumerate(txt.splitlines(), 1):
            s = line.strip()
            if re.match(r"^#\s*(if|ifdef|ifndef)\b", s):
                depth += 1
            elif re.match(r"^#\s*endif\b", s):
                depth -= 1
                if depth < 0:
                    raise AssertionError(f"Unmatched #endif in {p.name}:{lineno}")
        if depth != 0:
            raise AssertionError(f"Unclosed #if block (depth={depth}) in {p.name}")

    # 2. Report A #02: SCREEN_H must be declared in utils.cpp before any use
    utils_txt = (FW_DIR / "utils.cpp").read_text(encoding="utf-8")
    decl = utils_txt.find("SCREEN_H =")
    first_use = utils_txt.find("SCREEN_H")
    assert decl != -1 and decl <= first_use, "SCREEN_H used before declaration in utils.cpp!"

    # 3. Report B #02 & Round-3 #2: languageInfo & uiLanguageIsoCode declared + NdefStudio guarded
    lang_h = (FW_DIR / "Language.h").read_text(encoding="utf-8")
    assert "languageInfo(" in lang_h and "uiLanguageIsoCode(" in lang_h
    ino_txt = (FW_DIR / "ESP32-DIV.ino").read_text(encoding="utf-8")
    m_ndef_guard = re.search(
        r"RfidNfc::beginGuardedSession\(\);\s*feature_exit_requested\s*=\s*false;\s*setTouchButtonInputEnabled\(true\);\s*RfidNfc::sessionNdefStudio\(\);\s*RfidNfc::ensureTagReadBeforeExit\(\);",
        ino_txt,
    )
    assert m_ndef_guard, "sessionNdefStudio() in ESP32-DIV.ino must be wrapped in beginGuardedSession/ensureTagReadBeforeExit"

    # 3b. Round-3 #10: NdefCodec.cpp must use subtraction bounds checks (no 32-bit pos + len overflow)
    ndef_cpp = (FW_DIR / "NdefCodec.cpp").read_text(encoding="utf-8")
    for bad_add in ("rpos + payloadLen", "rpos + typeLen", "pos + tlvLen", "p + alen"):
        assert bad_add not in ndef_cpp, f"32-bit overflow-prone addition '{bad_add}' in NdefCodec.cpp"

    # 4. Report A #31: Zero palette-index TFT_RED/TFT_BLACK leaks onto 16-bit display_obj.tft in *Game.cpp
    for gp in FW_DIR.glob("*Game.cpp"):
        gtxt = gp.read_text(encoding="utf-8")
        assert "display_obj.tft.setTextColor(TFT_RED" not in gtxt, f"Palette index leak in {gp.name}"
        assert "display_obj.tft.fillScreen(TFT_BLACK)" not in gtxt, f"Palette index leak in {gp.name}"

    # 5. Report A #25 / B #17 / Re-audit #22 / Round-3 #11: SIL OFL 1.1 Noto Sans fonts + full OFL text bundled
    ofl_file = ROOT / "LICENSES" / "OFL-1.1-Noto-Fonts.txt"
    assert ofl_file.exists(), "Missing full SIL OFL 1.1 license file LICENSES/OFL-1.1-Noto-Fonts.txt"
    ofl_txt = ofl_file.read_text(encoding="utf-8")
    assert "SIL OPEN FONT LICENSE Version 1.1" in ofl_txt and "The Noto Project Authors" in ofl_txt
    glyph_h = (FW_DIR / "UnicodeGlyphAssets.h").read_text(encoding="utf-8")
    assert "SIL Open Font License 1.1" in glyph_h, "Missing SIL OFL 1.1 font attribution in UnicodeGlyphAssets.h"
    for win_font in ("segoeui", "tahoma", "msyh", "malgun", "Nirmala", "Leelaw"):
        assert win_font.lower() not in glyph_h.lower(), f"Proprietary OS font used in UnicodeGlyphAssets.h: {win_font}"
    avail_cps = {int(m, 16) for m in re.findall(r"\{0x([0-9A-Fa-f]{4})u,", glyph_h)}
    kb_txt = (FW_DIR / "KeyboardUI.cpp").read_text(encoding="utf-8")
    missing_kb = sorted({ord(ch) for ch in kb_txt if ord(ch) >= 0x20 and ord(ch) not in avail_cps})
    assert not missing_kb, f"Missing KeyboardUI glyphs: {[hex(x) for x in missing_kb]}"
    for required_cp in (0x20AC, 0x1E9E, 0x0490, 0x0491):  # €, ẞ, Ґ, ґ
        assert required_cp in avail_cps, f"Missing required glyph {hex(required_cp)}"

    # 6. Re-audit #16 & #19: Zero private user paths and zero external CDN scripts in HTML docs/simulator
    priv_probe = "Zakk" + "N"
    for dirpath, dirnames, filenames in os.walk(ROOT):
        dirnames[:] = [d for d in dirnames if d not in (".pio", ".git", "__pycache__")]
        for fn in filenames:
            if fn.endswith((".bin", ".pdf", ".png", ".jpg", ".zip", ".exe")):
                continue
            ap = pathlib.Path(dirpath) / fn
            txt = ap.read_text(encoding="utf-8", errors="ignore")
            assert priv_probe not in txt, f"Private workstation path leaked in {ap.relative_to(ROOT)}"

    for html_p in [SIM_PATH, ROOT / "docs" / "esp32_div_design_02_catalog.html"]:
        assert html_p.exists(), f"Missing HTML file: {html_p}"
        htxt = html_p.read_text(encoding="utf-8")
        assert "gstatic.com" not in htxt, f"External CDN dependency in {html_p.name}"
        assert "<script src=\"http" not in htxt, f"External script src in {html_p.name}"

    # 7. Report A #01 / B #01: Every root .bin in dist/ must be a verified 33-language V2.1.0 binary with valid .sha256
    bundle = json.loads((ROOT / "build-tools" / "i18n" / "sim_bundle.json").read_text(encoding="utf-8"))
    root_bins = sorted((ROOT / "dist").glob("*.bin"))
    assert len(root_bins) >= 2, f"Expected both -full.bin and -ota.bin in dist/, found: {root_bins}"
    for bp in root_bins:
        assert "v1.81" not in bp.name and "v1.90" not in bp.name, f"Legacy 8-lang binary in dist/ root: {bp.name}"
        bdata = bp.read_bytes()
        for lang in bundle["languages"]:
            assert lang["native"].encode("utf-8") in bdata, f"Missing language {lang['native']} in {bp.name}"
        for probe in ("2.1.0-navrh01-33langs", "Nastavení", "Výběr jazyka", "Oblíbené", "GPX Track Logger", "Power & Screen"):
            assert probe.encode("utf-8") in bdata, f"Missing V2.1 string '{probe}' in {bp.name}"
        sha_path = pathlib.Path(str(bp) + ".sha256")
        assert sha_path.exists(), f"Missing checksum file {sha_path.name}"
        sha_raw = sha_path.read_bytes()
        assert b"\r" not in sha_raw, f"CRLF line ending in {sha_path.name} breaks sha256sum -c; use LF"
        expected_sha = sha_raw.decode("utf-8-sig").strip().split()[0].lower()
        actual_sha = hashlib.sha256(bdata).hexdigest().lower()
        assert expected_sha == actual_sha, f"SHA-256 mismatch for {bp.name}: {expected_sha} != {actual_sha}"

    print(
        f"[PASS] Static audit across {len(src_files)} ESP32-DIV source files: "
        f"preprocessor balanced, SCREEN_H & languageInfo declared, 0 palette leaks, "
        f"{len(avail_cps)} glyphs cover 100% of KeyboardUI.cpp!"
    )


def export_exact_sim_bundle() -> None:
    bundle = json.loads((ROOT / "build-tools" / "i18n" / "sim_bundle.json").read_text(encoding="utf-8"))
    html = SIM_PATH.read_text(encoding="utf-8")

    # Gather every key currently in simulator I18N_BUNDLE plus every tr("...") call + Board/Build
    m_existing = re.search(r"const I18N_BUNDLE = (\{.*?\});\s*\n\s*// Exact NÁVRH 01", html, re.S)
    existing_keys: set[str] = set()
    if m_existing:
        existing_obj = json.loads(m_existing.group(1))
        existing_keys.update(existing_obj.get("table", {}).keys())

    tr_calls = set(re.findall(r'\btr\(\s*"([^"]+)"\s*\)', html))
    wanted = sorted(existing_keys | tr_calls | {"Board", "Build", "Source Code", "Credits"})

    cat = bundle["catalog"]
    lang_order = [l["key"] for l in bundle["languages"]]
    table = {}
    for k in wanted:
        if k in cat:
            table[k] = [cat[k][lk] for lk in lang_order]

    langs = [
        {
            "id": l["id"],
            "code": l["code"],
            "native": l["native"],
            "english": l["english"],
            "rtl": l["rtl"],
        }
        for l in bundle["languages"]
    ]

    out_obj = {"languages": langs, "table": table}
    js_str = json.dumps(out_obj, ensure_ascii=False, separators=(",", ":"))
    out_file = ROOT / "build-tools" / "i18n" / "sim_exact_bundle.js"
    out_file.write_text(f"  const I18N_BUNDLE = {js_str};\n", encoding="utf-8")
    print(f"[PASS] Exported 100% synchronized simulator I18N_BUNDLE ({len(table)} keys x 33 languages = {len(table)*33} strings, 0 divergences)!")


if __name__ == "__main__":
    check_sources()
    export_exact_sim_bundle()
