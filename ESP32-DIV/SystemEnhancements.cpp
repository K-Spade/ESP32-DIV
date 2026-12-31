#include "SystemEnhancements.h"
#include <string.h>

namespace BatteryCurve {

int voltageToPercentCalibrated(float volts, bool charging) {
  if (volts < 0.0f) return -1;
  // Apply uniform ~0.06V charge-rise compensation across the entire range so
  // the curve stays strictly monotonic at every voltage (no step dip at 3.55V).
  if (charging) {
    volts -= 0.06f;
  }
  struct Pt { float v; int pct; };
  static constexpr Pt kCurve[11] = {
      {4.20f, 100}, {4.08f, 90}, {3.98f, 80}, {3.90f, 70},
      {3.83f, 60},  {3.78f, 50}, {3.74f, 40}, {3.70f, 30},
      {3.65f, 20},  {3.55f, 10}, {3.35f, 0},
  };
  if (volts >= kCurve[0].v) return 100;
  if (volts <= kCurve[10].v) return 0;
  for (int i = 0; i < 10; ++i) {
    if (volts <= kCurve[i].v && volts >= kCurve[i + 1].v) {
      const float span = kCurve[i].v - kCurve[i + 1].v;
      const float frac = (span > 0.0001f) ? ((volts - kCurve[i + 1].v) / span) : 0.0f;
      const int p = kCurve[i + 1].pct + (int)(frac * (float)(kCurve[i].pct - kCurve[i + 1].pct) + 0.5f);
      return (p < 0) ? 0 : ((p > 100) ? 100 : p);
    }
  }
  return 0;
}

int estimateRuntimeMinutes(int batteryPct, float currentDrawMa, float capacityMah) {
  if (batteryPct <= 0 || currentDrawMa <= 1.0f || capacityMah <= 10.0f) return 0;
  if (batteryPct > 100) batteryPct = 100;
  const float remMah = capacityMah * ((float)batteryPct / 100.0f);
  const float hours = remMah / currentDrawMa;
  const int mins = (int)(hours * 60.0f + 0.5f);
  return (mins < 1) ? 1 : mins;
}

} // namespace BatteryCurve

namespace Bmp24Writer {

static inline void putLe16(uint8_t* p, uint16_t v) {
  p[0] = (uint8_t)(v & 0xFFu);
  p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static inline void putLe32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v & 0xFFu);
  p[1] = (uint8_t)((v >> 8) & 0xFFu);
  p[2] = (uint8_t)((v >> 16) & 0xFFu);
  p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

void buildTopDownHeader(uint8_t (&hdr)[54], int32_t width, int32_t height) {
  memset(hdr, 0, sizeof(hdr));
  const uint32_t rowStride = (uint32_t)(((width * 3) + 3) & ~3);
  const uint32_t imgBytes = rowStride * (uint32_t)(height < 0 ? -height : height);
  const uint32_t fileBytes = 54u + imgBytes;

  // BITMAPFILEHEADER (14 bytes)
  hdr[0] = 'B';
  hdr[1] = 'M';
  putLe32(&hdr[2], fileBytes);
  putLe32(&hdr[10], 54u);

  // BITMAPINFOHEADER (40 bytes)
  putLe32(&hdr[14], 40u);
  putLe32(&hdr[18], (uint32_t)width);
  // Negative height = top-down DIB so y=0..319 streams without vertical flip
  const int32_t topDownH = (height > 0) ? -height : height;
  putLe32(&hdr[22], (uint32_t)topDownH);
  putLe16(&hdr[26], 1u);   // planes
  putLe16(&hdr[28], 24u);  // 24-bit BGR
  putLe32(&hdr[30], 0u);   // BI_RGB
  putLe32(&hdr[34], imgBytes);
  putLe32(&hdr[38], 2835u); // 72 DPI
  putLe32(&hdr[42], 2835u);
}

} // namespace Bmp24Writer

namespace UsbMscSectorBridge {

int32_t transferRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize,
                     uint32_t sectorSize, SectorReadFn readFn, void* ctx,
                     uint32_t* outSectorsTouched) {
  if (outSectorsTouched) *outSectorsTouched = 0;
  if (sectorSize != 512u || !readFn || (bufsize > 0 && !buffer)) return -1;
  if (bufsize == 0) return 0;

  uint8_t* dst = static_cast<uint8_t*>(buffer);
  uint32_t curLba = lba + (offset / 512u);
  uint32_t curOff = offset % 512u;
  uint32_t rem = bufsize;
  uint32_t touched = 0;
  uint8_t bounce[512];

  while (rem > 0) {
    if (curOff == 0 && rem >= 512u) {
      if (!readFn(ctx, curLba, dst)) return -1;
      dst += 512u;
      rem -= 512u;
    } else {
      if (!readFn(ctx, curLba, bounce)) return -1;
      const uint32_t chunk = (512u - curOff < rem) ? (512u - curOff) : rem;
      memcpy(dst, bounce + curOff, chunk);
      dst += chunk;
      rem -= chunk;
      curOff = 0;
    }
    ++curLba;
    ++touched;
  }
  if (outSectorsTouched) *outSectorsTouched = touched;
  return (int32_t)bufsize;
}

int32_t transferWrite(uint32_t lba, uint32_t offset, const uint8_t* buffer, uint32_t bufsize,
                      uint32_t sectorSize, SectorReadFn readFn, SectorWriteFn writeFn,
                      void* ctx, uint32_t* outSectorsTouched) {
  if (outSectorsTouched) *outSectorsTouched = 0;
  if (sectorSize != 512u || !writeFn || (bufsize > 0 && !buffer)) return -1;
  if (bufsize == 0) return 0;

  const uint8_t* src = buffer;
  uint32_t curLba = lba + (offset / 512u);
  uint32_t curOff = offset % 512u;
  uint32_t rem = bufsize;
  uint32_t touched = 0;
  uint8_t bounce[512];

  while (rem > 0) {
    if (curOff == 0 && rem >= 512u) {
      if (!writeFn(ctx, curLba, src)) return -1;
      src += 512u;
      rem -= 512u;
    } else {
      if (!readFn || !readFn(ctx, curLba, bounce)) return -1;
      const uint32_t chunk = (512u - curOff < rem) ? (512u - curOff) : rem;
      memcpy(bounce + curOff, src, chunk);
      if (!writeFn(ctx, curLba, bounce)) return -1;
      src += chunk;
      rem -= chunk;
      curOff = 0;
    }
    ++curLba;
    ++touched;
  }
  if (outSectorsTouched) *outSectorsTouched = touched;
  return (int32_t)bufsize;
}

} // namespace UsbMscSectorBridge

namespace FavoritesBlob {

static uint16_t computeCrc16(const uint8_t* data, size_t len) {
  uint16_t crc = 0xFFFFu;
  for (size_t i = 0; i < len; ++i) {
    crc ^= (uint16_t)data[i] << 8;
    for (int b = 0; b < 8; ++b) {
      crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
    }
  }
  return crc;
}

Record pack(const uint8_t* ids, uint8_t count) {
  Record r{};
  r.magic = kMagic;
  r.version = kVersion;
  r.count = (count > kMaxPinned) ? kMaxPinned : count;
  for (uint8_t i = 0; i < r.count; ++i) {
    r.ids[i] = ids ? ids[i] : 0u;
  }
  r.reserved = 0u;
  r.crc16 = computeCrc16(reinterpret_cast<const uint8_t*>(&r),
                         sizeof(Record) - sizeof(uint16_t));
  return r;
}

bool unpack(const Record& rec, uint8_t maxToolId, uint8_t (&outIds)[kMaxPinned], uint8_t& outCount) {
  if (rec.magic != kMagic || rec.version != kVersion || rec.count > kMaxPinned) {
    return false;
  }
  const uint16_t expected = computeCrc16(reinterpret_cast<const uint8_t*>(&rec),
                                         sizeof(Record) - sizeof(uint16_t));
  if (rec.crc16 != expected) return false;
  for (uint8_t i = 0; i < rec.count; ++i) {
    if (rec.ids[i] >= maxToolId) return false;
  }
  memset(outIds, 0, sizeof(outIds));
  for (uint8_t i = 0; i < rec.count; ++i) {
    outIds[i] = rec.ids[i];
  }
  outCount = rec.count;
  return true;
}

} // namespace FavoritesBlob

#ifdef ARDUINO
#include <Preferences.h>
#include <SD.h>
#include <WebServer.h>
#include <WiFi.h>
#include <time.h>
#include "esp_sleep.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"
#include "Language.h"
#include "QrCodeMini.h"
#include "SdAtomicWrite.h"
#include "SettingsStore.h"
#include "Touchscreen.h"
#include "config.h"
#include "icon.h"
#include "shared.h"
#include "utils.h"

#if BOARD_HAS_ESP32S3 && defined(CONFIG_TINYUSB_ENABLED)
#include <USB.h>
#include <USBMSC.h>
#define DIV_HAS_TINYUSB_MSC 1
#else
#define DIV_HAS_TINYUSB_MSC 0
#endif

// ─────────────────────────────────────────────────────────────────────────────
// 1. PowerAndScreen: Auto-Dim, Light-Sleep, Battery Health & SD Screenshots
// ─────────────────────────────────────────────────────────────────────────────
namespace PowerAndScreen {

namespace {
static constexpr uint16_t kDimPresets[5] = {0, 30, 60, 120, 300};
static bool s_cfgLoaded = false;
static uint8_t s_dimIdx = 2;       // Default: 60s Auto-Dim
static bool s_comboShot = true;    // Hold LEFT + RIGHT for 650ms anywhere
static bool s_dimmedNow = false;
static uint32_t s_chordStartMs = 0;
static bool s_chordTriggered = false;
static uint32_t s_delayedShotAtMs = 0;

static bool s_uiDirty = true;
static int s_focusBtn = 0; // 0=AutoDim cycle, 1=Screenshot Now, 2=Shot in 3s, 3=Light Sleep Now

static void saveConfig() {
  Preferences p;
  if (p.begin("div_pwr", false)) {
    p.putUChar("dimIdx", s_dimIdx);
    p.putBool("chord", s_comboShot);
    p.end();
  }
}

static void parkIdleChipSelects() {
#ifdef CC1101_CS
  pinMode(CC1101_CS, OUTPUT);
  digitalWrite(CC1101_CS, HIGH);
#endif
#ifdef PN532_SS
  pinMode(PN532_SS, OUTPUT);
  digitalWrite(PN532_SS, HIGH);
#endif
#ifdef SD_CS
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);
#endif
}

static bool anyWakeInputDown() {
  int tx = 0, ty = 0;
  if (readTouchXY(tx, ty)) return true;
  return isPhysicalButtonPressed(BTN_UP) || isPhysicalButtonPressed(BTN_DOWN) ||
         isPhysicalButtonPressed(BTN_LEFT) || isPhysicalButtonPressed(BTN_RIGHT) ||
         isPhysicalButtonPressed(BTN_SELECT);
}

static void enterTimedLightSleepLoop() {
  // Poll every 120 ms in light sleep because DIV V2.1 XPT2046 IRQ is unrouted (255)
  // and PCF8574 buttons sit on I2C. Average current drops drastically while waking
  // in <120 ms on any button or touch!
  setBrightness(0);
  neopixelClear();
  parkIdleChipSelects();
  delay(80);
  while (anyWakeInputDown()) {
    delay(20);
  }
  for (;;) {
    esp_sleep_enable_timer_wakeup(120000ULL); // 120 ms
    esp_light_sleep_start();
    if (anyWakeInputDown()) {
      break;
    }
  }
  setBrightness(settings().brightness);
  neopixelApplySettings();
  while (anyWakeInputDown()) {
    delay(15);
  }
}

static String nextScreenshotFilename() {
  if (!SD.exists("/screenshots")) {
    SD.mkdir("/screenshots");
  }
  time_t now = time(nullptr);
  struct tm tinfo {};
  // If GPS RTC sync has set valid UTC date (>= 2024), embed real timestamp!
  if (now > 1704067200 && gmtime_r(&now, &tinfo)) {
    char buf[64];
    snprintf(buf, sizeof(buf), "/screenshots/shot_%04d%02d%02d_%02d%02d%02d.bmp",
             tinfo.tm_year + 1900, tinfo.tm_mon + 1, tinfo.tm_mday,
             tinfo.tm_hour, tinfo.tm_min, tinfo.tm_sec);
    if (!SD.exists(buf)) return String(buf);
  }
  for (uint16_t i = 1; i < 9999; ++i) {
    char buf[44];
    snprintf(buf, sizeof(buf), "/screenshots/shot_%04u.bmp", (unsigned)i);
    if (!SD.exists(buf)) return String(buf);
  }
  return String("/screenshots/shot_last.bmp");
}

} // namespace

void loadConfigOnce() {
  if (s_cfgLoaded) return;
  s_cfgLoaded = true;
  Preferences p;
  if (p.begin("div_pwr", true)) {
    s_dimIdx = p.getUChar("dimIdx", 2);
    if (s_dimIdx >= 5) s_dimIdx = 2;
    s_comboShot = p.getBool("chord", true);
    p.end();
  }
}

uint16_t autoDimSeconds() {
  loadConfigOnce();
  return kDimPresets[s_dimIdx];
}

bool isScreenDimmed() {
  return s_dimmedNow;
}

bool captureScreenshotToSd(String& outPath) {
  if (SdWebUsbDrive::isUsbMscActive()) {
    return false; // Never write FAT32 from ESP32 while USB MSC block device is mounted!
  }
  SdFileIoGuard guard(1200);
  if (!guard.locked()) return false;
  restoreSdAfterSharedSpi();
  if (!isSDCardAvailable()) return false;

  const int32_t w = tft.width();   // 240
  const int32_t h = tft.height();  // 320
  if (w <= 0 || w > 320 || h <= 0 || h > 480) return false;

  outPath = nextScreenshotFilename();
  const String tmpPath = outPath + ".tmp";
  const String bakPath = outPath + ".bak";
  if (SD.exists(tmpPath.c_str())) SD.remove(tmpPath.c_str());
  File f = SD.open(tmpPath.c_str(), FILE_WRITE);
  if (!f) {
    outPath = "";
    return false;
  }

  size_t expectedBytes = 0;
  uint8_t hdr[54];
  Bmp24Writer::buildTopDownHeader(hdr, w, h);
  if (!SdAtomic::writeExact(f, hdr, sizeof(hdr), expectedBytes)) {
    f.close();
    SD.remove(tmpPath.c_str());
    outPath = "";
    return false;
  }

  uint16_t row565[320];
  uint8_t rowBgr[320 * 3];
  const size_t rowBytes = (size_t)(((w * 3) + 3) & ~3);
  memset(rowBgr, 0, sizeof(rowBgr));

  for (int32_t y = 0; y < h; ++y) {
    tft.readRect(0, y, w, 1, row565);
    for (int32_t x = 0; x < w; ++x) {
      // TFT_eSPI::readRect() over SPI returns byte-swapped RGB565 for pushRect()
      // compatibility; unswap before unpacking R5/G6/B5 to BGR888!
      const uint16_t px = Bmp24Writer::unswapSpiRgb565(row565[x]);
      Bmp24Writer::rgb565ToBgr888(px,
                                  rowBgr[x * 3 + 0],
                                  rowBgr[x * 3 + 1],
                                  rowBgr[x * 3 + 2]);
    }
    if (!SdAtomic::writeExact(f, rowBgr, rowBytes, expectedBytes)) {
      f.close();
      SD.remove(tmpPath.c_str());
      outPath = "";
      return false;
    }
  }
  f.flush();
  f.close();
  if (!SdAtomic::verifyAndCommit<fs::SDFS, File>(
          SD, tmpPath.c_str(), outPath.c_str(), bakPath.c_str(), expectedBytes, false)) {
    outPath = "";
    return false;
  }
  soundBeep(3100, 45);
  delay(35);
  soundBeep(3700, 55);
  return true;
}

static bool s_inBgCapture = false;

void serviceBackgroundCapture() {
  if (s_inBgCapture) return;
  loadConfigOnce();
  const uint32_t now = millis();

  // 1. Delayed screenshot timer (captures active screen even inside sub-loops/games!)
  if (s_delayedShotAtMs != 0 && (int32_t)(now - s_delayedShotAtMs) >= 0) {
    s_delayedShotAtMs = 0;
    s_inBgCapture = true;
    String saved;
    if (!captureScreenshotToSd(saved)) {
      soundBeep(900, 85);
    }
    s_inBgCapture = false;
  }

  // 2. Physical chord: Hold LEFT + RIGHT together for 650 ms -> instant BMP screenshot
  if (s_comboShot && isPhysicalButtonPressed(BTN_LEFT) && isPhysicalButtonPressed(BTN_RIGHT)) {
    if (s_chordStartMs == 0) {
      s_chordStartMs = now;
      s_chordTriggered = false;
    } else if (!s_chordTriggered && (now - s_chordStartMs) >= 650u) {
      s_chordTriggered = true;
      s_inBgCapture = true;
      String saved;
      if (!captureScreenshotToSd(saved)) {
        soundBeep(900, 85);
      }
      s_inBgCapture = false;
    }
  } else {
    s_chordStartMs = 0;
    s_chordTriggered = false;
  }
}

void pollGlobal(unsigned long& lastInteractionMs, bool featureActive) {
  loadConfigOnce();
  serviceBackgroundCapture();
  const uint32_t now = millis();

  // 3. Smart Auto-Dim when idle at menus (never dims inside active RF/game screen)
  const uint16_t timeoutSec = kDimPresets[s_dimIdx];
  if (featureActive || timeoutSec == 0) {
    if (s_dimmedNow) {
      s_dimmedNow = false;
      setBrightness(settings().brightness);
    }
    return;
  }

  if (anyWakeInputDown()) {
    lastInteractionMs = now;
    if (s_dimmedNow) {
      s_dimmedNow = false;
      setBrightness(settings().brightness);
      neopixelApplySettings();
    }
    return;
  }

  if (!s_dimmedNow && (now - lastInteractionMs) >= (uint32_t)timeoutSec * 1000UL) {
    s_dimmedNow = true;
    const uint8_t dimLevel = (settings().brightness > 14) ? 10 : (settings().brightness / 2);
    setBrightness(dimLevel);
    neopixelClear();
    parkIdleChipSelects();
  }
}

static String s_statusToast;

static void drawUi() {
  featureClearContent(UI_BG);
  drawStatusBar(readBatteryVoltage(), true);
  setTouchNavLabels("Prev", "Next", "Exit", "Select", "Shot");
  maintainTouchNavBar();

  tft.setTextDatum(TL_DATUM);
  tft.setTextFont(2);
  tft.setTextColor(UI_ICON, UI_BG);
  tft.setCursor(10, 24);
  tft.print("Power & Screen");
  tft.drawFastHLine(10, 43, 220, UI_LINE);

  // Consistent battery metrics matching Status Bar:
  // If IP5306 coarse SOC (0/25/50/75/100%) is present, use it directly without
  // synthesizing a fake voltage and re-mapping through a second curve.
  const int ipPct = readBatteryPercent();
  const float v = (ipPct >= 0) ? -1.0f : readBatteryVoltage();
  const bool chg = ip5306IsCharging();
  const int calPct = (ipPct >= 0)
                         ? ipPct
                         : ((v >= 0.5f) ? BatteryCurve::voltageToPercentCalibrated(v, chg) : -1);
  const bool hasBatt = (calPct >= 0);
  const float estMa = (kDimPresets[s_dimIdx] > 0) ? 44.0f : 72.0f;
  const int mins = hasBatt ? BatteryCurve::estimateRuntimeMinutes(calPct, estMa, 1200.0f) : 0;
  const float tempC = readInternalTemperature();
  const uint32_t freeKb = ESP.getFreeHeap() / 1024u;

  tft.fillRoundRect(10, 48, 220, 76, 7, UI_FG);
  tft.drawRoundRect(10, 48, 220, 76, 7, UI_LINE);

  // Battery progress bar (NÁVRH 01 style)
  tft.fillRoundRect(18, 55, 122, 14, 4, UI_LABLE);
  tft.drawRoundRect(18, 55, 122, 14, 4, UI_LINE);
  if (hasBatt && calPct > 0) {
    const int fillW = (118 * calPct) / 100;
    const uint16_t barCol = (calPct > 35) ? UI_OK : ((calPct > 15) ? D01_AMBER : D01_CORAL);
    tft.fillRoundRect(20, 57, max(4, fillW), 10, 3, barCol);
  }

  char line[64];
  if (!hasBatt) {
    snprintf(line, sizeof(line), "-- (N/A)");
  } else if (ipPct >= 0) {
    snprintf(line, sizeof(line), "%d%% (IP5306)%s", calPct, chg ? "+" : "");
  } else {
    snprintf(line, sizeof(line), "%d%% (%.2fV)%s", calPct, v, chg ? "+" : "");
  }
  tft.setTextFont(1);
  tft.setTextColor(hasBatt ? UI_TEXT : UI_DIM_TEXT, UI_FG);
  tft.setCursor(146, 58);
  tft.printRaw(line);

  tft.setCursor(18, 76);
  tft.setTextColor(D01_BLUE, UI_FG);
  tft.print(tr("Est. Runtime:"));
  if (hasBatt) {
    snprintf(line, sizeof(line), " ~%dh %02dm (%.0fmA)", mins / 60, mins % 60, estMa);
  } else {
    snprintf(line, sizeof(line), " --");
  }
  tft.setTextColor(UI_TEXT, UI_FG);
  tft.printRaw(line);

  snprintf(line, sizeof(line), "SoC: %.1f C   RAM: %u KB", tempC, (unsigned)freeKb);
  tft.setCursor(18, 92);
  tft.printRaw(line);

  tft.setCursor(18, 108);
  tft.setTextColor(UI_DIM_TEXT, UI_FG);
  tft.print(tr(s_comboShot ? "Shortcut: Hold L+R = BMP" : "Shortcut: OFF"));

  // 4 Interactive action rows (y = 132..264)
  static const char* kDimNames[5] = {"OFF", "30s", "1m", "2m", "5m"};
  char dimLabel[48];
  snprintf(dimLabel, sizeof(dimLabel), "%s: [%s]",
           tr("Auto-Dim / Sleep"), tr(kDimNames[s_dimIdx]));

  const char* labels[4] = {
      dimLabel,
      tr("Take Screenshot"),
      tr("Delayed Shot (3s)"),
      tr("Light-Sleep Now"),
  };

  for (int i = 0; i < 4; ++i) {
    const int ry = 132 + i * 33;
    const bool foc = (i == s_focusBtn);
    const uint16_t rBg = foc ? UI_FOCUS_BG : UI_FG;
    const uint16_t rEdge = foc ? UI_ACCENT : UI_LINE;
    tft.fillRoundRect(10, ry, 220, 28, 6, rBg);
    tft.drawRoundRect(10, ry, 220, 28, 6, rEdge);
    if (foc) tft.fillRoundRect(10, ry + 4, 3, 20, 1, UI_ACCENT);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(foc ? UI_ACCENT : UI_TEXT, rBg);
    tft.drawString(labels[i], 120, ry + 14, 2);
  }
  tft.setTextDatum(TL_DATUM);

  if (s_statusToast.length() > 0) {
    tft.setTextFont(1);
    tft.setTextColor(UI_ICON, UI_BG);
    tft.setCursor(12, 268);
    tft.print(s_statusToast);
  }
}

static bool s_pwrPhysSelWasDown = false;
static uint32_t s_pwrLastAutoRefreshMs = 0;

void setup() {
  loadConfigOnce();
  while (isPhysicalButtonPressed(BTN_SELECT)) delay(10);
  s_pwrPhysSelWasDown = false;
  s_focusBtn = 0;
  s_statusToast = "";
  s_uiDirty = true;
  s_pwrLastAutoRefreshMs = millis();
  drawUi();
  s_uiDirty = false;
}

static void triggerAction(int idx) {
  if (idx == 0) {
    s_dimIdx = (uint8_t)((s_dimIdx + 1) % 5);
    saveConfig();
    s_uiDirty = true;
  } else if (idx == 1) {
    String path;
    if (captureScreenshotToSd(path)) {
      s_statusToast = String(tr("Saved to SD!")) + " " + path.substring(13);
    } else {
      s_statusToast = tr("Write failed");
    }
    s_uiDirty = true;
  } else if (idx == 2) {
    s_delayedShotAtMs = millis() + 3000u;
    s_statusToast = tr("3s timer armed");
    soundBeep(2400, 50);
    s_uiDirty = true;
  } else if (idx == 3) {
    enterTimedLightSleepLoop();
    s_statusToast = tr("Woke from Light-Sleep");
    s_uiDirty = true;
  }
}

void loop() {
  // Read each edge source AT MOST ONCE per pass so one-shot touch edges are never lost!
  const bool navExit  = isTouchNavButtonPressedEdge(BTN_SELECT);
  const bool navSel   = isTouchNavButtonPressedEdge(BTN_UP);
  const bool navShot  = isTouchNavButtonPressedEdge(BTN_RIGHT);
  const bool btnPrev  = isButtonPressedEdge(BTN_LEFT) || isPhysicalButtonPressed(BTN_UP);
  const bool btnNext  = isButtonPressedEdge(BTN_DOWN);
  const bool physSel  = isPhysicalButtonPressed(BTN_SELECT);
  const bool physEdge = physSel && !s_pwrPhysSelWasDown;
  s_pwrPhysSelWasDown = physSel;

  if (navExit) {
    feature_exit_requested = true;
    return;
  }
  if (btnPrev) {
    s_focusBtn = (s_focusBtn + 3) % 4;
    s_uiDirty = true;
    delay(140);
  }
  if (btnNext) {
    s_focusBtn = (s_focusBtn + 1) % 4;
    s_uiDirty = true;
    delay(140);
  }
  if (navSel || physEdge) {
    triggerAction(s_focusBtn);
  }
  if (navShot) {
    triggerAction(1); // Quick screenshot button
  }

  int tx = 0, ty = 0;
  if (readTouchXY(tx, ty) && ty < touchNavContentBottomY()) {
    for (int i = 0; i < 4; ++i) {
      const int ry = 132 + i * 33;
      if (tx >= 10 && tx <= 230 && ty >= ry && ty <= ry + 28) {
        s_focusBtn = i;
        triggerAction(i);
        while (isTouchDownDismiss()) delay(10);
        break;
      }
    }
    if (ty >= 98 && ty <= 122 && tx >= 10 && tx <= 230) {
      s_comboShot = !s_comboShot;
      saveConfig();
      s_uiDirty = true;
      while (isTouchDownDismiss()) delay(10);
    }
  }

  // Periodic 1000 ms telemetry refresh so battery %, charging state, temperature & RAM stay live!
  const uint32_t now = millis();
  if ((uint32_t)(now - s_pwrLastAutoRefreshMs) >= 1000u) {
    s_pwrLastAutoRefreshMs = now;
    s_uiDirty = true;
  }

  if (s_uiDirty) {
    drawUi();
    s_uiDirty = false;
  }
  delay(20);
}

} // namespace PowerAndScreen

// ─────────────────────────────────────────────────────────────────────────────
// 2. SdWebUsbDrive: Wireless Web SD File Server (with QR + PIN) & USB-OTG MSC
// ─────────────────────────────────────────────────────────────────────────────
namespace SdWebUsbDrive {

namespace {
enum class DriveMode : uint8_t { WebServer = 0, UsbMsc = 1 };
static DriveMode s_mode = DriveMode::WebServer;
static WebServer* s_srv = nullptr;
static bool s_webRunning = false;
static char s_apSsid[24] = "";
static char s_apPass[12] = "";
static char s_webPin[8] = "";
static uint32_t s_xferFiles = 0;
static File s_uploadFile;
static String s_uploadTargetPath;
static String s_uploadPartPath;
static String s_uploadBakPath;
static size_t s_uploadExpectedBytes = 0;
static bool s_uploadAuthOk = false;
static bool s_uploadWriteOk = false;
static bool s_uploadFinalOk = false;
static bool s_showQrOverlay = false;
static bool s_dirty = true;
static bool s_drivePhysSelWasDown = false;
static bool s_usbForceConfirmPending = false;

#if DIV_HAS_TINYUSB_MSC
static USBMSC s_msc;
static bool s_mscActive = false;
static volatile bool s_mscHostMounted = false;
static volatile bool s_mscEjected = false;
static volatile uint32_t s_mscReads = 0;
static volatile uint32_t s_mscWrites = 0;

static bool sdRawReadCb(void*, uint32_t lba, uint8_t* dst512) {
  return SD.readRAW(dst512, lba);
}
static bool sdRawWriteCb(void*, uint32_t lba, const uint8_t* src512) {
  return SD.writeRAW(const_cast<uint8_t*>(src512), lba);
}

static int32_t onMscRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
  if (s_mscEjected) return -1;
  uint32_t touched = 0;
  const int32_t res = UsbMscSectorBridge::transferRead(
      lba, offset, buffer, bufsize, SD.sectorSize(), sdRawReadCb, nullptr, &touched);
  if (res >= 0 && touched > 0) {
    s_mscHostMounted = true;
    s_mscReads += touched;
  }
  return res;
}

static int32_t onMscWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
  if (s_mscEjected) return -1;
  uint32_t touched = 0;
  const int32_t res = UsbMscSectorBridge::transferWrite(
      lba, offset, buffer, bufsize, SD.sectorSize(), sdRawReadCb, sdRawWriteCb, nullptr, &touched);
  if (res >= 0 && touched > 0) {
    s_mscHostMounted = true;
    s_mscWrites += touched;
  }
  return res;
}

static bool onMscStartStop(uint8_t power_condition, bool start, bool load_eject) {
  (void)power_condition;
  if (load_eject) {
    if (!start) {
      s_mscHostMounted = false;
      s_mscEjected = true;
      s_msc.mediaPresent(false);
    } else {
      s_mscEjected = false;
      s_mscHostMounted = true;
    }
    s_dirty = true;
  }
  return true;
}
#endif

static String sanitizeSdPath(String p) {
  p.trim();
  if (!p.startsWith("/")) p = "/" + p;
  while (p.indexOf("..") >= 0) p.replace("..", "");
  while (p.indexOf("//") >= 0) p.replace("//", "/");
  return p;
}

static bool checkWebPin() {
  if (!s_srv) return false;
  if (s_srv->hasArg("pin") && s_srv->arg("pin") == s_webPin) return true;
  if (s_srv->hasHeader("X-DIV-PIN") && s_srv->header("X-DIV-PIN") == s_webPin) return true;
  return false;
}

static void registerWebRoutes() {
  static const char* kHdrKeys[] = {"X-DIV-PIN"};
  s_srv->collectHeaders(kHdrKeys, 1);

  s_srv->on("/", HTTP_GET, []() {
    static const char kHtml[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>DIV V2.1 SD Manager</title>
<style>
body{font-family:system-ui,sans-serif;background:#090e16;color:#edf3f8;margin:0;padding:16px}
.card{max-width:720px;margin:0 auto;background:#121b28;border:1px solid #213044;border-radius:12px;padding:16px}
h2{margin:0 0 10px;color:#3ce8b5;font-size:19px}
.row{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:12px;align-items:center}
input,button{background:#070b11;color:#edf3f8;border:1px solid #213044;border-radius:7px;padding:8px 11px;font-size:14px}
button{background:#3ce8b5;color:#090e16;font-weight:700;border:none;cursor:pointer}
button.sec{background:#19283a;color:#edf3f8}
button.del{background:#f87171;color:#090e16;padding:4px 8px;font-size:12px}
table{width:100%;border-collapse:collapse;font-size:14px}
td,th{padding:8px 6px;border-bottom:1px solid #213044;text-align:left}
a{color:#3ce8b5;text-decoration:none}
#drop{border:2px dashed #213044;border-radius:9px;padding:14px;text-align:center;margin-bottom:12px;color:#7f93aa}
</style></head><body><div class="card">
<h2>MK SIGNAL DIV V2.1 — SD Card</h2>
<div class="row">
  <input id="pin" placeholder="6-digit PIN from TFT" maxlength="6" style="width:155px">
  <input id="dir" value="/" style="flex:1">
  <button onclick="loadDir()">Open</button>
  <button class="sec" onclick="mkDir()">+ Folder</button>
</div>
<div id="drop">Drag & drop files (.sub, .nfc, .ir, .gpx, .txt) or <input type="file" id="fi" multiple onchange="upFiles(this.files)"></div>
<div id="stat" style="font-size:12px;color:#9bb0b3;margin-bottom:8px">Enter PIN shown on device screen.</div>
<table><thead><tr><th>Name</th><th>Size</th><th>Action</th></tr></thead><tbody id="tb"></tbody></table>
</div>
<script>
const $=id=>document.getElementById(id);
function pin(){return $('pin').value.trim();}
function esc(s){return String(s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;').replace(/'/g,'&#39;');}
async function loadDir(p){
  if(p)$('dir').value=p;
  const r=await fetch('/api/list?dir='+encodeURIComponent($('dir').value)+'&pin='+encodeURIComponent(pin()));
  if(!r.ok){$('stat').textContent='Auth failed — check 6-digit PIN on TFT';return;}
  const j=await r.json();
  $('stat').textContent=`SD Used: ${j.usedMB} MB / ${j.totalMB} MB | Dir: ${j.dir}`+(j.truncated?' (showing first 256 items)':'');
  let h='';
  if(j.dir!=='/'){const up=j.dir.split('/').slice(0,-1).join('/')||'/';h+=`<tr><td colspan="3"><a href="#" data-dir="${encodeURIComponent(up)}" onclick="loadDir(decodeURIComponent(this.dataset.dir));return false">.. (Up)</a></td></tr>`;}
  for(const e of j.items){
    const full=(j.dir==='/'?'':j.dir)+'/'+e.n;
    const enc=encodeURIComponent(full);
    if(e.d) h+=`<tr><td>📁 <a href="#" data-dir="${enc}" onclick="loadDir(decodeURIComponent(this.dataset.dir));return false">${esc(e.n)}</a></td><td>DIR</td><td></td></tr>`;
    else h+=`<tr><td>📄 <a href="/api/dl?path=${enc}&pin=${encodeURIComponent(pin())}">${esc(e.n)}</a></td><td>${e.s} B</td><td><button class="del" data-p="${enc}" onclick="delF(decodeURIComponent(this.dataset.p))">Del</button></td></tr>`;
  }
  $('tb').innerHTML=h;
}
async function delF(p){if(!confirm('Delete '+p+'?'))return;const r=await fetch('/api/rm?path='+encodeURIComponent(p)+'&pin='+encodeURIComponent(pin()),{method:'POST'});if(!r.ok)$('stat').textContent='Delete failed';loadDir();}
async function mkDir(){const n=prompt('Folder name:');if(!n)return;const p=($('dir').value==='/'?'':$('dir').value)+'/'+n;await fetch('/api/mkdir?path='+encodeURIComponent(p)+'&pin='+encodeURIComponent(pin()),{method:'POST'});loadDir();}
async function upFiles(files){
  let errs=0;
  for(const f of files){
    const fd=new FormData();fd.append('f',f,f.name);
    $('stat').textContent='Uploading '+f.name+'...';
    const r=await fetch('/api/up?dir='+encodeURIComponent($('dir').value)+'&pin='+encodeURIComponent(pin()),{method:'POST',body:fd});
    if(!r.ok){errs++;$('stat').textContent='Upload failed for '+f.name+' ('+(await r.text())+')';}
  }
  if(!errs) loadDir();
}
const dz=$('drop');dz.ondragover=e=>{e.preventDefault();};dz.ondrop=e=>{e.preventDefault();upFiles(e.dataTransfer.files);};
</script></body></html>)HTML";
    s_srv->send_P(200, "text/html", kHtml);
  });

  s_srv->on("/api/list", HTTP_GET, []() {
    if (!checkWebPin()) { s_srv->send(403, "text/plain", "PIN"); return; }
    SdFileIoGuard guard(1000);
    restoreSdAfterSharedSpi();
    const String dirPath = sanitizeSdPath(s_srv->arg("dir"));
    File dir = SD.open(dirPath.c_str());
    if (!dir || !dir.isDirectory()) {
      s_srv->send(404, "application/json", "{\"items\":[],\"truncated\":false}");
      return;
    }
    auto jsonEsc = [](String s) -> String {
      s.replace("\\", "\\\\");
      s.replace("\"", "\\\"");
      return s;
    };
    String json = "{\"dir\":\"" + jsonEsc(dirPath) + "\",\"totalMB\":" +
                  String((uint32_t)(SD.totalBytes() / (1024ULL * 1024ULL))) +
                  ",\"usedMB\":" +
                  String((uint32_t)(SD.usedBytes() / (1024ULL * 1024ULL))) +
                  ",\"items\":[";
    bool first = true;
    bool truncated = false;
    for (int count = 0;; ++count) {
      File entry = dir.openNextFile();
      if (!entry) break;
      if (count >= 256) {
        truncated = true;
        entry.close();
        break;
      }
      String nm = String(entry.name());
      const int slash = nm.lastIndexOf('/');
      if (slash >= 0) nm = nm.substring(slash + 1);
      if (!first) json += ",";
      first = false;
      json += "{\"n\":\"" + jsonEsc(nm) + "\",\"d\":" + (entry.isDirectory() ? "true" : "false") +
              ",\"s\":" + String((uint32_t)entry.size()) + "}";
      entry.close();
    }
    dir.close();
    json += "],\"truncated\":";
    json += (truncated ? "true}" : "false}");
    s_srv->send(200, "application/json", json);
  });

  s_srv->on("/api/dl", HTTP_GET, []() {
    if (!checkWebPin()) { s_srv->send(403, "text/plain", "PIN"); return; }
    SdFileIoGuard guard(1500);
    restoreSdAfterSharedSpi();
    const String path = sanitizeSdPath(s_srv->arg("path"));
    File f = SD.open(path.c_str(), FILE_READ);
    if (!f || f.isDirectory()) { s_srv->send(404, "text/plain", "Not found"); return; }
    String fn = path.substring(path.lastIndexOf('/') + 1);
    s_srv->sendHeader("Content-Disposition", "attachment; filename=\"" + fn + "\"");
    s_srv->streamFile(f, "application/octet-stream");
    f.close();
    ++s_xferFiles;
    s_dirty = true;
  });

  s_srv->on("/api/rm", HTTP_POST, []() {
    if (!checkWebPin()) { s_srv->send(403, "text/plain", "PIN"); return; }
    SdFileIoGuard guard(1000);
    restoreSdAfterSharedSpi();
    const String path = sanitizeSdPath(s_srv->arg("path"));
    const bool ok = (path != "/") && SD.remove(path.c_str());
    s_srv->send(ok ? 200 : 400, "text/plain", ok ? "OK" : "ERR");
  });

  s_srv->on("/api/mkdir", HTTP_POST, []() {
    if (!checkWebPin()) { s_srv->send(403, "text/plain", "PIN"); return; }
    SdFileIoGuard guard(1000);
    restoreSdAfterSharedSpi();
    const String path = sanitizeSdPath(s_srv->arg("path"));
    const bool ok = SD.mkdir(path.c_str());
    s_srv->send(ok ? 200 : 400, "text/plain", ok ? "OK" : "ERR");
  });

  s_srv->on("/api/up", HTTP_POST,
    []() {
      if (!s_uploadAuthOk) {
        s_srv->send(403, "text/plain", "PIN");
      } else if (!s_uploadFinalOk) {
        s_srv->send(500, "text/plain", "SD_WRITE_ERROR");
      } else {
        s_srv->send(200, "text/plain", "OK");
      }
    },
    []() {
      HTTPUpload& up = s_srv->upload();
      if (up.status == UPLOAD_FILE_START) {
        s_uploadAuthOk = checkWebPin();
        s_uploadWriteOk = false;
        s_uploadFinalOk = false;
        s_uploadExpectedBytes = 0;
        s_uploadTargetPath = "";
        s_uploadPartPath = "";
        if (!s_uploadAuthOk) return;
        restoreSdAfterSharedSpi();
        if (!isSDCardAvailable()) return;
        String dir = sanitizeSdPath(s_srv->arg("dir"));
        if (!dir.endsWith("/")) dir += "/";
        String fn = up.filename;
        const int sl = fn.lastIndexOf('/');
        if (sl >= 0) fn = fn.substring(sl + 1);
        fn.trim();
        if (fn.isEmpty()) return;
        s_uploadTargetPath = sanitizeSdPath(dir + fn);
        // Use dedicated hidden staging/rollback names so uploading "x.bin" never
        // deletes a user's own pre-existing "x.bin.bak" file!
        s_uploadPartPath = sanitizeSdPath(dir + ".__div_upload.part");
        s_uploadBakPath  = sanitizeSdPath(dir + ".__div_upload.bak");
        if (SD.exists(s_uploadPartPath.c_str())) SD.remove(s_uploadPartPath.c_str());
        s_uploadFile = SD.open(s_uploadPartPath.c_str(), FILE_WRITE);
        s_uploadWriteOk = (bool)s_uploadFile;
      } else if (up.status == UPLOAD_FILE_WRITE) {
        if (s_uploadAuthOk && s_uploadWriteOk && s_uploadFile) {
          if (!SdAtomic::writeExact(s_uploadFile, up.buf, up.currentSize, s_uploadExpectedBytes)) {
            s_uploadWriteOk = false;
          }
        }
      } else if (up.status == UPLOAD_FILE_END) {
        if (s_uploadFile) {
          s_uploadFile.flush();
          s_uploadFile.close();
          if (s_uploadWriteOk && s_uploadTargetPath.length() > 1) {
            if (SdAtomic::verifyAndCommit<fs::SDFS, File>(
                    SD, s_uploadPartPath.c_str(), s_uploadTargetPath.c_str(),
                    s_uploadBakPath.c_str(), s_uploadExpectedBytes, false)) {
              s_uploadFinalOk = true;
              ++s_xferFiles;
              s_dirty = true;
            }
          } else if (s_uploadPartPath.length() > 1) {
            SD.remove(s_uploadPartPath.c_str());
          }
        }
      } else if (up.status == UPLOAD_FILE_ABORTED) {
        s_uploadWriteOk = false;
        s_uploadFinalOk = false;
        if (s_uploadFile) {
          s_uploadFile.close();
        }
        if (s_uploadPartPath.length() > 1 && SD.exists(s_uploadPartPath.c_str())) {
          SD.remove(s_uploadPartPath.c_str());
        }
      }
    });
}

static void startWebMode() {
#if DIV_HAS_TINYUSB_MSC
  if (s_mscActive) {
    s_msc.end();
    s_mscActive = false;
  }
#endif
  restoreSdAfterSharedSpi();
  const uint32_t rnd = esp_random();
  snprintf(s_apSsid, sizeof(s_apSsid), "DIV-SD-%04X", (unsigned)(rnd & 0xFFFFu));
  snprintf(s_apPass, sizeof(s_apPass), "%08u", (unsigned)((esp_random() % 90000000u) + 10000000u));
  snprintf(s_webPin, sizeof(s_webPin), "%06u", (unsigned)((esp_random() % 900000u) + 100000u));

  WiFi.mode(WIFI_AP);
  WiFi.softAP(s_apSsid, s_apPass);
  if (!s_srv) s_srv = new WebServer(80);
  registerWebRoutes();
  s_srv->begin();
  s_webRunning = true;
  s_mode = DriveMode::WebServer;
  s_dirty = true;
}

static void stopWebMode() {
  if (s_srv) {
    s_srv->stop();
    delete s_srv;
    s_srv = nullptr;
  }
  if (s_webRunning) {
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    s_webRunning = false;
  }
}

static void startUsbMscMode() {
  stopWebMode();
  s_mode = DriveMode::UsbMsc;
  restoreSdAfterSharedSpi();
#if DIV_HAS_TINYUSB_MSC
  if (isSDCardAvailable() && SD.numSectors() > 0) {
    s_mscReads = 0;
    s_mscWrites = 0;
    s_mscHostMounted = false;
    s_mscEjected = false;
    s_msc.vendorID("MKSIGNAL");
    s_msc.productID("DIV_V2_SD");
    s_msc.productRevision("2.1");
    s_msc.onRead(onMscRead);
    s_msc.onWrite(onMscWrite);
    s_msc.onStartStop(onMscStartStop);
    s_msc.mediaPresent(true);
    s_msc.begin(SD.numSectors(), SD.sectorSize());
    USB.begin();
    s_mscActive = true;
  }
#endif
  s_dirty = true;
}

static void drawDriveUi() {
  featureClearContent(UI_BG);
  drawStatusBar(readBatteryVoltage(), true);
  setTouchNavLabels("Mode", "QR", "Exit", "Refresh", nullptr);
  maintainTouchNavBar();

  tft.setTextDatum(TL_DATUM);
  tft.setTextFont(2);
  tft.setTextColor(UI_ICON, UI_BG);
  tft.setCursor(10, 24);
  tft.print("Web/USB SD Drive");

  // Mode tabs (NÁVRH 01 pill tabs)
  const bool webTab = (s_mode == DriveMode::WebServer);
  tft.fillRoundRect(10, 46, 108, 24, 6, webTab ? UI_ACCENT : UI_FG);
  tft.drawRoundRect(10, 46, 108, 24, 6, webTab ? UI_ACCENT : UI_LINE);
  tft.fillRoundRect(122, 46, 108, 24, 6, !webTab ? UI_ACCENT : UI_FG);
  tft.drawRoundRect(122, 46, 108, 24, 6, !webTab ? UI_ACCENT : UI_LINE);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(webTab ? UI_ON_ACCENT : UI_DIM_TEXT, webTab ? UI_ACCENT : UI_FG);
  tft.drawString(tr("Web File Server"), 64, 58, 1);
  tft.setTextColor(!webTab ? UI_ON_ACCENT : UI_DIM_TEXT, !webTab ? UI_ACCENT : UI_FG);
  tft.drawString(tr("USB Mass Storage"), 176, 58, 1);
  tft.setTextDatum(TL_DATUM);

  if (webTab) {
    if (s_showQrOverlay) {
      char wifiPayload[80];
      snprintf(wifiPayload, sizeof(wifiPayload), "WIFI:T:WPA;S:%s;P:%s;;", s_apSsid, s_apPass);
      QrCodeMini::QrMatrix qr;
      if (QrCodeMini::encodeText(wifiPayload, qr)) {
        QrCodeMini::drawOnTft(120, 162, 154, qr);
      }
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(UI_TEXT, UI_BG);
      tft.drawString(String(s_apSsid) + "  PIN: " + s_webPin, 120, 256, 1);
      tft.setTextColor(UI_DIM_TEXT, UI_BG);
      tft.drawString("Tap screen / QR to return", 120, 274, 1);
      tft.setTextDatum(TL_DATUM);
      return;
    }

    tft.fillRoundRect(10, 76, 220, 128, 7, UI_FG);
    tft.drawRoundRect(10, 76, 220, 128, 7, UI_LINE);
    tft.setTextFont(1);
    tft.setTextColor(D01_BLUE, UI_FG);
    tft.setCursor(18, 84);  tft.print("SSID:");
    tft.setTextColor(UI_TEXT, UI_FG);
    tft.setCursor(74, 84);  tft.print(s_apSsid);

    tft.setTextColor(D01_BLUE, UI_FG);
    tft.setCursor(18, 100); tft.print("WPA2:");
    tft.setTextColor(UI_TEXT, UI_FG);
    tft.setCursor(74, 100); tft.print(s_apPass);

    tft.setTextColor(D01_BLUE, UI_FG);
    tft.setCursor(18, 116); tft.print("URL:");
    tft.setTextColor(UI_ACCENT, UI_FG);
    tft.setCursor(74, 116); tft.print("http://192.168.4.1");

    tft.setTextColor(D01_BLUE, UI_FG);
    tft.setCursor(18, 134); tft.print(tr("One-Time PIN:"));
    tft.setTextFont(2);
    tft.setTextColor(D01_AMBER, UI_FG);
    tft.setCursor(18, 148); tft.print(s_webPin);

    tft.setTextFont(1);
    tft.setTextColor(UI_TEXT, UI_FG);
    char stats[48];
    snprintf(stats, sizeof(stats), "Clients: %d  |  Files: %u",
             (int)WiFi.softAPgetStationNum(), (unsigned)s_xferFiles);
    tft.setCursor(18, 172); tft.print(stats);

    const uint32_t totMb = isSDCardAvailable() ? (uint32_t)(SD.totalBytes() / (1024ULL * 1024ULL)) : 0;
    const uint32_t useMb = isSDCardAvailable() ? (uint32_t)(SD.usedBytes() / (1024ULL * 1024ULL)) : 0;
    snprintf(stats, sizeof(stats), "SD: %u / %u MB", (unsigned)useMb, (unsigned)totMb);
    tft.setCursor(18, 188); tft.print(stats);

    // Big QR pill button
    tft.fillRoundRect(10, 214, 220, 32, 7, UI_ACCENT);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(UI_ON_ACCENT, UI_ACCENT);
    tft.drawString(tr("Show QR Code"), 120, 230, 2);
    tft.setTextDatum(TL_DATUM);
  } else {
    tft.fillRoundRect(10, 76, 220, 152, 5, UI_FG);
    tft.drawRoundRect(10, 76, 220, 152, 5, UI_LINE);
    tft.setTextFont(2);
    tft.setTextColor(UI_ICON, UI_FG);
    tft.setCursor(18, 86);
    tft.print(tr("USB Mass Storage"));
    tft.setTextFont(1);
    tft.setTextColor(UI_TEXT, UI_FG);
#if DIV_HAS_TINYUSB_MSC
    tft.setCursor(18, 112);
    if (!s_mscActive) {
      tft.setTextColor(D01_CORAL, UI_FG);
      tft.print(tr("SD not mounted"));
    } else if (s_mscEjected) {
      tft.setTextColor(D01_AMBER, UI_FG);
      tft.print(tr("Safely ejected by host"));
    } else if (s_mscHostMounted) {
      tft.setTextColor(UI_OK, UI_FG);
      tft.print(tr("Mounted on Host PC"));
    } else {
      tft.setTextColor(D01_BLUE, UI_FG);
      tft.print(tr("Waiting for USB Host..."));
    }
    tft.setTextColor(UI_TEXT, UI_FG);
    char ioBuf[64];
    snprintf(ioBuf, sizeof(ioBuf), "Read sectors:  %u", (unsigned)s_mscReads);
    tft.setCursor(18, 134); tft.printRaw(ioBuf);
    snprintf(ioBuf, sizeof(ioBuf), "Write sectors: %u", (unsigned)s_mscWrites);
    tft.setCursor(18, 150); tft.printRaw(ioBuf);
    tft.setTextColor(LIGHT_GRAY, UI_FG);
    tft.setCursor(18, 174);
    tft.print(tr("Plug USB-C OTG cable into PC."));
    tft.setCursor(18, 190);
    tft.print(tr("Eject safely on PC before Exit."));
#else
    tft.setCursor(18, 116);
    tft.print("TinyUSB OTG requires ESP32-S3");
    tft.setCursor(18, 132);
    tft.print("with ARDUINO_USB_MODE=0.");
    tft.setCursor(18, 154);
    tft.setTextColor(UI_ICON, UI_FG);
    tft.print("Use Web File Server tab above!");
#endif
  }
}

} // namespace

bool isUsbMscActive() {
#if DIV_HAS_TINYUSB_MSC
  return s_mscActive && !s_mscEjected;
#else
  return false;
#endif
}

void setup() {
  while (isPhysicalButtonPressed(BTN_SELECT)) delay(10);
  s_drivePhysSelWasDown = false;
  s_usbForceConfirmPending = false;
  s_xferFiles = 0;
  s_showQrOverlay = false;
  startWebMode();
  drawDriveUi();
  s_dirty = false;
}

void loop() {
  if (s_webRunning && s_srv) {
    s_srv->handleClient();
  }

  auto guardUsbHostEject = [&]() -> bool {
#if DIV_HAS_TINYUSB_MSC
    if (s_mode == DriveMode::UsbMsc && s_mscActive && s_mscHostMounted && !s_mscEjected) {
      if (!s_usbForceConfirmPending) {
        s_usbForceConfirmPending = true;
        soundBeep(950, 75);
        showNotification(tr("USB Mass Storage"), tr("Eject safely on PC before Exit."));
        while (isNotificationVisible()) {
          int cx = 0, cy = 0;
          if (readTouchXY(cx, cy)) {
            if (notificationHandleTouch(cx, cy) != NotificationAction::None) {
              hideNotification();
              break;
            }
          }
          if (isPhysicalButtonPressed(BTN_SELECT) || isPhysicalButtonPressed(BTN_LEFT)) {
            hideNotification();
            break;
          }
          delay(15);
        }
        while (isPhysicalButtonPressed(BTN_SELECT) || isPhysicalButtonPressed(BTN_LEFT) || isTouchDownDismiss()) {
          delay(10);
        }
        resetTouchNavHeldState();
        s_dirty = true;
        return false; // Require a second explicit press if host hasn't ejected yet
      }
    }
#endif
    s_usbForceConfirmPending = false;
    return true;
  };

  // Read each edge ONCE so Exit works reliably on both Touch Nav and physical SELECT!
  const bool navExit  = isTouchNavButtonPressedEdge(BTN_SELECT);
  const bool physNow  = isPhysicalButtonPressed(BTN_SELECT);
  const bool physExit = physNow && !s_drivePhysSelWasDown;
  s_drivePhysSelWasDown = physNow;

  if (navExit || physExit) {
    if (s_showQrOverlay) {
      s_showQrOverlay = false;
      s_dirty = true;
    } else if (guardUsbHostEject()) {
      feature_exit_requested = true;
      return;
    }
  }
  if (isButtonPressedEdge(BTN_LEFT)) {
    s_showQrOverlay = false;
    if (s_mode == DriveMode::WebServer) {
      s_usbForceConfirmPending = false;
      startUsbMscMode();
    } else if (guardUsbHostEject()) {
      startWebMode();
    }
  }
  if (isButtonPressedEdge(BTN_DOWN) && s_mode == DriveMode::WebServer) {
    s_showQrOverlay = !s_showQrOverlay;
    s_dirty = true;
  }
  if (isButtonPressedEdge(BTN_UP)) {
    s_dirty = true;
  }

  int tx = 0, ty = 0;
  if (readTouchXY(tx, ty) && ty < touchNavContentBottomY()) {
    if (s_showQrOverlay) {
      s_showQrOverlay = false;
      s_dirty = true;
    } else if (ty >= 44 && ty <= 72) {
      if (tx < 120 && s_mode != DriveMode::WebServer) {
        if (guardUsbHostEject()) startWebMode();
      } else if (tx >= 120 && s_mode != DriveMode::UsbMsc) {
        s_usbForceConfirmPending = false;
        startUsbMscMode();
      }
    } else if (s_mode == DriveMode::WebServer && ty >= 212 && ty <= 250) {
      s_showQrOverlay = true;
      s_dirty = true;
    }
    while (isTouchDownDismiss()) delay(10);
  }

  static uint32_t s_lastRefresh = 0;
  if (millis() - s_lastRefresh > 1500u) {
    s_lastRefresh = millis();
    if (!s_showQrOverlay) s_dirty = true;
  }

  if (s_dirty) {
    drawDriveUi();
    s_dirty = false;
  }
  delay(8);
}

void shutdown() {
  stopWebMode();
#if DIV_HAS_TINYUSB_MSC
  if (s_mscActive) {
    s_msc.mediaPresent(false);
    s_msc.end();
    s_mscActive = false;
  }
#endif
  restoreSdAfterSharedSpi();
}

} // namespace SdWebUsbDrive

// ─────────────────────────────────────────────────────────────────────────────
// 3. FavoritesUI: 1-Tap Pinned Tool Launcher & Editor
// ─────────────────────────────────────────────────────────────────────────────
namespace FavoritesUI {

namespace {

struct ToolCatalogEntry {
  FavToolId id;
  const char* labelKey;
  const unsigned char* icon;
};

static const ToolCatalogEntry kCatalog[(size_t)FavToolId::Count] = {
    {FavToolId::WifiScanner,        "WiFi Scanner",       bitmap_icon_jammer},
    {FavToolId::WifiWaterfall,      "2.4GHz Waterfall",   bitmap_icon_window_oscillograph},
    {FavToolId::ArpScanner,         "ARP Scanner",        bitmap_icon_list},
    {FavToolId::PacketMonitor,      "Packet Monitor",     bitmap_icon_wifi},
    {FavToolId::BleScanner,         "BLE Scanner",        bitmap_icon_graph},
    {FavToolId::BleDucky,           "BLE Rubber Ducky",   bitmap_icon_rubber_ducky},
    {FavToolId::MacroPad,           "Macro Pad",          bitmap_icon_selection},
    {FavToolId::SubGhzWaterfall,    "RF Waterfall",       bitmap_icon_window_oscillograph},
    {FavToolId::PulseAnalyzer,      "Pulse Analyzer",     bitmap_icon_chart_dot},
    {FavToolId::SubGhzSaved,        "Saved Profile",      bitmap_icon_antenna},
    {FavToolId::IrLearningRemote,   "Learning Remote",    bitmap_icon_remote_control},
    {FavToolId::IrUniversal,        "Universal Controller", bitmap_icon_led},
    {FavToolId::NfcCardReader,      "Card Reader",        bitmap_icon_rfid_chip},
    {FavToolId::NfcNdefStudio,      "NDEF & QR Studio",   bitmap_icon_dot_matrix},
    {FavToolId::GpsTrackLogger,     "GPX Track Logger",   bitmap_icon_satellite},
    {FavToolId::GpsWaypointCompass, "Waypoint Compass",   bitmap_icon_follow},
    {FavToolId::GpsSatellites,      "Satellite Scanner",  bitmap_icon_satellite_dish},
    {FavToolId::SdWebUsbDrive,      "Web/USB SD Drive",   bitmap_icon_document_gear},
    {FavToolId::PowerAndScreen,     "Power & Screen",     bitmap_icon_contrast},
    {FavToolId::SdFileManager,      "SD File Manager",    bitmap_icon_undo},
};

static constexpr uint8_t kMaxPinned = FavoritesBlob::kMaxPinned;
static uint8_t s_pinned[kMaxPinned];
static uint8_t s_pinnedCount = 0;
static bool s_favLoaded = false;

static bool saveFavorites() {
  Preferences p;
  if (!p.begin("div_fav", false)) return false;
  const FavoritesBlob::Record rec = FavoritesBlob::pack(s_pinned, s_pinnedCount);
  const size_t wr = p.putBytes("blob", &rec, sizeof(rec));
  p.end();
  return wr == sizeof(rec);
}

static void loadFavorites() {
  if (s_favLoaded) return;
  s_favLoaded = true;
  Preferences p;
  if (p.begin("div_fav", true)) {
    FavoritesBlob::Record rec{};
    const size_t rd = p.getBytes("blob", &rec, sizeof(rec));
    if (rd == sizeof(rec) &&
        FavoritesBlob::unpack(rec, (uint8_t)FavToolId::Count, s_pinned, s_pinnedCount)) {
      p.end();
      return;
    }
    // One-time migration from legacy separate cnt/ids keys if both succeed and validate
    const uint8_t legacyCnt = p.getUChar("cnt", 0xFFu);
    uint8_t legacyIds[kMaxPinned] = {0};
    if (legacyCnt <= kMaxPinned && p.getBytes("ids", legacyIds, kMaxPinned) == kMaxPinned) {
      bool valid = true;
      for (uint8_t i = 0; i < legacyCnt; ++i) {
        if (legacyIds[i] >= (uint8_t)FavToolId::Count) { valid = false; break; }
      }
      if (valid) {
        memcpy(s_pinned, legacyIds, kMaxPinned);
        s_pinnedCount = legacyCnt;
        p.end();
        (void)saveFavorites();
        return;
      }
    }
    p.end();
  }
  // Useful factory defaults showcasing the best diagnostic & new V2.1 tools
  const FavToolId defs[7] = {
      FavToolId::WifiWaterfall,
      FavToolId::SubGhzWaterfall,
      FavToolId::PulseAnalyzer,
      FavToolId::NfcNdefStudio,
      FavToolId::IrLearningRemote,
      FavToolId::GpsTrackLogger,
      FavToolId::SdWebUsbDrive,
  };
  s_pinnedCount = 7;
  for (uint8_t i = 0; i < 7; ++i) s_pinned[i] = (uint8_t)defs[i];
}

static bool isToolPinned(FavToolId id) {
  for (uint8_t i = 0; i < s_pinnedCount; ++i) {
    if (s_pinned[i] == (uint8_t)id) return true;
  }
  return false;
}

static void togglePinTool(FavToolId id) {
  uint8_t backup[kMaxPinned];
  memcpy(backup, s_pinned, sizeof(backup));
  const uint8_t backupCount = s_pinnedCount;

  bool changed = false;
  for (uint8_t i = 0; i < s_pinnedCount; ++i) {
    if (s_pinned[i] == (uint8_t)id) {
      for (uint8_t j = i; j + 1 < s_pinnedCount; ++j) s_pinned[j] = s_pinned[j + 1];
      --s_pinnedCount;
      changed = true;
      break;
    }
  }
  if (!changed && s_pinnedCount < kMaxPinned) {
    s_pinned[s_pinnedCount++] = (uint8_t)id;
    changed = true;
  }
  if (changed && !saveFavorites()) {
    memcpy(s_pinned, backup, sizeof(s_pinned));
    s_pinnedCount = backupCount;
    soundBeep(900, 75);
    showNotification(tr("Favorites"), tr("Save failed"));
  }
}

static const ToolCatalogEntry& entryFor(FavToolId id) {
  const size_t idx = ((size_t)id < (size_t)FavToolId::Count) ? (size_t)id : 0;
  return kCatalog[idx];
}

} // namespace

bool runModalAndPick(FavToolId& outLaunch) {
  loadFavorites();
  bool editMode = false;
  int sel = 0;
  int editPage = 0;
  bool dirty = true;

  setTouchButtonInputEnabled(true);
  const uint32_t drainStart = millis();
  while ((isPhysicalButtonPressed(BTN_SELECT) || isTouchDownDismiss()) &&
         (uint32_t)(millis() - drainStart) < 1000u) {
    delay(10);
  }
  resetTouchNavHeldState();
  bool physSelWasDown = false;

  for (;;) {
    if (dirty) {
      featureClearContent(UI_BG);
      drawStatusBar(readBatteryVoltage(), true);
      if (!editMode) {
        setTouchNavLabels("Edit", "Next", "Exit", "Prev", "Open");
      } else {
        setTouchNavLabels("Back", "Next", "Exit", "Prev", "Toggle");
      }
      maintainTouchNavBar();

      tft.setTextDatum(TL_DATUM);
      tft.setTextFont(2);
      tft.setTextColor(UI_ICON, UI_BG);
      tft.setCursor(10, 22);
      tft.print(editMode ? tr("Add / Edit") : tr("Favorites"));

      // Top-right Edit / Done pill
      tft.fillRoundRect(156, 21, 74, 20, 4, UI_FG);
      tft.drawRoundRect(156, 21, 74, 20, 4, UI_ICON);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(UI_ICON, UI_FG);
      tft.drawString(editMode ? tr("Back") : tr("Add / Edit"), 193, 31, 1);
      tft.setTextDatum(TL_DATUM);
      tft.drawFastHLine(10, 44, 220, UI_LINE);

      if (!editMode) {
        const int totalRows = (int)s_pinnedCount;
        if (sel >= totalRows) sel = (totalRows > 0) ? (totalRows - 1) : 0;
        for (int i = 0; i < totalRows; ++i) {
          const auto& e = entryFor((FavToolId)s_pinned[i]);
          const int ry = 50 + i * 33;
          const bool foc = (i == sel);
          const uint16_t rBg = foc ? UI_FOCUS_BG : UI_FG;
          tft.fillRoundRect(10, ry, 220, 29, 6, rBg);
          tft.drawRoundRect(10, ry, 220, 29, 6, foc ? UI_ACCENT : UI_LINE);
          tft.drawBitmap(18, ry + 6, e.icon, 16, 16, foc ? UI_ACCENT : D01_AMBER);
          tft.setTextColor(foc ? UI_ACCENT : UI_TEXT, rBg);
          tft.setCursor(42, ry + 6);
          tft.print(e.labelKey);
          const int cx = 218, cy = ry + 14;
          const uint16_t cc = foc ? UI_ACCENT : UI_DIM_TEXT;
          tft.drawLine(cx - 2, cy - 3, cx + 1, cy, cc);
          tft.drawLine(cx + 1, cy, cx - 2, cy + 3, cc);
        }
      } else {
        constexpr int kPerPage = 7;
        const int start = editPage * kPerPage;
        for (int row = 0; row < kPerPage; ++row) {
          const int idx = start + row;
          if (idx >= (int)FavToolId::Count) break;
          const auto& e = kCatalog[idx];
          const bool pinned = isToolPinned(e.id);
          const bool foc = (idx == sel);
          const int ry = 50 + row * 31;
          const uint16_t rBg = foc ? UI_FOCUS_BG : UI_FG;
          tft.fillRoundRect(10, ry, 220, 27, 6, rBg);
          tft.drawRoundRect(10, ry, 220, 27, 6, foc ? UI_ACCENT : UI_LINE);
          tft.fillRoundRect(18, ry + 7, 13, 13, 3, pinned ? UI_ACCENT : UI_LABLE);
          tft.drawRoundRect(18, ry + 7, 13, 13, 3, pinned ? UI_ACCENT : UI_LINE);
          if (pinned) {
            tft.drawLine(21, ry + 13, 23, ry + 16, UI_ON_ACCENT);
            tft.drawLine(23, ry + 16, 28, ry + 10, UI_ON_ACCENT);
          }
          tft.setTextColor(foc ? UI_ACCENT : UI_TEXT, rBg);
          tft.setCursor(38, ry + 5);
          tft.print(e.labelKey);
        }
        // Page indicator
        char pg[24];
        snprintf(pg, sizeof(pg), "%d / 3  (%u/%u)", editPage + 1, (unsigned)s_pinnedCount, (unsigned)kMaxPinned);
        tft.setTextFont(1);
        tft.setTextColor(LIGHT_GRAY, UI_BG);
        tft.setCursor(14, 272);
        tft.print(pg);
        tft.fillRoundRect(156, 268, 74, 18, 3, UI_FG);
        tft.setTextDatum(MC_DATUM);
        tft.setTextColor(UI_TEXT, UI_FG);
        tft.drawString(tr("Next Page"), 193, 277, 1);
        tft.setTextDatum(TL_DATUM);
      }
      dirty = false;
    }

    if (isTouchNavButtonPressedEdge(BTN_SELECT)) {
      setTouchButtonInputEnabled(false);
      return false;
    }

    const bool physSelNow = isPhysicalButtonPressed(BTN_SELECT);
    const bool physSelEdge = physSelNow && !physSelWasDown;
    physSelWasDown = physSelNow;

    if (isButtonPressedEdge(BTN_LEFT)) {
      editMode = !editMode;
      sel = 0;
      editPage = 0;
      dirty = true;
    } else if (isButtonPressedEdge(BTN_DOWN)) {
      const int lim = editMode ? (int)FavToolId::Count : (int)s_pinnedCount;
      if (lim > 0) sel = (sel + 1) % lim;
      if (editMode) editPage = sel / 7;
      dirty = true;
    } else if (isButtonPressedEdge(BTN_UP)) {
      const int lim = editMode ? (int)FavToolId::Count : (int)s_pinnedCount;
      if (lim > 0) sel = (sel - 1 + lim) % lim;
      if (editMode) editPage = sel / 7;
      dirty = true;
    } else if (isButtonPressedEdge(BTN_RIGHT) || physSelEdge) {
      if (physSelEdge) {
        while (isPhysicalButtonPressed(BTN_SELECT)) delay(10);
        physSelWasDown = false;
      }
      if (!editMode && s_pinnedCount > 0) {
        outLaunch = (FavToolId)s_pinned[sel];
        setTouchButtonInputEnabled(false);
        return true;
      } else if (editMode) {
        togglePinTool((FavToolId)sel);
        dirty = true;
      }
    }

    int tx = 0, ty = 0;
    if (readTouchXY(tx, ty) && ty < touchNavContentBottomY()) {
      if (ty >= 18 && ty <= 44 && tx >= 150) {
        editMode = !editMode;
        sel = 0;
        editPage = 0;
        dirty = true;
      } else if (!editMode) {
        for (int i = 0; i < (int)s_pinnedCount; ++i) {
          const int ry = 50 + i * 33;
          if (ty >= ry && ty <= ry + 29 && tx >= 10 && tx <= 230) {
            outLaunch = (FavToolId)s_pinned[i];
            while (isTouchDownDismiss()) delay(10);
            setTouchButtonInputEnabled(false);
            return true;
          }
        }
      } else {
        if (ty >= 264 && tx >= 150) {
          editPage = (editPage + 1) % 3;
          sel = editPage * 7;
          dirty = true;
        } else {
          for (int row = 0; row < 7; ++row) {
            const int idx = editPage * 7 + row;
            if (idx >= (int)FavToolId::Count) break;
            const int ry = 50 + row * 31;
            if (ty >= ry && ty <= ry + 27 && tx >= 10 && tx <= 230) {
              sel = idx;
              togglePinTool((FavToolId)idx);
              dirty = true;
              break;
            }
          }
        }
      }
      while (isTouchDownDismiss()) delay(10);
    }

    delay(18);
  }
}

} // namespace FavoritesUI
#endif
