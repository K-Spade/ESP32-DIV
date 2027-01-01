#pragma once

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "Language.h"

// Undefine Arduino USBHIDKeyboard ASCII wrapper macros if included before us,
// since Ducky::KEY_* enumerators use standard USB HID Boot Usage IDs (0x04..).
#undef KEY_A
#undef KEY_ENTER
#undef KEY_ESC
#undef KEY_BACKSPACE
#undef KEY_TAB
#undef KEY_SPACE
#undef KEY_CAPSLOCK
#undef KEY_PRINTSCREEN
#undef KEY_SCROLLLOCK
#undef KEY_PAUSE
#undef KEY_INSERT
#undef KEY_HOME
#undef KEY_PAGEUP
#undef KEY_DELETE
#undef KEY_END
#undef KEY_PAGEDOWN
#undef KEY_RIGHT
#undef KEY_LEFT
#undef KEY_DOWN
#undef KEY_UP
#undef KEY_NUMLOCK
#undef KEY_F1
#undef KEY_F2
#undef KEY_F3
#undef KEY_F4
#undef KEY_F5
#undef KEY_F6
#undef KEY_F7
#undef KEY_F8
#undef KEY_F9
#undef KEY_F10
#undef KEY_F11
#undef KEY_F12
#undef KEY_F13
#undef KEY_F14
#undef KEY_F15
#undef KEY_F16
#undef KEY_F17
#undef KEY_F18
#undef KEY_F19
#undef KEY_F20
#undef KEY_F21
#undef KEY_F22
#undef KEY_F23
#undef KEY_F24

namespace Ducky {

enum : uint8_t {
  KEY_A = 0x04, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M,
  KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z,
  KEY_1 = 0x1E, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9, KEY_0,
  KEY_ENTER = 0x28, KEY_ESC = 0x29, KEY_BACKSPACE = 0x2A, KEY_TAB = 0x2B, KEY_SPACE = 0x2C,
  KEY_MINUS = 0x2D, KEY_EQUAL = 0x2E, KEY_LEFTBRACE = 0x2F, KEY_RIGHTBRACE = 0x30, KEY_BACKSLASH = 0x31,
  KEY_NONUS_HASH = 0x32,
  KEY_SEMICOLON = 0x33, KEY_APOSTROPHE = 0x34, KEY_GRAVE = 0x35, KEY_COMMA = 0x36, KEY_DOT = 0x37, KEY_SLASH = 0x38,
  KEY_CAPSLOCK = 0x39,
  KEY_F1 = 0x3A, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12,
  KEY_PRINTSCREEN = 0x46, KEY_SCROLLLOCK = 0x47, KEY_PAUSE = 0x48, KEY_INSERT = 0x49,
  KEY_HOME = 0x4A, KEY_PAGEUP = 0x4B, KEY_DELETE = 0x4C, KEY_END = 0x4D, KEY_PAGEDOWN = 0x4E,
  KEY_RIGHT = 0x4F, KEY_LEFT = 0x50, KEY_DOWN = 0x51, KEY_UP = 0x52,
  KEY_NUMLOCK = 0x53, KEY_KP_SLASH = 0x54, KEY_KP_ASTERISK = 0x55, KEY_KP_MINUS = 0x56,
  KEY_KP_PLUS = 0x57, KEY_KP_ENTER = 0x58, KEY_KP_1 = 0x59, KEY_KP_2 = 0x5A,
  KEY_KP_3 = 0x5B, KEY_KP_4 = 0x5C, KEY_KP_5 = 0x5D, KEY_KP_6 = 0x5E,
  KEY_KP_7 = 0x5F, KEY_KP_8 = 0x60, KEY_KP_9 = 0x61, KEY_KP_0 = 0x62,
  KEY_KP_DOT = 0x63, KEY_NONUS_BACKSLASH = 0x64, KEY_APP = 0x65, KEY_KP_EQUAL = 0x67,
  KEY_F13 = 0x68, KEY_F14, KEY_F15, KEY_F16, KEY_F17, KEY_F18,
  KEY_F19, KEY_F20, KEY_F21, KEY_F22, KEY_F23, KEY_F24,
  KEY_INTL_RO = 0x87,
  KEY_INTL_YEN = 0x89
};

enum : uint8_t {
  MOD_CTRL = 0x01, MOD_SHIFT = 0x02, MOD_ALT = 0x04, MOD_GUI = 0x08,
  MOD_RCTRL = 0x10, MOD_RSHIFT = 0x20, MOD_RALT = 0x40, MOD_RGUI = 0x80
};

// 35 National HID Keyboard Layouts (0..8 preserve original V1.90 enum slots!)
enum class KeyboardLayout : uint8_t {
  US = 0,
  ES = 1,
  LATAM = 2,
  UK = 3,
  DE = 4,
  FR = 5,
  IT = 6,
  PT = 7,
  Brazil = 8,
  CS_QWERTZ = 9,
  CS_QWERTY = 10,
  SK_QWERTZ = 11,
  PL = 12,
  DE_CH = 13,
  FR_BE = 14,
  FR_CA = 15,
  NL = 16,
  HU = 17,
  RO = 18,
  HR = 19,
  SV = 20,
  FI = 21,
  DA = 22,
  NO = 23,
  TR = 24,
  EL = 25,
  RU = 26,
  UK_UA = 27,
  BG = 28,
  VI = 29,
  ID = 30,
  JA = 31,
  KO = 32,
  AR = 33,
  Custom = 34,
  Count = 35
};

struct KeyStroke {
  uint8_t usage;
  uint8_t mods;
  constexpr KeyStroke(uint8_t key = 0, uint8_t modifiers = 0)
      : usage(key), mods(modifiers) {}
};

// Supports optional dead-key stroke followed by base stroke (e.g. Czech ˇ + R -> Ř).
struct UnicodeKeySeq {
  uint8_t deadUsage = 0;
  uint8_t deadMods = 0;
  uint8_t usage = 0;
  uint8_t mods = 0;

  constexpr UnicodeKeySeq() = default;
  constexpr UnicodeKeySeq(KeyStroke single)
      : deadUsage(0), deadMods(0), usage(single.usage), mods(single.mods) {}
  constexpr UnicodeKeySeq(uint8_t u, uint8_t m)
      : deadUsage(0), deadMods(0), usage(u), mods(m) {}
  constexpr UnicodeKeySeq(uint8_t du, uint8_t dm, uint8_t u, uint8_t m)
      : deadUsage(du), deadMods(dm), usage(u), mods(m) {}
};

inline const char* layoutCode(KeyboardLayout layout) {
  switch (layout) {
    case KeyboardLayout::US: return "US";
    case KeyboardLayout::ES: return "ES";
    case KeyboardLayout::LATAM: return "LATAM";
    case KeyboardLayout::UK: return "UK";
    case KeyboardLayout::DE: return "DE";
    case KeyboardLayout::FR: return "FR";
    case KeyboardLayout::IT: return "IT";
    case KeyboardLayout::PT: return "PT";
    case KeyboardLayout::Brazil: return "BR";
    case KeyboardLayout::CS_QWERTZ: return "CS";
    case KeyboardLayout::CS_QWERTY: return "CS-QWERTY";
    case KeyboardLayout::SK_QWERTZ: return "SK";
    case KeyboardLayout::PL: return "PL";
    case KeyboardLayout::DE_CH: return "DE-CH";
    case KeyboardLayout::FR_BE: return "FR-BE";
    case KeyboardLayout::FR_CA: return "FR-CA";
    case KeyboardLayout::NL: return "NL";
    case KeyboardLayout::HU: return "HU";
    case KeyboardLayout::RO: return "RO";
    case KeyboardLayout::HR: return "HR";
    case KeyboardLayout::SV: return "SV";
    case KeyboardLayout::FI: return "FI";
    case KeyboardLayout::DA: return "DA";
    case KeyboardLayout::NO: return "NO";
    case KeyboardLayout::TR: return "TR";
    case KeyboardLayout::EL: return "EL";
    case KeyboardLayout::RU: return "RU";
    case KeyboardLayout::UK_UA: return "UA";
    case KeyboardLayout::BG: return "BG";
    case KeyboardLayout::VI: return "VI";
    case KeyboardLayout::ID: return "ID";
    case KeyboardLayout::JA: return "JA";
    case KeyboardLayout::KO: return "KO";
    case KeyboardLayout::AR: return "AR";
    case KeyboardLayout::Custom: return "CUSTOM";
    default: return "US";
  }
}

inline const char* layoutName(KeyboardLayout layout) {
  switch (layout) {
    case KeyboardLayout::US: return "English (US)";
    case KeyboardLayout::ES: return "Español (ES)";
    case KeyboardLayout::LATAM: return "Español (LATAM)";
    case KeyboardLayout::UK: return "English (UK)";
    case KeyboardLayout::DE: return "Deutsch (DE)";
    case KeyboardLayout::FR: return "Français (AZERTY)";
    case KeyboardLayout::IT: return "Italiano (IT)";
    case KeyboardLayout::PT: return "Português (PT)";
    case KeyboardLayout::Brazil: return "Português (BR ABNT2)";
    case KeyboardLayout::CS_QWERTZ: return "Čeština (QWERTZ)";
    case KeyboardLayout::CS_QWERTY: return "Čeština (QWERTY)";
    case KeyboardLayout::SK_QWERTZ: return "Slovenčina (QWERTZ)";
    case KeyboardLayout::PL: return "Polski (Programisty)";
    case KeyboardLayout::DE_CH: return "Deutsch (Schweiz)";
    case KeyboardLayout::FR_BE: return "Français (Belgique)";
    case KeyboardLayout::FR_CA: return "Français (Canada)";
    case KeyboardLayout::NL: return "Nederlands (NL)";
    case KeyboardLayout::HU: return "Magyar (QWERTZ)";
    case KeyboardLayout::RO: return "Română (Standard)";
    case KeyboardLayout::HR: return "Hrvatski (QWERTZ)";
    case KeyboardLayout::SV: return "Svenska (SE)";
    case KeyboardLayout::FI: return "Suomi (FI)";
    case KeyboardLayout::DA: return "Dansk (DK)";
    case KeyboardLayout::NO: return "Norsk (NO)";
    case KeyboardLayout::TR: return "Türkçe (Q)";
    case KeyboardLayout::EL: return "Ελληνικά (EL)";
    case KeyboardLayout::RU: return "Русский (ЙЦУКЕН)";
    case KeyboardLayout::UK_UA: return "Українська (UA)";
    case KeyboardLayout::BG: return "Български (Фонет.)";
    case KeyboardLayout::VI: return "Tiếng Việt (US/VI)";
    case KeyboardLayout::ID: return "Indonesia (US)";
    case KeyboardLayout::JA: return "日本語 (JIS 106/109)";
    case KeyboardLayout::KO: return "한국어 (2-Set)";
    case KeyboardLayout::AR: return "العربية (101)";
    case KeyboardLayout::Custom: return "Custom SD layout";
    default: return "English (US)";
  }
}

inline bool parseLayoutCodeRaw(const char* rawCode, KeyboardLayout& layout) {
  if (!rawCode || !*rawCode) return false;
  char up[20];
  size_t n = 0;
  for (const char* p = rawCode; *p && n + 1 < sizeof(up); ++p) {
    char c = *p;
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    if (c == '_') c = '-';
    up[n++] = c;
  }
  up[n] = '\0';

  if (strcmp(up, "US") == 0 || strcmp(up, "EN") == 0 || strcmp(up, "EN-US") == 0) layout = KeyboardLayout::US;
  else if (strcmp(up, "UK") == 0 || strcmp(up, "GB") == 0 || strcmp(up, "EN-GB") == 0) layout = KeyboardLayout::UK;
  else if (strcmp(up, "CS") == 0 || strcmp(up, "CZ") == 0 || strcmp(up, "CS-CZ") == 0 || strcmp(up, "CS-QWERTZ") == 0) layout = KeyboardLayout::CS_QWERTZ;
  else if (strcmp(up, "CS-QWERTY") == 0 || strcmp(up, "CZ-QWERTY") == 0) layout = KeyboardLayout::CS_QWERTY;
  else if (strcmp(up, "SK") == 0 || strcmp(up, "SK-SK") == 0 || strcmp(up, "SK-QWERTZ") == 0) layout = KeyboardLayout::SK_QWERTZ;
  else if (strcmp(up, "PL") == 0 || strcmp(up, "PL-PL") == 0) layout = KeyboardLayout::PL;
  else if (strcmp(up, "DE") == 0 || strcmp(up, "DE-DE") == 0) layout = KeyboardLayout::DE;
  else if (strcmp(up, "DE-CH") == 0 || strcmp(up, "CH") == 0) layout = KeyboardLayout::DE_CH;
  else if (strcmp(up, "FR") == 0 || strcmp(up, "FR-FR") == 0) layout = KeyboardLayout::FR;
  else if (strcmp(up, "FR-BE") == 0 || strcmp(up, "BE") == 0) layout = KeyboardLayout::FR_BE;
  else if (strcmp(up, "FR-CA") == 0 || strcmp(up, "CA-FR") == 0) layout = KeyboardLayout::FR_CA;
  else if (strcmp(up, "ES") == 0 || strcmp(up, "ES-ES") == 0) layout = KeyboardLayout::ES;
  else if (strcmp(up, "LATAM") == 0 || strcmp(up, "ES-LATAM") == 0 || strcmp(up, "ES-MX") == 0) layout = KeyboardLayout::LATAM;
  else if (strcmp(up, "IT") == 0 || strcmp(up, "IT-IT") == 0) layout = KeyboardLayout::IT;
  else if (strcmp(up, "PT") == 0 || strcmp(up, "PT-PT") == 0) layout = KeyboardLayout::PT;
  else if (strcmp(up, "BR") == 0 || strcmp(up, "PT-BR") == 0) layout = KeyboardLayout::Brazil;
  else if (strcmp(up, "NL") == 0 || strcmp(up, "NL-NL") == 0) layout = KeyboardLayout::NL;
  else if (strcmp(up, "HU") == 0 || strcmp(up, "HU-HU") == 0) layout = KeyboardLayout::HU;
  else if (strcmp(up, "RO") == 0 || strcmp(up, "RO-RO") == 0) layout = KeyboardLayout::RO;
  else if (strcmp(up, "HR") == 0 || strcmp(up, "HR-HR") == 0 || strcmp(up, "SR") == 0 || strcmp(up, "SL") == 0) layout = KeyboardLayout::HR;
  else if (strcmp(up, "SV") == 0 || strcmp(up, "SE") == 0 || strcmp(up, "SV-SE") == 0) layout = KeyboardLayout::SV;
  else if (strcmp(up, "FI") == 0 || strcmp(up, "FI-FI") == 0) layout = KeyboardLayout::FI;
  else if (strcmp(up, "DA") == 0 || strcmp(up, "DK") == 0 || strcmp(up, "DA-DK") == 0) layout = KeyboardLayout::DA;
  else if (strcmp(up, "NO") == 0 || strcmp(up, "NB") == 0 || strcmp(up, "NO-NO") == 0) layout = KeyboardLayout::NO;
  else if (strcmp(up, "TR") == 0 || strcmp(up, "TR-TR") == 0) layout = KeyboardLayout::TR;
  else if (strcmp(up, "EL") == 0 || strcmp(up, "GR") == 0 || strcmp(up, "EL-GR") == 0) layout = KeyboardLayout::EL;
  else if (strcmp(up, "RU") == 0 || strcmp(up, "RU-RU") == 0) layout = KeyboardLayout::RU;
  else if (strcmp(up, "UA") == 0 || strcmp(up, "UK-UA") == 0) layout = KeyboardLayout::UK_UA;
  else if (strcmp(up, "BG") == 0 || strcmp(up, "BG-BG") == 0) layout = KeyboardLayout::BG;
  else if (strcmp(up, "VI") == 0 || strcmp(up, "VN") == 0) layout = KeyboardLayout::VI;
  else if (strcmp(up, "ID") == 0 || strcmp(up, "MS") == 0 || strcmp(up, "TL") == 0) layout = KeyboardLayout::ID;
  else if (strcmp(up, "JA") == 0 || strcmp(up, "JP") == 0 || strcmp(up, "JA-JP") == 0) layout = KeyboardLayout::JA;
  else if (strcmp(up, "KO") == 0 || strcmp(up, "KR") == 0 || strcmp(up, "KO-KR") == 0) layout = KeyboardLayout::KO;
  else if (strcmp(up, "AR") == 0 || strcmp(up, "AR-SA") == 0) layout = KeyboardLayout::AR;
  else if (strcmp(up, "CUSTOM") == 0) layout = KeyboardLayout::Custom;
  else return false;
  return true;
}

inline KeyboardLayout defaultLayoutForLanguage(UiLanguage lang) {
  switch (lang) {
    case UiLanguage::Spanish: return KeyboardLayout::ES;
    case UiLanguage::Russian: return KeyboardLayout::RU;
    case UiLanguage::Portuguese: return KeyboardLayout::PT;
    case UiLanguage::Japanese: return KeyboardLayout::JA;
    case UiLanguage::Korean: return KeyboardLayout::KO;
    case UiLanguage::Czech: return KeyboardLayout::CS_QWERTZ;
    case UiLanguage::Slovak: return KeyboardLayout::SK_QWERTZ;
    case UiLanguage::Polish: return KeyboardLayout::PL;
    case UiLanguage::German: return KeyboardLayout::DE;
    case UiLanguage::French: return KeyboardLayout::FR;
    case UiLanguage::Italian: return KeyboardLayout::IT;
    case UiLanguage::Dutch: return KeyboardLayout::NL;
    case UiLanguage::Hungarian: return KeyboardLayout::HU;
    case UiLanguage::Romanian: return KeyboardLayout::RO;
    case UiLanguage::Croatian: return KeyboardLayout::HR;
    case UiLanguage::Ukrainian: return KeyboardLayout::UK_UA;
    case UiLanguage::Bulgarian: return KeyboardLayout::BG;
    case UiLanguage::Greek: return KeyboardLayout::EL;
    case UiLanguage::Turkish: return KeyboardLayout::TR;
    case UiLanguage::Swedish: return KeyboardLayout::SV;
    case UiLanguage::Finnish: return KeyboardLayout::FI;
    case UiLanguage::Danish: return KeyboardLayout::DA;
    case UiLanguage::Norwegian: return KeyboardLayout::NO;
    case UiLanguage::Vietnamese: return KeyboardLayout::VI;
    case UiLanguage::Indonesian:
    case UiLanguage::Malay:
    case UiLanguage::Filipino: return KeyboardLayout::ID;
    case UiLanguage::Arabic: return KeyboardLayout::AR;
    default: return KeyboardLayout::US;
  }
}

inline KeyStroke usKeyFromChar(char c) {
  if (c >= 'a' && c <= 'z') return {static_cast<uint8_t>(KEY_A + (c - 'a')), 0};
  if (c >= 'A' && c <= 'Z') return {static_cast<uint8_t>(KEY_A + (c - 'A')), MOD_SHIFT};
  if (c >= '1' && c <= '9') return {static_cast<uint8_t>(KEY_1 + (c - '1')), 0};
  if (c == '0') return {KEY_0, 0};
  switch (c) {
    case '!': return {KEY_1, MOD_SHIFT}; case '@': return {KEY_2, MOD_SHIFT};
    case '#': return {KEY_3, MOD_SHIFT}; case '$': return {KEY_4, MOD_SHIFT};
    case '%': return {KEY_5, MOD_SHIFT}; case '^': return {KEY_6, MOD_SHIFT};
    case '&': return {KEY_7, MOD_SHIFT}; case '*': return {KEY_8, MOD_SHIFT};
    case '(': return {KEY_9, MOD_SHIFT}; case ')': return {KEY_0, MOD_SHIFT};
    case ' ': return {KEY_SPACE, 0}; case '\n': case '\r': return {KEY_ENTER, 0};
    case '\t': return {KEY_TAB, 0};
    case '-': return {KEY_MINUS, 0}; case '_': return {KEY_MINUS, MOD_SHIFT};
    case '=': return {KEY_EQUAL, 0}; case '+': return {KEY_EQUAL, MOD_SHIFT};
    case '[': return {KEY_LEFTBRACE, 0}; case '{': return {KEY_LEFTBRACE, MOD_SHIFT};
    case ']': return {KEY_RIGHTBRACE, 0}; case '}': return {KEY_RIGHTBRACE, MOD_SHIFT};
    case '\\': return {KEY_BACKSLASH, 0}; case '|': return {KEY_BACKSLASH, MOD_SHIFT};
    case ';': return {KEY_SEMICOLON, 0}; case ':': return {KEY_SEMICOLON, MOD_SHIFT};
    case '\'': return {KEY_APOSTROPHE, 0}; case '"': return {KEY_APOSTROPHE, MOD_SHIFT};
    case ',': return {KEY_COMMA, 0}; case '<': return {KEY_COMMA, MOD_SHIFT};
    case '.': return {KEY_DOT, 0}; case '>': return {KEY_DOT, MOD_SHIFT};
    case '/': return {KEY_SLASH, 0}; case '?': return {KEY_SLASH, MOD_SHIFT};
    case '`': return {KEY_GRAVE, 0}; case '~': return {KEY_GRAVE, MOD_SHIFT};
    default: return {};
  }
}

// ASCII 0x20..0x7E resolver for all 35 national layouts
inline UnicodeKeySeq asciiSeqForLayout(char c, KeyboardLayout layout,
                                       const KeyStroke* customTable = nullptr,
                                       bool hasCustom = false) {
  if (layout == KeyboardLayout::Custom && hasCustom && customTable &&
      c >= 0x20 && c <= 0x7E) {
    return UnicodeKeySeq(customTable[static_cast<uint8_t>(c) - 0x20]);
  }

  KeyStroke k = usKeyFromChar(c);
  const bool upper = (c >= 'A' && c <= 'Z');
  const char lower = upper ? static_cast<char>(c - 'A' + 'a') : c;

  // QWERTZ Y/Z swap family
  const bool isQwertz = (layout == KeyboardLayout::DE ||
                         layout == KeyboardLayout::DE_CH ||
                         layout == KeyboardLayout::CS_QWERTZ ||
                         layout == KeyboardLayout::SK_QWERTZ ||
                         layout == KeyboardLayout::HU ||
                         layout == KeyboardLayout::HR);
  if (isQwertz) {
    if (lower == 'y') return UnicodeKeySeq(KEY_Z, upper ? MOD_SHIFT : 0);
    if (lower == 'z') return UnicodeKeySeq(KEY_Y, upper ? MOD_SHIFT : 0);
  }

  // Czech & Slovak layouts (digits require Shift on top row!)
  if (layout == KeyboardLayout::CS_QWERTZ ||
      layout == KeyboardLayout::CS_QWERTY ||
      layout == KeyboardLayout::SK_QWERTZ) {
    if (c >= '1' && c <= '9') return UnicodeKeySeq(static_cast<uint8_t>(KEY_1 + (c - '1')), MOD_SHIFT);
    if (c == '0') return UnicodeKeySeq(KEY_0, MOD_SHIFT);
    const bool sk = (layout == KeyboardLayout::SK_QWERTZ);
    switch (c) {
      case '+': return UnicodeKeySeq(KEY_1, 0);
      case '-': return UnicodeKeySeq(KEY_SLASH, 0);
      case '_': return UnicodeKeySeq(KEY_SLASH, MOD_SHIFT);
      case '=': return UnicodeKeySeq(KEY_MINUS, 0);
      case '%': return UnicodeKeySeq(KEY_MINUS, MOD_SHIFT);
      case ')': return UnicodeKeySeq(KEY_RIGHTBRACE, 0);
      case '(': return UnicodeKeySeq(KEY_RIGHTBRACE, MOD_SHIFT);
      case ':': return UnicodeKeySeq(KEY_DOT, MOD_SHIFT);
      case ';': return UnicodeKeySeq(KEY_GRAVE, 0);
      case '"': return UnicodeKeySeq(KEY_SEMICOLON, MOD_SHIFT);
      case '!': return UnicodeKeySeq(KEY_APOSTROPHE, MOD_SHIFT);
      case '?': return UnicodeKeySeq(KEY_COMMA, MOD_SHIFT);
      case '/': return UnicodeKeySeq(KEY_LEFTBRACE, MOD_SHIFT);
      case '\'': return UnicodeKeySeq(KEY_BACKSLASH, MOD_SHIFT);
      case '@': return UnicodeKeySeq(KEY_V, MOD_RALT);
      case '#': return UnicodeKeySeq(KEY_X, MOD_RALT);
      case '$': return UnicodeKeySeq(sk ? KEY_4 : KEY_SEMICOLON, MOD_RALT);
      case '&': return UnicodeKeySeq(KEY_C, MOD_RALT);
      case '*': return UnicodeKeySeq(KEY_SLASH, MOD_RALT);
      case '[': return UnicodeKeySeq(KEY_F, MOD_RALT);
      case ']': return UnicodeKeySeq(KEY_G, MOD_RALT);
      case '{': return UnicodeKeySeq(KEY_B, MOD_RALT);
      case '}': return UnicodeKeySeq(KEY_N, MOD_RALT);
      case '\\': return UnicodeKeySeq(KEY_Q, MOD_RALT);
      case '|': return UnicodeKeySeq(KEY_W, MOD_RALT);
      case '<': return UnicodeKeySeq(KEY_COMMA, MOD_RALT);
      case '>': return UnicodeKeySeq(KEY_DOT, MOD_RALT);
      case '~': return UnicodeKeySeq(KEY_1, MOD_RALT);
      case '^': return UnicodeKeySeq(KEY_3, MOD_RALT, KEY_SPACE, 0);
      case '`': return UnicodeKeySeq(KEY_7, MOD_RALT, KEY_SPACE, 0);
      default: return UnicodeKeySeq(k);
    }
  }

  // German (DE), Swiss German (DE_CH), Hungarian (HU), Croatian (HR)
  if (layout == KeyboardLayout::DE || layout == KeyboardLayout::DE_CH ||
      layout == KeyboardLayout::HU || layout == KeyboardLayout::HR) {
    if (layout == KeyboardLayout::HU) {
      if (c == '0') return UnicodeKeySeq(KEY_GRAVE, 0);
      switch (c) {
        case '@': return UnicodeKeySeq(KEY_V, MOD_RALT);
        case '#': return UnicodeKeySeq(KEY_X, MOD_RALT);
        case '$': return UnicodeKeySeq(KEY_SEMICOLON, MOD_RALT);
        case '&': return UnicodeKeySeq(KEY_C, MOD_RALT);
        case '*': return UnicodeKeySeq(KEY_SLASH, MOD_RALT);
        case '[': return UnicodeKeySeq(KEY_F, MOD_RALT);
        case ']': return UnicodeKeySeq(KEY_G, MOD_RALT);
        case '{': return UnicodeKeySeq(KEY_B, MOD_RALT);
        case '}': return UnicodeKeySeq(KEY_N, MOD_RALT);
        case '\\': return UnicodeKeySeq(KEY_Q, MOD_RALT);
        case '|': return UnicodeKeySeq(KEY_W, MOD_RALT);
        case '<': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, 0);
        case '>': return UnicodeKeySeq(KEY_DOT, MOD_RALT);
        case '-': return UnicodeKeySeq(KEY_SLASH, 0);
        case '_': return UnicodeKeySeq(KEY_SLASH, MOD_SHIFT);
        case '+': return UnicodeKeySeq(KEY_3, MOD_SHIFT);
        case '=': return UnicodeKeySeq(KEY_7, MOD_SHIFT);
        case '(': return UnicodeKeySeq(KEY_8, MOD_SHIFT);
        case ')': return UnicodeKeySeq(KEY_9, MOD_SHIFT);
        case '/': return UnicodeKeySeq(KEY_6, MOD_SHIFT);
        case '?': return UnicodeKeySeq(KEY_COMMA, MOD_SHIFT);
        case ':': return UnicodeKeySeq(KEY_DOT, MOD_SHIFT);
        case ';': return UnicodeKeySeq(KEY_COMMA, MOD_RALT);
        case '"': return UnicodeKeySeq(KEY_2, MOD_SHIFT);
        case '\'': return UnicodeKeySeq(KEY_1, MOD_SHIFT);
        case '!': return UnicodeKeySeq(KEY_4, MOD_SHIFT);
        default: return UnicodeKeySeq(k);
      }
    }
    switch (c) {
      case '@': return (layout == KeyboardLayout::DE_CH)
                           ? UnicodeKeySeq(KEY_2, MOD_RALT)
                           : (layout == KeyboardLayout::HR
                                  ? UnicodeKeySeq(KEY_V, MOD_RALT)
                                  : UnicodeKeySeq(KEY_Q, MOD_RALT));
      case '#': return (layout == KeyboardLayout::DE)
                           ? UnicodeKeySeq(KEY_BACKSLASH, 0)
                           : UnicodeKeySeq(KEY_3, MOD_RALT);
      case '^': return UnicodeKeySeq(KEY_GRAVE, 0, KEY_SPACE, 0);
      case '&': return UnicodeKeySeq(KEY_6, MOD_SHIFT);
      case '*': return UnicodeKeySeq(KEY_RIGHTBRACE, MOD_SHIFT);
      case '(': return UnicodeKeySeq(KEY_8, MOD_SHIFT);
      case ')': return UnicodeKeySeq(KEY_9, MOD_SHIFT);
      case '-': return UnicodeKeySeq(KEY_SLASH, 0);
      case '_': return UnicodeKeySeq(KEY_SLASH, MOD_SHIFT);
      case '=': return UnicodeKeySeq(KEY_0, MOD_SHIFT);
      case '+': return UnicodeKeySeq(KEY_RIGHTBRACE, 0);
      case '[': return (layout == KeyboardLayout::HR)
                           ? UnicodeKeySeq(KEY_F, MOD_RALT)
                           : UnicodeKeySeq(KEY_8, MOD_RALT);
      case ']': return (layout == KeyboardLayout::HR)
                           ? UnicodeKeySeq(KEY_G, MOD_RALT)
                           : UnicodeKeySeq(KEY_9, MOD_RALT);
      case '\\': return (layout == KeyboardLayout::HR)
                            ? UnicodeKeySeq(KEY_Q, MOD_RALT)
                            : UnicodeKeySeq(KEY_MINUS, MOD_RALT);
      case '{': return (layout == KeyboardLayout::HR)
                           ? UnicodeKeySeq(KEY_B, MOD_RALT)
                           : UnicodeKeySeq(KEY_7, MOD_RALT);
      case '}': return (layout == KeyboardLayout::HR)
                           ? UnicodeKeySeq(KEY_N, MOD_RALT)
                           : UnicodeKeySeq(KEY_0, MOD_RALT);
      case ';': return UnicodeKeySeq(KEY_COMMA, MOD_SHIFT);
      case ':': return UnicodeKeySeq(KEY_DOT, MOD_SHIFT);
      case '\'': return UnicodeKeySeq(KEY_BACKSLASH, MOD_SHIFT);
      case '"': return UnicodeKeySeq(KEY_2, MOD_SHIFT);
      case '/': return UnicodeKeySeq(KEY_7, MOD_SHIFT);
      case '?': return UnicodeKeySeq(KEY_MINUS, MOD_SHIFT);
      case '<': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, 0);
      case '>': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, MOD_SHIFT);
      case '|': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, MOD_RALT);
      default: return UnicodeKeySeq(k);
    }
  }

  // French AZERTY (FR & FR_BE)
  if (layout == KeyboardLayout::FR || layout == KeyboardLayout::FR_BE) {
    const bool be = (layout == KeyboardLayout::FR_BE);
    if (lower == 'a') return UnicodeKeySeq(KEY_Q, upper ? MOD_SHIFT : 0);
    if (lower == 'q') return UnicodeKeySeq(KEY_A, upper ? MOD_SHIFT : 0);
    if (lower == 'w') return UnicodeKeySeq(KEY_Z, upper ? MOD_SHIFT : 0);
    if (lower == 'z') return UnicodeKeySeq(KEY_W, upper ? MOD_SHIFT : 0);
    if (lower == 'm') return UnicodeKeySeq(KEY_SEMICOLON, upper ? MOD_SHIFT : 0);
    if (c >= '1' && c <= '9') return UnicodeKeySeq(static_cast<uint8_t>(KEY_1 + (c - '1')), MOD_SHIFT);
    if (c == '0') return UnicodeKeySeq(KEY_0, MOD_SHIFT);
    switch (c) {
      case '&': return UnicodeKeySeq(KEY_1, 0);
      case '"': return UnicodeKeySeq(KEY_3, 0);
      case '\'': return UnicodeKeySeq(KEY_4, 0);
      case '(': return UnicodeKeySeq(KEY_5, 0);
      case '-': return UnicodeKeySeq(be ? KEY_EQUAL : KEY_6, 0);
      case '_': return UnicodeKeySeq(be ? KEY_EQUAL : KEY_8, be ? MOD_SHIFT : 0);
      case ')': return UnicodeKeySeq(KEY_MINUS, 0);
      case '=': return UnicodeKeySeq(be ? KEY_SLASH : KEY_EQUAL, 0);
      case '+': return UnicodeKeySeq(be ? KEY_SLASH : KEY_EQUAL, MOD_SHIFT);
      case '@': return UnicodeKeySeq(be ? KEY_2 : KEY_0, MOD_RALT);
      case '#': return UnicodeKeySeq(KEY_3, MOD_RALT);
      case '$': return UnicodeKeySeq(KEY_RIGHTBRACE, 0);
      case '*': return UnicodeKeySeq(KEY_BACKSLASH, 0);
      case '[': return UnicodeKeySeq(be ? KEY_LEFTBRACE : KEY_5, MOD_RALT);
      case ']': return UnicodeKeySeq(be ? KEY_RIGHTBRACE : KEY_MINUS, MOD_RALT);
      case '\\': return UnicodeKeySeq(be ? KEY_NONUS_BACKSLASH : KEY_8, MOD_RALT);
      case '{': return UnicodeKeySeq(be ? KEY_9 : KEY_4, MOD_RALT);
      case '}': return UnicodeKeySeq(be ? KEY_0 : KEY_EQUAL, MOD_RALT);
      case ';': return UnicodeKeySeq(KEY_COMMA, 0);
      case ':': return UnicodeKeySeq(KEY_DOT, 0);
      case ',': return UnicodeKeySeq(KEY_M, 0);
      case '.': return UnicodeKeySeq(KEY_COMMA, MOD_SHIFT);
      case '/': return UnicodeKeySeq(KEY_DOT, MOD_SHIFT);
      case '?': return UnicodeKeySeq(KEY_M, MOD_SHIFT);
      case '!': return UnicodeKeySeq(be ? KEY_8 : KEY_SLASH, 0);
      case '<': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, 0);
      case '>': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, MOD_SHIFT);
      case '|': return UnicodeKeySeq(be ? KEY_1 : KEY_6, MOD_RALT);
      default: return UnicodeKeySeq(k);
    }
  }

  // Nordic family (SV, FI, DA, NO)
  if (layout == KeyboardLayout::SV || layout == KeyboardLayout::FI ||
      layout == KeyboardLayout::DA || layout == KeyboardLayout::NO) {
    switch (c) {
      case '"': return UnicodeKeySeq(KEY_2, MOD_SHIFT);
      case '@': return UnicodeKeySeq(KEY_2, MOD_RALT);
      case '$': return UnicodeKeySeq(KEY_4, MOD_RALT);
      case '&': return UnicodeKeySeq(KEY_6, MOD_SHIFT);
      case '/': return UnicodeKeySeq(KEY_7, MOD_SHIFT);
      case '(': return UnicodeKeySeq(KEY_8, MOD_SHIFT);
      case ')': return UnicodeKeySeq(KEY_9, MOD_SHIFT);
      case '=': return UnicodeKeySeq(KEY_0, MOD_SHIFT);
      case '{': return UnicodeKeySeq(KEY_7, MOD_RALT);
      case '[': return UnicodeKeySeq(KEY_8, MOD_RALT);
      case ']': return UnicodeKeySeq(KEY_9, MOD_RALT);
      case '}': return UnicodeKeySeq(KEY_0, MOD_RALT);
      case '+': return UnicodeKeySeq(KEY_MINUS, 0);
      case '?': return UnicodeKeySeq(KEY_MINUS, MOD_SHIFT);
      case '\\': return UnicodeKeySeq(KEY_MINUS, MOD_RALT);
      case '-': return UnicodeKeySeq(KEY_SLASH, 0);
      case '_': return UnicodeKeySeq(KEY_SLASH, MOD_SHIFT);
      case ';': return UnicodeKeySeq(KEY_COMMA, MOD_SHIFT);
      case ':': return UnicodeKeySeq(KEY_DOT, MOD_SHIFT);
      case '\'': return UnicodeKeySeq(KEY_BACKSLASH, 0);
      case '*': return UnicodeKeySeq(KEY_BACKSLASH, MOD_SHIFT);
      case '<': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, 0);
      case '>': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, MOD_SHIFT);
      case '|': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, MOD_RALT);
      case '~': return UnicodeKeySeq(KEY_RIGHTBRACE, MOD_RALT, KEY_SPACE, 0);
      case '^': return UnicodeKeySeq(KEY_RIGHTBRACE, MOD_SHIFT, KEY_SPACE, 0);
      default: return UnicodeKeySeq(k);
    }
  }

  // Spanish / LATAM / Italian / Portuguese / Brazil / Turkish Q / Canadian French
  if (layout == KeyboardLayout::ES || layout == KeyboardLayout::LATAM ||
      layout == KeyboardLayout::IT || layout == KeyboardLayout::PT ||
      layout == KeyboardLayout::Brazil || layout == KeyboardLayout::TR) {
    const bool spanish = (layout == KeyboardLayout::ES || layout == KeyboardLayout::LATAM);
    if (layout == KeyboardLayout::TR) {
      if (c == 'i') return UnicodeKeySeq(KEY_APOSTROPHE, 0);
      if (c == 'I') return UnicodeKeySeq(KEY_I, MOD_SHIFT);
      switch (c) {
        case '@': return UnicodeKeySeq(KEY_Q, MOD_RALT);
        case '#': return UnicodeKeySeq(KEY_3, MOD_RALT);
        case '$': return UnicodeKeySeq(KEY_4, MOD_RALT);
        case '&': return UnicodeKeySeq(KEY_6, MOD_SHIFT);
        case '/': return UnicodeKeySeq(KEY_7, MOD_SHIFT);
        case '(': return UnicodeKeySeq(KEY_8, MOD_SHIFT);
        case ')': return UnicodeKeySeq(KEY_9, MOD_SHIFT);
        case '=': return UnicodeKeySeq(KEY_0, MOD_SHIFT);
        case '*': return UnicodeKeySeq(KEY_MINUS, 0);
        case '?': return UnicodeKeySeq(KEY_MINUS, MOD_SHIFT);
        case '-': return UnicodeKeySeq(KEY_EQUAL, 0);
        case '_': return UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT);
        case '{': return UnicodeKeySeq(KEY_7, MOD_RALT);
        case '[': return UnicodeKeySeq(KEY_8, MOD_RALT);
        case ']': return UnicodeKeySeq(KEY_9, MOD_RALT);
        case '}': return UnicodeKeySeq(KEY_0, MOD_RALT);
        case '\\': return UnicodeKeySeq(KEY_MINUS, MOD_RALT);
        case '.': return UnicodeKeySeq(KEY_SLASH, 0);
        case ':': return UnicodeKeySeq(KEY_SLASH, MOD_SHIFT);
        case ',': return UnicodeKeySeq(KEY_BACKSLASH, 0);
        case ';': return UnicodeKeySeq(KEY_BACKSLASH, MOD_SHIFT);
        case '"': return UnicodeKeySeq(KEY_GRAVE, 0);
        case '\'': return UnicodeKeySeq(KEY_2, MOD_SHIFT);
        case '<': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, 0);
        case '>': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, MOD_SHIFT);
        case '|': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, MOD_RALT);
        default: return UnicodeKeySeq(k);
      }
    }
    switch (c) {
      case '@': return UnicodeKeySeq(KEY_2, MOD_RALT);
      case '#': return UnicodeKeySeq(KEY_3, MOD_RALT);
      case '"': return UnicodeKeySeq(KEY_2, MOD_SHIFT);
      case '&': return UnicodeKeySeq(KEY_6, MOD_SHIFT);
      case '(': return UnicodeKeySeq(KEY_8, MOD_SHIFT);
      case ')': return UnicodeKeySeq(KEY_9, MOD_SHIFT);
      case '=': return UnicodeKeySeq(KEY_0, MOD_SHIFT);
      case '[': return UnicodeKeySeq(KEY_LEFTBRACE, MOD_RALT);
      case ']': return UnicodeKeySeq(KEY_RIGHTBRACE, MOD_RALT);
      case '{': return UnicodeKeySeq(KEY_APOSTROPHE, MOD_RALT);
      case '}': return UnicodeKeySeq(KEY_BACKSLASH, MOD_RALT);
      case ';': return UnicodeKeySeq(KEY_COMMA, MOD_SHIFT);
      case ':': return UnicodeKeySeq(KEY_DOT, MOD_SHIFT);
      case '<': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, 0);
      case '>': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, MOD_SHIFT);
      default: break;
    }
    if (spanish) {
      switch (c) {
        case '-': return UnicodeKeySeq(KEY_SLASH, 0);
        case '_': return UnicodeKeySeq(KEY_SLASH, MOD_SHIFT);
        case '+': return UnicodeKeySeq(KEY_RIGHTBRACE, 0);
        case '*': return UnicodeKeySeq(KEY_RIGHTBRACE, MOD_SHIFT);
        case '\\': return UnicodeKeySeq(KEY_GRAVE, MOD_RALT);
        case '/': return UnicodeKeySeq(KEY_7, MOD_SHIFT);
        case '?': return UnicodeKeySeq(KEY_MINUS, MOD_SHIFT);
        case '\'': return UnicodeKeySeq(KEY_MINUS, 0);
        case '|': return UnicodeKeySeq(KEY_1, MOD_RALT);
        default: break;
      }
    }
    return UnicodeKeySeq(k);
  }

  // UK
  if (layout == KeyboardLayout::UK) {
    switch (c) {
      case '@': return UnicodeKeySeq(KEY_APOSTROPHE, MOD_SHIFT);
      case '"': return UnicodeKeySeq(KEY_2, MOD_SHIFT);
      case '#': return UnicodeKeySeq(KEY_NONUS_HASH, 0);
      case '~': return UnicodeKeySeq(KEY_NONUS_HASH, MOD_SHIFT);
      case '\\': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, 0);
      case '|': return UnicodeKeySeq(KEY_NONUS_BACKSLASH, MOD_SHIFT);
      default: return UnicodeKeySeq(k);
    }
  }

  // Japanese JIS 106/109
  if (layout == KeyboardLayout::JA) {
    switch (c) {
      case '"': return UnicodeKeySeq(KEY_2, MOD_SHIFT);
      case '&': return UnicodeKeySeq(KEY_6, MOD_SHIFT);
      case '\'': return UnicodeKeySeq(KEY_7, MOD_SHIFT);
      case '(': return UnicodeKeySeq(KEY_8, MOD_SHIFT);
      case ')': return UnicodeKeySeq(KEY_9, MOD_SHIFT);
      case '=': return UnicodeKeySeq(KEY_MINUS, MOD_SHIFT);
      case '^': return UnicodeKeySeq(KEY_EQUAL, 0);
      case '~': return UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT);
      case '|': return UnicodeKeySeq(KEY_INTL_YEN, MOD_SHIFT);
      case '\\': return UnicodeKeySeq(KEY_INTL_RO, 0);
      case '_': return UnicodeKeySeq(KEY_INTL_RO, MOD_SHIFT);
      case '@': return UnicodeKeySeq(KEY_LEFTBRACE, 0);
      case '`': return UnicodeKeySeq(KEY_LEFTBRACE, MOD_SHIFT);
      case '[': return UnicodeKeySeq(KEY_RIGHTBRACE, 0);
      case '{': return UnicodeKeySeq(KEY_RIGHTBRACE, MOD_SHIFT);
      case ']': return UnicodeKeySeq(KEY_NONUS_HASH, 0);
      case '}': return UnicodeKeySeq(KEY_NONUS_HASH, MOD_SHIFT);
      case '+': return UnicodeKeySeq(KEY_SEMICOLON, MOD_SHIFT);
      case ':': return UnicodeKeySeq(KEY_APOSTROPHE, 0);
      case '*': return UnicodeKeySeq(KEY_APOSTROPHE, MOD_SHIFT);
      default: return UnicodeKeySeq(k);
    }
  }

  // French Canada (FR_CA)
  if (layout == KeyboardLayout::FR_CA) {
    switch (c) {
      case '"': return UnicodeKeySeq(KEY_2, MOD_SHIFT);
      case '/': return UnicodeKeySeq(KEY_3, MOD_SHIFT);
      case '?': return UnicodeKeySeq(KEY_6, MOD_SHIFT);
      case '@': return UnicodeKeySeq(KEY_2, MOD_RALT);
      case '[': return UnicodeKeySeq(KEY_LEFTBRACE, MOD_RALT);
      case ']': return UnicodeKeySeq(KEY_RIGHTBRACE, MOD_RALT);
      case '{': return UnicodeKeySeq(KEY_7, MOD_RALT);
      case '}': return UnicodeKeySeq(KEY_8, MOD_RALT);
      case '\\': return UnicodeKeySeq(KEY_GRAVE, MOD_RALT);
      case '<': return UnicodeKeySeq(KEY_COMMA, MOD_RALT);
      case '>': return UnicodeKeySeq(KEY_DOT, MOD_RALT);
      default: return UnicodeKeySeq(k);
    }
  }

  // PL, NL, RO, VI, ID, KO, EL, RU, UK_UA, BG, AR share US-Intl/Standard ASCII punctuation
  return UnicodeKeySeq(k);
}

// Non-ASCII Unicode codepoint resolver (Dead Keys + AltGr + Cyrillic/Greek/Arabic OS layouts!)
inline UnicodeKeySeq unicodeSeqForLayout(uint32_t cp, KeyboardLayout layout,
                                         const KeyStroke* customTable = nullptr,
                                         bool hasCustom = false) {
  if (cp < 0x80u) {
    return asciiSeqForLayout(static_cast<char>(cp), layout, customTable, hasCustom);
  }

  // 1. Czech & Slovak (CS_QWERTZ, CS_QWERTY, SK_QWERTZ)
  if (layout == KeyboardLayout::CS_QWERTZ ||
      layout == KeyboardLayout::CS_QWERTY ||
      layout == KeyboardLayout::SK_QWERTZ) {
    const bool qwertz = (layout != KeyboardLayout::CS_QWERTY);
    const uint8_t keyZ = qwertz ? KEY_Y : KEY_Z;
    const uint8_t keyY = qwertz ? KEY_Z : KEY_Y;
    const bool sk = (layout == KeyboardLayout::SK_QWERTZ);
    // Direct top-row & home-row Czech/Slovak keys + dead keys (KEY_EQUAL = ´, Shift+KEY_EQUAL = ˇ)
    switch (cp) {
      case 0x011B: return sk ? UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_E, 0) : UnicodeKeySeq(KEY_2, 0);        // ě
      case 0x011A: return UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_E, MOD_SHIFT);                               // Ě
      case 0x013E: return sk ? UnicodeKeySeq(KEY_2, 0) : UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_L, 0);        // ľ
      case 0x013D: return UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_L, MOD_SHIFT);                               // Ľ
      case 0x0161: return UnicodeKeySeq(KEY_3, 0);                                                             // š
      case 0x0160: return UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_S, MOD_SHIFT);                               // Š
      case 0x010D: return UnicodeKeySeq(KEY_4, 0);                                                             // č
      case 0x010C: return UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_C, MOD_SHIFT);                               // Č
      case 0x0159: return sk ? UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_R, 0) : UnicodeKeySeq(KEY_5, 0);        // ř
      case 0x0158: return UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_R, MOD_SHIFT);                               // Ř
      case 0x0165: return sk ? UnicodeKeySeq(KEY_5, 0) : UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_T, 0);        // ť
      case 0x0164: return UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_T, MOD_SHIFT);                               // Ť
      case 0x017E: return UnicodeKeySeq(KEY_6, 0);                                                             // ž
      case 0x017D: return UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, keyZ, MOD_SHIFT);                                // Ž
      case 0x00FD: return UnicodeKeySeq(KEY_7, 0);                                                             // ý
      case 0x00DD: return UnicodeKeySeq(KEY_EQUAL, 0, keyY, MOD_SHIFT);                                        // Ý
      case 0x00E1: return UnicodeKeySeq(KEY_8, 0);                                                             // á
      case 0x00C1: return UnicodeKeySeq(KEY_EQUAL, 0, KEY_A, MOD_SHIFT);                                       // Á
      case 0x00ED: return UnicodeKeySeq(KEY_9, 0);                                                             // í
      case 0x00CD: return UnicodeKeySeq(KEY_EQUAL, 0, KEY_I, MOD_SHIFT);                                       // Í
      case 0x00E9: return UnicodeKeySeq(KEY_0, 0);                                                             // é
      case 0x00C9: return UnicodeKeySeq(KEY_EQUAL, 0, KEY_E, MOD_SHIFT);                                       // É
      case 0x00FA: return sk ? UnicodeKeySeq(KEY_LEFTBRACE, 0) : UnicodeKeySeq(KEY_LEFTBRACE, 0);              // ú
      case 0x00DA: return UnicodeKeySeq(KEY_EQUAL, 0, KEY_U, MOD_SHIFT);                                       // Ú
      case 0x016F: return sk ? UnicodeKeySeq(KEY_SEMICOLON, MOD_RALT) : UnicodeKeySeq(KEY_SEMICOLON, 0);       // ů
      case 0x016E: return UnicodeKeySeq(KEY_GRAVE, MOD_SHIFT, KEY_U, MOD_SHIFT);                               // Ů
      case 0x010F: return UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_D, 0);                                       // ď
      case 0x010E: return UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_D, MOD_SHIFT);                               // Ď
      case 0x0148: return sk ? UnicodeKeySeq(KEY_BACKSLASH, 0) : UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_N, 0);// ň
      case 0x0147: return UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT, KEY_N, MOD_SHIFT);                               // Ň
      case 0x00F3: return UnicodeKeySeq(KEY_EQUAL, 0, KEY_O, 0);                                               // ó
      case 0x00D3: return UnicodeKeySeq(KEY_EQUAL, 0, KEY_O, MOD_SHIFT);                                       // Ó
      case 0x00E4: return sk ? UnicodeKeySeq(KEY_APOSTROPHE, 0) : UnicodeKeySeq(KEY_BACKSLASH, MOD_RALT, KEY_A, 0); // ä
      case 0x00F4: return sk ? UnicodeKeySeq(KEY_SEMICOLON, 0) : UnicodeKeySeq(KEY_3, MOD_RALT, KEY_O, 0);     // ô
      case 0x20AC: return UnicodeKeySeq(KEY_E, MOD_RALT);                                                      // €
      default: break;
    }
  }

  // 2. Polish Programmers (AltGr + letter)
  if (layout == KeyboardLayout::PL) {
    switch (cp) {
      case 0x0105: return UnicodeKeySeq(KEY_A, MOD_RALT); case 0x0104: return UnicodeKeySeq(KEY_A, MOD_RALT | MOD_SHIFT); // ą Ą
      case 0x0107: return UnicodeKeySeq(KEY_C, MOD_RALT); case 0x0106: return UnicodeKeySeq(KEY_C, MOD_RALT | MOD_SHIFT); // ć Ć
      case 0x0119: return UnicodeKeySeq(KEY_E, MOD_RALT); case 0x0118: return UnicodeKeySeq(KEY_E, MOD_RALT | MOD_SHIFT); // ę Ę
      case 0x0142: return UnicodeKeySeq(KEY_L, MOD_RALT); case 0x0141: return UnicodeKeySeq(KEY_L, MOD_RALT | MOD_SHIFT); // ł Ł
      case 0x0144: return UnicodeKeySeq(KEY_N, MOD_RALT); case 0x0143: return UnicodeKeySeq(KEY_N, MOD_RALT | MOD_SHIFT); // ń Ń
      case 0x00F3: return UnicodeKeySeq(KEY_O, MOD_RALT); case 0x00D3: return UnicodeKeySeq(KEY_O, MOD_RALT | MOD_SHIFT); // ó Ó
      case 0x015B: return UnicodeKeySeq(KEY_S, MOD_RALT); case 0x015A: return UnicodeKeySeq(KEY_S, MOD_RALT | MOD_SHIFT); // ś Ś
      case 0x017A: return UnicodeKeySeq(KEY_X, MOD_RALT); case 0x0179: return UnicodeKeySeq(KEY_X, MOD_RALT | MOD_SHIFT); // ź Ź
      case 0x017C: return UnicodeKeySeq(KEY_Z, MOD_RALT); case 0x017B: return UnicodeKeySeq(KEY_Z, MOD_RALT | MOD_SHIFT); // ż Ż
      case 0x20AC: return UnicodeKeySeq(KEY_U, MOD_RALT);
      default: break;
    }
  }

  // 3. German (DE & DE_CH)
  if (layout == KeyboardLayout::DE || layout == KeyboardLayout::DE_CH) {
    switch (cp) {
      case 0x00E4: return UnicodeKeySeq(KEY_APOSTROPHE, 0); case 0x00C4: return UnicodeKeySeq(KEY_APOSTROPHE, MOD_SHIFT); // ä Ä
      case 0x00F6: return UnicodeKeySeq(KEY_SEMICOLON, 0);  case 0x00D6: return UnicodeKeySeq(KEY_SEMICOLON, MOD_SHIFT);  // ö Ö
      case 0x00FC: return UnicodeKeySeq(KEY_LEFTBRACE, 0);  case 0x00DC: return UnicodeKeySeq(KEY_LEFTBRACE, MOD_SHIFT);  // ü Ü
      case 0x00DF: return UnicodeKeySeq(KEY_MINUS, 0);                                                                    // ß
      case 0x20AC: return UnicodeKeySeq(KEY_E, MOD_RALT);                                                                 // €
      default: break;
    }
  }

  // 4. French AZERTY (FR & FR_BE)
  if (layout == KeyboardLayout::FR || layout == KeyboardLayout::FR_BE) {
    switch (cp) {
      case 0x00E9: return UnicodeKeySeq(KEY_2, 0);          // é
      case 0x00E8: return UnicodeKeySeq(KEY_7, 0);          // è
      case 0x00E7: return UnicodeKeySeq(KEY_9, 0);          // ç
      case 0x00E0: return UnicodeKeySeq(KEY_0, 0);          // à
      case 0x00F9: return UnicodeKeySeq(KEY_APOSTROPHE, 0); // ù
      case 0x00EA: return UnicodeKeySeq(KEY_LEFTBRACE, 0, KEY_E, 0);          // ê
      case 0x00EE: return UnicodeKeySeq(KEY_LEFTBRACE, 0, KEY_I, 0);          // î
      case 0x00F4: return UnicodeKeySeq(KEY_LEFTBRACE, 0, KEY_O, 0);          // ô
      case 0x00FB: return UnicodeKeySeq(KEY_LEFTBRACE, 0, KEY_U, 0);          // û
      case 0x00E2: return UnicodeKeySeq(KEY_LEFTBRACE, 0, KEY_Q, 0);          // â (Q=A on AZERTY!)
      case 0x00EB: return UnicodeKeySeq(KEY_LEFTBRACE, MOD_SHIFT, KEY_E, 0);  // ë
      case 0x00EF: return UnicodeKeySeq(KEY_LEFTBRACE, MOD_SHIFT, KEY_I, 0);  // ï
      case 0x20AC: return UnicodeKeySeq(KEY_E, MOD_RALT);
      default: break;
    }
  }

  // 5. Spanish / LATAM / Portuguese / Brazil / Italian
  if (layout == KeyboardLayout::ES || layout == KeyboardLayout::LATAM) {
    const uint8_t acuteKey = (layout == KeyboardLayout::ES) ? KEY_APOSTROPHE : KEY_LEFTBRACE;
    switch (cp) {
      case 0x00F1: return UnicodeKeySeq(KEY_SEMICOLON, 0); case 0x00D1: return UnicodeKeySeq(KEY_SEMICOLON, MOD_SHIFT); // ñ Ñ
      case 0x00E1: return UnicodeKeySeq(acuteKey, 0, KEY_A, 0); case 0x00C1: return UnicodeKeySeq(acuteKey, 0, KEY_A, MOD_SHIFT);
      case 0x00E9: return UnicodeKeySeq(acuteKey, 0, KEY_E, 0); case 0x00C9: return UnicodeKeySeq(acuteKey, 0, KEY_E, MOD_SHIFT);
      case 0x00ED: return UnicodeKeySeq(acuteKey, 0, KEY_I, 0); case 0x00CD: return UnicodeKeySeq(acuteKey, 0, KEY_I, MOD_SHIFT);
      case 0x00F3: return UnicodeKeySeq(acuteKey, 0, KEY_O, 0); case 0x00D3: return UnicodeKeySeq(acuteKey, 0, KEY_O, MOD_SHIFT);
      case 0x00FA: return UnicodeKeySeq(acuteKey, 0, KEY_U, 0); case 0x00DA: return UnicodeKeySeq(acuteKey, 0, KEY_U, MOD_SHIFT);
      case 0x00FC: return UnicodeKeySeq(acuteKey, MOD_SHIFT, KEY_U, 0);
      case 0x00E7: return UnicodeKeySeq(KEY_BACKSLASH, 0);
      default: break;
    }
  }
  if (layout == KeyboardLayout::PT || layout == KeyboardLayout::Brazil) {
    const uint8_t acuteKey = (layout == KeyboardLayout::Brazil) ? KEY_LEFTBRACE : KEY_RIGHTBRACE;
    const uint8_t tildeKey = (layout == KeyboardLayout::Brazil) ? KEY_APOSTROPHE : KEY_BACKSLASH;
    switch (cp) {
      case 0x00E7: return UnicodeKeySeq(KEY_SEMICOLON, 0); case 0x00C7: return UnicodeKeySeq(KEY_SEMICOLON, MOD_SHIFT); // ç Ç
      case 0x00E3: return UnicodeKeySeq(tildeKey, 0, KEY_A, 0); case 0x00F5: return UnicodeKeySeq(tildeKey, 0, KEY_O, 0); // ã õ
      case 0x00E1: return UnicodeKeySeq(acuteKey, 0, KEY_A, 0); case 0x00E9: return UnicodeKeySeq(acuteKey, 0, KEY_E, 0);
      case 0x00ED: return UnicodeKeySeq(acuteKey, 0, KEY_I, 0); case 0x00F3: return UnicodeKeySeq(acuteKey, 0, KEY_O, 0);
      case 0x00FA: return UnicodeKeySeq(acuteKey, 0, KEY_U, 0);
      case 0x00E2: return UnicodeKeySeq(tildeKey, MOD_SHIFT, KEY_A, 0);
      case 0x00EA: return UnicodeKeySeq(tildeKey, MOD_SHIFT, KEY_E, 0);
      case 0x00F4: return UnicodeKeySeq(tildeKey, MOD_SHIFT, KEY_O, 0);
      default: break;
    }
  }
  if (layout == KeyboardLayout::IT) {
    switch (cp) {
      case 0x00E0: return UnicodeKeySeq(KEY_APOSTROPHE, 0); // à
      case 0x00E8: return UnicodeKeySeq(KEY_LEFTBRACE, 0);  // è
      case 0x00E9: return UnicodeKeySeq(KEY_LEFTBRACE, MOD_SHIFT); // é
      case 0x00EC: return UnicodeKeySeq(KEY_EQUAL, 0);      // ì
      case 0x00F2: return UnicodeKeySeq(KEY_SEMICOLON, 0);  // ò
      case 0x00F9: return UnicodeKeySeq(KEY_BACKSLASH, 0);  // ù
      default: break;
    }
  }

  // 6. Nordic (SV, FI, DA, NO), Hungarian (HU), Romanian (RO), Croatian (HR), Turkish (TR)
  if (layout == KeyboardLayout::SV || layout == KeyboardLayout::FI) {
    switch (cp) {
      case 0x00E5: return UnicodeKeySeq(KEY_LEFTBRACE, 0); case 0x00C5: return UnicodeKeySeq(KEY_LEFTBRACE, MOD_SHIFT); // å Å
      case 0x00E4: return UnicodeKeySeq(KEY_APOSTROPHE, 0); case 0x00C4: return UnicodeKeySeq(KEY_APOSTROPHE, MOD_SHIFT); // ä Ä
      case 0x00F6: return UnicodeKeySeq(KEY_SEMICOLON, 0);  case 0x00D6: return UnicodeKeySeq(KEY_SEMICOLON, MOD_SHIFT);  // ö Ö
      default: break;
    }
  }
  if (layout == KeyboardLayout::DA || layout == KeyboardLayout::NO) {
    const bool da = (layout == KeyboardLayout::DA);
    switch (cp) {
      case 0x00E5: return UnicodeKeySeq(KEY_LEFTBRACE, 0); case 0x00C5: return UnicodeKeySeq(KEY_LEFTBRACE, MOD_SHIFT); // å Å
      case 0x00E6: return UnicodeKeySeq(da ? KEY_SEMICOLON : KEY_APOSTROPHE, 0); // æ
      case 0x00C6: return UnicodeKeySeq(da ? KEY_SEMICOLON : KEY_APOSTROPHE, MOD_SHIFT); // Æ
      case 0x00F8: return UnicodeKeySeq(da ? KEY_APOSTROPHE : KEY_SEMICOLON, 0); // ø
      case 0x00D8: return UnicodeKeySeq(da ? KEY_APOSTROPHE : KEY_SEMICOLON, MOD_SHIFT); // Ø
      default: break;
    }
  }
  if (layout == KeyboardLayout::HU) {
    switch (cp) {
      case 0x00E1: return UnicodeKeySeq(KEY_APOSTROPHE, 0); case 0x00C1: return UnicodeKeySeq(KEY_APOSTROPHE, MOD_SHIFT);
      case 0x00E9: return UnicodeKeySeq(KEY_SEMICOLON, 0);  case 0x00C9: return UnicodeKeySeq(KEY_SEMICOLON, MOD_SHIFT);
      case 0x00ED: return UnicodeKeySeq(KEY_NONUS_BACKSLASH, 0); case 0x00CD: return UnicodeKeySeq(KEY_NONUS_BACKSLASH, MOD_SHIFT);
      case 0x00F3: return UnicodeKeySeq(KEY_EQUAL, 0);      case 0x00D3: return UnicodeKeySeq(KEY_EQUAL, MOD_SHIFT);
      case 0x00F6: return UnicodeKeySeq(KEY_0, 0);          case 0x00D6: return UnicodeKeySeq(KEY_0, MOD_SHIFT);
      case 0x0151: return UnicodeKeySeq(KEY_LEFTBRACE, 0);  case 0x0150: return UnicodeKeySeq(KEY_LEFTBRACE, MOD_SHIFT);
      case 0x00FA: return UnicodeKeySeq(KEY_RIGHTBRACE, 0); case 0x00DA: return UnicodeKeySeq(KEY_RIGHTBRACE, MOD_SHIFT);
      case 0x00FC: return UnicodeKeySeq(KEY_MINUS, 0);      case 0x00DC: return UnicodeKeySeq(KEY_MINUS, MOD_SHIFT);
      case 0x0171: return UnicodeKeySeq(KEY_BACKSLASH, 0);  case 0x0170: return UnicodeKeySeq(KEY_BACKSLASH, MOD_SHIFT);
      default: break;
    }
  }
  if (layout == KeyboardLayout::RO) {
    switch (cp) {
      case 0x0103: return UnicodeKeySeq(KEY_LEFTBRACE, 0);  case 0x0102: return UnicodeKeySeq(KEY_LEFTBRACE, MOD_SHIFT);  // ă Ă
      case 0x00EE: return UnicodeKeySeq(KEY_RIGHTBRACE, 0); case 0x00CE: return UnicodeKeySeq(KEY_RIGHTBRACE, MOD_SHIFT); // î Î
      case 0x00E2: return UnicodeKeySeq(KEY_BACKSLASH, 0);  case 0x00C2: return UnicodeKeySeq(KEY_BACKSLASH, MOD_SHIFT);  // â Â
      case 0x0219: case 0x015F: return UnicodeKeySeq(KEY_SEMICOLON, 0);
      case 0x0218: case 0x015E: return UnicodeKeySeq(KEY_SEMICOLON, MOD_SHIFT); // ș Ș
      case 0x021B: case 0x0163: return UnicodeKeySeq(KEY_APOSTROPHE, 0);
      case 0x021A: case 0x0162: return UnicodeKeySeq(KEY_APOSTROPHE, MOD_SHIFT); // ț Ț
      default: break;
    }
  }
  if (layout == KeyboardLayout::HR) {
    switch (cp) {
      case 0x010D: return UnicodeKeySeq(KEY_SEMICOLON, 0);  case 0x010C: return UnicodeKeySeq(KEY_SEMICOLON, MOD_SHIFT);  // č Č
      case 0x0107: return UnicodeKeySeq(KEY_APOSTROPHE, 0); case 0x0106: return UnicodeKeySeq(KEY_APOSTROPHE, MOD_SHIFT); // ć Ć
      case 0x0161: return UnicodeKeySeq(KEY_LEFTBRACE, 0);  case 0x0160: return UnicodeKeySeq(KEY_LEFTBRACE, MOD_SHIFT);  // š Š
      case 0x0111: return UnicodeKeySeq(KEY_RIGHTBRACE, 0); case 0x0110: return UnicodeKeySeq(KEY_RIGHTBRACE, MOD_SHIFT); // đ Đ
      case 0x017E: return UnicodeKeySeq(KEY_BACKSLASH, 0);  case 0x017D: return UnicodeKeySeq(KEY_BACKSLASH, MOD_SHIFT);  // ž Ž
      default: break;
    }
  }
  if (layout == KeyboardLayout::TR) {
    switch (cp) {
      case 0x011F: return UnicodeKeySeq(KEY_LEFTBRACE, 0);  case 0x011E: return UnicodeKeySeq(KEY_LEFTBRACE, MOD_SHIFT);  // ğ Ğ
      case 0x00FC: return UnicodeKeySeq(KEY_RIGHTBRACE, 0); case 0x00DC: return UnicodeKeySeq(KEY_RIGHTBRACE, MOD_SHIFT); // ü Ü
      case 0x015F: return UnicodeKeySeq(KEY_SEMICOLON, 0);  case 0x015E: return UnicodeKeySeq(KEY_SEMICOLON, MOD_SHIFT);  // ş Ş
      case 0x0131: return UnicodeKeySeq(KEY_I, 0);          case 0x0130: return UnicodeKeySeq(KEY_APOSTROPHE, MOD_SHIFT); // ı İ
      case 0x00F6: return UnicodeKeySeq(KEY_COMMA, 0);      case 0x00D6: return UnicodeKeySeq(KEY_COMMA, MOD_SHIFT);      // ö Ö
      case 0x00E7: return UnicodeKeySeq(KEY_DOT, 0);        case 0x00C7: return UnicodeKeySeq(KEY_DOT, MOD_SHIFT);        // ç Ç
      default: break;
    }
  }

  // 7. Russian ЙЦУКЕН (RU) & Ukrainian (UK_UA)
  if (layout == KeyboardLayout::RU || layout == KeyboardLayout::UK_UA) {
    // Russian ЙЦУКЕН mapping for U+0430..U+044F (а..я)
    static const uint8_t kRuLower[32] = {
        KEY_F, KEY_COMMA, KEY_D, KEY_U, KEY_L, KEY_T, KEY_SEMICOLON, KEY_P, // а б в г д е ж з
        KEY_B, KEY_Q, KEY_R, KEY_K, KEY_V, KEY_Y, KEY_J, KEY_G,             // и й к л м н о п
        KEY_H, KEY_C, KEY_N, KEY_E, KEY_A, KEY_LEFTBRACE, KEY_W, KEY_X,     // р с т у ф х ц ч
        KEY_I, KEY_O, KEY_RIGHTBRACE, KEY_S, KEY_M, KEY_APOSTROPHE, KEY_DOT, KEY_Z // ш щ ъ ы ь э ю я
    };
    if (layout == KeyboardLayout::UK_UA) {
      if (cp == 0x0456 || cp == 0x0406) return UnicodeKeySeq(KEY_S, cp == 0x0406 ? MOD_SHIFT : 0);          // і І
      if (cp == 0x0457 || cp == 0x0407) return UnicodeKeySeq(KEY_RIGHTBRACE, cp == 0x0407 ? MOD_SHIFT : 0); // ї Ї
      if (cp == 0x0454 || cp == 0x0404) return UnicodeKeySeq(KEY_APOSTROPHE, cp == 0x0404 ? MOD_SHIFT : 0); // є Є
      if (cp == 0x0491 || cp == 0x0490) return UnicodeKeySeq(KEY_BACKSLASH, cp == 0x0490 ? MOD_SHIFT : 0);  // ґ Ґ
    }
    if (cp == 0x0451 || cp == 0x0401) return UnicodeKeySeq(KEY_GRAVE, cp == 0x0401 ? MOD_SHIFT : 0); // ё Ё
    if (cp >= 0x0430u && cp <= 0x044Fu) return UnicodeKeySeq(kRuLower[cp - 0x0430u], 0);
    if (cp >= 0x0410u && cp <= 0x042Fu) return UnicodeKeySeq(kRuLower[cp - 0x0410u], MOD_SHIFT);
  }

  // 8. Greek (EL)
  if (layout == KeyboardLayout::EL) {
    // α..ω on Greek Windows/Linux layout (with ';' KEY_SEMICOLON as tonos dead key)
    switch (cp) {
      case 0x03B1: return UnicodeKeySeq(KEY_A, 0); case 0x0391: return UnicodeKeySeq(KEY_A, MOD_SHIFT);
      case 0x03B2: return UnicodeKeySeq(KEY_B, 0); case 0x0392: return UnicodeKeySeq(KEY_B, MOD_SHIFT);
      case 0x03B3: return UnicodeKeySeq(KEY_G, 0); case 0x0393: return UnicodeKeySeq(KEY_G, MOD_SHIFT);
      case 0x03B4: return UnicodeKeySeq(KEY_D, 0); case 0x0394: return UnicodeKeySeq(KEY_D, MOD_SHIFT);
      case 0x03B5: return UnicodeKeySeq(KEY_E, 0); case 0x0395: return UnicodeKeySeq(KEY_E, MOD_SHIFT);
      case 0x03B6: return UnicodeKeySeq(KEY_Z, 0); case 0x0396: return UnicodeKeySeq(KEY_Z, MOD_SHIFT);
      case 0x03B7: return UnicodeKeySeq(KEY_H, 0); case 0x0397: return UnicodeKeySeq(KEY_H, MOD_SHIFT);
      case 0x03B8: return UnicodeKeySeq(KEY_U, 0); case 0x0398: return UnicodeKeySeq(KEY_U, MOD_SHIFT);
      case 0x03B9: return UnicodeKeySeq(KEY_I, 0); case 0x0399: return UnicodeKeySeq(KEY_I, MOD_SHIFT);
      case 0x03BA: return UnicodeKeySeq(KEY_K, 0); case 0x039A: return UnicodeKeySeq(KEY_K, MOD_SHIFT);
      case 0x03BB: return UnicodeKeySeq(KEY_L, 0); case 0x039B: return UnicodeKeySeq(KEY_L, MOD_SHIFT);
      case 0x03BC: return UnicodeKeySeq(KEY_M, 0); case 0x039C: return UnicodeKeySeq(KEY_M, MOD_SHIFT);
      case 0x03BD: return UnicodeKeySeq(KEY_N, 0); case 0x039D: return UnicodeKeySeq(KEY_N, MOD_SHIFT);
      case 0x03BE: return UnicodeKeySeq(KEY_J, 0); case 0x039E: return UnicodeKeySeq(KEY_J, MOD_SHIFT);
      case 0x03BF: return UnicodeKeySeq(KEY_O, 0); case 0x039F: return UnicodeKeySeq(KEY_O, MOD_SHIFT);
      case 0x03C0: return UnicodeKeySeq(KEY_P, 0); case 0x03A0: return UnicodeKeySeq(KEY_P, MOD_SHIFT);
      case 0x03C1: return UnicodeKeySeq(KEY_R, 0); case 0x03A1: return UnicodeKeySeq(KEY_R, MOD_SHIFT);
      case 0x03C2: return UnicodeKeySeq(KEY_W, 0); // ς
      case 0x03C3: return UnicodeKeySeq(KEY_S, 0); case 0x03A3: return UnicodeKeySeq(KEY_S, MOD_SHIFT);
      case 0x03C4: return UnicodeKeySeq(KEY_T, 0); case 0x03A4: return UnicodeKeySeq(KEY_T, MOD_SHIFT);
      case 0x03C5: return UnicodeKeySeq(KEY_Y, 0); case 0x03A5: return UnicodeKeySeq(KEY_Y, MOD_SHIFT);
      case 0x03C6: return UnicodeKeySeq(KEY_F, 0); case 0x03A6: return UnicodeKeySeq(KEY_F, MOD_SHIFT);
      case 0x03C7: return UnicodeKeySeq(KEY_X, 0); case 0x03A7: return UnicodeKeySeq(KEY_X, MOD_SHIFT);
      case 0x03C8: return UnicodeKeySeq(KEY_C, 0); case 0x03A8: return UnicodeKeySeq(KEY_C, MOD_SHIFT);
      case 0x03C9: return UnicodeKeySeq(KEY_V, 0); case 0x03A9: return UnicodeKeySeq(KEY_V, MOD_SHIFT);
      // Tonos accented Greek vowels
      case 0x03AC: return UnicodeKeySeq(KEY_SEMICOLON, 0, KEY_A, 0);
      case 0x03AD: return UnicodeKeySeq(KEY_SEMICOLON, 0, KEY_E, 0);
      case 0x03AE: return UnicodeKeySeq(KEY_SEMICOLON, 0, KEY_H, 0);
      case 0x03AF: return UnicodeKeySeq(KEY_SEMICOLON, 0, KEY_I, 0);
      case 0x03CC: return UnicodeKeySeq(KEY_SEMICOLON, 0, KEY_O, 0);
      case 0x03CD: return UnicodeKeySeq(KEY_SEMICOLON, 0, KEY_Y, 0);
      case 0x03CE: return UnicodeKeySeq(KEY_SEMICOLON, 0, KEY_V, 0);
      default: break;
    }
  }

  // 9. Arabic 101 (AR)
  if (layout == KeyboardLayout::AR) {
    switch (cp) {
      case 0x0636: return UnicodeKeySeq(KEY_Q, 0);      // ض
      case 0x0635: return UnicodeKeySeq(KEY_W, 0);      // ص
      case 0x062B: return UnicodeKeySeq(KEY_E, 0);      // ث
      case 0x0642: return UnicodeKeySeq(KEY_R, 0);      // ق
      case 0x0641: return UnicodeKeySeq(KEY_T, 0);      // ف
      case 0x063A: return UnicodeKeySeq(KEY_Y, 0);      // غ
      case 0x0639: return UnicodeKeySeq(KEY_U, 0);      // ع
      case 0x0647: return UnicodeKeySeq(KEY_I, 0);      // ه
      case 0x062E: return UnicodeKeySeq(KEY_O, 0);      // خ
      case 0x062D: return UnicodeKeySeq(KEY_P, 0);      // ح
      case 0x062C: return UnicodeKeySeq(KEY_LEFTBRACE, 0); // ج
      case 0x062F: return UnicodeKeySeq(KEY_RIGHTBRACE, 0);// د
      case 0x0634: return UnicodeKeySeq(KEY_A, 0);      // ش
      case 0x0633: return UnicodeKeySeq(KEY_S, 0);      // س
      case 0x064A: return UnicodeKeySeq(KEY_D, 0);      // ي
      case 0x0628: return UnicodeKeySeq(KEY_F, 0);      // ب
      case 0x0644: return UnicodeKeySeq(KEY_G, 0);      // ل
      case 0x0627: return UnicodeKeySeq(KEY_H, 0);      // ا
      case 0x062A: return UnicodeKeySeq(KEY_J, 0);      // ت
      case 0x0646: return UnicodeKeySeq(KEY_K, 0);      // ن
      case 0x0645: return UnicodeKeySeq(KEY_L, 0);      // م
      case 0x0643: return UnicodeKeySeq(KEY_SEMICOLON, 0); // ك
      case 0x0637: return UnicodeKeySeq(KEY_APOSTROPHE, 0);// ط
      case 0x0626: return UnicodeKeySeq(KEY_Z, 0);      // ئ
      case 0x0621: return UnicodeKeySeq(KEY_X, 0);      // ء
      case 0x0624: return UnicodeKeySeq(KEY_C, 0);      // ؤ
      case 0x0631: return UnicodeKeySeq(KEY_V, 0);      // ر
      case 0x0649: return UnicodeKeySeq(KEY_N, 0);      // ى
      case 0x0629: return UnicodeKeySeq(KEY_M, 0);      // ة
      case 0x0648: return UnicodeKeySeq(KEY_COMMA, 0);  // و
      case 0x0632: return UnicodeKeySeq(KEY_DOT, 0);    // ز
      case 0x0638: return UnicodeKeySeq(KEY_SLASH, 0);  // ظ
      case 0x0630: return UnicodeKeySeq(KEY_GRAVE, 0);  // ذ
      case 0x0623: return UnicodeKeySeq(KEY_H, MOD_SHIFT); // أ
      case 0x0625: return UnicodeKeySeq(KEY_Y, MOD_SHIFT); // إ
      case 0x0622: return UnicodeKeySeq(KEY_N, MOD_SHIFT); // آ
      default: break;
    }
  }

  return UnicodeKeySeq();
}

// Decode next UTF-8 codepoint from a C string pointer
inline uint32_t nextDuckyUtf8(const char*& p) {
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
    const uint8_t b2 = static_cast<uint8_t>(b1 ? p[1] : 0);
    const uint8_t b3 = static_cast<uint8_t>(b2 ? p[2] : 0);
    if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) return 0xFFFDu;
    p += 3;
    return ((static_cast<uint32_t>(b0 & 0x07u) << 18) |
            (static_cast<uint32_t>(b1 & 0x3Fu) << 12) |
            (static_cast<uint32_t>(b2 & 0x3Fu) << 6) | (b3 & 0x3Fu));
  }
  return 0xFFFDu;
}

}  // namespace Ducky
