#pragma once
#include <stdint.h>
#include "BoardConfig.h"

// Reserve the bottom touch navigation bar (27 px when TOUCH_BUTTON_CUE_ENABLED
// is active on DIV V2 / V2.1, leaving 293 visible rows; 300 rows otherwise)
// so paddles, pockets, and ships never clip behind the touch controller!
#undef TFT_HEIGHT
#if TOUCH_BUTTON_CUE_ENABLED
#define TFT_HEIGHT 293
#else
#define TFT_HEIGHT 300
#endif

// True 16-bit RGB565 colors for direct display_obj.tft error messages (never
// pass 4-bit palette indices 0..15 directly to the 16-bit TFT!).
constexpr uint16_t GAME_RGB565_BG  = 0x0862; // NÁVRH 01 BG_Dark (#090E16)
constexpr uint16_t GAME_RGB565_ERR = 0xF38E; // NÁVRH 01 D01_CORAL (#F87171)

// The shared game framebuffer is four bits per pixel. Keep game source using
// familiar TFT colour names while mapping them to its fixed 16-colour palette.
#undef TFT_BLACK
#undef TFT_NAVY
#undef TFT_DARKGREEN
#undef TFT_DARKCYAN
#undef TFT_MAROON
#undef TFT_PURPLE
#undef TFT_OLIVE
#undef TFT_LIGHTGREY
#undef TFT_DARKGREY
#undef TFT_BLUE
#undef TFT_GREEN
#undef TFT_CYAN
#undef TFT_RED
#undef TFT_MAGENTA
#undef TFT_YELLOW
#undef TFT_WHITE
#undef TFT_ORANGE

#define TFT_BLACK 0
#define TFT_NAVY 1
#define TFT_DARKGREEN 2
#define TFT_DARKCYAN 3
#define TFT_MAROON 4
#define TFT_PURPLE 5
#define TFT_ORANGE 6
#define TFT_LIGHTGREY 7
#define TFT_DARKGREY 8
#define TFT_BLUE 9
#define TFT_GREEN 10
#define TFT_CYAN 11
#define TFT_RED 12
#define TFT_MAGENTA 13
#define TFT_YELLOW 14
#define TFT_WHITE 15

