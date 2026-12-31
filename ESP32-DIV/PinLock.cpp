#include "PinLock.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>
#include <mbedtls/sha256.h>

#include "Language.h"
#include "SettingsStore.h"
#include "Touchscreen.h"
#include "config.h"
#include "shared.h"
#include "utils.h"

namespace {

constexpr const char* PIN_NAMESPACE = "mk-pin-lock";
constexpr const char* PIN_KEY = "record";
constexpr const char* PIN_FAILS_KEY = "fails";
constexpr uint32_t PIN_MAGIC = 0x4D4B5031u;  // "MKP1"
constexpr uint8_t PIN_MIN_LENGTH = 4;
constexpr uint8_t PIN_MAX_LENGTH = 8;

constexpr int KEY_COLS = 3;
constexpr int KEY_ROWS = 4;
constexpr int KEY_X = 16;
constexpr int KEY_Y = 104;
constexpr int KEY_W = 64;
constexpr int KEY_H = 44;
constexpr int KEY_GAP_X = 8;
constexpr int KEY_GAP_Y = 5;

struct __attribute__((packed)) PinRecord {
  uint32_t magic;
  uint8_t length;
  uint8_t salt[8];
  uint8_t digest[32];
  uint32_t checksum;
};

struct PinEntry {
  char digits[PIN_MAX_LENGTH + 1] = {0};
  uint8_t length = 0;
};

enum class EntryResult : uint8_t { Confirmed, Cancelled };
enum class ManageAction : uint8_t { Exit, ToggleOrDisable, ChangePin };

static uint32_t recordChecksum(const PinRecord& record) {
  uint32_t hash = 2166136261u;
  const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&record);
  const size_t length = offsetof(PinRecord, checksum);
  for (size_t i = 0; i < length; ++i) {
    hash ^= bytes[i];
    hash *= 16777619u;
  }
  return hash;
}

static void digestPin(const char* pin, uint8_t length, const uint8_t salt[8],
                      uint8_t output[32]) {
  uint8_t input[8 + PIN_MAX_LENGTH] = {0};
  memcpy(input, salt, 8);
  memcpy(input + 8, pin, length);
  mbedtls_sha256_ret(input, 8u + length, output, 0);
  memset(input, 0, sizeof(input));
}

static uint8_t loadFailedAttempts() {
  Preferences prefs;
  if (!prefs.begin(PIN_NAMESPACE, true)) return 0;
  const uint8_t fails = prefs.getUChar(PIN_FAILS_KEY, 0);
  prefs.end();
  return fails;
}

static void saveFailedAttempts(uint8_t fails) {
  Preferences prefs;
  if (!prefs.begin(PIN_NAMESPACE, false)) return;
  if (fails == 0) {
    if (prefs.isKey(PIN_FAILS_KEY)) prefs.remove(PIN_FAILS_KEY);
  } else {
    prefs.putUChar(PIN_FAILS_KEY, fails);
  }
  prefs.end();
}

static uint8_t backoffSecondsForFailures(uint8_t fails) {
  if (fails < 5) return 0;
  if (fails == 5) return 5;
  if (fails == 6) return 10;
  if (fails == 7) return 20;
  return 30;
}

static bool loadRecord(PinRecord& record) {
  memset(&record, 0, sizeof(record));
  Preferences prefs;
  if (!prefs.begin(PIN_NAMESPACE, true)) return false;
  const size_t got = prefs.getBytes(PIN_KEY, &record, sizeof(record));
  prefs.end();
  return got == sizeof(record) && record.magic == PIN_MAGIC &&
         record.length >= PIN_MIN_LENGTH && record.length <= PIN_MAX_LENGTH &&
         record.checksum == recordChecksum(record);
}

static bool saveRecord(const PinEntry& entry) {
  if (entry.length < PIN_MIN_LENGTH || entry.length > PIN_MAX_LENGTH) return false;
  PinRecord record{};
  record.magic = PIN_MAGIC;
  record.length = entry.length;
  esp_fill_random(record.salt, sizeof(record.salt));
  digestPin(entry.digits, entry.length, record.salt, record.digest);
  record.checksum = recordChecksum(record);

  Preferences prefs;
  if (!prefs.begin(PIN_NAMESPACE, false)) return false;
  const size_t written = prefs.putBytes(PIN_KEY, &record, sizeof(record));
  if (prefs.isKey(PIN_FAILS_KEY)) prefs.remove(PIN_FAILS_KEY);
  prefs.end();
  memset(&record, 0, sizeof(record));
  return written == sizeof(PinRecord);
}

static bool eraseRecord() {
  Preferences prefs;
  if (!prefs.begin(PIN_NAMESPACE, false)) return false;
  const bool existed = prefs.isKey(PIN_KEY);
  const bool removed = !existed || prefs.remove(PIN_KEY);
  if (prefs.isKey(PIN_FAILS_KEY)) prefs.remove(PIN_FAILS_KEY);
  prefs.end();
  return removed;
}

static void eraseLegacyNfcLock() {
  Preferences prefs;
  if (!prefs.begin("mk-nfc-lock", false)) return;
  if (prefs.isKey("uid")) prefs.remove("uid");
  prefs.end();
}

// Constant-time digest verification without early length leak.
static bool pinMatches(const PinEntry& entry, const PinRecord& record) {
  uint8_t digest[32] = {0};
  digestPin(entry.digits, entry.length, record.salt, digest);
  uint8_t difference = entry.length ^ record.length;
  for (size_t i = 0; i < sizeof(digest); ++i) {
    difference |= digest[i] ^ record.digest[i];
  }
  memset(digest, 0, sizeof(digest));
  return difference == 0;
}

static const char* keyLabel(uint8_t index) {
  static const char* const labels[KEY_ROWS * KEY_COLS] = {
      "1", "2", "3", "4", "5", "6", "7", "8", "9", "<", "0", "OK"};
  return index < KEY_ROWS * KEY_COLS ? labels[index] : "";
}

static int keyDigit(uint8_t index) {
  if (index <= 8u) return (int)index + 1;
  if (index == 10u) return 0;
  return -1;
}

enum class KeyVisual : uint8_t { Normal, Focused, Pressed };

static void drawBackspaceGlyph(int16_t cx, int16_t cy, uint16_t col) {
  // NÁVRH 01 pentagon backspace '<×' vector glyph.
  tft.drawLine(cx - 8, cy, cx - 3, cy - 5, col);
  tft.drawLine(cx - 8, cy, cx - 3, cy + 5, col);
  tft.drawFastHLine(cx - 3, cy - 5, 11, col);
  tft.drawFastHLine(cx - 3, cy + 5, 11, col);
  tft.drawFastVLine(cx + 8, cy - 5, 11, col);
  tft.drawLine(cx - 1, cy - 2, cx + 4, cy + 3, col);
  tft.drawLine(cx + 4, cy - 2, cx - 1, cy + 3, col);
}

static void drawKey(uint8_t index, KeyVisual visual) {
  // NÁVRH 01 PIN keypad key (ESP32-DIV-Design-01.pdf 010, 051-053):
  // Clean rounded dark-slate digit keys (no 3x2 menu dots), vector '<×' on
  // index 9, and solid mint accent 'OK' on index 11.
  const int row = index / KEY_COLS;
  const int col = index % KEY_COLS;
  const int x = KEY_X + col * (KEY_W + KEY_GAP_X);
  const int y = KEY_Y + row * (KEY_H + KEY_GAP_Y);
  const bool isOk = (index == 11u);
  const bool isBack = (index == 9u);
  const bool focused = (visual == KeyVisual::Focused);
  const bool pressed = (visual == KeyVisual::Pressed);

  tft.fillRect(x, y, KEY_W + 2, KEY_H + 2, UI_BG);

  uint16_t fill = UI_FG;
  uint16_t edge = UI_LINE;
  uint16_t text = UI_TEXT;

  if (isOk) {
    fill = pressed ? UI_FOCUS_BG : UI_ACCENT;
    edge = UI_ACCENT;
    text = pressed ? UI_ACCENT : UI_ON_ACCENT;
  } else if (pressed) {
    fill = UI_ACCENT;
    edge = UI_ACCENT;
    text = UI_ON_ACCENT;
  } else if (focused) {
    fill = UI_FOCUS_BG;
    edge = UI_ACCENT;
    text = UI_ACCENT;
  } else if (isBack) {
    text = D01_AMBER;
  }

  tft.fillRoundRect(x, y, KEY_W, KEY_H, 7, fill);
  tft.drawRoundRect(x, y, KEY_W, KEY_H, 7, edge);
  if (focused) {
    tft.drawRoundRect(x + 1, y + 1, KEY_W - 2, KEY_H - 2, 6, UI_TEXT);
  }

  if (isBack) {
    drawBackspaceGlyph(x + KEY_W / 2, y + KEY_H / 2, text);
  } else {
    tft.setTextDatum(MC_DATUM);
    tft.setTextFont(isOk ? 2 : 4);
    tft.setTextColor(text, fill);
    tft.drawString(keyLabel(index), x + KEY_W / 2, y + KEY_H / 2 + 1);
    tft.setTextDatum(TL_DATUM);
  }
}

static void pulseKey(uint8_t index, bool restoreFocus) {
  drawKey(index, KeyVisual::Pressed);
  delay(70);
  drawKey(index, restoreFocus ? KeyVisual::Focused : KeyVisual::Normal);
}

static void drawEntryDots(const PinEntry& entry, uint16_t color) {
  tft.fillRect(14, 71, TFT_WIDTH - 28, 22, UI_LABLE);
  const int spacing = 20;
  const int total = PIN_MAX_LENGTH * spacing;
  const int startX = (TFT_WIDTH - total) / 2 + spacing / 2;
  for (uint8_t i = 0; i < PIN_MAX_LENGTH; ++i) {
    const int x = startX + i * spacing;
    if (i < entry.length) {
      tft.fillCircle(x, 82, 4, color);
    } else {
      tft.drawCircle(x, 82, 4, UI_LINE);
    }
  }
}

static void drawStatus(const char* status, uint16_t color, bool errorBorder = false) {
  tft.drawRoundRect(8, 42, TFT_WIDTH - 16, 55, 7, errorBorder ? D01_CORAL : UI_LINE);
  tft.fillRect(14, 46, TFT_WIDTH - 28, 20, UI_LABLE);
  tft.setTextDatum(MC_DATUM);
  tft.setTextFont(1);
  tft.setTextColor(color, UI_LABLE);
  tft.drawString(status ? status : "", TFT_WIDTH / 2, 56);
  tft.setTextDatum(TL_DATUM);
}

static void enforceBackoffIfNeeded() {
  const uint8_t fails = loadFailedAttempts();
  const uint8_t waitSec = backoffSecondsForFailures(fails);
  if (waitSec == 0) return;
  for (uint8_t rem = waitSec; rem > 0; --rem) {
    char msg[64];
    snprintf(msg, sizeof(msg), "%s (%us)", tr("Too many attempts"), (unsigned)rem);
    drawStatus(msg, D01_AMBER, true);
    delay(1000);
  }
}

static void drawPinPad(const char* title, const char* status, const PinEntry& entry,
                       int8_t focus, bool allowCancel) {
  tft.fillScreen(UI_BG);
  tft.fillRoundRect(8, 5, TFT_WIDTH - 16, 31, 7, UI_FG);
  tft.drawRoundRect(8, 5, TFT_WIDTH - 16, 31, 7, UI_LINE);
  tft.setTextDatum(MC_DATUM);
  tft.setTextFont(2);
  tft.setTextColor(UI_TEXT, UI_FG);
  tft.drawString(title, TFT_WIDTH / 2, 20);
  if (allowCancel) {
    const int cx = 22, cy = 20;
    tft.drawLine(cx - 4, cy - 4, cx + 4, cy + 4, D01_CORAL);
    tft.drawLine(cx + 4, cy - 4, cx - 4, cy + 4, D01_CORAL);
  }
  tft.setTextDatum(TL_DATUM);
  tft.fillRoundRect(8, 42, TFT_WIDTH - 16, 55, 7, UI_LABLE);
  tft.drawRoundRect(8, 42, TFT_WIDTH - 16, 55, 7, UI_LINE);
  drawStatus(status, UI_DIM_TEXT, false);
  drawEntryDots(entry, UI_ACCENT);
  for (uint8_t i = 0; i < KEY_ROWS * KEY_COLS; ++i) {
    drawKey(i, focus >= 0 && i == (uint8_t)focus
                   ? KeyVisual::Focused
                   : KeyVisual::Normal);
  }
}

static int touchedKey(int x, int y) {
  for (int index = 0; index < KEY_ROWS * KEY_COLS; ++index) {
    const int row = index / KEY_COLS;
    const int col = index % KEY_COLS;
    const int bx = KEY_X + col * (KEY_W + KEY_GAP_X);
    const int by = KEY_Y + row * (KEY_H + KEY_GAP_Y);
    if (x >= bx && x < bx + KEY_W && y >= by && y < by + KEY_H) return index;
  }
  return -1;
}

static void clearEntry(PinEntry& entry) {
  memset(entry.digits, 0, sizeof(entry.digits));
  entry.length = 0;
}

static EntryResult collectPin(const char* title, const char* initialStatus,
                              PinEntry& entry, bool allowCancel,
                              const PinRecord* verifyAgainst) {
  clearEntry(entry);
  int8_t focus = -1;
  // Physical PCF8574 D-pad is ALWAYS enabled (including at bootGate) so users
  // with miscalibrated touchscreens can always unlock the device!
  bool touchHeld = isTouchDownDismiss();
  bool prevUp = isPhysicalButtonPressed(BTN_UP);
  bool prevDown = isPhysicalButtonPressed(BTN_DOWN);
  bool prevLeft = isPhysicalButtonPressed(BTN_LEFT);
  bool prevRight = isPhysicalButtonPressed(BTN_RIGHT);
  bool prevSelect = isPhysicalButtonPressed(BTN_SELECT);
  drawPinPad(title, initialStatus, entry, focus, allowCancel);

  if (verifyAgainst) {
    enforceBackoffIfNeeded();
    drawStatus(initialStatus, UI_DIM_TEXT);
  }

  for (;;) {
    int selected = -1;
    int tx = 0, ty = 0;
    const bool touching = readTouchXYDismiss(tx, ty);
    if (touching && !touchHeld) {
      if (allowCancel && ty < 40 && tx < 48) return EntryResult::Cancelled;
      selected = touchedKey(tx, ty);
      if (selected >= 0) {
        if (focus >= 0) drawKey((uint8_t)focus, KeyVisual::Normal);
        focus = -1;
        pulseKey((uint8_t)selected, false);
      }
    }
    touchHeld = touching;

    const bool up = isPhysicalButtonPressed(BTN_UP);
    const bool down = isPhysicalButtonPressed(BTN_DOWN);
    const bool left = isPhysicalButtonPressed(BTN_LEFT);
    const bool right = isPhysicalButtonPressed(BTN_RIGHT);
    const bool select = isPhysicalButtonPressed(BTN_SELECT);
    if (up && !prevUp) {
      if (focus >= 0) drawKey((uint8_t)focus, KeyVisual::Normal);
      focus = focus < 0 ? 4 :
          (int8_t)((focus + KEY_ROWS * KEY_COLS - KEY_COLS) % (KEY_ROWS * KEY_COLS));
      drawKey((uint8_t)focus, KeyVisual::Focused);
    } else if (down && !prevDown) {
      if (focus >= 0) drawKey((uint8_t)focus, KeyVisual::Normal);
      focus = focus < 0 ? 4 :
          (int8_t)((focus + KEY_COLS) % (KEY_ROWS * KEY_COLS));
      drawKey((uint8_t)focus, KeyVisual::Focused);
    } else if (left && !prevLeft) {
      if (focus >= 0) drawKey((uint8_t)focus, KeyVisual::Normal);
      focus = focus < 0 ? 4 :
          (int8_t)((focus + KEY_ROWS * KEY_COLS - 1) % (KEY_ROWS * KEY_COLS));
      drawKey((uint8_t)focus, KeyVisual::Focused);
    } else if (right && !prevRight) {
      if (focus >= 0) drawKey((uint8_t)focus, KeyVisual::Normal);
      focus = focus < 0 ? 4 :
          (int8_t)((focus + 1) % (KEY_ROWS * KEY_COLS));
      drawKey((uint8_t)focus, KeyVisual::Focused);
    } else if (select && !prevSelect) {
      if (focus < 0) {
        focus = 4;  // Focus center key '5' on first press
        drawKey((uint8_t)focus, KeyVisual::Focused);
      } else {
        selected = (uint8_t)focus;
        pulseKey((uint8_t)focus, true);
      }
    }
    prevUp = up;
    prevDown = down;
    prevLeft = left;
    prevRight = right;
    prevSelect = select;

    if (selected >= 0) {
      const int digit = keyDigit((uint8_t)selected);
      if (digit >= 0 && entry.length < PIN_MAX_LENGTH) {
        entry.digits[entry.length++] = (char)('0' + digit);
        entry.digits[entry.length] = '\0';
        drawEntryDots(entry, UI_ACCENT);
        // Security: never auto-verify on entry.length == verifyAgainst->length,
        // as that leaks the exact stored PIN length to an observer!
      } else if (selected == 9) {
        if (entry.length > 0) {
          entry.digits[--entry.length] = '\0';
          drawEntryDots(entry, UI_ACCENT);
        } else if (allowCancel) {
          return EntryResult::Cancelled;
        }
      } else if (selected == 11) {
        if (verifyAgainst) {
          if (entry.length >= PIN_MIN_LENGTH && pinMatches(entry, *verifyAgainst)) {
            saveFailedAttempts(0);
            return EntryResult::Confirmed;
          }
          uint8_t fails = loadFailedAttempts();
          if (fails < 250) ++fails;
          saveFailedAttempts(fails);
          drawStatus(tr("Incorrect PIN"), D01_CORAL, true);
          drawEntryDots(entry, D01_CORAL);
          delay(450);
          clearEntry(entry);
          drawEntryDots(entry, UI_ACCENT);
          enforceBackoffIfNeeded();
          drawStatus(initialStatus, UI_DIM_TEXT, false);
        } else if (entry.length >= PIN_MIN_LENGTH) {
          return EntryResult::Confirmed;
        } else {
          drawStatus(tr("PIN must contain 4-8 digits"), D01_AMBER, false);
        }
      }
    }
    delay(8);
  }
}

static void drawResult(const char* title, const char* message, uint16_t color) {
  // NÁVRH 01 PIN result card (ESP32-DIV-Design-01.pdf 057-061):
  // Elevated rounded slate card, circular outline with vector '✓' or '✕'.
  tft.fillScreen(UI_BG);
  tft.fillRoundRect(18, 72, TFT_WIDTH - 36, 156, 10, UI_FG);
  tft.drawRoundRect(18, 72, TFT_WIDTH - 36, 156, 10, color);
  const int cx = TFT_WIDTH / 2;
  const int cy = 116;
  tft.fillCircle(cx, cy, 22, UI_LABLE);
  tft.drawCircle(cx, cy, 22, color);
  tft.drawCircle(cx, cy, 21, color);
  if (color == UI_OK) {
    tft.drawLine(cx - 9, cy + 1, cx - 2, cy + 8, color);
    tft.drawLine(cx - 9, cy + 2, cx - 2, cy + 9, color);
    tft.drawLine(cx - 2, cy + 8, cx + 10, cy - 6, color);
    tft.drawLine(cx - 2, cy + 9, cx + 10, cy - 5, color);
  } else {
    tft.drawLine(cx - 8, cy - 8, cx + 8, cy + 8, color);
    tft.drawLine(cx - 7, cy - 8, cx + 9, cy + 8, color);
    tft.drawLine(cx + 8, cy - 8, cx - 8, cy + 8, color);
    tft.drawLine(cx + 9, cy - 8, cx - 7, cy + 8, color);
  }
  tft.setTextDatum(MC_DATUM);
  tft.setTextFont(2);
  tft.setTextColor(color, UI_FG);
  tft.drawString(title, TFT_WIDTH / 2, 166);
  tft.setTextFont(1);
  tft.setTextColor(UI_DIM_TEXT, UI_FG);
  tft.drawString(message, TFT_WIDTH / 2, 194);
  tft.setTextDatum(TL_DATUM);
}

static ManageAction waitManageAction(bool currentlyEnabled) {
  uint8_t focusBtn = 1;  // 0=Exit, 1=Enable/Disable, 2=Change PIN
  const uint8_t btnCount = currentlyEnabled ? 3 : 2;

  auto redrawManage = [&]() {
    tft.fillScreen(UI_BG);
    tft.fillRoundRect(8, 5, TFT_WIDTH - 16, 32, 7, UI_FG);
    tft.drawRoundRect(8, 5, TFT_WIDTH - 16, 32, 7, UI_LINE);
    tft.setTextDatum(MC_DATUM);
    tft.setTextFont(2);
    tft.setTextColor(UI_TEXT, UI_FG);
    tft.drawString(tr("PIN Device Lock"), TFT_WIDTH / 2, 21);

    tft.fillRoundRect(16, 56, TFT_WIDTH - 32, 74, 8, UI_FG);
    tft.drawRoundRect(16, 56, TFT_WIDTH - 32, 74, 8,
                      currentlyEnabled ? UI_OK : UI_LINE);
    const uint16_t lockCol = currentlyEnabled ? UI_OK : UI_DIM_TEXT;
    tft.drawRoundRect(114, 67, 12, 10, 2, lockCol);
    tft.drawCircle(120, 67, 4, lockCol);
    tft.setTextFont(2);
    tft.setTextColor(lockCol, UI_FG);
    tft.drawString(currentlyEnabled ? tr("Lock is enabled") : tr("Lock is disabled"),
                   TFT_WIDTH / 2, 104);

    auto drawManageBtn = [&](int bx, int by, int bw, int bh, const char* lbl,
                             bool focused, bool primary, bool danger) {
      uint16_t fill = primary ? UI_ACCENT : (focused ? UI_FOCUS_BG : UI_FG);
      uint16_t edge = danger ? D01_CORAL : ((primary || focused) ? UI_ACCENT : UI_LINE);
      uint16_t txt  = primary ? UI_ON_ACCENT : (danger ? D01_CORAL : (focused ? UI_ACCENT : UI_TEXT));
      tft.fillRoundRect(bx, by, bw, bh, 7, fill);
      tft.drawRoundRect(bx, by, bw, bh, 7, edge);
      if (focused) {
        tft.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 6, primary ? UI_TEXT : UI_ACCENT);
      }
      tft.setTextDatum(MC_DATUM);
      tft.setTextFont(2);
      tft.setTextColor(txt, fill);
      tft.drawString(lbl, bx + bw / 2, by + bh / 2);
    };

    if (currentlyEnabled) {
      drawManageBtn(16, 152, TFT_WIDTH - 32, 44, tr("Change PIN"),
                    focusBtn == 2, false, false);
    }

    const int y = 220;
    drawManageBtn(14, y, 98, 48, tr("Exit"), focusBtn == 0, false, false);
    drawManageBtn(128, y, 98, 48,
                  currentlyEnabled ? tr("Disable") : tr("Enable"),
                  focusBtn == 1, !currentlyEnabled, currentlyEnabled);
    tft.setTextDatum(TL_DATUM);
  };

  redrawManage();

  bool touchHeld = isTouchDownDismiss();
  bool prevLeft = isPhysicalButtonPressed(BTN_LEFT);
  bool prevRight = isPhysicalButtonPressed(BTN_RIGHT);
  bool prevUp = isPhysicalButtonPressed(BTN_UP);
  bool prevDown = isPhysicalButtonPressed(BTN_DOWN);
  bool prevSelect = isPhysicalButtonPressed(BTN_SELECT);

  for (;;) {
    int x = 0, yTouch = 0;
    const bool touching = readTouchXYDismiss(x, yTouch);
    if (touching && !touchHeld) {
      if (currentlyEnabled && yTouch >= 152 && yTouch < 198 && x >= 18 && x < TFT_WIDTH - 18) {
        return ManageAction::ChangePin;
      }
      if (yTouch >= 220 && yTouch < 272) {
        if (x >= 14 && x < 110) return ManageAction::Exit;
        if (x >= 130 && x < 226) return ManageAction::ToggleOrDisable;
      }
    }
    touchHeld = touching;

    const bool left = isPhysicalButtonPressed(BTN_LEFT);
    const bool right = isPhysicalButtonPressed(BTN_RIGHT);
    const bool up = isPhysicalButtonPressed(BTN_UP);
    const bool down = isPhysicalButtonPressed(BTN_DOWN);
    const bool select = isPhysicalButtonPressed(BTN_SELECT);

    if ((left && !prevLeft) || (up && !prevUp)) {
      focusBtn = (focusBtn + btnCount - 1) % btnCount;
      redrawManage();
    } else if ((right && !prevRight) || (down && !prevDown)) {
      focusBtn = (focusBtn + 1) % btnCount;
      redrawManage();
    } else if (select && !prevSelect) {
      if (focusBtn == 0) return ManageAction::Exit;
      if (focusBtn == 1) return ManageAction::ToggleOrDisable;
      return ManageAction::ChangePin;
    }

    prevLeft = left;
    prevRight = right;
    prevUp = up;
    prevDown = down;
    prevSelect = select;
    delay(8);
  }
}

static bool enrollNewPinLoop() {
  for (;;) {
    PinEntry first{};
    if (collectPin(tr("SET NEW PIN"), tr("PIN must contain 4-8 digits"), first,
                   true, nullptr) == EntryResult::Cancelled) {
      clearEntry(first);
      return false;
    }

    PinEntry confirm{};
    if (collectPin(tr("CONFIRM PIN"), tr("Enter PIN again"), confirm, true,
                   nullptr) == EntryResult::Cancelled) {
      clearEntry(first);
      clearEntry(confirm);
      return false;
    }

    const bool same = first.length == confirm.length &&
                      memcmp(first.digits, confirm.digits, first.length) == 0;
    if (!same) {
      drawResult(tr("PIN MISMATCH"), tr("PINs do not match - try again"), D01_CORAL);
      clearEntry(first);
      clearEntry(confirm);
      delay(950);
      continue;
    }

    const bool saved = saveRecord(first);
    clearEntry(first);
    clearEntry(confirm);
    drawResult(saved ? tr("PIN UNLOCK CONFIGURED") : tr("NVS ERROR"),
               saved ? tr("PIN lock active on reboot") : tr("PIN could not be stored"),
               saved ? UI_OK : D01_CORAL);
    Serial.printf("[pin-lock] enrol %s\n", saved ? "ok" : "failed");
    delay(1000);
    return saved;
  }
}

}  // namespace

namespace PinLock {

bool enabled() {
  PinRecord record{};
  const bool result = loadRecord(record);
  memset(&record, 0, sizeof(record));
  return result;
}

void bootGate() {
  eraseLegacyNfcLock();
  PinRecord record{};
  if (!loadRecord(record)) return;

  PinEntry entry{};
  collectPin(tr("PIN DEVICE LOCK"), tr("Enter PIN"), entry, false, &record);
  clearEntry(entry);
  memset(&record, 0, sizeof(record));
  drawResult(tr("DEVICE UNLOCKED"), tr("Access granted"), UI_OK);
  Serial.println(F("[pin-lock] boot PIN accepted"));
  delay(350);
}

void manage() {
  eraseLegacyNfcLock();
  PinRecord currentRecord{};
  const bool wasEnabled = loadRecord(currentRecord);
  const ManageAction action = waitManageAction(wasEnabled);
  if (action == ManageAction::Exit) {
    memset(&currentRecord, 0, sizeof(currentRecord));
    return;
  }

  if (wasEnabled) {
    // Require authenticating with current PIN before disabling or changing PIN!
    PinEntry verifyEntry{};
    const EntryResult auth = collectPin(tr("PIN DEVICE LOCK"),
                                        tr("Enter current PIN"), verifyEntry,
                                        true, &currentRecord);
    clearEntry(verifyEntry);
    memset(&currentRecord, 0, sizeof(currentRecord));
    if (auth == EntryResult::Cancelled) return;

    if (action == ManageAction::ToggleOrDisable) {
      const bool erased = eraseRecord();
      drawResult(erased ? tr("PIN UNLOCK DISABLED") : tr("NVS ERROR"),
                 erased ? tr("Stored PIN erased") : tr("PIN could not be erased"),
                 erased ? UI_OK : D01_CORAL);
      Serial.printf("[pin-lock] disable %s\n", erased ? "ok" : "failed");
      delay(900);
      return;
    }

    // Change PIN
    enrollNewPinLoop();
    return;
  }

  memset(&currentRecord, 0, sizeof(currentRecord));
  enrollNewPinLoop();
}

}  // namespace PinLock
