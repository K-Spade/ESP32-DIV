#pragma once

#include <stdint.h>
#include "SD.h"

inline uint8_t nrfDetectedHardwareCount() { return 3u; }
inline bool nrfIrHardwareAvailable() { return true; }

struct SdFileIoGuard {
  explicit SdFileIoGuard(uint32_t) {}
  bool locked() const { return true; }
};

inline bool isSDCardAvailable() { return g_hostSd.cardPresent; }
inline void sdRetryMount() {}
inline void restoreSdAfterSharedSpi() {}
