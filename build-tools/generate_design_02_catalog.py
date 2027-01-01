#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Generates ESP32-DIV-Design-02-Complete.pdf (13 A4 portrait pages: Cover/TOC + 12 sheets,
screens 101-148) in the exact sheet layout and NÁVRH 01 graphic style of ESP32-DIV-Design-01.pdf.
"""

import math
import os
from PIL import Image, ImageDraw, ImageFont

OUT_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "docs")
OUT_PDF = os.path.join(OUT_DIR, "ESP32-DIV-Design-02-Complete.pdf")

# Font loader with full Unicode fallback (Segoe UI, Arial, Nirmala, Meiryo, Malgun, YaHei)
WIN_FONTS = r"C:\Windows\Fonts"


def load_font(candidates, size):
    for name in candidates:
        p = os.path.join(WIN_FONTS, name)
        if os.path.exists(p):
            try:
                return ImageFont.truetype(p, size)
            except Exception:
                pass
    return ImageFont.load_default()


F_SANS_REG = lambda sz: load_font(["segoeui.ttf", "arial.ttf", "tahoma.ttf"], sz)
F_SANS_BOLD = lambda sz: load_font(["segoeuib.ttf", "arialbd.ttf", "tahomabd.ttf"], sz)
F_SANS_SEMI = lambda sz: load_font(["seguisb.ttf", "segoeuib.ttf", "arialbd.ttf"], sz)
F_MONO_REG = lambda sz: load_font(["consola.ttf", "lucon.ttf", "cour.ttf"], sz)
F_MONO_BOLD = lambda sz: load_font(["consolab.ttf", "courbd.ttf", "segoeuib.ttf"], sz)
F_CJK = lambda sz: load_font(["msyhbd.ttc", "msyh.ttc", "meiryob.ttc", "segoeui.ttf"], sz)
F_KO = lambda sz: load_font(["malgunbd.ttf", "malgun.ttf", "segoeui.ttf"], sz)
F_DEVA = lambda sz: load_font(["Nirmala.ttc", "NirmalaB.ttf", "Nirmala.ttf", "mangal.ttf", "segoeui.ttf"], sz)
F_ARAB = lambda sz: load_font(["segoeuib.ttf", "arialbd.ttf", "tahomabd.ttf"], sz)


def pick_screen_font(text, size, bold=False, mono=False):
    for ch in text:
        cp = ord(ch)
        if 0x0900 <= cp <= 0x097F:
            return F_DEVA(size)
        if (0xAC00 <= cp <= 0xD7AF) or (0x1100 <= cp <= 0x11FF) or (0x3130 <= cp <= 0x318F):
            return F_KO(size)
        if (0x3040 <= cp <= 0x30FF) or (0x4E00 <= cp <= 0x9FFF):
            return F_CJK(size)
        if 0x0600 <= cp <= 0x06FF:
            return F_ARAB(size)
    if mono:
        return F_MONO_BOLD(size) if bold else F_MONO_REG(size)
    return F_SANS_BOLD(size) if bold else F_SANS_REG(size)


DARK_P = {
    "dark": True,
    "bg": "#090E16",
    "bar": "#070B11",
    "fg": "#121B28",
    "focus": "#0E282B",
    "line": "#213044",
    "hair": "#182434",
    "wave": "#0E1724",
    "dots": "#2C3E55",
    "text": "#EDF3F8",
    "dim": "#7F93AA",
    "on_acc": "#051410",
    "accent": "#3CE8B5",
    "mint": "#3CE8B5",
    "blue": "#38BDF8",
    "violet": "#A78BFA",
    "pink": "#F472B6",
    "amber": "#FBBF24",
    "coral": "#F87171",
}

LIGHT_P = {
    "dark": False,
    "bg": "#EEF3F7",
    "bar": "#E3EBF2",
    "fg": "#F8FAFC",
    "focus": "#DCF0EA",
    "line": "#C5D2DF",
    "hair": "#D6E0EA",
    "wave": "#E0E9F1",
    "dots": "#B5C5D5",
    "text": "#121E2D",
    "dim": "#586B80",
    "on_acc": "#FFFFFF",
    "accent": "#0F7B60",
    "mint": "#0F7B60",
    "blue": "#0284C7",
    "violet": "#6D28D9",
    "pink": "#BE185D",
    "amber": "#C26A00",
    "coral": "#DC2626",
}


# ---------------------------------------------------------------------------
# 2x Supersampled 240x320 Screen Canvas Helper (480x640 internal)
# ---------------------------------------------------------------------------
class ScreenCanvas:
    S = 2

    def __init__(self, pal=None):
        self.p = pal or DARK_P
        self.img = Image.new("RGB", (240 * self.S, 320 * self.S), self.p["bg"])
        self.d = ImageDraw.Draw(self.img)

    def _s(self, v):
        return int(round(v * self.S))

    def rrect(self, x, y, w, h, r, fill=None, outline=None, width=1):
        x0, y0 = self._s(x), self._s(y)
        x1, y1 = self._s(x + w), self._s(y + h)
        if x1 <= x0 or y1 <= y0:
            return
        self.d.rounded_rectangle(
            [x0, y0, x1, y1],
            radius=self._s(r),
            fill=fill,
            outline=outline,
            width=max(1, int(round(width * self.S))) if outline else 0,
        )

    def rect(self, x, y, w, h, fill):
        x0, y0 = self._s(x), self._s(y)
        x1, y1 = self._s(x + w), self._s(y + h)
        if x1 > x0 and y1 > y0:
            self.d.rectangle([x0, y0, x1, y1], fill=fill)

    def line(self, x0, y0, x1, y1, fill, width=1.2):
        self.d.line(
            [self._s(x0), self._s(y0), self._s(x1), self._s(y1)],
            fill=fill,
            width=max(1, int(round(width * self.S))),
        )

    def circle(self, cx, cy, r, fill=None, outline=None, width=1.2):
        x0, y0 = self._s(cx - r), self._s(cy - r)
        x1, y1 = self._s(cx + r), self._s(cy + r)
        self.d.ellipse(
            [x0, y0, x1, y1],
            fill=fill,
            outline=outline,
            width=max(1, int(round(width * self.S))) if outline else 0,
        )

    def arc(self, cx, cy, r, deg0, deg1, fill, width=1.5):
        x0, y0 = self._s(cx - r), self._s(cy - r)
        x1, y1 = self._s(cx + r), self._s(cy + r)
        self.d.arc([x0, y0, x1, y1], start=deg0, end=deg1, fill=fill, width=max(1, int(round(width * self.S))))

    def txt(self, text, x, y, fill, size=10.5, align="left", bold=False, max_w=None, mono=False):
        f = pick_screen_font(text, int(round(size * self.S)), bold=bold, mono=mono)
        s = text
        if max_w:
            lim = self._s(max_w)
            while len(s) > 1 and self.d.textlength(s, font=f) > lim:
                s = s[:-2] + "…"
        tw = self.d.textlength(s, font=f)
        px = self._s(x)
        if align == "center":
            px -= tw / 2
        elif align == "right":
            px -= tw
        bbox = f.getbbox("Ag")
        th = bbox[3] - bbox[1]
        py = self._s(y) - th / 2 - bbox[1] * 0.85
        self.d.text((px, py), s, font=f, fill=fill)

    def waves(self):
        p = self.p
        self.rect(0, 0, 240, 320, p["bg"])
        for base in range(34, 316, 26):
            pts = []
            for x in range(0, 244, 6):
                yy = base + math.sin(x * 0.032 + base * 0.07) * 5.2
                pts.append((self._s(x), self._s(yy)))
            self.d.line(pts, fill=p["wave"], width=self.S)

    def status_bar(self, pct=100, chg=True, sd_ok=True):
        p = self.p
        self.rect(0, 0, 240, 20, p["bar"])
        self.rect(0, 20, 240, 0.8, p["hair"])
        # 5-cell battery
        self.rrect(6, 4.5, 23, 11, 2.5, fill=None, outline=p["text"], width=1.1)
        self.rect(29.5, 7.5, 2, 5, p["text"])
        cells = 5 if pct >= 85 else (4 if pct >= 65 else (3 if pct >= 45 else (2 if pct >= 20 else 1)))
        ccol = p["coral"] if pct <= 15 else (p["mint"] if chg else p["amber"])
        for c in range(cells):
            self.rect(8 + c * 3.9, 6.5, 2.8, 7, ccol)
        self.txt(f"{pct} %", 35, 10, p["text"], 9.2, "left", True)
        self.txt("CHG" if chg else "BAT", 68, 10, p["mint"] if chg else ccol, 8.2, "left", True, mono=True)
        # BT rune
        self.line(155, 4.5, 155, 15.5, p["blue"], 1.2)
        self.line(155, 15.5, 159, 12.5, p["blue"], 1.2)
        self.line(159, 12.5, 151.5, 7, p["blue"], 1.2)
        self.line(155, 4.5, 159, 7.5, p["blue"], 1.2)
        self.line(159, 7.5, 151.5, 13, p["blue"], 1.2)
        # Signal bars
        for i, bh in enumerate([4, 7, 10]):
            self.rect(173 + i * 4, 15 - bh, 2.3, bh, p["text"] if i < 2 else p["dim"])
        # Thermometer
        self.rrect(201, 4, 3.2, 7.5, 1.5, None, p["mint"], 1.1)
        self.circle(202.6, 13.2, 2.4, fill=p["mint"])
        # SD card
        scol = p["mint"] if sd_ok else p["coral"]
        pts = [(222, 4.5), (228.5, 4.5), (231, 7), (231, 15.5), (222, 15.5)]
        self.d.polygon([(self._s(a), self._s(b)) for a, b in pts], outline=scol, width=self._s(1.1))
        self.rect(224, 6.5, 1.2, 3, scol)
        self.rect(226.4, 6.5, 1.2, 3, scol)

    def icon(self, kind, cx, cy, col, sc=1.0):
        if kind == "wifi":
            for r in (10 * sc, 6.6 * sc, 3.4 * sc):
                self.arc(cx, cy + 4 * sc, r, 220, 320, col, 1.7)
            self.circle(cx, cy + 6.3 * sc, 1.6 * sc, fill=col)
        elif kind == "bt":
            pts = [(0, -9), (0, 9), (5.5, 4.8), (-5.2, -4.4), (0, -9), (5.5, -4.8), (-5.2, 4.4)]
            for i in range(len(pts) - 1):
                if i == 3:
                    continue
                self.line(cx + pts[i][0] * sc, cy + pts[i][1] * sc, cx + pts[i + 1][0] * sc, cy + pts[i + 1][1] * sc, col, 1.6)
        elif kind == "pulse":
            pts = [(-10.5, 1), (-5.2, 1), (-2.3, -7.2), (1.8, 7.2), (4.8, -2.4), (6.8, 1), (10.5, 1)]
            for i in range(len(pts) - 1):
                self.line(cx + pts[i][0] * sc, cy + pts[i][1] * sc, cx + pts[i + 1][0] * sc, cy + pts[i + 1][1] * sc, col, 1.7)
        elif kind == "subghz":
            self.circle(cx, cy - 3 * sc, 1.8 * sc, fill=col)
            self.line(cx, cy - 1.5 * sc, cx - 3.6 * sc, cy + 8.5 * sc, col, 1.5)
            self.line(cx, cy - 1.5 * sc, cx + 3.6 * sc, cy + 8.5 * sc, col, 1.5)
            self.line(cx - 2.2 * sc, cy + 4 * sc, cx + 2.2 * sc, cy + 4 * sc, col, 1.3)
            for r in (5 * sc, 8.3 * sc):
                self.arc(cx, cy - 3 * sc, r, 140, 220, col, 1.5)
                self.arc(cx, cy - 3 * sc, r, 320, 40, col, 1.5)
        elif kind == "more":
            self.rrect(cx - 8 * sc, cy - 8 * sc, 6 * sc, 6 * sc, 1.2, None, col, 1.5)
            self.rrect(cx + 2 * sc, cy - 8 * sc, 6 * sc, 6 * sc, 1.2, None, col, 1.5)
            self.rrect(cx - 8 * sc, cy + 2 * sc, 6 * sc, 6 * sc, 1.2, None, col, 1.5)
            self.line(cx + 5 * sc, cy + 1.8 * sc, cx + 5 * sc, cy + 8.2 * sc, col, 1.6)
            self.line(cx + 1.8 * sc, cy + 5 * sc, cx + 8.2 * sc, cy + 5 * sc, col, 1.6)
        elif kind == "tools":
            self.line(cx - 7 * sc, cy + 7 * sc, cx + 5 * sc, cy - 5 * sc, col, 1.7)
            self.arc(cx + 6.2 * sc, cy - 6.2 * sc, 3 * sc, 40, 320, col, 1.6)
            self.line(cx + 7 * sc, cy + 7 * sc, cx - 7 * sc, cy - 7 * sc, col, 1.7)
        elif kind == "settings":
            for i, yy in enumerate((-5.8, 0, 5.8)):
                kx = -3.2 if i == 1 else 3.2
                self.line(cx - 8.8 * sc, cy + yy * sc, cx + (kx - 2.3) * sc, cy + yy * sc, col, 1.5)
                self.line(cx + (kx + 2.3) * sc, cy + yy * sc, cx + 8.8 * sc, cy + yy * sc, col, 1.5)
                self.circle(cx + kx * sc, cy + yy * sc, 2.1 * sc, None, col, 1.5)
        elif kind == "about":
            self.circle(cx, cy, 8.5 * sc, None, col, 1.6)
            self.circle(cx, cy - 3.6 * sc, 1.1 * sc, fill=col)
            self.line(cx, cy - 0.5 * sc, cx, cy + 5 * sc, col, 1.6)
        elif kind == "nfc":
            self.rrect(cx - 8.5 * sc, cy - 6 * sc, 17 * sc, 12 * sc, 2.4, None, col, 1.6)
            self.line(cx - 3.2 * sc, cy + 3 * sc, cx - 3.2 * sc, cy - 3 * sc, col, 1.5)
            self.line(cx - 3.2 * sc, cy - 3 * sc, cx + 3.2 * sc, cy + 3 * sc, col, 1.5)
            self.line(cx + 3.2 * sc, cy + 3 * sc, cx + 3.2 * sc, cy - 3 * sc, col, 1.5)
        elif kind == "gps":
            self.circle(cx, cy, 7.2 * sc, None, col, 1.5)
            self.circle(cx, cy, 2.1 * sc, fill=col)
            self.line(cx, cy - 9.8 * sc, cx, cy - 7.2 * sc, col, 1.5)
            self.line(cx, cy + 7.2 * sc, cx, cy + 9.8 * sc, col, 1.5)
            self.line(cx - 9.8 * sc, cy, cx - 7.2 * sc, cy, col, 1.5)
            self.line(cx + 7.2 * sc, cy, cx + 9.8 * sc, cy, col, 1.5)
        elif kind == "ir":
            self.rrect(cx - 5 * sc, cy - 5.5 * sc, 10 * sc, 14 * sc, 2.2, None, col, 1.6)
            self.circle(cx, cy - 1.2 * sc, 1.4 * sc, fill=col)
            self.arc(cx, cy - 6.5 * sc, 3.8 * sc, 220, 320, col, 1.4)
        elif kind == "return":
            self.line(cx - 7 * sc, cy - 1 * sc, cx - 2.2 * sc, cy - 5 * sc, col, 1.6)
            self.line(cx - 7 * sc, cy - 1 * sc, cx - 2.2 * sc, cy + 3 * sc, col, 1.6)
            self.line(cx - 6.8 * sc, cy - 1 * sc, cx + 3.5 * sc, cy - 1 * sc, col, 1.6)
            self.arc(cx + 3.5 * sc, cy + 2.8 * sc, 3.8 * sc, 270, 90, col, 1.6)
            self.line(cx - 1 * sc, cy + 6.6 * sc, cx + 3.5 * sc, cy + 6.6 * sc, col, 1.6)
        elif kind == "folder":
            pts = [(-7.5, -5), (-2.5, -5), (-0.5, -3), (7.5, -3), (7.5, 5.5), (-7.5, 5.5)]
            self.d.polygon([(self._s(cx + a * sc), self._s(cy + b * sc)) for a, b in pts], outline=col, width=self._s(1.5))
        elif kind == "refresh":
            self.arc(cx, cy, 5.3 * sc, 210, 110, col, 1.5)
            self.line(cx + 3.8 * sc, cy - 5.2 * sc, cx + 5.6 * sc, cy - 1.8 * sc, col, 1.5)
        elif kind == "power":
            self.arc(cx, cy + 1 * sc, 5.5 * sc, 305, 235, col, 1.7)
            self.line(cx, cy - 6 * sc, cx, cy + 0.5 * sc, col, 1.7)
        elif kind == "star":
            pts = []
            for i in range(10):
                r = (8.2 if i % 2 == 0 else 3.8) * sc
                a = -math.pi / 2 + i * math.pi / 5
                pts.append((self._s(cx + math.cos(a) * r), self._s(cy + math.sin(a) * r)))
            self.d.polygon(pts, outline=col, width=self._s(1.5))

    def header(self, title, pill=None, back=True, folder=False, refresh=False):
        p = self.p
        tx = 12
        if back:
            self.icon("return", 16, 33, p["text"], 0.82)
            tx = 32
        if title:
            self.txt(title, tx, 33.5, p["text"], 13.8, "left", True, 148 if pill else 196)
        if pill:
            self.rrect(178, 25, 54, 17, 8.5, p["focus"], p["hair"], 1)
            self.txt(pill, 205, 33.5, p["accent"], 8.6, "center", True, 50, mono=True)
        if folder:
            self.icon("folder", 194 if refresh else 222, 33, p["amber"], 0.82)
        if refresh:
            self.icon("refresh", 222, 33, p["mint"], 0.82)
        self.rect(8, 46, 224, 0.8, p["hair"])

    def navbar(self, labels=None):
        p = self.p
        self.rect(0, 292, 240, 28, p["bar"])
        self.rect(0, 292, 240, 0.8, p["hair"])
        items = labels or ["RET", "DOWN", "OK", "UP", "NEXT"]
        for i in range(5):
            x = i * 48
            if i > 0:
                self.rect(x, 298, 0.8, 16, p["hair"])
            cx, cy = x + 24, 306
            it = items[i]
            if not it:
                for d in (-4, 0, 4):
                    self.circle(cx + d, cy, 1.0, fill=p["line"])
                continue
            col = p["coral"] if it == "X" else (p["accent"] if i == 2 else p["text"])
            if it == "RET":
                self.icon("return", cx, cy, col, 0.76)
            elif it == "FOLDER":
                self.icon("folder", cx, cy, p["amber"] if i != 2 else col, 0.78)
            elif it == "REFRESH":
                self.icon("refresh", cx, cy, col, 0.78)
            elif it == "GPS":
                self.icon("gps", cx, cy, col, 0.76)
            elif it == "DOWN":
                self.line(cx - 4.5, cy - 2, cx, cy + 2.8, col, 1.6)
                self.line(cx, cy + 2.8, cx + 4.5, cy - 2, col, 1.6)
            elif it == "UP":
                self.line(cx - 4.5, cy + 2.5, cx, cy - 2.5, col, 1.6)
                self.line(cx, cy - 2.5, cx + 4.5, cy + 2.5, col, 1.6)
            elif it == "LEFT":
                self.line(cx + 2.4, cy - 4.5, cx - 2.4, cy, col, 1.6)
                self.line(cx - 2.4, cy, cx + 2.4, cy + 4.5, col, 1.6)
            elif it == "RIGHT" or it == "NEXT":
                self.line(cx - 2.4, cy - 4.5, cx + 2.4, cy, col, 1.6)
                self.line(cx + 2.4, cy, cx - 2.4, cy + 4.5, col, 1.6)
            elif it == "OK":
                self.line(cx - 5, cy + 0.5, cx - 1.5, cy + 4, col, 1.7)
                self.line(cx - 1.5, cy + 4, cx + 5.5, cy - 3.5, col, 1.7)
            elif it == "X":
                self.line(cx - 4.2, cy - 4.2, cx + 4.2, cy + 4.2, col, 1.6)
                self.line(cx + 4.2, cy - 4.2, cx - 4.2, cy + 4.2, col, 1.6)
            else:
                self.txt(it, cx, cy, col, 9.0, "center", i == 2, 43)

    def submenu_list(self, title, pill, rows, sel_idx, icon_kind, icon_col):
        p = self.p
        self.status_bar()
        self.header(title, pill)
        for i, r in enumerate(rows):
            y = 53 + i * 37
            sel = i == sel_idx
            if sel:
                self.rrect(8, y, 224, 33, 8, p["focus"], p["accent"], 1.5)
            else:
                self.rect(12, y + 34, 216, 0.8, p["hair"])
            self.icon(icon_kind, 23, y + 16.5, p["accent"] if sel else icon_col, 0.74)
            self.txt(r, 40, y + 16.5, p["accent"] if sel else p["text"], 11.2, "left", sel, 168)
            self.txt("›", 222, y + 16, p["accent"] if sel else p["dim"], 14, "right", True)
        self.navbar(["RET", "DOWN", "OK", "UP", "RIGHT"])

    def mini_qr(self, cx, cy, box_px, seed):
        side = 25
        sc = box_px // (side + 4)
        full = (side + 4) * sc
        x0, y0 = cx - full // 2, cy - full // 2
        self.rrect(x0, y0, full, full, 8, "#FFFFFF", "#CBD5E1", 1)
        qx, qy = x0 + 2 * sc, y0 + 2 * sc
        for r0, c0 in ((0, 0), (0, side - 7), (side - 7, 0)):
            for r in range(7):
                for c in range(7):
                    if r in (0, 6) or c in (0, 6) or (2 <= r <= 4 and 2 <= c <= 4):
                        self.rect(qx + (c0 + c) * sc, qy + (r0 + r) * sc, sc, sc, "#090E16")
        h = 2166136261
        for ch in seed:
            h = ((h ^ ord(ch)) * 16777619) & 0xFFFFFFFF
        for r in range(side):
            for c in range(side):
                if (r < 8 and c < 8) or (r < 8 and c >= side - 8) or (r >= side - 8 and c < 8):
                    continue
                if r == 6 or c == 6:
                    if (r + c) % 2 == 0:
                        self.rect(qx + c * sc, qy + r * sc, sc, sc, "#090E16")
                    continue
                h = ((h ^ (r * 31 + c)) * 16777619) & 0xFFFFFFFF
                if (h >> 11) & 1:
                    self.rect(qx + c * sc, qy + r * sc, sc, sc, "#090E16")


# ---------------------------------------------------------------------------
# All 48 Screen Renderers (101 - 148)
# ---------------------------------------------------------------------------
def build_screen(num):
    pal = LIGHT_P if num >= 145 else DARK_P
    s = ScreenCanvas(pal)
    p = s.p

    # --- SHEET 01: WI-FI MODUL (101-104) ---
    if num == 101:
        s.submenu_list("WiFi", "1 / 2", [
            "Monitor paketů",
            "Skener sítí WiFi",
            "Spektrogram 2,4 GHz",
            "Skener lokální sítě ARP",
            "Skener konfigurace WPS",
            "Webová aktualizace OTA",
        ], 1, "wifi", p["mint"])

    elif num == 102:
        s.status_bar()
        s.header("Monitor paketů", "Ch 06")
        s.rrect(8, 52, 224, 46, 8, p["fg"], p["line"])
        s.txt("Provoz kanálu", 16, 65, p["blue"], 9.2, "left", True)
        s.txt("148 pkt/s", 16, 83, p["accent"], 12.5, "left", True, mono=True)
        s.txt("RSSI Ø -54 dBm", 224, 83, p["dim"], 9.5, "right", False, mono=True)
        s.rrect(8, 106, 224, 144, 8, p["bar"], p["line"])
        for i in range(40):
            v = int(20 + 65 * abs(math.sin(i * 0.28)) * (1.0 if i % 7 != 0 else 1.35))
            v = min(112, v)
            col = p["coral"] if v > 88 else (p["amber"] if v > 62 else p["mint"])
            s.rect(14 + i * 5.3, 238 - v, 3.6, v, col)
        s.txt("0 s", 14, 262, p["dim"], 8.5)
        s.txt("Pásmo 2437 MHz  •  802.11b/g/n", 120, 262, p["blue"], 8.8, "center", True)
        s.txt("-10 s", 226, 262, p["dim"], 8.5, "right")
        s.navbar(["RET", "LEFT", "Spektr.", "RIGHT", "REFRESH"])

    elif num == 103:
        s.status_bar()
        s.header("Skener WiFi", "5 sítí")
        aps = [
            ("Kavárna_Praha_5G", "-44 dBm", "Ch 6  •  WPA2-PSK", p["mint"]),
            ("MK_SIGNAL_LAB", "-51 dBm", "Ch 1  •  WPA3-SAE", p["mint"]),
            ("東京フリーWiFi", "-63 dBm", "Ch 11 •  Otevřená", p["amber"]),
            ("شبكة_المكتب", "-68 dBm", "Ch 3  •  WPA2-PSK", p["blue"]),
            ("IoT_Čidlo_Hala", "-76 dBm", "Ch 9  •  WPA2-PSK", p["dim"]),
        ]
        for i, (ssid, rssi, meta, rc) in enumerate(aps):
            y = 53 + i * 46
            s.rrect(8, y, 224, 41, 8, p["focus"] if i == 0 else p["fg"], p["accent"] if i == 0 else p["line"], 1.4 if i == 0 else 1)
            s.txt(ssid, 16, y + 14, p["accent"] if i == 0 else p["text"], 10.6, "left", True, 146)
            s.txt(rssi, 224, y + 14, rc, 9.8, "right", True, mono=True)
            s.txt(meta, 16, y + 29, p["dim"], 8.8)
        s.navbar(["RET", "DOWN", "Detail", "UP", "REFRESH"])

    elif num == 104:
        s.status_bar()
        s.header("Spektrogram 2,4 GHz", "Ch 1–14")
        s.rrect(8, 52, 224, 58, 7, p["bar"], p["line"])
        pts = []
        for i in range(44):
            v = 68 * math.exp(-((i - 12) / 4.2) ** 2) + 84 * math.exp(-((i - 28) / 3.8) ** 2)
            x = 13 + (i * 214) / 43
            y = 103 - min(44, v * 0.48)
            pts.append((s._s(x), s._s(y)))
            s.rect(x - 0.5, max(55, y - 5), 2, 2, p["amber"])
        s.d.line(pts, fill=p["accent"], width=s._s(1.6))
        s.rrect(8, 116, 224, 146, 7, "#060A12", p["line"])
        for r in range(28):
            for c in range(44):
                v = 72 * math.exp(-((c - 12) / 4.2) ** 2) + 86 * math.exp(-((c - 28) / 3.8) ** 2)
                v += ((r * 13 + c * 7) % 16) - 8
                col = "#F87171" if v > 72 else ("#FBBF24" if v > 48 else ("#3CE8B5" if v > 24 else ("#38BDF8" if v > 11 else "#0D1A2D")))
                s.rect(13 + c * (214 / 44), 121 + r * (136 / 28), 5.2, 5.1, col)
        s.txt("Ch 1", 14, 276, p["dim"], 8.8, mono=True)
        s.txt("Ch 6 (Špička -39 dBm)", 120, 276, p["mint"], 9.0, "center", True)
        s.txt("Ch 14", 226, 276, p["dim"], 8.8, "right", mono=True)
        s.navbar(["RET", "Pásmo", "PEAK", "Kanál", "REFRESH"])

    # --- SHEET 02: SÍŤOVÁ DIAGNOSTIKA & WEB OTA (105-108) ---
    elif num == 105:
        s.status_bar()
        s.header("Skener ARP", "192.168.1.x")
        hosts = [
            ("192.168.1.1", "DC:A6:32:14:8B:01", "Brána"),
            ("192.168.1.10", "B8:27:EB:49:12:C4", "Server NAS"),
            ("192.168.1.42", "30:AE:A4:9C:51:08", "ESP32-DIV"),
            ("192.168.1.105", "F0:18:98:77:2E:19", "Stanice"),
            ("192.168.1.254", "74:83:C2:0A:44:FE", "Přepínač"),
        ]
        for i, (ip, mac, role) in enumerate(hosts):
            y = 53 + i * 46
            s.rrect(8, y, 224, 41, 8, p["focus"] if i == 2 else p["fg"], p["accent"] if i == 2 else p["line"])
            s.txt(ip, 16, y + 14, p["accent"] if i == 2 else p["text"], 10.5, "left", True, mono=True)
            s.txt(role, 224, y + 14, p["blue"], 9.2, "right", True)
            s.txt(mac, 16, y + 29, p["dim"], 9.0, mono=True)
        s.navbar(["RET", "DOWN", "Ping", "UP", "REFRESH"])

    elif num == 106:
        s.status_bar()
        s.header("Skener WPS", "3 body")
        wps = [
            ("TP-Link_WPS_4F", "-49 dBm", "Ch 6  •  WPS 2.0  •  PBC"),
            ("ASUS_Home_AX", "-61 dBm", "Ch 11 •  WPS 2.0  •  Aktivní"),
            ("Zyxel_O2_Domov", "-71 dBm", "Ch 1  •  WPS 1.0  •  Uzamčeno"),
        ]
        for i, (nm, rs, dt) in enumerate(wps):
            y = 55 + i * 54
            s.rrect(8, y, 224, 47, 8, p["focus"] if i == 0 else p["fg"], p["accent"] if i == 0 else p["line"])
            s.txt(nm, 16, y + 15, p["text"], 10.8, "left", True)
            s.txt(rs, 224, y + 15, p["mint"], 9.8, "right", True, mono=True)
            s.txt(dt, 16, y + 33, p["blue"] if i < 2 else p["amber"], 9.0)
        s.rrect(8, 224, 224, 52, 8, p["bar"], p["hair"])
        s.txt("Souhrn zabezpečení", 16, 239, p["blue"], 9.2, "left", True)
        s.txt("2 sítě s otevřeným WPS • 1 uzamčená", 16, 258, p["dim"], 9.2)
        s.navbar(["RET", "DOWN", "Detail", "UP", "REFRESH"])

    elif num == 107:
        s.status_bar()
        s.header("Detail přístupového bodu", "Ch 06")
        s.rrect(8, 54, 224, 152, 9, p["fg"], p["line"])
        s.txt("Kavárna_Praha_5G", 16, 72, p["accent"], 12.2, "left", True)
        rows = [
            ("BSSID", "A4:2B:B0:91:4E:12"),
            ("Síla signálu", "-44 dBm (Kvalita 94 %)"),
            ("Zabezpečení", "WPA2-PSK (CCMP)"),
            ("Frekvence", "2437 MHz (Kanál 6)"),
            ("Šířka pásma", "HT20 / 802.11n"),
        ]
        for i, (k, v) in enumerate(rows):
            yy = 96 + i * 21
            s.txt(k, 16, yy, p["dim"], 9.3)
            s.txt(v, 224, yy, p["text"], 9.5, "right", True, mono=(i == 0))
        s.rrect(8, 216, 224, 60, 8, p["bar"], p["line"])
        s.txt("Stabilita RSSI (30 s)", 16, 230, p["blue"], 9.0, "left", True)
        pts = [(s._s(16 + i * 5.2), s._s(254 + math.sin(i * 0.4) * 5)) for i in range(40)]
        s.d.line(pts, fill=p["mint"], width=s._s(1.6))
        s.navbar(["RET", "LEFT", "Uložit", "RIGHT", "REFRESH"])

    elif num == 108:
        s.status_bar()
        s.header("Webová aktualizace", "OTA")
        s.rrect(8, 54, 224, 224, 9, p["fg"], p["line"])
        s.txt("Lokální HTTP server", 16, 73, p["blue"], 10.5, "left", True)
        s.txt("IP adresa:   192.168.1.42", 16, 95, p["text"], 10.2, mono=True)
        s.txt("Adresa URL:  http://esp32.local", 16, 114, p["dim"], 9.4, mono=True)
        s.rrect(16, 134, 208, 48, 8, p["bar"], p["accent"], 1.5)
        s.txt("Jednorázový PIN", 26, 158, p["dim"], 10.0)
        s.txt("482 917", 214, 158, p["accent"], 15.0, "right", True, mono=True)
        s.txt("• Ověření 6místného PINu na serveru", 16, 204, p["text"], 9.3)
        s.txt("• Offline HTML5 rozhraní bez CDN", 16, 223, p["text"], 9.3)
        s.txt("• Kontrola velikosti a součtu obrazu", 16, 242, p["mint"], 9.3, "left", True)
        s.navbar(["RET", None, "Nový PIN", None, "REFRESH"])

    # --- SHEET 03: BLUETOOTH & HID DUCKY (109-112) ---
    elif num == 109:
        s.submenu_list("Bluetooth", "BLE 5.0", [
            "Skener zařízení BLE",
            "Monitor majáků iBeacon",
            "Analyzátor služeb GATT",
            "USB / BLE HID Ducky",
            "Dotykový Makro panel 3×3",
            "Statistika reklamních rámců",
        ], 3, "bt", p["blue"])

    elif num == 110:
        s.status_bar()
        s.header("Skener BLE", "6 zařízení")
        devs = [
            ("MX Keys Mini", "-47 dBm", "HID 0x1812 • Náhodná MAC"),
            ("AirTag_Klíče", "-58 dBm", "Apple FindMy • 2,4 s"),
            ("Garmin Fenix 7", "-62 dBm", "HRS 0x180D • Připojitelné"),
            ("Čidlo_Teplota_02", "-70 dBm", "Env 0x181A • 22,4 °C"),
            ("Sluchátka_BT", "-79 dBm", "Audio LE • Neaktivní"),
        ]
        for i, (nm, rs, dt) in enumerate(devs):
            y = 53 + i * 46
            s.rrect(8, y, 224, 41, 8, p["focus"] if i == 0 else p["fg"], p["accent"] if i == 0 else p["line"])
            s.txt(nm, 16, y + 14, p["accent"] if i == 0 else p["text"], 10.6, "left", True)
            s.txt(rs, 224, y + 14, p["blue"], 9.8, "right", True, mono=True)
            s.txt(dt, 16, y + 29, p["dim"], 8.8)
        s.navbar(["RET", "DOWN", "GATT", "UP", "REFRESH"])

    elif num == 111:
        s.status_bar()
        s.header("HID Ducky", "USB + BLE")
        s.rrect(8, 52, 224, 44, 8, p["fg"], p["line"])
        s.circle(21, 74, 4.5, fill=p["mint"])
        s.txt("USB-OTG HID Klávesnice (< 1 ms)", 33, 66, p["blue"], 9.8, "left", True)
        s.txt("Přepínání režimu USB / Bluetooth LE", 33, 82, p["dim"], 8.8)
        s.rrect(8, 104, 224, 54, 8, p["focus"], p["accent"], 1.5)
        s.txt("Rozložení klávesnice (1 / 35)", 16, 117, p["blue"], 9.2, "left", True)
        s.txt("‹", 18, 139, p["accent"], 15, "center", True)
        s.txt("Čeština (QWERTZ) [CS]", 120, 139, p["text"], 11.0, "center", True)
        s.txt("›", 222, 139, p["accent"], 15, "center", True)
        s.rrect(8, 166, 224, 116, 8, p["bar"], p["line"])
        s.txt("/ducky/test_diakritiky.duck", 16, 181, p["amber"], 9.4, "left", True, mono=True)
        for i, ln in enumerate(["DUCKY_LANG CS", "DELAY 250", "STRING Příliš žluťoučký kůň", "STRINGLN @#$& 123!", "✓ Dead-key ˇ/´/° + AltGr aktivní"]):
            s.txt(ln, 16, 200 + i * 16, p["mint"] if i == 4 else p["text"], 9.1, mono=(i < 4))
        s.navbar(["RET", "LEFT", "Spustit", "RIGHT", "FOLDER"])

    elif num == 112:
        s.status_bar()
        s.header("Průběh skriptu", "78 %")
        s.rrect(8, 56, 224, 92, 9, p["fg"], p["accent"], 1.4)
        s.txt("test_diakritiky.duck", 16, 74, p["accent"], 11.2, "left", True, mono=True)
        s.txt("Řádek 14 / 18  •  Rozložení CS-QWERTZ", 16, 94, p["dim"], 9.2)
        s.rrect(16, 114, 208, 10, 5, p["line"])
        s.rrect(16, 114, 162, 10, 5, p["accent"])
        s.txt("Odesláno: 142 znaků (0 chyb)", 16, 136, p["mint"], 9.2, "left", True)
        s.rrect(8, 158, 224, 82, 8, p["bar"], p["line"])
        s.txt("Poslední HID sekvence", 16, 173, p["blue"], 9.2, "left", True)
        s.txt("[Ř → DEAD(ˇ) + R]   [ů → KEY_SEMICOL]", 16, 194, p["text"], 8.9, mono=True)
        s.txt("[@ → AltGr + V]     [# → AltGr + X]", 16, 214, p["text"], 8.9, mono=True)
        s.rrect(8, 250, 224, 30, 7, p["coral"])
        s.txt("Zastavit provádění (SELECT)", 120, 265, p["on_acc"], 10.2, "center", True)
        s.navbar(["RET", None, "X", None, None])

    # --- SHEET 04: MAKRO PANEL & 2,4 GHz nRF24 (113-116) ---
    elif num == 113:
        s.status_bar()
        s.header("Makro panel", "USB•CS")
        tiles = [
            ("Kopírovat", "CTRL+C", p["mint"]), ("Vložit", "CTRL+V", p["blue"]), ("Zpět", "CTRL+Z", p["violet"]),
            ("Terminál", "GUI+R", p["amber"]), ("Zamknout", "GUI+L", p["coral"]), ("Úlohy", "C+S+ESC", p["blue"]),
            ("Výřez", "GUI+S+S", p["mint"]), ("Ztlumit", "MEDIA", p["pink"]), ("Podpis", "UTF-8", p["amber"]),
        ]
        for i, (lbl, sub, tc) in enumerate(tiles):
            col, row = i % 3, i // 3
            x, y = 9 + col * 75, 52 + row * 69
            s.rrect(x, y, 71, 62, 8, p["focus"] if i == 0 else p["fg"], p["accent"] if i == 0 else p["line"], 1.5 if i == 0 else 1)
            s.rect(x + 25, y + 8, 21, 2, tc)
            s.txt(lbl, x + 35.5, y + 27, p["text"], 10.2, "center", True)
            s.txt(sub, x + 35.5, y + 46, p["dim"], 8.6, "center", mono=True)
        s.txt("USB-HID [CS] → Kopírovat (CTRL+C)", 120, 274, p["mint"], 9.2, "center", True)
        s.navbar(["RET", "USB/BLE", "OK", "CS", "FOLDER"])

    elif num == 114:
        s.submenu_list("2,4 GHz (nRF24)", "3 rádia", [
            "Spektrální analyzátor 128 kanálů",
            "Termální spektrogram 2,4 GHz",
            "Monitor vytížení pásem ISM",
            "Diagnostika modulů NRF 1 / 2 / 3",
            "Kalibrace výkonu PA / LNA",
        ], 0, "pulse", p["violet"])

    elif num == 115:
        s.status_bar()
        s.header("Spektrum 2,4 GHz", "128 ch")
        s.rrect(8, 52, 224, 152, 8, p["bar"], p["line"])
        for ch in range(52):
            v = 86 * math.exp(-((ch - 11) / 4.8) ** 2) + 96 * math.exp(-((ch - 27) / 5.0) ** 2) + (28 if ch % 11 == 0 else 4)
            h = min(116, max(3, int(v)))
            col = p["violet"] if h > 72 else (p["blue"] if h > 36 else p["mint"])
            s.rect(14 + ch * 4.1, 186 - h, 3.0, h, col)
        s.txt("2400", 14, 196, p["dim"], 8.4, mono=True)
        s.txt("2442 MHz", 120, 196, p["dim"], 8.4, "center", mono=True)
        s.txt("2525", 226, 196, p["dim"], 8.4, "right", mono=True)
        s.rrect(8, 212, 224, 66, 8, p["fg"], p["line"])
        s.txt("Aktivní moduly SPI", 16, 228, p["blue"], 9.4, "left", True)
        s.txt("NRF #1 (CE 16) • NRF #2 (CE 22) • NRF #3", 16, 247, p["text"], 9.1)
        s.txt("Rychlost skenu: 240 přehledů / s", 16, 264, p["mint"], 9.0, "left", True)
        s.navbar(["RET", "Pásmo", "PEAK", "NRF", "REFRESH"])

    elif num == 116:
        s.status_bar()
        s.header("Nastavení NRF", "3 / 3 OK")
        cards = [
            ("Modul NRF24 #1 (PA+LNA)", "GPIO CE 16 / CSN 17", "Výkon: MAX (0 dBm)", True),
            ("Modul NRF24 #2 (SMD)", "GPIO CE 22 / CSN 27", "Výkon: HIGH (-6 dBm)", True),
            ("Modul NRF24 #3 (Ext.)", "GPIO CE 15 / CSN 04", "Výkon: HIGH (-6 dBm)", True),
        ]
        for i, (nm, pin, pw, ok) in enumerate(cards):
            y = 54 + i * 62
            s.rrect(8, y, 224, 55, 8, p["focus"] if i == 0 else p["fg"], p["accent"] if i == 0 else p["line"])
            s.txt(nm, 16, y + 14, p["accent"] if i == 0 else p["text"], 10.2, "left", True)
            s.txt("AKTIVNÍ", 224, y + 14, p["mint"], 8.6, "right", True, mono=True)
            s.txt(pin, 16, y + 31, p["dim"], 8.8, mono=True)
            s.txt(pw, 16, y + 45, p["blue"], 8.8)
        s.rrect(8, 246, 224, 32, 7, p["accent"])
        s.txt("Ověřit komunikaci SPI všech rádií", 120, 262, p["on_acc"], 10.0, "center", True)
        s.navbar(["RET", "DOWN", "OK", "UP", "REFRESH"])

    # --- SHEET 05: SUB-GHz CC1101 & SPEKTROGRAM (117-120) ---
    elif num == 117:
        s.submenu_list("SubGHz (CC1101)", "433,92", [
            "Termální RF spektrogram",
            "Logický analyzátor pulzů (.sub)",
            "Záznam surového signálu RAW",
            "Uložené profily na kartě SD",
            "Nastavení frekvence a modulace",
        ], 0, "subghz", p["pink"])

    elif num == 118:
        s.status_bar()
        s.header("RF spektrogram", "433,92")
        s.rrect(8, 50, 224, 56, 7, p["bar"], p["line"])
        pts = []
        for i in range(44):
            v = 82 * math.exp(-((i - 21) / 2.6) ** 2) + ((i * 11) % 12)
            x = 13 + (i * 214) / 43
            y = 101 - min(45, v * 0.48)
            pts.append((s._s(x), s._s(y)))
            s.rect(x - 0.5, max(54, y - 5), 2, 2, p["amber"])
        s.d.line(pts, fill=p["accent"], width=s._s(1.6))
        s.rrect(8, 112, 224, 150, 7, "#060A12", p["line"])
        for r in range(30):
            for c in range(44):
                burst = 88 * math.exp(-((c - 21) / 2.5) ** 2) if (r % 6 < 4) else 14
                v = burst + ((r * 7 + c * 13) % 13)
                col = "#F87171" if v > 74 else ("#FBBF24" if v > 50 else ("#3CE8B5" if v > 26 else ("#38BDF8" if v > 14 else "#0D1A2D")))
                s.rect(13 + c * (214 / 44), 116 + r * (142 / 30), 5.2, 4.9, col)
        s.txt("433,42", 12, 276, p["dim"], 8.6, mono=True)
        s.txt("433,92 MHz  •  -36 dBm", 120, 276, p["mint"], 9.2, "center", True)
        s.txt("434,42", 228, 276, p["dim"], 8.6, "right", mono=True)
        s.navbar(["RET", "Pásmo", "PEAK", "Pulzy", "RIGHT"])

    elif num == 119:
        s.status_bar()
        s.header("Uložené profily", "4 / 4", folder=True, refresh=True)
        subs = [
            ("1. Brána_Sever.sub", "433,92 MHz • RAW"),
            ("2. Garáž_Domov.sub", "433,92 MHz • 12-bit"),
            ("3. Zásuvka_01.sub", "433,92 MHz • OOK"),
            ("4. Meteostanice.sub", "868,35 MHz • FSK"),
        ]
        for i, (nm, mt) in enumerate(subs):
            y = 54 + i * 33
            sel = i == 0
            if sel:
                s.rrect(8, y, 224, 29, 8, p["focus"], p["accent"], 1.4)
            else:
                s.rect(12, y + 30, 216, 0.8, p["hair"])
            s.txt(nm, 16, y + 14.5, p["accent"] if sel else p["text"], 10.2, "left", sel)
            s.txt(mt.split("•")[1].strip(), 224, y + 14.5, p["dim"], 9.0, "right", mono=True)
        s.rrect(8, 194, 224, 86, 8, p["fg"], p["line"])
        s.txt("Parametry souboru .sub", 16, 209, p["blue"], 9.2, "left", True)
        s.txt("Frekvence: 433,92 MHz   Modulace: AM650", 16, 228, p["text"], 9.2)
        s.txt("Vzorků RAW: 256 hran    Otisk: 8A1F", 16, 246, p["dim"], 9.0, mono=True)
        s.txt("Zdroj: /subghz/Brana_Sever.sub", 16, 264, p["mint"], 9.0, mono=True)
        s.navbar(["RET", "DOWN", "Pulzy", "UP", "FOLDER"])

    elif num == 120:
        s.status_bar()
        s.header("Detail záznamu", "AM650")
        s.rrect(8, 54, 224, 140, 9, p["fg"], p["line"])
        rows = [
            ("Název", "Brána_Sever.sub"),
            ("Pásmo", "433,920 MHz (CC1101)"),
            ("Filtr přijímače", "650 kHz OOK / ASK"),
            ("Základní perioda", "Te = 352 µs"),
            ("Kontrola souboru", "Flipper SubGhz RAW v1 ✓"),
        ]
        for i, (k, v) in enumerate(rows):
            yy = 73 + i * 24
            s.txt(k, 16, yy, p["dim"], 9.4)
            s.txt(v, 224, yy, p["accent"] if i == 4 else p["text"], 9.6, "right", True)
        s.rrect(8, 204, 108, 32, 7, p["accent"])
        s.txt("Otevřít v lupě", 62, 220, p["on_acc"], 10.0, "center", True)
        s.rrect(124, 204, 108, 32, 7, p["fg"], p["line"])
        s.txt("Přejmenovat", 178, 220, p["text"], 10.0, "center", True)
        s.rrect(8, 246, 224, 32, 7, p["fg"], p["coral"])
        s.txt("Odstranit záznam z karty SD", 120, 262, p["coral"], 10.0, "center", True)
        s.navbar(["RET", "LEFT", "OK", "RIGHT", "FOLDER"])

    # --- SHEET 06: ANALYZÁTOR PULZŮ & UČÍCÍ SE IR (121-124) ---
    elif num == 121:
        s.status_bar()
        s.header("Analyzátor pulzů", "Lupa 4x")
        s.rrect(8, 52, 224, 92, 8, p["bar"], p["line"])
        pulses = [22, 10, 10, 22, 22, 10, 10, 22, 10, 22, 22, 10, 10]
        cx = 14
        pts = [(s._s(14), s._s(124))]
        high = True
        for w in pulses:
            yy = 70 if high else 124
            pts.append((s._s(cx), s._s(yy)))
            cx = min(226, cx + w)
            pts.append((s._s(cx), s._s(yy)))
            high = not high
        s.d.line(pts, fill=p["accent"], width=s._s(1.7))
        s.rrect(8, 152, 224, 80, 8, p["fg"], p["line"])
        s.txt("Měření časování OOK", 16, 167, p["blue"], 9.4, "left", True)
        s.txt("Frekvence: 433,92 MHz  •  64 hran", 16, 185, p["text"], 9.8, "left", True)
        s.txt("Te: 350 µs  •  Rychlost: 1 428 Bd  •  38 %", 16, 203, p["dim"], 9.0)
        s.txt("✓ Shoda časování: PWM / Princeton 24-bit", 16, 220, p["mint"], 9.0, "left", True)
        s.rrect(8, 242, 108, 30, 7, p["accent"])
        s.txt("Uložit .sub", 62, 257, p["on_acc"], 10.2, "center", True)
        s.rrect(124, 242, 108, 30, 7, p["fg"], p["line"])
        s.txt("Načíst .sub", 178, 257, p["text"], 10.2, "center", True)
        s.navbar(["RET", "Lupa", "REFRESH", "Spektr.", "FOLDER"])

    elif num == 122:
        s.status_bar()
        s.header("Záznam IR signálu", "38 kHz")
        s.rrect(8, 52, 224, 68, 8, p["fg"], p["accent"], 1.4)
        s.txt("Zachycený rámec NEC 32-bit", 16, 68, p["blue"], 9.6, "left", True)
        s.txt("Kód: 0x20DF10EF   Adresa: 0x04", 16, 87, p["text"], 10.2, "left", True, mono=True)
        s.txt("Délka dávky: 67 hran • Aktivní LOW OK", 16, 105, p["mint"], 9.0)
        s.rrect(8, 128, 224, 96, 8, p["bar"], p["line"])
        s.txt("Živý IR osciloskop (GPIO 14)", 16, 142, p["dim"], 8.8)
        pts = [(s._s(14), s._s(204))]
        cx = 14
        for i, w in enumerate([28, 14, 7, 7, 7, 15, 7, 7, 7, 15, 7, 15, 7, 7, 7, 15, 7, 24]):
            yy = 160 if i % 2 == 0 else 204
            pts.append((s._s(cx), s._s(yy)))
            cx = min(226, cx + w)
            pts.append((s._s(cx), s._s(yy)))
        s.d.line(pts, fill=p["amber"], width=s._s(1.7))
        s.rrect(8, 236, 108, 34, 7, p["accent"])
        s.txt("Uložit do .ir", 62, 253, p["on_acc"], 10.2, "center", True)
        s.rrect(124, 236, 108, 34, 7, p["fg"], p["line"])
        s.txt("Odeslat test", 178, 253, p["text"], 10.2, "center", True)
        s.navbar(["RET", None, "Uložit", None, "REFRESH"])

    elif num in (123, 124):
        learn = num == 124
        s.status_bar()
        s.header("Učící se ovladač", "UČENÍ*" if learn else "VYSÍLÁNÍ")
        s.rrect(8, 50, 224, 24, 7, p["fg"], p["line"])
        s.txt("‹   Obývák — TV + Audio (1 / 4)   ›", 120, 62, p["blue"], 9.6, "center", True)
        keys = ["PWR", "MUTE", "VSTUP", "VOL+", "CH+", "MENU", "VOL-", "CH-", "OK", "PŘED", "DOMŮ", "DALŠÍ"]
        learned = {0, 1, 3, 4, 6, 7, 8}
        for i, k in enumerate(keys):
            col, row = i % 3, i // 3
            x, y = 8 + col * 75, 80 + row * 47
            has = i in learned
            foc = learn and i == 2
            s.rrect(x, y, 71, 41, 8, p["focus"] if (learn or foc) else p["fg"], p["amber"] if foc else (p["accent"] if has else p["line"]), 1.6 if foc else 1)
            if has:
                s.circle(x + 61, y + 9, 2.4, fill=p["coral"] if i == 0 else p["mint"])
            s.txt(k, x + 35.5, y + 21, p["coral"] if i == 0 else (p["amber"] if foc else (p["text"] if has else p["dim"])), 10.0, "center", True)
        msg = "Namiřte ovladač a stiskněte VSTUP…" if learn else "✓ Připraveno 7 naučených tlačítek (.ir)"
        s.txt(msg, 120, 276, p["amber"] if learn else p["mint"], 9.0, "center", True)
        s.navbar(["RET", "Místn.", "HOTOVO" if learn else "UČIT", "Kruh", "FOLDER"])

    # --- SHEET 07: RFID / NFC PN532 (125-128) ---
    elif num == 125:
        s.submenu_list("RFID / NFC", "13,56 MHz", [
            "Čtečka karet ISO14443A",
            "NDEF & QR NFC Studio",
            "Výpis stránek paměti NTAG",
            "Uložené karty na SD (.nfc)",
            "Diagnostika čipu PN532",
        ], 0, "nfc", p["blue"])

    elif num == 126:
        s.status_bar()
        s.header("Čtečka karet", "PN532")
        s.rrect(8, 56, 224, 150, 10, p["fg"], p["line"])
        s.circle(120, 114, 34, fill=p["bar"], outline=p["blue"], width=1.4)
        s.circle(120, 114, 23, fill=None, outline=p["hair"], width=1.0)
        s.icon("nfc", 120, 114, p["blue"], 1.15)
        s.txt("Přiložte kartu nebo tag k anténě", 120, 168, p["text"], 10.5, "center", True)
        s.txt("ISO14443A • MIFARE • NTAG213/215/216", 120, 187, p["dim"], 8.8, "center")
        s.rrect(8, 216, 224, 62, 8, p["bar"], p["hair"])
        s.txt("Stav modulu SPI (GPIO 5)", 16, 233, p["blue"], 9.2, "left", True)
        s.txt("Firmware PN532 v1.6 • Okamžitý návrat Zpět", 16, 253, p["mint"], 9.0)
        s.navbar(["RET", "NDEF", "Sken", "Uložené", "FOLDER"])

    elif num == 127:
        s.status_bar()
        s.header("Čtečka karet", "NTAG215")
        s.rrect(8, 52, 224, 58, 9, p["focus"], p["accent"], 1.5)
        s.icon("nfc", 28, 81, p["accent"], 1.05)
        s.txt("Tag detekován (7-byte UID)", 50, 70, p["accent"], 11.0, "left", True)
        s.txt("04 : A2 : 91 : 7C : 3E : 61 : 80", 50, 90, p["text"], 9.8, "left", True, mono=True)
        s.rrect(8, 118, 224, 114, 9, p["fg"], p["line"])
        rows = [
            ("Typ čipu", "NXP NTAG215 (504 B NDEF)"),
            ("ATQA / SAK", "00 44  /  00"),
            ("Přečteno stránek", "135 / 135 (kompletní)"),
            ("Záznam NDEF", "URL (https://github.com/…)"),
        ]
        for i, (k, v) in enumerate(rows):
            yy = 136 + i * 23
            s.txt(k, 16, yy, p["dim"], 9.2)
            s.txt(v, 224, yy, p["mint"] if i == 2 else p["text"], 9.3, "right", True)
        s.rrect(8, 242, 108, 32, 7, p["accent"])
        s.txt("Uložit .nfc", 62, 258, p["on_acc"], 10.2, "center", True)
        s.rrect(124, 242, 108, 32, 7, p["fg"], p["line"])
        s.txt("NDEF Studio", 178, 258, p["text"], 10.2, "center", True)
        s.navbar(["RET", "Výpis", "Uložit", "QR kód", "REFRESH"])

    elif num == 128:
        s.status_bar()
        s.header("Výpis paměti", "Str. 0–134")
        s.rrect(8, 52, 224, 226, 8, p["bar"], p["line"])
        s.txt("STR   HEX DATA (4 B)      ASCII", 16, 68, p["blue"], 9.0, "left", True, mono=True)
        s.rect(14, 78, 212, 0.8, p["hair"])
        dump = [
            ("P004", "03 29 D1 01", ". ) . ."),
            ("P005", "25 55 04 67", "% U . g"),
            ("P006", "69 74 68 75", "i t h u"),
            ("P007", "62 2E 63 6F", "b . c o"),
            ("P008", "6D 2F 4B 2D", "m / K -"),
            ("P009", "53 70 61 64", "S p a d"),
            ("P064", "54 02 63 73", "T . c s"),
            ("P129", "4D 4B 56 32", "M K V 2"),
            ("P134", "00 00 00 BD", ". . . ."),
        ]
        for i, (pg, hx, asc) in enumerate(dump):
            yy = 92 + i * 20
            s.txt(pg, 16, yy, p["amber"], 9.2, "left", True, mono=True)
            s.txt(hx, 64, yy, p["text"], 9.2, mono=True)
            s.txt(asc, 168, yy, p["mint"], 9.2, mono=True)
        s.navbar(["RET", "DOWN", "Uložit", "UP", "NDEF"])

    # --- SHEET 08: NDEF & QR NFC STUDIO (129-132) ---
    elif num == 129:
        s.status_bar()
        s.header("NDEF a QR studio", "Vizitka")
        s.rrect(8, 52, 224, 92, 9, p["fg"], p["accent"], 1.4)
        s.txt("Vizitka vCard 3.0 (UTF-8)", 16, 68, p["blue"], 10.2, "left", True)
        s.txt("UID: 04:A2:91:7C:3E:61:80 • NTAG215", 16, 85, p["dim"], 8.8, mono=True)
        s.txt("Ing. Jan Novák • +420 777 123 456", 16, 106, p["text"], 10.2, "left", True)
        s.txt("jan.novak@mksignal.cz", 16, 125, p["mint"], 9.4)
        btns = [("Přečíst tag", True), ("Zapsat NDEF", False), ("Změnit typ", False), ("Zobrazit QR", True), ("Uložit .nfc", False), ("Načíst .nfc", False)]
        for i, (lbl, pri) in enumerate(btns):
            x, y = 8 + (i % 2) * 115, 154 + (i // 2) * 43
            s.rrect(x, y, 109, 35, 7, p["accent"] if pri else p["fg"], None if pri else p["line"])
            s.txt(lbl, x + 54.5, y + 17.5, p["on_acc"] if pri else p["text"], 9.6, "center", True)
        s.navbar(["RET", "Typ", "QR kód", "FOLDER", "RIGHT"])

    elif num == 130:
        s.status_bar()
        s.header("QR kód záznamu", "v3 ECC-M")
        s.mini_qr(120, 148, 166, "https://github.com/K-Spade/ESP32-DIV")
        s.txt("github.com/K-Spade/ESP32-DIV", 120, 250, p["text"], 9.8, "center", True)
        s.txt("Naskenujte fotoaparátem telefonu", 120, 269, p["mint"], 9.0, "center")
        s.navbar(["RET", "LEFT", "Zavřít", "RIGHT", "Uložit"])

    elif num == 131:
        s.status_bar()
        s.header("Wi-Fi NFC tag", "WPA2")
        s.rrect(8, 54, 224, 134, 9, p["fg"], p["line"])
        s.txt("application/vnd.wfa.wsc", 16, 71, p["blue"], 9.5, "left", True, mono=True)
        s.txt("Název sítě (SSID)", 16, 93, p["dim"], 9.0)
        s.txt("MK_SIGNAL_LAB", 16, 110, p["text"], 11.0, "left", True)
        s.txt("Ověření a šifrování", 16, 135, p["dim"], 9.0)
        s.txt("WPA2-Personal / AES  •  76 B NDEF", 16, 152, p["mint"], 9.6, "left", True)
        s.txt("Přiložením telefonu se síť spáruje", 16, 173, p["dim"], 8.8)
        s.rrect(8, 198, 224, 34, 8, p["accent"])
        s.txt("Zapsat konfiguraci na NTAG", 120, 215, p["on_acc"], 10.4, "center", True)
        s.rrect(8, 240, 224, 34, 8, p["fg"], p["line"])
        s.txt("Zobrazit párovací Wi-Fi QR kód", 120, 257, p["text"], 10.2, "center", True)
        s.navbar(["RET", "Upravit", "Zapsat", "QR kód", "FOLDER"])

    elif num == 132:
        s.status_bar()
        s.header("Knihovna .nfc", "5 karet", folder=True, refresh=True)
        files = [
            ("vizitka_novak.nfc", "NTAG215 • 540 B"),
            ("wifi_laborator.nfc", "NTAG213 • 180 B"),
            ("pristup_dilna.nfc", "MIFARE 1K • 1 KB"),
            ("odkaz_projekt.nfc", "NTAG215 • 540 B"),
            ("rezerva_tag05.nfc", "NTAG216 • 924 B"),
        ]
        for i, (fn, mt) in enumerate(files):
            y = 54 + i * 44
            sel = i == 0
            s.rrect(8, y, 224, 38, 8, p["focus"] if sel else p["fg"], p["accent"] if sel else p["line"])
            s.icon("nfc", 24, y + 19, p["accent"] if sel else p["blue"], 0.78)
            s.txt(fn, 42, y + 13, p["accent"] if sel else p["text"], 10.2, "left", True)
            s.txt(mt + "  •  Flipper v4", 42, y + 27, p["dim"], 8.7)
        s.navbar(["RET", "DOWN", "Otevřít", "UP", "QR kód"])

    # --- SHEET 09: GPS / GNSS, GPX & KOMPAS (133-136) ---
    elif num == 133:
        s.submenu_list("GPS / GNSS", "FIX 3D", [
            "Družice GNSS a mapa oblohy",
            "Záznamník trasy GPX 1.1",
            "Vektorový 360° kompas k bodu",
            "Správa uložených bodů (.csv)",
            "Synchronizace systémového času RTC",
        ], 1, "gps", p["mint"])

    elif num == 134:
        s.status_bar()
        s.header("GPX záznam trasy", "ZÁZNAM")
        s.rrect(8, 52, 224, 90, 8, p["fg"], p["accent"], 1.4)
        s.txt("50.087512° S,  14.421348° V", 16, 68, p["text"], 10.2, "left", True, mono=True)
        s.txt("Vzdálenost: 3,42 km (248 bodů) • 5,8 km/h", 16, 88, p["mint"], 9.5, "left", True)
        s.txt("Nadmořská výška: 214,6 m  •  RTC UTC ✓", 16, 106, p["dim"], 9.0)
        s.txt("/gps_tracks/trk_20261231_1325.gpx", 16, 125, p["blue"], 8.8, mono=True)
        s.rrect(8, 150, 224, 80, 8, p["bar"], p["line"])
        s.txt("Výškový profil trasy (198–242 m)", 16, 164, p["dim"], 8.8)
        pts = [(s._s(14 + i * 4.9), s._s(214 - math.sin(i * 0.2) * 16 - i * 0.35)) for i in range(44)]
        s.d.line(pts, fill=p["accent"], width=s._s(1.8))
        s.rrect(8, 240, 224, 34, 8, p["coral"])
        s.txt("Zastavit a uzavřít soubor .GPX", 120, 257, p["on_acc"], 10.2, "center", True)
        s.navbar(["RET", "Bod+", "Uložit", "Kompas", "GPS"])

    elif num == 135:
        s.status_bar()
        s.header("Kompas k bodu", "1,42 km")
        s.rrect(8, 50, 224, 24, 7, p["fg"], p["line"])
        s.txt("‹   Praha — Staroměstské nám. (1/3)   ›", 120, 62, p["blue"], 9.4, "center", True)
        cx, cy, r = 120, 152, 58
        s.circle(cx, cy, r, fill=p["bar"], outline=p["line"], width=1.4)
        s.circle(cx, cy, r * 0.65, fill=None, outline=p["hair"], width=1.0)
        s.txt("S", cx, cy - r + 10, p["coral"], 9.8, "center", True)
        s.txt("V", cx + r - 10, cy, p["dim"], 9.2, "center", True)
        s.txt("J", cx, cy + r - 10, p["dim"], 9.2, "center", True)
        s.txt("Z", cx - r + 10, cy, p["dim"], 9.2, "center", True)
        ang = math.radians(122 - 90)
        p1 = (cx + math.cos(ang) * 42, cy + math.sin(ang) * 42)
        p2 = (cx + math.cos(ang + 2.55) * 16, cy + math.sin(ang + 2.55) * 16)
        p3 = (cx + math.cos(ang - 2.55) * 16, cy + math.sin(ang - 2.55) * 16)
        s.d.polygon([(s._s(a), s._s(b)) for a, b in (p1, p2, p3)], fill=p["accent"])
        s.circle(cx, cy, 4, fill=p["text"])
        s.txt("Azimut cíle: 122° (JV)  •  Kurz: 118°", 120, 226, p["mint"], 9.8, "center", True)
        s.rrect(8, 244, 224, 30, 7, p["fg"], p["accent"])
        s.txt("+ Uložit aktuální polohu jako bod", 120, 259, p["accent"], 9.8, "center", True)
        s.navbar(["RET", "LEFT", "GPX", "RIGHT", "GPS"])

    elif num == 136:
        s.status_bar()
        s.header("Uložené body", "4 body", folder=True)
        wps = [
            ("Praha — Centrum", "50.0875° S, 14.4213° V", "1,42 km"),
            ("Základna Poberouní", "49.9632° S, 14.0721° V", "28,4 km"),
            ("Rozhledna Děvín", "50.0441° S, 14.4032° V", "4,85 km"),
            ("Měřicí bod B2", "50.0912° S, 14.4350° V", "640 m"),
        ]
        for i, (nm, co, ds) in enumerate(wps):
            y = 54 + i * 54
            sel = i == 0
            s.rrect(8, y, 224, 47, 8, p["focus"] if sel else p["fg"], p["accent"] if sel else p["line"])
            s.txt(nm, 16, y + 15, p["accent"] if sel else p["text"], 10.5, "left", True)
            s.txt(ds, 224, y + 15, p["mint"], 9.8, "right", True, mono=True)
            s.txt(co, 16, y + 32, p["dim"], 8.8, mono=True)
        s.navbar(["RET", "DOWN", "Navigovat", "UP", "Nový"])

    # --- SHEET 10: WEB/USB SD DISK & SPRÁVA NAPÁJENÍ (137-140) ---
    elif num == 137:
        s.status_bar()
        s.header("Web/USB SD disk", "Wi-Fi")
        s.rrect(8, 50, 109, 21, 10.5, p["accent"])
        s.txt("Webový SD server", 62.5, 60.5, p["on_acc"], 9.2, "center", True)
        s.rrect(123, 50, 109, 21, 10.5, p["fg"], p["line"])
        s.txt("USB Mass Storage", 177.5, 60.5, p["text"], 9.2, "center")
        s.rrect(8, 78, 224, 136, 9, p["fg"], p["line"])
        s.txt("Přístupový bod pro správu SD", 16, 94, p["blue"], 9.8, "left", True)
        s.txt("SSID:   DIV-SD-2A4F", 16, 113, p["text"], 10.0, "left", True, mono=True)
        s.txt("WPA2:   87412963", 16, 131, p["text"], 10.0, mono=True)
        s.txt("Adresa: http://192.168.4.1", 16, 149, p["accent"], 10.0, "left", True, mono=True)
        s.txt("Jednorázový PIN:  482 917", 16, 171, p["amber"], 10.4, "left", True)
        s.txt("Využito: 412 MB / 15 920 MB (FAT32)", 16, 194, p["dim"], 9.0)
        s.rrect(8, 224, 224, 34, 8, p["accent"])
        s.txt("Zobrazit Wi-Fi QR kód pro telefon", 120, 241, p["on_acc"], 10.2, "center", True)
        s.navbar(["RET", "Režim", "QR kód", "FOLDER", "REFRESH"])

    elif num == 138:
        s.status_bar()
        s.header("Připojení k SD", "WPA2 QR")
        s.mini_qr(120, 148, 162, "WIFI:T:WPA;S:DIV-SD-2A4F;P:87412963;;")
        s.txt("SSID: DIV-SD-2A4F  •  PIN: 482 917", 120, 248, p["mint"], 9.6, "center", True)
        s.txt("Po připojení otevřete 192.168.4.1", 120, 268, p["dim"], 9.0, "center")
        s.navbar(["RET", None, "Zavřít", None, "USB"])

    elif num == 139:
        s.status_bar()
        s.header("Web/USB SD disk", "USB-OTG")
        s.rrect(8, 50, 109, 21, 10.5, p["fg"], p["line"])
        s.txt("Webový SD server", 62.5, 60.5, p["text"], 9.2, "center")
        s.rrect(123, 50, 109, 21, 10.5, p["accent"])
        s.txt("USB Mass Storage", 177.5, 60.5, p["on_acc"], 9.2, "center", True)
        s.rrect(8, 78, 224, 168, 9, p["fg"], p["accent"], 1.4)
        s.txt("TinyUSB Mass Storage (MSC)", 16, 98, p["blue"], 10.2, "left", True)
        s.txt("Stav: Připojeno k počítači ✓", 16, 120, p["mint"], 10.4, "left", True)
        s.txt("Jednotka: MKSIGNAL  DIV_V2_SD", 16, 142, p["text"], 9.5, mono=True)
        s.txt("Přečteno sektorů: 1 428  •  Zápis: 96", 16, 164, p["dim"], 9.2)
        s.txt("• Lokální FatFS bezpečně zaparkován", 16, 194, p["text"], 9.1)
        s.txt("• Automatické připojení SD po návratu", 16, 214, p["mint"], 9.1, "left", True)
        s.navbar(["RET", "Wi-Fi", "Odpojit", None, None])

    elif num == 140:
        s.status_bar(pct=86, chg=False)
        s.header("Baterie a snímek", "4,04 V")
        s.rrect(8, 52, 224, 76, 9, p["fg"], p["line"])
        s.rrect(16, 61, 134, 13, 4, p["bar"], p["line"])
        s.rrect(18, 63, 112, 9, 3, p["mint"])
        s.txt("86 %", 224, 67.5, p["mint"], 10.5, "right", True)
        s.txt("Odhad výdrže: 23 h 25 min (Auto-Dim)", 16, 88, p["text"], 9.4)
        s.txt("Teplota SoC: 38,6 °C  •  Heap: 214 KB", 16, 106, p["dim"], 9.1)
        acts = [
            ("Úspora podsvícení:  1 min", False),
            ("Uložit 24-bit .BMP snímek displeje", True),
            ("Odložený snímek obrazovky (3 s)", False),
            ("Přepnout do Light-Sleep (< 8 mA)", False),
        ]
        for i, (lbl, pri) in enumerate(acts):
            y = 136 + i * 33
            s.rrect(8, y, 224, 28, 7, p["accent"] if pri else p["fg"], None if pri else p["line"])
            s.txt(lbl, 120, y + 14, p["on_acc"] if pri else p["text"], 9.6, "center", True)
        s.txt("Zkratka: podržení LEFT + RIGHT = .BMP", 120, 277, p["blue"], 8.8, "center", True)
        s.navbar(["RET", "Čas", "Snímek", "FOLDER", "Spánek"])

    # --- SHEET 11: 33 SVĚTOVÝCH JAZYKŮ & OBLÍBENÉ (141-144) ---
    elif num == 141:
        s.status_bar()
        s.header("Výběr jazyka", "1 / 4")
        langs = [
            ("CS", "Czech", "Čeština", True), ("SK", "Slovak", "Slovenčina", False),
            ("EN", "English", "English", False), ("DE", "German", "Deutsch", False),
            ("PL", "Polish", "Polski", False), ("FR", "French", "Français", False),
            ("ES", "Spanish", "Español", False), ("IT", "Italian", "Italiano", False),
            ("UK", "Ukrainian", "Українська", False), ("EL", "Greek", "Ελληνικά", False),
        ]
        for slot, (cd, en, nat, act) in enumerate(langs):
            col, row = slot % 2, slot // 2
            x, y = 8 + col * 114, 52 + row * 45
            s.rrect(x, y, 110, 40, 7, p["focus"] if act else p["fg"], p["accent"] if act else p["line"], 1.6 if act else 1)
            s.rrect(x + 5, y + 5, 24, 13, 4, p["accent"] if act else p["bar"])
            s.txt(cd, x + 17, y + 11.5, p["on_acc"] if act else p["dim"], 8.2, "center", True, mono=True)
            s.txt(en, x + 33, y + 11.5, p["dim"], 8.3)
            s.txt(nat, x + 7, y + 28.5, p["accent"] if act else p["text"], 10.6, "left", True, 96)
        s.rrect(8, 283, 68, 27, 7, p["fg"], p["line"])
        s.txt("‹ Předch.", 42, 296.5, p["text"], 9.5, "center", True)
        s.rrect(86, 283, 68, 27, 7, p["fg"], p["line"])
        s.txt("Zpět", 120, 296.5, p["text"], 9.5, "center", True)
        s.rrect(164, 283, 68, 27, 7, p["accent"])
        s.txt("Další ›", 198, 296.5, p["on_acc"], 9.5, "center", True)

    elif num == 142:
        s.status_bar()
        s.header("Výběr jazyka", "4 / 4")
        langs = [
            ("JA", "Japanese", "日本語", False), ("KO", "Korean", "한국어", False),
            ("ZH", "Chinese", "简体中文", False), ("TW", "Trad. CN", "繁體中文", False),
            ("HI", "Hindi", "हिन्दी", False), ("AR", "Arabic RTL", "العربية", True),
            ("VI", "Vietnamese", "Tiếng Việt", False), ("TR", "Turkish", "Türkçe", False),
        ]
        for slot, (cd, en, nat, act) in enumerate(langs):
            col, row = slot % 2, slot // 2
            x, y = 8 + col * 114, 52 + row * 45
            s.rrect(x, y, 110, 40, 7, p["focus"] if act else p["fg"], p["accent"] if act else p["line"], 1.6 if act else 1)
            s.rrect(x + 5, y + 5, 24, 13, 4, p["accent"] if act else p["bar"])
            s.txt(cd, x + 17, y + 11.5, p["on_acc"] if act else p["dim"], 8.2, "center", True, mono=True)
            s.txt(en, x + 33, y + 11.5, p["dim"], 8.3)
            s.txt(nat, x + 7, y + 28.5, p["accent"] if act else p["text"], 10.6, "left", True, 96)
        s.rrect(8, 238, 224, 36, 7, p["bar"], p["hair"])
        s.txt("2-bpp vyhlazený GlyphAtlas • 19 074 překladů", 120, 256, p["mint"], 8.9, "center", True)
        s.rrect(8, 283, 108, 27, 7, p["fg"], p["line"])
        s.txt("‹ Předchozí", 62, 296.5, p["text"], 9.5, "center", True)
        s.rrect(124, 283, 108, 27, 7, p["accent"])
        s.txt("Potvrdit (AR)", 178, 296.5, p["on_acc"], 9.5, "center", True)

    elif num == 143:
        s.status_bar()
        s.header("Oblíbené", "7 / 7")
        favs = [
            ("RF spektrogram", "315/433/868 MHz + 2,4 GHz", p["mint"]),
            ("Univerzální IR ovladač", "Kruhový D-pad • Flipper .ir", p["amber"]),
            ("Družice GNSS", "Mapa oblohy • SNR • FIX 3D", p["blue"]),
            ("NDEF a QR studio", "Vizitky / Wi-Fi / URL • QR", p["violet"]),
            ("Analyzátor pulzů", "Logický osciloskop OOK", p["pink"]),
            ("Makro panel 3×3", "USB-OTG & BLE klávesnice", p["amber"]),
            ("Web/USB SD disk", "Správa SD přes Wi-Fi i USB", p["blue"]),
        ]
        for i, (nm, sb, cl) in enumerate(favs):
            y = 50 + i * 33.5
            sel = i == 0
            s.rrect(8, y, 224, 30, 7, p["focus"] if sel else p["fg"], p["accent"] if sel else p["line"])
            s.circle(19, y + 15, 3, fill=cl)
            s.txt(nm, 30, y + 10.5, p["accent"] if sel else p["text"], 10.0, "left", True)
            s.txt(sb, 30, y + 22.5, p["dim"], 8.3)
            s.txt("›", 222, y + 15, p["dim"], 13, "right", True)
        s.navbar(["RET", "DOWN", "Otevřít", "UP", "Upravit"])

    elif num == 144:
        s.status_bar()
        s.header("Upravit oblíbené", "7 vybráno")
        items = [
            ("RF spektrogram (Sub-GHz / Wi-Fi)", True),
            ("Univerzální kruhový IR ovladač", True),
            ("Družice GNSS a mapa oblohy", True),
            ("NDEF a QR NFC studio", True),
            ("Analyzátor pulzů (.sub)", True),
            ("Skener lokální sítě ARP", False),
            ("Správce souborů karty SD", False),
        ]
        for i, (nm, chk) in enumerate(items):
            y = 52 + i * 33
            sel = i == 5
            s.rrect(8, y, 224, 29, 7, p["focus"] if sel else p["fg"], p["accent"] if sel else p["line"])
            s.rrect(15, y + 7, 15, 15, 4, p["accent"] if chk else p["bar"], None if chk else p["line"])
            if chk:
                s.line(18.5, y + 14.5, 21.5, y + 17.5, p["on_acc"], 1.6)
                s.line(21.5, y + 17.5, 26.5, y + 11.5, p["on_acc"], 1.6)
            s.txt(nm, 38, y + 14.5, p["text"], 9.6, "left", chk, 180)
        s.navbar(["RET", "DOWN", "Přepnout", "UP", "Uložit"])

    # --- SHEET 12: SVĚTLÝ MOTIV (LIGHT THEME) V NOVÝCH MODULECH (145-148) ---
    elif num == 145:
        s.waves()
        s.status_bar()
        tiles = [
            ("WiFi", "wifi", p["mint"]), ("Bluetooth", "bt", p["blue"]),
            ("2,4 GHz", "pulse", p["violet"]), ("SubGHz", "subghz", p["pink"]),
            ("Další", "more", p["amber"]), ("Nástroje", "tools", p["mint"]),
            ("Nastavení", "settings", p["blue"]), ("O zařízení", "about", p["violet"]),
        ]
        for idx, (lbl, ic, col) in enumerate(tiles):
            c, r = idx % 2, idx // 2
            x, y = 10 + c * 116, 30 + r * 71
            foc = idx == 0
            s.rrect(x, y, 104, 63, 9, p["focus"] if foc else p["fg"], p["accent"] if foc else p["line"], 1.7 if foc else 1)
            for dr in range(2):
                for dc in range(3):
                    s.rect(x + 88 + dc * 3.5, y + 6 + dr * 3.5, 1.5, 1.5, p["accent"] if foc else p["dots"])
            s.icon(ic, x + 52, y + 22, col, 1.0)
            s.txt(lbl, x + 52, y + 46, p["accent"] if foc else p["text"], 11.2, "center", True)
            if foc:
                s.rrect(x + 39, y + 58, 26, 2, 1, p["accent"])

    elif num == 146:
        s.status_bar()
        s.header("", folder=True, refresh=True)
        s.rrect(10, 52, 220, 68, 8, p["fg"], p["line"])
        s.txt("Profil", 18, 63, p["blue"], 9.2, "left", True)
        s.txt("Název", 18, 79, p["dim"], 9.2)
        s.txt("Aster 02", 58, 79, p["text"], 10.2, "left", True)
        s.txt("Číslo", 148, 79, p["dim"], 9.2)
        s.txt("2 / 3", 184, 79, p["text"], 10.2, "left", True)
        s.txt("Typ", 18, 94, p["dim"], 9.2)
        s.txt("TV", 58, 94, p["text"], 10.2, "left", True)
        s.txt("Bity", 148, 94, p["dim"], 9.2)
        s.txt("32", 184, 94, p["text"], 10.2, "left", True)
        s.txt("Zdroj", 18, 109, p["dim"], 9.2)
        s.txt("Aster_02.ir", 58, 109, p["text"], 10.2, "left", True)
        s.rrect(10, 128, 68, 30, 8, p["fg"], p["line"])
        s.icon("power", 44, 143, p["coral"], 0.9)
        s.rrect(86, 128, 68, 30, 8, p["fg"], p["line"])
        s.txt("MUTE", 120, 143, p["text"], 9.4, "center", True)
        s.rrect(162, 128, 68, 30, 8, p["fg"], p["line"])
        s.icon("return", 196, 143, p["text"], 0.85)
        for rx, rl in ((14, "VOL"), (184, "CH")):
            s.rrect(rx, 176, 42, 92, 10, p["fg"], p["line"])
            s.txt("+", rx + 21, 194, p["text"], 14, "center")
            s.txt(rl, rx + 21, 222, p["blue"], 8.8, "center", True)
            s.txt("−", rx + 21, 250, p["text"], 14, "center")
        s.circle(120, 222, 46, fill=p["fg"], outline=p["line"], width=1.2)
        s.circle(120, 222, 18.5, fill=p["accent"])
        s.txt("OK", 120, 222, p["on_acc"], 10.8, "center", True)
        s.navbar(["LEFT", "FOLDER", "X", "REFRESH", "RIGHT"])

    elif num == 147:
        s.status_bar()
        s.header("NDEF a QR studio", "Světlý")
        s.rrect(8, 52, 224, 92, 9, p["fg"], p["accent"], 1.4)
        s.txt("NDEF URL záznam (0x04)", 16, 68, p["blue"], 10.2, "left", True)
        s.txt("UID: 04:A1:B2:C3:D4:E5:80 • NTAG215", 16, 85, p["dim"], 8.8, mono=True)
        s.txt("https://github.com/K-Spade/ESP32-DIV", 16, 106, p["text"], 9.8, "left", True)
        s.txt("11 stránek • Kontrola CRC v pořádku", 16, 125, p["mint"], 9.2, "left", True)
        btns = [("Přečíst tag", True), ("Zapsat NDEF", False), ("Změnit typ", False), ("Zobrazit QR", True), ("Uložit .nfc", False), ("Načíst .nfc", False)]
        for i, (lbl, pri) in enumerate(btns):
            x, y = 8 + (i % 2) * 115, 154 + (i // 2) * 43
            s.rrect(x, y, 109, 35, 7, p["accent"] if pri else p["fg"], None if pri else p["line"])
            s.txt(lbl, x + 54.5, y + 17.5, p["on_acc"] if pri else p["text"], 9.6, "center", True)
        s.navbar(["RET", "Typ", "QR kód", "FOLDER", "RIGHT"])

    elif num == 148:
        s.status_bar()
        s.header("Družice GNSS", "FIX 3D", back=False)
        for i, lbl in enumerate(["Přehled", "Obloha", "Signály"]):
            x = 10 + i * 75
            act = i == 0
            s.rrect(x, 49, 70, 20, 10, p["accent"] if act else p["fg"], None if act else p["line"])
            s.txt(lbl, x + 35, 59, p["on_acc"] if act else p["text"], 9.6, "center", True)
        for i, (k, v, vc) in enumerate([("UTC", "13:25:08", p["text"]), ("DOP", "1.2", p["mint"]), ("FIX", "09 / 12", p["blue"])]):
            x = 10 + i * 75
            s.rrect(x, 75, 70, 32, 6, p["fg"], p["line"])
            s.txt(k, x + 7, 84, p["dim"], 8.2)
            s.txt(v, x + 7, 98, vc, 10.0, "left", True, mono=True)
        cx, cy, R = 120, 172, 48
        s.circle(cx, cy, R, fill=p["bar"], outline=p["line"], width=1.1)
        s.circle(cx, cy, R * 0.66, fill=None, outline=p["hair"], width=1.0)
        s.line(cx - R, cy, cx + R, cy, p["hair"], 1.0)
        s.line(cx, cy - R, cx, cy + R, p["hair"], 1.0)
        for dx, dy, cl in [(-18, -22, p["mint"]), (20, -14, p["blue"]), (14, 22, p["amber"]), (-24, 12, p["violet"])]:
            s.circle(cx + dx, cy + dy, 5.2, None, p["text"], 1.0)
            s.circle(cx + dx, cy + dy, 2.8, fill=cl)
        for idx, (sid, snr, cl) in enumerate([("G04", 46, p["mint"]), ("E18", 44, p["blue"])]):
            by = 256 + idx * 16
            s.txt(sid, 12, by, p["text"], 9.2, mono=True)
            s.rrect(46, by - 4.5, 152, 9, 4.5, p["line"])
            s.rrect(46, by - 4.5, int((snr / 50) * 152), 9, 4.5, cl)
            s.txt(str(snr), 226, by, p["text"], 9.2, "right", mono=True)
        s.navbar(["RET", "LEFT", "GPS", "RIGHT", "REFRESH"])

    return s.img


# ---------------------------------------------------------------------------
# Catalog Metadata: 12 Sheets (101 - 148)
# ---------------------------------------------------------------------------
SHEETS = [
    {
        "title": "Modul Wi-Fi — nabídka a monitoring",
        "note": "Čisté seznamy bez svislítka, podpora mezinárodních UTF-8 SSID a termální spektrogram kanálů 1–14.",
        "screens": [
            (101, "Nabídka Wi-Fi"),
            (102, "Monitor provozu kanálu"),
            (103, "Skener sítí Wi-Fi (UTF-8)"),
            (104, "Spektrogram 2,4 GHz"),
        ],
    },
    {
        "title": "Síťová diagnostika a Web OTA",
        "note": "Lokální skener ARP v pořadí adres hostitele a offline aktualizace firmwaru chráněná 6místným PINem.",
        "screens": [
            (105, "Skener lokální sítě ARP"),
            (106, "Skener konfigurace WPS"),
            (107, "Detail přístupového bodu"),
            (108, "Webová aktualizace s PINem"),
        ],
    },
    {
        "title": "Bluetooth LE a HID klávesnice Ducky",
        "note": "Přepínání režimu USB-OTG a Bluetooth LE s podporou 35 národních rozložení včetně mrtvých kláves.",
        "screens": [
            (109, "Nabídka Bluetooth"),
            (110, "Skener zařízení BLE"),
            (111, "Volba 35 rozložení HID Ducky"),
            (112, "Průběh skriptu DuckyScript"),
        ],
    },
    {
        "title": "Makro panel a pásmo 2,4 GHz (nRF24)",
        "note": "Dotyková matice 3×3 pro rychlé klávesové zkratky a diagnostika trojice SPI rádií nRF24L01+.",
        "screens": [
            (113, "Dotykový Makro panel 3×3"),
            (114, "Nabídka 2,4 GHz"),
            (115, "Spektrum 128 kanálů ISM"),
            (116, "Kalibrace modulů NRF 1–3"),
        ],
    },
    {
        "title": "Modul Sub-GHz (CC1101) a spektrogram",
        "note": "Termální vodopád pro pásma 315 / 433,92 / 868,35 / 915 MHz se špičkovou obálkou Peak-Hold.",
        "screens": [
            (117, "Nabídka Sub-GHz"),
            (118, "RF spektrogram 433,92 MHz"),
            (119, "Uložené profily .sub"),
            (120, "Detail a správa záznamu"),
        ],
    },
    {
        "title": "Analyzátor pulzů a učící se IR ovladač",
        "note": "Logický osciloskop s lupou 1×–16× a vlastní dotykový IR ovladač 3×4 pro čtyři místnosti.",
        "screens": [
            (121, "Analyzátor OOK pulzů"),
            (122, "Záznam IR a živý osciloskop"),
            (123, "Učící se IR ovladač (vysílání)"),
            (124, "Učící se IR ovladač (učení)"),
        ],
    },
    {
        "title": "Modul RFID / NFC (PN532 ISO14443A)",
        "note": "Plné čtení čipů NTAG213/215/216 nad rámec 64 stránek s okamžitým opuštěním obrazovky.",
        "screens": [
            (125, "Nabídka RFID / NFC"),
            (126, "Čekání na přiložení karty"),
            (127, "Detekovaný tag NTAG215"),
            (128, "Šestnáctkový výpis paměti"),
        ],
    },
    {
        "title": "NDEF a QR NFC studio",
        "note": "Dekódování i zápis záznamů URL, vCard a Wi-Fi s přímým vykreslením QR kódu ISO/IEC 18004.",
        "screens": [
            (129, "Dekódovaná vizitka vCard"),
            (130, "Živý QR kód na displeji"),
            (131, "Příprava Wi-Fi NFC tagu"),
            (132, "Knihovna karet Flipper .nfc"),
        ],
    },
    {
        "title": "Navigace GNSS, záznam GPX a kompas",
        "note": "Ukládání trasy GPX 1.1 s výškovým profilem, synchronizace hodin RTC a kompas k uloženému bodu.",
        "screens": [
            (133, "Nabídka GPS / GNSS"),
            (134, "Záznamník trasy GPX 1.1"),
            (135, "Vektorový 360° kompas"),
            (136, "Správa uložených bodů"),
        ],
    },
    {
        "title": "Web/USB SD disk a správa napájení",
        "note": "Bezdrátová správa karty SD s PINem a QR kódem, režim USB Mass Storage a 24bitové .BMP snímky.",
        "screens": [
            (137, "Webový SD server s PINem"),
            (138, "QR kód pro připojení mobilu"),
            (139, "USB-OTG Mass Storage"),
            (140, "Baterie, spánek a .BMP snímek"),
        ],
    },
    {
        "title": "33 světových jazyků a Oblíbené",
        "note": "Vyhlazený 2-bpp GlyphAtlas s podporou latinky, cyrilice, CJK, dévanágarí, RTL arabštiny a rychlých voleb.",
        "screens": [
            (141, "Výběr jazyka (Evropa)"),
            (142, "Asijská písma a RTL arabština"),
            (143, "Rychlý spouštěč Oblíbené"),
            (144, "Editor připnutých nástrojů"),
        ],
    },
    {
        "title": "Světlý motiv napříč novými moduly",
        "note": "Automatický přepočet kontrastu s odstínem #0F7B60 na světlém podkladu #EEF3F7 pro čitelnost venku.",
        "screens": [
            (145, "Hlavní menu (světlý motiv)"),
            (146, "Kruhový IR ovladač (světlý)"),
            (147, "NDEF studio (světlý motiv)"),
            (148, "Družice GNSS (světlý motiv)"),
        ],
    },
]


# ---------------------------------------------------------------------------
# A4 Portrait Sheet Renderer (1240 x 1754 px @ 150 DPI, matching Design-01.pdf!)
# ---------------------------------------------------------------------------
PAGE_W, PAGE_H = 1240, 1754


def draw_sheet_chrome(page, right_top_label, footer_right, show_back_center=True):
    d = ImageDraw.Draw(page)
    # Top header
    d.rounded_rectangle([68, 48, 82, 62], radius=3, fill="#0F7B60")
    d.text((94, 43), "ESP32-DIV", font=F_SANS_BOLD(18), fill="#121E2D")
    d.text((206, 44), "ROZHRANÍ V ČEŠTINĚ", font=F_SANS_REG(17), fill="#586B80")
    rw = d.textlength(right_top_label, font=F_SANS_BOLD(18))
    d.text((PAGE_W - 68 - rw, 43), right_top_label, font=F_SANS_BOLD(18), fill="#0F7B60")

    # Bottom footer
    d.line([68, PAGE_H - 76, PAGE_W - 68, PAGE_H - 76], fill="#DCE5EE", width=2)
    d.text((68, PAGE_H - 56), "240 × 320    /    RGB565", font=F_MONO_REG(17), fill="#586B80")
    if show_back_center:
        mid = "Kompletní katalog NÁVRH 01 (101–148)"
        mw = d.textlength(mid, font=F_SANS_SEMI(17))
        d.text(((PAGE_W - mw) / 2, PAGE_H - 57), mid, font=F_SANS_SEMI(17), fill="#0F7B60")
    fw = d.textlength(footer_right, font=F_MONO_REG(17))
    d.text((PAGE_W - 68 - fw, PAGE_H - 56), footer_right, font=F_MONO_REG(17), fill="#0F7B60")


def paste_bezel_screen(page, scr_img, x, y, target_w, target_h):
    d = ImageDraw.Draw(page)
    pad = 8
    d.rounded_rectangle(
        [x - pad, y - pad, x + target_w + pad, y + target_h + pad],
        radius=12,
        fill="#070B11",
        outline="#CBD5E1",
        width=1,
    )
    resized = scr_img.resize((target_w, target_h), Image.Resampling.LANCZOS)
    page.paste(resized, (x, y))


def render_cover_page(screen_cache):
    page = Image.new("RGB", (PAGE_W, PAGE_H), "#FFFFFF")
    draw_sheet_chrome(page, "NÁVRH 01 • DÍL II", "OBSAH", show_back_center=False)
    d = ImageDraw.Draw(page)

    d.text((68, 96), "Dokončení 148 obrazovek ESP32-DIV", font=F_SANS_BOLD(46), fill="#121E2D")
    d.text(
        (68, 158),
        "Návrhy 101–148 pro všechny zbývající moduly V2, 33 jazyků a 6 rozšiřujících balíčků V2.1",
        font=F_SANS_REG(22),
        fill="#586B80",
    )

    # Dark rounded hero showcase holding 3 screens side-by-side (matching page 1 of Design-01.pdf!)
    d.rounded_rectangle([68, 214, PAGE_W - 68, 728], radius=24, fill="#0D1622")
    hero_nums = [118, 146, 129]
    sw, sh = 312, 416
    gap = (PAGE_W - 136 - 3 * sw) // 4
    for i, num in enumerate(hero_nums):
        hx = 68 + gap + i * (sw + gap)
        hy = 263
        paste_bezel_screen(page, screen_cache[num], hx, hy, sw, sh)

    # TOC section
    d.text((68, 766), "Přehled listů rozšířeného katalogu (101–148)", font=F_SANS_BOLD(28), fill="#121E2D")
    col_w = 524
    for idx, sh_meta in enumerate(SHEETS):
        col = 0 if idx < 6 else 1
        row = idx % 6
        tx = 68 + col * (col_w + 56)
        ty = 826 + row * 62
        d.text((tx, ty), f"{idx + 1:02d}", font=F_MONO_BOLD(19), fill="#0F7B60")
        d.text((tx + 48, ty - 2), sh_meta["title"], font=F_SANS_REG(20), fill="#121E2D")
        d.line([tx, ty + 40, tx + col_w, ty + 40], fill="#E8EEF4", width=2)

    # Bottom technical note box
    d.rounded_rectangle([68, 1236, PAGE_W - 68, 1446], radius=16, fill="#F3F7FA", outline="#E2E8F0", width=2)
    notes = [
        "Tento dokument plynule navazuje na původních 100 obrazovek (NÁVRH 01, listy 01–25) a dokončuje 100 % rozhraní.",
        " Pokrývá moduly Wi-Fi, Bluetooth LE, 2,4 GHz nRF24, Sub-GHz CC1101, RFID/NFC PN532, USB/BLE HID Ducky, 33 jazyků",
        "včetně RTL arabštiny i všech 6 balíčků V2.1 (RF spektrogram, analyzátor pulzů, NDEF & QR studio, učící se IR,",
        "GPX záznamník s kompasem, Web/USB SD disk a správu baterie se snímky .BMP) v tmavém i světlém motivu.",
    ]
    for i, ln in enumerate(notes):
        d.text((96, 1266 + i * 38), ln.strip(), font=F_SANS_REG(18), fill="#47596E")

    return page


def render_inner_sheet(sheet_idx, sh_meta, screen_cache):
    page = Image.new("RGB", (PAGE_W, PAGE_H), "#FFFFFF")
    draw_sheet_chrome(page, "OBSAH", f"LIST {sheet_idx + 1:02d} / {len(SHEETS):02d}")
    d = ImageDraw.Draw(page)

    d.text((68, 92), sh_meta["title"], font=F_SANS_BOLD(40), fill="#121E2D")
    d.text((68, 148), sh_meta["note"], font=F_SANS_REG(20), fill="#586B80")

    # 2x2 Grid of 240x320 screens scaled 2x -> 480x640
    sw, sh = 492, 656
    positions = [
        (74, 206),
        (674, 206),
        (74, 948),
        (674, 948),
    ]
    for (num, caption), (px, py) in zip(sh_meta["screens"], positions):
        paste_bezel_screen(page, screen_cache[num], px, py, sw, sh)
        cy = py + sh + 20
        d.text((px, cy), f"{num:03d}", font=F_MONO_BOLD(19), fill="#0F7B60")
        d.text((px + 54, cy - 2), caption, font=F_SANS_BOLD(20), fill="#121E2D")

    return page


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    print("Rendering 48 NÁVRH 01 screens (101..148) at 2x supersampled RGB565 geometry...")
    cache = {num: build_screen(num) for num in range(101, 149)}

    pages = [render_cover_page(cache)]
    for idx, meta in enumerate(SHEETS):
        pages.append(render_inner_sheet(idx, meta, cache))

    pages[0].save(
        OUT_PDF,
        "PDF",
        resolution=150.0,
        save_all=True,
        append_images=pages[1:],
        title="ESP32-DIV NÁVRH 01 — Kompletní rozšíření V2.1 (101–148)",
        author="MK SIGNAL DIV V2.1",
    )
    size_kb = os.path.getsize(OUT_PDF) / 1024.0
    print(f"OK: Generated {len(pages)}-page PDF -> {OUT_PDF} ({size_kb:.1f} KB)")


if __name__ == "__main__":
    main()
