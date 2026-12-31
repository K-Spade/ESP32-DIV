#pragma once

#ifdef ARDUINO
#include <Arduino.h>
#include <TFT_eSPI.h>
#else
#include <stdint.h>
#include <stddef.h>
class TFT_eSPI;
#endif

struct UnicodeTextMetrics {
  uint16_t width = 0;
  uint16_t height = 0;
};

// Returns true if `utf8` contains non-ASCII UTF-8 bytes or requires RTL shaping.
bool unicodeNeedsCustomRender(const char* utf8);

// Shapes `utf8` (Devanagari pre-base matra, Arabic joining + Lam-Alef, RTL BiDi)
// into visual-order UTF-16 codepoints. Exposed for unit tests and diagnostics.
size_t unicodeShapeToVisual(const char* utf8, bool baseRtl, uint16_t* outCps,
                            size_t maxOut);

// Font tier: 0 = 12px (for TFT_eSPI font <= 1), 1 = 16px (for TFT_eSPI font >= 2).
bool unicodeTextMetrics(const char* utf8, UnicodeTextMetrics& out,
                        uint8_t font = 2);

#ifdef ARDUINO
int16_t unicodeTextDraw(TFT_eSPI& display, const char* utf8, int32_t x,
                        int32_t y, uint16_t foreground, uint16_t background,
                        uint8_t font = 2);
#endif

// Host-testable rasterizer into an RGB565 buffer (bufW x bufH).
int16_t unicodeTextRenderToBuffer(uint16_t* rgb565Buf, int32_t bufW,
                                  int32_t bufH, const char* utf8, int32_t x,
                                  int32_t y, uint16_t foreground,
                                  uint16_t background, uint8_t font = 2);
