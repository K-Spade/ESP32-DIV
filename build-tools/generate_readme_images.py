#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Generates docs/images/navrh01-hero-showcase.png and docs/images/navrh01-v21-features-grid.png
for the GitHub README showcase using the exact 240x320 RGB565 NÁVRH 01 screen renderer.
"""
from __future__ import annotations

import os
import sys
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import generate_design_02_catalog as cat  # noqa: E402

ROOT = os.path.dirname(HERE)
IMG_DIR = os.path.join(ROOT, "docs", "images")


def paste_device_card(canvas: Image.Image, scr: Image.Image, x: int, y: int, w: int, h: int, caption: str, sub: str) -> None:
    d = ImageDraw.Draw(canvas)
    d.rounded_rectangle([x - 8, y - 8, x + w + 8, y + h + 8], radius=14, fill="#060A10", outline="#24354B", width=2)
    resized = scr.resize((w, h), Image.Resampling.LANCZOS)
    canvas.paste(resized, (x, y))
    cw = d.textlength(caption, font=cat.F_SANS_BOLD(15))
    d.text((x + (w - cw) / 2, y + h + 14), caption, font=cat.F_SANS_BOLD(15), fill="#EDF3F8")
    sw = d.textlength(sub, font=cat.F_MONO_REG(12))
    d.text((x + (w - sw) / 2, y + h + 34), sub, font=cat.F_MONO_REG(12), fill="#3CE8B5")


def build_hero_banner() -> str:
    W, H = 1280, 520
    img = Image.new("RGB", (W, H), "#090E16")
    d = ImageDraw.Draw(img)

    # Subtle top accent bar & card frame
    d.rounded_rectangle([16, 16, W - 16, H - 16], radius=22, fill="#0D1521", outline="#1F2F44", width=2)
    d.rounded_rectangle([44, 38, 208, 64], radius=6, fill="#3CE8B5")
    d.text((54, 43), "NÁVRH 01 • V2 / V2.1", font=cat.F_MONO_BOLD(13), fill="#051410")

    d.text((222, 36), "ESP32-DIV • 33 Languages, 35 HID Layouts & V2.1 Suite", font=cat.F_SANS_BOLD(24), fill="#EDF3F8")
    d.text(
        (44, 74),
        "ESP32-S3 (16 MB)  •  240 × 320 RGB565  •  19,074 Strings (SIL OFL Noto)  •  Dark & Light Themes  •  100% Original Tools Preserved",
        font=cat.F_MONO_REG(13),
        fill="#8498B0",
    )

    items = [
        (141, "33 UI Languages", "2-bpp Noto GlyphAtlas"),
        (118, "RF Waterfall", "2.4 GHz & Sub-GHz"),
        (145, "Light & Dark UI", "148 Unified Screens"),
        (137, "Web & USB-MSC SD", "PIN + QR + Mass Storage"),
    ]
    sw, sh = 240, 320
    gap = (W - 88 - 4 * sw) // 3
    for i, (num, cap, sub) in enumerate(items):
        sx = 44 + i * (sw + gap)
        sy = 118
        paste_device_card(img, cat.build_screen(num), sx, sy, sw, sh, cap, sub)

    out_path = os.path.join(IMG_DIR, "navrh01-hero-showcase.png")
    img.save(out_path, "PNG", optimize=True)
    return out_path


def build_features_grid() -> str:
    W, H = 1280, 820
    img = Image.new("RGB", (W, H), "#090E16")
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([16, 16, W - 16, H - 16], radius=22, fill="#0D1521", outline="#1F2F44", width=2)
    d.text((44, 34), "V2.1 Diagnostic & Productivity Packs (Compatible with DIV V2 & DIV V2.1)", font=cat.F_SANS_BOLD(22), fill="#EDF3F8")

    grid = [
        (142, "CJK, Cyrillic & RTL Arabic", "SIL OFL Noto Sans 12/16px"),
        (113, "35 HID Layouts & 3×3 Macro", "Wired USB-HID + BLE-HID"),
        (121, "Sub-GHz Pulse Analyzer", "OOK Oscilloscope & Decoder"),
        (123, "4-Room IR Learning Remote", "Up to 64-bit AC & Flipper .ir"),
        (130, "NDEF & QR NFC Studio", "URL/Wi-Fi/vCard + Flipper .nfc"),
        (135, "GPX Logger & 360° Compass", "Full-SD Safe In-Place GPX 1.1"),
        (140, "Power, Sleep & .BMP Capture", "24-bit Screenshots to SD"),
        (143, "Global Favorites & Light GNSS", "CRC16 Quick-Launch Slots"),
    ]
    sw, sh = 216, 288
    gap_x = (W - 88 - 4 * sw) // 3
    for idx, (num, cap, sub) in enumerate(grid):
        col, row = idx % 4, idx // 4
        sx = 44 + col * (sw + gap_x)
        sy = 84 + row * (sh + 76)
        paste_device_card(img, cat.build_screen(num), sx, sy, sw, sh, cap, sub)

    out_path = os.path.join(IMG_DIR, "navrh01-v21-features-grid.png")
    img.save(out_path, "PNG", optimize=True)
    return out_path


if __name__ == "__main__":
    os.makedirs(IMG_DIR, exist_ok=True)
    p1 = build_hero_banner()
    p2 = build_features_grid()
    print(f"Generated: {p1} ({os.path.getsize(p1)//1024} KB)")
    print(f"Generated: {p2} ({os.path.getsize(p2)//1024} KB)")
