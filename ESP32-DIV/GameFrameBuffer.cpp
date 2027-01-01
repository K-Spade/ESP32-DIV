#include "GameFrameBuffer.h"

#include "SystemEnhancements.h"
#include "utils.h"

namespace {
TFT_eSprite* s_gameSprite = nullptr;
TFT_eSPI* s_gameDisplay = nullptr;
int16_t s_reservedWidth = 0;
int16_t s_reservedHeight = 0;

void installPalette(TFT_eSprite& sprite) {
  // NÁVRH 01 ("Midnight Mint & Slate") 16-color indexed game palette
  // (ESP32-DIV-Design-01.pdf 017-020, 085-100):
  static const uint16_t palette[16] = {
      BG_Dark,       // 0  TFT_BLACK     -> #090E16 midnight slate canvas
      FG_Dark,       // 1  TFT_NAVY      -> #121B28 elevated slate HUD & modal
      0x0B2B,        // 2  TFT_DARKGREEN -> #0B6558 emerald billiard baize
      D01_TEAL_SEL,  // 3  TFT_DARKCYAN  -> #0E282B deep teal accent fill
      0x31E7,        // 4  TFT_MAROON    -> #323D4F slate-rail frame
      D01_VIOLET,    // 5  TFT_PURPLE    -> #A78BFA lavender-violet
      0xFD48,        // 6  TFT_ORANGE    -> #FB923C warm orange
      D01_DIM_DARK,  // 7  TFT_LIGHTGREY -> #7F93AA secondary slate text
      LINE_Dark,     // 8  TFT_DARKGREY  -> #213044 subtle hairline & grid
      0x19C9,        // 9  TFT_BLUE      -> #1A394D slate-blue card back & piece
      D01_MINT,      // 10 TFT_GREEN     -> #3CE8B5 signature mint-emerald
      D01_BLUE,      // 11 TFT_CYAN      -> #38BDF8 sky blue
      D01_CORAL,     // 12 TFT_RED       -> #F87171 coral red
      D01_PINK,      // 13 TFT_MAGENTA   -> #F472B6 rose pink
      D01_AMBER,     // 14 TFT_YELLOW    -> #FBBF24 warm amber
      TEXT_Dark,     // 15 TFT_WHITE     -> #EDF3F8 crisp ice-white
  };
  for (uint8_t i = 0; i < 16; ++i) sprite.setPaletteColor(i, palette[i]);
}
}

bool reserveGameFrameBuffer(TFT_eSPI& display, int16_t width, int16_t height) {
  if (s_gameSprite && s_gameDisplay == &display &&
      s_reservedWidth == width && s_reservedHeight == height) {
    return true;
  }

  releaseReservedGameFrameBuffer();
  s_gameDisplay = &display;
  s_gameSprite = new TFT_eSprite(&display);
  if (!s_gameSprite) return false;

  s_gameSprite->setColorDepth(4);
  if (!s_gameSprite->createSprite(width, height)) {
    delete s_gameSprite;
    s_gameSprite = nullptr;
    s_gameDisplay = nullptr;
    return false;
  }

  s_reservedWidth = width;
  s_reservedHeight = height;
  installPalette(*s_gameSprite);
  s_gameSprite->setTextFont(1);
  s_gameSprite->setTextWrap(false);
  s_gameSprite->fillSprite(0);
  Serial.printf("[games] allocated 4-bit framebuffer %dx%d (free=%u)\n",
                width, height, (unsigned)ESP.getFreeHeap());
  return true;
}

void releaseReservedGameFrameBuffer() {
  if (s_gameSprite) {
    s_gameSprite->deleteSprite();
    delete s_gameSprite;
    Serial.printf("[games] released 4-bit framebuffer (free=%u)\n",
                  (unsigned)ESP.getFreeHeap());
  }
  s_gameSprite = nullptr;
  s_gameDisplay = nullptr;
  s_reservedWidth = 0;
  s_reservedHeight = 0;
}

bool GameFrameBuffer::begin(int16_t width, int16_t height) {
  ready_ = reserveGameFrameBuffer(display_, width, height);
  if (!ready_) return false;
  s_gameSprite->setTextFont(1);
  s_gameSprite->setTextWrap(false);
  s_gameSprite->fillSprite(0);
  return true;
}

void GameFrameBuffer::end() {
  ready_ = false;
  releaseReservedGameFrameBuffer();
}

TFT_eSprite& GameFrameBuffer::canvas() { return *s_gameSprite; }

void GameFrameBuffer::present() {
  if (!ready_ || !s_gameSprite) return;
  int16_t pushH = s_reservedHeight;
  if (featureHasTouchNavBar()) {
    const int16_t navTop = touchNavContentBottomY();
    if (navTop > 0 && navTop < pushH) {
      pushH = navTop;
    }
  }
  // Push only above the 27px bottom touch bar so the bar never flickers at 45 FPS!
  s_gameSprite->pushSprite(0, 0, 0, 0, s_reservedWidth, pushH);
  maintainTouchNavBar();
  PowerAndScreen::serviceBackgroundCapture();
}
