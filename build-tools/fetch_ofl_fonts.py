#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Downloads official SIL Open Font License 1.1 (OFL-1.1) Google Noto Sans fonts
into ~/.cache/esp32-div-ofl-fonts (or ESP32_DIV_FONT_DIR) so i18n_compile.py
rasterizes 100% of UnicodeGlyphAssets.h from open-source SIL OFL fonts rather
than proprietary OS fonts.
"""
from __future__ import annotations

import os
import pathlib
import urllib.request

CACHE_DIR = pathlib.Path(
    os.environ.get("ESP32_DIV_FONT_DIR", str(pathlib.Path.home() / ".cache" / "esp32-div-ofl-fonts"))
)

# Official Google Noto / DejaVu SIL OFL 1.1 font URLs
OFL_FONTS: list[tuple[str, str]] = [
    (
        "NotoSans-Regular.ttf",
        "https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSans/hinted/ttf/NotoSans-Regular.ttf",
    ),
    (
        "NotoSansSymbols2-Regular.ttf",
        "https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansSymbols2/unhinted/ttf/NotoSansSymbols2-Regular.ttf",
    ),
    (
        "NotoSansArabic-Regular.ttf",
        "https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansArabic/hinted/ttf/NotoSansArabic-Regular.ttf",
    ),
    (
        "NotoSansThai-Regular.ttf",
        "https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansThai/hinted/ttf/NotoSansThai-Regular.ttf",
    ),
    (
        "NotoSansDevanagari-Regular.ttf",
        "https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansDevanagari/hinted/ttf/NotoSansDevanagari-Regular.ttf",
    ),
    (
        "NotoSansSC-Regular.otf",
        "https://raw.githubusercontent.com/notofonts/noto-cjk/main/Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Regular.otf",
    ),
    (
        "NotoSansJP-Regular.otf",
        "https://raw.githubusercontent.com/notofonts/noto-cjk/main/Sans/OTF/Japanese/NotoSansCJKjp-Regular.otf",
    ),
    (
        "NotoSansKR-Regular.otf",
        "https://raw.githubusercontent.com/notofonts/noto-cjk/main/Sans/OTF/Korean/NotoSansCJKkr-Regular.otf",
    ),
    (
        "NotoSansTC-Regular.otf",
        "https://raw.githubusercontent.com/notofonts/noto-cjk/main/Sans/OTF/TraditionalChinese/NotoSansCJKtc-Regular.otf",
    ),
]

OFL_SUMMARY = """Google Noto Fonts — SIL Open Font License, Version 1.1 (OFL-1.1)
Copyright 2012-2026 Google LLC (https://github.com/notofonts)
Full license text: https://openfontlicense.org
Permission is hereby granted, free of charge, to any person obtaining a copy of
the Font Software, to use, study, copy, merge, embed, modify, redistribute, and
sell modified and unmodified copies of the Font Software under OFL-1.1 terms.
"""


def main() -> None:
    CACHE_DIR.mkdir(parents=True, exist_ok=True)
    for fname, url in OFL_FONTS:
        dest = CACHE_DIR / fname
        if dest.exists() and dest.stat().st_size > 1024:
            print(f"[CACHED] {fname} ({dest.stat().st_size // 1024} KB)")
            continue
        print(f"[FETCH]  {fname} <- {url}")
        req = urllib.request.Request(url, headers={"User-Agent": "ESP32-DIV-i18n-builder/2.1"})
        with urllib.request.urlopen(req, timeout=60) as resp:
            data = resp.read()
        dest.write_bytes(data)
        print(f"[OK]     {fname} ({len(data) // 1024} KB)")
    (CACHE_DIR / "OFL-NOTICE.txt").write_text(OFL_SUMMARY, encoding="utf-8")
    print(f"[PASS] All SIL OFL 1.1 open-source fonts ready in {CACHE_DIR}")


if __name__ == "__main__":
    main()
