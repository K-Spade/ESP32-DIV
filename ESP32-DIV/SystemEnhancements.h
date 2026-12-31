#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * Pure, host-testable battery curve & 24-bit BMP header helpers, plus
 * ESP32-S3 runtime modules for:
 *  - PowerAndScreen (Smart Auto-Dim, Light-Sleep, Calibrated Li-Ion gauge, BMP Screenshots to SD)
 *  - SdWebUsbDrive  (Wi-Fi Web SD File Manager with QR + USB-OTG Mass Storage on ESP32-S3)
 *  - FavoritesUI    (1-tap Quick Launcher for pinned tools across all menus)
 */
namespace BatteryCurve {

/** 11-point piecewise-linear Li-Ion open/light-load discharge curve (3.35V..4.20V -> 0..100%). */
int voltageToPercentCalibrated(float volts, bool charging = false);

/** Estimate remaining runtime in minutes for a ~1200 mAh cell given active current draw in mA. */
int estimateRuntimeMinutes(int batteryPct, float currentDrawMa, float capacityMah = 1200.0f);

} // namespace BatteryCurve

namespace Bmp24Writer {

/** Build a top-down 24-bit Windows BMP header (54 bytes) for streaming scanlines directly from TFT. */
void buildTopDownHeader(uint8_t (&hdr)[54], int32_t width, int32_t height);

/** Unswap byte-swapped RGB565 pixel returned by TFT_eSPI::readRect() over SPI. */
inline uint16_t unswapSpiRgb565(uint16_t spiSwapped565) {
  return (uint16_t)((spiSwapped565 >> 8) | (spiSwapped565 << 8));
}

/** Convert one RGB565 pixel to BGR888 (3 bytes). */
inline void rgb565ToBgr888(uint16_t px565, uint8_t& b, uint8_t& g, uint8_t& r) {
  const uint8_t r5 = (uint8_t)((px565 >> 11) & 0x1Fu);
  const uint8_t g6 = (uint8_t)((px565 >> 5) & 0x3Fu);
  const uint8_t b5 = (uint8_t)(px565 & 0x1Fu);
  r = (uint8_t)((r5 << 3) | (r5 >> 2));
  g = (uint8_t)((g6 << 2) | (g6 >> 4));
  b = (uint8_t)((b5 << 3) | (b5 >> 2));
}

} // namespace Bmp24Writer

namespace UsbMscSectorBridge {

using SectorReadFn  = bool (*)(void* ctx, uint32_t lba, uint8_t* dst512);
using SectorWriteFn = bool (*)(void* ctx, uint32_t lba, const uint8_t* src512);

/**
 * Byte-accurate USB MSC read/write across 512-byte SD sectors, handling both
 * multi-sector aligned transfers and sub-sector offsets/remainders (e.g. 128 B or 768 B).
 * Returns exact bytes transferred, or -1 on invalid parameters / sector I/O failure.
 */
int32_t transferRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize,
                     uint32_t sectorSize, SectorReadFn readFn, void* ctx,
                     uint32_t* outSectorsTouched = nullptr);

int32_t transferWrite(uint32_t lba, uint32_t offset, const uint8_t* buffer, uint32_t bufsize,
                      uint32_t sectorSize, SectorReadFn readFn, SectorWriteFn writeFn,
                      void* ctx, uint32_t* outSectorsTouched = nullptr);

} // namespace UsbMscSectorBridge

namespace FavoritesBlob {

static constexpr uint16_t kMagic = 0x4656u;
static constexpr uint8_t  kVersion = 1u;
static constexpr uint8_t  kMaxPinned = 7u;

struct Record {
  uint16_t magic;
  uint8_t  version;
  uint8_t  count;
  uint8_t  ids[kMaxPinned];
  uint8_t  reserved;
  uint16_t crc16;
};

Record pack(const uint8_t* ids, uint8_t count);
bool unpack(const Record& rec, uint8_t maxToolId, uint8_t (&outIds)[kMaxPinned], uint8_t& outCount);

} // namespace FavoritesBlob

#ifdef ARDUINO
#include <Arduino.h>

namespace PowerAndScreen {
  void loadConfigOnce();
  uint16_t autoDimSeconds();
  bool isScreenDimmed();
  /** Non-blocking hook called in main loop(): handles Auto-Dim wake/sleep & LEFT+RIGHT screenshot chord. */
  void pollGlobal(unsigned long& lastInteractionMs, bool featureActive);
  /** Lightweight timer & L+R chord service safe to call inside sub-loops (Settings, Games, Tools). */
  void serviceBackgroundCapture();
  /** Capture live 240x320 TFT framebuffer row-by-row into /screenshots/shot_*.bmp on SD. */
  bool captureScreenshotToSd(String& outPath);

  void setup();
  void loop();
} // namespace PowerAndScreen

namespace SdWebUsbDrive {
  void setup();
  void loop();
  void shutdown();
  bool isUsbMscActive();
} // namespace SdWebUsbDrive

namespace FavoritesUI {
  /** Launchable tool IDs across all firmware categories. */
  enum class FavToolId : uint8_t {
    WifiScanner = 0,
    WifiWaterfall = 1,
    ArpScanner = 2,
    PacketMonitor = 3,
    BleScanner = 4,
    BleDucky = 5,
    MacroPad = 6,
    SubGhzWaterfall = 7,
    PulseAnalyzer = 8,
    SubGhzSaved = 9,
    IrLearningRemote = 10,
    IrUniversal = 11,
    NfcCardReader = 12,
    NfcNdefStudio = 13,
    GpsTrackLogger = 14,
    GpsWaypointCompass = 15,
    GpsSatellites = 16,
    SdWebUsbDrive = 17,
    PowerAndScreen = 18,
    SdFileManager = 19,
    Count = 20
  };

  /** Runs the Favorites UI; if user picks a tool, sets outLaunch and returns true. */
  bool runModalAndPick(FavToolId& outLaunch);
} // namespace FavoritesUI
#endif
