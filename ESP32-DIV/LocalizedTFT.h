#pragma once

#include <TFT_eSPI.h>
#include <stdarg.h>
#include <stdio.h>
#include "Language.h"
#include "UnicodeTextRenderer.h"

// Translate strings at the display boundary and render any UTF-8 / RTL scripts
// through the 2-bpp anti-aliased GlyphAtlas (12px for font<=1, 16px for font>=2).
class LocalizedTFT : public TFT_eSPI {
 public:
  using TFT_eSPI::TFT_eSPI;
  using TFT_eSPI::drawCentreString;
  using TFT_eSPI::drawRightString;
  using TFT_eSPI::drawString;
  using TFT_eSPI::print;
  using TFT_eSPI::println;
  using TFT_eSPI::textWidth;

  void setRawMode(bool raw) { rawMode_ = raw; }
  bool rawMode() const { return rawMode_; }

  class RawTextScope {
   public:
    explicit RawTextScope(LocalizedTFT& display)
        : display_(display), prev_(display.rawMode()) {
      display_.setRawMode(true);
    }
    ~RawTextScope() { display_.setRawMode(prev_); }
   private:
    LocalizedTFT& display_;
    bool prev_;
  };

  size_t printRaw(const char* text) {
    RawTextScope guard(*this);
    return print(text ? text : "");
  }
  size_t printRaw(const String& text) { return printRaw(text.c_str()); }

  size_t printlnRaw(const char* text) {
    RawTextScope guard(*this);
    return println(text ? text : "");
  }
  size_t printlnRaw(const String& text) { return printlnRaw(text.c_str()); }

  int16_t drawRawString(const char* text, int32_t x, int32_t y, uint8_t font) {
    RawTextScope guard(*this);
    return drawString(text ? text : "", x, y, font);
  }
  int16_t drawRawString(const char* text, int32_t x, int32_t y) {
    return drawRawString(text, x, y, textfont);
  }
  int16_t drawRawString(const String& text, int32_t x, int32_t y, uint8_t font) {
    return drawRawString(text.c_str(), x, y, font);
  }
  int16_t drawRawString(const String& text, int32_t x, int32_t y) {
    return drawRawString(text.c_str(), x, y, textfont);
  }

  int16_t drawRawCentreString(const char* text, int32_t x, int32_t y, uint8_t font) {
    RawTextScope guard(*this);
    return drawCentreString(text ? text : "", x, y, font);
  }
  int16_t drawRawCentreString(const String& text, int32_t x, int32_t y, uint8_t font) {
    return drawRawCentreString(text.c_str(), x, y, font);
  }

  int16_t drawRawRightString(const char* text, int32_t x, int32_t y, uint8_t font) {
    RawTextScope guard(*this);
    return drawRightString(text ? text : "", x, y, font);
  }
  int16_t drawRawRightString(const String& text, int32_t x, int32_t y, uint8_t font) {
    return drawRawRightString(text.c_str(), x, y, font);
  }

  int16_t rawTextWidth(const char* text, uint8_t font) {
    RawTextScope guard(*this);
    return textWidth(text ? text : "", font);
  }
  int16_t rawTextWidth(const char* text) { return rawTextWidth(text, textfont); }
  int16_t rawTextWidth(const String& text, uint8_t font) {
    return rawTextWidth(text.c_str(), font);
  }
  int16_t rawTextWidth(const String& text) { return rawTextWidth(text.c_str(), textfont); }

  size_t printf(const char* format, ...) {
    if (!format) return 0;
    char stackBuf[192];
    va_list args;
    va_start(args, format);
    const int len = vsnprintf(stackBuf, sizeof(stackBuf), format, args);
    va_end(args);
    if (len <= 0) return 0;
    return print(stackBuf);
  }

  size_t print(const char* text) {
    const char* value = resolveText(text);
    uint8_t activeFont = effectiveFont(value, textfont);
    UnicodeTextMetrics metrics;
    if (unicodeTextMetrics(value, metrics, activeFont)) {
      unicodeTextDraw(*this, value, cursor_x, cursor_y,
                      (uint16_t)textcolor, (uint16_t)textbgcolor, activeFont);
      cursor_x += metrics.width;
      return text ? strlen(text) : 0;
    }
    return TFT_eSPI::print(value);
  }
  size_t print(const String& text) { return print(text.c_str()); }

  size_t println(const char* text) {
    const char* value = resolveText(text);
    uint8_t activeFont = effectiveFont(value, textfont);
    UnicodeTextMetrics metrics;
    if (unicodeTextMetrics(value, metrics, activeFont)) {
      unicodeTextDraw(*this, value, cursor_x, cursor_y,
                      (uint16_t)textcolor, (uint16_t)textbgcolor, activeFont);
      int16_t advance = (int16_t)fontHeight();
      if ((int16_t)metrics.height > advance) {
        advance = (int16_t)metrics.height;
      }
      advance += 1;
      cursor_x = 0;
      cursor_y += advance;
      return (text ? strlen(text) : 0u) + 1u;
    }
    return TFT_eSPI::println(value);
  }
  size_t println(const String& text) { return println(text.c_str()); }

  int16_t drawString(const char* text, int32_t x, int32_t y, uint8_t font) {
    const char* value = resolveText(text);
    uint8_t activeFont = effectiveFont(value, font);
    UnicodeTextMetrics metrics;
    if (!unicodeTextMetrics(value, metrics, activeFont)) {
      return TFT_eSPI::drawString(value, x, y, font);
    }
    char clippedBuf[192];
    const int32_t maxW = maxWidthForDatum(x);
    if (maxW > 16 && (int32_t)metrics.width > maxW) {
      clipUtf8ToWidth(value, activeFont, maxW, clippedBuf, sizeof(clippedBuf));
      value = clippedBuf;
      unicodeTextMetrics(value, metrics, activeFont);
    }
    adjustDatum(x, y, metrics);
    return unicodeTextDraw(*this, value, x, y, (uint16_t)textcolor,
                           (uint16_t)textbgcolor, activeFont);
  }
  int16_t drawString(const char* text, int32_t x, int32_t y) {
    return drawString(text, x, y, textfont);
  }
  int16_t drawString(const String& text, int32_t x, int32_t y, uint8_t font) {
    return drawString(text.c_str(), x, y, font);
  }
  int16_t drawString(const String& text, int32_t x, int32_t y) {
    return drawString(text.c_str(), x, y, textfont);
  }

  int16_t textWidth(const char* text, uint8_t font) {
    const char* value = resolveText(text);
    uint8_t activeFont = effectiveFont(value, font);
    UnicodeTextMetrics metrics;
    return unicodeTextMetrics(value, metrics, activeFont)
               ? metrics.width
               : TFT_eSPI::textWidth(value, font);
  }
  int16_t textWidth(const char* text) {
    return textWidth(text, textfont);
  }
  int16_t textWidth(const String& text, uint8_t font) {
    return textWidth(text.c_str(), font);
  }
  int16_t textWidth(const String& text) {
    return textWidth(text.c_str(), textfont);
  }

  int16_t drawCentreString(const char* text, int32_t x, int32_t y,
                           uint8_t font) {
    const char* value = resolveText(text);
    uint8_t activeFont = effectiveFont(value, font);
    UnicodeTextMetrics metrics;
    if (unicodeTextMetrics(value, metrics, activeFont)) {
      char clippedBuf[192];
      const int32_t maxW = _width - 4;
      if (maxW > 16 && (int32_t)metrics.width > maxW) {
        clipUtf8ToWidth(value, activeFont, maxW, clippedBuf, sizeof(clippedBuf));
        value = clippedBuf;
        unicodeTextMetrics(value, metrics, activeFont);
      }
      return unicodeTextDraw(*this, value, x - metrics.width / 2, y,
                             (uint16_t)textcolor, (uint16_t)textbgcolor,
                             activeFont);
    }
    return TFT_eSPI::drawCentreString(value, x, y, font);
  }
  int16_t drawCentreString(const String& text, int32_t x, int32_t y,
                           uint8_t font) {
    return drawCentreString(text.c_str(), x, y, font);
  }

  int16_t drawRightString(const char* text, int32_t x, int32_t y,
                          uint8_t font) {
    const char* value = resolveText(text);
    uint8_t activeFont = effectiveFont(value, font);
    UnicodeTextMetrics metrics;
    if (unicodeTextMetrics(value, metrics, activeFont)) {
      return unicodeTextDraw(*this, value, x - metrics.width, y,
                             (uint16_t)textcolor, (uint16_t)textbgcolor,
                             activeFont);
    }
    return TFT_eSPI::drawRightString(value, x, y, font);
  }
  int16_t drawRightString(const String& text, int32_t x, int32_t y,
                          uint8_t font) {
    return drawRightString(text.c_str(), x, y, font);
  }

 private:
  bool rawMode_ = false;

  const char* resolveText(const char* text) const {
    if (!text) return "";
    return rawMode_ ? text : tr(text);
  }

  uint8_t effectiveFont(const char* value, uint8_t requestedFont) const {
    if (requestedFont <= 1u) return 1u;
    UnicodeTextMetrics m;
    if (unicodeTextMetrics(value, m, 2u) && m.width > 232u) {
      return 1u;  // Auto-shrink wide localized headers to 12px so they never clip 240px width
    }
    return requestedFont;
  }

  int32_t maxWidthForDatum(int32_t x) const {
    switch (textdatum) {
      case TC_DATUM:
      case MC_DATUM:
      case BC_DATUM: return _width - 4;
      case TR_DATUM:
      case MR_DATUM:
      case BR_DATUM: return (x > 2) ? (x - 2) : (_width - 4);
      default:       return (_width > x + 2) ? (_width - x - 2) : (_width - 4);
    }
  }

  static void clipUtf8ToWidth(const char* src, uint8_t font, int32_t maxW,
                              char* out, size_t outCap) {
    if (!out || outCap < 8) return;
    if (!src) { out[0] = '\0'; return; }
    size_t len = strlen(src);
    if (len >= outCap - 4) len = outCap - 5;
    memcpy(out, src, len);
    out[len] = '\0';
    // Step back to a valid UTF-8 boundary if truncated by outCap
    while (len > 0 && ((static_cast<uint8_t>(out[len]) & 0xC0u) == 0x80u)) {
      --len;
    }
    out[len] = '\0';
    UnicodeTextMetrics m;
    while (len > 0) {
      // Append ASCII "..." while checking UTF-8 boundary
      out[len] = '.'; out[len + 1] = '.'; out[len + 2] = '.'; out[len + 3] = '\0';
      if (!unicodeTextMetrics(out, m, font) || (int32_t)m.width <= maxW) {
        return;
      }
      --len;
      while (len > 0 && ((static_cast<uint8_t>(out[len]) & 0xC0u) == 0x80u)) {
        --len;
      }
    }
    out[0] = '\0';
  }

  void adjustDatum(int32_t& x, int32_t& y,
                   const UnicodeTextMetrics& metrics) const {
    switch (textdatum) {
      case TC_DATUM:
      case MC_DATUM:
      case BC_DATUM: x -= metrics.width / 2; break;
      case TR_DATUM:
      case MR_DATUM:
      case BR_DATUM: x -= metrics.width; break;
      default: break;
    }
    switch (textdatum) {
      case ML_DATUM:
      case MC_DATUM:
      case MR_DATUM: y -= metrics.height / 2; break;
      case BL_DATUM:
      case BC_DATUM:
      case BR_DATUM: y -= metrics.height; break;
      default: break;
    }
  }
};
