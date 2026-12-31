#pragma once

#include <stdint.h>

enum class Theme : uint8_t { Dark = 0, Light = 1 };

#define BKL_LEVEL_MED 194
#define MK_SIGNAL_GREEN 0x3F56
#define D01_CORAL 0xFBB0
#define D01_BLUE 0x3DFB
#define D01_VIOLET 0xAC7F
#define D01_AMBER 0xFD64

#define CE_PIN_3 14
#define CSN_PIN_3 21

#define TOUCH_PROFILE_ID "esp32s3-div-v2.1"
#define TOUCH_X_MIN 280
#define TOUCH_X_MAX 3860
#define TOUCH_Y_MIN 320
#define TOUCH_Y_MAX 3820
