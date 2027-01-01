"""Historical one-time migration helper for the legacy V1.90 8-language table.

Note:
  The authoritative 8-language baseline is already committed in
  `build-tools/i18n/base_8langs.json`. The legacy `ESP32-DIV/ChineseTranslations.inc`
  file from V1.90 is no longer needed during normal 33-language builds (which run
  `python build-tools/i18n_compile.py`).

  If `ChineseTranslations.inc` is not present (normal in V2.1+), this script
  verifies the committed `base_8langs.json` baseline and exits cleanly.
"""
from __future__ import annotations

import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT_JSON = ROOT / "build-tools" / "i18n" / "base_8langs.json"
ZH_INC_PATH = ROOT / "ESP32-DIV" / "ChineseTranslations.inc"
LANG_CPP_PATH = ROOT / "ESP32-DIV" / "Language.cpp"


def unescape_c(s: str) -> str:
    return s.replace(r"\"", '"').replace(r"\\", "\\")


def main() -> int:
    if not ZH_INC_PATH.exists():
        if OUT_JSON.exists():
            data = json.loads(OUT_JSON.read_text(encoding="utf-8"))
            print(
                f"[extract_base_i18n] Historical migration already completed: "
                f"verified {len(data)} baseline keys in {OUT_JSON.name} "
                f"(legacy ChineseTranslations.inc not required)."
            )
            return 0
        print(
            "[extract_base_i18n] ERROR: Neither legacy ChineseTranslations.inc "
            "nor build-tools/i18n/base_8langs.json was found.",
            file=sys.stderr,
        )
        return 1

    lang_cpp = LANG_CPP_PATH.read_text(encoding="utf-8")
    zh_inc = ZH_INC_PATH.read_text(encoding="utf-8")

    str_pat = r'"((?:[^"\\]|\\.)*)"'
    row_re = re.compile(r"^\s*\{\s*" + r",\s*".join([str_pat] * 7) + r"\s*\}", re.M)
    zh_re = re.compile(r"^\s*\{\s*" + str_pat + r"\s*,\s*" + str_pat + r"\s*\}", re.M)

    zh_map: dict[str, str] = {}
    for m in zh_re.finditer(zh_inc):
        zh_map[unescape_c(m.group(1))] = unescape_c(m.group(2))

    base: dict[str, dict[str, str]] = {}
    for m in row_re.finditer(lang_cpp):
        vals = [unescape_c(m.group(i)) for i in range(1, 8)]
        en = vals[0]
        if en in base:
            continue
        base[en] = {
            "en": en,
            "es": vals[1],
            "ru": vals[2],
            "pt": vals[3],
            "ja": vals[4],
            "th": vals[5],
            "ko": vals[6],
            "zh_cn": zh_map.get(en, en),
        }

    if len(base) < 400:
        print(
            f"[extract_base_i18n] Refusing to overwrite {OUT_JSON.name}: "
            f"Language.cpp is already in V2.1 33-language pool format ({len(base)} legacy rows).",
            file=sys.stderr,
        )
        return 1

    OUT_JSON.parent.mkdir(parents=True, exist_ok=True)
    OUT_JSON.write_text(json.dumps(base, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"Extracted unique base keys: {len(base)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
