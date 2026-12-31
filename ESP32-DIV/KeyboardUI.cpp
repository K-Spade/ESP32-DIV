#include "KeyboardUI.h"
#include "Language.h"
#include "Touchscreen.h"
#include "utils.h"

namespace {

#ifndef FEATURE_TEXT
#define FEATURE_TEXT ORANGE
#endif

static inline uint16_t KB_BG()     { return UI_BG; }
static inline uint16_t KB_SURF()   { return UI_FG; }
static inline uint16_t KB_BORDER() { return UI_ACCENT; }
static inline uint16_t KB_TEXT()   { return UI_TEXT; }
static inline uint16_t KB_WARN()   { return D01_CORAL; }

constexpr int INPUT_X      = 10;
constexpr int INPUT_Y_STD  = 42;
constexpr int INPUT_Y_CUST = 55;
constexpr int INPUT_W      = 220;
constexpr int INPUT_H      = 24;

constexpr int ACCENT_Y     = 70;
constexpr int ACCENT_H     = 21;

constexpr int KEY_W        = 22;
constexpr int KEY_H        = 22;
constexpr int KEY_SPACING  = 2;
constexpr int KEY_START_X  = 1;
constexpr int KEY_START_Y  = 95;

constexpr unsigned long CURSOR_BLINK_MS = 500;

/* Row 3 ends with ^ (caps); row 4 ends with space, # (symbols), and < (backspace). */
static const char* const kStdRowsLower[OS_KEYBOARD_ROW_COUNT] = {
  "1234567890",
  "qwertyuiop",
  "asdfghjkl^",
  "zxcvbnm #<",
};

static const char* const kStdRowsUpper[OS_KEYBOARD_ROW_COUNT] = {
  "1234567890",
  "QWERTYUIOP",
  "ASDFGHJKL^",
  "ZXCVBNM #<",
};

static const char* const kStdRowsSymbol[OS_KEYBOARD_ROW_COUNT] = {
  "1234567890",
  "!@#$%^&*()",
  "-_=[]{}; ^",
  "/\\.?,\"~|#<",
};

struct AccentDeck {
  const char* const* pagesLower;
  const char* const* pagesUpper;
  uint8_t pageCount;
};

// Space-separated 9 UTF-8 tokens per page (10th cell is page button "»" when pageCount > 1, or 10th token)
static const char* const kAccCsLower[] = {"ě š č ř ž ý á í é", "ú ů ď ť ň ó ä ľ ô"};
static const char* const kAccCsUpper[] = {"Ě Š Č Ř Ž Ý Á Í É", "Ú Ů Ď Ť Ň Ó Ä Ľ Ô"};

static const char* const kAccSkLower[] = {"ľ š č ť ž ý á í é", "ú ä ô ň ď ĺ ŕ ó ě"};
static const char* const kAccSkUpper[] = {"Ľ Š Č Ť Ž Ý Á Í É", "Ú Ä Ô Ň Ď Ĺ Ŕ Ó Ě"};

static const char* const kAccPlLower[] = {"ą ć ę ł ń ó ś ź ż €"};
static const char* const kAccPlUpper[] = {"Ą Ć Ę Ł Ń Ó Ś Ź Ż €"};

static const char* const kAccDeLower[] = {"ä ö ü ß é à è ê € §"};
static const char* const kAccDeUpper[] = {"Ä Ö Ü ß É À È Ê € §"};

static const char* const kAccFrLower[] = {"é è ê ë à â ç ù û", "î ï ô œ æ ü ÿ € «"};
static const char* const kAccFrUpper[] = {"É È Ê Ë À Â Ç Ù Û", "Î Ï Ô Œ Æ Ü Ÿ € »"};

static const char* const kAccEsLower[] = {"á é í ó ú ñ ü ¿ ¡ €"};
static const char* const kAccEsUpper[] = {"Á É Í Ó Ú Ñ Ü ¿ ¡ €"};

static const char* const kAccPtLower[] = {"á é í ó ú ã õ â ê", "ô à ç ü € « » ° º"};
static const char* const kAccPtUpper[] = {"Á É Í Ó Ú Ã Õ Â Ê", "Ô À Ç Ü € « » ° ª"};

static const char* const kAccItLower[] = {"à è é ì ò ó ù ç € °"};
static const char* const kAccItUpper[] = {"À È É Ì Ò Ó Ù Ç € °"};

static const char* const kAccHuLower[] = {"á é í ó ö ő ú ü ű €"};
static const char* const kAccHuUpper[] = {"Á É Í Ó Ö Ő Ú Ü Ű €"};

static const char* const kAccRoLower[] = {"ă â î ș ț é ü ö ß €"};
static const char* const kAccRoUpper[] = {"Ă Â Î Ș Ț É Ü Ö ẞ €"};

static const char* const kAccHrLower[] = {"č ć ž š đ ä ö ü ß €"};
static const char* const kAccHrUpper[] = {"Č Ć Ž Š Đ Ä Ö Ü ẞ €"};

static const char* const kAccNordLower[] = {"å ä ö æ ø é ü ß € §"};
static const char* const kAccNordUpper[] = {"Å Ä Ö Æ Ø É Ü ẞ € §"};

static const char* const kAccTrLower[] = {"ç ğ ı İ ö ş ü â î û"};
static const char* const kAccTrUpper[] = {"Ç Ğ I İ Ö Ş Ü Â Î Û"};

static const char* const kAccViLower[] = {"ă â đ ê ô ơ ư á à", "ả ã ạ é è ẻ ẽ ẹ í"};
static const char* const kAccViUpper[] = {"Ă Â Đ Ê Ô Ơ Ư Á À", "Ả Ã Ạ É È Ẻ Ẽ Ẹ Í"};

static const char* const kAccCyrLower[] = {
  "а б в г д е ё ж з", "и й к л м н о п р", "с т у ф х ц ч ш щ", "ъ ы ь э ю я € № §"
};
static const char* const kAccCyrUpper[] = {
  "А Б В Г Д Е Ё Ж З", "И Й К Л М Н О П Р", "С Т У Ф Х Ц Ч Ш Щ", "Ъ Ы Ь Э Ю Я € № §"
};

static const char* const kAccUkLower[] = {
  "а б в г ґ д е є ж", "з и і ї й к л м н", "о п р с т у ф х ц", "ч ш щ ь ю я ' € №"
};
static const char* const kAccUkUpper[] = {
  "А Б В Г Ґ Д Е Є Ж", "З И І Ї Й К Л М Н", "О П Р С Т У Ф Х Ц", "Ч Ш Щ Ь Ю Я ' € №"
};

static const char* const kAccElLower[] = {
  "α β γ δ ε ζ η θ ι", "κ λ μ ν ξ ο π ρ σ", "ς τ υ φ χ ψ ω ά έ"
};
static const char* const kAccElUpper[] = {
  "Α Β Γ Δ Ε Ζ Η Θ Ι", "Κ Λ Μ Ν Ξ Ο Π Ρ Σ", "Σ Τ Υ Φ Χ Ψ Ω Ά Έ"
};

static const char* const kAccArPages[] = {
  "ا ب ت ث ج ح خ د ذ", "ر ز س ش ص ض ط ظ ع", "غ ف ق ك ل م ن ه و", "ي ة ى أ إ آ ء ئ ؤ"
};

static AccentDeck accentDeckForLanguage(UiLanguage lang) {
  switch (lang) {
    case UiLanguage::Czech:   return {kAccCsLower, kAccCsUpper, 2};
    case UiLanguage::Slovak:  return {kAccSkLower, kAccSkUpper, 2};
    case UiLanguage::Polish:  return {kAccPlLower, kAccPlUpper, 1};
    case UiLanguage::German:
    case UiLanguage::Dutch:   return {kAccDeLower, kAccDeUpper, 1};
    case UiLanguage::French:  return {kAccFrLower, kAccFrUpper, 2};
    case UiLanguage::Spanish:
    case UiLanguage::Filipino:return {kAccEsLower, kAccEsUpper, 1};
    case UiLanguage::Portuguese: return {kAccPtLower, kAccPtUpper, 2};
    case UiLanguage::Italian: return {kAccItLower, kAccItUpper, 1};
    case UiLanguage::Hungarian: return {kAccHuLower, kAccHuUpper, 1};
    case UiLanguage::Romanian: return {kAccRoLower, kAccRoUpper, 1};
    case UiLanguage::Croatian: return {kAccHrLower, kAccHrUpper, 1};
    case UiLanguage::Swedish:
    case UiLanguage::Finnish:
    case UiLanguage::Danish:
    case UiLanguage::Norwegian: return {kAccNordLower, kAccNordUpper, 1};
    case UiLanguage::Turkish: return {kAccTrLower, kAccTrUpper, 1};
    case UiLanguage::Vietnamese: return {kAccViLower, kAccViUpper, 2};
    case UiLanguage::Ukrainian: return {kAccUkLower, kAccUkUpper, 4};
    case UiLanguage::Russian:
    case UiLanguage::Bulgarian: return {kAccCyrLower, kAccCyrUpper, 4};
    case UiLanguage::Greek:   return {kAccElLower, kAccElUpper, 3};
    case UiLanguage::Arabic:  return {kAccArPages, kAccArPages, 4};
    default: return {nullptr, nullptr, 0};
  }
}

static uint8_t splitSpaceTokens(const char* pageStr, String outTokens[10]) {
  if (!pageStr) return 0;
  uint8_t count = 0;
  const char* p = pageStr;
  while (*p && count < 10) {
    while (*p == ' ') ++p;
    if (!*p) break;
    const char* start = p;
    while (*p && *p != ' ') ++p;
    outTokens[count] = String(start).substring(0, static_cast<unsigned int>(p - start));
    ++count;
  }
  return count;
}

// UTF-8 safe backspace: removes one complete UTF-8 codepoint from the end of `s`.
static void removeLastUtf8Codepoint(String& s) {
  int len = static_cast<int>(s.length());
  if (len <= 0) return;
  int cut = len - 1;
  while (cut > 0 && (static_cast<uint8_t>(s[cut]) & 0xC0u) == 0x80u) {
    --cut;
  }
  s.remove(static_cast<unsigned int>(cut));
}

// UTF-8 safe front-remove: removes one complete UTF-8 codepoint from index 0.
static void removeFirstUtf8Codepoint(String& s) {
  const unsigned int len = s.length();
  if (len == 0) return;
  unsigned int step = 1;
  while (step < len && (static_cast<uint8_t>(s[step]) & 0xC0u) == 0x80u) {
    ++step;
  }
  s.remove(0, step);
}

static bool hasNonAsciiBytes(const String& s) {
  for (unsigned int i = 0; i < s.length(); ++i) {
    if (static_cast<uint8_t>(s[i]) >= 0x80u) return true;
  }
  return false;
}

static const char* const* kbStdRowsFor(bool upperCase, bool symbolMode) {
  if (symbolMode) return kStdRowsSymbol;
  if (upperCase)  return kStdRowsUpper;
  return kStdRowsLower;
}

static bool kbIsCapsKey(uint8_t row, size_t col, size_t rowLen, char c) {
  return c == '^' && row == 2 && col + 1 == rowLen;
}

static bool kbIsSymbolKey(uint8_t row, size_t col, size_t rowLen, char c) {
  return c == '#' && row == 3 && col + 2 == rowLen;
}

static bool kbIsBackspaceKey(uint8_t row, size_t col, size_t rowLen, char c) {
  return c == '<' && row == 3 && col + 1 == rowLen;
}

static bool kbIsModifierKeyAt(uint8_t row, size_t col, size_t rowLen, char c) {
  return kbIsCapsKey(row, col, rowLen, c) || kbIsSymbolKey(row, col, rowLen, c);
}

static uint16_t kbKeyFill(char c, bool upperCase, bool symbolMode,
                          uint8_t row, size_t col, size_t rowLen) {
  if (kbIsCapsKey(row, col, rowLen, c) && upperCase && !symbolMode) return KB_BORDER();
  if (kbIsSymbolKey(row, col, rowLen, c) && symbolMode) return KB_BORDER();
  if (kbIsModifierKeyAt(row, col, rowLen, c) || kbIsBackspaceKey(row, col, rowLen, c)) {
    return UI_LABLE;
  }
  return KB_SURF();
}

static void kbDrawKeyLabel(char c, int x, int y, bool upperCase, bool symbolMode,
                           uint8_t row, size_t col, size_t rowLen) {
  if (kbIsCapsKey(row, col, rowLen, c)) {
    tft.print('^');
    return;
  }
  if (kbIsSymbolKey(row, col, rowLen, c)) {
    tft.print(symbolMode ? "ab" : "#");
    return;
  }
  if (kbIsBackspaceKey(row, col, rowLen, c)) {
    const int cx = x + KEY_W / 2;
    const int cy = y + KEY_H / 2;
    tft.drawLine(cx - 6, cy, cx - 2, cy - 4, D01_AMBER);
    tft.drawLine(cx - 6, cy, cx - 2, cy + 4, D01_AMBER);
    tft.drawFastHLine(cx - 2, cy - 4, 8, D01_AMBER);
    tft.drawFastHLine(cx - 2, cy + 4, 8, D01_AMBER);
    tft.drawFastVLine(cx + 6, cy - 4, 9, D01_AMBER);
    tft.drawLine(cx, cy - 2, cx + 3, cy + 2, D01_AMBER);
    tft.drawLine(cx + 3, cy - 2, cx, cy + 2, D01_AMBER);
    return;
  }
  if (c == ' ') {
    tft.drawFastHLine(x + 5, y + KEY_H - 6, KEY_W - 10, UI_ACCENT);
    tft.drawFastVLine(x + 5, y + KEY_H - 8, 3, UI_ACCENT);
    tft.drawFastVLine(x + KEY_W - 6, y + KEY_H - 8, 3, UI_ACCENT);
    return;
  }
  (void)upperCase;
  (void)symbolMode;
  tft.print(c);
}

static uint16_t kbKeyTextColor(uint16_t fill) {
  if (fill == KB_BORDER()) return UI_ON_ACCENT;
  if (fill == UI_LABLE) return UI_ACCENT;
  return KB_TEXT();
}

static bool readKeyboardTouch(int& x, int& y) {
#if TOUCH_USES_TFT_SPI
  tft.endWrite();
#endif
  return readTouchXY(x, y);
}

static void restoreTftAfterOsKeyboard() {
  tft.setTextSize(1);
  tft.setTextFont(1);
  tft.setTextDatum(TL_DATUM);
}

static void dismissKeyboardTouch() {
  delay(100);
  for (int i = 0; i < 80; ++i) {
    int tx = 0;
    int ty = 0;
    if (!readTouchXY(tx, ty)) {
      break;
    }
    delay(10);
  }
  resetTouchNavHeldState();
}

static String kbInputVisibleText(const String& value, bool cursorOn,
                                 int maxPixelW, bool unicodeMode) {
  LocalizedTFT::RawTextScope rawGuard(tft);
  String tail = value;
  if (cursorOn) {
    tail += "|";
  }
  if (unicodeMode) {
    tft.setTextSize(1);
    tft.setTextFont(2);
    while (tail.length() > 1 && (int)tft.rawTextWidth(tail, 2) > maxPixelW) {
      removeFirstUtf8Codepoint(tail);
    }
  } else {
    tft.setTextFont(1);
    tft.setTextSize(2);
    while (tail.length() > 1 && (int)tft.rawTextWidth(tail.c_str()) > maxPixelW) {
      tail.remove(0, 1);
    }
  }
  return tail;
}

void drawInputField(const String& value, bool cursorOn, int inputY) {
  // NÁVRH 01 Keyboard input field (ESP32-DIV-Design-01.pdf 011, 062-064):
  // Recessed rounded field with mint accent border and mint cursor '|'.
  // Render strictly in RawTextScope so user input (e.g. "Settings", "Back")
  // is NEVER passed through UI dictionary translation tr().
  LocalizedTFT::RawTextScope rawGuard(tft);
  constexpr int padX = 6;
  const int innerW = INPUT_W - padX * 2;
  const bool unicodeMode = hasNonAsciiBytes(value);

  tft.fillRoundRect(INPUT_X - 2, inputY - 1, INPUT_W + 4, INPUT_H + 2, 6, UI_LABLE);
  tft.drawRoundRect(INPUT_X - 2, inputY - 1, INPUT_W + 4, INPUT_H + 2, 6, KB_BORDER());
  tft.setTextColor(KB_TEXT(), UI_LABLE);
  tft.setTextWrap(false);

  const String vis = kbInputVisibleText(value, false, innerW - 8, unicodeMode);
  int curX = INPUT_X + padX;
  if (unicodeMode) {
    tft.setTextSize(1);
    tft.setTextFont(2);
    tft.drawRawString(vis, INPUT_X + padX, inputY + 4, 2);
    curX += tft.rawTextWidth(vis, 2);
  } else {
    tft.setTextFont(1);
    tft.setTextSize(2);
    tft.setCursor(INPUT_X + padX, inputY + 4);
    tft.printRaw(vis);
    curX += tft.rawTextWidth(vis.c_str());
    tft.setTextSize(1);
  }
  if (cursorOn && curX < INPUT_X + INPUT_W - 6) {
    tft.fillRect(curX + 1, inputY + 4, 2, INPUT_H - 8, KB_BORDER());
  }
}

void drawAccentBar(const AccentDeck& deck, uint8_t pageIdx, bool upperCase) {
  if (deck.pageCount == 0 || !deck.pagesLower) return;
  LocalizedTFT::RawTextScope rawGuard(tft);
  const uint8_t p = pageIdx % deck.pageCount;
  const char* pageStr = upperCase ? deck.pagesUpper[p] : deck.pagesLower[p];
  String tokens[10];
  const uint8_t count = splitSpaceTokens(pageStr, tokens);

  int x = KEY_START_X;
  tft.setTextSize(1);
  for (uint8_t col = 0; col < 10; ++col) {
    const bool isNextPageBtn = (deck.pageCount > 1 && col == 9);
    const uint16_t fill = isNextPageBtn ? UI_FOCUS_BG : KB_SURF();
    const uint16_t edge = isNextPageBtn ? KB_BORDER() : UI_LINE;
    const uint16_t fg   = isNextPageBtn ? KB_BORDER() : KB_TEXT();
    tft.fillRoundRect(x, ACCENT_Y, KEY_W, ACCENT_H, 4, fill);
    tft.drawRoundRect(x, ACCENT_Y, KEY_W, ACCENT_H, 4, edge);
    tft.setTextColor(fg, fill);
    if (isNextPageBtn) {
      tft.drawCentreString(">>", x + KEY_W / 2, ACCENT_Y + 6, 1);
    } else if (col < count) {
      tft.drawCentreString(tokens[col], x + KEY_W / 2, ACCENT_Y + 4, 1);
    }
    x += KEY_W + KEY_SPACING;
  }
}

void drawTitles(const OnScreenKeyboardConfig& cfg) {
  tft.setTextSize(1);
  if (cfg.titleLine1 && cfg.titleLine1[0]) {
    tft.setTextFont(2);
    tft.setTextColor(KB_TEXT(), KB_BG());
    tft.setCursor(10, 212);
    tft.println(cfg.titleLine1);
  }
  if (cfg.titleLine2 && cfg.titleLine2[0]) {
    tft.setTextFont(1);
    tft.setTextColor(UI_DIM_TEXT, KB_BG());
    tft.setCursor(10, 233);
    tft.println(cfg.titleLine2);
  }
}

void drawKeyboardKeys(const char* const* rows, uint8_t rowCount,
                      bool upperCase, bool symbolMode) {
  LocalizedTFT::RawTextScope rawGuard(tft);
  int y = KEY_START_Y;
  tft.setTextSize(1);
  tft.setTextFont(1);
  for (uint8_t row = 0; row < rowCount; ++row) {
    int x = KEY_START_X;
    const char* rowStr = rows[row];
    size_t len = strlen(rowStr);
    for (size_t col = 0; col < len; ++col) {
      char c = rowStr[col];
      const uint16_t fill = kbKeyFill(c, upperCase, symbolMode, row, col, len);
      const uint16_t edge = (fill == KB_BORDER()) ? KB_BORDER() : UI_LINE;
      const uint16_t text = kbKeyTextColor(fill);

      tft.fillRoundRect(x, y, KEY_W, KEY_H, 4, fill);
      tft.drawRoundRect(x, y, KEY_W, KEY_H, 4, edge);
      tft.setTextColor(text, fill);
      tft.setTextSize(1);
      const int cx = (kbIsSymbolKey(row, col, len, c) && symbolMode) ? (x + 5) : (x + 8);
      tft.setCursor(cx, y + 7);
      kbDrawKeyLabel(c, x, y, upperCase, symbolMode, row, col, len);
      x += KEY_W + KEY_SPACING;
    }
    y += KEY_H + KEY_SPACING;
  }
}

void drawButtons(const OnScreenKeyboardConfig& cfg) {
  // NÁVRH 01 Keyboard footer pills (011, 062-064): [Back] [Clear] [OK (solid mint)]
  const int btnY = cfg.buttonsY;

  tft.setTextSize(1);
  tft.setTextDatum(MC_DATUM);

  tft.fillRoundRect(6, btnY, 70, 26, 6, KB_SURF());
  tft.drawRoundRect(6, btnY, 70, 26, 6, UI_LINE);
  tft.setTextColor(KB_TEXT(), KB_SURF());
  tft.drawString(cfg.backLabel ? cfg.backLabel : "Back", 41, btnY + 13);

  tft.fillRoundRect(85, btnY, 70, 26, 6, KB_SURF());
  tft.drawRoundRect(85, btnY, 70, 26, 6, UI_LINE);
  tft.setTextColor(KB_TEXT(), KB_SURF());
  tft.drawString(cfg.middleLabel ? cfg.middleLabel : "", 120, btnY + 13);

  tft.fillRoundRect(164, btnY, 70, 26, 6, KB_BORDER());
  tft.setTextColor(UI_ON_ACCENT, KB_BORDER());
  tft.drawString(cfg.okLabel ? cfg.okLabel : "OK", 199, btnY + 13);

  tft.setTextDatum(TL_DATUM);
}

void showEmptyError(const OnScreenKeyboardConfig& cfg) {
  if (!cfg.emptyErrorMsg || !cfg.emptyErrorMsg[0]) return;
  tft.fillRect(INPUT_X, 196, INPUT_W, 14, KB_BG());
  tft.setTextColor(KB_WARN(), KB_BG());
  tft.setTextSize(1);
  tft.setCursor(INPUT_X, 198);
  tft.print(cfg.emptyErrorMsg);
}

bool handleKeyPress(char c, String& text, uint8_t maxLen,
                    bool& upperCase, bool& symbolMode,
                    uint8_t row, size_t col, size_t rowLen) {
  if (kbIsCapsKey(row, col, rowLen, c)) {
    if (symbolMode) {
      symbolMode = false;
    }
    upperCase = !upperCase;
    return true;
  }
  if (kbIsSymbolKey(row, col, rowLen, c)) {
    symbolMode = !symbolMode;
    return true;
  }
  if (kbIsBackspaceKey(row, col, rowLen, c)) {
    removeLastUtf8Codepoint(text);
    return true;
  }
  if (c == ' ') {
    if (text.length() + 1u <= maxLen) {
      text += ' ';
    }
    return true;
  }
  if (text.length() + 1u <= maxLen) {
    text += c;
  }
  return true;
}

}  // namespace

void osKeyboardUseStandardLayout(OnScreenKeyboardConfig& cfg) {
  cfg.rows     = nullptr;
  cfg.rowCount = OS_KEYBOARD_ROW_COUNT;
}

OnScreenKeyboardResult showOnScreenKeyboard(const OnScreenKeyboardConfig& cfg,
                                            const String& initial) {
  OnScreenKeyboardResult res;
  res.text      = initial;
  res.accepted  = false;
  res.cancelled = false;

  const bool useStandard = (cfg.rows == nullptr);
  const AccentDeck deck = useStandard ? accentDeckForLanguage(uiLanguage())
                                      : AccentDeck{nullptr, nullptr, 0};
  const bool hasAccents = (deck.pageCount > 0);
  const int inputY = hasAccents ? INPUT_Y_STD : INPUT_Y_CUST;
  uint8_t accentPage = 0;

  bool upperCase = false;
  bool symbolMode = false;
  const char* const* activeRows =
      useStandard ? kbStdRowsFor(upperCase, symbolMode) : cfg.rows;
  const uint8_t activeRowCount =
      useStandard ? OS_KEYBOARD_ROW_COUNT : cfg.rowCount;

  tft.fillRect(0, 37, tft.width(), tft.height() - 37, KB_BG());

  bool cursorOn = true;
  unsigned long lastBlink = millis();

  drawTitles(cfg);
  drawInputField(res.text, cursorOn, inputY);
  if (hasAccents) drawAccentBar(deck, accentPage, upperCase);
  drawKeyboardKeys(activeRows, activeRowCount, upperCase, symbolMode);
  drawButtons(cfg);

  uint8_t shuffleIndex = 0;

  while (true) {
    unsigned long now = millis();
    if (now - lastBlink >= CURSOR_BLINK_MS) {
      cursorOn = !cursorOn;
      drawInputField(res.text, cursorOn, inputY);
      lastBlink = now;
    }

    int tx, ty;
    if (!readKeyboardTouch(tx, ty)) {
      delay(10);
      continue;
    }

    delay(75);

    // 1. Check National Diacritics Quick-Bar hit
    if (hasAccents && ty >= ACCENT_Y && ty <= ACCENT_Y + ACCENT_H) {
      int x = KEY_START_X;
      for (uint8_t col = 0; col < 10; ++col) {
        if (tx >= x && tx <= x + KEY_W) {
          const bool isNextPageBtn = (deck.pageCount > 1 && col == 9);
          if (isNextPageBtn) {
            accentPage = (accentPage + 1) % deck.pageCount;
            drawAccentBar(deck, accentPage, upperCase);
          } else {
            const uint8_t p = accentPage % deck.pageCount;
            const char* pageStr = upperCase ? deck.pagesUpper[p] : deck.pagesLower[p];
            String tokens[10];
            const uint8_t count = splitSpaceTokens(pageStr, tokens);
            if (col < count && res.text.length() + tokens[col].length() <= cfg.maxLen) {
              tft.fillRect(x, ACCENT_Y, KEY_W, ACCENT_H, KB_BORDER());
              tft.setTextColor(KB_BG(), KB_BORDER());
              tft.drawCentreString(tokens[col], x + KEY_W / 2, ACCENT_Y + 4, 1);
              delay(85);
              res.text += tokens[col];
              drawAccentBar(deck, accentPage, upperCase);
              drawInputField(res.text, cursorOn, inputY);
            }
          }
          break;
        }
        x += KEY_W + KEY_SPACING;
      }
      continue;
    }

    // 2. Check Standard / Custom 4-row keys
    int y = KEY_START_Y;
    bool hitSomething = false;
    for (uint8_t row = 0; row < activeRowCount; ++row) {
      int x = KEY_START_X;
      const char* rowStr = activeRows[row];
      size_t len = strlen(rowStr);
      for (size_t col = 0; col < len; ++col) {
        if (tx >= x && tx <= x + KEY_W && ty >= y && ty <= y + KEY_H) {
          char c = rowStr[col];

          tft.fillRect(x, y, KEY_W, KEY_H, KB_BORDER());
          tft.setTextColor(KB_TEXT(), KB_BORDER());
          tft.setTextSize(1);
          tft.setTextFont(1);
          tft.setCursor(x + 8, y + 7);
          if (useStandard && kbIsModifierKeyAt(row, col, len, c)) {
            kbDrawKeyLabel(c, x, y, upperCase, symbolMode, row, col, len);
          } else if (c == ' ') {
            tft.drawRect(x + 4, y + KEY_H - 6, KEY_W - 8, 2, KB_TEXT());
          } else {
            tft.print(c);
          }
          delay(85);

          if (useStandard) {
            const bool prevUpper = upperCase;
            handleKeyPress(c, res.text, cfg.maxLen, upperCase, symbolMode, row, col, len);
            activeRows = kbStdRowsFor(upperCase, symbolMode);
            if (hasAccents && prevUpper != upperCase) {
              drawAccentBar(deck, accentPage, upperCase);
            }
          } else if (c == '<') {
            removeLastUtf8Codepoint(res.text);
          } else if (c != ' ') {
            if (res.text.length() + 1u <= cfg.maxLen) {
              res.text += c;
            }
          } else if (res.text.length() + 1u <= cfg.maxLen) {
            res.text += ' ';
          }

          drawKeyboardKeys(activeRows, activeRowCount, upperCase, symbolMode);
          drawInputField(res.text, cursorOn, inputY);
          hitSomething = true;
          break;
        }
        x += KEY_W + KEY_SPACING;
      }
      if (hitSomething) break;
      y += KEY_H + KEY_SPACING;
    }

    if (hitSomething) continue;

    const int btnY = cfg.buttonsY;

    if (tx >= 5 && tx <= 75 && ty >= btnY && ty <= btnY + 25) {
      res.cancelled = true;
      res.accepted  = false;
      dismissKeyboardTouch();
      restoreTftAfterOsKeyboard();
      return res;
    }

    if (tx >= 85 && tx <= 155 && ty >= btnY && ty <= btnY + 25) {
      if (cfg.enableShuffle && cfg.shuffleNames && cfg.shuffleCount > 0) {
        res.text = cfg.shuffleNames[shuffleIndex];
        shuffleIndex = (shuffleIndex + 1) % cfg.shuffleCount;
        drawInputField(res.text, cursorOn, inputY);
      } else {
        removeLastUtf8Codepoint(res.text);
        drawInputField(res.text, cursorOn, inputY);
      }
      continue;
    }

    if (tx >= 165 && tx <= 235 && ty >= btnY && ty <= btnY + 25) {
      if (cfg.requireNonEmpty && res.text.length() == 0) {
        showEmptyError(cfg);
        continue;
      }
      res.accepted  = true;
      res.cancelled = false;
      dismissKeyboardTouch();
      restoreTftAfterOsKeyboard();
      return res;
    }
  }
}
