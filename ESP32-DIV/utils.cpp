#include <SD.h>
#include <SPI.h>
#include <Adafruit_NeoPixel.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include "driver/gpio.h"
#include "Touchscreen.h"
#include "config.h"
#include "mk_signal_boot.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_heap_caps.h"
#include "icon.h"
#include "gps.h"
#include "Language.h"
#include "NrfSupervisor.h"
#include "SystemEnhancements.h"
#include "shared.h"
#include "utils.h"

void drawToolbarIcon(int16_t x, int16_t y, const uint8_t* bitmap,
                     uint16_t color) {
  if (!bitmap) return;
  constexpr int src = TOOLBAR_ICON_SOURCE_SIZE;
  constexpr int dst = TOOLBAR_ICON_VISUAL_SIZE;
  for (int sy = 0; sy < src; ++sy) {
    const int dy0 = (sy * dst) / src;
    const int dy1 = ((sy + 1) * dst) / src;
    for (int sx = 0; sx < src; ++sx) {
      const uint8_t bits = pgm_read_byte(bitmap + sy * 2 + sx / 8);
      if ((bits & (0x80u >> (sx & 7))) == 0) continue;
      const int dx0 = (sx * dst) / src;
      const int dx1 = ((sx + 1) * dst) / src;
      tft.fillRect(x + dx0, y + dy0, dx1 - dx0, dy1 - dy0, color);
    }
  }
}

bool toolbarIconHitX(int16_t touchX, int16_t iconX) {
  // Some legacy bars space actions only 30 px apart. A 30 px target is nearly
  // twice the old width while remaining non-overlapping on those tight bars.
  return touchX >= iconX - 5 &&
         touchX < iconX + TOOLBAR_ICON_VISUAL_SIZE + 5;
}

bool toolbarIconHitY(int16_t touchY, int16_t iconY) {
  // Accept the complete toolbar strip plus a small lower margin. This matters
  // near the screen bezel where the calibrated touch point often lands a few
  // pixels above/below the visible 20 px glyph.
  return touchY >= iconY - 8 &&
         touchY < iconY + TOOLBAR_ICON_VISUAL_SIZE + 10;
}

bool toolbarIconHit(int16_t touchX, int16_t touchY,
                    int16_t iconX, int16_t iconY) {
  return toolbarIconHitX(touchX, iconX) && toolbarIconHitY(touchY, iconY);
}


bool notificationVisible = false;
static bool notificationHasSave = false;
static bool notificationIsConfirm = false;
static int notifX, notifY, notifWidth, notifHeight;
static int closeButtonX, closeButtonY, closeButtonSize = 16;
static int okButtonX, okButtonY, okButtonWidth = 84, okButtonHeight = 24;
static int saveButtonX, saveButtonY, saveButtonWidth = 84, saveButtonHeight = 24;

static char s_notifTitleCache[64];
static char s_notifMsgCache[400];
static bool s_notifShowSaveCache = false;
static bool s_notifConfirmCache = false;

/** Wrapped line count for modal text (font 1, size 1 — must match draw path). */
static int countWrappedNotifLines(const String& msgIn, int innerPixelW) {
  tft.setTextFont(1);
  tft.setTextSize(1);
  String msg = msgIn;
  msg.trim();
  int lines = 0;
  while (msg.length() > 0 && lines < 48) {
    int lineEnd = msg.length();
    while (lineEnd > 0 && tft.textWidth(msg.substring(0, lineEnd)) > innerPixelW) {
      lineEnd--;
    }
    if (lineEnd <= 0) {
      ++lines;
      break;
    }
    if (lineEnd < msg.length()) {
      const int lastSpace = msg.substring(0, lineEnd).lastIndexOf(' ');
      if (lastSpace > 0) {
        lineEnd = lastSpace;
      }
    }
    ++lines;
    msg = msg.substring(lineEnd);
    msg.trim();
  }
  return lines;
}

static size_t decodeObfTo(char* out, size_t outSize, const uint8_t* in, size_t inLen, uint8_t key) {
  if (!out || outSize == 0) return 0;
  size_t n = inLen;
  if (n > outSize - 1) n = outSize - 1;
  for (size_t i = 0; i < n; ++i) out[i] = (char)(in[i] ^ key);
  out[n] = '\0';
  return n;
}

void tftPrintObf(const uint8_t* data, size_t len, uint8_t key) {
  char buf[96];
  decodeObfTo(buf, sizeof(buf), data, len, key);
  tft.print(buf);
}

void tftPrintlnObf(const uint8_t* data, size_t len, uint8_t key) {
  char buf[96];
  decodeObfTo(buf, sizeof(buf), data, len, key);
  tft.println(buf);
}

void serialPrintObf(const uint8_t* data, size_t len, bool newline, uint8_t key) {
  char buf[128];
  decodeObfTo(buf, sizeof(buf), data, len, key);
  if (newline) Serial.println(buf);
  else Serial.print(buf);
}

static inline bool inRect(int x, int y, int rx, int ry, int rw, int rh) {
  return x >= rx && x < (rx + rw) && y >= ry && y < (ry + rh);
}

static void drawNotificationInternal(const char* title, const char* message, bool showSave,
                                     bool confirmMode = false) {
    snprintf(s_notifTitleCache, sizeof(s_notifTitleCache), "%s", title ? title : "");
    snprintf(s_notifMsgCache, sizeof(s_notifMsgCache), "%s", message ? message : "");
    s_notifShowSaveCache = showSave;
    s_notifConfirmCache = confirmMode;
    notificationHasSave = showSave || confirmMode;
    notificationIsConfirm = confirmMode;

    const int scrW = tft.width();
    const int scrH = tft.height();
    notifWidth = (scrW > 232) ? 224 : (scrW - 16);
    if (notifWidth < 160) {
        notifWidth = 160;
    }

    const int messageBoxWidth = notifWidth - 10;
    const int innerTextW = messageBoxWidth - 6;
    const int lineH = 12;
    const int footH = (showSave || confirmMode) ? 40 : 34;
    const int topBand = 25;

    tft.setTextFont(1);
    tft.setTextSize(1);
    String msgProbe = message ? String(message) : String("");
    msgProbe.trim();
    int lineCount = countWrappedNotifLines(msgProbe, innerTextW);
    if (lineCount < 2) {
        lineCount = 2;
    }
    const int maxLinesByScreen = (scrH - topBand - footH - 14) / lineH;
    int useLines = lineCount;
    if (useLines > maxLinesByScreen) {
        useLines = maxLinesByScreen > 2 ? maxLinesByScreen : 2;
    }

    const int messageBoxHeight = 8 + useLines * lineH;
    notifHeight = topBand + messageBoxHeight + footH;
    if (notifHeight > scrH - 8) {
        notifHeight = scrH - 8;
        const int availBody = notifHeight - topBand - footH;
        useLines = (availBody - 8) / lineH;
        if (useLines < 2) {
            useLines = 2;
        }
    }
    notifX = (scrW - notifWidth) / 2;
    notifY = (scrH - notifHeight) / 2;
    if (notifY < 4) {
        notifY = 4;
    }

    // NÁVRH 01 modal chrome (ESP32-DIV-Design-01.pdf 014, 065-070):
    // Elevated rounded slate card, 3px semantic left title stripe, vector '×'
    // close button, recessed message well, and rounded pill action buttons.
    uint16_t stripeCol = UI_ACCENT;
    if (confirmMode) {
      stripeCol = D01_AMBER;
    } else if (title) {
      String tLow(title);
      tLow.toLowerCase();
      if (tLow.indexOf("fail") >= 0 || tLow.indexOf("err") >= 0 ||
          tLow.indexOf("invalid") >= 0 || tLow.indexOf("delete") >= 0 ||
          tLow.indexOf("chyba") >= 0) {
        stripeCol = D01_CORAL;
      } else if (tLow.indexOf("warn") >= 0 || tLow.indexOf("nrf") >= 0 ||
                 tLow.indexOf("cc1101") >= 0 || tLow.indexOf("missing") >= 0 ||
                 tLow.indexOf("not ") >= 0) {
        stripeCol = D01_AMBER;
      }
    }

    tft.fillRoundRect(notifX + 2, notifY + 2, notifWidth, notifHeight, 8, UI_SHADOW);
    tft.fillRoundRect(notifX, notifY, notifWidth, notifHeight, 8, UI_FG);
    tft.drawRoundRect(notifX, notifY, notifWidth, notifHeight, 8, UI_LINE);
    tft.fillRoundRect(notifX + 7, notifY + 6, 3, 13, 1, stripeCol);

    tft.setTextColor(stripeCol, UI_FG);
    tft.setTextSize(1);
    tft.setCursor(notifX + 15, notifY + 8);
    tft.print(title);

    closeButtonX = notifX + notifWidth - closeButtonSize - 6;
    closeButtonY = notifY + 5;
    tft.fillRoundRect(closeButtonX, closeButtonY, closeButtonSize, closeButtonSize, 4, UI_LABLE);
    tft.drawRoundRect(closeButtonX, closeButtonY, closeButtonSize, closeButtonSize, 4, UI_LINE);
    tft.drawLine(closeButtonX + 5, closeButtonY + 5, closeButtonX + 10, closeButtonY + 10, UI_DIM_TEXT);
    tft.drawLine(closeButtonX + 10, closeButtonY + 5, closeButtonX + 5, closeButtonY + 10, UI_DIM_TEXT);

    int messageBoxX = notifX + 6;
    int messageBoxY = notifY + 25;
    const int messageBoxDrawH = notifHeight - topBand - footH;
    tft.fillRoundRect(messageBoxX, messageBoxY, messageBoxWidth - 2, messageBoxDrawH, 5, UI_LABLE);
    tft.drawRoundRect(messageBoxX, messageBoxY, messageBoxWidth - 2, messageBoxDrawH, 5, UI_LINE);
    tft.setTextColor(UI_TEXT, UI_LABLE);

    {
      const int maxY = messageBoxY + messageBoxDrawH - lineH;
      String msg = message ? String(message) : String("");
      msg.trim();
      int cursorX = messageBoxX + 5;
      int cursorY = messageBoxY + 5;
      while (msg.length() > 0 && cursorY <= maxY) {
        int lineEnd = msg.length();
        while (lineEnd > 0 && tft.textWidth(msg.substring(0, lineEnd)) > innerTextW) {
          lineEnd--;
        }
        if (lineEnd <= 0) {
          break;
        }
        if (lineEnd < msg.length()) {
          int lastSpace = msg.substring(0, lineEnd).lastIndexOf(' ');
          if (lastSpace > 0) {
            lineEnd = lastSpace;
          }
        }
        tft.setCursor(cursorX, cursorY);
        tft.print(msg.substring(0, lineEnd));
        msg = msg.substring(lineEnd);
        msg.trim();
        cursorY += lineH;
      }

      if (msg.length() > 0) {
        tft.setCursor(cursorX, maxY);
        tft.print("...");
      }
    }

    int btnY = notifY + notifHeight - 27;
    if (confirmMode) {
      okButtonWidth = 94;
      saveButtonWidth = 106;
      okButtonHeight = saveButtonHeight = 22;
      okButtonX = notifX + 8;
      saveButtonX = notifX + notifWidth - 8 - saveButtonWidth;
      okButtonY = saveButtonY = btnY;

      tft.fillRoundRect(okButtonX, okButtonY, okButtonWidth, okButtonHeight, 6, UI_LABLE);
      tft.drawRoundRect(okButtonX, okButtonY, okButtonWidth, okButtonHeight, 6, UI_LINE);
      tft.setTextColor(UI_TEXT, UI_LABLE);
      tft.drawCentreString(tr("Cancel"), okButtonX + okButtonWidth / 2, okButtonY + 7, 1);

      tft.fillRoundRect(saveButtonX, saveButtonY, saveButtonWidth, saveButtonHeight, 6, stripeCol);
      tft.setTextColor(BG_Dark, stripeCol);
      tft.drawCentreString(tr("Continue"), saveButtonX + saveButtonWidth / 2, saveButtonY + 7, 1);
    } else if (showSave) {
      okButtonWidth = 86;
      saveButtonWidth = 86;
      okButtonHeight = saveButtonHeight = 22;
      okButtonX = notifX + 10;
      saveButtonX = notifX + notifWidth - 10 - saveButtonWidth;
      okButtonY = saveButtonY = btnY;

      tft.fillRoundRect(okButtonX, okButtonY, okButtonWidth, okButtonHeight, 6, UI_LABLE);
      tft.drawRoundRect(okButtonX, okButtonY, okButtonWidth, okButtonHeight, 6, UI_LINE);
      tft.setTextColor(UI_TEXT, UI_LABLE);
      tft.drawCentreString("OK", okButtonX + okButtonWidth / 2, okButtonY + 7, 1);

      tft.fillRoundRect(saveButtonX, saveButtonY, saveButtonWidth, saveButtonHeight, 6, UI_OK);
      tft.setTextColor(BG_Dark, UI_OK);
      tft.drawCentreString("SAVE", saveButtonX + saveButtonWidth / 2, saveButtonY + 7, 1);
    } else {
      okButtonWidth = 88;
      okButtonHeight = 22;
      okButtonX = notifX + (notifWidth - okButtonWidth) / 2;
      okButtonY = btnY;
      tft.fillRoundRect(okButtonX, okButtonY, okButtonWidth, okButtonHeight, 6, stripeCol);
      tft.setTextColor(BG_Dark, stripeCol);
      tft.drawCentreString("OK", okButtonX + okButtonWidth / 2, okButtonY + 7, 1);
    }

    notificationVisible = true;
}

void showNotificationActions(const char* title, const char* message, bool showSave) {
    drawNotificationInternal(title, message, showSave, false);
}

void showNotification(const char* title, const char* message) {
    drawNotificationInternal(title, message, false, false);
}

void showNotificationConfirm(const char* title, const char* message) {
    drawNotificationInternal(title, message, false, true);
}

void hideNotification() {
    applyThemeToPalette(settings().theme);
    tft.fillRect(notifX, notifY, notifWidth, notifHeight, UI_BG);
    notificationVisible = false;
    notificationIsConfirm = false;
}

bool isNotificationVisible() { return notificationVisible; }

void notificationRedrawIfVisible() {
    if (!notificationVisible) {
        return;
    }
    drawNotificationInternal(s_notifTitleCache, s_notifMsgCache, s_notifShowSaveCache,
                             s_notifConfirmCache);
}

NotificationAction notificationHandleTouch(int x, int y) {
  if (!notificationVisible) return NotificationAction::None;

  if (inRect(x, y, closeButtonX, closeButtonY, closeButtonSize, closeButtonSize)) {
    hideNotification();
    return NotificationAction::Close;
  }
  if (inRect(x, y, okButtonX, okButtonY, okButtonWidth, okButtonHeight)) {
    const bool wasConfirm = notificationIsConfirm;
    hideNotification();
    return wasConfirm ? NotificationAction::Close : NotificationAction::Ok;
  }
  if (notificationHasSave && inRect(x, y, saveButtonX, saveButtonY, saveButtonWidth, saveButtonHeight)) {
    const bool wasConfirm = notificationIsConfirm;
    hideNotification();
    return wasConfirm ? NotificationAction::Ok : NotificationAction::Save;
  }
  return NotificationAction::None;
}

void printWrappedText(int x, int y, int maxWidth, const char* text) {
    String message = text;
    int cursorX = x, cursorY = y;

    while (message.length() > 0) {
        int lineEnd = message.length();

        while (tft.textWidth(message.substring(0, lineEnd)) > maxWidth) {
            lineEnd--;
        }

        if (lineEnd < message.length()) {
            int lastSpace = message.substring(0, lineEnd).lastIndexOf(' ');
            if (lastSpace > 0) lineEnd = lastSpace;
        }

        tft.setCursor(cursorX, cursorY);
        tft.print(message.substring(0, lineEnd));

        message = message.substring(lineEnd);
        message.trim();

        cursorY += 15;
    }
}

void drawGhostFleetWallpaper() {
  // NÁVRH 01 ("Midnight Mint & Slate") subtle sinusoidal wave contour backdrop.
  tft.fillScreen(UI_BG);
  const uint16_t motif = UI_MOTIF;
  const int16_t w = tft.width();
  static const int8_t kWaveLut[16] = {0, 3, 5, 7, 8, 7, 5, 3, 0, -3, -5, -7, -8, -7, -5, -3};
  for (int16_t band = 0; band < 6; ++band) {
    const int16_t baseY = 44 + band * 46;
    int16_t prevX = 0;
    int16_t prevY = baseY + kWaveLut[(band * 3) & 15];
    for (int16_t x = 16; x <= w; x += 16) {
      const int16_t ny = baseY + kWaveLut[((x >> 4) + band * 3) & 15];
      tft.drawLine(prevX, prevY, x, ny, motif);
      prevX = x;
      prevY = ny;
    }
  }
}

void drawArmoredMenuPanel(int16_t x, int16_t y, int16_t w, int16_t h,
                          bool focused, bool pressed) {
  // NÁVRH 01 card tile (ESP32-DIV-Design-01.pdf 001, 004):
  // Rounded slate tile (r=9), subtle 3x2 dot matrix in top-right corner,
  // teal-mint tint + 2px accent border + centered 22x2 bottom pill on focus.
  const int16_t shift = pressed ? 1 : 0;
  const int16_t px = x + shift;
  const int16_t py = y + shift;
  const int16_t radius = (h >= 40) ? 9 : 6;
  const uint16_t fill = focused ? UI_FOCUS_BG : UI_FG;
  const uint16_t edge = focused ? UI_ACCENT : UI_LINE;

  if (!pressed && h >= 40) {
    tft.fillRoundRect(x + 1, y + 2, w, h, radius, UI_SHADOW);
  }
  tft.fillRoundRect(px, py, w, h, radius, fill);
  tft.drawRoundRect(px, py, w, h, radius, edge);
  if (focused) {
    tft.drawRoundRect(px + 1, py + 1, w - 2, h - 2, radius - 1, UI_ACCENT);
    if (w >= 48) {
      const int16_t pillW = 22;
      tft.fillRect(px + (w - pillW) / 2, py + h - 5, pillW, 2, UI_ACCENT);
    }
  }

  if (h >= 40 && w >= 70) {
    const uint16_t dotCol = focused ? UI_ACCENT : UI_LINE;
    for (int8_t r = 0; r < 2; ++r) {
      for (int8_t c = 0; c < 3; ++c) {
        tft.fillRect(px + w - 17 + c * 4, py + 7 + r * 4, 2, 2, dotCol);
      }
    }
  }
}

static void mkIconLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                       uint16_t color) {
  tft.drawLine(x0, y0, x1, y1, color);
  if (abs(x1 - x0) >= abs(y1 - y0)) {
    tft.drawLine(x0, y0 + 1, x1, y1 + 1, color);
  } else {
    tft.drawLine(x0 + 1, y0, x1 + 1, y1, color);
  }
}

void drawMkMainMenuIcon(MkMainMenuIcon icon, int16_t cx, int16_t y,
                        uint16_t color) {
  switch (icon) {
    case MkMainMenuIcon::Wifi:
      // NÁVRH 01 WiFi: three smooth upward arcs + solid bottom dot.
      mkIconLine(cx - 11, y + 8, cx - 5, y + 4, color);
      mkIconLine(cx - 5, y + 4, cx + 5, y + 4, color);
      mkIconLine(cx + 5, y + 4, cx + 11, y + 8, color);

      mkIconLine(cx - 8, y + 13, cx - 3, y + 10, color);
      mkIconLine(cx - 3, y + 10, cx + 3, y + 10, color);
      mkIconLine(cx + 3, y + 10, cx + 8, y + 13, color);

      mkIconLine(cx - 4, y + 17, cx, y + 15, color);
      mkIconLine(cx, y + 15, cx + 4, y + 17, color);
      tft.fillCircle(cx, y + 21, 2, color);
      break;

    case MkMainMenuIcon::Bluetooth:
      // NÁVRH 01 Bluetooth rune (sky blue).
      mkIconLine(cx, y + 2, cx, y + 22, color);
      mkIconLine(cx, y + 2, cx + 7, y + 7, color);
      mkIconLine(cx + 7, y + 7, cx - 6, y + 17, color);
      mkIconLine(cx - 6, y + 7, cx + 7, y + 17, color);
      mkIconLine(cx + 7, y + 17, cx, y + 22, color);
      break;

    case MkMainMenuIcon::Radio24:
      // NÁVRH 01 2.4 GHz: crisp ECG / RF pulse waveform (──╱╲╱──).
      mkIconLine(cx - 12, y + 13, cx - 7, y + 13, color);
      mkIconLine(cx - 7, y + 13, cx - 3, y + 4, color);
      mkIconLine(cx - 3, y + 4, cx + 2, y + 20, color);
      mkIconLine(cx + 2, y + 20, cx + 6, y + 9, color);
      mkIconLine(cx + 6, y + 9, cx + 8, y + 13, color);
      mkIconLine(cx + 8, y + 13, cx + 12, y + 13, color);
      break;

    case MkMainMenuIcon::SubGhz:
      // NÁVRH 01 SubGHz: central vertical mast + bilateral ((•)) wave arcs.
      tft.fillCircle(cx, y + 9, 2, color);
      tft.fillRect(cx - 1, y + 11, 2, 11, color);
      tft.drawFastHLine(cx - 4, y + 22, 8, color);
      mkIconLine(cx - 5, y + 6, cx - 7, y + 9, color);
      mkIconLine(cx - 7, y + 9, cx - 5, y + 13, color);
      mkIconLine(cx + 5, y + 6, cx + 7, y + 9, color);
      mkIconLine(cx + 7, y + 9, cx + 5, y + 13, color);
      mkIconLine(cx - 9, y + 3, cx - 12, y + 9, color);
      mkIconLine(cx - 12, y + 9, cx - 9, y + 16, color);
      mkIconLine(cx + 9, y + 3, cx + 12, y + 9, color);
      mkIconLine(cx + 12, y + 9, cx + 9, y + 16, color);
      break;

    case MkMainMenuIcon::More:
      // NÁVRH 01 Další: 2x2 Bento grid of 3 rounded squares + '+' in 4th cell.
      tft.drawRoundRect(cx - 9, y + 3, 8, 8, 2, color);
      tft.drawRoundRect(cx + 1, y + 3, 8, 8, 2, color);
      tft.drawRoundRect(cx - 9, y + 13, 8, 8, 2, color);
      tft.fillRect(cx + 4, y + 14, 2, 7, color);
      tft.fillRect(cx + 2, y + 16, 6, 2, color);
      break;

    case MkMainMenuIcon::Tools:
      // NÁVRH 01 Nástroje: crossed wrench & screwdriver.
      mkIconLine(cx - 8, y + 19, cx + 5, y + 6, color);
      tft.drawCircle(cx + 7, y + 5, 3, color);
      tft.fillCircle(cx - 8, y + 19, 2, color);
      mkIconLine(cx - 8, y + 5, cx + 8, y + 20, color);
      mkIconLine(cx - 10, y + 7, cx - 6, y + 3, color);
      tft.fillRoundRect(cx + 5, y + 17, 5, 5, 1, color);
      break;

    case MkMainMenuIcon::Settings:
      // NÁVRH 01 Nastavení: 3 horizontal sliders with ring knobs.
      tft.drawFastHLine(cx - 10, y + 5, 20, color);
      tft.drawFastHLine(cx - 10, y + 12, 20, color);
      tft.drawFastHLine(cx - 10, y + 19, 20, color);
      tft.fillCircle(cx - 4, y + 5, 3, color);
      tft.fillCircle(cx + 4, y + 12, 3, color);
      tft.fillCircle(cx - 2, y + 19, 3, color);
      break;

    case MkMainMenuIcon::About:
      // NÁVRH 01 O zařízení: crisp circle with centered 'i'.
      tft.drawCircle(cx, y + 12, 10, color);
      tft.drawCircle(cx, y + 12, 9, color);
      tft.fillCircle(cx, y + 7, 2, color);
      tft.fillRoundRect(cx - 1, y + 11, 3, 7, 1, color);
      break;
  }
}

namespace FeatureUI {

#ifndef FEATURE_TEXT
#define FEATURE_TEXT ORANGE
#endif

static inline uint16_t btnFill(ButtonStyle style, bool pressed, bool disabled) {
  if (disabled) return UI_LABLE;
  if (pressed)  return UI_FOCUS_BG;
  switch (style) {
    case ButtonStyle::Primary:   return UI_ACCENT;
    case ButtonStyle::Secondary: return UI_FG;
    case ButtonStyle::Danger:    return D01_CORAL;
  }
  return UI_FG;
}

static inline uint16_t btnBorder(ButtonStyle style, bool disabled) {
  if (disabled) return UI_LINE;
  switch (style) {
    case ButtonStyle::Primary:   return UI_ACCENT;
    case ButtonStyle::Secondary: return UI_LINE;
    case ButtonStyle::Danger:    return D01_CORAL;
  }
  return UI_LINE;
}

static inline uint16_t btnText(ButtonStyle style, bool disabled) {
  if (disabled) return UI_DIM_TEXT;

  switch (style) {
    case ButtonStyle::Secondary: return UI_TEXT;
    case ButtonStyle::Primary:   return UI_ON_ACCENT;
    case ButtonStyle::Danger:    return BG_Dark;
  }
  return UI_TEXT;
}

void drawFooterBg() {

  tft.fillRect(0, tft.height() - FOOTER_H, tft.width(), FOOTER_H, FEATURE_BG);
}

void drawButtonRect(int x, int y, int w, int h,
                    const char* label,
                    ButtonStyle style,
                    bool pressed,
                    bool disabled,
                    uint8_t font) {
  if (!label) label = "";
  int r = h / 2;
  if (r > 7) r = 7;
  if (r < 0) r = 0;
  uint16_t fill = btnFill(style, pressed, disabled);
  uint16_t edge = pressed ? UI_ACCENT : btnBorder(style, disabled);
  uint16_t txt  = pressed ? UI_ACCENT : btnText(style, disabled);

  tft.fillRoundRect(x, y, w, h, r, fill);
  tft.drawRoundRect(x, y, w, h, r, edge);

  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(txt, fill);

  tft.drawString(label, x + w/2, y + h/2, font);

  tft.setTextDatum(TL_DATUM);
  tft.setTextFont(1);
  tft.setTextSize(1);
  tft.setTextColor(UI_TEXT, FEATURE_BG);
}

void layoutFooter3(Button (&btns)[3],
                   const char* l0, ButtonStyle s0,
                   const char* l1, ButtonStyle s1,
                   const char* l2, ButtonStyle s2,
                   bool d0, bool d1, bool d2) {
  int availW = tft.width() - 2*PAD_X;
  int w = (availW - 2*GAP_X) / 3;
  int y = tft.height() - FOOTER_H + (FOOTER_H - BTN_H)/2;
  int x0 = PAD_X;
  int x1 = x0 + w + GAP_X;
  int x2 = x1 + w + GAP_X;
  btns[0] = {(int16_t)x0,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l0,s0,d0};
  btns[1] = {(int16_t)x1,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l1,s1,d1};
  btns[2] = {(int16_t)x2,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l2,s2,d2};
}

void layoutFooter2(Button (&btns)[2],
                   const char* l0, ButtonStyle s0,
                   const char* l1, ButtonStyle s1,
                   bool d0, bool d1) {
  int availW = tft.width() - 2*PAD_X;
  int w = (availW - GAP_X) / 2;
  int y = tft.height() - FOOTER_H + (FOOTER_H - BTN_H)/2;
  int x0 = PAD_X;
  int x1 = x0 + w + GAP_X;
  btns[0] = {(int16_t)x0,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l0,s0,d0};
  btns[1] = {(int16_t)x1,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l1,s1,d1};
}

void layoutFooter4(Button (&btns)[4],
                   const char* l0, ButtonStyle s0,
                   const char* l1, ButtonStyle s1,
                   const char* l2, ButtonStyle s2,
                   const char* l3, ButtonStyle s3,
                   bool d0, bool d1, bool d2, bool d3) {
  int availW = tft.width() - 2*PAD_X;
  int w = (availW - 3*GAP_X) / 4;
  int y = tft.height() - FOOTER_H + (FOOTER_H - BTN_H)/2;
  int x0 = PAD_X;
  int x1 = x0 + w + GAP_X;
  int x2 = x1 + w + GAP_X;
  int x3 = x2 + w + GAP_X;
  btns[0] = {(int16_t)x0,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l0,s0,d0};
  btns[1] = {(int16_t)x1,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l1,s1,d1};
  btns[2] = {(int16_t)x2,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l2,s2,d2};
  btns[3] = {(int16_t)x3,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l3,s3,d3};
}

void layoutFooter1(Button& btn, const char* label, ButtonStyle style, bool disabled) {
  int x = PAD_X;
  int w = tft.width() - 2*PAD_X;
  int y = tft.height() - FOOTER_H + (FOOTER_H - BTN_H)/2;
  btn = {(int16_t)x,(int16_t)y,(int16_t)w,(int16_t)BTN_H,label,style,disabled};
}

void layoutFooter5(Button (&btns)[5],
                   const char* l0, ButtonStyle s0,
                   const char* l1, ButtonStyle s1,
                   const char* l2, ButtonStyle s2,
                   const char* l3, ButtonStyle s3,
                   const char* l4, ButtonStyle s4,
                   bool d0, bool d1, bool d2, bool d3, bool d4) {
  int availW = tft.width() - 2*PAD_X;
  int w = (availW - 4*GAP_X) / 5;
  int y = tft.height() - FOOTER_H + (FOOTER_H - BTN_H)/2;
  int x0 = PAD_X;
  int x1 = x0 + w + GAP_X;
  int x2 = x1 + w + GAP_X;
  int x3 = x2 + w + GAP_X;
  int x4 = x3 + w + GAP_X;
  btns[0] = {(int16_t)x0,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l0,s0,d0};
  btns[1] = {(int16_t)x1,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l1,s1,d1};
  btns[2] = {(int16_t)x2,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l2,s2,d2};
  btns[3] = {(int16_t)x3,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l3,s3,d3};
  btns[4] = {(int16_t)x4,(int16_t)y,(int16_t)w,(int16_t)BTN_H,l4,s4,d4};
}

int hit(const Button* btns, int n, int x, int y) {
  for (int i = 0; i < n; ++i) {
    const auto& b = btns[i];
    if (x >= b.x && x <= (b.x + b.w) && y >= b.y && y <= (b.y + b.h)) return i;
  }
  return -1;
}

}

unsigned long lastStatusBarUpdate = 0;
const int STATUS_BAR_UPDATE_INTERVAL = 2000;
float lastBatteryVoltage = 0.0;
bool sdCardPresent = false;
bool lastSdCardState = false;

static TaskHandle_t statusBarTaskHandle = nullptr;
static volatile bool statusBarDirty = true;
static constexpr uint32_t kStatusBarWardBlinkHalfMs = 900;

void requestStatusBarRedraw() {
  statusBarDirty = true;
}

const float R1 = 100000.0;
const float R2 = 100000.0;

/* Wire is shared by the PCF8574 buttons and the IP5306.  The status task runs
 * on core 0 while input is polled on core 1, so serialise complete I2C
 * transactions instead of relying on TwoWire's per-call locking. */
static SemaphoreHandle_t s_i2cMutex = nullptr;

static bool i2cTake(TickType_t waitTicks = pdMS_TO_TICKS(20)) {
  if (!s_i2cMutex) {
    s_i2cMutex = xSemaphoreCreateMutex();
  }
  return s_i2cMutex && xSemaphoreTake(s_i2cMutex, waitTicks) == pdTRUE;
}

static void i2cGive() {
  if (s_i2cMutex) xSemaphoreGive(s_i2cMutex);
}

static bool s_ip5306Present = false;
static int s_ip5306Percent = -1;
static bool s_ip5306Charging = false;
static uint8_t s_ip5306Failures = 0;
static uint32_t s_ip5306LastPollMs = 0;
static uint32_t s_ip5306LastProbeMs = 0;
static int s_ip5306LastLoggedPercent = -2;
static int s_ip5306LastLoggedCharging = -1;

static bool ip5306ReadRegLocked(uint8_t reg, uint8_t& value) {
  Wire.beginTransmission(IP5306_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)IP5306_ADDR, (uint8_t)1) != 1) return false;
  if (!Wire.available()) return false;
  value = Wire.read();
  return true;
}

bool ip5306Init() {
  if (!i2cTake(pdMS_TO_TICKS(50))) return false;
  Wire.beginTransmission(IP5306_ADDR);
  const bool ok = Wire.endTransmission() == 0;
  i2cGive();

  s_ip5306Present = ok;
  s_ip5306Failures = 0;
  s_ip5306LastProbeMs = millis();
  if (!ok) {
    s_ip5306Percent = -1;
    Serial.println(F("[power] IP5306 not found; battery gauge unavailable"));
  } else {
    Serial.println(F("[power] IP5306 detected at 0x75"));
  }
  return ok;
}

static void ip5306Refresh(bool force = false) {
  const uint32_t now = millis();
  if (!s_ip5306Present) {
    if ((uint32_t)(now - s_ip5306LastProbeMs) >= 10000u) ip5306Init();
    if (!s_ip5306Present) return;
  }
  if (!force && (uint32_t)(now - s_ip5306LastPollMs) < 1500u) return;
  s_ip5306LastPollMs = now;

  if (!i2cTake()) return;
  uint8_t level = 0;
  uint8_t chg = 0;
  const bool levelOk = ip5306ReadRegLocked(IP5306_REG_BATLEVEL, level);
  const bool chgOk = ip5306ReadRegLocked(IP5306_REG_CHGSTAT, chg);
  i2cGive();

  if (!levelOk) {
    if (++s_ip5306Failures >= 3) {
      s_ip5306Present = false;
      s_ip5306Percent = -1;
      s_ip5306LastProbeMs = now;
      Serial.println(F("[power] IP5306 read lost; will re-probe"));
    }
    return;
  }

  s_ip5306Failures = 0;
  switch (level & 0xF0) {
    case 0x00: s_ip5306Percent = 100; break;
    case 0x80: s_ip5306Percent = 75; break;
    case 0xC0: s_ip5306Percent = 50; break;
    case 0xE0: s_ip5306Percent = 25; break;
    default:   s_ip5306Percent = 0; break;
  }
  if (chgOk) s_ip5306Charging = (chg & 0x08) != 0;

  if (s_ip5306Percent != s_ip5306LastLoggedPercent ||
      (int)s_ip5306Charging != s_ip5306LastLoggedCharging) {
    Serial.printf("[power] %s level=%d%% raw_level=0x%02X raw_charge=0x%02X\n",
                  s_ip5306Charging ? "CHARGING" : "BATTERY",
                  s_ip5306Percent, level, chg);
    s_ip5306LastLoggedPercent = s_ip5306Percent;
    s_ip5306LastLoggedCharging = (int)s_ip5306Charging;
  }
}

int readBatteryPercent() {
  ip5306Refresh();
  return s_ip5306Percent;
}

bool ip5306IsCharging() {
  ip5306Refresh();
  return s_ip5306Present && s_ip5306Charging;
}

float readBatteryVoltage() {
  const int pct = readBatteryPercent();
  if (pct >= 0) {
    // The IP5306 only exposes four SOC bands, not a voltage ADC.  Return a
    // conservative representative voltage for legacy feature code; the status
    // bar uses the actual coarse percentage directly.
    if (pct >= 100) return 4.10f;
    if (pct >= 75) return 3.85f;
    if (pct >= 50) return 3.65f;
    if (pct >= 25) return 3.45f;
    return 3.20f;
  }

#if BATTERY_ADC_PIN >= 0
  static bool adcInitialized = false;

  if (!adcInitialized)
  {
    analogSetPinAttenuation(BATTERY_ADC_PIN, ADC_11db);
    adcInitialized = true;
  }

  const int sampleCount = 16;
  uint32_t sum = 0;

  for (int i = 0; i < sampleCount; i++)
  {
    sum += analogReadMilliVolts(BATTERY_ADC_PIN);
    delayMicroseconds(500);
  }

  float avgMv = sum / (float)sampleCount;

  return (avgMv / 1000.0f) * 2.0f;
#else
  return -1.0f;
#endif
}

float readInternalTemperature() {
  float temperature = temperatureRead();
  return temperature;
}

void updateSdCardStatus() {

#ifdef SD_CD
  const bool cardDetected = !digitalRead(SD_CD);
#else
  const bool cardDetected = true;
#endif

  // SD_CD is a mechanical contact and shares a noisy enclosure with the RF
  // power stages. Accept the first boot sample immediately, then require a
  // changed state to remain stable before treating it as removal/insertion.
  static bool initialized = false;
  static bool candidateState = false;
  static uint32_t candidateSinceMs = 0;
  const uint32_t now = millis();
  if (!initialized) {
    initialized = true;
    candidateState = cardDetected;
    candidateSinceMs = now;
    sdCardPresent = cardDetected;
    lastSdCardState = cardDetected;
    Serial.println(sdCardPresent ? "SD Card detected" : "SD Card removed");
    requestStatusBarRedraw();
    return;
  }

  if (cardDetected != candidateState) {
    candidateState = cardDetected;
    candidateSinceMs = now;
    return;
  }

  // Insertion can be accepted quickly. Removal must survive several status
  // task samples: a 120 ms low/high glitch from the nearby RF stages used to
  // call SD.end() and make a healthy card appear randomly unmounted.
  const uint32_t stableMs = candidateState ? 250u : 1600u;
  if (candidateState != lastSdCardState &&
      (uint32_t)(now - candidateSinceMs) >= stableMs) {
    sdCardPresent = candidateState;
    lastSdCardState = candidateState;

    Serial.println(sdCardPresent ? "SD Card detected" : "SD Card removed");
    requestStatusBarRedraw();
  }
}

static bool statusBarBatteryMeaningfulChange(int newPct, int oldPct, bool force) {
  if (force) {
    return true;
  }
  if (newPct < 0 || oldPct < 0) return newPct != oldPct;
  if (newPct <= 25 || oldPct <= 25) {
    return newPct != oldPct;
  }
  const int d = newPct - oldPct;
  return (d >= 3 || d <= -3);
}

static int statusBarTempBand(float t) {
  if (fabs(static_cast<double>(t) - 53.33) < 0.51) {
    return 1;
  }
  if (t > 55.f) {
    return 2;
  }
  return 0;
}

static void drawMkStatusChrome(bool bottomSeparator) {
  // NÁVRH 01 flat 20px status strip (ESP32-DIV-Design-01.pdf 021-023):
  // Recessed slate fill, single 1px bottom hairline, zero divider boxes.
  constexpr int16_t h = 20;
  tft.fillRect(0, 0, tft.width(), h - 1, UI_LABLE);
  tft.drawFastHLine(0, h - 1, tft.width(),
                    bottomSeparator ? UI_ACCENT : UI_LINE);
}

static void drawMkStatusBattery(int16_t x, int16_t y, int pct, bool charging) {
  const uint16_t levelColor = (charging || pct > 65)
      ? UI_OK
      : ((pct > 20) ? D01_AMBER : D01_CORAL);
  tft.drawRoundRect(x, y, 23, 11, 2, UI_DIM_TEXT);
  tft.fillRect(x + 23, y + 3, 2, 5, UI_DIM_TEXT);
  if (pct < 0) return;
  const int segments = constrain((pct + 19) / 20, 0, 5);
  for (int i = 0; i < 5; ++i) {
    const int16_t sx = x + 2 + i * 4;
    tft.fillRect(sx, y + 2, 3, 7, (i < segments) ? levelColor : UI_LINE);
  }
}

static void drawMkStatusBluetooth(int16_t x, int16_t y, uint16_t color) {
  tft.drawFastVLine(x + 5, y + 2, 12, color);
  tft.drawLine(x + 5, y + 2, x + 9, y + 5, color);
  tft.drawLine(x + 9, y + 5, x + 2, y + 11, color);
  tft.drawLine(x + 2, y + 4, x + 9, y + 10, color);
  tft.drawLine(x + 9, y + 10, x + 5, y + 13, color);
}

static void drawMkStatusSignal(int16_t x, int16_t y, int strength,
                               uint16_t color) {
  // NÁVRH 01 uses 3 clean ascending rounded signal bars.
  for (int i = 0; i < 3; ++i) {
    const int16_t bh = 4 + i * 4;
    const int16_t bx = x + i * 5;
    const bool lit = (strength > i * 33);
    tft.fillRoundRect(bx, y + 14 - bh, 3, bh, 1, lit ? color : UI_LINE);
  }
}

static void drawMkStatusThermometer(int16_t x, int16_t y, uint16_t color) {
  tft.drawRoundRect(x + 4, y + 1, 5, 9, 2, color);
  tft.fillRect(x + 6, y + 4, 1, 7, color);
  tft.fillCircle(x + 6, y + 12, 3, color);
  tft.drawFastHLine(x + 9, y + 4, 2, color);
  tft.drawFastHLine(x + 9, y + 7, 2, color);
}

static void drawMkStatusSd(int16_t x, int16_t y, bool present) {
  const uint16_t color = present ? UI_OK : D01_CORAL;
  tft.drawLine(x + 5, y + 2, x + 12, y + 2, color);
  tft.drawLine(x + 2, y + 5, x + 5, y + 2, color);
  tft.drawFastVLine(x + 2, y + 5, 10, color);
  tft.drawFastVLine(x + 12, y + 2, 13, color);
  tft.drawFastHLine(x + 2, y + 14, 11, color);
  if (present) {
    for (int i = 0; i < 3; ++i) {
      tft.drawFastVLine(x + 6 + i * 2, y + 4, 3, color);
    }
  } else {
    mkIconLine(x + 1, y + 2, x + 13, y + 14, D01_CORAL);
  }
}

void drawStatusBar(float batteryVoltage, bool forceUpdate, bool bottomSeparator) {
  static int lastBatteryPercentage = -2;
  static int lastBatteryCharging   = -1;
  static int lastWifiHalf          = -100000;
  static int lastBleHalf           = -100000;
  static int lastTempBand          = -100;
  static int lastSdSnap            = -1;
  static bool lastWardGpsIcon      = false;
  static uint32_t lastWardBlinkPhase = 0;

  int batteryPercentage = readBatteryPercent();
  if (batteryPercentage < 0 && batteryVoltage >= 0.0f) {
    batteryPercentage = ::map(batteryVoltage * 100, 300, 420, 0, 100);
    batteryPercentage = constrain(batteryPercentage, 0, 100);
  }
  const bool batteryAvailable = batteryPercentage >= 0;
  const bool batteryCharging = ip5306IsCharging();

  int wifiDevices = 0;
  int bleDevices  = 0;

  wifiDevices = WifiScan::getLastCount();
  bleDevices  = BleScan::getLastCount();

  const int wifiHalf = wifiDevices / 2;
  const int bleHalf  = bleDevices / 2;

  const bool wardGpsIcon = GpsWardriver::statusBarGpsIconActive();
  const uint32_t wardBlinkPhase =
      wardGpsIcon ? (millis() / kStatusBarWardBlinkHalfMs) : 0u;
  const bool wardSatVisible =
      wardGpsIcon && ((wardBlinkPhase & 1u) == 0u);

  const float internalTemp = readInternalTemperature();
  const int tempBand         = statusBarTempBand(internalTemp);
  const int sdSnap           = sdCardPresent ? 1 : 0;

  const bool battCh =
      statusBarBatteryMeaningfulChange(batteryPercentage, lastBatteryPercentage, forceUpdate) ||
      lastBatteryCharging != (int)batteryCharging;
  const bool wardBlinkOnly =
      !forceUpdate && wardGpsIcon && lastWardGpsIcon &&
      (wardBlinkPhase != lastWardBlinkPhase) && !battCh && wifiHalf == lastWifiHalf &&
      bleHalf == lastBleHalf && tempBand == lastTempBand && sdSnap == lastSdSnap;

  if (wardBlinkOnly) {
    constexpr int kBarH   = 20;
    constexpr int kIconY  = 2;
    constexpr int kIconW  = 16;
    constexpr int wardGpsX = 108;
    tft.fillRect(wardGpsX, kIconY, kIconW, kIconW, UI_LABLE);
    if (wardSatVisible) {
      tft.drawBitmap(wardGpsX, kIconY, bitmap_icon_satellite, kIconW, kIconW, TFT_ORANGE);
    }
    if (bottomSeparator) {
      tft.drawFastHLine(0, kBarH - 1, tft.width(), UI_ACCENT);
    }
    lastWardBlinkPhase = wardBlinkPhase;
    return;
  }

  if (battCh || wifiHalf != lastWifiHalf || bleHalf != lastBleHalf || tempBand != lastTempBand ||
      sdSnap != lastSdSnap || wardGpsIcon != lastWardGpsIcon ||
      (wardGpsIcon && wardBlinkPhase != lastWardBlinkPhase) || forceUpdate) {
    constexpr int barHeight = 20;
    constexpr int x = 6;
    constexpr int y = 4;

    drawMkStatusChrome(bottomSeparator);
    drawMkStatusBattery(x, y, batteryAvailable ? batteryPercentage : -1,
                        batteryCharging);

    tft.setCursor(x + 29, y + 2);
    tft.setTextColor(batteryAvailable ? UI_TEXT : UI_DIM_TEXT, UI_LABLE);
    tft.setTextFont(1);
    tft.setTextSize(1);
    if (batteryAvailable) {
      tft.print(String(batteryPercentage) + " % ");
      const uint16_t stateCol = batteryCharging
          ? UI_OK
          : ((batteryPercentage <= 20) ? D01_CORAL : D01_AMBER);
      tft.setTextColor(stateCol, UI_LABLE);
      tft.print(batteryCharging ? "CHG" : "BAT");
    }
    else tft.print("--");

    constexpr int wardGpsX = 122;
    constexpr int bleDrawX = 148;
    constexpr int wifiX = 173;
    constexpr int tempX = 197;
    constexpr int sdX = 219;
    constexpr int iconY = 2;

    if (wardSatVisible) {
      tft.drawBitmap(wardGpsX, iconY, bitmap_icon_satellite, 16, 16, D01_AMBER);
    }

    uint16_t wifiColor = (wifiDevices > 0) ? UI_OK : UI_TEXT;
    uint16_t bleColor  = (bleDevices  > 0) ? D01_BLUE : D01_BLUE;

    int wifiStrength = 67;
    if (wifiDevices > 0) {
      wifiStrength = constrain(::map(wifiDevices, 0, 12, 34, 100), 34, 100);
    }

    drawMkStatusBluetooth(bleDrawX, iconY, bleColor);
    drawMkStatusSignal(wifiX, iconY, wifiStrength, wifiColor);
    tft.setTextColor(bleColor, UI_LABLE);

    if (internalTemp == 53.33f) {
      drawMkStatusThermometer(tempX, iconY, D01_AMBER);
    } else if (internalTemp > 55) {
      drawMkStatusThermometer(tempX, iconY, D01_CORAL);
    } else {
      drawMkStatusThermometer(tempX, iconY, UI_TEXT);
    }

    drawMkStatusSd(sdX, iconY, sdCardPresent);

    lastBatteryPercentage = batteryPercentage;
    lastBatteryCharging   = (int)batteryCharging;
    lastWifiHalf          = wifiHalf;
    lastBleHalf           = bleHalf;
    lastTempBand          = tempBand;
    lastSdSnap            = sdSnap;
    lastWardGpsIcon       = wardGpsIcon;
    lastWardBlinkPhase    = wardGpsIcon ? wardBlinkPhase : 0u;
  }
}

static void statusBarTask(void* ) {
  static int prevBattPct    = -2;
  static int prevWifiHalf   = -100000;
  static int prevBleHalf    = -100000;
  static int prevTempBand   = -100;
  static int prevSdSnap     = -1;
  static bool prevWardIcon  = false;
  static uint32_t prevWardPhase = 0;
  static bool prevCharging = false;

  for (;;) {
    updateSdCardStatus();
    const float v = readBatteryVoltage();
    currentBatteryVoltage = v;

    int pct = readBatteryPercent();
    if (pct < 0 && v >= 0.0f) {
      pct = constrain(::map((int)(v * 100.f), 300, 420, 0, 100), 0, 100);
    }
    const bool charging = ip5306IsCharging();
    const int wifi  = WifiScan::getLastCount();
    const int ble   = BleScan::getLastCount();
    const int wifiH = wifi / 2;
    const int bleH  = ble / 2;
    const int tBand = statusBarTempBand(readInternalTemperature());
    const int sdSn  = sdCardPresent ? 1 : 0;
    const bool ward = GpsWardriver::statusBarGpsIconActive();
    const uint32_t wPh = ward ? (millis() / kStatusBarWardBlinkHalfMs) : 0u;

    bool need = false;
    if (statusBarBatteryMeaningfulChange(pct, prevBattPct, false)) {
      need = true;
    }
    if (charging != prevCharging) {
      need = true;
    }
    if (wifiH != prevWifiHalf || bleH != prevBleHalf) {
      need = true;
    }
    if (tBand != prevTempBand || sdSn != prevSdSnap) {
      need = true;
    }
    if (ward != prevWardIcon) {
      need = true;
    }
    if (ward && wPh != prevWardPhase) {
      need = true;
    }

    if (need) {
      statusBarDirty = true;
      prevBattPct     = pct;
      prevWifiHalf    = wifiH;
      prevBleHalf     = bleH;
      prevTempBand    = tBand;
      prevSdSnap      = sdSn;
      prevWardIcon    = ward;
      prevWardPhase   = ward ? wPh : 0u;
      prevCharging    = charging;
    }

    vTaskDelay(pdMS_TO_TICKS(400));
  }
}

void startStatusBarTask() {
  if (statusBarTaskHandle != nullptr) return;
  xTaskCreatePinnedToCore(
    statusBarTask,
    "statusBar",
    // temperatureRead() can enter ESP-IDF's logging/vprintf path. That path
    // exceeded the former 2 KiB stack and tripped the statusBar canary while
    // navigating otherwise unrelated menus such as More.
    4096,
    nullptr,
    1,
    &statusBarTaskHandle,
    0
  );
}

namespace {
bool s_autoScanResumedAtMainMenu = false;
bool s_preserveSdAcrossNextUiHandoff = false;
}

void preserveMountedSdAcrossNextUiHandoff() {
  s_preserveSdAcrossNextUiHandoff = true;
  WifiScan::pauseBackgroundScanner();
  BleScan::pauseBackgroundScanner();
  Serial.println(F("[sd] preserving mounted volume across next UI handoff"));
}

void pauseBackgroundRadioTasks() {
  s_autoScanResumedAtMainMenu = false;
  WifiScan::pauseBackgroundScanner();
  BleScan::pauseBackgroundScanner();
  GpsWardriver::stopBackgroundIfRunning();
  // This function is the common entry fence used by every foreground feature.
  // Do not let a screen inherit a live FatFS/diskio binding from the previous
  // screen: Wi-Fi, PN532 and radio shutdowns can invalidate that binding even
  // when they do not intentionally access the card. The next real storage
  // consumer performs one clean mount through the normal guarded path.
  if (s_preserveSdAcrossNextUiHandoff) {
    s_preserveSdAcrossNextUiHandoff = false;
    Serial.println(F("[sd] post-WiFi feature entry kept mounted volume"));
  } else {
    parkSdForFeatureTransition();
  }
}

bool resumeBackgroundRadioTasksAtMainMenu() {
  if (s_autoScanResumedAtMainMenu) return true;

  // A memory-heavy Wi-Fi feature can leave plenty of total heap while the
  // largest contiguous block is too fragmented for esp_vfs_fat_register().
  // If that feature already restored and validated the mounted card, do not
  // immediately destroy the good FAT/VFS session merely to run Auto Scan.
  // The following foreground feature consumes the handoff; a later return to
  // the main menu resumes Auto Scan normally.
  if (s_preserveSdAcrossNextUiHandoff) {
    WifiScan::pauseBackgroundScanner();
    BleScan::pauseBackgroundScanner();
    s_autoScanResumedAtMainMenu = true;
    Serial.println(F("[autoscan] resume suppressed once: preserving mounted SD"));
    return true;
  }

  const bool wantsAutoScan = settings().autoWifiScan || settings().autoBleScan;
  if (!wantsAutoScan) {
    WifiScan::pauseBackgroundScanner();
    BleScan::pauseBackgroundScanner();
    s_autoScanResumedAtMainMenu = true;
    return true;
  }

  if (!parkSdForFeatureTransition()) {
    WifiScan::pauseBackgroundScanner();
    BleScan::pauseBackgroundScanner();
    Serial.println(F("[autoscan] resume deferred: storage busy"));
    return false;
  }

  if (settings().autoWifiScan) WifiScan::startBackgroundScanner();
  if (settings().autoBleScan) BleScan::startBackgroundScanner();
  s_autoScanResumedAtMainMenu = true;
  Serial.println(F("[autoscan] resumed once on parked SD"));
  return true;
}

namespace {
portMUX_TYPE s_autoScanOwnerMux = portMUX_INITIALIZER_UNLOCKED;
uint8_t s_autoScanOwner = 0;  // 0=idle, 1=Wi-Fi, 2=BLE

bool autoScanTryClaim(uint8_t owner) {
  bool claimed = false;
  portENTER_CRITICAL(&s_autoScanOwnerMux);
  if (s_autoScanOwner == 0 || s_autoScanOwner == owner) {
    s_autoScanOwner = owner;
    claimed = true;
  }
  portEXIT_CRITICAL(&s_autoScanOwnerMux);
  return claimed;
}

void autoScanRelease(uint8_t owner) {
  portENTER_CRITICAL(&s_autoScanOwnerMux);
  if (s_autoScanOwner == owner) s_autoScanOwner = 0;
  portEXIT_CRITICAL(&s_autoScanOwnerMux);
}
}  // namespace

bool autoScanTryClaimWifi() { return autoScanTryClaim(1); }
void autoScanReleaseWifi() { autoScanRelease(1); }
bool autoScanTryClaimBle() { return autoScanTryClaim(2); }
void autoScanReleaseBle() { autoScanRelease(2); }

void quiesceWifiSubsystem(bool powerOff) {
  // The IDF callback is owned by the Wi-Fi task, not by the feature that
  // installed it.  Detach it before stopping scans or allowing an SD feature
  // to reclaim heap/bus state.  Every call is deliberately idempotent.
  wifi_mode_t mode = WIFI_MODE_NULL;
  const esp_err_t state = esp_wifi_get_mode(&mode);
  if (state == ESP_OK) {
    (void)esp_wifi_set_promiscuous(false);
    (void)esp_wifi_set_promiscuous_rx_cb(nullptr);
    (void)esp_wifi_scan_stop();
    delay(12);
    WiFi.scanDelete();
    WiFi.disconnect(false, false);
    if (powerOff) {
      // Never call esp_wifi_stop() behind Arduino's WiFi wrapper. Doing so
      // leaves WiFiGenericClass::_esp_wifi_started set while the IDF driver is
      // actually stopped; the next WiFi.mode(WIFI_STA) then returns early and
      // Packet Monitor only works after another feature repairs the state.
      // WiFi.mode(WIFI_OFF) stops and deinitialises both layers atomically.
      (void)WiFi.mode(WIFI_OFF);
    }
  } else {
    // scanDelete is local bookkeeping and is safe even when the IDF driver
    // has not yet been created.
    WiFi.scanDelete();
  }
  delay(powerOff ? 20 : 4);
}

void updateStatusBar() {

  if (statusBarTaskHandle != nullptr) {
    if (statusBarDirty) {
      drawStatusBar(currentBatteryVoltage, false);
      statusBarDirty = false;
    }
    return;
  }

  const unsigned long currentMillis = millis();
  const bool wardOn = GpsWardriver::statusBarGpsIconActive();
  static uint32_t s_noTaskLastWardPhase = UINT32_MAX;
  const uint32_t wardPh =
      wardOn ? (currentMillis / kStatusBarWardBlinkHalfMs) : 0u;
  const bool wardBlinkTick =
      wardOn && (s_noTaskLastWardPhase == UINT32_MAX || wardPh != s_noTaskLastWardPhase);
  if (wardOn) {
    s_noTaskLastWardPhase = wardPh;
  } else {
    s_noTaskLastWardPhase = UINT32_MAX;
  }

  if (currentMillis - lastStatusBarUpdate > STATUS_BAR_UPDATE_INTERVAL || wardBlinkTick) {
    float batteryVoltage = readBatteryVoltage();
    updateSdCardStatus();
    currentBatteryVoltage = batteryVoltage;
    drawStatusBar(batteryVoltage, false);
    lastBatteryVoltage = batteryVoltage;
    lastStatusBarUpdate = currentMillis;
  }
}

#if HAS_PCF8574_BUTTONS
static uint8_t s_pcf8574Addr = 0;
static uint32_t s_pcfLastInitAttemptMs = 0;
static uint8_t s_pcfReadFailures = 0;
static bool s_pcfNeedsBusReset = false;

struct PcfButtonFilter {
  bool initialized;
  bool stablePressed;
  bool candidatePressed;
  uint32_t candidateSince;
  uint32_t lastSample;
};

static PcfButtonFilter s_pcfFilters[8] = {};
static bool s_pcfRawPressed[8] = {};
static bool s_pcfBusSampleValid = false;
static uint32_t s_pcfLastBusSampleMs = 0;

static void resetPcfButtonFilters() {
  memset(s_pcfFilters, 0, sizeof(s_pcfFilters));
  memset(s_pcfRawPressed, 0, sizeof(s_pcfRawPressed));
  s_pcfBusSampleValid = false;
  s_pcfLastBusSampleMs = 0;
}

uint8_t getPcf8574Address() {
  return s_pcf8574Addr;
}

bool initPcf8574Buttons() {
  // Prevent I2C bus hangs (no ACK / missing pull-ups) from tripping the task WDT
  // and rebooting right after the intro on classic ESP32.
  s_pcfLastInitAttemptMs = millis();
  if (!i2cTake(pdMS_TO_TICKS(80))) {
    return false;
  }

  // A partial brownout can leave the ESP32 I2C peripheral alive while the
  // expander has reset.  Rebuild the controller only after confirmed read
  // failures; normal probes do not disturb the IP5306 on the same bus.
  if (s_pcfNeedsBusReset) {
    Wire.end();
    delay(2);
  }
  Wire.begin();
  Wire.setTimeOut(25);
  Wire.setClock(100000);
  // The V2.1 I2C rail settles after the display/SD burst. A short guard avoids
  // a false "buttons unavailable" result on cold boot.
  delay(20);

  pcf.pinMode(BTN_UP, INPUT_PULLUP);
  pcf.pinMode(BTN_DOWN, INPUT_PULLUP);
  pcf.pinMode(BTN_LEFT, INPUT_PULLUP);
  pcf.pinMode(BTN_RIGHT, INPUT_PULLUP);
  pcf.pinMode(BTN_SELECT, INPUT_PULLUP);

#if PCF8574_AUTO_DETECT
  for (uint8_t addr = PCF8574_ADDR_MIN; addr <= PCF8574_ADDR_MAX; addr++) {
    yield();
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      s_pcf8574Addr = addr;
      break;
    }
  }
  if (s_pcf8574Addr == 0) {
    i2cGive();
    Serial.println("[PCF8574] not found (scanned 0x20-0x27)");
    return false;
  }
  if (!pcf.begin(s_pcf8574Addr)) {
    const uint8_t failedAddr = s_pcf8574Addr;
    s_pcf8574Addr = 0;
    i2cGive();
    Serial.printf("[PCF8574] probe ACK but driver init failed at 0x%02X\n",
                  failedAddr);
    return false;
  }
  Serial.printf("[PCF8574] auto-detected at 0x%02X\n", s_pcf8574Addr);
#else
  if (!pcf.begin(PCF8574_I2C_ADDR)) {
    i2cGive();
    Serial.printf("[PCF8574] not found at fixed address 0x%02X\n", PCF8574_I2C_ADDR);
    return false;
  }
  s_pcf8574Addr = PCF8574_I2C_ADDR;
  Serial.printf("[PCF8574] using fixed address 0x%02X\n", s_pcf8574Addr);
#endif

  i2cGive();
  s_pcfReadFailures = 0;
  s_pcfNeedsBusReset = false;
  resetPcfButtonFilters();
  return true;
}

bool readPcfButtonPressedStable(int buttonPin) {
  const uint8_t idx = (uint8_t)buttonPin & 7u;
  const uint32_t now = millis();
  if (s_pcf8574Addr == 0) {
    // Boot may have sampled I2C while the rail was still recovering. Retry in
    // the normal input path so controls recover without another reboot.
    if ((uint32_t)(now - s_pcfLastInitAttemptMs) >= 750u) {
      (void)initPcf8574Buttons();
    }
    if (s_pcf8574Addr == 0) return false;
  }
  PcfButtonFilter& b = s_pcfFilters[idx];

  // Read the whole expander once and share that snapshot across all five
  // buttons.  The old per-button reads generated up to five I2C transactions
  // per UI pass and competed with the battery monitor.
  if (!s_pcfBusSampleValid || (uint32_t)(now - s_pcfLastBusSampleMs) >= 4u) {
    bool readOk = false;
    bool readAttempted = false;
    uint8_t input = 0xFF;
    if (i2cTake(pdMS_TO_TICKS(8))) {
      readAttempted = true;
      const size_t received = Wire.requestFrom(s_pcf8574Addr, (uint8_t)1);
      if (received == 1 && Wire.available()) {
        input = (uint8_t)Wire.read();
        readOk = true;
      }
      while (Wire.available()) (void)Wire.read();
      i2cGive();
    }

    if (readOk) {
      for (uint8_t pin = 0; pin < 8; ++pin) {
        s_pcfRawPressed[pin] = (input & (1u << pin)) == 0;
      }
      s_pcfBusSampleValid = true;
      s_pcfLastBusSampleMs = now;
      s_pcfReadFailures = 0;
    } else if (readAttempted && ++s_pcfReadFailures >= 3) {
      Serial.printf("[PCF8574] read lost at 0x%02X; scheduling I2C recovery\n",
                    s_pcf8574Addr);
      s_pcf8574Addr = 0;
      s_pcfNeedsBusReset = true;
      s_pcfLastInitAttemptMs = now;
      resetPcfButtonFilters();
      return false;
    }
  }

  if (s_pcfBusSampleValid && (!b.initialized || (uint32_t)(now - b.lastSample) >= 4u)) {
    b.lastSample = now;
    const bool samplePressed = s_pcfRawPressed[idx];
    if (!b.initialized) {
      b.initialized = true;
      b.stablePressed = samplePressed;
      b.candidatePressed = samplePressed;
      b.candidateSince = now;
    } else if (samplePressed != b.candidatePressed) {
      b.candidatePressed = samplePressed;
      b.candidateSince = now;
    } else if (samplePressed != b.stablePressed) {
      // Presses should still feel immediate, but a mechanical release must be
      // stable for longer.  The centre switch on DIV 2.1 has a pronounced
      // release bounce which otherwise rearms the edge detector and generates
      // a second SELECT event from one physical press.
      const uint32_t debounceMs = samplePressed ? 18u : ((idx == BTN_SELECT) ? 75u : 35u);
      if ((uint32_t)(now - b.candidateSince) >= debounceMs) {
        b.stablePressed = samplePressed;
      }
    }
  }
  return b.initialized && b.stablePressed;
}
#else
uint8_t getPcf8574Address() {
  return 0;
}

bool initPcf8574Buttons() {
  return false;
}

bool readPcfButtonPressedStable(int) {
  return false;
}
#endif

#if TOUCH_SHARES_TFT_SPI
#if defined(CONFIG_IDF_TARGET_ESP32S3)
static SPIClass s_sdSpi(FSPI);
#elif defined(CONFIG_IDF_TARGET_ESP32)
static SPIClass s_sdSpi(VSPI);
#else
static SPIClass s_sdSpi(FSPI);
#endif
#endif

/** Tracks whether SD.begin() currently owns a live mount on the shared SPI bus. */
static bool s_sdFsMounted = false;
// Distinguish a deliberate radio-transition park from a failed filesystem.
// A storage consumer can then perform one planned mount without reporting a
// false health failure or entering a repeated recovery loop.
static bool s_sdParkedForTransition = false;
static uint32_t s_sdLastHealthMs = 0;
static uint8_t s_sdHealthFailures = 0;
// A conservative clock is intentional: DIV V2.1 routes SD, CC1101, PN532 and
// nRF24 across a heavily multiplexed bus. 2 MHz materially improves marginal
// cards and long wiring while remaining far faster than any UI file workload.
static constexpr uint32_t kSdSafeClockHz = 2000000u;
// True while CC1101, PN532 or nRF24 owns the physical SPI wires. Background
// status polling must never issue SD commands during this interval.
static bool s_sharedSpiExclusive = false;
// FAT may stay mounted while a radio temporarily owns the physical wires.
// This describes the pin/peripheral binding, not the VFS mount. Keeping the
// states separate prevents "mounted in VFS but marked unmounted" failures.
static bool s_storageSpiBound = false;

// Mount/unmount and card health checks can be requested from both UI and
// background workers. Serialise those state transitions; the recursive mutex
// permits restoreSdAfterSharedSpi() -> reclaimSharedSpiBus().
static SemaphoreHandle_t s_sdBusMutex = nullptr;
static TaskHandle_t s_sdFileIoOwner = nullptr;
static uint16_t s_sdFileIoDepth = 0;

class SdBusGuard {
 public:
  explicit SdBusGuard(TickType_t wait = pdMS_TO_TICKS(250)) : locked_(false) {
    if (!s_sdBusMutex) s_sdBusMutex = xSemaphoreCreateRecursiveMutex();
    locked_ = s_sdBusMutex &&
              xSemaphoreTakeRecursive(s_sdBusMutex, wait) == pdTRUE;
  }
  ~SdBusGuard() {
    if (locked_) xSemaphoreGiveRecursive(s_sdBusMutex);
  }
  bool locked() const { return locked_; }

 private:
  bool locked_;
};

bool sdBeginFileIoSession(uint32_t timeoutMs) {
  if (!s_sdBusMutex) s_sdBusMutex = xSemaphoreCreateRecursiveMutex();
  if (!s_sdBusMutex) return false;
  const TickType_t wait = timeoutMs == UINT32_MAX
                              ? portMAX_DELAY
                              : pdMS_TO_TICKS(timeoutMs);
  if (xSemaphoreTakeRecursive(s_sdBusMutex, wait) != pdTRUE) return false;
  const TaskHandle_t current = xTaskGetCurrentTaskHandle();
  if (s_sdFileIoDepth == 0) {
    s_sdFileIoOwner = current;
  } else if (s_sdFileIoOwner != current) {
    // A recursive mutex cannot legitimately reach this branch; keep the
    // counters fail-closed if an RTOS ownership invariant is ever violated.
    xSemaphoreGiveRecursive(s_sdBusMutex);
    Serial.println(F("[sd] rejected inconsistent file-session owner"));
    return false;
  }
  ++s_sdFileIoDepth;
  return true;
}

void sdEndFileIoSession() {
  if (!s_sdBusMutex) return;
  // The recursive mutex must be released by the task that reserved it. All
  // current long-running SD writers open, write and close on the UI task.
  if (xSemaphoreGetMutexHolder(s_sdBusMutex) == xTaskGetCurrentTaskHandle()) {
    if (s_sdFileIoDepth > 0 && s_sdFileIoOwner == xTaskGetCurrentTaskHandle()) {
      --s_sdFileIoDepth;
      if (s_sdFileIoDepth == 0) s_sdFileIoOwner = nullptr;
    }
    xSemaphoreGiveRecursive(s_sdBusMutex);
  }
}

/** GPIO CS that last mounted SD (-1 = unknown). Tried first to avoid long SD.begin on wrong CS. */
static int8_t s_sdLastGoodCs = -1;

/** After a failed mount on classic ESP32, do not keep retrying (SD.begin can WDT). */
static bool s_sdMountGaveUp = false;
static void sdReleaseOtherChipSelects();
static void sdClockCardIdleBeforeBusRelease(bool diagnostic = false);

bool parkSdForFeatureTransition() {
  SdBusGuard guard(pdMS_TO_TICKS(1000));
  if (!guard.locked()) {
    Serial.println(F("[sd] transition park deferred: mutex busy"));
    return false;
  }

  // An active CC1101/PN532/nRF owner already has the card electrically
  // excluded. Never issue an SD command into that transaction.
  if (s_sharedSpiExclusive) return false;

  // A same-task recursive acquisition is legal, but unmounting while one of
  // its File objects is still open is not. Refuse that transition instead of
  // silently corrupting FatFS; normal feature shutdown closes the session
  // before it reaches this global fence.
  if (s_sdFileIoDepth != 0) {
    Serial.printf("[sd] transition park deferred: file session depth=%u\n",
                  (unsigned)s_sdFileIoDepth);
    return false;
  }

  const bool wasMounted = s_sdFsMounted;
  if (s_sdFsMounted) {
    SD.end();
    s_sdFsMounted = false;
    delay(3);
  }
  s_sdParkedForTransition = true;

  // Even when no VFS volume was registered, force the next storage owner to
  // rebuild the ESP32-S3 SPI pin/peripheral binding. This avoids trusting a
  // stale Arduino SPIClass state left by Wi-Fi/NFC/radio feature transitions.
  s_storageSpiBound = false;
  s_sdHealthFailures = 0;
  s_sdLastHealthMs = 0;
  s_sdMountGaveUp = false;
#if defined(SD_CS)
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);
#endif
  sdReleaseOtherChipSelects();
  if (wasMounted) Serial.println(F("[sd] parked at feature transition"));
  return true;
}

void sdRetryMount() {
  SdBusGuard guard;
  if (!guard.locked()) return;
  s_sdMountGaveUp = false;
  s_sdHealthFailures = 0;
}

/** Deselect every other SPI slave that shares the SD bus so none holds MISO. */
static void sdRaiseCsPin(int pin) {
  if (pin < 0) {
    return;
  }
  pinMode(pin, OUTPUT);
  digitalWrite(pin, HIGH);
}

static void sdReleaseOtherChipSelects() {
#if defined(CC1101_CS)
  sdRaiseCsPin(CC1101_CS);
#endif
#if defined(PN532_SS)
  sdRaiseCsPin(PN532_SS);
#endif
#if defined(CSN_PIN_1)
  sdRaiseCsPin(CSN_PIN_1);
#endif
#if defined(CSN_PIN_2)
  sdRaiseCsPin(CSN_PIN_2);
#endif
#if defined(CSN_PIN_3)
  // GPIO21 is CSN3 only on the three-radio population. On the original
  // two-radio board it is the active-low VS1838B output and must never be
  // driven by a generic SPI hand-off.
  if (nrfIrHardwareAvailable()) {
    pinMode(CSN_PIN_3, INPUT_PULLUP);
  } else {
    sdRaiseCsPin(CSN_PIN_3);
  }
#endif
  // Scanner and the RF24 features bit-bang CE/CSN on these pins.  Every CE
  // must be LOW before another shared-bus owner is allowed to start; leaving
  // CE1/CE2 high was enough to keep a radio in RX/TX while SD/CC1101 reused
  // the same SPI wires.
#if defined(CE_PIN_1)
  pinMode(CE_PIN_1, OUTPUT);
  digitalWrite(CE_PIN_1, LOW);
#endif
#if defined(CE_PIN_2)
  pinMode(CE_PIN_2, OUTPUT);
  digitalWrite(CE_PIN_2, LOW);
#endif
#if defined(CE_PIN_3)
  pinMode(CE_PIN_3, OUTPUT);
  digitalWrite(CE_PIN_3, LOW);
#endif
}

void sdSpiInit() {
  SdBusGuard guard;
  if (!guard.locked()) return;
#if defined(SD_SCLK) && defined(SD_MISO) && defined(SD_MOSI) && defined(SD_CS)
#if TOUCH_SHARES_TFT_SPI
  s_sdSpi.begin(SD_SCLK, SD_MISO, SD_MOSI, SD_CS);
  s_storageSpiBound = true;
#else
  // On ESP32-S3 (v2), RFID bitbang remaps these pins — reset before reclaim.
  // On classic ESP32 (v1), SD often shares SPI with TFT_eSPI; gpio_reset_pin
  // after tft.init() can WDT/reboot during boot SD mount.
#if BOARD_HAS_ESP32S3
  SPI.end();
  gpio_reset_pin((gpio_num_t)SD_SCLK);
  gpio_reset_pin((gpio_num_t)SD_MISO);
  gpio_reset_pin((gpio_num_t)SD_MOSI);
  gpio_reset_pin((gpio_num_t)SD_CS);
#endif
  SPI.begin(SD_SCLK, SD_MISO, SD_MOSI, SD_CS);
  SPI.setDataMode(SPI_MODE0);
  SPI.setBitOrder(MSBFIRST);
  SPI.setFrequency(4000000);
  s_storageSpiBound = true;
#endif
#endif
}

bool sdMountChipSelect(uint8_t cs) {
  SdBusGuard guard;
  if (!guard.locked()) return false;
#if TOUCH_SHARES_TFT_SPI
  return SD.begin(cs, s_sdSpi, kSdSafeClockHz);
#else
  return SD.begin(cs, SPI, kSdSafeClockHz);
#endif
}

void initSDCard() {
  SdBusGuard guard;
  if (!guard.locked()) return;

#ifdef SD_CD
  pinMode(SD_CD, INPUT_PULLUP);
#endif

#if !BOARD_HAS_ESP32S3
  // Classic ESP32: raise CS only. Full SD.begin is deferred — boot mount was
  // rebooting right after the intro ("3 sd").
#if defined(SD_CS)
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);
#endif
  sdReleaseOtherChipSelects();
  // Block auto-mount from settingsLoad / status bar until an SD feature asks.
  s_sdMountGaveUp = true;
  updateSdCardStatus();
  return;
#else
  // Boot probes the three nRF24 radios before the first SD.begin(). RF24
  // leaves the shared ESP32-S3 peripheral attached to the radio bus. Give
  // the card the mandatory idle clocks with every other slave deselected,
  // then rebuild the SD binding.
  Serial.printf("[sd-boot] handoff nRF->SD CS=%u SCK=%u MISO=%u MOSI=%u\n",
                (unsigned)SD_CS, (unsigned)SD_SCLK,
                (unsigned)SD_MISO, (unsigned)SD_MOSI);
  sdClockCardIdleBeforeBusRelease(true);
  restoreSdAfterSharedSpi();
  Serial.printf("[sd-boot] first mount %s cs=%d\n",
                s_sdFsMounted ? "OK" : "FAILED", (int)s_sdLastGoodCs);
  updateSdCardStatus();
#endif
}

static bool sdPinIsOkForSdMount(uint8_t pin) {
#if defined(SD_CS)
  if (pin == SD_CS) {
    return true;
  }
#endif
#if defined(SD_CS_PIN)
#if defined(CC1101_CS)
  if (SD_CS_PIN != CC1101_CS && pin == SD_CS_PIN) {
    return true;
  }
#else
  if (pin == SD_CS_PIN) {
    return true;
  }
#endif
#endif
  return false;
}

static void sdAddPinUnique(uint8_t* pins, int* nTry, uint8_t p) {
  if (!sdPinIsOkForSdMount(p)) {
    return;
  }
  for (int j = 0; j < *nTry; j++) {
    if (pins[j] == p) {
      return;
    }
  }
  if (*nTry < 3) {
    pins[(*nTry)++] = p;
  }
}

/** SPI must already be SD wiring. Returns true if SD.begin succeeded. */
static bool sdTryBeginOrder() {
  // esp_vfs_fat_register() needs a meaningful contiguous allocation. Calling
  // it below this floor returns ESP_ERR_NO_MEM and, on this Arduino core,
  // leaves later mounts failing even after heap has recovered. Defer instead
  // of poisoning the process-wide VFS registry.
  const uint32_t freeHeap = ESP.getFreeHeap();
  const uint32_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  if (freeHeap < 28000u || largest < 10000u) {
    Serial.printf("[sd-mount] deferred: low heap=%u largest=%u\n",
                  (unsigned)freeHeap, (unsigned)largest);
    return false;
  }
  uint8_t tryPins[3];
  int nTry = 0;
  if (s_sdLastGoodCs >= 0) {
    sdAddPinUnique(tryPins, &nTry, (uint8_t)s_sdLastGoodCs);
  }
#if defined(SD_CS)
  sdAddPinUnique(tryPins, &nTry, SD_CS);
#endif
#if defined(SD_CS_PIN)
#if defined(CC1101_CS)
  if (SD_CS_PIN != CC1101_CS) {
    sdAddPinUnique(tryPins, &nTry, SD_CS_PIN);
  }
#else
  sdAddPinUnique(tryPins, &nTry, SD_CS_PIN);
#endif
#endif
  for (int i = 0; i < nTry; i++) {
    Serial.printf("[sd-mount] try CS=%u clock=%lu\n",
                  (unsigned)tryPins[i], (unsigned long)kSdSafeClockHz);
    const bool mounted = sdMountChipSelect(tryPins[i]);
    Serial.printf("[sd-mount] CS=%u result=%s\n",
                  (unsigned)tryPins[i], mounted ? "OK" : "FAILED");
    if (mounted) {
      s_sdLastGoodCs = (int8_t)tryPins[i];
      s_sdLastHealthMs = millis();
      s_sdParkedForTransition = false;
      return true;
    }
    // One begin per candidate. Re-registering a failed VFS mount repeatedly
    // is what poisoned later SD/CC1101 sessions on marginal cards.
    SD.end();
    delay(12);
  }
  s_sdLastGoodCs = -1;
  return false;
}

/** Perform a real FatFS operation; SD.cardType() only returns cached metadata. */
static bool sdProbeMountedVolume() {
  if (!s_sdFsMounted || !s_storageSpiBound) return false;
  File root = SD.open("/", FILE_READ);
  if (!root) return false;
  root.close();
  return true;
}

/** Soft remount: keep current SPI pinmux. Safe while CC1101/nRF24 still need the bus
 *  (same SCK/MISO/MOSI as SD on DIV V2). Only raises other chip-selects and remounts FatFS. */
static bool sdRemountSoft() {
  SdBusGuard guard;
  if (!guard.locked()) return false;
  sdReleaseOtherChipSelects();

  sdSpiInit();
  if (s_sdFsMounted && SD.cardType() != CARD_NONE && sdProbeMountedVolume()) {
    s_sdHealthFailures = 0;
    s_sdLastHealthMs = millis();
    return true;
  }
  if (s_sdFsMounted) SD.end();
  s_sdFsMounted = false;
  delay(4);
  if (sdTryBeginOrder()) {
    s_sdFsMounted = true;
    s_sdParkedForTransition = false;
    s_sdHealthFailures = 0;
#if !TOUCH_SHARES_TFT_SPI
    // SD.begin() often leaves the bus at 16–40 MHz; CC1101 cannot use that.
    SPI.setFrequency(4000000);
#endif
    return true;
  }
  return false;
}

bool sdValidateOrSoftRemount() {
  SdBusGuard guard(pdMS_TO_TICKS(1500));
  if (!guard.locked() || s_sharedSpiExclusive) {
    return false;
  }

#ifdef SD_CD
  updateSdCardStatus();
  if (!sdCardPresent) {
    if (s_sdFsMounted) {
      SD.end();
      s_sdFsMounted = false;
    }
    s_sdHealthFailures = 0;
    return false;
  }
#endif

  // File-heavy WiFi features do not alter the SPI pin matrix. Preserve the
  // live bus (and RF24 objects bound to it) whenever the card still answers.
  sdReleaseOtherChipSelects();
  if (!s_storageSpiBound) sdSpiInit();
  if (s_sdFsMounted && SD.cardType() != CARD_NONE && sdProbeMountedVolume()) {
    s_sdHealthFailures = 0;
    s_sdLastHealthMs = millis();
    return true;
  }

  if (s_sdParkedForTransition && !s_sdFsMounted) {
    Serial.println(F("[sd] planned mount after feature transition"));
    const bool ok = sdRemountSoft();
    Serial.printf("[sd] planned mount %s\n", ok ? "OK" : "DEFERRED");
    return ok;
  }

  Serial.println(F("[sd] post-file validation failed; soft remount"));
  s_sdHealthFailures = 0;
  const bool ok = sdRemountSoft();
  Serial.printf("[sd] soft recovery %s\n", ok ? "OK" : "FAILED");
  return ok;
}

bool isSDCardAvailable() {
  SdBusGuard guard;
  if (!guard.locked()) return s_sdFsMounted;
  if (s_sharedSpiExclusive) {
    return false;
  }
#ifdef SD_CD
  updateSdCardStatus();
  if (!sdCardPresent) {
    if (s_sdFsMounted) {
      SD.end();
      s_sdFsMounted = false;
    }
    s_sdHealthFailures = 0;
    return false;
  }
#endif

  // FatFS "exists(/)" can stay true after another feature stole the SPI bus.
  // cardType() actually talks to the card and catches a dead mount.
  if (s_sdFsMounted) {
    const uint32_t now = millis();
    // Avoid hammering the shared SPI bus from unrelated UI/status checks.
    if ((uint32_t)(now - s_sdLastHealthMs) < 1500u) return true;
    s_sdLastHealthMs = now;
    if (!s_storageSpiBound) sdSpiInit();
    uint8_t cardType = SD.cardType();
    if (cardType != CARD_NONE && sdProbeMountedVolume()) {
      s_sdHealthFailures = 0;
      return true;
    }

    // A radio or another task can briefly own the shared SPI bus. Do not turn
    // one collision into a logical card removal; require three independent
    // failed checks (at least 1.5 s apart) before remounting.
    if (++s_sdHealthFailures < 3) {
      Serial.printf("[sd] transient health failure %u/3\n", s_sdHealthFailures);
      return true;
    }
    Serial.println(F("[sd] health failed 3 times; remounting"));
    s_sdHealthFailures = 0;
    s_sdFsMounted = false;
    SD.end();
  }

#if !BOARD_HAS_ESP32S3
  if (s_sdMountGaveUp) {
    return false;
  }
#endif

  // Prefer a soft remount so SubGHz (CC1101 on the same SPI pins) stays alive.
  if (sdRemountSoft()) {
    return true;
  }

  // Soft failed — pins may still be in RFID bitbang / Scanner remapped state.
  // Only do the destructive reclaim when no radio feature owns the bus.
  if (!feature_active) {
    restoreSdAfterSharedSpi();
#if !BOARD_HAS_ESP32S3
    if (!s_sdFsMounted) {
      s_sdMountGaveUp = true;
      Serial.println("[sd] mount failed — will not retry until reboot");
    }
#endif
    return s_sdFsMounted;
  }
  return false;
}

void holdSdInactiveOnSharedSpi() {
  SdBusGuard guard;
  if (!guard.locked()) return;
#if defined(SD_CS)
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);
#endif
#if !TOUCH_SHARES_TFT_SPI
  SPI.setDataMode(SPI_MODE0);
  SPI.setBitOrder(MSBFIRST);
  SPI.setFrequency(4000000);
#endif
}

/**
 * Put an inserted SD card into a clean deselected state before another device
 * takes the physical SPI wires.  Some cards keep MISO driven after SD.end()
 * when the last command was interrupted by a feature transition.  That makes
 * the CC1101 VERSION register read as 0x00/0xFF until the card is removed.
 * Eight or more clocks with CS high are the SPI-card bus-release sequence.
 */
static void sdClockCardIdleBeforeBusRelease(bool diagnostic) {
#if !TOUCH_SHARES_TFT_SPI && defined(SD_SCLK) && defined(SD_MISO) && \
    defined(SD_MOSI) && defined(SD_CS)
  sdReleaseOtherChipSelects();
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);

  // Rebind temporarily to the SD wiring at identification speed.  Ending the
  // bus afterwards is intentional: the next owner will bind its own SS/pins.
  SPI.end();
  SPI.begin(SD_SCLK, SD_MISO, SD_MOSI, SD_CS);
  SPI.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
  digitalWrite(SD_CS, HIGH);
  uint8_t nonIdleBytes = 0;
  for (uint8_t i = 0; i < 16; ++i) {
    if (SPI.transfer(0xFF) != 0xFFu) ++nonIdleBytes;
  }
  SPI.endTransaction();
  if (diagnostic) {
    Serial.printf("[sd-boot] idle clocks=128 nonFF=%u MISO=%u CS=%u\n",
                  (unsigned)nonIdleBytes, (unsigned)digitalRead(SD_MISO),
                  (unsigned)digitalRead(SD_CS));
  }
  delayMicroseconds(100);
  SPI.end();
  s_storageSpiBound = false;
#endif
}

void reclaimSharedSpiBus() {
  SdBusGuard guard;
  if (!guard.locked()) return;
  s_sharedSpiExclusive = true;
  // Reset pinmux after RFID bitbang / Scanner remaps, but do NOT SD.begin().
  // Mounting SD here is what broke SubGHz: SD.begin raises SPI clock and parks
  // the card on the same MISO line CC1101 needs.
  sdReleaseOtherChipSelects();
#if defined(SD_CS)
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);
#endif
#if defined(CC1101_CS)
  pinMode(CC1101_CS, OUTPUT);
  digitalWrite(CC1101_CS, HIGH);
#endif
#if defined(PN532_SS)
  pinMode(PN532_SS, OUTPUT);
  digitalWrite(PN532_SS, HIGH);
#endif

  // The Arduino SD/FatFS object is bound to the live SPIClass peripheral.
  // ESP32-S3 radio hand-off below necessarily calls SPI.end(); keeping FatFS
  // registered across that operation leaves diskio pointing at a destroyed
  // bus. It may survive one probe and then fail with no-token/select errors.
  // End the filesystem exactly once at the outer hand-off. Nested/repeated
  // radio setup sees s_sdFsMounted=false and therefore cannot double-unmount.
  // The next storage owner performs one deterministic SD.begin().
  if (s_sdFsMounted) {
    SD.end();
    s_sdFsMounted = false;
  }
  s_storageSpiBound = false;
  s_sdParkedForTransition = true;
  s_sdHealthFailures = 0;

#if !TOUCH_SHARES_TFT_SPI
#if BOARD_HAS_ESP32S3
  // Release PN532 software-SPI *before* clocking the SD card idle. PN532 uses
  // GPIO13 as an output while the hardware bus needs it as MISO; attaching
  // hardware SPI alone is not a reliable direction reset on every exit path.
  SPI.end();
#if defined(PN532_SCK)
  gpio_reset_pin((gpio_num_t)PN532_SCK);
#endif
#if defined(PN532_MISO)
  gpio_reset_pin((gpio_num_t)PN532_MISO);
#endif
#if defined(PN532_MOSI)
  gpio_reset_pin((gpio_num_t)PN532_MOSI);
#endif
#if defined(PN532_SS)
  digitalWrite(PN532_SS, HIGH);
  pinMode(PN532_SS, OUTPUT);
  digitalWrite(PN532_SS, HIGH);
#endif
  delay(2);
#endif
  sdClockCardIdleBeforeBusRelease();
  SPI.end();
#if BOARD_HAS_ESP32S3
#if defined(SD_SCLK) && defined(SD_MISO) && defined(SD_MOSI)
  gpio_reset_pin((gpio_num_t)SD_SCLK);
  gpio_reset_pin((gpio_num_t)SD_MISO);
  gpio_reset_pin((gpio_num_t)SD_MOSI);
#endif
  // PN532 software-SPI may have bitbanged these (on DIV V2 MOSI/MISO are
  // swapped vs SD/CC1101). Reset them even when they overlap SD pins,
  // EXCEPT chip-select lines (GPIO5 = PN532_SS/CC1101_CS/GPS_RX) which must
  // never float low during GPS UART start bits!
#if defined(PN532_SCK)
  gpio_reset_pin((gpio_num_t)PN532_SCK);
#endif
#if defined(PN532_MISO)
  gpio_reset_pin((gpio_num_t)PN532_MISO);
#endif
#if defined(PN532_MOSI)
  gpio_reset_pin((gpio_num_t)PN532_MOSI);
#endif
#if defined(PN532_SS)
  digitalWrite(PN532_SS, HIGH);
  pinMode(PN532_SS, OUTPUT);
  digitalWrite(PN532_SS, HIGH);
#endif
#if defined(SD_CS)
  digitalWrite(SD_CS, HIGH);
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);
#endif
#if defined(CC1101_CS)
  digitalWrite(CC1101_CS, HIGH);
  pinMode(CC1101_CS, OUTPUT);
  digitalWrite(CC1101_CS, HIGH);
#endif
#endif // BOARD_HAS_ESP32S3
#if defined(SD_SCLK) && defined(SD_MISO) && defined(SD_MOSI) && defined(SD_CS)
#if defined(CC1101_SCK) && defined(CC1101_MISO) && defined(CC1101_MOSI) && defined(CC1101_CS)
  // Prefer CC1101 CS as SPI SS — same data pins as SD on DIV V2, but matches
  // what ELECHOUSE SpiStart() will bind on the next Init().
  SPI.begin(CC1101_SCK, CC1101_MISO, CC1101_MOSI, CC1101_CS);
#else
  SPI.begin(SD_SCLK, SD_MISO, SD_MOSI, SD_CS);
#endif
  SPI.setDataMode(SPI_MODE0);
  SPI.setBitOrder(MSBFIRST);
  SPI.setFrequency(4000000);
#endif
#else
#if defined(SD_SCLK) && defined(SD_MISO) && defined(SD_MOSI) && defined(SD_CS)
  s_sdSpi.begin(SD_SCLK, SD_MISO, SD_MOSI, SD_CS);
#endif
#endif
  delay(2);
  s_storageSpiBound = false;
}

void prepareNrfSharedSpiBus() {
  // The nRF radios and SD card are mutually exclusive users of the DIV V2.1
  // shared SPI wiring. Stop every background producer before changing the pin
  // matrix so Wardriver/Packet Monitor cannot touch SD or Wi-Fi mid hand-off.
  pauseBackgroundRadioTasks();
  quiesceWifiSubsystem(true);
  reclaimSharedSpiBus();

  pinMode(CE_PIN_1, OUTPUT);  digitalWrite(CE_PIN_1, LOW);
  pinMode(CE_PIN_2, OUTPUT);  digitalWrite(CE_PIN_2, LOW);
  pinMode(CE_PIN_3, OUTPUT);  digitalWrite(CE_PIN_3, LOW);
  pinMode(CSN_PIN_1, OUTPUT); digitalWrite(CSN_PIN_1, HIGH);
  pinMode(CSN_PIN_2, OUTPUT); digitalWrite(CSN_PIN_2, HIGH);
  if (nrfIrHardwareAvailable()) {
    pinMode(CSN_PIN_3, INPUT_PULLUP);
  } else {
    pinMode(CSN_PIN_3, OUTPUT); digitalWrite(CSN_PIN_3, HIGH);
  }

#if defined(SD_CS)
  pinMode(SD_CS, OUTPUT); digitalWrite(SD_CS, HIGH);
#endif
#if defined(PN532_SS)
  pinMode(PN532_SS, OUTPUT); digitalWrite(PN532_SS, HIGH);
#endif
#if defined(CC1101_CS)
  pinMode(CC1101_CS, OUTPUT); digitalWrite(CC1101_CS, HIGH);
#endif

  // reclaimSharedSpiBus() already resets GPIO11/12/13.  Attach the hardware
  // peripheral directly here: generating extra clocks at boot proved unsafe
  // for the populated DIV V2.1 bus.  The GPIO fallback below is used only
  // after a real register-validation failure.
  SPI.begin(NRF24_SPI_SCK, NRF24_SPI_MISO, NRF24_SPI_MOSI, NRF24_SPI_SS);
  SPI.setDataMode(SPI_MODE0);
  SPI.setBitOrder(MSBFIRST);
  SPI.setFrequency(4000000);
  // PN532 software-SPI uses GPIO11/13 in the opposite direction to the
  // nRF/SD bus. Give the S3 pin matrix and radio oscillator time to settle
  // after reclaiming those pins before issuing the first command.
  delay(6);
}

namespace {

static uint8_t nrfRawReadRegister(uint8_t csnPin, uint8_t reg, uint8_t* statusOut) {
  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(csnPin, LOW);
  delayMicroseconds(2);
  const uint8_t status = SPI.transfer(reg & 0x1Fu);
  const uint8_t value = SPI.transfer(0xFF);
  delayMicroseconds(2);
  digitalWrite(csnPin, HIGH);
  SPI.endTransaction();
  if (statusOut) *statusOut = status;
  return value;
}

static uint8_t nrfBitbangTransfer(uint8_t out) {
  uint8_t in = 0;
  for (uint8_t mask = 0x80u; mask; mask >>= 1u) {
    digitalWrite(NRF24_SPI_MOSI, (out & mask) ? HIGH : LOW);
    delayMicroseconds(1);
    digitalWrite(NRF24_SPI_SCK, HIGH);
    in = (uint8_t)((in << 1u) | (digitalRead(NRF24_SPI_MISO) ? 1u : 0u));
    delayMicroseconds(1);
    digitalWrite(NRF24_SPI_SCK, LOW);
  }
  return in;
}

static uint8_t nrfBitbangReadRegister(uint8_t csnPin, uint8_t reg,
                                      uint8_t* statusOut) {
  SPI.end();
  pinMode(NRF24_SPI_MISO, INPUT);
  pinMode(NRF24_SPI_MOSI, OUTPUT);
  pinMode(NRF24_SPI_SCK, OUTPUT);
  pinMode(csnPin, OUTPUT);
  digitalWrite(NRF24_SPI_SCK, LOW);
  digitalWrite(csnPin, LOW);
  delayMicroseconds(3);
  const uint8_t status = nrfBitbangTransfer(reg & 0x1Fu);
  const uint8_t value = nrfBitbangTransfer(0xFFu);
  delayMicroseconds(3);
  digitalWrite(csnPin, HIGH);
  if (statusOut) *statusOut = status;
  return value;
}

static bool nrfBitbangSanityCheck(uint8_t cePin, uint8_t csnPin) {
  digitalWrite(cePin, LOW);
  uint8_t status = 0xFF;
  const uint8_t config = nrfBitbangReadRegister(csnPin, 0x00, &status);
  const uint8_t setupAw = nrfBitbangReadRegister(csnPin, 0x03, nullptr);
  const uint8_t rfChannel = nrfBitbangReadRegister(csnPin, 0x05, nullptr);
  const bool ok = status != 0xFFu && config != 0xFFu &&
                  setupAw >= 1u && setupAw <= 3u && rfChannel <= 0x7Fu;
  Serial.printf("[nrf-bus] GPIO recovery CE=%u CSN=%u %s STATUS=%02X CFG=%02X AW=%02X CH=%02X\n",
                (unsigned)cePin, (unsigned)csnPin, ok ? "ready" : "invalid",
                (unsigned)status, (unsigned)config, (unsigned)setupAw,
                (unsigned)rfChannel);
  return ok;
}

}  // namespace

bool verifyNrfSharedSpiDevice(uint8_t cePin, uint8_t csnPin, uint8_t attempts) {
  if (attempts == 0) attempts = 1;

  for (uint8_t attempt = 1; attempt <= attempts; ++attempt) {
    if (attempt > 1) {
      // A failed read commonly means PN532/SD left the S3 pin matrix or MISO
      // in the wrong state. Rebuild the bus instead of repeating it unchanged.
      prepareNrfSharedSpiBus();
    }

    pinMode(cePin, OUTPUT);
    digitalWrite(cePin, LOW);
    pinMode(csnPin, OUTPUT);
    digitalWrite(csnPin, HIGH);
    delay(5);

    uint8_t status = 0xFF;
    const uint8_t config = nrfRawReadRegister(csnPin, 0x00, &status);
    const uint8_t setupAw = nrfRawReadRegister(csnPin, 0x03, nullptr);
    const uint8_t rfChannel = nrfRawReadRegister(csnPin, 0x05, nullptr);

    // SETUP_AW is encoded as 1..3 and RF_CH is seven bits. Floating or
    // contended MISO reads 00/FF and must not become "128 active channels".
    const bool statusOk = status != 0xFFu;
    const bool registersOk = config != 0xFFu && setupAw >= 1u && setupAw <= 3u &&
                             rfChannel <= 0x7Fu;
    if (statusOk && registersOk) {
      Serial.printf("[nrf-bus] CE=%u CSN=%u ready attempt=%u STATUS=%02X CFG=%02X AW=%02X CH=%02X\n",
                    (unsigned)cePin, (unsigned)csnPin, (unsigned)attempt,
                    (unsigned)status, (unsigned)config, (unsigned)setupAw,
                    (unsigned)rfChannel);
      return true;
    }

    Serial.printf("[nrf-bus] CE=%u CSN=%u invalid attempt=%u STATUS=%02X CFG=%02X AW=%02X CH=%02X\n",
                  (unsigned)cePin, (unsigned)csnPin, (unsigned)attempt,
                  (unsigned)status, (unsigned)config, (unsigned)setupAw,
                  (unsigned)rfChannel);
    digitalWrite(cePin, LOW);
    digitalWrite(csnPin, HIGH);

    // If the peripheral matrix survived a PN532 software-SPI exit in an
    // invalid state, a GPIO transaction both diagnoses the wires and forces
    // their directions.  On success, immediately reattach hardware SPI and
    // repeat the normal register validation on the next attempt.
    if (nrfBitbangSanityCheck(cePin, csnPin)) {
      prepareNrfSharedSpiBus();
    }
    delay((unsigned long)attempt * 6UL);
  }
  return false;
}

void restoreSdAfterSharedSpi() {
  SdBusGuard guard;
  if (!guard.locked()) return;
  s_sharedSpiExclusive = true;
  sdReleaseOtherChipSelects();
  delay(2);
  sdSpiInit();

  // Fast path: reconnect the still-mounted filesystem to the restored SPI
  // peripheral. Do not unregister/register FAT on every feature transition.
  bool mounted = s_sdFsMounted && SD.cardType() != CARD_NONE &&
                 sdProbeMountedVolume();
  if (!mounted) {
    if (s_sdFsMounted) SD.end();
    s_sdFsMounted = false;
    delay(6);
    mounted = sdTryBeginOrder();
    s_sdFsMounted = mounted;
  }
  if (mounted) {
    s_sdParkedForTransition = false;
    s_sdHealthFailures = 0;
    s_sdMountGaveUp = false;
#if !TOUCH_SHARES_TFT_SPI
    SPI.setFrequency(4000000);
#endif
  } else {
    Serial.println(F("[sd] controlled recovery failed"));
  }
  s_sharedSpiExclusive = false;
  requestStatusBarRedraw();
}

void releaseSharedSpiWithoutSdMount() {
  SdBusGuard guard(pdMS_TO_TICKS(500));
  if (!guard.locked()) {
    // Never attempt an unprotected SD.begin() as a fallback.  The next
    // storage feature will retry after the current owner releases the mutex.
    Serial.println(F("[spi] deferred release: SD mutex busy"));
    return;
  }

  // This is the fast feature-exit path.  Do not call reclaimSharedSpiBus()
  // here: that routine deliberately ends SPI, clocks the card, resets the S3
  // pin matrix and attaches SPI again.  Doing all that while the menu task is
  // returning from CC1101/nRF was the remaining reset window in sequences
  // such as Wardriver/Deauth detector -> SubGHz -> Exit.  A later storage or
  // radio entry is the correct place to perform a deterministic full reclaim.
  // At exit we only make every possible slave electrically inactive.
  sdReleaseOtherChipSelects();
#if defined(SD_CS)
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);
#endif
#if defined(CC1101_CS)
  pinMode(CC1101_CS, OUTPUT);
  digitalWrite(CC1101_CS, HIGH);
#endif
#if defined(PN532_SS)
  pinMode(PN532_SS, OUTPUT);
  digitalWrite(PN532_SS, HIGH);
#endif
#if defined(CSN_PIN_1)
  pinMode(CSN_PIN_1, OUTPUT);
  digitalWrite(CSN_PIN_1, HIGH);
#endif
#if defined(CSN_PIN_2)
  pinMode(CSN_PIN_2, OUTPUT);
  digitalWrite(CSN_PIN_2, HIGH);
#endif
#if defined(CSN_PIN_3)
  if (nrfIrHardwareAvailable()) {
    pinMode(CSN_PIN_3, INPUT_PULLUP);
  } else {
    pinMode(CSN_PIN_3, OUTPUT);
    digitalWrite(CSN_PIN_3, HIGH);
  }
#endif
#if defined(CE_PIN_1)
  pinMode(CE_PIN_1, OUTPUT);
  digitalWrite(CE_PIN_1, LOW);
#endif
#if defined(CE_PIN_2)
  pinMode(CE_PIN_2, OUTPUT);
  digitalWrite(CE_PIN_2, LOW);
#endif
#if defined(CE_PIN_3)
  pinMode(CE_PIN_3, OUTPUT);
  digitalWrite(CE_PIN_3, LOW);
#endif

  // Normally reclaimSharedSpiBus() already unmounted FAT, so the bus remains
  // radio-bound and the next storage owner must bind it. Jamming Detector is
  // the deliberate exception: it can restore SD once to flush its RAM queue
  // before reaching this common exit. In that case do not lie about the bus
  // state and do not force a later SPI.end() underneath a live FAT mount.
  s_storageSpiBound = s_sdFsMounted;
  if (!s_sdFsMounted) s_sdParkedForTransition = true;
  s_sdHealthFailures = 0;
  s_sharedSpiExclusive = false;
  requestStatusBarRedraw();
  Serial.println(F("[spi] passive radio release; full reclaim deferred"));
}

void loading(int frameDelay, uint16_t color, int16_t x, int16_t y, int repeats, bool center) {
  int16_t bitmapWidth = 100;
  int16_t bitmapHeight = 120;
  int16_t logoX = x;
  int16_t logoY = y;

  if (center) {
    int16_t screenWidth = tft.width();
    int16_t screenHeight = tft.height();
    logoX = (screenWidth - bitmapWidth) / 2;
    logoY = (screenHeight - bitmapHeight) / 2;
  }

  const unsigned char* bitmaps[] = {
    bitmap_icon_skull_loading_1,
    bitmap_icon_skull_loading_2,
    bitmap_icon_skull_loading_3,
    bitmap_icon_skull_loading_4,
    bitmap_icon_skull_loading_5,
    bitmap_icon_skull_loading_6,
    bitmap_icon_skull_loading_7,
    bitmap_icon_skull_loading_8,
    bitmap_icon_skull_loading_9,
    bitmap_icon_skull_loading_10
  };
  const int numFrames = 10;

  for (int r = 0; r < repeats; r++) {
    for (int i = 0; i < numFrames; i++) {
      tft.fillRect(logoX, logoY, bitmapWidth, bitmapHeight, TFT_BLACK);
      tft.drawBitmap(logoX, logoY, bitmaps[i], bitmapWidth, bitmapHeight, color);
      delay(frameDelay);
    }
  }
}

void displayLogo(uint16_t color, int displayTime) {
  // NÁVRH 01 Boot screen (ESP32-DIV-Design-01.pdf 009):
  // Midnight slate backdrop with subtle wave contours, cyan-to-mint split
  // chromatic lock of the compact 9.6 KiB 1-bit MK SIGNAL artwork, and crisp
  // "DIV 2.1 by MK SIGNAL" product subtitle.
  const uint16_t bootBg = BG_Dark;
  const uint16_t topCol = D01_BLUE;
  const uint16_t botCol = (color == MK_SIGNAL_GREEN) ? D01_MINT : color;
  constexpr int16_t kSplitY = 148;

  auto drawBootWaves = [&]() {
    static const int8_t kWave[16] = {0, 3, 5, 7, 8, 7, 5, 3, 0, -3, -5, -7, -8, -7, -5, -3};
    for (int16_t band = 0; band < 6; ++band) {
      const int16_t baseY = 40 + band * 48;
      int16_t px = 0, py = baseY + kWave[(band * 3) & 15];
      for (int16_t x = 16; x <= 240; x += 16) {
        const int16_t ny = baseY + kWave[((x >> 4) + band * 3) & 15];
        tft.drawLine(px, py, x, ny, MOTIF_Dark);
        px = x; py = ny;
      }
    }
  };

  auto drawSplitMask = [&](int16_t x) {
    tft.setViewport(0, 0, MK_SIGNAL_BOOT_WIDTH, kSplitY, false);
    tft.drawBitmap(x, 0, mk_signal_boot_mask, MK_SIGNAL_BOOT_WIDTH,
                   MK_SIGNAL_BOOT_HEIGHT, topCol);
    tft.resetViewport();
    tft.setViewport(0, kSplitY, MK_SIGNAL_BOOT_WIDTH,
                    MK_SIGNAL_BOOT_HEIGHT - kSplitY, false);
    tft.drawBitmap(x, 0, mk_signal_boot_mask, MK_SIGNAL_BOOT_WIDTH,
                   MK_SIGNAL_BOOT_HEIGHT, botCol);
    tft.resetViewport();
  };

  auto drawSlice = [&](int16_t y, int16_t h, int16_t x, uint16_t c,
                       bool clearFirst) {
    if (y < 0 || y >= MK_SIGNAL_BOOT_HEIGHT || h <= 0) return;
    if (y + h > MK_SIGNAL_BOOT_HEIGHT) h = MK_SIGNAL_BOOT_HEIGHT - y;
    tft.setViewport(0, y, MK_SIGNAL_BOOT_WIDTH, h, false);
    if (clearFirst) tft.fillRect(0, y, MK_SIGNAL_BOOT_WIDTH, h, bootBg);
    tft.drawBitmap(x, 0, mk_signal_boot_mask, MK_SIGNAL_BOOT_WIDTH,
                   MK_SIGNAL_BOOT_HEIGHT, c);
    tft.resetViewport();
  };

  tft.fillScreen(bootBg);

  static const int8_t leftGhost[]  = {-5, 4, -3, 3, -2, 1};
  static const int8_t rightGhost[] = { 4,-5,  3,-3,  2,-1};
  for (uint8_t i = 0; i < 6; ++i) {
    tft.fillScreen(bootBg);
    tft.drawBitmap(leftGhost[i], 0, mk_signal_boot_mask,
                   MK_SIGNAL_BOOT_WIDTH, MK_SIGNAL_BOOT_HEIGHT, D01_VIOLET);
    tft.drawBitmap(rightGhost[i], 0, mk_signal_boot_mask,
                   MK_SIGNAL_BOOT_WIDTH, MK_SIGNAL_BOOT_HEIGHT, D01_BLUE);
    if (i >= 2) drawSplitMask((i & 1u) ? 1 : 0);
    const int16_t tearY = 42 + ((i * 47) % 188);
    drawSlice(tearY, 5 + (i % 3), (i & 1u) ? -7 : 7, TEXT_Dark, true);
    delay(52);
  }

  tft.fillScreen(bootBg);
  drawBootWaves();
  for (int16_t y = 0; y < MK_SIGNAL_BOOT_HEIGHT; y += 16) {
    drawSlice(y, 16, 0, (y < kSplitY) ? topCol : botCol, false);
    if (y + 16 < MK_SIGNAL_BOOT_HEIGHT) {
      tft.drawFastHLine(0, y + 15, MK_SIGNAL_BOOT_WIDTH, LINE_Dark);
    }
    delay(9);
  }

  static const int16_t tearY[] = {58, 104, 151, 199, 232};
  static const int8_t tearX[] = {6, -8, 5, -5, 3};
  for (uint8_t i = 0; i < 5; ++i) {
    drawSlice(tearY[i], 7 + (i & 1u) * 3, tearX[i],
              (i & 1u) ? D01_BLUE : D01_MINT, true);
    delay(34);
    drawSlice(tearY[i], 7 + (i & 1u) * 3, 0,
              (tearY[i] < kSplitY) ? topCol : botCol, true);
  }

  tft.fillScreen(bootBg);
  drawBootWaves();
  drawSplitMask(0);

  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TEXT_Dark, bootBg);
  tft.setTextFont(2);
  tft.setTextSize(1);
  tft.drawString("DIV 2.1 by MK SIGNAL", tft.width() / 2, 286);
  tft.fillRoundRect(56, 302, 128, 2, 1, botCol);
  delay(70);
  tft.fillRoundRect(56, 302, 128, 2, 1, bootBg);
  delay(45);
  tft.fillRoundRect(56, 302, 128, 2, 1, botCol);
  tft.setTextDatum(TL_DATUM);

  Serial.println("==================================");
  Serial.println(ESP32DIV_NAME);
  Serial.print("Version: "); Serial.println(ESP32DIV_VERSION);
  Serial.println(ESP32DIV_TARGET);
  Serial.println("==================================");

  delay(displayTime);
}

namespace Terminal {

#define TEXT_HEIGHT 16
#define BOT_FIXED_AREA 0
#define TOP_FIXED_AREA 86
#define DISPLAY_WIDTH 240
#define DISPLAY_HEIGHT 320
#define SCREEN_WIDTH 240
#define SCREENHEIGHT 320

static bool uiDrawn = false;

uint16_t yStart = TOP_FIXED_AREA;
uint16_t yArea = DISPLAY_HEIGHT - TOP_FIXED_AREA - BOT_FIXED_AREA;
uint16_t yDraw = DISPLAY_HEIGHT - BOT_FIXED_AREA - TEXT_HEIGHT;

uint16_t xPos = 0;

byte data = 0;

boolean change_colour = 1;
boolean selected = 1;
boolean terminalActive = true;

int blank[19];

long baudRates[] = {9600, 19200, 38400, 57600, 115200};
byte baudIndex = 0;

static int terminalContentBottom() {
  return featureHasTouchNavBar() ? (int)touchNavContentBottomY() : DISPLAY_HEIGHT;
}

static int terminalBotFixedArea() {
  const int bottom = terminalContentBottom();
  return (bottom < DISPLAY_HEIGHT) ? (DISPLAY_HEIGHT - bottom) : BOT_FIXED_AREA;
}

static void terminalUpdateNavLabels() {
  if (!featureHasTouchNavBar()) {
    return;
  }
  setTouchNavLabels("Exit", nullptr, terminalActive ? "Pause" : "Active", nullptr, "Baud");
  redrawTouchButtonBar();
}

static void drawTerminalHeaderBanner(bool active, long baud) {
  // NÁVRH 01 Serial Terminal header strip (ESP32-DIV-Design-01.pdf 013, 035).
  tft.fillRect(0, 38, DISPLAY_WIDTH, 22, UI_FG);
  tft.drawFastHLine(0, 38, DISPLAY_WIDTH, UI_LINE);
  tft.drawFastHLine(0, 59, DISPLAY_WIDTH, UI_LINE);
  tft.fillCircle(12, 49, 3, active ? UI_OK : D01_AMBER);
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(UI_TEXT, UI_FG);
  tft.drawString(tr("Serial Monitor"), 21, 49, 2);
  char bbuf[24];
  snprintf(bbuf, sizeof(bbuf), "%ld bd", baud);
  tft.setTextDatum(MR_DATUM);
  tft.setTextColor(D01_BLUE, UI_FG);
  tft.drawString(bbuf, DISPLAY_WIDTH - 10, 49, 1);
  tft.setTextDatum(TL_DATUM);
}

static void terminalCycleBaud() {
  if (terminalActive) {
    terminalActive = false;
    drawTerminalHeaderBanner(false, baudRates[baudIndex]);
    terminalUpdateNavLabels();
    return;
  }
  baudIndex = (baudIndex + 1) % 5;
  Serial.end();
  delay(100);
  Serial.begin(baudRates[baudIndex]);
  drawTerminalHeaderBanner(false, baudRates[baudIndex]);
  delay(10);
}

static void terminalSetActive(bool active) {
  terminalActive = active;
  delay(10);
  drawTerminalHeaderBanner(active, baudRates[baudIndex]);
  terminalUpdateNavLabels();
}

static void terminalHandleNavButtons() {
  if (!featureHasTouchNavBar()) {
    return;
  }
  if (isTouchNavButtonPressedEdge(BTN_LEFT)) {
    feature_exit_requested = true;
    return;
  }
  if (isTouchNavButtonPressedEdge(BTN_RIGHT)) {
    terminalCycleBaud();
    return;
  }
  if (isTouchNavButtonPressedEdge(BTN_SELECT)) {
    terminalSetActive(!terminalActive);
  }
}

void runUI() {

    #define STATUS_BAR_Y_OFFSET 20
    #define STATUS_BAR_HEIGHT 20
    #define ICON_SIZE 16
    #define ICON_NUM 3

    static int iconX[ICON_NUM] = {210, 170, 10};
    static int iconY = STATUS_BAR_Y_OFFSET;

    static const unsigned char* icons[ICON_NUM] = {
        bitmap_icon_sort_up_plus,
        bitmap_icon_power,
        bitmap_icon_go_back
    };

    if (!uiDrawn) {
        tft.fillRect(0, STATUS_BAR_Y_OFFSET, SCREEN_WIDTH, 18, UI_LABLE);
        for (int i = 0; i < ICON_NUM; i++) {
            if (icons[i] != NULL) {
                const uint16_t ic = (i == 1) ? UI_OK : ((i == 0) ? D01_BLUE : UI_ACCENT);
                drawToolbarIcon(iconX[i], iconY - 1, icons[i], ic);
            }
        }
        drawTerminalHeaderBanner(terminalActive, baudRates[baudIndex]);
        uiDrawn = true;
    }

    static unsigned long lastAnimationTime = 0;
    static int animationState = 0;
    static int activeIcon = -1;

    if (animationState > 0 && millis() - lastAnimationTime >= TOOLBAR_ANIMATION_MS) {
        if (animationState == 1) {
            drawToolbarIcon(iconX[activeIcon], iconY, icons[activeIcon], TFT_WHITE);
            animationState = 2;

            switch (activeIcon) {
                case 0:
                  if (terminalActive) {
                    terminalActive = false;
                    drawTerminalHeaderBanner(false, baudRates[baudIndex]);
                  } else {
                    baudIndex = (baudIndex + 1) % 5;
                    Serial.end();
                    delay(100);
                    Serial.begin(baudRates[baudIndex]);
                    drawTerminalHeaderBanner(false, baudRates[baudIndex]);
                    delay(10);
                  }
                  break;
                case 1:
                    delay(10);
                    terminalActive = true;
                    drawTerminalHeaderBanner(true, baudRates[baudIndex]);
                    break;

                case 2:
                    feature_exit_requested = true;
                    break;
            }
        } else if (animationState == 2) {
            animationState = 0;
            activeIcon = -1;
        }
        lastAnimationTime = millis();
    }

    static unsigned long lastTouchCheck = 0;
    const unsigned long touchCheckInterval = 50;

    if (millis() - lastTouchCheck >= touchCheckInterval) {
        int x, y;
        if (!featureHasTouchNavBar() && feature_active && readTouchXY(x, y)) {
            if (toolbarIconHitY(y, iconY)) {
                for (int i = 0; i < ICON_NUM; i++) {
                    if (toolbarIconHitX(x, iconX[i])) {
                        if (icons[i] != NULL && animationState == 0) {
                            drawToolbarIcon(iconX[i], iconY, icons[i], TFT_BLACK);
                            animationState = 1;
                            activeIcon = i;
                            lastAnimationTime = millis();
                        }
                        break;
                    }
                }
            }
        }
        lastTouchCheck = millis();
    }
}

void scrollAddress(uint16_t vsp) {
  tft.writecommand(ILI9341_VSCRSADD);
  tft.writedata(vsp >> 8);
  tft.writedata(vsp);
}

int scroll_line() {
  int yTemp = yStart;
  tft.fillRect(0, yStart, blank[(yStart - TOP_FIXED_AREA) / TEXT_HEIGHT], TEXT_HEIGHT, UI_BG);

  yStart += TEXT_HEIGHT;
  const int scrollLimit = DISPLAY_HEIGHT - terminalBotFixedArea();
  if (yStart >= scrollLimit) {
    yStart = TOP_FIXED_AREA + (yStart - scrollLimit);
  }
  scrollAddress(yStart);
  delay(1);
  return yTemp;
}

void setupScrollArea(uint16_t tfa, uint16_t bfa) {
  tft.writecommand(ILI9341_VSCRDEF);
  tft.writedata(tfa >> 8);
  tft.writedata(tfa);
  tft.writedata((DISPLAY_HEIGHT - tfa - bfa) >> 8);
  tft.writedata(DISPLAY_HEIGHT - tfa - bfa);
  tft.writedata(bfa >> 8);
  tft.writedata(bfa);
}

void terminalSetup() {

  setupTouchscreen();
  tft.fillScreen(UI_BG);
  drawTerminalHeaderBanner(terminalActive, baudRates[baudIndex]);
  tft.setTextColor(UI_ACCENT, UI_BG);

  float currentBatteryVoltage = readBatteryVoltage();

  drawStatusBar(currentBatteryVoltage, true);

  uiDrawn = false;

  Serial.begin(baudRates[baudIndex]);

  const int bfa = terminalBotFixedArea();
  yArea = DISPLAY_HEIGHT - TOP_FIXED_AREA - bfa;
  yDraw = DISPLAY_HEIGHT - bfa - TEXT_HEIGHT;
  setupScrollArea(TOP_FIXED_AREA, bfa);

  for (byte i = 0; i < 19; i++) blank[i] = 0;

  terminalUpdateNavLabels();
}

void terminalLoop() {

  updateStatusBar();
  if (featureHasTouchNavBar()) {
    maintainTouchNavBar();
  }
  terminalHandleNavButtons();
  runUI();

  if (terminalActive) {
    byte charCount = 0;
    while (Serial.available() && charCount < 10) {
      data = Serial.read();
      if (data == '\r' || xPos > 231) {
        xPos = 0;
        yDraw = scroll_line();
      }
      if (data > 31 && data < 128) {
        xPos += tft.drawChar(data, xPos, yDraw, 2);
        blank[(18 + (yStart - TOP_FIXED_AREA) / TEXT_HEIGHT) % 19] = xPos;
      }
      charCount++;
      }
    }
  }
}

/* Four WS2812B devices on the DIV 2.1 main board, DIN through R12 from IO1. */
static Adafruit_NeoPixel s_neopixels(NEOPIXEL_NUM, NEOPIXEL_PIN, NEO_GRB + NEO_KHZ800);
static bool s_neopixelsReady = false;
static SemaphoreHandle_t s_neopixelMutex = nullptr;
static TaskHandle_t s_featureFeedbackTask = nullptr;
static volatile FeatureFeedbackKind s_featureFeedbackKind = FeatureFeedbackKind::Radio24;
static volatile uint8_t s_featureFeedbackPattern = 0;
static volatile bool s_featureFeedbackArmed = false;
static volatile uint32_t s_featureFeedbackArmedAt = 0;
static volatile uint32_t s_featureFeedbackOverrideUntil = 0;

static bool neopixelTake(TickType_t wait = pdMS_TO_TICKS(15)) {
  return !s_neopixelMutex || xSemaphoreTake(s_neopixelMutex, wait) == pdTRUE;
}

static void neopixelGive() {
  if (s_neopixelMutex) xSemaphoreGive(s_neopixelMutex);
}

static void featureFeedbackTaskMain(void*) {
  uint8_t phase = 0;
  bool restoredIdle = false;
  for (;;) {
    const uint32_t now = millis();
    if (s_featureFeedbackArmed && !feature_active &&
        (uint32_t)(now - s_featureFeedbackArmedAt) > 900u) {
      s_featureFeedbackArmed = false;
    }

    if (!s_featureFeedbackArmed || !settings().neopixelEnabled) {
      if (!restoredIdle && s_neopixelsReady && settings().neopixelEnabled) {
        restoredIdle = true;
        neopixelShowAccentIdle();
      }
      vTaskDelay(pdMS_TO_TICKS(120));
      continue;
    }

    restoredIdle = false;
    if ((int32_t)(now - s_featureFeedbackOverrideUntil) < 0) {
      vTaskDelay(pdMS_TO_TICKS(80));
      continue;
    }

    uint8_t r = 20, g = 180, b = 220;
    switch (s_featureFeedbackKind) {
      case FeatureFeedbackKind::WiFi:      r = 255; g = 150; b = 0; break;
      case FeatureFeedbackKind::Bluetooth: r = 40;  g = 80;  b = 255; break;
      case FeatureFeedbackKind::SubGhz:    r = 255; g = 25;  b = 75; break;
      case FeatureFeedbackKind::Nfc:       r = 175; g = 35;  b = 255; break;
      case FeatureFeedbackKind::Ir:        r = 255; g = 45;  b = 5; break;
      case FeatureFeedbackKind::Gps:       r = 0;   g = 220; b = 120; break;
      case FeatureFeedbackKind::Radio24:
      default:                             r = 0;   g = 200; b = 230; break;
    }

    if (s_neopixelsReady && neopixelTake()) {
      s_neopixels.clear();
      const uint8_t pattern = s_featureFeedbackPattern & 7u;
      if (pattern == 0u) {
        const uint8_t head = phase % NEOPIXEL_NUM;
        const uint8_t tail = (head + NEOPIXEL_NUM - 1u) % NEOPIXEL_NUM;
        s_neopixels.setPixelColor(head, s_neopixels.Color(r, g, b));
        s_neopixels.setPixelColor(tail, s_neopixels.Color(r / 5u, g / 5u, b / 5u));
      } else if (pattern == 1u) {
        const uint8_t wave = phase & 7u;
        const uint8_t scale = wave < 4u ? (uint8_t)(35u + wave * 55u)
                                       : (uint8_t)(35u + (7u - wave) * 55u);
        const uint32_t c = s_neopixels.Color(
            (uint8_t)((uint16_t)r * scale / 255u),
            (uint8_t)((uint16_t)g * scale / 255u),
            (uint8_t)((uint16_t)b * scale / 255u));
        for (uint8_t i = 0; i < NEOPIXEL_NUM; ++i) s_neopixels.setPixelColor(i, c);
      } else if (pattern == 2u) {
        static const uint8_t bounce[] = {0, 1, 2, 3, 2, 1};
        const uint8_t head = bounce[phase % 6u];
        s_neopixels.setPixelColor(head, s_neopixels.Color(r, g, b));
      } else if (pattern == 3u) {
        const bool pair = (phase & 1u) != 0u;
        const uint32_t bright = s_neopixels.Color(r, g, b);
        const uint32_t dim = s_neopixels.Color(r / 7u, g / 7u, b / 7u);
        for (uint8_t i = 0; i < NEOPIXEL_NUM; ++i) {
          s_neopixels.setPixelColor(i, ((i & 1u) == pair) ? bright : dim);
        }
      } else if (pattern == 4u) {
        const uint8_t head = (NEOPIXEL_NUM - 1u) - (phase % NEOPIXEL_NUM);
        const uint8_t tail = (head + 1u) % NEOPIXEL_NUM;
        s_neopixels.setPixelColor(head, s_neopixels.Color(r, g, b));
        s_neopixels.setPixelColor(tail, s_neopixels.Color(r / 4u, g / 4u, b / 4u));
      } else if (pattern == 5u) {
        const uint8_t step = phase % 3u;
        const uint8_t left = step < 2u ? step : 1u;
        const uint8_t right = (NEOPIXEL_NUM - 1u) - left;
        const uint32_t c = s_neopixels.Color(r, g, b);
        s_neopixels.setPixelColor(left, c);
        s_neopixels.setPixelColor(right, c);
      } else if (pattern == 6u) {
        const uint8_t sweep = phase % (NEOPIXEL_NUM * 2u);
        const uint8_t lit = sweep < NEOPIXEL_NUM
                                ? (uint8_t)(sweep + 1u)
                                : (uint8_t)(NEOPIXEL_NUM * 2u - sweep - 1u);
        const uint32_t c = s_neopixels.Color(r, g, b);
        for (uint8_t i = 0; i < lit; ++i) s_neopixels.setPixelColor(i, c);
      } else {
        const bool on = (phase & 1u) == 0u;
        const uint32_t c = on ? s_neopixels.Color(r, g, b)
                              : s_neopixels.Color(r / 12u, g / 12u, b / 12u);
        for (uint8_t i = 0; i < NEOPIXEL_NUM; ++i) s_neopixels.setPixelColor(i, c);
      }
      s_neopixels.show();
      neopixelGive();
    }
    ++phase;
    vTaskDelay(pdMS_TO_TICKS(135));
  }
}

void neopixelInit() {
  if (s_neopixelsReady) return;
  if (!s_neopixelMutex) s_neopixelMutex = xSemaphoreCreateMutex();
  s_neopixels.begin();
  s_neopixels.setBrightness(NEOPIXEL_BRIGHT_MAX);
  s_neopixels.clear();
  s_neopixels.show();
  s_neopixelsReady = true;
  if (!s_featureFeedbackTask) {
    xTaskCreatePinnedToCore(featureFeedbackTaskMain, "feature-led", 2048,
                            nullptr, 1, &s_featureFeedbackTask, 0);
  }
  Serial.printf("[led] %u WS2812B ready on GPIO%u\n", NEOPIXEL_NUM, NEOPIXEL_PIN);
}

void neopixelClear() {
  if (!s_neopixelsReady) return;
  if (!neopixelTake()) return;
  s_neopixels.clear();
  s_neopixels.show();
  neopixelGive();
}

void neopixelApplySettings() {
  neopixelInit();
  s_neopixels.setBrightness(NEOPIXEL_BRIGHT_MAX);
  if (!settings().neopixelEnabled) neopixelClear();
  else neopixelShowAccentIdle();
}

void neopixelShowSignalStrength(uint8_t pct) {
  if (!s_neopixelsReady || !settings().neopixelEnabled) return;
  s_featureFeedbackOverrideUntil = millis() + 650u;
  if (!neopixelTake()) return;
  pct = constrain(pct, 0, 100);
  const uint8_t lit = pct == 0 ? 0 : (uint8_t)(((pct - 1) / 25) + 1);
  uint8_t r = 255;
  uint8_t g = 0;
  if (pct <= 50) {
    g = (uint8_t)((uint16_t)pct * 255u / 50u);
  } else {
    r = (uint8_t)((uint16_t)(100u - pct) * 255u / 50u);
    g = 255;
  }
  for (uint8_t i = 0; i < NEOPIXEL_NUM; ++i) {
    s_neopixels.setPixelColor(i, i < lit ? s_neopixels.Color(r, g, 0) : 0);
  }
  s_neopixels.show();
  neopixelGive();
}

void neopixelShowBatteryStatus() {
  if (!s_neopixelsReady || !settings().neopixelEnabled) return;
  const int pct = readBatteryPercent();
  if (pct < 0) {
    // USB-only or gauge unavailable: a single dim blue pixel says that the
    // option is enabled without pretending to know the battery percentage.
    neopixelShowProgressColor(25, 0, 90, 180);
    return;
  }
  if (pct <= 20) {
    neopixelShowProgressColor((uint8_t)pct, 255, 25, 0);
  } else if (pct <= 50) {
    neopixelShowProgressColor((uint8_t)pct, 255, 150, 0);
  } else {
    neopixelShowProgressColor((uint8_t)pct, 0, 210, 70);
  }
}

void neopixelShowAccentIdle() {
  if (!s_neopixelsReady || !settings().neopixelEnabled) return;
  const uint16_t c565 = accentColor565(settings().accentColor);
  const uint8_t r = (uint8_t)(((c565 >> 11) & 0x1Fu) * 255u / 31u);
  const uint8_t g = (uint8_t)(((c565 >> 5) & 0x3Fu) * 255u / 63u);
  const uint8_t b = (uint8_t)((c565 & 0x1Fu) * 255u / 31u);
  if (!neopixelTake()) return;
  const uint32_t idle = s_neopixels.Color(r / 5u, g / 5u, b / 5u);
  for (uint8_t i = 0; i < NEOPIXEL_NUM; ++i) {
    s_neopixels.setPixelColor(i, idle);
  }
  s_neopixels.show();
  neopixelGive();
}

void neopixelShowProgressColor(uint8_t pct, uint8_t r, uint8_t g, uint8_t b) {
  if (!s_neopixelsReady || !settings().neopixelEnabled) return;
  s_featureFeedbackOverrideUntil = millis() + 650u;
  if (!neopixelTake()) return;
  pct = constrain(pct, 0, 100);
  const uint8_t lit = pct == 0 ? 0 : (uint8_t)(((pct - 1) / 25) + 1);
  const uint16_t scale = 90u + ((uint16_t)pct * 165u / 100u);
  for (uint8_t i = 0; i < NEOPIXEL_NUM; ++i) {
    if (i < lit) {
      s_neopixels.setPixelColor(i, s_neopixels.Color(
          (uint8_t)((uint16_t)r * scale / 255u),
          (uint8_t)((uint16_t)g * scale / 255u),
          (uint8_t)((uint16_t)b * scale / 255u)));
    } else {
      s_neopixels.setPixelColor(i, 0);
    }
  }
  s_neopixels.show();
  neopixelGive();
}

void neopixelShowActivityColor(uint8_t r, uint8_t g, uint8_t b, bool pulse) {
  if (!s_neopixelsReady || !settings().neopixelEnabled) return;
  s_featureFeedbackOverrideUntil = millis() + 650u;
  if (!neopixelTake()) return;
  const uint8_t scale = pulse ? 255 : 72;
  const uint32_t color = s_neopixels.Color(
      (uint8_t)((uint16_t)r * scale / 255u),
      (uint8_t)((uint16_t)g * scale / 255u),
      (uint8_t)((uint16_t)b * scale / 255u));
  for (uint8_t i = 0; i < NEOPIXEL_NUM; ++i) s_neopixels.setPixelColor(i, color);
  s_neopixels.show();
  neopixelGive();
}

void featureStartCue(FeatureFeedbackKind kind, uint8_t patternId) {
  // Every interactive RF/NFC/GPS feature is a foreground bus owner.  Stop all
  // optional background producers here as a final, central lifecycle fence in
  // addition to the feature-specific setup calls.  This prevents a newly added
  // screen from accidentally leaving Wardriver/Wi-Fi/BLE workers alive while it
  // remaps shared GPIO or SPI pins.
  pauseBackgroundRadioTasks();
  s_featureFeedbackKind = kind;
  s_featureFeedbackPattern = patternId;
  s_featureFeedbackArmedAt = millis();
  s_featureFeedbackArmed = true;
  const bool nfc = kind == FeatureFeedbackKind::Nfc;
  // LED animation is produced exclusively by featureFeedbackTaskMain().
  // Keeping this entry point free of delay()/show() calls is important: many
  // callers own SPI, SD, Wi-Fi or NFC resources while entering the feature.
  soundBeep(nfc ? 2250 : 2950, 52);
}

void featureFeedbackStop() {
  s_featureFeedbackArmed = false;
  s_featureFeedbackOverrideUntil = 0;
}

namespace {
constexpr uint8_t kBuzzerLedcChannel = 7;
constexpr uint8_t kBuzzerSigmaDeltaChannel = 0;
enum class SoundMode : uint8_t { Idle, Tone, Pcm };
volatile SoundMode s_soundMode = SoundMode::Idle;
uint32_t s_buzzerOffAtMs = 0;
esp_timer_handle_t s_pcmTimer = nullptr;
const uint8_t* s_pcmData = nullptr;
volatile size_t s_pcmSampleIndex = 0;
size_t s_pcmSampleCount = 0;
volatile bool s_pcmFinished = false;

void pcmTimerCallback(void*) {
  if (s_soundMode != SoundMode::Pcm || !s_pcmData) return;
  const size_t index = s_pcmSampleIndex;
  if (index >= s_pcmSampleCount) {
    sigmaDeltaWrite(kBuzzerSigmaDeltaChannel, 128);
    s_pcmFinished = true;
    return;
  }
  const uint8_t packed = pgm_read_byte(s_pcmData + (index >> 1));
  const uint8_t nibble = (index & 1u) ? (packed & 0x0Fu) : (packed >> 4);
  // The speech assets deliberately retain headroom. Expand the signed sample
  // around the sigma-delta midpoint so the transistor/buzzer receives a much
  // stronger startup signal without changing its DC bias.
  int16_t sample = static_cast<int16_t>(nibble * 17u) - 128;
  sample *= 4;
  if (sample > 127) sample = 127;
  if (sample < -127) sample = -127;
  sigmaDeltaWrite(kBuzzerSigmaDeltaChannel,
                  static_cast<uint8_t>(128 + sample));
  s_pcmSampleIndex = index + 1u;
}

bool ensurePcmTimer() {
  if (s_pcmTimer) return true;
  const esp_timer_create_args_t args = {
      .callback = &pcmTimerCallback,
      .arg = nullptr,
      .dispatch_method = ESP_TIMER_TASK,
      .name = "mk-startup-audio",
      .skip_unhandled_events = true,
  };
  return esp_timer_create(&args, &s_pcmTimer) == ESP_OK;
}
}

void soundStop() {
#if BUZZER_PIN >= 0
  const SoundMode previousMode = s_soundMode;
  s_soundMode = SoundMode::Idle;
  if (previousMode == SoundMode::Tone) {
    ledcWriteTone(kBuzzerLedcChannel, 0);
    ledcWrite(kBuzzerLedcChannel, 0);
    ledcDetachPin(BUZZER_PIN);
  } else if (previousMode == SoundMode::Pcm) {
    if (s_pcmTimer) esp_timer_stop(s_pcmTimer);
    sigmaDeltaWrite(kBuzzerSigmaDeltaChannel, 128);
    sigmaDeltaDetachPin(BUZZER_PIN);
  }
  // GPIO2 also senses the battery divider. Never leave the S8050 base driven.
  pinMode(BUZZER_PIN, INPUT);
#endif
  s_buzzerOffAtMs = 0;
  s_pcmData = nullptr;
  s_pcmSampleIndex = 0;
  s_pcmSampleCount = 0;
  s_pcmFinished = false;
}

void soundBeep(uint16_t frequencyHz, uint16_t durationMs) {
#if BUZZER_PIN >= 0
  if (!settings().soundEnabled || frequencyHz == 0 || durationMs == 0) return;
  soundStop();
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  ledcSetup(kBuzzerLedcChannel, frequencyHz, 8);
  ledcAttachPin(BUZZER_PIN, kBuzzerLedcChannel);
  ledcWriteTone(kBuzzerLedcChannel, frequencyHz);
  s_soundMode = SoundMode::Tone;
  s_buzzerOffAtMs = millis() + durationMs;
  // Feature screens often own the foreground loop and cannot guarantee a
  // soundPoll() call. Make each beep self-contained and always release GPIO2.
  delay(durationMs);
  soundStop();
#else
  (void)frequencyHz;
  (void)durationMs;
#endif
}

static bool soundPlayPcm4(const uint8_t* data, size_t sampleCount,
                          uint32_t sampleRate) {
#if BUZZER_PIN >= 0
  if (!settings().soundEnabled || !data || sampleCount == 0 || sampleRate == 0) return false;
  soundStop();
  if (!ensurePcmTimer()) return false;
  s_pcmData = data;
  s_pcmSampleCount = sampleCount;
  s_pcmSampleIndex = 0;
  s_pcmFinished = false;
  pinMode(BUZZER_PIN, OUTPUT);
  // Sigma-delta converts the compact PCM stream to a one-pin pulse-density
  // waveform. The transistor/buzzer network provides the analogue averaging.
  sigmaDeltaSetup(BUZZER_PIN, kBuzzerSigmaDeltaChannel, 78125);
  sigmaDeltaWrite(kBuzzerSigmaDeltaChannel, 128);
  s_soundMode = SoundMode::Pcm;
  const uint64_t periodUs = max<uint64_t>(50u, 1000000ULL / sampleRate);
  if (esp_timer_start_periodic(s_pcmTimer, periodUs) != ESP_OK) {
    soundStop();
    return false;
  }
  return true;
#else
  (void)data;
  (void)sampleCount;
  (void)sampleRate;
  return false;
#endif
}

void soundPlayStartup() {
  if (!settings().soundEnabled) {
    Serial.println("[sound] startup beeps disabled");
    return;
  }
  soundBeep(2450, 72);
  delay(38);
  soundBeep(3150, 88);
  Serial.printf("[sound] startup double-beep GPIO%d\n", BUZZER_PIN);
}

void soundPoll() {
  if (s_soundMode == SoundMode::Tone) {
    if ((int32_t)(millis() - s_buzzerOffAtMs) >= 0) soundStop();
  } else if (s_soundMode == SoundMode::Pcm && s_pcmFinished) {
    soundStop();
  }
}

namespace AppSettingsUI {

static const int SCREEN_W = 240;
static const int SCREEN_H = 320;
static const int BAR_H    = 20;
static const int TITLE_Y  = BAR_H + 5;
static const int TITLE_H  = 16;
static const int ROW_H    = 29;
static const int GAP_Y    = 2;
static const int PAD_X    = 12;
static const int LABEL_W  = 88;
static const int RADIUS   = 6;

static inline int rowY(int i) { return TITLE_Y + TITLE_H + 4 + i * (ROW_H + GAP_Y); }

struct Rect { int x,y,w,h; };
static inline Rect makeRect(int x,int y,int w,int h){ return {x,y,w,h}; }
static inline void fillRound(const Rect& r, uint16_t c){ tft.fillRoundRect(r.x,r.y,r.w,r.h,RADIUS,c); }
static inline void drawRound(const Rect& r, uint16_t c){ tft.drawRoundRect(r.x,r.y,r.w,r.h,RADIUS,c); }

static uint16_t cardBG, cardEdge, textDim, textStrong, accentSoft, btnBg, btnFg, btnStroke;

static uint16_t blend565(uint16_t a, uint16_t b, uint8_t k ) {
  uint32_t rb = (((a & 0xF81F) * (255-k)) + ((b & 0xF81F) * k)) >> 8;
  uint32_t g  = (((a & 0x07E0) * (255-k)) + ((b & 0x07E0) * k)) >> 8;
  return (rb & 0xF81F) | (g & 0x07E0);
}
static void buildPalette() {

  cardBG     = UI_FG;
  cardEdge   = UI_LINE;
  textDim    = UI_DIM_TEXT;
  textStrong = UI_TEXT;
  accentSoft = UI_ACCENT;

  btnBg      = UI_BG;
  btnFg      = UI_FG;
  btnStroke  = UI_LINE;
}

static int  sel = 0;
static bool dirtySettings = false;
static bool uiDirty = false;
static AppSettings s_entrySnapshot;

static const int N = 7;

static const char* itemLabel(int index) {
  static const char* labels[] = {
      "Brightness", "Theme", "Accent", "NeoPixel", "Sound", "Auto Scan", "Language"};
  return (index >= 0 && index < N) ? labels[index] : "";
}

static uint8_t  last_brightness;
static Theme    last_theme;
static uint8_t  last_accent;
static bool     last_neopixel;
static bool     last_sound;
static bool     last_autoScan;
static UiLanguage last_language;
static int      last_sel;

static bool dragging = false;

static uint32_t lastChangeMs = 0;

static Rect rowRect(int i) { return makeRect(PAD_X, rowY(i), SCREEN_W - PAD_X*2, ROW_H); }
static inline uint16_t rowBgColor(bool selected) { return selected ? UI_FOCUS_BG : UI_BG; }

static void setTitleFont() { tft.setTextFont(2); }
static void setLabelFont() { tft.setTextFont(2); }

static void drawTitle() {
  setTitleFont();
  tft.setTextColor(textStrong, UI.bg);
  tft.setCursor(PAD_X, TITLE_Y);
  tft.print("Settings");
}

static void drawCardStatic(int i, bool selected) {
  Rect r = rowRect(i);
  tft.fillRect(0, r.y, SCREEN_W, r.h, UI_BG);

  const uint16_t rBg = rowBgColor(selected);
  if (selected) {
    tft.fillRoundRect(4, r.y + 1, SCREEN_W - 8, r.h - 2, 5, rBg);
    tft.fillRoundRect(4, r.y + 4, 3, r.h - 8, 1, UI.accent);
  } else {
    tft.drawFastHLine(PAD_X, r.y + r.h - 1, SCREEN_W - PAD_X * 2, UI_LINE);
  }

  setLabelFont();
  tft.setTextColor(selected ? UI.accent : textStrong, rBg);
  int ty = r.y + (r.h / 2 - 8);
  tft.setCursor(r.x, ty);
  tft.print(itemLabel(i));
}

static void wipeBrightnessWidgetArea(bool selected) {
  Rect r = rowRect(0);
  tft.fillRect(r.x + LABEL_W, r.y + 2, r.w - LABEL_W, r.h - 4, rowBgColor(selected));
}
static void wipeThemeWidgetArea(bool selected) {
  Rect r = rowRect(1);
  tft.fillRect(r.x + LABEL_W, r.y + 2, r.w - LABEL_W, r.h - 4, rowBgColor(selected));
}
static void wipeAccentWidgetArea(bool selected) {
  Rect r = rowRect(2);
  tft.fillRect(r.x + LABEL_W, r.y + 2, r.w - LABEL_W, r.h - 4, rowBgColor(selected));
}
static void wipeSwitchWidgetArea(int row, bool selected) {
  Rect r = rowRect(row);
  tft.fillRect(r.x + LABEL_W, r.y + 2, r.w - LABEL_W, r.h - 4, rowBgColor(selected));
}

static Rect rBrightTrack(){
  Rect r = rowRect(0);
  int left  = r.x + LABEL_W + 6;
  int right = r.x + r.w - 34;
  int w     = max(64, right - left);
  return makeRect(left, r.y + (r.h / 2 - 2), w, 4);
}
static Rect rBrightKnob(uint8_t v) {
  Rect tr = rBrightTrack();
  int d = 12;
  int x = tr.x + (int)((uint32_t)v * (tr.w - 2) / 255u) - d / 2;
  int y = tr.y + tr.h / 2 - d / 2;
  return makeRect(x, y, d, d);
}
static void drawBrightnessWidget(uint8_t v, bool selected) {
  // NÁVRH 01 Brightness (002, 026): slim 4px track, hollow ring thumb, plain number.
  tft.startWrite();
  const uint16_t rBg = rowBgColor(selected);
  wipeBrightnessWidgetArea(selected);

  Rect tr = rBrightTrack();
  tft.fillRoundRect(tr.x, tr.y, tr.w, tr.h, 2, UI_LINE);

  int fw = (int)((uint32_t)v * tr.w / 255u);
  if (fw > 0) {
    tft.fillRoundRect(tr.x, tr.y, max(4, fw), tr.h, 2, UI_ACCENT);
  }

  Rect kb = rBrightKnob(v);
  const int cx = kb.x + kb.w / 2;
  const int cy = kb.y + kb.h / 2;
  tft.fillCircle(cx, cy, 5, UI_ACCENT);
  tft.fillCircle(cx, cy, 2, rBg);

  Rect r = rowRect(0);
  char buf[8];
  snprintf(buf, sizeof(buf), "%u", (unsigned)v);
  tft.setTextDatum(MR_DATUM);
  tft.setTextColor(textStrong, rBg);
  tft.drawString(buf, r.x + r.w - 2, r.y + r.h / 2, 2);
  tft.setTextDatum(TL_DATUM);

  tft.endWrite();
}
static void drawBrightness(uint8_t v, bool selected) {
  drawCardStatic(0, selected);
  drawBrightnessWidget(v, selected);
}

static Rect rThemeDark()  {
  Rect r = rowRect(1);
  int right = r.x + r.w - 2;
  int pillW = 48;
  int gap = 6;
  return makeRect(right - pillW * 2 - gap, r.y + 5, pillW, r.h - 10);
}
static Rect rThemeLight() {
  Rect r = rowRect(1);
  int right = r.x + r.w - 2;
  int pillW = 48;
  return makeRect(right - pillW, r.y + 5, pillW, r.h - 10);
}

static void drawThemeWidget(Theme th, bool selected) {
  // NÁVRH 01 Theme (027, 028): dual rounded pills [Dark] [Light].
  tft.startWrite();
  wipeThemeWidgetArea(selected);

  Rect d = rThemeDark();
  Rect l = rThemeLight();
  const bool isDark = (th == Theme::Dark);

  auto drawPill = [&](const Rect& p, const char* lbl, bool active) {
    const uint16_t fill = active ? UI_ACCENT : UI_FG;
    const uint16_t edge = active ? UI_ACCENT : UI_LINE;
    const uint16_t txt  = active ? UI_ON_ACCENT : UI_DIM_TEXT;
    tft.fillRoundRect(p.x, p.y, p.w, p.h, 5, fill);
    tft.drawRoundRect(p.x, p.y, p.w, p.h, 5, edge);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(txt, fill);
    tft.drawString(lbl, p.x + p.w / 2, p.y + p.h / 2, 1);
    tft.setTextDatum(TL_DATUM);
  };

  drawPill(d, "Dark", isDark);
  drawPill(l, "Light", !isDark);

  tft.endWrite();
}
static void drawTheme(Theme th, bool selected) {
  drawCardStatic(1, selected);
  drawThemeWidget(th, selected);
}

static Rect rAccentSwatch() {
  Rect r = rowRect(2);
  int sw = 15;
  int sx = r.x + r.w - sw - 2;
  int sy = r.y + (r.h - sw) / 2;
  return makeRect(sx, sy, sw, sw);
}
static void drawAccentWidget(uint8_t preset, bool selected) {
  tft.startWrite();
  const uint16_t rBg = rowBgColor(selected);
  wipeAccentWidgetArea(selected);

  Rect r = rowRect(2);
  int ty = r.y + (r.h / 2 - 8);

  setLabelFont();
  const char* name = accentPresetName(preset);
  int nameW = (int)tft.textWidth(tr(name));
  Rect sw = rAccentSwatch();
  int nameX = sw.x - 8 - nameW;

  tft.setTextColor(textStrong, rBg);
  tft.setCursor(nameX, ty);
  tft.print(name);

  tft.fillRoundRect(sw.x, sw.y, sw.w, sw.h, 3, accentColor565(preset));
  tft.drawRoundRect(sw.x, sw.y, sw.w, sw.h, 3, cardEdge);

  tft.endWrite();
}
static void drawAccent(uint8_t preset, bool selected) {
  drawCardStatic(2, selected);
  drawAccentWidget(preset, selected);
}

static Rect rSwitchTrack(int row){
  Rect r = rowRect(row);
  const int w = 32;
  const int h = 16;
  int x = r.x + r.w - w - 2;
  int y = r.y + (r.h - h) / 2;
  return makeRect(x, y, w, h);
}
static Rect rSwitchKnob(bool on, int row) {
  Rect tr = rSwitchTrack(row);
  int d = 12;
  int x = on ? (tr.x + tr.w - d - 2) : (tr.x + 2);
  int y = tr.y + (tr.h - d) / 2;
  return makeRect(x, y, d, d);
}
static void drawSwitchWidgetRow(bool on, bool selected, int row) {
  // NÁVRH 01 Toggle switch (030, 031): clamped ON/OFF label + 32x16 rounded pill switch.
  tft.startWrite();
  const uint16_t rBg = rowBgColor(selected);
  wipeSwitchWidgetArea(row, selected);

  Rect r = rowRect(row);
  Rect sw = rSwitchTrack(row);

  // Clamp localized ON/OFF state text so long words (e.g. Greek/Ukrainian) never
  // overlap the left label or paint over the pill switch.
  String stText = String(tr(on ? "ON" : "OFF"));
  const int maxStateW = max(24, (sw.x - 6) - (r.x + LABEL_W + 2));
  while (stText.length() > 1 && (int)tft.rawTextWidth(stText, 1) > maxStateW) {
    int cut = (int)stText.length() - 1;
    while (cut > 0 && (((uint8_t)stText[cut] & 0xC0u) == 0x80u)) --cut;
    stText.remove((unsigned int)cut);
  }
  tft.setTextDatum(MR_DATUM);
  tft.setTextColor(on ? textStrong : UI_DIM_TEXT, rBg);
  tft.drawRawString(stText, sw.x - 6, sw.y + sw.h / 2, 1);
  tft.setTextDatum(TL_DATUM);

  if (on) {
    tft.fillRoundRect(sw.x, sw.y, sw.w, sw.h, 8, UI_ACCENT);
  } else {
    tft.fillRoundRect(sw.x, sw.y, sw.w, sw.h, 8, UI_FG);
    tft.drawRoundRect(sw.x, sw.y, sw.w, sw.h, 8, UI_LINE);
  }

  Rect kb = rSwitchKnob(on, row);
  const uint16_t knobCol = on ? TFT_WHITE : UI_DIM_TEXT;
  tft.fillCircle(kb.x + kb.w / 2, kb.y + kb.h / 2, 5, knobCol);

  tft.endWrite();
}
static void drawSwitchRow(bool on, bool selected, int row) {
  drawCardStatic(row, selected);
  drawSwitchWidgetRow(on, selected, row);
}

static void drawNeoPixel(bool on, bool selected) { drawSwitchRow(on, selected, 3); }
static void drawSound(bool on, bool selected) { drawSwitchRow(on, selected, 4); }
static void drawAutoScan(bool on, bool selected) { drawSwitchRow(on, selected, 5); }

static void drawLanguageWidget(UiLanguage language, bool selected) {
  // NÁVRH 01 Language row (002): right-aligned accent-colored native language name.
  Rect r = rowRect(6);
  const uint16_t rBg = rowBgColor(selected);
  wipeSwitchWidgetArea(6, selected);
  tft.setTextDatum(MR_DATUM);
  tft.setTextColor(UI_ACCENT, rBg);
  tft.drawString(uiLanguageName(language), r.x + r.w - 2, r.y + r.h / 2, 2);
  tft.setTextDatum(TL_DATUM);
}

static void drawLanguage(UiLanguage language, bool selected) {
  drawCardStatic(6, selected);
  drawLanguageWidget(language, selected);
}

static Rect backRect(){
  int h = tft.height();
  int bwTotal = SCREEN_W - PAD_X*2;
  int bh = 26;
  int bx = PAD_X;
  int by = h - bh - 6;
  const int gap = 8;
  int bw = (bwTotal - gap) / 2;
  return makeRect(bx, by, bw, bh);
}
static Rect saveRect(){
  Rect b = backRect();
  const int gap = 8;
  return makeRect(b.x + b.w + gap, b.y, b.w, b.h);
}
static void drawFooterButton(const Rect& b, const char* label, uint16_t body, uint16_t edge){

  FeatureUI::ButtonStyle style =
    (body == UI.accent) ? FeatureUI::ButtonStyle::Primary : FeatureUI::ButtonStyle::Secondary;
  FeatureUI::drawButtonRect(b.x, b.y, b.w, b.h, label, style);
}
static void footerToast(const char* msg, uint16_t color){
  Rect b = backRect();
  int y = b.y - 17;
  int h = 14;
  tft.fillRect(PAD_X, y, SCREEN_W - PAD_X*2, h, UI_BG);
  tft.setTextColor(color, UI_BG);
  tft.setTextFont(1);
  tft.setTextSize(1);
  tft.setCursor(PAD_X, y + 3);
  tft.print(msg);
}
static void drawFooter(bool backPressed=false, bool savePressed=false){
  Rect b = backRect();
  Rect s = saveRect();

  int clearX = PAD_X - 2;
  int clearW = SCREEN_W - (PAD_X*2) + 4;
  tft.fillRect(clearX, b.y-2, clearW, b.h+4, UI.bg);

  FeatureUI::drawButtonRect(b.x, b.y, b.w, b.h, "Back",
                            backPressed ? FeatureUI::ButtonStyle::Primary : FeatureUI::ButtonStyle::Secondary);

  FeatureUI::drawButtonRect(s.x, s.y, s.w, s.h, "Save",
                            FeatureUI::ButtonStyle::Primary);
}
static bool touchInRect(const Rect& r, int x, int y) {
  return (x>=r.x && x<=r.x+r.w && y>=r.y && y<=r.y+r.h);
}

static void drawAll() {
  tft.fillScreen(UI_BG);
  buildPalette();

  drawStatusBar(currentBatteryVoltage, true);
  setTitleFont();
  drawTitle();

  auto& s = settings();
  drawBrightness(s.brightness, sel==0);
  drawTheme(s.theme, sel==1);
  drawAccent(s.accentColor, sel==2);
  drawNeoPixel(s.neopixelEnabled, sel==3);
  drawSound(s.soundEnabled, sel==4);
  bool autoScan = (s.autoWifiScan || s.autoBleScan);
  drawAutoScan(autoScan, sel==5);
  drawLanguage(s.language, sel==6);

  drawFooter(false, false);

  last_sel        = sel;
  last_brightness = s.brightness;
  last_theme      = s.theme;
  last_accent     = s.accentColor;
  last_neopixel   = s.neopixelEnabled;
  last_sound      = s.soundEnabled;
  last_autoScan     = autoScan;
  last_language     = s.language;
  uiDirty = false;
}

static void redrawIfChanged() {
  auto& s = settings();

  if (s.theme != last_theme || s.accentColor != last_accent) {
    applyThemeToPalette(s.theme);
    buildPalette();
    drawAll();
    return;
  }

  if (sel != last_sel) {
    drawCardStatic(0, sel==0);  drawBrightnessWidget(s.brightness, sel==0);
    drawCardStatic(1, sel==1);  drawThemeWidget(s.theme, sel==1);
    drawCardStatic(2, sel==2);  drawAccentWidget(s.accentColor, sel==2);
    drawCardStatic(3, sel==3);  drawSwitchWidgetRow(s.neopixelEnabled, sel==3, 3);
    drawCardStatic(4, sel==4);  drawSwitchWidgetRow(s.soundEnabled, sel==4, 4);
    bool autoScan = (s.autoWifiScan || s.autoBleScan);
    drawCardStatic(5, sel==5);  drawSwitchWidgetRow(autoScan, sel==5, 5);
    drawCardStatic(6, sel==6);  drawLanguageWidget(s.language, sel==6);
    last_sel = sel;
  } else {
    if (s.brightness != last_brightness) {
      drawBrightnessWidget(s.brightness, sel==0);
      last_brightness = s.brightness;
    }
    if (s.neopixelEnabled != last_neopixel) {
      drawSwitchWidgetRow(s.neopixelEnabled, sel==3, 3);
      last_neopixel = s.neopixelEnabled;
    }
    if (s.soundEnabled != last_sound) {
      drawSwitchWidgetRow(s.soundEnabled, sel==4, 4);
      last_sound = s.soundEnabled;
    }
    bool autoScan = (s.autoWifiScan || s.autoBleScan);
    if (autoScan != last_autoScan) {
      drawSwitchWidgetRow(autoScan, sel==5, 5);
      last_autoScan = autoScan;
    }
    if (s.language != last_language) {
      drawAll();
      return;
    }
    if (s.theme != last_theme) {
      drawThemeWidget(s.theme, sel==1);
      last_theme = s.theme;
    }
  }

  uiDirty = false;
}

static bool applyBrightness(uint8_t v){
  if (v > 255) v = 255;
  auto& s = settings();
  if (s.brightness == v) return false;
  s.brightness = v;
  ::setBrightness(v);
  dirtySettings = true;
  uiDirty = true;
  lastChangeMs = millis();
  return true;
}
static bool applyTheme(Theme t){
  auto& s = settings();
  if (s.theme == t) return false;
  s.theme = t;
  applyThemeToPalette(t);
  buildPalette();
  dirtySettings = true;
  uiDirty = true;
  lastChangeMs = millis();
  return true;
}
static bool applyAccent(uint8_t preset){
  auto& s = settings();
  preset = accentPresetClamp(preset);
  if (s.accentColor == preset) return false;
  s.accentColor = preset;
  applyThemeToPalette(s.theme);
  buildPalette();
  // Settings is a live preview: keep the enclosure LEDs synchronized with
  // the highlighted accent immediately. Stop any inherited feature animation
  // first so it cannot overwrite the selected colour while presets are tested.
  featureFeedbackStop();
  neopixelShowAccentIdle();
  dirtySettings = true;
  uiDirty = true;
  lastChangeMs = millis();
  return true;
}
static bool applyNeoPixel(bool en){
  auto& s = settings();
  if (s.neopixelEnabled == en) return false;
  s.neopixelEnabled = en;
  if (en) {
    neopixelApplySettings();
    // Immediate low-cost confirmation that all four devices/data routing work.
    neopixelShowProgressColor(100, 0, 110, 255);
  }
  else neopixelClear();
  dirtySettings = true;
  uiDirty = true;
  // Draw immediately. Waiting for the next settings-loop diff allowed the
  // enabling tap to leave a stale OFF widget even though the value changed.
  drawSwitchWidgetRow(s.neopixelEnabled, sel == 3, 3);
  last_neopixel = s.neopixelEnabled;
  lastChangeMs = millis();
  return true;
}

static bool applySound(bool en) {
  auto& s = settings();
  if (s.soundEnabled == en) return false;
  s.soundEnabled = en;
  if (en) soundBeep(2700, 55);
  else soundStop();
  dirtySettings = true;
  uiDirty = true;
  drawSwitchWidgetRow(s.soundEnabled, sel == 4, 4);
  last_sound = s.soundEnabled;
  lastChangeMs = millis();
  return true;
}

static bool applyAutoScan(bool en){
  auto& s = settings();
  if (s.autoWifiScan == en && s.autoBleScan == en) return false;
  s.autoWifiScan = en;
  s.autoBleScan  = en;
  // Settings may still have to mount and write the SD mirror. Keep both
  // workers synchronously parked here regardless of the new value. Enabling
  // only records intent; displayMenu() resumes them after Settings has closed
  // its file session and the card has been cleanly unmounted.
  pauseBackgroundRadioTasks();
  dirtySettings = true;
  uiDirty = true;
  lastChangeMs = millis();
  return true;
}

static bool applyLanguage(UiLanguage language) {
  auto& s = settings();
  if (s.language == language) return false;
  s.language = language;
  uiSetLanguage(language);
  dirtySettings = true;
  uiDirty = true;
  lastChangeMs = millis();
  return true;
}

// Interactive 2-column paged picker for all 33 UI languages (10 per page, 4 pages)
static void openLanguagePickerModal() {
  constexpr int kCols = 2;
  constexpr int kRows = 5;
  constexpr int kPerPage = kCols * kRows;  // 10 languages/page -> 4 pages for 33 langs
  const int totalPages = (UI_LANGUAGE_COUNT + kPerPage - 1) / kPerPage;
  int cursor = (int)settings().language;
  if (cursor < 0 || cursor >= UI_LANGUAGE_COUNT) cursor = 0;

  constexpr int gridTop = 50;
  constexpr int cellW = 110;
  constexpr int cellH = 40;
  constexpr int gapX = 6;
  constexpr int gapY = 5;

  auto drawPicker = [&](int cur) {
    const int pageIdx = cur / kPerPage;
    tft.fillScreen(UI_BG);
    drawStatusBar(currentBatteryVoltage, true);

    tft.fillRect(0, 20, SCREEN_W, 24, UI_FG);
    tft.drawFastHLine(0, 44, SCREEN_W, UI_LINE);
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(UI.accent, UI_FG);
    tft.drawString("Select Language", 10, 32, 2);
    char pgBuf[16];
    snprintf(pgBuf, sizeof(pgBuf), "%d/%d", pageIdx + 1, totalPages);
    tft.setTextDatum(MR_DATUM);
    tft.setTextColor(UI_DIM_TEXT, UI_FG);
    tft.drawString(pgBuf, SCREEN_W - 10, 32, 1);
    tft.setTextDatum(TL_DATUM);

    for (int slot = 0; slot < kPerPage; ++slot) {
      const int langIdx = pageIdx * kPerPage + slot;
      if (langIdx >= UI_LANGUAGE_COUNT) break;
      const int col = slot % kCols;
      const int row = slot / kCols;
      const int cx = 7 + col * (cellW + gapX);
      const int cy = gridTop + row * (cellH + gapY);
      const UiLanguage lang = (UiLanguage)langIdx;
      const bool isCur = (langIdx == cur);
      const bool isActive = (lang == settings().language);

      const uint16_t fill = isCur ? UI_FOCUS_BG : UI_FG;
      const uint16_t edge = isCur ? UI.accent : (isActive ? UI.ok : UI_LINE);
      tft.fillRoundRect(cx, cy, cellW, cellH, 7, fill);
      tft.drawRoundRect(cx, cy, cellW, cellH, 7, edge);
      if (isCur) {
        tft.drawRoundRect(cx + 1, cy + 1, cellW - 2, cellH - 2, 6, edge);
        tft.fillRect(cx + (cellW - 20) / 2, cy + cellH - 4, 20, 2, UI.accent);
      }

      // ISO code badge
      const uint16_t badgeBg = isActive ? UI.ok : (isCur ? UI.accent : UI_LABLE);
      const uint16_t badgeFg = (isActive || isCur) ? UI_ON_ACCENT : UI_DIM_TEXT;
      tft.fillRoundRect(cx + 4, cy + 4, 24, 13, 3, badgeBg);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(badgeFg, badgeBg);
      tft.drawString(uiLanguageCode(lang), cx + 16, cy + 10, 1);
      tft.setTextDatum(TL_DATUM);

      // English short subtitle
      tft.setTextColor(UI_DIM_TEXT, fill);
      String enSub = uiLanguageEnglishName(lang);
      if (enSub.length() > 11) enSub = enSub.substring(0, 11);
      tft.drawString(enSub, cx + 32, cy + 5, 1);

      // Native script name (rendered via 2-bpp Unicode GlyphAtlas!)
      tft.setTextColor(textStrong, fill);
      tft.drawString(uiLanguageName(lang), cx + 6, cy + 21, 1);
    }

    // Footer buttons: [< Prev] [Back] [Next >]
    const int fy = SCREEN_H - 31;
    FeatureUI::drawButtonRect(7, fy, 68, 24, "Prev", FeatureUI::ButtonStyle::Secondary);
    FeatureUI::drawButtonRect(86, fy, 68, 24, "Back", FeatureUI::ButtonStyle::Secondary);
    FeatureUI::drawButtonRect(165, fy, 68, 24, "Next", FeatureUI::ButtonStyle::Primary);
  };

  // Wait for touch/button release from entering the modal
  while (isTouchDown() || isButtonPressed(BTN_SELECT)) delay(10);
  drawPicker(cursor);

  bool prevUp = false, prevDown = false, prevLeft = false, prevRight = false, prevSel = false;
  bool touchArmed = true;

  for (;;) {
    soundPoll();
    int tx = 0, ty = 0;
    if (readTouchXY(tx, ty)) {
      if (touchArmed) {
        touchArmed = false;
        const int fy = SCREEN_H - 31;
        if (ty >= fy - 2 && ty <= fy + 26) {
          if (tx < 80) {
            const int curPage = cursor / kPerPage;
            const int newPage = (curPage + totalPages - 1) % totalPages;
            cursor = min((int)UI_LANGUAGE_COUNT - 1, newPage * kPerPage);
            drawPicker(cursor);
          } else if (tx >= 80 && tx <= 160) {
            break;
          } else {
            const int curPage = cursor / kPerPage;
            const int newPage = (curPage + 1) % totalPages;
            cursor = min((int)UI_LANGUAGE_COUNT - 1, newPage * kPerPage);
            drawPicker(cursor);
          }
        } else if (ty >= gridTop && ty < gridTop + kRows * (cellH + gapY)) {
          // Hit-test exact tile rectangles so tapping the inter-tile gap never
          // falsely selects slot 0 or closes the modal!
          const int pageIdx = cursor / kPerPage;
          for (int slot = 0; slot < kPerPage; ++slot) {
            const int idx = pageIdx * kPerPage + slot;
            if (idx >= UI_LANGUAGE_COUNT) break;
            const int col = slot % kCols;
            const int row = slot / kCols;
            const int cx = 7 + col * (cellW + gapX);
            const int cy = gridTop + row * (cellH + gapY);
            if (tx >= cx && tx < cx + cellW && ty >= cy && ty < cy + cellH) {
              cursor = idx;
              applyLanguage((UiLanguage)cursor);
              drawPicker(cursor);
              delay(160);
              goto picker_done;
            }
          }
        }
      }
    } else {
      touchArmed = true;
    }

    const bool up = isButtonPressed(BTN_UP);
    const bool down = isButtonPressed(BTN_DOWN);
    const bool left = isButtonPressed(BTN_LEFT);
    const bool right = isButtonPressed(BTN_RIGHT);
    const bool selBtn = isButtonPressed(BTN_SELECT);

    if (up && !prevUp) {
      cursor = (cursor - kCols + UI_LANGUAGE_COUNT) % UI_LANGUAGE_COUNT;
      drawPicker(cursor);
    } else if (down && !prevDown) {
      cursor = (cursor + kCols) % UI_LANGUAGE_COUNT;
      drawPicker(cursor);
    } else if (left && !prevLeft) {
      cursor = (cursor + UI_LANGUAGE_COUNT - 1) % UI_LANGUAGE_COUNT;
      drawPicker(cursor);
    } else if (right && !prevRight) {
      cursor = (cursor + 1) % UI_LANGUAGE_COUNT;
      drawPicker(cursor);
    } else if (selBtn && !prevSel) {
      applyLanguage((UiLanguage)cursor);
      break;
    }

    prevUp = up; prevDown = down; prevLeft = left; prevRight = right; prevSel = selBtn;
    delay(10);
  }
picker_done:
  while (isTouchDown() || isButtonPressed(BTN_SELECT)) delay(10);
  drawAll();
}

static void handleTouch() {
  int tx, ty;
  static uint32_t lastToggleMs = 0;
  static bool touchActionArmed = true;
  if (!readTouchXY(tx, ty)) {
    dragging = false;
    touchActionArmed = true;
    return;
  }

  Rect br = backRect();
  Rect sr = saveRect();
  if (touchInRect(br, tx, ty)) {
    if (!touchActionArmed) return;
    touchActionArmed = false;
    drawFooter(true, false);
    delay(25);
    drawFooter(false, false);

    // Back cancels unsaved edits so runtime language/theme/brightness never
    // drift out of sync with persisted NVS settings.
    if (dirtySettings) {
      settings() = s_entrySnapshot;
      uiSetLanguage(s_entrySnapshot.language);
      applyThemeToPalette(s_entrySnapshot.theme);
      buildPalette();
      ::setBrightness(s_entrySnapshot.brightness);
      neopixelApplySettings();
      dirtySettings = false;
    }

    feature_exit_requested = true;
    return;
  }
  if (touchInRect(sr, tx, ty)) {
    if (!touchActionArmed) return;
    touchActionArmed = false;
    drawFooter(false, true);
    delay(25);
    drawFooter(false, false);
    if (dirtySettings) {
      // Settings owns the foreground here; stop background radio workers so
      // neither SPI nor filesystem activity can overlap the SD mirror.
      pauseBackgroundRadioTasks();
      const SettingsSaveResult saveRes = settingsSaveDetailed();
      if (saveRes == SettingsSaveResult::SavedAll) {
        s_entrySnapshot = settings();
        dirtySettings = false;
        footerToast("Saved", UI.ok);
        delay(250);
        footerToast("      ", UI_BG);
      } else if (saveRes == SettingsSaveResult::SavedNvsOnlySdFailed) {
        // Authoritative internal NVS succeeded; keep s_entrySnapshot in sync
        // with NVS so a subsequent Back press never leaves UI vs NVS diverged,
        // while notifying the user that mirroring to the SD card failed.
        s_entrySnapshot = settings();
        dirtySettings = false;
        footerToast("Save failed", D01_CORAL);
      } else {
        footerToast("NVS ERROR", D01_CORAL);
      }
    } else {
      footerToast("No changes", UI.ok);
      delay(250);
      footerToast("          ", UI_BG);
    }
    return;
  }

  const int prevSel = sel;
  for (int i=0;i<N;++i){
    Rect rr = rowRect(i);
    if (ty >= rr.y && ty < rr.y + rr.h) { sel = i; break; }
  }
  if (sel != prevSel) {
    uiDirty = true;
  }

  auto& s = settings();

  if (sel == 0) {
    Rect tr = rBrightTrack();
    Rect kb = rBrightKnob(s.brightness);

    bool inTrack = (tx >= tr.x && tx <= tr.x+tr.w && ty >= tr.y-10 && ty <= tr.y+tr.h+10);
    bool inKnob  = (tx >= kb.x && tx <= kb.x+kb.w && ty >= kb.y && ty <= kb.y+kb.h);

    if (inTrack || inKnob) {
      dragging = true;
      long rel = tx - tr.x;
      if (rel < 0) rel = 0;
      if (rel > tr.w-1) rel = tr.w-1;
      int v = (int)((rel * 255L) / max(1, tr.w - 1));
      if (v < (int)BKL_LEVEL_MIN) v = (int)BKL_LEVEL_MIN;
      applyBrightness((uint8_t)v);
    }
  } else if (sel == 1) {
    Rect d = rThemeDark();
    Rect l = rThemeLight();
    uint32_t now = millis();
    if (tx >= d.x && tx < d.x + d.w && ty >= d.y && ty < d.y + d.h) {
      if (touchActionArmed && now - lastToggleMs > 200) {
        applyTheme(Theme::Dark);
        lastToggleMs = now;
        touchActionArmed = false;
      }
    } else if (tx >= l.x && tx < l.x + l.w && ty >= l.y && ty < l.y + l.h) {
      if (touchActionArmed && now - lastToggleMs > 200) {
        applyTheme(Theme::Light);
        lastToggleMs = now;
        touchActionArmed = false;
      }
    }
  } else if (sel == 2) {
    Rect sw = rAccentSwatch();
    const bool onSwatch =
        (tx >= sw.x - 80 && tx <= sw.x + sw.w && ty >= sw.y - 8 && ty <= sw.y + sw.h + 8);
    if (onSwatch) {
      uint32_t now = millis();
      if (touchActionArmed && (now - lastToggleMs > 250)) {
        uint8_t next = (s.accentColor + 1) % ACCENT_PRESET_COUNT;
        applyAccent(next);
        lastToggleMs = now;
        touchActionArmed = false;
      }
    }
  } else if (sel == 3) {
    Rect tr = rSwitchTrack(3);
    if (tx >= tr.x-42 && tx <= tr.x+tr.w+8 && ty >= tr.y-10 && ty <= tr.y+tr.h+10) {
      uint32_t now = millis();
      if (touchActionArmed && now - lastToggleMs > 120) {
        applyNeoPixel(!s.neopixelEnabled);
        lastToggleMs = now;
        touchActionArmed = false;
      }
    }
  } else if (sel == 4) {
    Rect tr = rSwitchTrack(4);
    if (tx >= tr.x-42 && tx <= tr.x+tr.w+8 && ty >= tr.y-10 && ty <= tr.y+tr.h+10) {
      uint32_t now = millis();
      if (touchActionArmed && now - lastToggleMs > 120) {
        applySound(!s.soundEnabled);
        lastToggleMs = now;
        touchActionArmed = false;
      }
    }
  } else if (sel == 5) {
    Rect tr = rSwitchTrack(5);
    if (tx >= tr.x-42 && tx <= tr.x+tr.w+8 && ty >= tr.y-10 && ty <= tr.y+tr.h+10) {
      uint32_t now = millis();
      if (touchActionArmed && now - lastToggleMs > 120) {
        bool autoScan = (s.autoWifiScan || s.autoBleScan);
        applyAutoScan(!autoScan);
        lastToggleMs = now;
        touchActionArmed = false;
      }
    }
  } else if (sel == 6) {
    Rect rr = rowRect(6);
    if (tx >= rr.x && tx <= rr.x + rr.w && ty >= rr.y && ty <= rr.y + rr.h) {
      uint32_t now = millis();
      if (touchActionArmed && now - lastToggleMs > 200) {
        lastToggleMs = now;
        touchActionArmed = false;
        openLanguagePickerModal();
      }
    }
  }
}

void setup(){
  s_entrySnapshot = settings();
  applyThemeToPalette(settings().theme);
  buildPalette();
  ::setBrightness(settings().brightness);
  // Settings owns the colour preview; do not let the previous screen keep
  // animating the same LEDs while the accent is being adjusted.
  featureFeedbackStop();
  neopixelShowAccentIdle();
  sel = 0; dirtySettings = false; uiDirty = false; dragging = false;
  drawAll();
}

void loop(){
  // Settings owns its own foreground loop. Poll sound and global screenshot
  // timer / L+R chord here so 3s delayed capture works inside Settings too.
  soundPoll();
  PowerAndScreen::serviceBackgroundCapture();
  bool changedByButtons=false;

  static bool upWasDown     = false;
  static bool downWasDown   = false;
  static bool leftWasDown   = false;
  static bool rightWasDown  = false;
  static bool selectWasDown = false;
  static uint32_t lastNavMs = 0;
  static uint32_t lastActionMs = 0;
  const uint32_t NAV_DEBOUNCE_MS    = 140;
  const uint32_t ACTION_DEBOUNCE_MS = 140;

  uint32_t now = millis();

  bool upNow     = isButtonPressed(BTN_UP);
  bool downNow   = isButtonPressed(BTN_DOWN);
  bool leftNow   = isButtonPressed(BTN_LEFT);
  bool rightNow  = isButtonPressed(BTN_RIGHT);
  bool selectNow = isButtonPressed(BTN_SELECT);

  if (selectNow && !selectWasDown && (now - lastActionMs > ACTION_DEBOUNCE_MS)) {
    lastActionMs = now;
    selectWasDown = true;
    if (sel == 6) {
      openLanguagePickerModal();
      selectWasDown = isButtonPressed(BTN_SELECT);
      return;
    }
    if (dirtySettings) {
      pauseBackgroundRadioTasks();
      const SettingsSaveResult saveRes = settingsSaveDetailed();
      if (saveRes == SettingsSaveResult::FailedNvs) {
        footerToast("NVS ERROR", D01_CORAL);
        return;
      }
      if (saveRes == SettingsSaveResult::SavedNvsOnlySdFailed) {
        // Warn about SD card error, but never trap the user inside Settings
        // since authoritative internal NVS persisted cleanly!
        footerToast("Save failed", D01_CORAL);
        delay(350);
      }
      s_entrySnapshot = settings();
      dirtySettings = false;
    }
    feature_exit_requested = true;
    return;
  }

  if (upNow && !upWasDown && (now - lastNavMs > NAV_DEBOUNCE_MS)) {
    sel=(sel+N-1)%N; changedByButtons=true;
    lastNavMs = now;
  }
  if (downNow && !downWasDown && (now - lastNavMs > NAV_DEBOUNCE_MS)) {
    sel=(sel+1)%N;   changedByButtons=true;
    lastNavMs = now;
  }

  if (leftNow && !leftWasDown && (now - lastActionMs > ACTION_DEBOUNCE_MS)){
    auto& s=settings();
    if (sel==0 && s.brightness > BKL_LEVEL_MIN) {
      const int nextB = max((int)BKL_LEVEL_MIN, (int)s.brightness - 8);
      applyBrightness((uint8_t)nextB);
    }
    else if (sel==1)                   { applyTheme(Theme::Dark); }
    else if (sel==2)                   { applyAccent((s.accentColor + ACCENT_PRESET_COUNT - 1) % ACCENT_PRESET_COUNT); }
    else if (sel==3)                   { applyNeoPixel(false); }
    else if (sel==4)                   { applySound(false); }
    else if (sel==5)                   { applyAutoScan(false); }
    else if (sel==6)                   {
      applyLanguage((UiLanguage)(((uint8_t)s.language + UI_LANGUAGE_COUNT - 1u) %
                                 UI_LANGUAGE_COUNT));
    }
    changedByButtons=true;
    lastActionMs = now;
  }
  if ((rightNow && !rightWasDown) && (now - lastActionMs > ACTION_DEBOUNCE_MS)){
    auto& s=settings();
    if (sel==0 && s.brightness < 255) {
      const int nextB = min(255, (int)s.brightness + 8);
      applyBrightness((uint8_t)nextB);
    }
    else if (sel==1)                   { applyTheme(Theme::Light); }
    else if (sel==2)                   { applyAccent((s.accentColor + 1) % ACCENT_PRESET_COUNT); }
    else if (sel==3)                   { applyNeoPixel(true); }
    else if (sel==4)                   { applySound(true); }
    else if (sel==5)                   { applyAutoScan(true); }
    else if (sel==6)                   {
      applyLanguage((UiLanguage)(((uint8_t)s.language + 1u) %
                                 UI_LANGUAGE_COUNT));
    }
    changedByButtons=true;
    lastActionMs = now;
  }

  upWasDown     = upNow;
  downWasDown   = downNow;
  leftWasDown   = leftNow;
  rightWasDown  = rightNow;
  selectWasDown = selectNow;

  handleTouch();

  if (changedByButtons || uiDirty) redrawIfChanged();

  delay(2);
}

}

namespace NrfTuningUI {

struct NrfRect { int x, y, w, h; };

static constexpr int kRowX = 10;
static constexpr int kRowW = 220;
static constexpr int kRowH = 58;
static constexpr int kRowY = 62;

static bool s_touchWasDown = false;
static bool s_leftWasDown = false;
static bool s_rightWasDown = false;
static bool s_selectWasDown = false;
static char s_status[48] = "";

static NrfRect rowRect() { return {kRowX, kRowY, kRowW, kRowH}; }

static bool contains(const NrfRect& r, int x, int y) {
  return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static void setStatus(const char* text) {
  strncpy(s_status, text ? text : "", sizeof(s_status) - 1);
  s_status[sizeof(s_status) - 1] = '\0';
}

static void drawRow() {
  const AppSettings& s = settings();
  const NrfRect r = rowRect();

  tft.fillRoundRect(r.x, r.y, r.w, r.h, 6, UI_FG);
  tft.drawRoundRect(r.x, r.y, r.w, r.h, 6, UI_ICON);
  tft.fillRect(r.x, r.y + 8, 3, r.h - 16, UI_ICON);

  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(UI_TEXT, UI_FG);
  tft.setTextFont(2);
  tft.setCursor(r.x + 12, r.y + 11);
  tft.print("NRF Radios");

  tft.setTextDatum(MR_DATUM);
  tft.setTextColor(UI_ICON, UI_FG);
  tft.setTextFont(2);
  tft.drawString(s.activeNrfCount == 2u ? "2" : "ALL",
                 r.x + r.w - 14, r.y + r.h / 2, 2);
  tft.setTextDatum(TL_DATUM);
}

static void drawInfo() {
  const int y = kRowY + kRowH + 16;
  tft.fillRect(0, y, tft.width(), 62, UI_BG);
  tft.setTextFont(1);
  tft.setTextColor(UI_DIM_TEXT, UI_BG);
  tft.setCursor(12, y + 3);
  tft.print("2: always use NRF1 + NRF2");
  tft.setCursor(12, y + 18);
  tft.print("ALL: use every available NRF");
  tft.setTextColor(UI_OK, UI_BG);
  tft.setCursor(12, y + 42);
  tft.print(s_status);
}

static void drawAll() {
  featureClearContent(UI_BG);
  drawStatusBar(currentBatteryVoltage, true);
  tft.setTextDatum(TL_DATUM);
  tft.setTextFont(2);
  tft.setTextColor(UI_TEXT, UI_BG);
  tft.setCursor(10, 27);
  tft.print("NRF Tuning");
  drawRow();
  drawInfo();
  setTouchNavLabels("Exit", nullptr, "Toggle", nullptr, "Toggle");
  redrawTouchButtonBar();
}

static void setCount(uint8_t count) {
  count = activeNrfCountClamp(count);
  if (settings().activeNrfCount == count) return;
  settings().activeNrfCount = count;
  nrfApplyActiveRadioSelection();
  const bool ok = nrfSaveActiveRadioSelection();
  setStatus(ok ? "Saved internally (SD untouched)" : "Runtime set; NVS save failed");
  drawAll();
}

static void toggleCount() {
  setCount(settings().activeNrfCount == 2u ? 3u : 2u);
}

static void exitFeature() {
  feature_exit_requested = true;
}

void setup() {
  pauseBackgroundRadioTasks();
  Serial.printf("[sd-fm] entry heap=%u largest=%u\n",
                (unsigned)ESP.getFreeHeap(),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  s_touchWasDown = false;
  s_leftWasDown = false;
  s_rightWasDown = s_selectWasDown = false;
  setStatus("Selection active");
  drawAll();
}

void loop() {
  const bool left = isButtonPressed(BTN_LEFT);
  const bool right = isButtonPressed(BTN_RIGHT);
  const bool select = isButtonPressed(BTN_SELECT);

  if (left && !s_leftWasDown) {
    exitFeature();
  } else if ((right && !s_rightWasDown) || (select && !s_selectWasDown)) {
    toggleCount();
  }

  s_leftWasDown = left;
  s_rightWasDown = right;
  s_selectWasDown = select;

  int tx = 0, ty = 0;
  const bool touching = readTouchXY(tx, ty);
  if (touching && !s_touchWasDown && ty < touchNavContentBottomY() &&
      contains(rowRect(), tx, ty)) {
    toggleCount();
  }
  s_touchWasDown = touching;

  maintainTouchNavBar();
  delay(2);
}

}  // namespace NrfTuningUI

namespace SdFileManager {

using FeatureUI::Button;
using FeatureUI::ButtonStyle;

static const uint16_t& COL_BG     = UI.bg;
static constexpr int STATUS_BAR_H = 20;
static constexpr int HEADER_H = 54;

static void popLastUtf8Codepoint(String& s) {
  int len = (int)s.length();
  if (len <= 0) return;
  int cut = len - 1;
  while (cut > 0 && (((uint8_t)s[cut] & 0xC0u) == 0x80u)) {
    --cut;
  }
  s.remove((unsigned int)cut);
}

static String ellipsize(const String& s, int maxW, uint8_t font) {
  if (tft.rawTextWidth(s, font) <= maxW) return s;
  String out = s;
  while (out.length() > 0 && tft.rawTextWidth(out + "...", font) > maxW) {
    popLastUtf8Codepoint(out);
  }
  return out + "...";
}

struct Entry {
  String name;
  String path;
  bool isDir = false;
  uint32_t size = 0;
  bool isUp = false; // synthetic ".."
};

enum class Page : uint8_t { Browser, Info, ConfirmDelete };

static Page page = Page::Browser;
static std::vector<Entry> entries;
static String cwd = "/";
static int sel = 0;
static int listStart = 0;
static bool uiDirty = true;
static bool touchActive = false;
static bool touchDragging = false;
static int touchStartX = 0;
static int touchStartY = 0;
static int touchLastY = 0;
static int scrollAccumY = 0;

static Button browserBtns[4];
static Button infoBtns[2];
static Button confirmBtns[2];

static String lastErr;
static bool s_sdSessionHeld = false;

static int sdFmContentBottom() {
  return featureHasTouchNavBar() ? (int)touchNavContentBottomY()
                                 : (int)(tft.height() - FeatureUI::FOOTER_H - 2);
}

static void sdFmRestoreNavChrome() {
  if (!featureHasTouchNavBar()) {
    return;
  }
  invalidateTouchButtonCue();
  maintainTouchNavBar();
}

static char s_sdFmNavCache[5][12] = {{0}};

static void sdFmResetNavLabelCache() {
  for (int i = 0; i < 5; ++i) {
    s_sdFmNavCache[i][0] = '\0';
  }
}

static void sdFmApplyNavLabels(const char* left, const char* down, const char* center,
                               const char* up, const char* right) {
  if (!featureHasTouchNavBar()) {
    return;
  }
  const char* src[5] = {left, down, center, up, right};
  bool same = true;
  for (int i = 0; i < 5; ++i) {
    const char* s = (src[i] && src[i][0]) ? src[i] : "";
    if (strcmp(s_sdFmNavCache[i], s) != 0) {
      same = false;
      break;
    }
  }
  if (same) {
    return;
  }
  for (int i = 0; i < 5; ++i) {
    const char* s = (src[i] && src[i][0]) ? src[i] : "";
    strncpy(s_sdFmNavCache[i], s, sizeof(s_sdFmNavCache[i]) - 1);
    s_sdFmNavCache[i][sizeof(s_sdFmNavCache[i]) - 1] = '\0';
  }
  setTouchNavLabels(left, down, center, up, right);
  redrawTouchButtonBar();
}

static void sdFmUpdateBrowserNavLabels() {
  sdFmApplyNavLabels(cwd == "/" ? "Exit" : "Back",
                     "Next", "Open", "Prev", "Refresh");
}

static void sdFmUpdateInfoNavLabels() {
  sdFmApplyNavLabels("Back", nullptr, "Delete", nullptr, nullptr);
}

static void sdFmUpdateConfirmNavLabels() {
  sdFmApplyNavLabels("Cancel", nullptr, "Delete", nullptr, nullptr);
}

static void clampSel();
static bool reloadDir(const String& path, String* errOut);
static void resetListDrawCache();
static void drawBrowserPage(bool full = true);
static void drawConfirmDeletePage();
static void openSelected();
static bool deleteSelected(String* errOut);
static String parentPath(const String& p);

static void sdFmHandleNavButtons() {
  if (!featureHasTouchNavBar()) {
    return;
  }
  if (page == Page::Browser) {
    // Use the unified edge detector: it merges the PCF8574 physical keys and
    // the five touch-nav zones while still producing exactly one event per
    // press.  The former touch-only calls made the file manager unnecessarily
    // difficult to operate on the DIV V2.1 enclosure.
    if (isButtonPressedEdge(BTN_LEFT)) {
      if (cwd == "/") {
        feature_exit_requested = true;
      } else {
        const String target = parentPath(cwd);
        if (reloadDir(target, nullptr)) {
          Serial.printf("[sd-fm] back -> %s\n", cwd.c_str());
          drawBrowserPage(true);
        }
      }
      return;
    }
    if (isButtonPressedEdge(BTN_UP) && !entries.empty()) {
      sel--;
      clampSel();
      drawBrowserPage(false);
      return;
    }
    if (isButtonPressedEdge(BTN_DOWN) && !entries.empty()) {
      sel++;
      clampSel();
      drawBrowserPage(false);
      return;
    }
    if (isButtonPressedEdge(BTN_SELECT)) {
      openSelected();
      return;
    }
    if (isButtonPressedEdge(BTN_RIGHT)) {
      reloadDir(cwd, nullptr);
      drawBrowserPage(true);
      Serial.printf("[sd-fm] refreshed %s (%u entries)\n",
                    cwd.c_str(), (unsigned)entries.size());
    }
  } else if (page == Page::Info) {
    if (isButtonPressedEdge(BTN_LEFT)) {
      drawBrowserPage();
      return;
    }
    if (isButtonPressedEdge(BTN_SELECT)) {
      drawConfirmDeletePage();
    }
  } else if (page == Page::ConfirmDelete) {
    if (isButtonPressedEdge(BTN_LEFT)) {
      drawBrowserPage();
      return;
    }
    if (isButtonPressedEdge(BTN_SELECT)) {
      String err;
      const bool ok = deleteSelected(&err);
      if (!ok) {
        showNotification("Delete", err.c_str());
        delay(500);
      }
      reloadDir(cwd, nullptr);
      drawBrowserPage();
    }
  }
}

static File sdOpenCompat(const String& path) {
  File f = SD.open(path.c_str());
  if (f) return f;
  if (path.length() > 1 && path[0] == '/') {
    f = SD.open(path.substring(1).c_str());
  }
  return f;
}

static bool sdRemoveCompat(const String& path) {
  if (SD.remove(path.c_str())) return true;
  if (path.length() > 1 && path[0] == '/') return SD.remove(path.substring(1).c_str());
  return false;
}

static bool sdRmdirCompat(const String& path) {
  if (SD.rmdir(path.c_str())) return true;
  if (path.length() > 1 && path[0] == '/') return SD.rmdir(path.substring(1).c_str());
  return false;
}

static String normalizePath(const String& path) {
  if (path.length() == 0) return "/";
  String p = path;
  if (p[0] != '/') p = "/" + p;

  String out;
  out.reserve(p.length());
  bool lastSlash = false;
  for (size_t i = 0; i < p.length(); ++i) {
    char c = p[i];
    if (c == '/') {
      if (!lastSlash) out += c;
      lastSlash = true;
    } else {
      out += c;
      lastSlash = false;
    }
  }

  while (out.length() > 1 && out.endsWith("/")) {
    out.remove(out.length() - 1);
  }
  return out;
}

static void clampSel() {
  if (entries.empty()) { sel = 0; return; }
  if (sel < 0) sel = 0;
  if (sel >= (int)entries.size()) sel = (int)entries.size() - 1;
}

static void listLayout(int& top, int& bottom, int& rowH, int& maxVisible) {
  top = STATUS_BAR_H + HEADER_H + 6;
  bottom = sdFmContentBottom();
  rowH = 22;
  maxVisible = max(1, (bottom - top) / rowH);
}

static void clampListStart(int maxVisible) {
  int maxStart = max(0, (int)entries.size() - maxVisible);
  if (listStart < 0) listStart = 0;
  if (listStart > maxStart) listStart = maxStart;
}

static void ensureSelectionVisible(int maxVisible) {
  if (entries.empty()) { listStart = 0; return; }
  if (sel < listStart) listStart = sel;
  if (sel >= listStart + maxVisible) listStart = sel - maxVisible + 1;
  clampListStart(maxVisible);
}

static String parentPath(const String& p) {
  String np = normalizePath(p);
  if (np == "/") return "/";
  int slash = np.lastIndexOf('/');
  if (slash <= 0) return "/";
  return np.substring(0, slash);
}

static bool reloadDir(const String& path, String* errOut = nullptr) {
  entries.clear();
  lastErr = "";

  if (!isSDCardAvailable()) {
    if (errOut) *errOut = "SD not mounted";
    lastErr = "SD not mounted";
    return false;
  }

  String openPath = normalizePath(path);

  File dir = sdOpenCompat(openPath);
  if (!dir) {
    if (errOut) *errOut = "Open dir failed";
    lastErr = "Open dir failed";
    return false;
  }
  if (!dir.isDirectory()) {
    dir.close();
    if (errOut) *errOut = "Not a directory";
    lastErr = "Not a directory";
    return false;
  }

  cwd = openPath;

  if (cwd != "/") {
    Entry up;
    up.name = "..";
    up.path = parentPath(cwd);
    up.isDir = true;
    up.isUp = true;
    entries.push_back(up);
  }

  for (;;) {
    File f = dir.openNextFile();
    if (!f) break;

    Entry e;
    {
      String raw = String(f.name());
      while (raw.endsWith("/")) raw.remove(raw.length() - 1);
      int slash = raw.lastIndexOf('/');
      String base = (slash >= 0) ? raw.substring(slash + 1) : raw;
      while (base.startsWith("/")) base.remove(0, 1);
      while (base.endsWith("/")) base.remove(base.length() - 1);
      e.name = base.length() ? base : raw;
      while (e.name.startsWith("/")) e.name.remove(0, 1);
      while (e.name.endsWith("/")) e.name.remove(e.name.length() - 1);
      if (e.name.length() == 0) { f.close(); continue; }
    }
    e.isDir = f.isDirectory();
    e.size = e.isDir ? 0 : (uint32_t)f.size();
    if (cwd == "/") e.path = "/" + e.name;
    else e.path = cwd + "/" + e.name;
    e.path = normalizePath(e.path);

    entries.push_back(e);
    f.close();
    yield();
  }
  dir.close();

  // Sort, keeping ".." first when present.
  int start = (entries.size() && entries[0].isUp) ? 1 : 0;
  std::sort(entries.begin() + start, entries.end(), [](const Entry& a, const Entry& b) {
    if (a.isDir != b.isDir) return a.isDir > b.isDir;
    return a.name < b.name;
  });

  sel = 0;
  listStart = 0;
  uiDirty = true;
  resetListDrawCache();
  return true;
}

static void drawHeader(const char* title) {
  // NÁVRH 01 SD File Manager Header (ESP32-DIV-Design-01.pdf 006, 042-050):
  // Bold title, sky-blue path, dim item counter & selection index.
  const int w = tft.width();
  const int y0 = STATUS_BAR_H;
  tft.fillRect(0, y0, w, HEADER_H, FEATURE_BG);

  tft.setTextFont(2);
  tft.setTextSize(1);
  const bool isDel = (title && strstr(title, "delete") != nullptr);
  tft.setTextColor(isDel ? D01_CORAL : UI_TEXT, FEATURE_BG);
  tft.setCursor(10, y0 + 4);
  tft.print(title);

  tft.setTextFont(1);
  tft.setTextColor(D01_BLUE, FEATURE_BG);
  String pathLine = ellipsize(cwd, w - 20, 1);
  tft.setCursor(10, y0 + 24);
  tft.printRaw(pathLine);

  String right = entries.empty()
    ? String("0 / 0")
    : String(sel + 1) + " / " + String((int)entries.size());
  String left = String(tr("Items: ")) + String((int)entries.size());
  int rightW = tft.textWidth(right, 1);
  tft.setTextColor(UI_DIM_TEXT, FEATURE_BG);
  tft.setCursor(10, y0 + 40);
  tft.print(left);
  tft.setCursor(w - 10 - rightW, y0 + 40);
  tft.print(right);

  tft.drawFastHLine(0, y0 + HEADER_H, w, UI_LINE);
}

static void drawHeaderSelCounter() {
  const int w = tft.width();
  const int y0 = STATUS_BAR_H;
  String right = entries.empty()
    ? String("0 / 0")
    : String(sel + 1) + " / " + String((int)entries.size());
  int rightW = tft.textWidth(right, 1);
  tft.fillRect(w - 10 - max(rightW, 46), y0 + 38, max(rightW, 46) + 4, 14, FEATURE_BG);
  tft.setTextFont(1);
  tft.setTextColor(UI_DIM_TEXT, FEATURE_BG);
  tft.setCursor(w - 10 - rightW, y0 + 40);
  tft.print(right);
}

static void drawListRow(int idx, int y, int rowH, bool selected) {
  // NÁVRH 01 SD Row (006, 042-045): amber folder icon + '>' chevron for dirs,
  // sky-blue document icon + byte/KB size for files, rounded mint focus pill.
  const int x = 6;
  const int w = tft.width() - 14;
  const uint16_t bg = selected ? UI_FOCUS_BG : FEATURE_BG;
  const uint16_t fg = selected ? UI_ACCENT : UI_TEXT;

  tft.fillRect(x, y, w, rowH, FEATURE_BG);
  if (selected) {
    tft.fillRoundRect(x, y, w, rowH - 1, 5, UI_FOCUS_BG);
    tft.drawRoundRect(x, y, w, rowH - 1, 5, UI_ACCENT);
  } else {
    tft.drawFastHLine(x + 6, y + rowH - 1, w - 12, UI_LINE);
  }

  const int iy = y + 5;
  if (entries[idx].isDir) {
    const uint16_t fc = selected ? UI_ACCENT : D01_AMBER;
    tft.fillRoundRect(x + 6, iy, 5, 3, 1, fc);
    tft.drawRoundRect(x + 6, iy + 2, 12, 9, 2, fc);
  } else {
    const uint16_t fc = selected ? UI_ACCENT : D01_BLUE;
    tft.drawRect(x + 7, iy, 9, 11, fc);
    tft.drawLine(x + 13, iy, x + 15, iy + 2, fc);
    tft.drawFastHLine(x + 9, iy + 5, 5, fc);
    tft.drawFastHLine(x + 9, iy + 8, 5, fc);
  }

  tft.setTextFont(1);
  tft.setTextColor(fg, bg);
  String label = entries[idx].name;
  label = ellipsize(label, w - 82, 1);
  tft.setCursor(x + 24, y + 7);
  tft.printRaw(label);

  if (entries[idx].isDir) {
    const int cx = x + w - 10;
    const int cy = y + rowH / 2;
    const uint16_t cc = selected ? UI_ACCENT : UI_DIM_TEXT;
    tft.drawLine(cx - 2, cy - 3, cx + 1, cy, cc);
    tft.drawLine(cx + 1, cy, cx - 2, cy + 3, cc);
  } else if (!entries[idx].isUp) {
    char sbuf[16];
    if (entries[idx].size < 1024u) {
      snprintf(sbuf, sizeof(sbuf), "%lu B", (unsigned long)entries[idx].size);
    } else {
      uint32_t kb = (entries[idx].size + 1023u) / 1024u;
      snprintf(sbuf, sizeof(sbuf), "%lu KB", (unsigned long)kb);
    }
    String right(sbuf);
    int tw = tft.textWidth(right, 1);
    tft.setTextColor(selected ? UI_ACCENT : UI_DIM_TEXT, bg);
    tft.setCursor(x + w - tw - 7, y + 7);
    tft.print(right);
  }
}

static void drawListScrollbar(int top, int bottom, int start, int maxVisible) {
  if ((int)entries.size() <= maxVisible) {
    return;
  }
  int scrollBarX = tft.width() - 6;
  int scrollBarHeight = bottom - top - 6;
  int scrollBarY = top + 3;
  int indicatorHeight = (maxVisible * scrollBarHeight) / (int)entries.size();
  if (indicatorHeight < 6) indicatorHeight = 6;
  int indicatorY = scrollBarY;
  indicatorY = scrollBarY + (start * (scrollBarHeight - indicatorHeight)) /
                            max(1, (int)entries.size() - maxVisible);
  tft.fillRect(scrollBarX, scrollBarY, 3, scrollBarHeight, UI_LINE);
  tft.fillRect(scrollBarX, indicatorY, 3, indicatorHeight, UI_ACCENT);
}

static int s_lastListSel = -1;
static int s_lastListStart = -1;

static void resetListDrawCache() {
  s_lastListSel = -1;
  s_lastListStart = -1;
}

static void drawList(bool full = true) {
  int top, bottom, rowH, maxVisible;
  listLayout(top, bottom, rowH, maxVisible);

  if (!isSDCardAvailable()) {
    tft.fillRect(0, top, tft.width(), bottom - top, COL_BG);
    tft.setTextFont(2);
    tft.setTextColor(UI_WARN, COL_BG);
    tft.drawCentreString("SD not mounted", tft.width() / 2, top + 30, 2);
    resetListDrawCache();
    return;
  }

  if (entries.empty()) {
    tft.fillRect(0, top, tft.width(), bottom - top, COL_BG);
    tft.setTextFont(2);
    tft.setTextColor(UI_TEXT, COL_BG);
    tft.drawCentreString("Empty folder", tft.width() / 2, top + 30, 2);
    resetListDrawCache();
    return;
  }

  clampSel();
  ensureSelectionVisible(maxVisible);

  int start = listStart;
  int end = min((int)entries.size(), start + maxVisible);

  const bool windowChanged = full || s_lastListSel < 0 || s_lastListStart != start;
  if (windowChanged) {
    tft.fillRect(0, top, tft.width(), bottom - top, COL_BG);
    for (int i = start; i < end; ++i) {
      int y = top + (i - start) * rowH;
      drawListRow(i, y, rowH, i == sel);
    }
    drawListScrollbar(top, bottom, start, maxVisible);
    drawHeaderSelCounter();
    s_lastListSel = sel;
    s_lastListStart = start;
    return;
  }

  if (s_lastListSel != sel) {
    drawHeaderSelCounter();
    const int oldSel = s_lastListSel;
    const int newSel = sel;
    if (oldSel >= start && oldSel < end) {
      drawListRow(oldSel, top + (oldSel - start) * rowH, rowH, false);
    }
    if (newSel >= start && newSel < end) {
      drawListRow(newSel, top + (newSel - start) * rowH, rowH, true);
    }
    s_lastListSel = sel;
  }
}

static void drawBrowserFooter() {
  if (featureHasTouchNavBar()) {
    sdFmUpdateBrowserNavLabels();
    return;
  }
  bool sdOk = isSDCardAvailable();
  bool hasSel = !entries.empty();
  bool selIsUp = false;
  if (hasSel) {
    clampSel();
    selIsUp = entries[sel].isUp;
  }

  FeatureUI::drawFooterBg();
  FeatureUI::layoutFooter4(
    browserBtns,
    "Exit",    ButtonStyle::Secondary,
    "Open",    ButtonStyle::Primary,
    "Delete",  ButtonStyle::Danger,
    "Refresh", ButtonStyle::Secondary,
    false,
    (!sdOk || !hasSel),
    (!sdOk || !hasSel || selIsUp),
    false
  );
  for (auto& b : browserBtns) FeatureUI::drawButton(b);
}

static void drawBrowserPage(bool full) {
  page = Page::Browser;
  if (full) {
    featureClearContent(COL_BG);
    currentBatteryVoltage = readBatteryVoltage();
    drawStatusBar(currentBatteryVoltage, true);
    drawHeader("SD File Manager");
    drawBrowserFooter();
    drawList(true);
    sdFmRestoreNavChrome();
    uiDirty = false;
    return;
  }

  drawList(false);
  uiDirty = false;
}

static void drawInfoPage() {
  page = Page::Info;
  featureClearContent(COL_BG);
  currentBatteryVoltage = readBatteryVoltage();
  drawStatusBar(currentBatteryVoltage, true);
  drawHeader("File info");

  if (featureHasTouchNavBar()) {
    sdFmUpdateInfoNavLabels();
  } else {
    FeatureUI::drawFooterBg();
    FeatureUI::layoutFooter2(
      infoBtns,
      "Back",   ButtonStyle::Secondary,
      "Delete", ButtonStyle::Danger,
      false, (entries.empty() || !isSDCardAvailable())
    );
    for (auto& b : infoBtns) FeatureUI::drawButton(b);
  }

  const int top = STATUS_BAR_H + HEADER_H + 6;
  const int bottom = sdFmContentBottom();
  tft.fillRect(0, top, tft.width(), bottom - top, COL_BG);

  if (entries.empty()) {
    tft.setTextFont(2);
    tft.setTextColor(UI_TEXT, COL_BG);
    tft.drawCentreString("No selection", tft.width()/2, top + 24, 2);
    uiDirty = false;
    return;
  }

  clampSel();
  const Entry& e = entries[sel];

  // NÁVRH 01 File Info 2-column card (ESP32-DIV-Design-01.pdf 048):
  const int cardX = 8, cardY = top + 6, cardW = tft.width() - 16, cardH = 136;
  tft.fillRoundRect(cardX, cardY, cardW, cardH, 7, UI_FG);
  tft.drawRoundRect(cardX, cardY, cardW, cardH, 7, UI_LINE);

  auto drawInfoRow = [&](int ry, const char* key, const String& val, bool div, bool rawVal) {
    tft.setTextFont(1);
    tft.setTextColor(D01_BLUE, UI_FG);
    tft.setCursor(cardX + 10, ry);
    tft.print(key);
    tft.setTextColor(UI_TEXT, UI_FG);
    tft.setCursor(cardX + 66, ry);
    const String clipped = ellipsize(val, cardW - 76, 1);
    if (rawVal) tft.printRaw(clipped);
    else tft.print(clipped);
    if (div) tft.drawFastHLine(cardX + 10, ry + 18, cardW - 20, UI_LINE);
  };

  drawInfoRow(cardY + 12, "Name", e.name, true, true);
  drawInfoRow(cardY + 38, "Type", tr(e.isDir ? "Folder" : "File"), true, false);
  drawInfoRow(cardY + 64, "Size", e.isDir ? String("--") : (String(e.size) + " B"), true, true);
  tft.setTextFont(1);
  tft.setTextColor(D01_BLUE, UI_FG);
  tft.setCursor(cardX + 10, cardY + 90);
  tft.print("Path");
  tft.setTextColor(UI_TEXT, UI_FG);
  tft.setCursor(cardX + 10, cardY + 106);
  tft.printRaw(ellipsize(e.path, cardW - 20, 1));

  sdFmRestoreNavChrome();
  uiDirty = false;
}

static void drawConfirmDeletePage() {
  page = Page::ConfirmDelete;
  featureClearContent(COL_BG);
  currentBatteryVoltage = readBatteryVoltage();
  drawStatusBar(currentBatteryVoltage, true);
  drawHeader("Confirm delete");

  if (featureHasTouchNavBar()) {
    sdFmUpdateConfirmNavLabels();
  } else {
    FeatureUI::drawFooterBg();
    FeatureUI::layoutFooter2(
      confirmBtns,
      "Cancel", ButtonStyle::Secondary,
      "Delete", ButtonStyle::Danger,
      false, false
    );
    for (auto& b : confirmBtns) FeatureUI::drawButton(b);
  }

  const int top = STATUS_BAR_H + HEADER_H + 6;
  const int bottom = sdFmContentBottom();
  tft.fillRect(0, top, tft.width(), bottom - top, COL_BG);

  tft.fillRoundRect(12, top + 12, tft.width() - 24, 96, 8, UI_FG);
  tft.drawRoundRect(12, top + 12, tft.width() - 24, 96, 8, D01_CORAL);

  tft.setTextFont(2);
  tft.setTextColor(D01_CORAL, UI_FG);
  tft.drawCentreString("Delete selected item?", tft.width()/2, top + 28, 2);

  if (!entries.empty()) {
    const Entry& e = entries[sel];
    tft.fillRoundRect(24, top + 60, tft.width() - 48, 28, 5, UI_LABLE);
    tft.drawRoundRect(24, top + 60, tft.width() - 48, 28, 5, UI_LINE);
    tft.setTextFont(1);
    tft.setTextColor(UI_TEXT, UI_LABLE);
    tft.drawRawCentreString(ellipsize(e.name, tft.width() - 64, 1).c_str(),
                            tft.width()/2, top + 70, 1);
  }

  sdFmRestoreNavChrome();
  uiDirty = false;
}

static bool deleteSelected(String* errOut = nullptr) {
  if (entries.empty()) { if (errOut) *errOut = "Nothing selected"; return false; }
  clampSel();
  const Entry e = entries[sel];
  if (e.isUp) { if (errOut) *errOut = "Cannot delete .."; return false; }

  if (!isSDCardAvailable()) { if (errOut) *errOut = "SD not mounted"; return false; }

  bool ok = false;
  if (e.isDir) {
    // ESP32 FS supports rmdir. If directory is not empty it will fail.
    ok = sdRmdirCompat(e.path);
  } else {
    ok = sdRemoveCompat(e.path);
  }
  if (!ok) {
    if (errOut) *errOut = "Delete failed";
    return false;
  }
  return true;
}

static void openSelected() {
  if (entries.empty()) return;
  clampSel();
  const Entry& e = entries[sel];

  if (e.isDir) {
    String err;
    if (!reloadDir(normalizePath(e.path), &err)) {
      drawBrowserPage();
      String msg = err.length() ? err : "Failed";
      msg += "\n";
      msg += e.path;
      showNotification("Open", msg.c_str());
      delay(600);
      return;
    }
    drawBrowserPage();
    return;
  }
  drawInfoPage();
}

static bool hitListRow(int x, int y, int& outIdx) {
  int top, bottom, rowH, maxVisible;
  listLayout(top, bottom, rowH, maxVisible);
  if (y < top || y >= bottom) return false;

  ensureSelectionVisible(maxVisible);
  int start = listStart;
  int end = min((int)entries.size(), start + maxVisible);

  int row = (y - top) / rowH;
  int idx = start + row;
  if (idx < start || idx >= end) return false;
  outIdx = idx;
  return true;
}

static void handleTap(int x, int y) {
  if (page == Page::Browser) {
    int idx = -1;
    if (hitListRow(x, y, idx)) {
      if (idx != sel) {
        sel = idx;
        clampSel();
        drawBrowserPage(false);
      } else {
        openSelected();
      }
      delay(140);
      return;
    }

    int f = -1;
    if (!featureHasTouchNavBar()) {
      f = FeatureUI::hit(browserBtns, 4, x, y);
    }
    if (f >= 0) {
      FeatureUI::drawButton(browserBtns[f], true);
      delay(90);
      FeatureUI::drawButton(browserBtns[f], false);
      delay(90);

      if (f == 0) { feature_exit_requested = true; return; }          // Exit
      if (f == 1) { openSelected(); delay(120); return; }             // Open
      if (f == 2) {                                                   // Delete
        if (!entries.empty() && isSDCardAvailable() && !entries[sel].isUp) {
          drawConfirmDeletePage();
        }
        delay(120);
        return;
      }
      if (f == 3) { reloadDir(cwd, nullptr); drawBrowserPage(true); delay(120); return; } // Refresh
    }
  }
  else if (page == Page::Info) {
    int f = -1;
    if (!featureHasTouchNavBar()) {
      f = FeatureUI::hit(infoBtns, 2, x, y);
    }
    if (f >= 0) {
      FeatureUI::drawButton(infoBtns[f], true);
      delay(90);
      FeatureUI::drawButton(infoBtns[f], false);
      delay(90);

      if (f == 0) { drawBrowserPage(); delay(120); return; }         // Back
      if (f == 1) { drawConfirmDeletePage(); delay(120); return; }   // Delete
    }
  }
  else if (page == Page::ConfirmDelete) {
    int f = -1;
    if (!featureHasTouchNavBar()) {
      f = FeatureUI::hit(confirmBtns, 2, x, y);
    }
    if (f >= 0) {
      FeatureUI::drawButton(confirmBtns[f], true);
      delay(90);
      FeatureUI::drawButton(confirmBtns[f], false);
      delay(90);

      if (f == 0) {                                                  // Cancel
        drawBrowserPage();
        delay(120);
        return;
      }
      if (f == 1) {                                                  // Delete
        String err;
        bool ok = deleteSelected(&err);
        if (!ok) {
          showNotification("Delete", err.c_str());
          delay(500);
        }
        reloadDir(cwd, nullptr);
        drawBrowserPage();
        delay(120);
        return;
      }
    }
  }
}

void setup() {
  // runToolsFeature() owns the common radio/storage transition fence. Do not
  // execute it a second time here: after Captive Portal has restored a valid
  // FAT/VFS mount, a duplicate fence would immediately park the card again.
  // Wi-Fi and SubGHz still receive their feature-specific shutdown below.
  quiesceWifiSubsystem(true);
  SubGhzLifecycle::shutdown(true);
  // The common feature fence deliberately parks FAT before every transition.
  // This storage boundary therefore performs one guarded fresh mount instead
  // of probing a filesystem inherited from Wi-Fi, NFC or a radio screen.
  sdRetryMount();
  if (!s_sdSessionHeld) {
    s_sdSessionHeld = sdBeginFileIoSession(1500);
  }
  if (s_sdSessionHeld) {
    // Mount on the normal pin binding first; perform a full GPIO/SPI reclaim
    // only when the guarded soft mount genuinely fails.
    if (!sdValidateOrSoftRemount()) {
      restoreSdAfterSharedSpi();
    }
  }
  sdFmResetNavLabelCache();
  page = Page::Browser;
  cwd = "/";
  sel = 0;
  uiDirty = true;
  if (s_sdSessionHeld) {
    reloadDir("/", nullptr);
  } else {
    entries.clear();
    lastErr = "SD bus busy";
  }
  currentBatteryVoltage = readBatteryVoltage();
  drawStatusBar(currentBatteryVoltage, true);
  drawBrowserPage();
}

void loop() {
  updateStatusBar();
  if (featureHasTouchNavBar()) {
    maintainTouchNavBar();
  }
  sdFmHandleNavButtons();
  if (feature_exit_requested) {
    shutdown();
    return;
  }
  if (uiDirty) {
    switch (page) {
      case Page::Browser:        drawBrowserPage(true); break;
      case Page::Info:           drawInfoPage(); break;
      case Page::ConfirmDelete:  drawConfirmDeletePage(); break;
    }
  }

  // Legacy footer layout used only on devices without the five-zone nav bar.
  // DIV V2.1 is handled above by the unified physical+touch edge detector.
  if (!featureHasTouchNavBar() && isButtonPressed(BTN_UP)) {
    if (page == Page::Browser && !entries.empty()) { sel--; clampSel(); drawBrowserPage(false); }
    delay(160);
    return;
  }
  if (!featureHasTouchNavBar() && isButtonPressed(BTN_DOWN)) {
    if (page == Page::Browser && !entries.empty()) { sel++; clampSel(); drawBrowserPage(false); }
    delay(160);
    return;
  }

  int x, y;
  bool touched = readTouchXY(x, y);
  if (!touched) {
    if (touchActive && !touchDragging) {
      handleTap(touchStartX, touchStartY);
    }
    touchActive = false;
    touchDragging = false;
    scrollAccumY = 0;
    return;
  }

  if (!touchActive) {
    touchActive = true;
    touchDragging = false;
    touchStartX = x;
    touchStartY = y;
    touchLastY = y;
    scrollAccumY = 0;
    return;
  }

  if (page == Page::Browser) {
    int top, bottom, rowH, maxVisible;
    listLayout(top, bottom, rowH, maxVisible);
    bool canScroll = (touchStartY >= top && touchStartY < bottom);

    int dy = y - touchLastY;
    touchLastY = y;

    if (!touchDragging && canScroll) {
      if (abs(y - touchStartY) > 8) {
        touchDragging = true;
      }
    }

    if (touchDragging && canScroll) {
      scrollAccumY += dy;
      int steps = scrollAccumY / rowH;
      if (steps != 0) {
        listStart -= steps;
        clampListStart(maxVisible);
        if (!entries.empty()) {
          if (sel < listStart) sel = listStart;
          if (sel >= listStart + maxVisible) sel = min((int)entries.size() - 1, listStart + maxVisible - 1);
        }
        drawBrowserPage(false);
        scrollAccumY -= steps * rowH;
      }
    }
  }

  return;
}

void shutdown() {
  entries.clear();
  if (s_sdSessionHeld) {
    sdEndFileIoSession();
    s_sdSessionHeld = false;
  }
  // Close the feature with a real card transaction while no radio owns the
  // shared state. This catches an interrupted directory read here instead of
  // making the next feature discover a dead mount.
  if (!sdValidateOrSoftRemount()) {
    restoreSdAfterSharedSpi();
  }
  requestStatusBarRedraw();
}

} // namespace SdFileManager

namespace TouchCalib {
static int stepIdx = 0;
static uint16_t xs[4], ys[4];
static const int pts[4][2] = { {20,20}, {TFT_WIDTH-20,20}, {TFT_WIDTH-20,TFT_HEIGHT-20}, {20,TFT_HEIGHT-20} };
static bool waitForRelease = true;
static uint32_t releasedSinceMs = 0;

static void drawCalibDotBackdrop() {
  tft.fillScreen(UI_BG);
  for (int y = 28; y < TFT_HEIGHT - 16; y += 20) {
    for (int x = 16; x < TFT_WIDTH - 12; x += 20) {
      tft.drawPixel(x, y, UI_MOTIF);
    }
  }
}

static void drawCalibDoneCorner(int cx, int cy) {
  tft.fillCircle(cx, cy, 8, UI_FOCUS_BG);
  tft.drawCircle(cx, cy, 8, UI_OK);
  tft.drawLine(cx - 3, cy, cx - 1, cy + 3, UI_OK);
  tft.drawLine(cx - 1, cy + 3, cx + 4, cy - 3, UI_OK);
}

static void drawTarget(int x,int y){
  // NÁVRH 01 Touch Calibration (ESP32-DIV-Design-01.pdf 012, 036-038):
  // Dot-matrix backdrop, checkmarks at completed corners, glowing target,
  // centered "1 / 4" step badge and 4 progress dashes.
  drawCalibDotBackdrop();
  for (int i = 0; i < stepIdx && i < 4; ++i) {
    drawCalibDoneCorner(pts[i][0], pts[i][1]);
  }
  tft.drawCircle(x, y, 12, UI_ACCENT);
  tft.drawCircle(x, y, 6, UI_ACCENT);
  tft.fillCircle(x, y, 2, UI_ACCENT);
  tft.drawLine(x - 16, y, x + 16, y, UI_ACCENT);
  tft.drawLine(x, y - 16, x, y + 16, UI_ACCENT);

  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(UI_TEXT, UI_BG);
  tft.drawString(tr("Touch Calibrate"), TFT_WIDTH / 2, 122, 2);
  tft.setTextColor(UI_DIM_TEXT, UI_BG);
  tft.drawString(tr("Touch and release target"), TFT_WIDTH / 2, 144, 1);

  char stepBuf[16];
  snprintf(stepBuf, sizeof(stepBuf), "%d / 4", stepIdx + 1);
  tft.setTextColor(UI_ACCENT, UI_BG);
  tft.drawString(stepBuf, TFT_WIDTH / 2, 168, 2);

  for (int i = 0; i < 4; ++i) {
    const int dx = TFT_WIDTH / 2 - 39 + i * 21;
    const uint16_t dc = (i <= stepIdx) ? UI_ACCENT : UI_LINE;
    tft.fillRoundRect(dx, 184, 16, 3, 1, dc);
  }
  tft.setTextDatum(TL_DATUM);
}

static void drawCalibResultCard(uint16_t badgeCol, char glyph,
                                const char* title, const char* line1,
                                const char* line2) {
  drawCalibDotBackdrop();
  for (int i = 0; i < stepIdx && i < 4; ++i) {
    drawCalibDoneCorner(pts[i][0], pts[i][1]);
  }
  tft.fillRoundRect(12, 34, TFT_WIDTH - 24, 92, 8, UI_FG);
  tft.drawRoundRect(12, 34, TFT_WIDTH - 24, 92, 8, badgeCol);
  const int cx = 34, cy = 62;
  tft.fillCircle(cx, cy, 12, UI_LABLE);
  tft.drawCircle(cx, cy, 12, badgeCol);
  if (glyph == 'v') {
    tft.drawLine(cx - 5, cy, cx - 1, cy + 4, badgeCol);
    tft.drawLine(cx - 1, cy + 4, cx + 6, cy - 4, badgeCol);
  } else if (glyph == 'x') {
    tft.drawLine(cx - 4, cy - 4, cx + 4, cy + 4, badgeCol);
    tft.drawLine(cx + 4, cy - 4, cx - 4, cy + 4, badgeCol);
  } else {
    tft.fillRect(cx - 1, cy - 5, 2, 7, badgeCol);
    tft.fillRect(cx - 1, cy + 4, 2, 2, badgeCol);
  }
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(badgeCol, UI_FG);
  tft.drawString(title, 54, 46, 2);
  tft.setTextColor(UI_TEXT, UI_FG);
  tft.drawString(line1, 54, 72, 1);
  if (line2 && line2[0]) {
    tft.setTextColor(UI_DIM_TEXT, UI_FG);
    tft.drawString(line2, 54, 90, 1);
  }
}

void setup(){
  stepIdx=0;
  waitForRelease = true;
  releasedSinceMs = 0;
  drawTarget(pts[0][0], pts[0][1]);
}

void loop(){
  if (stepIdx>=4){
    // Targets sit at margin=20 px from each screen edge:
    //   pts[0]=(20,20), pts[1]=(W-20,20), pts[2]=(W-20,H-20), pts[3]=(20,H-20)
    // Extrapolate linearly from target coordinates [20 .. W-20] and [20 .. H-20]
    // to true panel edges [0 .. W-1] and [0 .. H-1] so edge touches map accurately!
    constexpr int32_t kMargin = 20;
    const int32_t rawLeft   = ((int32_t)xs[0] + (int32_t)xs[3]) / 2;
    const int32_t rawRight  = ((int32_t)xs[1] + (int32_t)xs[2]) / 2;
    const int32_t rawTop    = ((int32_t)ys[0] + (int32_t)ys[1]) / 2;
    const int32_t rawBottom = ((int32_t)ys[2] + (int32_t)ys[3]) / 2;

    const int32_t spanTargetX = (int32_t)(TFT_WIDTH - 2 * kMargin);
    const int32_t spanTargetY = (int32_t)(TFT_HEIGHT - 2 * kMargin);
    const uint16_t xSpan = (uint16_t)abs(rawRight - rawLeft);
    const uint16_t ySpan = (uint16_t)abs(rawBottom - rawTop);

    Serial.printf("[touch] calibration points: (%u,%u) (%u,%u) (%u,%u) (%u,%u) spans=%u,%u\n",
                  xs[0], ys[0], xs[1], ys[1], xs[2], ys[2], xs[3], ys[3],
                  xSpan, ySpan);

    // Do not replace a usable profile with four samples from one place, a
    // released panel, or a wrongly interpreted SPI response.
    if (xSpan < 1400 || ySpan < 1400 || spanTargetX <= 0 || spanTargetY <= 0) {
      char spanBuf[48];
      snprintf(spanBuf, sizeof(spanBuf), "X span: %u  Y span: %u", xSpan, ySpan);
      drawCalibResultCard(D01_AMBER, '!', tr("Invalid calibration"),
                          spanBuf, tr("Keeping factory profile"));
      delay(1600);
      setup();
      return;
    }

    const int32_t rawX0   = constrain(rawLeft - ((rawRight - rawLeft) * kMargin) / spanTargetX, 0L, 4095L);
    const int32_t rawXMax = constrain(rawLeft + ((rawRight - rawLeft) * ((int32_t)TFT_WIDTH - 1 - kMargin)) / spanTargetX, 0L, 4095L);
    const int32_t rawY0   = constrain(rawTop  - ((rawBottom - rawTop) * kMargin) / spanTargetY, 0L, 4095L);
    const int32_t rawYMax = constrain(rawTop  + ((rawBottom - rawTop) * ((int32_t)TFT_HEIGHT - 1 - kMargin)) / spanTargetY, 0L, 4095L);

    const uint16_t xMin = (uint16_t)rawX0;
    const uint16_t xMax = (uint16_t)rawXMax;
    const uint16_t yMin = (uint16_t)min(rawY0, rawYMax);
    const uint16_t yMax = (uint16_t)max(rawY0, rawYMax);

    auto& s = settings();
    s.touchXMin = xMin;
    s.touchXMax = xMax;
#if defined(BOARD_CYD)
    // mapTouchToScreen maps touchYMin -> y=0, touchYMax -> y=TFT_HEIGHT-1
    s.touchYMin = (uint16_t)rawY0;
    s.touchYMax = (uint16_t)rawYMax;
#else
    // mapTouchToScreen maps touchYMax -> y=0, touchYMin -> y=TFT_HEIGHT-1
    s.touchYMax = (uint16_t)rawY0;
    s.touchYMin = (uint16_t)rawYMax;
#endif

    bool ok = settingsSave();
    char rangeX[32], rangeY[32];
    snprintf(rangeX, sizeof(rangeX), "X: [%u .. %u]", xMin, xMax);
    snprintf(rangeY, sizeof(rangeY), "Y: [%u .. %u]", yMin, yMax);
    drawCalibResultCard(ok ? UI_OK : D01_CORAL, ok ? 'v' : 'x',
                        tr(ok ? "Calibration Saved" : "Save failed"),
                        rangeX, rangeY);

    delay(1200);
    feature_exit_requested = true;
    return;
  }

  int16_t rx = 0, ry = 0;
  // Calibration must use the vendor's conservative pressure threshold.  The
  // lower dismiss threshold accepts XPT2046 release noise as another corner;
  // those phantom samples characteristically contain a zero axis.
  const bool down = readTouchRawXY(rx, ry, 500);

  // A calibration point is accepted only after a real release.  Previously a
  // finger held on the first target could populate all four corners in about
  // 400 ms and save an unusable (sometimes zero-span) calibration.
  if (waitForRelease) {
    if (down) {
      releasedSinceMs = 0;
    } else if (releasedSinceMs == 0) {
      releasedSinceMs = millis();
    } else if ((uint32_t)(millis() - releasedSinceMs) >= 90u) {
      waitForRelease = false;
    }
    delay(10);
    return;
  }

  if (down) {
    xs[stepIdx] = (uint16_t)rx;
    ys[stepIdx] = (uint16_t)ry;
    Serial.printf("[touch] calibration point %d raw=%d,%d\n", stepIdx + 1, rx, ry);
    stepIdx++;
    waitForRelease = true;
    releasedSinceMs = 0;
    if (stepIdx<4) drawTarget(pts[stepIdx][0], pts[stepIdx][1]);
  }
  delay(10);
}
}
