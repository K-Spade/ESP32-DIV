#include "UnicodeTextRenderer.h"

#include <string.h>
#include "Language.h"
#include "UnicodeGlyphAssets.h"

#ifndef ARDUINO
#ifndef pgm_read_byte
#define pgm_read_byte(addr) (*(const uint8_t*)(addr))
#define pgm_read_word(addr) (*(const uint16_t*)(addr))
#define pgm_read_dword(addr) (*(const uint32_t*)(addr))
#define memcpy_P memcpy
#endif
#endif

namespace {

constexpr size_t kMaxShapedChars = 128;

uint32_t decodeNextUtf8(const char*& p) {
  const uint8_t b0 = static_cast<uint8_t>(*p);
  if (b0 == 0) return 0;
  ++p;
  if (b0 < 0x80u) return b0;
  if ((b0 & 0xE0u) == 0xC0u) {
    const uint8_t b1 = static_cast<uint8_t>(*p);
    if ((b1 & 0xC0u) != 0x80u) return 0xFFFDu;
    ++p;
    return ((static_cast<uint32_t>(b0 & 0x1Fu) << 6) | (b1 & 0x3Fu));
  }
  if ((b0 & 0xF0u) == 0xE0u) {
    const uint8_t b1 = static_cast<uint8_t>(p[0]);
    if ((b1 & 0xC0u) != 0x80u) return 0xFFFDu;
    const uint8_t b2 = static_cast<uint8_t>(p[1]);
    if ((b2 & 0xC0u) != 0x80u) return 0xFFFDu;
    p += 2;
    return ((static_cast<uint32_t>(b0 & 0x0Fu) << 12) |
            (static_cast<uint32_t>(b1 & 0x3Fu) << 6) | (b2 & 0x3Fu));
  }
  if ((b0 & 0xF8u) == 0xF0u) {
    const uint8_t b1 = static_cast<uint8_t>(p[0]);
    if ((b1 & 0xC0u) != 0x80u) return 0xFFFDu;
    const uint8_t b2 = static_cast<uint8_t>(p[1]);
    if ((b2 & 0xC0u) != 0x80u) return 0xFFFDu;
    const uint8_t b3 = static_cast<uint8_t>(p[2]);
    if ((b3 & 0xC0u) != 0x80u) return 0xFFFDu;
    p += 3;
    return ((static_cast<uint32_t>(b0 & 0x07u) << 18) |
            (static_cast<uint32_t>(b1 & 0x3Fu) << 12) |
            (static_cast<uint32_t>(b2 & 0x3Fu) << 6) | (b3 & 0x3Fu));
  }
  return 0xFFFDu;
}

bool isCombiningMark(uint16_t cp) {
  // Arabic harakat, Devanagari non-spacing signs, Thai upper/lower vowels & tones
  if (cp >= 0x064Bu && cp <= 0x065Fu) return true;
  if (cp == 0x0670u) return true;
  if (cp == 0x0901u || cp == 0x0902u || cp == 0x093Cu) return true;
  if (cp >= 0x0941u && cp <= 0x0948u) return true;
  if (cp == 0x094Du || cp == 0x0951u || cp == 0x0952u) return true;
  if (cp == 0x0E31u || (cp >= 0x0E34u && cp <= 0x0E3Au)) return true;
  if (cp >= 0x0E47u && cp <= 0x0E4Eu) return true;
  return false;
}

bool isDevanagariConsonant(uint16_t cp) {
  return (cp >= 0x0915u && cp <= 0x0939u) || (cp >= 0x0958u && cp <= 0x095Fu);
}

bool isArabicCodepoint(uint16_t cp) {
  return (cp >= 0x0600u && cp <= 0x06FFu) || (cp >= 0xFE70u && cp <= 0xFEFCu);
}

// Arabic Presentation Forms-B table for U+0621..U+064A
// joinType: 0 = non-joining, 1 = right-joining only, 2 = dual-joining
struct ArabicShapeRule {
  uint8_t joinType;
  uint16_t isolated;
  uint16_t finalForm;
  uint16_t initialForm;
  uint16_t medialForm;
};

const ArabicShapeRule kArabicRules[0x064B - 0x0621] PROGMEM = {
    {0, 0xFE80, 0xFE80, 0xFE80, 0xFE80},  // 0621 Hamza
    {1, 0xFE81, 0xFE82, 0xFE81, 0xFE82},  // 0622 Alef Madda
    {1, 0xFE83, 0xFE84, 0xFE83, 0xFE84},  // 0623 Alef Hamza Above
    {1, 0xFE85, 0xFE86, 0xFE85, 0xFE86},  // 0624 Waw Hamza
    {1, 0xFE87, 0xFE88, 0xFE87, 0xFE88},  // 0625 Alef Hamza Below
    {2, 0xFE89, 0xFE8A, 0xFE8B, 0xFE8C},  // 0626 Yeh Hamza
    {1, 0xFE8D, 0xFE8E, 0xFE8D, 0xFE8E},  // 0627 Alef
    {2, 0xFE8F, 0xFE90, 0xFE91, 0xFE92},  // 0628 Beh
    {1, 0xFE93, 0xFE94, 0xFE93, 0xFE94},  // 0629 Teh Marbuta
    {2, 0xFE95, 0xFE96, 0xFE97, 0xFE98},  // 062A Teh
    {2, 0xFE99, 0xFE9A, 0xFE9B, 0xFE9C},  // 062B Theh
    {2, 0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0},  // 062C Jeem
    {2, 0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4},  // 062D Hah
    {2, 0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8},  // 062E Khah
    {1, 0xFEA9, 0xFEAA, 0xFEA9, 0xFEAA},  // 062F Dal
    {1, 0xFEAB, 0xFEAC, 0xFEAB, 0xFEAC},  // 0630 Thal
    {1, 0xFEAD, 0xFEAE, 0xFEAD, 0xFEAE},  // 0631 Reh
    {1, 0xFEAF, 0xFEB0, 0xFEAF, 0xFEB0},  // 0632 Zain
    {2, 0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4},  // 0633 Seen
    {2, 0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8},  // 0634 Sheen
    {2, 0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC},  // 0635 Sad
    {2, 0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0},  // 0636 Dad
    {2, 0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4},  // 0637 Tah
    {2, 0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8},  // 0638 Zah
    {2, 0xFEC9, 0xFECA, 0xFECB, 0xFECC},  // 0639 Ain
    {2, 0xFECD, 0xFECE, 0xFECF, 0xFED0},  // 063A Ghain
    {0, 0x063B, 0x063B, 0x063B, 0x063B},  // 063B
    {0, 0x063C, 0x063C, 0x063C, 0x063C},  // 063C
    {0, 0x063D, 0x063D, 0x063D, 0x063D},  // 063D
    {0, 0x063E, 0x063E, 0x063E, 0x063E},  // 063E
    {0, 0x063F, 0x063F, 0x063F, 0x063F},  // 063F
    {2, 0x0640, 0x0640, 0x0640, 0x0640},  // 0640 Tatweel
    {2, 0xFED1, 0xFED2, 0xFED3, 0xFED4},  // 0641 Feh
    {2, 0xFED5, 0xFED6, 0xFED7, 0xFED8},  // 0642 Qaf
    {2, 0xFED9, 0xFEDA, 0xFEDB, 0xFEDC},  // 0643 Kaf
    {2, 0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0},  // 0644 Lam
    {2, 0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4},  // 0645 Meem
    {2, 0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8},  // 0646 Noon
    {2, 0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC},  // 0647 Heh
    {1, 0xFEED, 0xFEEE, 0xFEED, 0xFEEE},  // 0648 Waw
    {1, 0xFEEF, 0xFEF0, 0xFEEF, 0xFEF0},  // 0649 Alef Maksura
    {2, 0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4},  // 064A Yeh
};

uint8_t arabicJoinType(uint16_t cp) {
  if (cp >= 0x0621u && cp <= 0x064Au) {
    return pgm_read_byte(&kArabicRules[cp - 0x0621u].joinType);
  }
  if (cp >= 0xFEF5u && cp <= 0xFEFCu) return 1;  // Lam-Alef joins on right only
  return 0;
}

uint16_t lamAlefLigature(uint16_t alefCp, bool joinRight) {
  switch (alefCp) {
    case 0x0622u: return joinRight ? 0xFEF6u : 0xFEF5u;
    case 0x0623u: return joinRight ? 0xFEF8u : 0xFEF7u;
    case 0x0625u: return joinRight ? 0xFEFAu : 0xFEF9u;
    case 0x0627u: return joinRight ? 0xFEFCu : 0xFEFBu;
    default: return 0;
  }
}

uint16_t mirrorRtlBracket(uint16_t cp) {
  switch (cp) {
    case '(': return ')';
    case ')': return '(';
    case '[': return ']';
    case ']': return '[';
    case '<': return '>';
    case '>': return '<';
    default: return cp;
  }
}

bool isStrongLtr(uint16_t cp) {
  if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') ||
      (cp >= '0' && cp <= '9')) {
    return true;
  }
  if (cp >= 0x00C0u && cp <= 0x052Fu) return true;
  if (cp >= 0x1E00u && cp <= 0x1EFFu) return true;
  return false;
}

const UnicodeGlyphFont& selectFont(uint8_t font) {
  return (font <= 1u) ? kGlyphFont12 : kGlyphFont16;
}

bool findGlyph(const UnicodeGlyphFont& font, uint16_t cp,
               UnicodeGlyphEntry& out) {
  size_t lo = 0;
  size_t hi = font.glyphCount;
  while (lo < hi) {
    const size_t mid = lo + ((hi - lo) >> 1);
    const uint16_t val = pgm_read_word(&font.entries[mid].codepoint);
    if (val < cp) lo = mid + 1u;
    else hi = mid;
  }
  if (lo >= font.glyphCount ||
      pgm_read_word(&font.entries[lo].codepoint) != cp) {
    return false;
  }
  memcpy_P(&out, &font.entries[lo], sizeof(out));
  return true;
}

uint16_t blendRgb565(uint16_t fg, uint16_t bg, uint8_t alpha2bit) {
  if (alpha2bit == 0u) return bg;
  if (alpha2bit >= 3u) return fg;
  const uint32_t fgR = (fg >> 11) & 0x1Fu;
  const uint32_t fgG = (fg >> 5) & 0x3Fu;
  const uint32_t fgB = fg & 0x1Fu;
  const uint32_t bgR = (bg >> 11) & 0x1Fu;
  const uint32_t bgG = (bg >> 5) & 0x3Fu;
  const uint32_t bgB = bg & 0x1Fu;
  const uint32_t wFg = alpha2bit;         // 1 or 2
  const uint32_t wBg = 3u - alpha2bit;    // 2 or 1
  const uint32_t r = (fgR * wFg + bgR * wBg + 1u) / 3u;
  const uint32_t g = (fgG * wFg + bgG * wBg + 1u) / 3u;
  const uint32_t b = (fgB * wFg + bgB * wBg + 1u) / 3u;
  return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

uint16_t measureShapedCps(const UnicodeGlyphFont& gfont, const uint16_t* cps,
                          size_t count) {
  int32_t penX = 0;
  int32_t maxRight = 0;
  for (size_t i = 0; i < count; ++i) {
    UnicodeGlyphEntry g{};
    if (!findGlyph(gfont, cps[i], g)) {
      if (!findGlyph(gfont, '?', g)) {
        penX += 5;
        if (penX > maxRight) maxRight = penX;
        continue;
      }
    }
    const int32_t right = penX + g.xOffset + g.width;
    if (right > maxRight) maxRight = right;
    penX += g.xAdvance;
    if (penX > maxRight) maxRight = penX;
  }
  return (maxRight > 0) ? static_cast<uint16_t>(maxRight) : 0u;
}

}  // namespace

bool unicodeNeedsCustomRender(const char* utf8) {
  if (!utf8 || !*utf8) return false;
  for (const char* p = utf8; *p; ++p) {
    if (static_cast<uint8_t>(*p) >= 0x80u) return true;
  }
  return false;
}

size_t unicodeShapeToVisual(const char* utf8, bool baseRtl, uint16_t* outCps,
                            size_t maxOut) {
  if (!utf8 || !*utf8 || !outCps || maxOut == 0) return 0;

  uint16_t logical[kMaxShapedChars];
  size_t n = 0;
  bool hasArabic = false;
  bool hasDeva = false;

  const char* p = utf8;
  while (*p && n < kMaxShapedChars && n < maxOut) {
    uint32_t cp = decodeNextUtf8(p);
    if (cp == 0) break;
    if (cp > 0xFFFFu) cp = 0xFFFDu;
    const uint16_t u16 = static_cast<uint16_t>(cp);
    if (isArabicCodepoint(u16)) hasArabic = true;
    if (u16 >= 0x0900u && u16 <= 0x097Fu) hasDeva = true;
    logical[n++] = u16;
  }
  if (n == 0) return 0;

  // 1. Devanagari pre-base matra 'ि' (U+093F): swap before preceding consonant cluster
  if (hasDeva) {
    for (size_t i = 1; i < n; ++i) {
      if (logical[i] != 0x093Fu) continue;
      size_t target = i;
      if (isDevanagariConsonant(logical[target - 1])) {
        --target;
        if (target > 0 && logical[target] == 0x093Cu &&
            isDevanagariConsonant(logical[target - 1])) {
          --target;
        }
        while (target >= 2 && logical[target - 1] == 0x094Du &&
               isDevanagariConsonant(logical[target - 2])) {
          target -= 2;
        }
        const uint16_t matra = logical[i];
        for (size_t k = i; k > target; --k) {
          logical[k] = logical[k - 1];
        }
        logical[target] = matra;
      }
    }
  }

  // 2. Arabic contextual joining + Lam-Alef ligatures
  if (hasArabic) {
    uint16_t joined[kMaxShapedChars];
    size_t jn = 0;
    for (size_t i = 0; i < n; ++i) {
      const uint16_t cp = logical[i];
      if (cp < 0x0621u || cp > 0x064Au) {
        joined[jn++] = cp;
        continue;
      }

      // Check previous non-combining char for left-joining capability (joinType == 2)
      bool prevJoinsLeft = false;
      for (int32_t back = static_cast<int32_t>(jn) - 1; back >= 0; --back) {
        if (isCombiningMark(joined[back])) continue;
        // Look at original join capability: check corresponding logical char or joined
        // Better: check previous non-combining in `logical` before `i`!
        break;
      }
      prevJoinsLeft = false;
      for (int32_t back = static_cast<int32_t>(i) - 1; back >= 0; --back) {
        if (isCombiningMark(logical[back])) continue;
        prevJoinsLeft = (arabicJoinType(logical[back]) == 2u);
        break;
      }

      // Check Lam + Alef ligature
      if (cp == 0x0644u) {
        size_t nextIdx = i + 1u;
        while (nextIdx < n && isCombiningMark(logical[nextIdx])) ++nextIdx;
        if (nextIdx < n) {
          const uint16_t lig = lamAlefLigature(logical[nextIdx], prevJoinsLeft);
          if (lig != 0) {
            joined[jn++] = lig;
            // Preserve any harakat that sat between Lam and Alef
            for (size_t hk = i + 1u; hk < nextIdx && jn < kMaxShapedChars; ++hk) {
              joined[jn++] = logical[hk];
            }
            i = nextIdx;
            continue;
          }
        }
      }

      const uint8_t curType = arabicJoinType(cp);
      if (curType == 0u) {
        ArabicShapeRule rule{};
        memcpy_P(&rule, &kArabicRules[cp - 0x0621u], sizeof(rule));
        joined[jn++] = rule.isolated;
        continue;
      }

      bool nextJoinsRight = false;
      if (curType == 2u) {
        for (size_t fwd = i + 1u; fwd < n; ++fwd) {
          if (isCombiningMark(logical[fwd])) continue;
          nextJoinsRight = (arabicJoinType(logical[fwd]) >= 1u);
          break;
        }
      }

      ArabicShapeRule rule{};
      memcpy_P(&rule, &kArabicRules[cp - 0x0621u], sizeof(rule));
      if (prevJoinsLeft && nextJoinsRight) {
        joined[jn++] = rule.medialForm;
      } else if (prevJoinsLeft) {
        joined[jn++] = rule.finalForm;
      } else if (nextJoinsRight) {
        joined[jn++] = rule.initialForm;
      } else {
        joined[jn++] = rule.isolated;
      }
    }
    n = (jn < maxOut) ? jn : maxOut;
    memcpy(logical, joined, n * sizeof(uint16_t));
  }

  // 3. BiDi visual reordering when RTL characters are present
  if (!hasArabic && !baseRtl) {
    memcpy(outCps, logical, n * sizeof(uint16_t));
    return n;
  }
  if (!hasArabic) {
    // Pure LTR script (e.g. English brand or numeric string) even in RTL UI mode
    memcpy(outCps, logical, n * sizeof(uint16_t));
    return n;
  }

  // Group into clusters [base + combining marks] so marks stay attached to their base
  struct Cluster {
    uint16_t start;
    uint8_t len;
    uint8_t dir;  // 1 = RTL, 0 = LTR, 2 = Neutral
  };
  Cluster clusters[kMaxShapedChars];
  size_t cn = 0;
  for (size_t i = 0; i < n;) {
    const size_t st = i;
    const uint16_t baseCp = logical[i++];
    while (i < n && isCombiningMark(logical[i])) ++i;
    uint8_t d = 2u;
    if (isArabicCodepoint(baseCp)) d = 1u;
    else if (isStrongLtr(baseCp)) d = 0u;
    clusters[cn++] = {static_cast<uint16_t>(st),
                      static_cast<uint8_t>(i - st), d};
  }

  // Keep '.', '-', '/', ':' inside LTR tokens (e.g. "2.4GHz", "802.11", "192.168.4.1")
  for (size_t i = 1; i + 1 < cn; ++i) {
    if (clusters[i].dir == 2u) {
      const uint16_t ch = logical[clusters[i].start];
      if ((ch == '.' || ch == '-' || ch == '/' || ch == '_' || ch == ':') &&
          clusters[i - 1].dir == 0u && clusters[i + 1].dir == 0u) {
        clusters[i].dir = 0u;
      }
    }
  }
  // Remaining neutrals take RTL paragraph direction (1)
  for (size_t i = 0; i < cn; ++i) {
    if (clusters[i].dir == 2u) clusters[i].dir = 1u;
  }

  // Reverse whole cluster array for RTL paragraph, then re-reverse contiguous LTR runs
  for (size_t l = 0, r = cn - 1; l < r; ++l, --r) {
    const Cluster tmp = clusters[l];
    clusters[l] = clusters[r];
    clusters[r] = tmp;
  }
  for (size_t i = 0; i < cn;) {
    if (clusters[i].dir != 0u) {
      ++i;
      continue;
    }
    size_t j = i;
    while (j + 1 < cn && clusters[j + 1].dir == 0u) ++j;
    for (size_t l = i, r = j; l < r; ++l, --r) {
      const Cluster tmp = clusters[l];
      clusters[l] = clusters[r];
      clusters[r] = tmp;
    }
    i = j + 1u;
  }

  size_t outLen = 0;
  for (size_t i = 0; i < cn && outLen < maxOut; ++i) {
    for (uint8_t k = 0; k < clusters[i].len && outLen < maxOut; ++k) {
      uint16_t cp = logical[clusters[i].start + k];
      if (k == 0 && clusters[i].dir == 1u) cp = mirrorRtlBracket(cp);
      outCps[outLen++] = cp;
    }
  }
  return outLen;
}

bool unicodeTextMetrics(const char* utf8, UnicodeTextMetrics& out,
                        uint8_t font) {
  if (!unicodeNeedsCustomRender(utf8)) return false;
  uint16_t shaped[kMaxShapedChars];
  const size_t n =
      unicodeShapeToVisual(utf8, uiIsRtl(), shaped, kMaxShapedChars);
  if (n == 0) return false;
  const UnicodeGlyphFont& gfont = selectFont(font);
  out.width = measureShapedCps(gfont, shaped, n);
  out.height = gfont.lineHeight;
  return true;
}

#ifdef ARDUINO
int16_t unicodeTextDraw(TFT_eSPI& display, const char* utf8, int32_t x,
                        int32_t y, uint16_t foreground, uint16_t background,
                        uint8_t font) {
  if (!unicodeNeedsCustomRender(utf8)) return 0;
  uint16_t shaped[kMaxShapedChars];
  const size_t n =
      unicodeShapeToVisual(utf8, uiIsRtl(), shaped, kMaxShapedChars);
  if (n == 0) return 0;

  const UnicodeGlyphFont& gfont = selectFont(font);
  const uint16_t totalW = measureShapedCps(gfont, shaped, n);
  const bool opaqueBg = (foreground != background);

  uint16_t palette[4];
  palette[0] = background;
  if (opaqueBg) {
    palette[1] = blendRgb565(foreground, background, 1u);
    palette[2] = blendRgb565(foreground, background, 2u);
    palette[3] = foreground;
    if (totalW > 0) {
      display.fillRect(x, y, totalW, gfont.lineHeight, background);
    }
  } else {
    // Transparent background mode: blend against dark/light theme neutral or draw crisp core
    palette[1] = blendRgb565(foreground, 0x0000u, 1u);
    palette[2] = blendRgb565(foreground, 0x0000u, 2u);
    palette[3] = foreground;
  }

  int32_t penX = x;
  for (size_t i = 0; i < n; ++i) {
    UnicodeGlyphEntry g{};
    if (!findGlyph(gfont, shaped[i], g)) {
      if (!findGlyph(gfont, '?', g)) {
        penX += 5;
        continue;
      }
    }
    if (g.width > 0 && g.height > 0) {
      const int32_t gx = penX + g.xOffset;
      const int32_t gy = y + g.yOffset;
      uint32_t bitIdx = 0;
      for (uint8_t row = 0; row < g.height; ++row) {
        const int32_t py = gy + row;
        if (py < 0 || py >= display.height()) {
          bitIdx += g.width;
          continue;
        }
        uint8_t col = 0;
        while (col < g.width) {
          const uint32_t pIdx = bitIdx + col;
          const uint8_t packed =
              pgm_read_byte(gfont.bitmap + g.bitmapOffset + (pIdx >> 2));
          const uint8_t shift = static_cast<uint8_t>(6u - ((pIdx & 3u) << 1));
          const uint8_t level = (packed >> shift) & 0x03u;
          if (level == 0u || (!opaqueBg && level == 1u)) {
            ++col;
            continue;
          }
          const uint8_t runStart = col;
          ++col;
          while (col < g.width) {
            const uint32_t nIdx = bitIdx + col;
            const uint8_t nPacked =
                pgm_read_byte(gfont.bitmap + g.bitmapOffset + (nIdx >> 2));
            const uint8_t nShift =
                static_cast<uint8_t>(6u - ((nIdx & 3u) << 1));
            if (((nPacked >> nShift) & 0x03u) != level) break;
            ++col;
          }
          const uint16_t color = opaqueBg ? palette[level] : foreground;
          const uint8_t runLen = col - runStart;
          if (runLen == 1u) {
            display.drawPixel(gx + runStart, py, color);
          } else {
            display.drawFastHLine(gx + runStart, py, runLen, color);
          }
        }
        bitIdx += g.width;
      }
    }
    penX += g.xAdvance;
  }
  return static_cast<int16_t>(totalW);
}
#endif

int16_t unicodeTextRenderToBuffer(uint16_t* rgb565Buf, int32_t bufW,
                                  int32_t bufH, const char* utf8, int32_t x,
                                  int32_t y, uint16_t foreground,
                                  uint16_t background, uint8_t font) {
  if (!rgb565Buf || bufW <= 0 || bufH <= 0 || !utf8 || !*utf8) return 0;
  uint16_t shaped[kMaxShapedChars];
  const size_t n =
      unicodeShapeToVisual(utf8, uiIsRtl(), shaped, kMaxShapedChars);
  if (n == 0) return 0;

  const UnicodeGlyphFont& gfont = selectFont(font);
  const uint16_t totalW = measureShapedCps(gfont, shaped, n);
  const bool opaqueBg = (foreground != background);
  uint16_t palette[4] = {
      background,
      blendRgb565(foreground, background, 1u),
      blendRgb565(foreground, background, 2u),
      foreground,
  };

  if (opaqueBg && totalW > 0) {
    for (uint8_t r = 0; r < gfont.lineHeight; ++r) {
      const int32_t py = y + r;
      if (py < 0 || py >= bufH) continue;
      for (uint16_t c = 0; c < totalW; ++c) {
        const int32_t px = x + c;
        if (px >= 0 && px < bufW) rgb565Buf[py * bufW + px] = background;
      }
    }
  }

  int32_t penX = x;
  for (size_t i = 0; i < n; ++i) {
    UnicodeGlyphEntry g{};
    if (!findGlyph(gfont, shaped[i], g) && !findGlyph(gfont, '?', g)) {
      penX += 5;
      continue;
    }
    uint32_t bitIdx = 0;
    for (uint8_t row = 0; row < g.height; ++row) {
      const int32_t py = y + g.yOffset + row;
      for (uint8_t col = 0; col < g.width; ++col, ++bitIdx) {
        if (py < 0 || py >= bufH) continue;
        const int32_t px = penX + g.xOffset + col;
        if (px < 0 || px >= bufW) continue;
        const uint8_t packed =
            pgm_read_byte(gfont.bitmap + g.bitmapOffset + (bitIdx >> 2));
        const uint8_t shift = static_cast<uint8_t>(6u - ((bitIdx & 3u) << 1));
        const uint8_t level = (packed >> shift) & 0x03u;
        if (level == 0u) continue;
        if (opaqueBg) {
          rgb565Buf[py * bufW + px] = palette[level];
        } else {
          rgb565Buf[py * bufW + px] =
              blendRgb565(foreground, rgb565Buf[py * bufW + px], level);
        }
      }
    }
    penX += g.xAdvance;
  }
  return static_cast<int16_t>(totalW);
}
