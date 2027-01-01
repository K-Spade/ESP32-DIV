#include <Arduino.h>
#include <HardwareSerial.h>
#include <TFT_eSPI.h>
#include <math.h>
#include <stdint.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <string>

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include "mbedtls/base64.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_wifi.h"
#include "driver/gpio.h"

#include "BleCompat.h"

#include <sys/time.h>
#include <time.h>
#include "gps.h"
#include "icon.h"
#include "KeyboardUI.h"
#include "RfAndGpsTools.h"
#include "SdAtomicWrite.h"
#include "shared.h"
#include "Touchscreen.h"
#include "utils.h"

#ifndef GPS_UART_NUM
#define GPS_UART_NUM 2
#endif
#ifndef GPS_UART_BAUD
#define GPS_UART_BAUD 9600
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static HardwareSerial gpsSerial(GPS_UART_NUM);
static bool gWardSuppressBottomTouchExit = false;
static SemaphoreHandle_t s_gpsUartMutex = nullptr;
static bool s_gpsUartActive = false;

static bool gpsUartTake(TickType_t wait = pdMS_TO_TICKS(250)) {
  if (!s_gpsUartMutex) s_gpsUartMutex = xSemaphoreCreateRecursiveMutex();
  return s_gpsUartMutex &&
         xSemaphoreTakeRecursive(s_gpsUartMutex, wait) == pdTRUE;
}

static void gpsUartGive() {
  if (s_gpsUartMutex) xSemaphoreGiveRecursive(s_gpsUartMutex);
}

// DIV V2.1 multiplexes GPS_TX and PN532_SS on GPIO5. NFC teardown parks that
// line as an output-high chip select, which prevents the UART from seeing NMEA.
// Explicitly release/reset it every time GPS takes ownership.
static bool gpsBeginUartLocked(bool verbose) {
  // Do not tear down and reinstall an already active driver. Apart from being
  // unnecessary, a second install after Wi-Fi/NimBLE have fragmented the heap
  // can make Arduino's internal ESP_ERROR_CHECK abort the whole device.
  if (s_gpsUartActive) return true;

  const uint32_t freeHeap = ESP.getFreeHeap();
  const uint32_t largestBlock =
      heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  if (freeHeap < 6000u || largestBlock < 2048u) {
    Serial.printf("[gps] UART start refused: low heap=%u largest=%u\n",
                  (unsigned)freeHeap, (unsigned)largestBlock);
    return false;
  }
  gpsSerial.end();
  // NMEA at 9600 baud needs only a modest queue. A 4096-byte UART buffer was
  // being allocated after Auto Scan had initialised NimBLE and Wardriver had
  // initialised Wi-Fi/FatFS; on the no-PSRAM DIV that fragmented heap enough
  // for uart_driver_install() to abort the whole device. 1024 bytes still
  // holds roughly one second of NMEA while leaving headroom for the IDF event
  // queue and foreground scan task.
  gpsSerial.setRxBufferSize(1024);
  Serial.printf("[gps] UART preflight heap=%u largest=%u\n",
                (unsigned)ESP.getFreeHeap(),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  gpio_reset_pin((gpio_num_t)GPS_UART_RX);
  pinMode(GPS_UART_RX, INPUT_PULLUP);
  delay(2);
  gpsSerial.begin(GPS_UART_BAUD, SERIAL_8N1, GPS_UART_RX, GPS_UART_TX);
  s_gpsUartActive = true;
  if (verbose) {
    Serial.printf("[gps] UART%d %u baud RX=%d TX=%d (shared GPIO5 acquired)\n",
                  GPS_UART_NUM, GPS_UART_BAUD, GPS_UART_RX, GPS_UART_TX);
  }
  return true;
}

static bool gpsBeginUart() {
  if (!gpsUartTake(pdMS_TO_TICKS(1000))) return false;
  const bool ok = gpsBeginUartLocked(true);
  gpsUartGive();
  return ok;
}

static void gpsEndUart() {
  if (!gpsUartTake(pdMS_TO_TICKS(1000))) return;
  gpsSerial.end();
  s_gpsUartActive = false;
  gpsUartGive();
}

static void gpsForceReleaseAfterTaskDelete() {
  // Only used after forcibly deleting the sole Wardriver worker. A deleted
  // task may have owned the recursive mutex, so rebuild it rather than leave
  // every later GPS/SD feature permanently locked out.
  gpsSerial.end();
  s_gpsUartActive = false;
  if (s_gpsUartMutex) {
    vSemaphoreDelete(s_gpsUartMutex);
    s_gpsUartMutex = nullptr;
  }
  gpio_reset_pin((gpio_num_t)GPS_UART_RX);
  pinMode(GPS_UART_RX, INPUT_PULLUP);
}

namespace {

constexpr size_t kLineCap = 128;
constexpr uint32_t kRedrawMs = 450;

constexpr int kGfxTop = 22;
constexpr int kMaxSatRows = 48;
constexpr int kSnrBarMax = 50;

constexpr int kSkyRDefault = 52;
constexpr int kSkyCyDefault = 110;
constexpr int kSkyCyBig = 118;
constexpr int kSkyRBig = 70;
constexpr int kListRowsVisible = 9;

constexpr int kUiPad = 5;
constexpr int kUiGap = 3;
constexpr int kHeaderY = 2;
constexpr int kTabsY = 24;
constexpr int kCardsY = 46;
constexpr int kCardH = 29;
constexpr int kBodyTop = 82;

constexpr uint32_t kNavCooldownMs = 520;

char lineBuf[kLineCap];
size_t lineLen = 0;

enum : uint8_t {
  SYS_GPS = 0,
  SYS_GLO,
  SYS_GAL,
  SYS_BDS,
  SYS_QZS,
  SYS_UNK,
};

struct SatRow {
  uint8_t prn;
  uint8_t system;
  int16_t elev;
  int16_t azim;
  int16_t snr;
  bool inSolution;
};

SatRow rows[kMaxSatRows];
int rowCount = 0;
uint32_t lastGsvMs = 0;

enum class ViewMode : uint8_t { Combined = 0, SkyOnly, ListOnly };
ViewMode viewMode = ViewMode::Combined;
int listScroll = 0;
uint32_t lastViewBtnMs = 0;

static bool prevHwLeft = false;
static bool prevHwRight = false;
static bool prevHwUp = false;
static bool prevHwDown = false;
static bool touchNavArm = true;

char utcStr[12] = "--:--:--";
char dateStr[12] = "--/--/--";
float hdopLive = -1.f;
float pdopLive = -1.f;
uint8_t fixQuality = 0;
uint8_t gsaFixMode = 1;
uint8_t satsUsedGga = 0;
double navLat = NAN;
double navLon = NAN;
float navAltM = NAN;
float navSpeedKmh = 0.0f;
float navCourseDeg = 0.0f;
bool rmcNavValid = false;
bool rtcSyncedFromGps = false;
char lastIso8601Utc[25] = "";
uint32_t lastNavMs = 0;

bool verifyNmeaChecksum(const char* s) {
  if (!s || s[0] != '$') return false;
  const char* star = strchr(s, '*');
  if (!star || !star[1] || !star[2]) {
    // Allow synthetic/unchecksummed test lines only if '*' is omitted
    return star == nullptr;
  }
  auto hexVal = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
  };
  const int hi = hexVal(star[1]);
  const int lo = hexVal(star[2]);
  if (hi < 0 || lo < 0) return false;
  uint8_t calc = 0;
  for (const char* p = s + 1; p < star; ++p) {
    calc ^= static_cast<uint8_t>(*p);
  }
  return calc == static_cast<uint8_t>((hi << 4) | lo);
}

void stripChecksum(char* s) {
  char* star = strchr(s, '*');
  if (star) {
    *star = '\0';
  }
  char* cr = strchr(s, '\r');
  if (cr) {
    *cr = '\0';
  }
}

int splitCommaFields(char* s, const char** fields, int maxFields) {
  int nf = 0;
  fields[nf++] = s;
  for (; *s && nf < maxFields; ++s) {
    if (*s == ',') {
      *s = '\0';
      fields[nf++] = s + 1;
    }
  }
  return nf;
}

uint8_t talkerSystem(char c1, char c2) {
  if (c1 == 'G' && c2 == 'P') {
    return SYS_GPS;
  }
  if (c1 == 'G' && c2 == 'L') {
    return SYS_GLO;
  }
  if (c1 == 'G' && c2 == 'A') {
    return SYS_GAL;
  }
  if (c1 == 'G' && c2 == 'B') {
    return SYS_BDS;
  }
  if (c1 == 'G' && c2 == 'Q') {
    return SYS_QZS;
  }
  if (c1 == 'G' && c2 == 'N') {
    return SYS_GPS;
  }
  return SYS_UNK;
}

const char* systemShortTag(uint8_t sys) {
  switch (sys) {
    case SYS_GPS:
      return "GPS";
    case SYS_GLO:
      return "GLO";
    case SYS_GAL:
      return "GAL";
    case SYS_BDS:
      return "BDS";
    case SYS_QZS:
      return "QZS";
    default:
      return "?";
  }
}

uint16_t baseColorForSystem(uint8_t sys) {
  // NÁVRH 01 GNSS constellation colors (ESP32-DIV-Design-01.pdf 016, 080-082):
  switch (sys) {
    case SYS_GPS:
      return D01_MINT;
    case SYS_GLO:
      return D01_AMBER;
    case SYS_GAL:
      return D01_BLUE;
    case SYS_BDS:
      return D01_VIOLET;
    case SYS_QZS:
      return D01_PINK;
    default:
      return UI_DIM_TEXT;
  }
}

static uint16_t scaleRgb565(uint16_t c, int num, int den) {
  if (den <= 0) {
    return c;
  }
  uint16_t r = ((c >> 11) & 0x1F);
  uint16_t g = ((c >> 5) & 0x3F);
  uint16_t b = (c & 0x1F);
  r = (uint16_t)((r * num) / den);
  g = (uint16_t)((g * num) / den);
  b = (uint16_t)((b * num) / den);
  return (uint16_t)((r << 11) | (g << 5) | b);
}

uint16_t snrTint(uint16_t base, int16_t snr) {
  if (snr < 0) {
    return scaleRgb565(base, 10, 16);
  }
  int k = snr;
  if (k > 45) {
    k = 45;
  }
  uint8_t bump = (uint8_t)(k * 3 / 2);
  uint16_t r = ((base >> 11) & 0x1F);
  uint16_t g = ((base >> 5) & 0x3F);
  uint16_t b = (base & 0x1F);
  r = (uint16_t)min(31, (int)r + (bump >> 3));
  g = (uint16_t)min(63, (int)g + (bump >> 2));
  b = (uint16_t)min(31, (int)b + (bump >> 3));
  return (uint16_t)((r << 11) | (g << 5) | b);
}

void parseOptionalInt16(const char* p, int16_t& out) {
  if (!p || !*p) {
    out = -1;
    return;
  }
  out = (int16_t)strtol(p, nullptr, 10);
}

double dmToDeg(const char* dm, char dir) {
  if (!dm || !*dm || (dir != 'N' && dir != 'S' && dir != 'E' && dir != 'W')) {
    return NAN;
  }
  double v = strtod(dm, nullptr);
  int deg = (int)(v / 100.0);
  double minutes = v - (double)deg * 100.0;
  double dec = (double)deg + minutes / 60.0;
  if (dir == 'S' || dir == 'W') {
    dec = -dec;
  }
  return dec;
}

void formatUtcFromField(const char* field) {
  if (!field || strlen(field) < 6) {
    strncpy(utcStr, "--:--:--", sizeof(utcStr));
    return;
  }
  int h = (field[0] - '0') * 10 + (field[1] - '0');
  int m = (field[2] - '0') * 10 + (field[3] - '0');
  int s = (field[4] - '0') * 10 + (field[5] - '0');
  snprintf(utcStr, sizeof(utcStr), "%02d:%02d:%02d", h, m, s);
}

void formatDateFromRmc(const char* field) {
  if (!field || strlen(field) < 6) {
    strncpy(dateStr, "--/--/--", sizeof(dateStr));
    return;
  }
  char dd[3] = {field[0], field[1], '\0'};
  char mm[3] = {field[2], field[3], '\0'};
  char yy[3] = {field[4], field[5], '\0'};
  snprintf(dateStr, sizeof(dateStr), "%s/%s/%s", dd, mm, yy);
}

void purgeConstellation(uint8_t sys) {
  int w = 0;
  for (int i = 0; i < rowCount; ++i) {
    if (rows[i].system != sys) {
      rows[w++] = rows[i];
    }
  }
  rowCount = w;
}

void clearSolutionFlags(uint8_t sys) {
  for (int i = 0; i < rowCount; ++i) {
    if (rows[i].system == sys) {
      rows[i].inSolution = false;
    }
  }
}

void markSolution(uint8_t sys, int prn) {
  if (prn <= 0 || prn > 255) {
    return;
  }
  for (int i = 0; i < rowCount; ++i) {
    if (rows[i].system == sys && rows[i].prn == (uint8_t)prn) {
      rows[i].inSolution = true;
      break;
    }
  }
}

bool handleGsvSentence(char* sentence) {
  if (sentence[0] != '$' || strlen(sentence) < 12 || !verifyNmeaChecksum(sentence)) {
    return false;
  }
  /* $xxGSV,t,m,n,... after talker IDs (GP, GN, GL, ...) */
  if (!(sentence[3] == 'G' && sentence[4] == 'S' && sentence[5] == 'V' &&
        sentence[6] == ',')) {
    return false;
  }

  stripChecksum(sentence);
  uint8_t sys = talkerSystem(sentence[1], sentence[2]);

  const char* fields[28];
  int nf = splitCommaFields(sentence, fields, (int)ARRAY_SIZE(fields));
  if (nf < 4) {
    return false;
  }

  int totalMsgs = (int)strtol(fields[1], nullptr, 10);
  int msgNum = (int)strtol(fields[2], nullptr, 10);
  (void)strtol(fields[3], nullptr, 10);

  if (totalMsgs >= 1 && msgNum == 1 && sys != SYS_UNK) {
    purgeConstellation(sys);
  }

  for (int i = 4; i + 3 < nf; i += 4) {
    int prn = (int)strtol(fields[i], nullptr, 10);
    if (prn <= 0 || prn > 255) {
      continue;
    }

    int16_t elev = -1, azim = -1, snr = -1;
    parseOptionalInt16(fields[i + 1], elev);
    parseOptionalInt16(fields[i + 2], azim);
    if (fields[i + 3][0] != '\0') {
      parseOptionalInt16(fields[i + 3], snr);
    }

    int idx = rowCount;
    for (int j = 0; j < rowCount; ++j) {
      if (rows[j].system == sys && rows[j].prn == (uint8_t)prn) {
        idx = j;
        break;
      }
    }
    if (idx == rowCount && rowCount < kMaxSatRows) {
      rowCount++;
    }
    if (idx < kMaxSatRows) {
      rows[idx].prn = (uint8_t)prn;
      rows[idx].system = sys;
      rows[idx].elev = elev;
      rows[idx].azim = azim;
      rows[idx].snr = snr;
    }
  }

  lastGsvMs = millis();
  return true;
}

bool handleGsaSentence(char* sentence) {
  if (sentence[0] != '$' || strlen(sentence) < 10 || !verifyNmeaChecksum(sentence)) {
    return false;
  }
  if (!(sentence[3] == 'G' && sentence[4] == 'S' && sentence[5] == 'A' &&
        sentence[6] == ',')) {
    return false;
  }

  stripChecksum(sentence);
  uint8_t sys = talkerSystem(sentence[1], sentence[2]);

  const char* fields[24];
  int nf = splitCommaFields(sentence, fields, (int)ARRAY_SIZE(fields));
  if (nf < 7) {
    return false;
  }

  gsaFixMode = (uint8_t)strtol(fields[2], nullptr, 10);
  if (gsaFixMode > 3) {
    gsaFixMode = 1;
  }

  // NMEA 2.3/3.0 has 18 fields (3..14 PRNs, 15=PDOP, 16=HDOP, 17=VDOP).
  // NMEA 4.10+ (u-blox M8/M9/M10) adds field 18 = systemId (1=GPS,2=GLO,3=GAL,4=BDS).
  if (nf >= 19 && fields[18][0] >= '1' && fields[18][0] <= '5') {
    switch (fields[18][0]) {
      case '1': sys = SYS_GPS; break;
      case '2': sys = SYS_GLO; break;
      case '3': sys = SYS_GAL; break;
      case '4': sys = SYS_BDS; break;
      case '5': sys = SYS_QZS; break;
    }
  }
  const int dopBase = (nf >= 19) ? 15 : (nf - 3);
  if (dopBase < 3) {
    return false;
  }

  clearSolutionFlags(sys);

  const int prnEnd = (dopBase > 15) ? 15 : dopBase;
  for (int i = 3; i < prnEnd; ++i) {
    if (!fields[i][0]) {
      continue;
    }
    int prn = (int)strtol(fields[i], nullptr, 10);
    markSolution(sys, prn);
  }

  if (fields[dopBase][0]) {
    pdopLive = strtof(fields[dopBase], nullptr);
  }
  if (fields[dopBase + 1][0]) {
    hdopLive = strtof(fields[dopBase + 1], nullptr);
  }

  lastNavMs = millis();
  return true;
}

static unsigned long lastValidFixMs = 0;

static bool hasFreshGpsFix(uint32_t maxAgeMs = 5000UL) {
  return !isnan(navLat) && !isnan(navLon) &&
         (rmcNavValid || fixQuality > 0) &&
         lastValidFixMs != 0UL &&
         (uint32_t)(millis() - lastValidFixMs) <= maxAgeMs;
}

bool handleGgaSentence(char* sentence) {
  if (sentence[0] != '$' || strlen(sentence) < 14 || !verifyNmeaChecksum(sentence)) {
    return false;
  }
  if (!(sentence[3] == 'G' && sentence[4] == 'G' && sentence[5] == 'A' &&
        sentence[6] == ',')) {
    return false;
  }

  stripChecksum(sentence);

  const char* fields[20];
  int nf = splitCommaFields(sentence, fields, (int)ARRAY_SIZE(fields));
  if (nf < 10) {
    return false;
  }

  formatUtcFromField(fields[1]);

  char ns = fields[3][0];
  char ew = fields[5][0];
  navLat = dmToDeg(fields[2], ns);
  navLon = dmToDeg(fields[4], ew);

  fixQuality = (uint8_t)strtol(fields[6], nullptr, 10);
  satsUsedGga = (uint8_t)strtol(fields[7], nullptr, 10);
  if (fields[8][0]) {
    float h = strtof(fields[8], nullptr);
    if (h >= 0.f && h < 99.f) {
      hdopLive = h;
    }
  }
  navAltM = NAN;
  if (fields[9][0]) {
    navAltM = strtof(fields[9], nullptr);
  }

  lastNavMs = millis();
  if (fixQuality > 0 && !isnan(navLat) && !isnan(navLon)) {
    lastValidFixMs = lastNavMs;
  }
  return true;
}

bool handleRmcSentence(char* sentence) {
  if (sentence[0] != '$' || strlen(sentence) < 12 || !verifyNmeaChecksum(sentence)) {
    return false;
  }
  if (!(sentence[3] == 'R' && sentence[4] == 'M' && sentence[5] == 'C' &&
        sentence[6] == ',')) {
    return false;
  }

  // Sync ESP32-S3 hardware RTC automatically when valid UTC date/time arrives!
  int64_t epochSec = 0;
  char isoTmp[25] = "";
  if (GpsGeoCodec::parseRmcUtcToUnix(sentence, epochSec, isoTmp)) {
    snprintf(lastIso8601Utc, sizeof(lastIso8601Utc), "%s", isoTmp);
    if (!rtcSyncedFromGps && epochSec > 1704067200LL) {
      struct timeval tv {};
      tv.tv_sec = (time_t)epochSec;
      tv.tv_usec = 0;
      settimeofday(&tv, nullptr);
      rtcSyncedFromGps = true;
    }
  }

  stripChecksum(sentence);

  const char* fields[14];
  int nf = splitCommaFields(sentence, fields, (int)ARRAY_SIZE(fields));
  if (nf < 10) {
    return false;
  }

  formatUtcFromField(fields[1]);
  rmcNavValid = (fields[2][0] == 'A');

  char ns = fields[4][0];
  char ew = fields[6][0];
  navLat = dmToDeg(fields[3], ns);
  navLon = dmToDeg(fields[5], ew);
  if (fields[7][0]) {
    navSpeedKmh = strtof(fields[7], nullptr) * 1.852f;
  }
  if (fields[8][0]) {
    navCourseDeg = strtof(fields[8], nullptr);
  }

  formatDateFromRmc(fields[9]);

  lastNavMs = millis();
  if (rmcNavValid && !isnan(navLat) && !isnan(navLon)) {
    lastValidFixMs = lastNavMs;
  }
  return true;
}

void dispatchNmeaLine(char* line) {
  if (line[0] != '$' || strlen(line) < 7) {
    return;
  }
  char t4 = line[3];
  char t5 = line[4];
  char t6 = line[5];

  if (t4 == 'G' && t5 == 'S' && t6 == 'V') {
    handleGsvSentence(line);
    return;
  }
  if (t4 == 'G' && t5 == 'S' && t6 == 'A') {
    handleGsaSentence(line);
    return;
  }
  if (t4 == 'G' && t5 == 'G' && t6 == 'A') {
    handleGgaSentence(line);
    return;
  }
  if (t4 == 'R' && t5 == 'M' && t6 == 'C') {
    handleRmcSentence(line);
    return;
  }
}

static int snrSortKey(int16_t snr) {
  return snr < 0 ? -999 : (int)snr;
}

void sortRowsBySnr() {
  for (int i = 0; i + 1 < rowCount; ++i) {
    for (int j = i + 1; j < rowCount; ++j) {
      if (snrSortKey(rows[j].snr) > snrSortKey(rows[i].snr)) {
        SatRow t = rows[i];
        rows[i] = rows[j];
        rows[j] = t;
      }
    }
  }
}

static int countSnrKnown() {
  int n = 0;
  for (int i = 0; i < rowCount; ++i) {
    if (rows[i].snr >= 0) {
      n++;
    }
  }
  return n;
}

int countInSolutionTotal() {
  int n = 0;
  for (int i = 0; i < rowCount; ++i) {
    if (rows[i].inSolution) {
      n++;
    }
  }
  return n;
}

void feedSerial() {
  // Wardriver pauses UART2 briefly while GPIO5 is used as PN532/CC1101 chip
  // select during an SD transaction. Never read HardwareSerial concurrently
  // with that end()/begin() transition.
  if (!gpsUartTake(pdMS_TO_TICKS(20))) return;
  if (!s_gpsUartActive) {
    gpsUartGive();
    return;
  }
  while (gpsSerial.available()) {
    char c = (char)gpsSerial.read();
    if (c == '\n') {
      lineBuf[lineLen] = '\0';
      if (lineLen > 0) {
        dispatchNmeaLine(lineBuf);
      }
      lineLen = 0;
      continue;
    }
    if (c == '\r') {
      continue;
    }
    if (lineLen + 1 < kLineCap) {
      lineBuf[lineLen++] = c;
    } else {
      lineLen = 0;
    }
  }
  gpsUartGive();
}

template<typename Gfx>
void drawFixBadgeGx(Gfx& g, const int PW, int x, int y) {
  (void)x;
  const char* tag = "NOFIX";
  uint16_t fg = D01_AMBER;
  const bool hasFix = fixQuality > 0 ||
                      (rmcNavValid && !isnan(navLat) && !isnan(navLon));
  if (hasFix) {
    fg = UI_OK;
    tag = (gsaFixMode == 3) ? "FIX 3D" :
          (gsaFixMode == 2) ? "FIX 2D" : "FIX";
  }

  const int bw = 46;
  const int bh = 15;
  const int bx = PW - kUiPad - bw;
  const int by = y - 3;
  const uint16_t bg = hasFix ? UI_FOCUS_BG : UI_FG;
  g.fillRoundRect(bx, by, bw, bh, 5, bg);
  g.drawRoundRect(bx, by, bw, bh, 5, fg);
  g.setTextFont(1);
  g.setTextSize(1);
  g.setTextDatum(MC_DATUM);
  g.setTextColor(fg, bg);
  g.drawString(tag, bx + bw / 2, by + bh / 2);
  g.setTextDatum(TL_DATUM);
}

template<typename Gfx>
void drawSkyPlotGx(Gfx& g, int cx, int cy, int R) {
  // NÁVRH 01 GNSS Skyplot radar disc (016, 080, 081):
  g.fillCircle(cx, cy, R, UI_LABLE);
  g.drawCircle(cx, cy, R, UI_LINE);
  for (int el = 30; el <= 60; el += 30) {
    int rr = R * (90 - el) / 90;
    if (rr > 2) {
      g.drawCircle(cx, cy, rr, UI_LINE);
    }
  }

  g.drawLine(cx, cy - R, cx, cy + R, UI_LINE);
  g.drawLine(cx - R, cy, cx + R, cy, UI_LINE);

  const int triGap = 8;
  const int triHalf = 3;
  const int triLen = 6;
  const int nTipY = cy - R - triGap;
  const int sTipY = cy + R + triGap;
  const int wTipX = cx - R - triGap;
  const int eTipX = cx + R + triGap;

  g.fillTriangle(cx, nTipY, cx - triHalf, nTipY + triLen,
                 cx + triHalf, nTipY + triLen, UI_ACCENT);
  g.fillTriangle(cx, sTipY, cx - triHalf, sTipY - triLen,
                 cx + triHalf, sTipY - triLen, UI_DIM_TEXT);
  g.fillTriangle(wTipX, cy, wTipX + triLen, cy - triHalf,
                 wTipX + triLen, cy + triHalf, UI_DIM_TEXT);
  g.fillTriangle(eTipX, cy, eTipX - triLen, cy - triHalf,
                 eTipX - triLen, cy + triHalf, UI_DIM_TEXT);

  g.setTextFont(1);
  g.setTextSize(1);
  g.setTextDatum(MC_DATUM);
  g.setTextColor(UI_ACCENT, UI_LABLE);
  const int labelInset = 9;
  g.drawString("N", cx, cy - R + labelInset);
  g.setTextColor(UI_DIM_TEXT, UI_LABLE);
  g.drawString("S", cx, cy + R - labelInset);
  g.drawString("W", cx - R + labelInset, cy);
  g.drawString("E", cx + R - labelInset, cy);

  g.fillCircle(cx, cy, 2, UI_ACCENT);

  for (int i = 0; i < rowCount; ++i) {
    int16_t el = rows[i].elev;
    int16_t az = rows[i].azim;
    bool posEstimated = false;

    if (az == 360) {
      az = 0;
    }

    /* Many receivers omit elev/az until the SV is tracked; still show a dot */
    if (el < 0 || el > 90 || az < 0 || az > 359) {
      uint32_t seed =
          ((uint32_t)rows[i].prn * 251u + 17u) ^
          ((uint32_t)rows[i].system * 131071u + (uint32_t)i * 65537u);
      seed ^= seed >> 16;
      seed *= 2654435761u;
      az = (int16_t)(seed % 360u);
      el = (int16_t)(12 + ((seed >> 11) % 34u)); // 12°–45° (inside horizon ring)
      posEstimated = true;
    }

    double azRad = (double)az * M_PI / 180.0;
    float rr = (float)R * (float)(90 - el) / 90.f;
    int sx = cx + (int)(rr * sin(azRad));
    int sy = cy - (int)(rr * cos(azRad));

    uint16_t bc = baseColorForSystem(rows[i].system);
    uint16_t fill = snrTint(bc, rows[i].snr);
    /* Elev/az missing: keep hue, wash slightly darker (not flat grey) */
    if (posEstimated) {
      fill = scaleRgb565(fill, 12, 16);
    }

    int mr = 4;
    if (!posEstimated && rows[i].snr >= 0) {
      mr += rows[i].snr / 20;
      if (mr > 7) {
        mr = 7;
      }
    }

    g.fillCircle(sx, sy, mr, fill);
    g.drawCircle(sx, sy, mr, posEstimated ? UI_DIM_TEXT : (uint16_t)BLACK);

    if (rows[i].inSolution) {
      g.drawCircle(sx, sy, mr + 2, WHITE);
    }
    // PRNs are listed in SNR strip — avoids overlapping labels on sky plot.
  }
}

template<typename Gfx>
void drawLegendStripGx(Gfx& g, const int PW, int y) {
  g.setTextFont(1);
  g.setTextSize(1);
  g.setTextDatum(TL_DATUM);

  struct {
    uint8_t sys;
    const char* name;
  } items[] = {{SYS_GPS, "GPS"}, {SYS_GLO, "GL"}, {SYS_GAL, "GA"},
               {SYS_BDS, "BD"}, {SYS_QZS, "QZ"}};

  int x = 4;
  for (unsigned i = 0; i < ARRAY_SIZE(items); ++i) {
    uint16_t c = baseColorForSystem(items[i].sys);
    g.fillRect(x, y + 1, 7, 7, c);
    g.drawRect(x, y + 1, 7, 7, UI_LINE);
    g.setTextColor(UI_DIM_TEXT, FEATURE_BG);
    g.drawString(items[i].name, x + 9, y);
    x += 36;
    if (x > PW - 50) {
      break;
    }
  }

  g.setTextColor(UI_DIM_TEXT, FEATURE_BG);
  g.drawString("ring=fix", x + 2, y);
}

template<typename Gfx>
void drawSnrTableGx(Gfx& g, const int PW, const int PH, int yStart, int maxRows,
                    int startIdx, int footerReserve) {
  sortRowsBySnr();
  const int barX = 54;
  const int barW = PW - barX - 30;
  const int rowH = 13;

  int y = yStart;
  int drawn = 0;
  const int ymax = PH - footerReserve;
  for (int i = startIdx; i < rowCount && drawn < maxRows; ++i) {
    if (y + rowH > ymax) {
      break;
    }

    char tag[14];
    snprintf(tag, sizeof(tag), "%s%02u", systemShortTag(rows[i].system),
             (unsigned)rows[i].prn);

    g.setTextFont(1);
    g.setTextSize(1);
    g.setTextDatum(TL_DATUM);
    g.setTextColor(snrTint(baseColorForSystem(rows[i].system), rows[i].snr),
                   FEATURE_BG);
    g.drawString(tag, 2, y);

    int snr = rows[i].snr < 0 ? 0 : rows[i].snr;
    if (snr > kSnrBarMax) {
      snr = kSnrBarMax;
    }
    int fill = (barW * snr) / kSnrBarMax;

    g.fillRoundRect(barX, y + 2, barW, 8, 3, UI_LABLE);
    g.drawRoundRect(barX, y + 2, barW, 8, 3, UI_LINE);
    if (fill > 0) {
      uint16_t bc = baseColorForSystem(rows[i].system);
      g.fillRoundRect(barX, y + 2, max(4, fill), 8, 3, snrTint(bc, rows[i].snr));
      if (rows[i].inSolution) {
        g.drawRoundRect(barX, y + 2, max(4, fill), 8, 3, UI_TEXT);
      }
    }

    g.setTextColor(UI_DIM_TEXT, FEATURE_BG);
    char sb[8];
    if (rows[i].snr >= 0) {
      snprintf(sb, sizeof(sb), "%2d", rows[i].snr);
    } else {
      strncpy(sb, "--", sizeof(sb));
      sb[sizeof(sb) - 1] = '\0';
    }
    g.drawString(sb, barX + barW + 4, y);

    y += rowH;
    drawn++;
  }
}

template<typename Gfx>
void drawPanelFrameGx(Gfx& g, int x, int y, int w, int h, uint16_t outline) {
  g.fillRoundRect(x, y, w, h, 6, UI_FG);
  g.drawRoundRect(x, y, w, h, 6, outline);
}

template<typename Gfx>
void drawMetricCardGx(Gfx& g, int x, int y, int w, const char* label,
                      const char* value, uint16_t valueColor,
                      const char* value2 = nullptr) {
  drawPanelFrameGx(g, x, y, w, kCardH, UI_LINE);
  g.setTextFont(1);
  g.setTextSize(1);
  g.setTextDatum(TL_DATUM);
  g.setTextColor(D01_BLUE, UI_FG);
  g.drawString(label, x + 5, y + 3);
  g.setTextColor(valueColor, UI_FG);
  if (value2 != nullptr && value2[0] != '\0') {
    g.drawString(value, x + 5, y + 12);
    g.drawString(value2, x + 5, y + 20);
  } else {
    g.drawString(value, x + 5, y + 15);
  }
}

/** Same x positions and width as drawMetricCardGx columns so tabs align with cards. */
template<typename Gfx>
void drawModeTabsGx(Gfx& g, int x0, int x1, int x2, int colW, int y) {
  const char* labels[] = {"Split", "Sky", "Signals"};
  const int xs[3] = {x0, x1, x2};
  const int active = (int)viewMode;
  constexpr int tabH = 17;

  for (int i = 0; i < 3; ++i) {
    const int x = xs[i];
    const bool selected = (i == active);
    uint16_t fill = selected ? UI_ACCENT : UI_FG;
    uint16_t fg   = selected ? UI_ON_ACCENT : UI_DIM_TEXT;
    g.fillRoundRect(x, y, colW, tabH, 6, fill);
    g.drawRoundRect(x, y, colW, tabH, 6, selected ? UI_ACCENT : UI_LINE);
    g.setTextFont(1);
    g.setTextSize(1);
    g.setTextDatum(MC_DATUM);
    g.setTextColor(fg, fill);
    g.drawString(labels[i], x + colW / 2, y + tabH / 2);
  }
}

template<typename Gfx>
void drawFooterHintGx(Gfx& g, const int PW, const int PH, int footerH) {
  if (featureHasTouchNavBar()) {
    return;
  }
  const int y = PH - footerH;
  g.fillRect(0, y, PW, footerH, UI.bg == BG_Dark ? DARK_GRAY : UI_LABLE);
  g.drawLine(0, y, PW, y, UI_ACCENT);

  g.setTextFont(1);
  g.setTextSize(1);
  g.setTextDatum(TL_DATUM);
  g.setTextColor(UI_TEXT, UI.bg == BG_Dark ? DARK_GRAY : UI_LABLE);

  if (viewMode == ViewMode::ListOnly) {
    g.drawString("Touch: L/R view  center scroll", 5, y + 5);
  } else {
    g.drawString("Touch: edge L/R switches view", 5, y + 5);
  }

  g.setTextColor(UI_DIM_TEXT, UI.bg == BG_Dark ? DARK_GRAY : UI_LABLE);
  g.drawString("SELECT or bottom tap exits", 5, y + 18);
}

void clampListScroll() {
  if (listScroll < 0) {
    listScroll = 0;
  }
  int maxS = rowCount - kListRowsVisible;
  if (maxS < 0) {
    maxS = 0;
  }
  if (listScroll > maxS) {
    listScroll = maxS;
  }
}

static const char* viewModeTag(ViewMode m) {
  switch (m) {
    case ViewMode::Combined:
      return "Split";
    case ViewMode::SkyOnly:
      return "Sky";
    case ViewMode::ListOnly:
      return "Signals";
    default:
      return "?";
  }
}

static inline bool navCooldownElapsed(uint32_t t) {
  return ((uint32_t)(t - lastViewBtnMs)) >= kNavCooldownMs;
}

static void resetSatScannerNavInputState() {
  prevHwLeft = isButtonPressed(BTN_LEFT);
  prevHwRight = isButtonPressed(BTN_RIGHT);
  prevHwUp = isButtonPressed(BTN_UP);
  prevHwDown = isButtonPressed(BTN_DOWN);
  touchNavArm = !isTouchDownDismiss();
}

/** @return True if redraw should occur immediately */
bool pollViewNavigation() {
  uint32_t t = millis();
  bool redraw = false;

  auto bumpMode = [&](int d) {
    int v = (int)viewMode + d;
    v = (v % 3 + 3) % 3;
    viewMode = (ViewMode)(uint8_t)v;
    listScroll = 0;
    lastViewBtnMs = t;
    redraw = true;
  };

  const bool L = isButtonPressed(BTN_LEFT);
  const bool R = isButtonPressed(BTN_RIGHT);
  const bool U = isButtonPressed(BTN_UP);
  const bool D = isButtonPressed(BTN_DOWN);

  const bool edgeL = L && !prevHwLeft;
  const bool edgeR = R && !prevHwRight;
  const bool edgeU = U && !prevHwUp;
  const bool edgeD = D && !prevHwDown;

  prevHwLeft = L;
  prevHwRight = R;
  prevHwUp = U;
  prevHwDown = D;

  if (navCooldownElapsed(t)) {
    if (edgeR) {
      bumpMode(1);
    } else if (edgeL) {
      bumpMode(-1);
    } else if (viewMode == ViewMode::ListOnly && edgeU) {
      if (listScroll > 0) {
        listScroll--;
      }
      lastViewBtnMs = t;
      redraw = true;
    } else if (viewMode == ViewMode::ListOnly && edgeD) {
      clampListScroll();
      int maxS = rowCount - kListRowsVisible;
      if (maxS < 0) {
        maxS = 0;
      }
      if (listScroll < maxS) {
        listScroll++;
      }
      lastViewBtnMs = t;
      redraw = true;
    }
  }

  if (!isTouchDownDismiss()) {
    touchNavArm = true;
    return redraw;
  }

  int tx = 0, ty = 0;
  if (!readTouchXY(tx, ty)) {
    return redraw;
  }

  const int touchBottom =
      featureHasTouchNavBar() ? touchNavContentBottomY() : (int)tft.height() - 52;
  if (ty < kGfxTop || ty >= touchBottom) {
    return redraw;
  }

  if (!touchNavArm || !navCooldownElapsed(t)) {
    return redraw;
  }

  const int PW = tft.width();
  const int PH = tft.height() - kGfxTop;
  const int px = tx;
  const int py = ty - kGfxTop;
  if (py < 0 || py >= PH) {
    return redraw;
  }

  /* Avoid bottom strip (exit hint overlaps panel bottom). */
  if (py >= PH - 40) {
    return redraw;
  }

  const int xThird = PW / 3;

  touchNavArm = false;

  if (px < xThird) {
    bumpMode(-1);
  } else if (px >= xThird * 2) {
    bumpMode(1);
  } else if (viewMode == ViewMode::ListOnly) {
    lastViewBtnMs = t;
    const int mid = PH / 2;
    if (py < mid) {
      if (listScroll > 0) {
        listScroll--;
      }
    } else {
      clampListScroll();
      int maxS = rowCount - kListRowsVisible;
      if (maxS < 0) {
        maxS = 0;
      }
      if (listScroll < maxS) {
        listScroll++;
      }
    }
    redraw = true;
  } else {
    /* Center tap Split/Sky: no-op; finger up will re-arm touchNavArm */
    touchNavArm = true;
  }

  return redraw;
}

/** All Y coordinates relative to sprite top (below status bar). */
template<typename Gfx>
void renderPanelGx(Gfx& g) {
  const int PW = g.width();
  const int PH = g.height();

  constexpr int footerH = 34;
  const int footerReserve = featureHasTouchNavBar() ? 2 : footerH;
  const int cardW = (PW - (kUiPad * 2) - (kUiGap * 2)) / 3;
  const int cardX0 = kUiPad;
  const int cardX1 = cardX0 + cardW + kUiGap;
  const int cardX2 = cardX1 + cardW + kUiGap;
  g.fillScreen(FEATURE_BG);

  int skyCy = kSkyCyDefault;
  int skyR = kSkyRDefault;
  uint32_t now = millis();
  const bool staleGsv =
      (lastGsvMs != 0) && (((uint32_t)(now - lastGsvMs)) > 8000);

  g.setTextFont(2);
  g.setTextSize(1);
  g.setTextDatum(TL_DATUM);
  g.setTextColor(UI_TEXT, FEATURE_BG);
  g.drawString("GNSS Satellites", kUiPad, kHeaderY);

  drawModeTabsGx(g, cardX0, cardX1, cardX2, cardW, kTabsY);

  drawFixBadgeGx(g, PW, PW - 48, 5);

  if (staleGsv) {
    g.setTextDatum(TR_DATUM);
    g.setTextColor(UI_WARN, FEATURE_BG);
    g.drawString("no GSV", PW - 5, 16);
    g.setTextDatum(TL_DATUM);
  }

  if (viewMode == ViewMode::SkyOnly) {
    skyCy = 139;
    skyR = 74;
    g.setTextDatum(TL_DATUM);
    g.setTextFont(1);
    g.setTextSize(1);
    g.setTextColor(UI_DIM_TEXT, FEATURE_BG);
    g.drawString("Center=overhead  Edge=horizon", kUiPad, kBodyTop - 39);

    drawSkyPlotGx(g, PW / 2, skyCy, skyR);
    drawLegendStripGx(g, PW, skyCy + skyR + 16);

  } else if (viewMode == ViewMode::ListOnly) {
    clampListScroll();

    char lineUtc[42];
    snprintf(lineUtc, sizeof(lineUtc), "%s", utcStr);
    char dopLine1[16];
    char dopLine2[16];
    int inFix = countInSolutionTotal();
    if (hdopLive >= 0.f && pdopLive >= 0.f) {
      snprintf(dopLine1, sizeof(dopLine1), "H%.1f", hdopLive);
      snprintf(dopLine2, sizeof(dopLine2), "P%.1f", pdopLive);
    } else {
      dopLine2[0] = '\0';
      snprintf(dopLine1, sizeof(dopLine1), "SV%02d S%02d", rowCount,
               countSnrKnown());
    }

    drawMetricCardGx(g, cardX0, kCardsY, cardW, "UTC", lineUtc, UI_TEXT);
    drawMetricCardGx(g, cardX1, kCardsY, cardW, "DOP", dopLine1, UI_OK,
                     dopLine2[0] ? dopLine2 : nullptr);
    char countBuf[16];
    snprintf(countBuf, sizeof(countBuf), "U%u F%d", (unsigned)satsUsedGga,
             inFix);
    drawMetricCardGx(g, cardX2, kCardsY, cardW, "FIX", countBuf, UI_ACCENT);

    g.setTextFont(1);
    g.setTextSize(1);
    g.setTextDatum(TL_DATUM);
    g.setTextColor(UI_TEXT, FEATURE_BG);
    g.drawString("Strongest signals", kUiPad, kBodyTop);

    drawSnrTableGx(g, PW, PH, kBodyTop + 15, kListRowsVisible - 2,
                   listScroll, footerReserve);

  } else {
    char lineUtc[42];
    snprintf(lineUtc, sizeof(lineUtc), "%s", utcStr);
    int inFix = countInSolutionTotal();
    char dopLine1[16];
    char dopLine2[16];
    dopLine2[0] = '\0';
    if (hdopLive >= 0.f && pdopLive >= 0.f) {
      snprintf(dopLine1, sizeof(dopLine1), "H%.1f", hdopLive);
      snprintf(dopLine2, sizeof(dopLine2), "P%.1f", pdopLive);
    } else if (hdopLive >= 0.f) {
      snprintf(dopLine1, sizeof(dopLine1), "H%.1f U%u", hdopLive,
               (unsigned)satsUsedGga);
    } else {
      snprintf(dopLine1, sizeof(dopLine1), "SV%02d S%02d", rowCount,
               countSnrKnown());
    }

    char fixBuf[12];
    snprintf(fixBuf, sizeof(fixBuf), "U%u F%d", (unsigned)satsUsedGga, inFix);
    drawMetricCardGx(g, cardX0, kCardsY, cardW, "UTC", lineUtc, UI_TEXT);
    drawMetricCardGx(g, cardX1, kCardsY, cardW, "DOP", dopLine1, UI_OK,
                     dopLine2[0] ? dopLine2 : nullptr);
    drawMetricCardGx(g, cardX2, kCardsY, cardW, "FIX", fixBuf, UI_ACCENT);

    if (!isnan(navLat) && !isnan(navLon)) {
      char posBuf[40];
      snprintf(posBuf, sizeof(posBuf), "%.4f  %.4f", navLat, navLon);
      g.setTextFont(1);
      g.setTextSize(1);
      g.setTextDatum(TL_DATUM);
      g.setTextColor(UI_DIM_TEXT, FEATURE_BG);
      g.drawString(posBuf, kUiPad, kBodyTop - 3);
    } else {
      g.setTextFont(1);
      g.setTextSize(1);
      g.setTextDatum(TL_DATUM);
      g.setTextColor(UI_DIM_TEXT, FEATURE_BG);
      g.drawString("Waiting for position / GGA", kUiPad, kBodyTop - 3);
    }

    skyCy = 151;
    skyR = kSkyRDefault;

    drawSkyPlotGx(g, PW / 2, skyCy, skyR);

    int legendY = skyCy + skyR + 18;
    if (legendY > PH - 75) {
      legendY = PH - 74;
    }
    drawLegendStripGx(g, PW, legendY);
    drawSnrTableGx(g, PW, PH, legendY + 13, 2, 0, footerH);
  }

  drawFooterHintGx(g, PW, PH, footerH);
}

void redrawFeaturePanel(bool statusBarForceFull) {
  float v = readBatteryVoltage();
  drawStatusBar(v, statusBarForceFull);

  // DIV V2.1 has no usable PSRAM with its stable QSPI boot profile. A large
  // sprite therefore competes with BLE/Wi-Fi/SD and can only be allocated at
  // reduced height after heap fragmentation. Rendering that partial sprite as
  // a full panel caused the broken layout seen after several feature changes.
  // A TFT viewport gives renderPanelGx the exact expected geometry without any
  // heap allocation, so there is no BUFFER INITIALIZATION failure path.
  const int screenW = tft.width();
  const int panelH = tft.height() - kGfxTop;
  tft.setViewport(0, kGfxTop, screenW, panelH, true);
  renderPanelGx(tft);
  tft.resetViewport();
  tft.setTextFont(2);
  tft.setTextDatum(TL_DATUM);
}

bool touchRequestsExit() {
  if (featureHasTouchNavBar()) {
    return false;
  }
  if (gWardSuppressBottomTouchExit) {
    return false;
  }
  int x = 0, y = 0;
  if (!readTouchXY(x, y)) {
    return false;
  }
  return y >= (int)tft.height() - 48;
}

bool shouldExit() {
  return feature_exit_requested || isButtonPressed(BTN_SELECT) ||
         touchRequestsExit();
}

void drainButtons() {
  delay(180);
  for (int i = 0; i < 80; i++) {
    if (!isButtonPressed(BTN_SELECT)) {
      break;
    }
    delay(10);
  }
}

} // namespace

namespace GpsSatelliteScanner {

void prepareDisplayBuffer() {
  Serial.printf("[gps] satellite direct-render mode heap=%u largest=%u psram=%u\n",
                (unsigned)ESP.getFreeHeap(),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                (unsigned)ESP.getFreePsram());
}

void session() {
  GpsWardriver::stopBackgroundIfRunning();
  lineLen = 0;
  rowCount = 0;
  lastGsvMs = 0;
  viewMode = ViewMode::Combined;
  listScroll = 0;
  lastViewBtnMs = 0;
  memset(rows, 0, sizeof(rows));

  resetSatScannerNavInputState();

  strncpy(utcStr, "--:--:--", sizeof(utcStr));
  strncpy(dateStr, "--/--/--", sizeof(dateStr));
  hdopLive = pdopLive = -1.f;
  fixQuality = 0;
  gsaFixMode = 1;
  satsUsedGga = 0;
  navLat = navLon = NAN;
  navAltM = NAN;
  rmcNavValid = false;

  if (!gpsBeginUart()) {
    Serial.println(F("[gps] Satellite Scanner start cancelled: UART unavailable"));
    drainButtons();
    return;
  }

  uint32_t lastDraw = 0;
  uint32_t lastStatusForced = 0;
  bool firstPanelPaint = true;

  while (!shouldExit()) {
    feedSerial();

    uint32_t now = millis();
    const bool forced = pollViewNavigation();
    if (forced || (now - lastDraw >= kRedrawMs)) {
      lastDraw = now;

      const bool statusFull =
          firstPanelPaint ||
          (((uint32_t)(now - lastStatusForced)) >= 2200u);
      if (statusFull) {
        lastStatusForced = now;
      }
      redrawFeaturePanel(statusFull);
      firstPanelPaint = false;
    }

    static uint32_t s_lastSatLedMs = 0;
    if ((uint32_t)(now - s_lastSatLedMs) >= 250u) {
      const int known = max(0, countSnrKnown());
      neopixelShowProgressColor((uint8_t)constrain(known * 100 / 20, 0, 100),
                                0, 180, 220);
      s_lastSatLedMs = now;
    }

    delay(2);
  }

  gpsEndUart();
  drainButtons();
}

} // namespace GpsSatelliteScanner

namespace GpsWardriver {

#ifndef WARDRIVE_SCAN_INTERVAL_MS
#define WARDRIVE_SCAN_INTERVAL_MS 4200
#endif
#ifndef WARDRIVE_UI_INTERVAL_MS
#define WARDRIVE_UI_INTERVAL_MS 120
#endif
#ifndef WARDRIVE_MAX_APS_PER_SCAN
#define WARDRIVE_MAX_APS_PER_SCAN 48
#endif

/** Same top strip style as the other features: 20px status bar + 20px icon row. */
static constexpr int kWardIconRowY = 20;
static constexpr int kWardIconRowH = TOOLBAR_ICON_VISUAL_SIZE;
static constexpr int kWardIconSz = TOOLBAR_ICON_VISUAL_SIZE;
static constexpr int kWardBodyY = kWardIconRowY + kWardIconRowH + 4;
static constexpr int kWardUiRadius = 3;

/**
 * DIV V2.1 uses GPIO5 for GPS UART RX and for the PN532/CC1101 chip-selects.
 * Consequently GPS reception and any shared-SPI/SD transfer are mutually
 * exclusive in hardware. This guard is the single legal transition into an
 * SD transaction while Wardriver is active: pause UART2, deselect both SPI
 * slaves, reserve the SD filesystem, then restore UART2 on scope exit.
 */
class WardSdWindow {
 public:
  explicit WardSdWindow(uint32_t timeoutMs = 1500)
      : gpsLocked_(gpsUartTake(pdMS_TO_TICKS(timeoutMs))),
        resumeGps_(false), sdLocked_(false) {
    if (!gpsLocked_) return;
    resumeGps_ = s_gpsUartActive;
    if (resumeGps_) {
      gpsSerial.end();
      s_gpsUartActive = false;
    }
#if defined(PN532_SS)
    pinMode(PN532_SS, OUTPUT);
    digitalWrite(PN532_SS, HIGH);
#endif
#if defined(CC1101_CS) && (!defined(PN532_SS) || CC1101_CS != PN532_SS)
    pinMode(CC1101_CS, OUTPUT);
    digitalWrite(CC1101_CS, HIGH);
#endif
    delayMicroseconds(80);
    sdLocked_ = sdBeginFileIoSession(timeoutMs);
    if (!sdLocked_ && resumeGps_) gpsBeginUartLocked(false);
  }

  ~WardSdWindow() {
    if (sdLocked_) sdEndFileIoSession();
    if (gpsLocked_) {
      if (resumeGps_ && !s_gpsUartActive) gpsBeginUartLocked(false);
      gpsUartGive();
    }
  }

  bool locked() const { return gpsLocked_ && sdLocked_; }

 private:
  bool gpsLocked_;
  bool resumeGps_;
  bool sdLocked_;
};

/** Wardriver owns SD while logging.  A previous shared-SPI feature can leave
 * the card logically mounted but electrically deselected/remapped. */
static bool wardClaimSdBus() {
  // Packet Monitor and Wardriver are file-intensive but do not remap SPI.
  // Validate the actual card and use a soft remount if needed; a full reclaim
  // here used to reset SPI twice in rapid succession and invalidate RF24/SD.
  WardSdWindow io;
  const bool ok = io.locked() && sdValidateOrSoftRemount();
  Serial.printf("[ward] SD reclaim %s\n", ok ? "OK" : "FAILED");
  return ok;
}

static bool wardSdAvailable() {
  WardSdWindow io;
  return io.locked() && isSDCardAvailable();
}
static constexpr int kWardInnerPad = 5;

static String wardFitTextWidth(const char* text, int maxW) {
  String t = text ? text : "";
  if (maxW <= 0) {
    return t;
  }
  while (t.length() > 0 && tft.textWidth(t) > maxW) {
    t.remove(t.length() - 1);
  }
  return t;
}

static int wardContentBottom() {
  return featureHasTouchNavBar() ? touchNavContentBottomY() : (int)tft.height();
}

static constexpr int kWardCardIconCol = 24;
static constexpr int kWardCardIconSz = 16;
static constexpr int kWardTextLineH = 8;

static int wardCardIconY(int cardY, int cardH) {
  return cardY + (cardH - kWardCardIconSz) / 2;
}

static int wardCardTextX(int cardPad) { return cardPad + kWardCardIconCol; }

static int wardCardTextMaxW(int cardPad, int cardW, int rightReserve = 0) {
  const int textX = wardCardTextX(cardPad);
  return cardW - (textX - cardPad) - kWardInnerPad - rightReserve;
}

/** Place `lineCount` text rows evenly inside card vertical padding (font height 8px). */
static void wardCardTextRowYs(int cardY, int cardH, int lineCount, int rowY[3]) {
  const int innerTop = cardY + kWardInnerPad;
  const int innerBot = cardY + cardH - kWardInnerPad;
  if (lineCount <= 1) {
    rowY[0] = innerTop;
    return;
  }
  if (lineCount == 2) {
    rowY[0] = innerTop;
    rowY[1] = innerBot - kWardTextLineH;
    return;
  }
  const int innerH = innerBot - innerTop;
  const int totalText = lineCount * kWardTextLineH;
  const int gap = (innerH - totalText) / (lineCount - 1);
  for (int i = 0; i < lineCount; ++i) {
    rowY[i] = innerTop + i * (kWardTextLineH + gap);
  }
}

/** Settings body layout (must match `wardLayoutSettingsButtons` + draw). */
static constexpr int kWSetBtnH = 22;
static constexpr int kWSetPad = 4;
static constexpr int kWSetGap = 4;
static constexpr int kWSetSectionGap = 8;
static constexpr int kWSetCardBtnGap = 4;
static constexpr int kWSetCardH = 20;
static constexpr int kWSetHeaderH = 20;

struct WardSetLayout {
  int headerY;
  int modeBtnY;
  int intervalCardY;
  int intervalBtnY;
  int capCardY;
  int capBtnY;
};

static WardSetLayout wardComputeSetLayout() {
  WardSetLayout L{};
  const int bodyTop = kWardBodyY + 4;

  L.headerY = bodyTop;
  L.modeBtnY = L.headerY + kWSetHeaderH + kWSetSectionGap;
  L.intervalCardY = L.modeBtnY + kWSetBtnH + kWSetSectionGap;
  L.intervalBtnY = L.intervalCardY + kWSetCardH + kWSetCardBtnGap;
  L.capCardY = L.intervalBtnY + kWSetBtnH + kWSetSectionGap;
  L.capBtnY = L.capCardY + kWSetCardH + kWSetCardBtnGap;
  return L;
}

static void wardDrawSetHeader(int pad, int cardW, const WardSetLayout& layout) {
  const int iconY = layout.headerY + (kWSetHeaderH - kWardCardIconSz) / 2;
  const int textX = wardCardTextX(pad);
  const int textY = layout.headerY + (kWSetHeaderH - kWardTextLineH) / 2;
  tft.fillRoundRect(pad, layout.headerY, cardW, kWSetHeaderH, kWardUiRadius, UI_FG);
  tft.drawRoundRect(pad, layout.headerY, cardW, kWSetHeaderH, kWardUiRadius, UI_LINE);
  tft.fillRoundRect(pad + 3, layout.headerY + 3, 2, kWSetHeaderH - 6, 1, ORANGE);
  tft.drawBitmap(pad + kWardInnerPad, iconY, bitmap_icon_document_gear, kWardCardIconSz,
                 kWardCardIconSz, UI_ICON);
  tft.setTextFont(1);
  tft.setTextColor(UI_TEXT, UI_FG);
  tft.drawString("Setup", textX, textY);
}

static void wardDrawSetInlineCard(int pad, int cardW, int cardY, const char* label,
                                  const char* value, uint16_t valueColor = UI_TEXT) {
  const int textY = cardY + (kWSetCardH - kWardTextLineH) / 2;
  tft.fillRoundRect(pad, cardY, cardW, kWSetCardH, kWardUiRadius, UI_FG);
  tft.drawRoundRect(pad, cardY, cardW, kWSetCardH, kWardUiRadius, UI_LINE);
  tft.setTextFont(1);
  tft.setTextColor(UI_ICON, UI_FG);
  tft.setTextDatum(TL_DATUM);
  tft.drawString(label, pad + 4, textY);
  tft.setTextDatum(TR_DATUM);
  tft.setTextColor(valueColor, UI_FG);
  tft.drawString(value ? value : "", pad + cardW - 4, cardY + kWSetCardH / 2);
  tft.setTextDatum(TL_DATUM);
}

static constexpr int kWardSetBtnCount = 7;
static constexpr int kWardSetBtnTotal = 9;
static FeatureUI::Button s_wardSetBtns[kWardSetBtnTotal];

static volatile uint32_t s_cfgScanMs = WARDRIVE_SCAN_INTERVAL_MS;
static volatile int s_cfgMaxAps = WARDRIVE_MAX_APS_PER_SCAN;

/** WiFi-only, BLE-only, or both each scan interval (stored as uint8_t for volatile). */
enum class WardRadioMode : uint8_t { WiFi = 0, Ble = 1, Both = 2 };
static volatile uint8_t s_cfgRadioMode = (uint8_t)WardRadioMode::Both;

static TaskHandle_t s_bgTask = nullptr;
/** True only inside `GpsWardriver::session` main loop (not background handoff return). */
static volatile bool s_wardFgSessionForStatusBar = false;
static volatile bool s_bgStop = false;
static volatile bool s_bgExited = false;
static volatile bool s_bgLog = true;
static volatile uint32_t s_bgLines = 0;
static volatile uint32_t s_bgScans = 0;
static char s_bgPath[48] = "";

static TaskHandle_t s_fgScanTask = nullptr;
// Foreground wardriving used to allocate its task stack from the heap on every
// entry.  After other radio features the heap was fragmented, so task creation
// could fail despite ample total memory.  A static stack makes startup
// deterministic and is reusable after the worker exits.
static StaticTask_t s_fgScanTaskStorage;
static constexpr uint32_t kWardFgStackBytes = 14u * 1024u;
static StackType_t s_fgScanStack[kWardFgStackBytes / sizeof(StackType_t)];
static volatile bool s_fgScanStop = false;
static volatile bool s_fgScanExited = false;
static volatile bool s_fgScanPaused = false;
static volatile bool s_wardScanIoActive = false;
static volatile uint32_t s_fgLines = 0;
static volatile uint32_t s_fgScans = 0;
// Give the receiver an uninterrupted acquisition window before Wi-Fi/BLE
// scans start stealing GPIO5 for SD batches. Satellite Scanner naturally has
// this quiet period; Wardriver previously did not, which is why opening the
// former first appeared to "fix" the latter.
static volatile uint32_t s_fgGpsAcquireUntilMs = 0;

static bool wardScanStopRequested() {
  return s_fgScanStop || s_bgStop;
}

enum class WardPage : uint8_t { Main = 0, Settings, WigleCfg };
static uint32_t s_editScanMs = WARDRIVE_SCAN_INTERVAL_MS;
static int s_editMaxAps = WARDRIVE_MAX_APS_PER_SCAN;
static WardRadioMode s_editRadioMode = WardRadioMode::Both;
static uint32_t s_lastTbMs = 0;
static uint32_t s_lastWardInputMs = 0;
static bool s_wardRetrySession = false;

static void wardPumpNavChrome() {
  if (featureHasTouchNavBar()) {
    maintainTouchNavBar();
  }
}

static void wardSetNavLabels(WardPage page, bool bgOn = false, bool logOn = false) {
  if (!featureHasTouchNavBar()) {
    return;
  }
  switch (page) {
    case WardPage::Main:
      setTouchNavLabels("Setup", logOn ? "Pause" : "Log", "Exit", nullptr,
                        bgOn ? "Stop" : "RSS");
      break;
    case WardPage::Settings:
      setTouchNavLabels("Back", "Upload", "Save", nullptr, "WiGLE");
      break;
    case WardPage::WigleCfg:
      setTouchNavLabels("Back", nullptr, "Save", nullptr, nullptr);
      break;
  }
  redrawTouchButtonBar();
}

enum class WardNavEvt : uint8_t { None, Back, Exit, Save, Setup, LogToggle, Rss, Upload, WigleCfg };

static WardNavEvt wardPollNavButtons(WardPage page) {
  if (!featureHasTouchNavBar()) {
    return WardNavEvt::None;
  }
  if (page == WardPage::Main) {
    if (isTouchNavButtonPressedEdge(BTN_LEFT)) {
      return WardNavEvt::Setup;
    }
    if (isTouchNavButtonPressedEdge(BTN_DOWN)) {
      return WardNavEvt::LogToggle;
    }
    if (isTouchNavButtonPressedEdge(BTN_SELECT)) {
      return WardNavEvt::Exit;
    }
    if (isTouchNavButtonPressedEdge(BTN_RIGHT)) {
      return WardNavEvt::Rss;
    }
  } else if (page == WardPage::Settings) {
    if (isTouchNavButtonPressedEdge(BTN_LEFT)) {
      return WardNavEvt::Back;
    }
    if (isTouchNavButtonPressedEdge(BTN_DOWN)) {
      return WardNavEvt::Upload;
    }
    if (isTouchNavButtonPressedEdge(BTN_SELECT)) {
      return WardNavEvt::Save;
    }
    if (isTouchNavButtonPressedEdge(BTN_RIGHT)) {
      return WardNavEvt::WigleCfg;
    }
  } else if (page == WardPage::WigleCfg) {
    if (isTouchNavButtonPressedEdge(BTN_LEFT)) {
      return WardNavEvt::Back;
    }
    if (isTouchNavButtonPressedEdge(BTN_SELECT)) {
      return WardNavEvt::Save;
    }
  }
  return WardNavEvt::None;
}

static void wardPrintWrappedPageBg(int x, int y, int maxWidth, const char* text, int lineStepPx,
                                   uint16_t fg, uint16_t bg, int firstLine, int maxLines) {
  String message = text ? text : "";
  int lineNo = 0;
  int drawn = 0;
  while (message.length() > 0 && drawn < maxLines) {
    int nl = message.indexOf('\n');
    String paragraph = (nl >= 0) ? message.substring(0, nl) : message;
    message = (nl >= 0) ? message.substring(nl + 1) : "";

    if (paragraph.length() == 0) {
      if (lineNo >= firstLine) {
        drawn++;
      }
      lineNo++;
      continue;
    }

    while (paragraph.length() > 0 && drawn < maxLines) {
      int lineEnd = (int)paragraph.length();
      while (tft.textWidth(paragraph.substring(0, lineEnd)) > maxWidth && lineEnd > 1) {
        lineEnd--;
      }
      if (lineEnd < (int)paragraph.length()) {
        int lastSpace = paragraph.substring(0, lineEnd).lastIndexOf(' ');
        if (lastSpace > 0) {
          lineEnd = lastSpace;
        }
      }

      if (lineNo >= firstLine) {
        tft.setTextColor(fg, bg);
        tft.setCursor(x, y + drawn * lineStepPx);
        tft.print(paragraph.substring(0, lineEnd));
        drawn++;
      }
      paragraph = paragraph.substring(lineEnd);
      paragraph.trim();
      lineNo++;
    }
  }
}

static void wardDrawStartupFailureScreen(const char* title, const char* msg) {
  const int scrW = tft.width();
  const int contentBottom = wardContentBottom();
  const int pad = 8;
  const int cardW = scrW - 2 * pad;

  tft.fillRect(0, kWardBodyY, scrW, contentBottom - kWardBodyY, FEATURE_BG);
  tft.setTextDatum(TL_DATUM);
  tft.setTextFont(1);

  const int statusY = kWardBodyY + 8;
  tft.fillRoundRect(pad, statusY, cardW, 36, kWardUiRadius, UI_FG);
  tft.drawRoundRect(pad, statusY, cardW, 36, kWardUiRadius, UI_LINE);
  tft.setTextColor(UI_TEXT, UI_FG);
  tft.drawString(title ? title : "Wardriver", pad + 8, statusY + 6);
  tft.setTextColor(UI_WARN, UI_FG);
  tft.drawString("Startup failed", pad + 8, statusY + 20);

  const int actY = statusY + 44;
  const int actH = contentBottom - actY - 8;
  if (actH >= 24) {
    tft.fillRoundRect(pad, actY, cardW, actH, kWardUiRadius, UI_FG);
    tft.drawRoundRect(pad, actY, cardW, actH, kWardUiRadius, UI_LINE);
    tft.setTextColor(UI_DIM_TEXT, UI_FG);
    wardPrintWrappedPageBg(pad + 6, actY + 6, cardW - 12, msg ? msg : "", 10, UI_TEXT, UI_FG, 0,
                           (actH - 12) / 10);
  }
}

/** @return true when Ready pressed (retry session). */
static bool wardWaitStartupFailureDismiss(const char* title, const char* msg) {
  wardDrawStartupFailureScreen(title, msg);
  if (featureHasTouchNavBar()) {
    setTouchNavLabels("Exit", nullptr, "Ready", nullptr, nullptr);
    redrawTouchButtonBar();
  }

  for (;;) {
    if (feature_exit_requested) {
      return false;
    }
    wardPumpNavChrome();
    if (isButtonPressed(BTN_LEFT)) {
      delay(180);
      drainButtons();
      return false;
    }
    if (isButtonPressed(BTN_SELECT)) {
      delay(180);
      drainButtons();
      return true;
    }
    if (featureHasTouchNavBar()) {
      if (isTouchNavButtonPressedEdge(BTN_LEFT)) {
        return false;
      }
      if (isTouchNavButtonPressedEdge(BTN_SELECT)) {
        return true;
      }
    }
    delay(8);
  }
}

/** Avoid full-screen clears every UI tick (reduces SPI TFT flicker). */
struct WardTbSnap {
  bool valid;
  WardPage page;
  bool bgOn;
  bool logOn;
};
static WardTbSnap s_wardTbSnap = {false, WardPage::Main, false, false};

struct WardMainSnap {
  bool valid;
  uint32_t lines;
  uint32_t scans;
  char path[48];
  bool logOn;
  bool bgMode;
  uint8_t radio;
  uint32_t scanMs;
  int maxAps;
  int fixQ;
  unsigned sats;
  int hdopCenti;
  int32_t latE5;
  int32_t lonE5;
  int16_t altM;
};
static WardMainSnap s_wardMainSnap = {};

struct WardSetSnap {
  bool valid;
  uint32_t scanMs;
  int maxAps;
  WardRadioMode radio;
};
static WardSetSnap s_wardSetSnap = {false, 0, 0, WardRadioMode::Both};

/** Bottom panel on main ward screen: rolling lines (newest at bottom). */
static constexpr int kWardLogLines = 8;
static constexpr int kWardLogCols = 34;
static constexpr int kWardLogLineH = 11;
static char s_wardLog[kWardLogLines][kWardLogCols + 1];
static bool s_wardLogGreen[kWardLogLines];
static bool s_wardLogDirty = false;
static portMUX_TYPE s_wardLogMux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t s_wardLogGen = 0;
/** GPS fix edge logging in ward session (-1 = re-arm after clear). */
static int8_t s_wardGpsFixLog = -1;

static void wardLogClear() {
  taskENTER_CRITICAL(&s_wardLogMux);
  for (int i = 0; i < kWardLogLines; ++i) {
    s_wardLog[i][0] = '\0';
    s_wardLogGreen[i] = false;
  }
  s_wardLogDirty = true;
  s_wardLogGen++;
  s_wardGpsFixLog = -1;
  taskEXIT_CRITICAL(&s_wardLogMux);
}

static void wardLogPushLine(const char* line, bool green) {
  const char* s = line ? line : "";
  char one[kWardLogCols + 1];
  snprintf(one, sizeof(one), "%s", s);
  one[kWardLogCols] = '\0';
  taskENTER_CRITICAL(&s_wardLogMux);
  for (int i = 0; i < kWardLogLines - 1; ++i) {
    memcpy(s_wardLog[i], s_wardLog[i + 1], sizeof(s_wardLog[0]));
    s_wardLogGreen[i] = s_wardLogGreen[i + 1];
  }
  memcpy(s_wardLog[kWardLogLines - 1], one, sizeof(s_wardLog[0]));
  s_wardLogGreen[kWardLogLines - 1] = green;
  s_wardLogDirty = true;
  s_wardLogGen++;
  taskEXIT_CRITICAL(&s_wardLogMux);
}

static void wardLogPush(const char* line) { wardLogPushLine(line, false); }

static void wardLogPushf(const char* fmt, ...) {
  char b[kWardLogCols + 1];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(b, sizeof(b), fmt, ap);
  va_end(ap);
  b[kWardLogCols] = '\0';
  wardLogPush(b);
}

static void wardLogPushWifiAp(const char* ssid, int ch, int rssi, const char* macFallback) {
  const char* name = (ssid && ssid[0]) ? ssid
                   : (macFallback && macFallback[0]) ? macFallback
                                                     : "(hidden)";
  char b[kWardLogCols + 1];
  snprintf(b, sizeof(b), "W ch%2d %3ddBm %s", ch, rssi, name);
  wardLogPushLine(b, true);
}

static void wardLogPushBleDev(const char* name, int rssi, const char* mac) {
  const char* show = (name && name[0]) ? name : ((mac && mac[0]) ? mac : "?");
  char b[kWardLogCols + 1];
  snprintf(b, sizeof(b), "B %3ddBm %s", rssi, show);
  wardLogPushLine(b, true);
}

/** Append one line to the ward log and show the usual modal (for errors / WiGLE). */
static void wardNotify(const char* title, const char* msg) {
  char b[kWardLogCols + 1];
  snprintf(b, sizeof(b), "%s: %s", title ? title : "", msg ? msg : "");
  b[kWardLogCols] = '\0';
  wardLogPush(b);
  showNotification(title, msg);
}

static void wardUiInvalidateAll() {
  s_wardTbSnap.valid = false;
  s_wardMainSnap.valid = false;
  s_wardSetSnap.valid = false;
}

static unsigned wardVisibleSatelliteCount() {
  // GGA reports satellites used in a solution and therefore remains zero
  // before a fix. GSV rows prove the UART/parser is receiving satellites and
  // are what Satellite Scanner displays during acquisition.
  if (satsUsedGga > 0) return (unsigned)satsUsedGga;
  return (unsigned)constrain(rowCount, 0, 255);
}

static bool wardTbDirty(WardPage page, bool bgOn, bool logOn) {
  if (!s_wardTbSnap.valid) {
    return true;
  }
  return page != s_wardTbSnap.page || bgOn != s_wardTbSnap.bgOn || logOn != s_wardTbSnap.logOn;
}

static void wardTbSave(WardPage page, bool bgOn, bool logOn) {
  s_wardTbSnap = {true, page, bgOn, logOn};
}

static bool wardMainDirty(uint32_t dispL, uint32_t dispS, const char* dispP, bool logOn, bool bgMode) {
  if (!s_wardMainSnap.valid) {
    return true;
  }
  if (dispL != s_wardMainSnap.lines || dispS != s_wardMainSnap.scans) {
    return true;
  }
  if (logOn != s_wardMainSnap.logOn || bgMode != s_wardMainSnap.bgMode) {
    return true;
  }
  const char* p = dispP ? dispP : "";
  if (strncmp(p, s_wardMainSnap.path, sizeof(s_wardMainSnap.path)) != 0) {
    return true;
  }
  if ((uint8_t)s_cfgRadioMode != s_wardMainSnap.radio || s_cfgScanMs != s_wardMainSnap.scanMs ||
      s_cfgMaxAps != s_wardMainSnap.maxAps) {
    return true;
  }
  if (fixQuality != s_wardMainSnap.fixQ ||
      wardVisibleSatelliteCount() != s_wardMainSnap.sats) {
    return true;
  }
  int hc = -1;
  if (hdopLive >= 0.f) {
    hc = (int)lroundf(hdopLive * 100.f);
  }
  if (hc != s_wardMainSnap.hdopCenti) {
    return true;
  }
  int32_t le = INT32_MIN;
  int32_t ln = INT32_MIN;
  if (!isnan(navLat)) {
    le = (int32_t)lroundf((float)navLat * 1e5f);
  }
  if (!isnan(navLon)) {
    ln = (int32_t)lroundf((float)navLon * 1e5f);
  }
  if (le != s_wardMainSnap.latE5 || ln != s_wardMainSnap.lonE5) {
    return true;
  }
  int16_t am = INT16_MIN;
  if (!isnan(navAltM)) {
    am = (int16_t)lroundf((float)navAltM);
  }
  if (s_wardLogDirty) {
    return true;
  }
  return am != s_wardMainSnap.altM;
}

static void wardMainSave(uint32_t dispL, uint32_t dispS, const char* dispP, bool logOn, bool bgMode) {
  s_wardMainSnap.valid = true;
  s_wardMainSnap.lines = dispL;
  s_wardMainSnap.scans = dispS;
  strncpy(s_wardMainSnap.path, dispP && dispP[0] ? dispP : "", sizeof(s_wardMainSnap.path));
  s_wardMainSnap.path[sizeof(s_wardMainSnap.path) - 1] = '\0';
  s_wardMainSnap.logOn = logOn;
  s_wardMainSnap.bgMode = bgMode;
  s_wardMainSnap.radio = (uint8_t)s_cfgRadioMode;
  s_wardMainSnap.scanMs = s_cfgScanMs;
  s_wardMainSnap.maxAps = s_cfgMaxAps;
  s_wardMainSnap.fixQ = fixQuality;
  s_wardMainSnap.sats = wardVisibleSatelliteCount();
  if (hdopLive >= 0.f) {
    s_wardMainSnap.hdopCenti = (int)lroundf(hdopLive * 100.f);
  } else {
    s_wardMainSnap.hdopCenti = -1;
  }
  if (!isnan(navLat)) {
    s_wardMainSnap.latE5 = (int32_t)lroundf((float)navLat * 1e5f);
  } else {
    s_wardMainSnap.latE5 = INT32_MIN;
  }
  if (!isnan(navLon)) {
    s_wardMainSnap.lonE5 = (int32_t)lroundf((float)navLon * 1e5f);
  } else {
    s_wardMainSnap.lonE5 = INT32_MIN;
  }
  if (!isnan(navAltM)) {
    s_wardMainSnap.altM = (int16_t)lroundf((float)navAltM);
  } else {
    s_wardMainSnap.altM = INT16_MIN;
  }
}

static bool wardSetDirty() {
  if (!s_wardSetSnap.valid) {
    return true;
  }
  return s_editScanMs != s_wardSetSnap.scanMs || s_editMaxAps != s_wardSetSnap.maxAps ||
         s_editRadioMode != s_wardSetSnap.radio;
}

static void wardSetSave() {
  s_wardSetSnap.valid = true;
  s_wardSetSnap.scanMs = s_editScanMs;
  s_wardSetSnap.maxAps = s_editMaxAps;
  s_wardSetSnap.radio = s_editRadioMode;
}

static const char* wardAuthLabel(wifi_auth_mode_t t) {
  switch (t) {
    case WIFI_AUTH_OPEN:
      return "OPEN";
    case WIFI_AUTH_WEP:
      return "WEP";
    case WIFI_AUTH_WPA_PSK:
      return "WPA_PSK";
    case WIFI_AUTH_WPA2_PSK:
      return "WPA2_PSK";
    case WIFI_AUTH_WPA_WPA2_PSK:
      return "WPA_WPA2_PSK";
    case WIFI_AUTH_WPA2_ENTERPRISE:
      return "WPA2_ENT";
    case WIFI_AUTH_WPA3_PSK:
      return "WPA3_PSK";
    case WIFI_AUTH_WPA2_WPA3_PSK:
      return "WPA2_WPA3_PSK";
    case WIFI_AUTH_WAPI_PSK:
      return "WAPI_PSK";
    default:
      return "OTHER";
  }
}

static const char* wardRadioModeLabel(WardRadioMode m) {
  switch (m) {
    case WardRadioMode::WiFi:
      return "WiFi only";
    case WardRadioMode::Ble:
      return "BLE only";
    case WardRadioMode::Both:
      return "WiFi+BLE";
    default:
      return "?";
  }
}

/** Short label for tight UI rows (avoids clipping on 240px). */
static const char* wardRadioModeShort(WardRadioMode m) {
  switch (m) {
    case WardRadioMode::WiFi:
      return "WiFi";
    case WardRadioMode::Ble:
      return "BLE";
    case WardRadioMode::Both:
      return "W+B";
    default:
      return "?";
  }
}

static void wardAppendCsvString(File& f, const char* s) {
  f.print('"');
  if (s) {
    for (const char* p = s; *p; ++p) {
      if (*p == '"') {
        f.print("\"\"");
      } else if ((uint8_t)*p < 32) {
        f.print(' ');
      } else {
        f.print(*p);
      }
    }
  }
  f.print('"');
}

static void wardDrawPill(int x, int y, int w, int h, const char* text, uint16_t fill, uint16_t txt) {
  const int r = h > 8 ? 4 : 2;
  tft.fillRoundRect(x, y, w, h, r, fill);
  tft.setTextFont(1);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(txt, fill);
  tft.drawString(text ? text : "", x + w / 2, y + h / 2);
  tft.setTextDatum(TL_DATUM);
}

struct WardMainLayout {
  int heroY;
  int statY;
  int csvY;
  int gpsY;
  int radioY;
  int hintY;
  int heroH;
  int statH;
  int csvH;
  int gpsH;
  int radioH;
  int hintH;
};

/** Pack status cards from the top; log panel fills remaining space above the nav bar. */
static WardMainLayout wardComputeMainLayout(int contentBottom) {
  WardMainLayout L{};
  const int bodyTop = kWardBodyY + 4;
  const int bottomPad = 4;
  const int gap = featureHasTouchNavBar() ? 3 : 5;
  const bool compact = featureHasTouchNavBar();

  L.heroH = compact ? 26 : 28;
  L.statH = compact ? 30 : 34;
  L.csvH = L.statH;
  L.gpsH = compact ? 46 : 52;
  L.radioH = compact ? 30 : 32;

  L.heroY = bodyTop;
  L.statY = L.heroY + L.heroH + gap;
  L.csvY = L.statY + L.statH + gap;
  L.gpsY = L.csvY + L.csvH + gap;
  L.radioY = L.gpsY + L.gpsH + gap;
  L.hintY = L.radioY + L.radioH + gap;
  L.hintH = contentBottom - bottomPad - L.hintY;

  const int minLogH = compact ? 88 : 76;
  if (L.hintH < minLogH) {
    L.hintH = minLogH;
    L.hintY = contentBottom - bottomPad - L.hintH;
    L.radioY = L.hintY - gap - L.radioH;
    L.gpsY = L.radioY - gap - L.gpsH;
    L.csvY = L.gpsY - gap - L.csvH;
    L.statY = L.csvY - gap - L.statH;
    L.heroY = L.statY - gap - L.heroH;
    if (L.heroY < bodyTop) {
      L.heroY = bodyTop;
      L.statY = L.heroY + L.heroH + gap;
      L.csvY = L.statY + L.statH + gap;
      L.gpsY = L.csvY + L.csvH + gap;
      L.radioY = L.gpsY + L.gpsH + gap;
      L.hintY = L.radioY + L.radioH + gap;
      L.hintH = contentBottom - bottomPad - L.hintY;
    }
  }
  return L;
}

/** Main: back left; gear, play, RSS flush-right. Settings/WiGLE: back left, save right (no −/+ strip). */
static void wardToolbarIconXs(WardPage page, int16_t xs[4]) {
  const int W = tft.width();
  const int sz = (int)kWardIconSz;
  const int margin = 6;
  const int gap = 10;

  if (page == WardPage::Settings || page == WardPage::WigleCfg) {
    xs[0] = (int16_t)margin;
    xs[3] = (int16_t)(W - margin - sz);
    xs[1] = -1;
    xs[2] = -1;
    return;
  }

  xs[3] = (int16_t)margin;
  xs[2] = (int16_t)(W - margin - sz);
  xs[1] = (int16_t)(xs[2] - gap - sz);
  xs[0] = (int16_t)(xs[1] - gap - sz);
  const int backRight = (int)xs[3] + sz;
  if ((int)xs[0] < backRight + gap) {
    const int clusterW = 3 * sz + 2 * gap;
    int c0 = W - margin - clusterW;
    const int minLeft = backRight + gap;
    if (c0 < minLeft) {
      c0 = minLeft;
    }
    xs[0] = (int16_t)c0;
    xs[1] = (int16_t)(c0 + gap + sz);
    xs[2] = (int16_t)(c0 + 2 * (gap + sz));
  }
}

static void wardDrawIconToolbar(WardPage page, bool bgActive, bool logOn) {
  const int scrW = tft.width();
  int16_t ix[4];
  wardToolbarIconXs(page, ix);
  tft.drawLine(0, 19, scrW, 19, TFT_WHITE);
  tft.fillRect(0, kWardIconRowY, scrW, kWardIconRowH, DARK_GRAY);
  const int iy = kWardIconRowY;
  if (page == WardPage::Settings || page == WardPage::WigleCfg) {
    drawToolbarIcon(ix[0], iy, bitmap_icon_go_back, TFT_WHITE);
    drawToolbarIcon(ix[3], iy, bitmap_icon_checks, TFT_WHITE);
    tft.drawLine(0, kWardIconRowY + kWardIconRowH, scrW, kWardIconRowY + kWardIconRowH, ORANGE);
    return;
  }
  const unsigned char* i0 = bitmap_icon_document_gear;
  const unsigned char* i1 = logOn ? bitmap_icon_sign_forbidden : bitmap_icon_start;
  const unsigned char* i2 = bgActive ? bitmap_icon_power : bitmap_icon_rss;
  const unsigned char* i3 = bitmap_icon_go_back;
  const unsigned char* const icons[4] = {i0, i1, i2, i3};
  for (int i = 0; i < 4; i++) {
    uint16_t col = TFT_WHITE;
    if (i == 1 && logOn) {
      col = RED;
    } else if (i == 2 && bgActive) {
      col = ORANGE;
    }
    drawToolbarIcon(ix[i], iy, icons[i], col);
  }
  tft.drawLine(0, kWardIconRowY + kWardIconRowH, scrW, kWardIconRowY + kWardIconRowH, ORANGE);
}

static void wardDrawBody(uint32_t linesWr, uint32_t scans, const char* path, bool logOn,
                         bool bgMode) {
  const int scrW = tft.width();
  const int contentBottom = wardContentBottom();
  const int pad = kWSetPad;
  const int cardW = scrW - 2 * pad;
  const WardMainLayout layout = wardComputeMainLayout(contentBottom);
  char buf[128];

  const bool fullPaint = !s_wardMainSnap.valid;
  const char* safePath = path ? path : "";
  const bool heroDirty = fullPaint || logOn != s_wardMainSnap.logOn || bgMode != s_wardMainSnap.bgMode;
  const bool statsDirty = fullPaint || linesWr != s_wardMainSnap.lines || scans != s_wardMainSnap.scans;
  const bool csvDirty = fullPaint || strncmp(safePath, s_wardMainSnap.path, sizeof(s_wardMainSnap.path)) != 0;
  const WardRadioMode rm = (WardRadioMode)s_cfgRadioMode;
  const bool radioDirty = fullPaint || (uint8_t)rm != s_wardMainSnap.radio ||
                          s_cfgScanMs != s_wardMainSnap.scanMs || s_cfgMaxAps != s_wardMainSnap.maxAps;
  const bool fix = (fixQuality > 0 || rmcNavValid) &&
                   !isnan(navLat) && !isnan(navLon);
  const unsigned visibleSats = wardVisibleSatelliteCount();
  int hcNow = -1;
  if (hdopLive >= 0.f) {
    hcNow = (int)lroundf(hdopLive * 100.f);
  }
  int32_t latNow = INT32_MIN;
  int32_t lonNow = INT32_MIN;
  if (!isnan(navLat)) {
    latNow = (int32_t)lroundf((float)navLat * 1e5f);
  }
  if (!isnan(navLon)) {
    lonNow = (int32_t)lroundf((float)navLon * 1e5f);
  }
  int16_t altNow = INT16_MIN;
  if (!isnan(navAltM)) {
    altNow = (int16_t)lroundf((float)navAltM);
  }
  const bool gpsDirty = fullPaint || fixQuality != s_wardMainSnap.fixQ ||
                        visibleSats != s_wardMainSnap.sats || hcNow != s_wardMainSnap.hdopCenti ||
                        latNow != s_wardMainSnap.latE5 || lonNow != s_wardMainSnap.lonE5 ||
                        altNow != s_wardMainSnap.altM;
  if (fullPaint) {
    tft.fillRect(0, kWardBodyY, scrW, contentBottom - kWardBodyY, FEATURE_BG);
  }
  tft.setTextDatum(TL_DATUM);

  if (heroDirty) {
  const int innerY = layout.heroY + kWardInnerPad;
  const int textX = wardCardTextX(pad);
  tft.fillRoundRect(pad, layout.heroY, cardW, layout.heroH, kWardUiRadius, UI_FG);
  tft.drawRoundRect(pad, layout.heroY, cardW, layout.heroH, kWardUiRadius, UI_LINE);
  tft.fillRoundRect(pad + 3, innerY, 3, layout.heroH - kWardInnerPad * 2, 2, ORANGE);
  tft.drawBitmap(pad + kWardInnerPad, innerY, bitmap_icon_satellite, 16, 16, UI_ICON);
  tft.setTextFont(1);
  tft.setTextColor(UI_TEXT, UI_FG);
  tft.drawString("Wardrive", textX, innerY + 1);
  constexpr int kWardStatusPillW = 40;
  const int statusPillX = scrW - pad - kWardStatusPillW - 4;
  const int pillY = layout.heroY + (layout.heroH - 18) / 2;
  if (logOn) {
    wardDrawPill(statusPillX, pillY, kWardStatusPillW, 18, "REC", RED, WHITE);
  } else {
    wardDrawPill(statusPillX, pillY, kWardStatusPillW, 18, "OFF", DARK_GRAY, UI_DIM_TEXT);
  }
  if (bgMode) {
    tft.setTextFont(1);
    tft.setTextColor(UI_DIM_TEXT, UI_FG);
    const int bgX = statusPillX - tft.textWidth("BG") - 4;
    if (bgX >= textX + tft.textWidth("Wardrive") + 4) {
      tft.drawString("BG", bgX, innerY + 2);
    }
  }
  }

  if (statsDirty) {
  const int colGap = 6;
  const int colW = (cardW - colGap) / 2;
  const int labelY = layout.statY + kWardInnerPad;
  const int valueY = layout.statY + layout.statH - kWardInnerPad - 8;
  tft.fillRoundRect(pad, layout.statY, colW, layout.statH, kWardUiRadius, UI_FG);
  tft.drawRoundRect(pad, layout.statY, colW, layout.statH, kWardUiRadius, UI_LINE);
  tft.setTextFont(1);
  tft.setTextColor(UI_ICON, UI_FG);
  tft.drawString("ROWS", pad + kWardInnerPad, labelY);
  tft.setTextColor(UI_TEXT, UI_FG);
  snprintf(buf, sizeof(buf), "%lu", (unsigned long)linesWr);
  tft.drawString(buf, pad + kWardInnerPad, valueY);

  const int x2 = pad + colW + colGap;
  tft.fillRoundRect(x2, layout.statY, colW, layout.statH, kWardUiRadius, UI_FG);
  tft.drawRoundRect(x2, layout.statY, colW, layout.statH, kWardUiRadius, UI_LINE);
  tft.setTextColor(UI_ICON, UI_FG);
  tft.drawString("SCANS", x2 + kWardInnerPad, labelY);
  tft.setTextColor(UI_TEXT, UI_FG);
  snprintf(buf, sizeof(buf), "%lu", (unsigned long)scans);
  tft.drawString(buf, x2 + kWardInnerPad, valueY);
  }

  if (csvDirty) {
  const int iconX = pad + kWardInnerPad;
  const int textX = wardCardTextX(pad);
  const int maxTextW = wardCardTextMaxW(pad, cardW);
  const int iconY = wardCardIconY(layout.csvY, layout.csvH);
  int rowY[2];
  wardCardTextRowYs(layout.csvY, layout.csvH, 2, rowY);
  tft.fillRoundRect(pad, layout.csvY, cardW, layout.csvH, kWardUiRadius, UI_FG);
  tft.drawRoundRect(pad, layout.csvY, cardW, layout.csvH, kWardUiRadius, UI_LINE);
  tft.drawBitmap(iconX, iconY, bitmap_icon_document_tag, kWardCardIconSz, kWardCardIconSz,
                 UI_ICON);
  tft.setTextFont(1);
  tft.setTextColor(UI_ICON, UI_FG);
  tft.drawString("CSV", textX, rowY[0]);
  tft.setTextColor(UI_DIM_TEXT, UI_FG);
  if (!safePath[0]) {
    tft.drawString("no file", textX, rowY[1]);
  } else {
    const size_t pathLen = strlen(safePath);
    if (pathLen > 18u) {
      snprintf(buf, sizeof(buf), "%.8s..%.8s", safePath, safePath + pathLen - 8);
    } else {
      snprintf(buf, sizeof(buf), "%s", safePath);
    }
    tft.drawString(wardFitTextWidth(buf, maxTextW), textX, rowY[1]);
  }
  }

  if (gpsDirty) {
  const int iconX = pad + kWardInnerPad;
  const int textX = wardCardTextX(pad);
  const int iconY = wardCardIconY(layout.gpsY, layout.gpsH);
  int rowY[3];
  wardCardTextRowYs(layout.gpsY, layout.gpsH, 3, rowY);
  constexpr int kFixPillW = 34;
  constexpr int kWaitPillW = 40;
  const int pillW = fix ? kFixPillW : kWaitPillW;
  const int pillH = 16;
  const int pillX = scrW - pad - pillW - 2;
  const int pillY = rowY[0] + (kWardTextLineH - pillH) / 2;
  const int maxTextW = wardCardTextMaxW(pad, cardW);
  tft.fillRoundRect(pad, layout.gpsY, cardW, layout.gpsH, kWardUiRadius, UI_FG);
  tft.drawRoundRect(pad, layout.gpsY, cardW, layout.gpsH, kWardUiRadius, UI_LINE);
  tft.drawBitmap(iconX, iconY, bitmap_icon_satellite_dish, kWardCardIconSz, kWardCardIconSz,
                 UI_ICON);
  tft.setTextFont(1);
  tft.setTextColor(UI_TEXT, UI_FG);
  tft.drawString("GPS", textX, rowY[0]);
  if (fix) {
    wardDrawPill(pillX, pillY, kFixPillW, pillH, "FIX", GREEN, BLACK);
  } else {
    wardDrawPill(pillX, pillY, kWaitPillW, pillH, "WAIT", ORANGE, FEATURE_BG);
  }
  tft.setTextColor(UI_DIM_TEXT, UI_FG);
  if (!isnan(navAltM) && fix) {
    snprintf(buf, sizeof(buf), "Sats %u  HDOP %.1f  Alt %.0fm", visibleSats,
             (double)hdopLive, (double)navAltM);
  } else {
    snprintf(buf, sizeof(buf), "Sats %u  HDOP %.1f", visibleSats,
             hdopLive >= 0.f ? (double)hdopLive : -1.0);
  }
  tft.drawString(wardFitTextWidth(buf, maxTextW), textX, rowY[1]);
  if (fix) {
    snprintf(buf, sizeof(buf), "%.4f  %.4f", navLat, navLon);
    tft.drawString(wardFitTextWidth(buf, maxTextW), textX, rowY[2]);
  } else {
    tft.drawString("No fix yet", textX, rowY[2]);
  }
  }

  if (radioDirty) {
  const int radioTextX = pad + 58;
  const int maxTextW = cardW - (radioTextX - pad) - kWardInnerPad;
  const int row1Y = layout.radioY + kWardInnerPad;
  const int row2Y = layout.radioY + layout.radioH - kWardInnerPad - 8;
  tft.fillRoundRect(pad, layout.radioY, cardW, layout.radioH, kWardUiRadius, UI_FG);
  tft.drawRoundRect(pad, layout.radioY, cardW, layout.radioH, kWardUiRadius, UI_LINE);
  const int radioIconY = layout.radioY + (layout.radioH - 16) / 2;
  int ix = pad + kWardInnerPad;
  if (rm == WardRadioMode::WiFi || rm == WardRadioMode::Both) {
    tft.drawBitmap(ix, radioIconY, bitmap_icon_wifi, 16, 16, rm == WardRadioMode::WiFi ? ORANGE : UI_DIM_TEXT);
    ix += 20;
  }
  if (rm == WardRadioMode::Ble || rm == WardRadioMode::Both) {
    tft.drawBitmap(ix, radioIconY, bitmap_icon_ble, 16, 16, rm == WardRadioMode::Ble ? ORANGE : UI_DIM_TEXT);
  }
  tft.setTextFont(1);
  tft.setTextColor(UI_TEXT, UI_FG);
  tft.drawString(wardRadioModeShort(rm), radioTextX, row1Y);
  snprintf(buf, sizeof(buf), "%ums cap %d", (unsigned)s_cfgScanMs, (int)s_cfgMaxAps);
  tft.setTextColor(UI_DIM_TEXT, UI_FG);
  tft.drawString(wardFitTextWidth(buf, maxTextW), radioTextX, row2Y);
  }

  const bool logPanelDirty = fullPaint || s_wardLogDirty;
  if (logPanelDirty && layout.hintH >= 20) {
    char snap[kWardLogLines][kWardLogCols + 1];
    bool snapGreen[kWardLogLines];
    uint32_t genSnap = 0;
    taskENTER_CRITICAL(&s_wardLogMux);
    memcpy(snap, s_wardLog, sizeof(snap));
    memcpy(snapGreen, s_wardLogGreen, sizeof(snapGreen));
    genSnap = s_wardLogGen;
    taskEXIT_CRITICAL(&s_wardLogMux);

    tft.fillRoundRect(pad, layout.hintY, cardW, layout.hintH, kWardUiRadius, UI_FG);
    tft.drawRoundRect(pad, layout.hintY, cardW, layout.hintH, kWardUiRadius, UI_LINE);
    tft.setTextFont(1);
    tft.setTextDatum(TL_DATUM);
    const int lx = pad + kWardInnerPad;
    const int innerTop = layout.hintY + kWardInnerPad;
    const int innerBot = layout.hintY + layout.hintH - kWardInnerPad;
    const int innerH = innerBot - innerTop;
    int linesToDraw = innerH / kWardLogLineH;
    if (linesToDraw > kWardLogLines) {
      linesToDraw = kWardLogLines;
    }
    if (linesToDraw < 1) {
      linesToDraw = 1;
    }
    const int skip = kWardLogLines - linesToDraw;
    const int blockH = linesToDraw * kWardLogLineH;
    int ty = innerBot - blockH;
    if (ty < innerTop) {
      ty = innerTop;
    }
    for (int i = 0; i < linesToDraw; ++i, ty += kWardLogLineH) {
      const int src = skip + i;
      if (snap[src][0] == '\0') {
        continue;
      }
      tft.setTextColor(snapGreen[src] ? UI_OK : UI_DIM_TEXT, UI_FG);
      tft.drawString(snap[src], lx, ty);
    }
    taskENTER_CRITICAL(&s_wardLogMux);
    if (s_wardLogGen == genSnap) {
      s_wardLogDirty = false;
    }
    taskEXIT_CRITICAL(&s_wardLogMux);
  }
}

static void wardLayoutSettingsButtons() {
  using BS = FeatureUI::ButtonStyle;
  const WardSetLayout L = wardComputeSetLayout();
  const int16_t W = tft.width();
  const int16_t bw3 = (int16_t)((W - 2 * kWSetPad - 2 * kWSetGap) / 3);
  const int16_t bw2 = (int16_t)((W - 2 * kWSetPad - kWSetGap) / 2);
  const int16_t halfW = (int16_t)((W - 2 * kWSetPad - kWSetGap) / 2);

  s_wardSetBtns[0] = {(int16_t)kWSetPad,
                      (int16_t)L.modeBtnY,
                      bw3,
                      (int16_t)kWSetBtnH,
                      "WiFi",
                      (s_editRadioMode == WardRadioMode::WiFi) ? BS::Primary : BS::Secondary,
                      false};
  s_wardSetBtns[1] = {(int16_t)(kWSetPad + bw3 + kWSetGap),
                      (int16_t)L.modeBtnY,
                      bw3,
                      (int16_t)kWSetBtnH,
                      "BLE",
                      (s_editRadioMode == WardRadioMode::Ble) ? BS::Primary : BS::Secondary,
                      false};
  s_wardSetBtns[2] = {(int16_t)(kWSetPad + 2 * (bw3 + kWSetGap)),
                      (int16_t)L.modeBtnY,
                      bw3,
                      (int16_t)kWSetBtnH,
                      "Both",
                      (s_editRadioMode == WardRadioMode::Both) ? BS::Primary : BS::Secondary,
                      false};

  s_wardSetBtns[3] = {(int16_t)kWSetPad,
                      (int16_t)L.intervalBtnY,
                      bw2,
                      (int16_t)kWSetBtnH,
                      "-500ms",
                      BS::Secondary,
                      false};
  s_wardSetBtns[4] = {(int16_t)(kWSetPad + bw2 + kWSetGap),
                      (int16_t)L.intervalBtnY,
                      bw2,
                      (int16_t)kWSetBtnH,
                      "+500ms",
                      BS::Secondary,
                      false};

  s_wardSetBtns[5] = {(int16_t)kWSetPad,
                      (int16_t)L.capBtnY,
                      bw2,
                      (int16_t)kWSetBtnH,
                      "Rows -",
                      BS::Secondary,
                      false};
  s_wardSetBtns[6] = {(int16_t)(kWSetPad + bw2 + kWSetGap),
                      (int16_t)L.capBtnY,
                      bw2,
                      (int16_t)kWSetBtnH,
                      "Rows +",
                      BS::Secondary,
                      false};

  if (!featureHasTouchNavBar()) {
    const int16_t wigleY = (int16_t)(L.capBtnY + kWSetBtnH + kWSetSectionGap);
    s_wardSetBtns[7] = {(int16_t)kWSetPad,
                        wigleY,
                        halfW,
                        (int16_t)kWSetBtnH,
                        "Upload",
                        BS::Primary,
                        false};
    s_wardSetBtns[8] = {(int16_t)(kWSetPad + halfW + kWSetGap),
                        wigleY,
                        halfW,
                        (int16_t)kWSetBtnH,
                        "WiGLE cfg",
                        BS::Secondary,
                        false};
  }
}

static void wardDrawSettingsPage() {
  const int scrW = tft.width();
  const int contentBottom = wardContentBottom();
  const int pad = kWSetPad;
  const int cardW = scrW - 2 * pad;
  const WardSetLayout layout = wardComputeSetLayout();
  char buf[96];
  const bool fullPaint = !s_wardSetSnap.valid;
  const bool radioDirty = fullPaint || s_editRadioMode != s_wardSetSnap.radio;
  const bool intervalDirty = fullPaint || s_editScanMs != s_wardSetSnap.scanMs;
  const bool maxDirty = fullPaint || s_editMaxAps != s_wardSetSnap.maxAps;

  if (fullPaint) {
    tft.fillRect(0, kWardBodyY, scrW, contentBottom - kWardBodyY, FEATURE_BG);
  }
  tft.setTextDatum(TL_DATUM);

  wardLayoutSettingsButtons();

  if (fullPaint) {
    wardDrawSetHeader(pad, cardW, layout);
  }

  if (radioDirty) {
    for (int i = 0; i < 3; ++i) {
      FeatureUI::drawButton(s_wardSetBtns[i]);
    }
  }

  if (intervalDirty) {
    snprintf(buf, sizeof(buf), "%lu ms", (unsigned long)s_editScanMs);
    wardDrawSetInlineCard(pad, cardW, layout.intervalCardY, "INTERVAL", buf);
    FeatureUI::drawButton(s_wardSetBtns[3]);
    FeatureUI::drawButton(s_wardSetBtns[4]);
  }

  if (maxDirty) {
    snprintf(buf, sizeof(buf), "%d rows", s_editMaxAps);
    wardDrawSetInlineCard(pad, cardW, layout.capCardY, "ROW CAP", buf);
    FeatureUI::drawButton(s_wardSetBtns[5]);
    FeatureUI::drawButton(s_wardSetBtns[6]);
  }

  if (!featureHasTouchNavBar()) {
    FeatureUI::drawButton(s_wardSetBtns[7]);
    FeatureUI::drawButton(s_wardSetBtns[8]);
  }
}

#ifndef WARD_WIGLE_CFG_PATH
#define WARD_WIGLE_CFG_PATH "/config/wigle.txt"
#endif
#ifndef WARD_WIGLE_TMP_CSV
#define WARD_WIGLE_TMP_CSV "/wd_wigle_upload.csv"
#endif

static void wardTrimEnd(char* s) {
  if (!s) {
    return;
  }
  size_t n = strlen(s);
  while (n > 0 && (s[n - 1] == '\r' || s[n - 1] == '\n' || s[n - 1] == ' ' || s[n - 1] == '\t')) {
    s[--n] = '\0';
  }
}

// ---- WiGLE on-device editor (uses KeyboardUI; writes WARD_WIGLE_CFG_PATH) ----
static char s_wigUser[96];
static char s_wigTok[160];
static char s_wigSsid[80];
static char s_wigPass[80];
static bool s_wigUseSavedWifi = false;
static bool s_wigleCfgDirty = true;

static void wardWigleSanitizeOneLine(char* s) {
  if (!s) {
    return;
  }
  for (char* p = s; *p; ++p) {
    if (*p == '\r' || *p == '\n') {
      *p = ' ';
    }
  }
}

static void wardWigleLoadEditBuffers() {
  memset(s_wigUser, 0, sizeof(s_wigUser));
  memset(s_wigTok, 0, sizeof(s_wigTok));
  memset(s_wigSsid, 0, sizeof(s_wigSsid));
  memset(s_wigPass, 0, sizeof(s_wigPass));
  s_wigUseSavedWifi = false;
  WardSdWindow io;
  if (!io.locked()) {
    s_wigleCfgDirty = true;
    return;
  }
  wardClaimSdBus();
  File f = SD.open(WARD_WIGLE_CFG_PATH, FILE_READ);
  if (!f) {
    s_wigleCfgDirty = true;
    return;
  }
  auto rdLine = [&](char* buf, size_t cap) {
    if (!f.available() || cap < 2u) {
      buf[0] = '\0';
      return;
    }
    size_t n = f.readBytesUntil('\n', buf, cap - 1);
    buf[n] = '\0';
    wardTrimEnd(buf);
  };
  auto rdDataLine = [&](char* buf, size_t cap) {
    buf[0] = '\0';
    while (f.available()) {
      rdLine(buf, cap);
      const char* p = buf;
      while (*p == ' ' || *p == '\t') {
        ++p;
      }
      if (*p == '\0') {
        continue;
      }
      if (*p == '#') {
        continue;
      }
      break;
    }
  };
  rdDataLine(s_wigUser, sizeof(s_wigUser));
  rdDataLine(s_wigTok, sizeof(s_wigTok));
  rdDataLine(s_wigSsid, sizeof(s_wigSsid));
  rdDataLine(s_wigPass, sizeof(s_wigPass));
  f.close();
  bool autoWifi = !s_wigSsid[0] || strcmp(s_wigSsid, "-") == 0;
  if (!autoWifi) {
    const char* p = s_wigSsid;
    const char* q = "auto";
    for (; *p && *q; ++p, ++q) {
      if (tolower((unsigned char)*p) != tolower((unsigned char)*q)) {
        break;
      }
    }
    autoWifi = (*p == '\0' && *q == '\0');
  }
  if (autoWifi) {
    s_wigUseSavedWifi = true;
    s_wigSsid[0] = '\0';
    s_wigPass[0] = '\0';
  }
  wardWigleSanitizeOneLine(s_wigUser);
  wardWigleSanitizeOneLine(s_wigTok);
  wardWigleSanitizeOneLine(s_wigSsid);
  wardWigleSanitizeOneLine(s_wigPass);
  s_wigleCfgDirty = true;
}

static bool wardWigleEnsureConfigDir() {
  WardSdWindow io;
  if (!io.locked()) return false;
  wardClaimSdBus();
  if (!wardSdAvailable()) {
    return false;
  }
  if (SD.exists("/config")) {
    return true;
  }
  return SD.mkdir("/config");
}

static bool wardWigleSaveCfgToSd() {
  wardWigleSanitizeOneLine(s_wigUser);
  wardWigleSanitizeOneLine(s_wigTok);
  wardWigleSanitizeOneLine(s_wigSsid);
  wardWigleSanitizeOneLine(s_wigPass);
  if (!s_wigUser[0] || !s_wigTok[0]) {
    wardNotify("WiGLE", "API name and token are required.");
    return false;
  }
  WardSdWindow io;
  if (!io.locked()) {
    wardNotify("WiGLE", "SD bus busy.");
    return false;
  }
  if (!wardWigleEnsureConfigDir()) {
    wardNotify("WiGLE", "Cannot create /config on SD.");
    return false;
  }
  File out = SD.open(WARD_WIGLE_CFG_PATH, FILE_WRITE);
  if (!out) {
    wardNotify("WiGLE", "Cannot write wigle.txt");
    return false;
  }
  out.println(s_wigUser);
  out.println(s_wigTok);
  if (s_wigUseSavedWifi) {
    out.println("AUTO");
    out.println("");
  } else {
    out.println(s_wigSsid);
    out.println(s_wigPass);
  }
  out.close();
  wardNotify("WiGLE", "Saved /config/wigle.txt");
  return true;
}

static void wardDrawWigleCfgPage();

static void wardWigleRunFieldEditor(const char* title, char* buf, size_t cap, uint8_t maxKbLen, bool requireNonEmpty) {
  s_fgScanPaused = true;
  delay(200);
  OnScreenKeyboardConfig cfg{};
  cfg.titleLine1 = title;
  cfg.titleLine2 = "^ caps, # sym";
  osKeyboardUseStandardLayout(cfg);
  cfg.maxLen = maxKbLen;
  cfg.shuffleNames = nullptr;
  cfg.shuffleCount = 0;
  cfg.buttonsY = 195;
  cfg.backLabel = "Back";
  cfg.middleLabel = "Del";
  cfg.okLabel = "OK";
  cfg.enableShuffle = false;
  cfg.requireNonEmpty = requireNonEmpty;
  cfg.emptyErrorMsg = requireNonEmpty ? "Cannot be empty" : "";
  const String init = String(buf);
  const OnScreenKeyboardResult r = showOnScreenKeyboard(cfg, init);
  s_fgScanPaused = false;
  if (r.accepted) {
    strncpy(buf, r.text.c_str(), cap - 1);
    buf[cap - 1] = '\0';
  }
  wardUiInvalidateAll();
  wardDrawWigleCfgPage();
  wardSetNavLabels(WardPage::WigleCfg);
  wardDrawIconToolbar(WardPage::WigleCfg, s_bgTask != nullptr, false);
  wardPumpNavChrome();
  s_lastWardInputMs = millis();
}

static constexpr int kWigleRowH = 30;
static constexpr int kWigleRowGap = 4;
static constexpr int kWigleFirstRowY = kWardBodyY + 34;

static int wardWigleHitBodyRow(int x, int y) {
  if (x < 8 || x >= tft.width() - 8) {
    return -1;
  }
  const int ry = y - kWigleFirstRowY;
  const int step = kWigleRowH + kWigleRowGap;
  if (ry < 0 || step <= 0) {
    return -1;
  }
  const int idx = ry / step;
  if (idx < 0 || idx > 4) {
    return -1;
  }
  const int within = ry - idx * step;
  if (within > kWigleRowH) {
    return -1;
  }
  return idx;
}

static void wardDrawWigleCfgPage() {
  const int scrW = tft.width();
  const int contentBottom = wardContentBottom();
  const int pad = kWSetPad;
  const int cardW = scrW - 2 * pad;
  tft.fillRect(0, kWardBodyY, scrW, contentBottom - kWardBodyY, FEATURE_BG);
  tft.setTextDatum(TL_DATUM);
  tft.setTextFont(2);
  tft.setTextColor(UI_TEXT, FEATURE_BG);
  tft.drawString("WiGLE config", pad, kWardBodyY + 2);
  tft.setTextFont(1);
  tft.setTextColor(UI_DIM_TEXT, FEATURE_BG);
  if (!featureHasTouchNavBar()) {
    tft.drawString("Back  Check = save to SD", pad, kWardBodyY + 18);
  }

  auto rowCard = [&](int idx, const char* label, const char* val, bool dim) {
    const int y = kWigleFirstRowY + idx * (kWigleRowH + kWigleRowGap);
    const int labelY = y + kWardInnerPad;
    const int valueY = y + kWigleRowH - kWardInnerPad - 8;
    const int valueMaxW = cardW - kWardInnerPad * 2;
    tft.fillRoundRect(pad, y, cardW, kWigleRowH, kWardUiRadius, UI_FG);
    tft.drawRoundRect(pad, y, cardW, kWigleRowH, kWardUiRadius, UI_LINE);
    tft.setTextColor(dim ? UI_DIM_TEXT : UI_ICON, UI_FG);
    tft.drawString(label, pad + kWardInnerPad, labelY);
    tft.setTextColor(dim ? UI_DIM_TEXT : UI_TEXT, UI_FG);
    const char* show = (val && val[0]) ? val : "(empty)";
    tft.drawString(wardFitTextWidth(show, valueMaxW), pad + kWardInnerPad, valueY);
  };

  rowCard(0, "API name", s_wigUser, false);
  rowCard(1, "API token", s_wigTok, false);
  rowCard(2, "Wi-Fi SSID", s_wigSsid, s_wigUseSavedWifi);
  rowCard(3, "Wi-Fi password", s_wigPass, s_wigUseSavedWifi);
  const int y4 = kWigleFirstRowY + 4 * (kWigleRowH + kWigleRowGap);
  tft.fillRoundRect(pad, y4, cardW, kWigleRowH, kWardUiRadius, UI_FG);
  tft.drawRoundRect(pad, y4, cardW, kWigleRowH, kWardUiRadius, UI_LINE);
  tft.setTextColor(UI_TEXT, UI_FG);
  const char* autoLine = s_wigUseSavedWifi ? "Auto Wi-Fi ON (tap to edit SSID)"
                                           : "Auto Wi-Fi OFF (tap for saved NVS)";
  tft.drawString(wardFitTextWidth(autoLine, cardW - kWardInnerPad * 2), pad + kWardInnerPad,
                 y4 + (kWigleRowH - 8) / 2);
}

static int wardPollWigleCfgCombinedHit() {
  int x = 0, y = 0;
  if (!readTouchXYDismiss(x, y)) {
    return -1;
  }
  const uint32_t t = millis();
  if ((uint32_t)(t - s_lastWardInputMs) < 120u) {
    return -1;
  }
  s_lastWardInputMs = t;
  if (toolbarIconHitY(y, kWardIconRowY)) {
    int16_t ix[4];
    wardToolbarIconXs(WardPage::WigleCfg, ix);
    if (toolbarIconHitX(x, ix[0])) {
      s_lastTbMs = t;
      return 0;
    }
    if (toolbarIconHitX(x, ix[3])) {
      s_lastTbMs = t;
      return 3;
    }
    return -1;
  }
  const int row = wardWigleHitBodyRow(x, y);
  if (row >= 0) {
    return 10 + row;
  }
  return -1;
}

static int wardWifiChannelToMHz(int ch) {
  if (ch >= 1 && ch <= 13) {
    return 2412 + (ch - 1) * 5;
  }
  if (ch == 14) {
    return 2484;
  }
  if (ch >= 32) {
    return 5000 + ch * 5;
  }
  return 0;
}

static void wardMacToLowerColons(char* mac) {
  if (!mac) {
    return;
  }
  for (char* p = mac; *p; ++p) {
    if (*p >= 'A' && *p <= 'Z') {
      *p = (char)(*p - 'A' + 'a');
    }
  }
}

static void wardAuthToWigleCaps(const char* auth, char* out, size_t outSz) {
  if (!out || outSz < 8u) {
    return;
  }
  out[0] = '\0';
  if (!auth || !auth[0]) {
    snprintf(out, outSz, "[ESS]");
    return;
  }
  if (!strcmp(auth, "OPEN")) {
    snprintf(out, outSz, "[ESS]");
  } else if (!strcmp(auth, "WEP")) {
    snprintf(out, outSz, "[WEP][ESS]");
  } else if (!strcmp(auth, "WPA_PSK")) {
    snprintf(out, outSz, "[WPA-PSK-CCMP][ESS]");
  } else if (!strcmp(auth, "WPA2_PSK")) {
    snprintf(out, outSz, "[WPA2-PSK-CCMP][ESS]");
  } else if (!strcmp(auth, "WPA_WPA2_PSK")) {
    snprintf(out, outSz, "[WPA2-PSK-CCMP][WPA-PSK-CCMP][ESS]");
  } else if (!strcmp(auth, "WPA2_ENT")) {
    snprintf(out, outSz, "[WPA2-EAP-CCMP][ESS]");
  } else if (!strcmp(auth, "WPA3_PSK")) {
    snprintf(out, outSz, "[WPA3-SAE-CCMP][ESS]");
  } else if (!strcmp(auth, "WPA2_WPA3_PSK")) {
    snprintf(out, outSz, "[WPA2-PSK-CCMP][WPA3-SAE-CCMP][ESS]");
  } else {
    snprintf(out, outSz, "[%s][ESS]", auth);
  }
}

/** Split ward CSV line into fields (handles quoted SSID/name with commas). Returns field count. */
static int wardSplitWardCsvLine(char* line, char* fields[], int maxFields) {
  bool inq = false;
  char* start = line;
  int nf = 0;
  for (char* p = line; *p && nf < maxFields; ++p) {
    if (*p == '"') {
      if (inq && p[1] == '"') {
        ++p;
        continue;
      }
      inq = !inq;
      continue;
    }
    if (*p == ',' && !inq) {
      *p = '\0';
      fields[nf++] = start;
      start = p + 1;
    }
  }
  fields[nf++] = start;
  return nf;
}

/** Strip RFC4180 outer quotes and `""` escapes (field points into split line buffer). */
static void wardStripCsvQuotes(char* s) {
  if (!s || !s[0]) {
    return;
  }
  size_t n = strlen(s);
  if (n >= 2u && s[0] == '"' && s[n - 1u] == '"') {
    memmove(s, s + 1, n - 2u);
    s[n - 2u] = '\0';
    char* w = s;
    for (const char* p = s; *p;) {
      if (*p == '"' && p[1] == '"') {
        *w++ = '"';
        p += 2;
      } else {
        *w++ = *p++;
      }
    }
    *w = '\0';
  }
}

/** `dd/mm/yy` from GPS log -> `yyyy-mm-dd` (UTC assumption). */
static bool wardDdMmYyToIso(const char* ddmmyy, char* iso, size_t isoSz) {
  if (!ddmmyy || !iso || isoSz < 12u) {
    return false;
  }
  int d0 = 0, m0 = 0, y0 = 0;
  if (sscanf(ddmmyy, "%d/%d/%d", &d0, &m0, &y0) != 3) {
    return false;
  }
  int yFull = y0;
  if (yFull < 70) {
    yFull += 2000;
  } else if (yFull < 100) {
    yFull += 1900;
  }
  snprintf(iso, isoSz, "%04d-%02d-%02d", yFull, m0, d0);
  return true;
}

static bool wardConvertWardCsvToWigle(const char* srcPath, File& out) {
  File in = SD.open(srcPath, FILE_READ);
  if (!in) {
    return false;
  }
  out.print("WigleWifi-1.6,appRelease=1.0,model=ESP32-DIV,release=1.0,device=wardrive,display=,board=ESP32,"
             "brand=ESP32-DIV,star=Sol,body=3,subBody=0\r\n");
  out.print("MAC,SSID,AuthMode,FirstSeen,Channel,Frequency,RSSI,CurrentLatitude,CurrentLongitude,AltitudeMeters,"
            "AccuracyMeters,RCOIs,MfgrId,Type\r\n");

  char line[400];
  while (in.available()) {
    size_t n = in.readBytesUntil('\n', line, sizeof(line) - 1u);
    line[n] = '\0';
    wardTrimEnd(line);
    if (!line[0]) {
      continue;
    }
    if (strncmp(line, "epoch_ms", 8) == 0) {
      continue;
    }
    char* fld[20];
    int nf = wardSplitWardCsvLine(line, fld, 20);
    if (nf < 14) {
      continue;
    }
    const char* utc = fld[1];
    const char* date = fld[2];
    const char* lat = fld[3];
    const char* lon = fld[4];
    const char* alt = fld[5];
    const char* hdop = fld[8];
    const char* radio = fld[9];
    const char* bssid = fld[11];
    const char* chs = fld[12];
    const char* rssi = fld[13];
    const char* auth = (nf >= 15) ? fld[14] : "";
    wardStripCsvQuotes(fld[10]);

    char isoDate[16];
    if (!wardDdMmYyToIso(date, isoDate, sizeof(isoDate))) {
      snprintf(isoDate, sizeof(isoDate), "1970-01-01");
    }
    char firstSeen[40];
    snprintf(firstSeen, sizeof(firstSeen), "%s %s", isoDate, utc);

    double acc = 25.0;
    if (hdop && hdop[0]) {
      double h = strtod(hdop, nullptr);
      if (h > 0.0 && h < 200.0) {
        acc = h * 4.0;
      }
    }
    int altM = 0;
    if (alt && alt[0]) {
      altM = (int)lroundf((float)strtod(alt, nullptr));
    }

    const char* latS = (lat && lat[0]) ? lat : "0.0";
    const char* lonS = (lon && lon[0]) ? lon : "0.0";

    if (!strcmp(radio, "WIFI")) {
      char caps[96];
      wardAuthToWigleCaps(auth, caps, sizeof(caps));
      char mac[24];
      snprintf(mac, sizeof(mac), "%s", bssid);
      wardMacToLowerColons(mac);
      int ch = (int)strtol(chs, nullptr, 10);
      int mhz = wardWifiChannelToMHz(ch);
      out.print(mac);
      out.print(',');
      wardAppendCsvString(out, fld[10]);
      out.print(',');
      wardAppendCsvString(out, caps);
      out.printf(",%s,%d,%d,%s,%s,%s,%d,%.2f,,,WIFI\r\n", firstSeen, ch, mhz, rssi, latS, lonS, altM, acc);
    } else if (!strcmp(radio, "BLE")) {
      char mac[24];
      snprintf(mac, sizeof(mac), "%s", bssid);
      wardMacToLowerColons(mac);
      out.print(mac);
      out.print(',');
      wardAppendCsvString(out, fld[10]);
      out.print(',');
      wardAppendCsvString(out, "Misc [LE]");
      out.printf(",%s,0,,%s,%s,%s,%d,%.2f,,,BLE\r\n", firstSeen, rssi, latS, lonS, altM, acc);
    }
  }
  in.close();
  return true;
}

/** If line 3 is empty, `-`, or `auto`, use `WiFi.begin()` (ESP32 NVS credentials from a prior connect). */
static bool wardReadWigleConfig(char* apiUser, size_t userSz, char* apiTok, size_t tokSz, char* staSsid,
                                size_t ssidSz, char* staPass, size_t passSz, bool* useStoredWifi) {
  if (!apiUser || !apiTok || !staSsid || !staPass) {
    return false;
  }
  if (useStoredWifi) {
    *useStoredWifi = false;
  }
  apiUser[0] = apiTok[0] = staSsid[0] = staPass[0] = '\0';
  WardSdWindow io;
  if (!io.locked()) return false;
  wardClaimSdBus();
  File f = SD.open(WARD_WIGLE_CFG_PATH, FILE_READ);
  if (!f) {
    return false;
  }
  auto rdLine = [&](char* buf, size_t cap) {
    if (!f.available() || cap < 2u) {
      buf[0] = '\0';
      return;
    }
    size_t n = f.readBytesUntil('\n', buf, cap - 1);
    buf[n] = '\0';
    wardTrimEnd(buf);
  };
  /** Next non-empty line that is not a # comment (for hand-edited templates). */
  auto rdDataLine = [&](char* buf, size_t cap) {
    buf[0] = '\0';
    while (f.available()) {
      rdLine(buf, cap);
      const char* p = buf;
      while (*p == ' ' || *p == '\t') {
        ++p;
      }
      if (*p == '\0') {
        continue;
      }
      if (*p == '#') {
        continue;
      }
      break;
    }
  };
  rdDataLine(apiUser, userSz);
  rdDataLine(apiTok, tokSz);
  rdDataLine(staSsid, ssidSz);
  rdDataLine(staPass, passSz);
  f.close();
  if (!apiUser[0] || !apiTok[0]) {
    return false;
  }
  bool autoWifi = !staSsid[0] || strcmp(staSsid, "-") == 0;
  if (!autoWifi) {
    const char* p = staSsid;
    const char* q = "auto";
    for (; *p && *q; ++p, ++q) {
      if (tolower((unsigned char)*p) != tolower((unsigned char)*q)) {
        break;
      }
    }
    autoWifi = (*p == '\0' && *q == '\0');
  }
  if (autoWifi) {
    if (useStoredWifi) {
      *useStoredWifi = true;
    }
    staSsid[0] = '\0';
    staPass[0] = '\0';
  }
  return true;
}

static bool wardBuildBasicAuth(const char* user, const char* token, char* b64, size_t b64Cap) {
  char plain[320];
  snprintf(plain, sizeof(plain), "%s:%s", user, token);
  size_t plainLen = strlen(plain);
  size_t olen = 0;
  int err = mbedtls_base64_encode((unsigned char*)b64, b64Cap, &olen, (const unsigned char*)plain, plainLen);
  if (err != 0 || olen == 0 || olen >= b64Cap) {
    return false;
  }
  b64[olen] = '\0';
  return true;
}

static bool wardWigleStreamUpload(File& csv, const char* uploadName, const char* b64Auth, char* errBuf, size_t errCap) {
  if (errBuf && errCap) {
    errBuf[0] = '\0';
  }
  WiFiClientSecure cli;
  cli.setInsecure();
  if (!cli.connect("api.wigle.net", 443)) {
    if (errBuf && errCap) {
      snprintf(errBuf, errCap, "TLS connect failed");
    }
    return false;
  }

  const char* boundary = "----esp32divWigle7aF3";
  char partDonate[160];
  snprintf(partDonate, sizeof(partDonate),
           "--%s\r\n"
           "Content-Disposition: form-data; name=\"donate\"\r\n\r\n"
           "false\r\n",
           boundary);

  String head2 = String("--") + boundary + "\r\n" + "Content-Disposition: form-data; name=\"file\"; filename=\"" +
                 String(uploadName) + "\"\r\n" + "Content-Type: text/csv\r\n\r\n";
  String tail = String("\r\n--") + boundary + "--\r\n";

  const size_t part1Len = strlen(partDonate);
  const size_t head2Len = head2.length();
  const size_t tailLen = tail.length();
  const size_t fileLen = csv.size();
  const size_t contentLen = part1Len + head2Len + fileLen + tailLen;

  cli.printf("POST /api/v2/file/upload HTTP/1.1\r\nHost: api.wigle.net\r\n");
  cli.printf("User-Agent: ESP32-DIV-Wardrive/1\r\n");
  cli.printf("Authorization: Basic %s\r\n", b64Auth);
  cli.printf("Content-Type: multipart/form-data; boundary=%s\r\n", boundary);
  cli.printf("Content-Length: %u\r\n\r\n", (unsigned)contentLen);

  cli.write((const uint8_t*)partDonate, part1Len);
  cli.print(head2);

  csv.seek(0);
  uint8_t buf[512];
  while (csv.available()) {
    size_t n = csv.read(buf, sizeof(buf));
    if (n) {
      cli.write(buf, n);
    }
    yield();
  }
  cli.print(tail);

  unsigned long t0 = millis();
  int code = -1;
  while (cli.connected() && (millis() - t0) < 45000UL) {
    if (cli.available()) {
      String ln = cli.readStringUntil('\n');
      ln.trim();
      if (ln.length() > 5 && strncmp(ln.c_str(), "HTTP/", 5) == 0) {
        int c0 = -1;
        if (sscanf(ln.c_str(), "HTTP/%*d.%*d %d", &c0) == 1) {
          code = c0;
        }
      }
      if (code > 0 && ln.length() == 0) {
        break;
      }
    } else {
      delay(2);
    }
  }
  String body;
  while (cli.available() && body.length() < 512) {
    body += (char)cli.read();
  }
  cli.stop();

  if (code < 200 || code > 299) {
    if (errBuf && errCap) {
      if (code < 0) {
        snprintf(errBuf, errCap, "No HTTP status %.80s", body.c_str());
      } else {
        snprintf(errBuf, errCap, "HTTP %d %.80s", code, body.c_str());
      }
    }
    return false;
  }
  (void)body;
  return true;
}

/** Pause scans, join Wi‑Fi, convert CSV to WiGLE v1.6, upload, disconnect. */
static void wardPerformWigleUpload(const char* srcCsvPath, File* liveLog) {
  char apiUser[96];
  char apiTok[128];
  char staSsid[80];
  char staPass[80];
  bool useStoredWifi = false;
  if (!wardReadWigleConfig(apiUser, sizeof(apiUser), apiTok, sizeof(apiTok), staSsid, sizeof(staSsid), staPass,
                           sizeof(staPass), &useStoredWifi)) {
    wardNotify("WiGLE", "SD:/config/wigle.txt — line1: WiGLE API name, line2: token. If this ESP32 already "
                        "joined Wi‑Fi once, stop at line 2. Else add line3=SSID line4=password. Optional "
                        "line3 AUTO or - uses saved Wi‑Fi only.");
    return;
  }

  char b64[512];
  if (!wardBuildBasicAuth(apiUser, apiTok, b64, sizeof(b64))) {
    wardNotify("WiGLE", "Auth encode failed.");
    return;
  }

  wardLogPush("WiGLE: start");
  s_fgScanPaused = true;
  delay(450);

  // Upload streams the temporary file for several seconds. Keep GPIO5 in
  // chip-select mode and own the filesystem for that complete interval; the
  // GPS UART resumes automatically when this function returns.
  WardSdWindow sdIo(3000);
  if (!sdIo.locked()) {
    wardNotify("WiGLE", "SD bus busy.");
    s_fgScanPaused = false;
    return;
  }

  if (liveLog) {
    liveLog->flush();
  }

  WiFi.scanDelete();
  WiFi.disconnect();
  delay(150);
  WiFi.mode(WIFI_STA);
  if (useStoredWifi) {
    WiFi.begin();
  } else {
    WiFi.begin(staSsid, staPass);
  }

  bool gotIp = false;
  for (int i = 0; i < 70; i++) {
    if (WiFi.status() == WL_CONNECTED) {
      gotIp = true;
      break;
    }
    delay(400);
  }
  if (!gotIp) {
    wardNotify("WiGLE", useStoredWifi ? "WiFi failed. Connect this device to Wi‑Fi once in another tool, "
                                        "or add SSID + password on lines 3–4 of wigle.txt."
                                      : "WiFi connect failed (check wigle.txt SSID/pass).");
    WiFi.disconnect();
    delay(100);
    s_fgScanPaused = false;
    return;
  }

  wardLogPush("WiGLE: WiFi OK");
  wardClaimSdBus();
  File out = SD.open(WARD_WIGLE_TMP_CSV, FILE_WRITE);
  if (!out) {
    wardNotify("WiGLE", "Could not write temp CSV on SD.");
    WiFi.disconnect();
    delay(100);
    s_fgScanPaused = false;
    return;
  }
  wardLogPush("WiGLE: convert");
  if (!wardConvertWardCsvToWigle(srcCsvPath, out)) {
    out.close();
    SD.remove(WARD_WIGLE_TMP_CSV);
    wardNotify("WiGLE", "Could not read ward CSV or convert.");
    WiFi.disconnect();
    delay(100);
    s_fgScanPaused = false;
    return;
  }
  out.flush();
  out.close();

  File up = SD.open(WARD_WIGLE_TMP_CSV, FILE_READ);
  if (!up || up.size() < 64) {
    if (up) {
      up.close();
    }
    SD.remove(WARD_WIGLE_TMP_CSV);
    wardNotify("WiGLE", "Converted file empty or missing.");
    WiFi.disconnect();
    delay(100);
    s_fgScanPaused = false;
    return;
  }

  const char* slash = strrchr(srcCsvPath, '/');
  const char* base = slash ? slash + 1 : srcCsvPath;
  char uploadName[48];
  snprintf(uploadName, sizeof(uploadName), "%s", base);
  for (char* p = uploadName; *p; ++p) {
    if (*p == '"' || *p == '\\' || *p == '\r' || *p == '\n') {
      *p = '_';
    }
  }

  wardLogPush("WiGLE: POST");
  char err[160];
  bool ok = wardWigleStreamUpload(up, uploadName[0] ? uploadName : "wardrive.csv", b64, err, sizeof(err));
  up.close();
  SD.remove(WARD_WIGLE_TMP_CSV);

  WiFi.disconnect();
  delay(120);

  s_fgScanPaused = false;

  if (ok) {
    wardNotify("WiGLE", "Upload OK. Check wigle.net uploads.");
    } else {
    wardNotify("WiGLE", err[0] ? err : "Upload failed.");
    }
}

static void wardPrintCsvGpsPrefix(File& logf, uint32_t now) {
    logf.print((unsigned long)now);
    logf.print(',');
    logf.print(utcStr);
    logf.print(',');
    logf.print(dateStr);
    logf.print(',');
    if (!isnan(navLat) && !isnan(navLon)) {
      logf.printf("%.7f,%.7f,", navLat, navLon);
    } else {
      logf.print(",,");
    }
    if (!isnan(navAltM)) {
      logf.printf("%.1f,", (double)navAltM);
    } else {
      logf.print(',');
    }
    logf.print((int)fixQuality);
    logf.print(',');
    logf.print((unsigned)satsUsedGga);
    logf.print(',');
    if (hdopLive >= 0.f) {
      logf.printf("%.2f,", (double)hdopLive);
    } else {
      logf.print(',');
    }
}

static void wardDoWifiScanLog(File& logf, uint32_t now, uint32_t* linesWr, uint32_t* scanCt) {
  WiFi.scanDelete();
  // Use an asynchronous scan so Exit can abort the driver instead of waiting
  // for a multi-second blocking scan. Forced task deletion during that wait
  // was the principal way Wardriver could strand the recursive SD mutex.
  int n = WiFi.scanNetworks(true, true, false, 150u);
  if (n == WIFI_SCAN_RUNNING) {
    const uint32_t deadline = millis() + 3500u;
    do {
      if (wardScanStopRequested()) {
        (void)esp_wifi_scan_stop();
        WiFi.scanDelete();
        return;
      }
      vTaskDelay(pdMS_TO_TICKS(15));
      n = WiFi.scanComplete();
    } while (n == WIFI_SCAN_RUNNING && (int32_t)(deadline - millis()) > 0);
    if (n == WIFI_SCAN_RUNNING) {
      (void)esp_wifi_scan_stop();
      WiFi.scanDelete();
      wardLogPush("WiFi: scan timeout");
      return;
    }
  }
  (*scanCt)++;
  if (n <= 0) {
    wardLogPush("WiFi: 0 AP");
    WiFi.scanDelete();
    return;
  }
  int cap = n;
  if (cap > (int)s_cfgMaxAps) {
    cap = (int)s_cfgMaxAps;
  }
  {
    WardSdWindow io;
    if (!io.locked()) {
      wardLogPush("SD busy: WiFi batch skipped");
      WiFi.scanDelete();
      return;
    }
    s_wardScanIoActive = true;
    for (int i = 0; i < cap; ++i) {
      const String ss = WiFi.SSID(i);
      const char* ssidc = ss.c_str();
      const uint8_t* bssid = WiFi.BSSID(i);
      char mac[20];
      if (bssid) {
        snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", bssid[0], bssid[1], bssid[2],
                 bssid[3], bssid[4], bssid[5]);
      } else {
        mac[0] = '\0';
      }
      wardLogPushWifiAp(ssidc, WiFi.channel(i), WiFi.RSSI(i), mac);
      wardPrintCsvGpsPrefix(logf, now);
      logf.print("WIFI,");
      wardAppendCsvString(logf, ssidc);
      logf.print(',');
      logf.print(mac);
      logf.print(',');
      logf.print(WiFi.channel(i));
      logf.print(',');
      logf.print(WiFi.RSSI(i));
      logf.print(',');
      logf.println(wardAuthLabel(WiFi.encryptionType(i)));
      (*linesWr)++;
    }
    logf.flush();
    s_wardScanIoActive = false;
  }
  WiFi.scanDelete();
}

static bool s_wardBleScanReady = false;

static void wardEnsureBleScan() {
  if (s_wardBleScanReady) {
    return;
  }
  if (!ensureBleStackReady()) {
    wardLogPush("BLE: init failed");
    return;
  }
  BLEScan* s = BLEDevice::getScan();
  if (!s) {
    return;
  }
  s->setActiveScan(true);
  s->setInterval(134);
  s->setWindow(99);
  s_wardBleScanReady = true;
}

static void wardDoBleScanLog(File& logf, uint32_t now, uint32_t* linesWr, uint32_t* scanCt) {
  wardEnsureBleScan();
  BLEScan* scan = BLEDevice::getScan();
  if (!scan) {
    (*scanCt)++;
    wardLogPush("BLE: no scan");
    return;
  }
  BLEScanResults results = scan->start(2, false);
  (*scanCt)++;
  if (wardScanStopRequested()) {
    scan->clearResults();
    return;
  }
  const int n = results.getCount();
  if (n <= 0) {
    wardLogPush("BLE: 0 dev");
    return;
  }
  int cap = n;
  if (cap > (int)s_cfgMaxAps) {
    cap = (int)s_cfgMaxAps;
  }
  {
    WardSdWindow io;
    if (!io.locked()) {
      wardLogPush("SD busy: BLE batch skipped");
      scan->clearResults();
      return;
    }
    s_wardScanIoActive = true;
    for (int i = 0; i < cap; ++i) {
      BLEAdvertisedDevice d = results.getDevice(i);
      char mac[24];
      snprintf(mac, sizeof(mac), "%s", d.getAddress().toString().c_str());
      const std::string bleName = d.getName();
      const char* namec = bleName.empty() ? "" : bleName.c_str();
      wardLogPushBleDev(namec, d.getRSSI(), mac);
      wardPrintCsvGpsPrefix(logf, now);
      logf.print("BLE,");
      wardAppendCsvString(logf, namec);
      logf.print(',');
      logf.print(mac);
      logf.print(',');
      logf.print(0);
      logf.print(',');
      logf.print(d.getRSSI());
      logf.print(',');
      logf.println("");
      (*linesWr)++;
    }
    logf.flush();
    s_wardScanIoActive = false;
  }
  scan->clearResults();
}

static void wardRunScansForMode(File& logf, uint32_t now, uint32_t* linesWr, uint32_t* scanCt) {
  const WardRadioMode mode = (WardRadioMode)s_cfgRadioMode;
  if (mode == WardRadioMode::WiFi || mode == WardRadioMode::Both) {
    wardDoWifiScanLog(logf, now, linesWr, scanCt);
  }
  if (mode == WardRadioMode::Ble || mode == WardRadioMode::Both) {
    wardDoBleScanLog(logf, now, linesWr, scanCt);
  }
}

static void wardFgScanTask(void* param) {
  File* logf = (File*)param;
  uint32_t lines = 0;
  uint32_t scans = 0;
  uint32_t lastScan = millis();
  s_fgLines = 0;
  s_fgScans = 0;

  while (!s_fgScanStop) {
    const uint32_t now = millis();
    const bool gpsHasFix = (fixQuality > 0 || rmcNavValid) &&
                           !isnan(navLat) && !isnan(navLon);
    const bool gpsAcquireWindowDone =
        gpsHasFix || (int32_t)(now - s_fgGpsAcquireUntilMs) >= 0;
    if (!s_fgScanPaused && gpsAcquireWindowDone && logf &&
        (uint32_t)(now - lastScan) >= s_cfgScanMs) {
      lastScan = now;
      uint32_t addL = 0;
      uint32_t oneScan = 0;
      wardRunScansForMode(*logf, now, &addL, &oneScan);
      lines += addL;
      scans += oneScan;
      s_fgLines = lines;
      s_fgScans = scans;
    }
    vTaskDelay(pdMS_TO_TICKS(15));
  }

  Serial.printf("[ward] scan worker exit, stack low-water=%u\n",
                (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  // The owner deletes the suspended task. Self-deleting after clearing the
  // handle allowed a rapid re-entry to reuse StaticTask_t before FreeRTOS had
  // finished retiring the previous task.
  s_fgScanExited = true;
  vTaskSuspend(nullptr);
}

static bool wardStartForegroundScanTask(File& logf) {
  if (s_fgScanTask) {
    if (!s_fgScanExited) return true;
    vTaskDelete(s_fgScanTask);
    s_fgScanTask = nullptr;
  }
  s_fgScanStop = false;
  s_fgScanExited = false;
  s_fgScanPaused = false;
  s_wardScanIoActive = false;
  s_fgLines = 0;
  s_fgScans = 0;
  // Up to 20 seconds for a cold receiver, but begin scans immediately once a
  // real GGA/RMC fix exists. UI and NMEA parsing remain fully responsive.
  s_fgGpsAcquireUntilMs = millis() + 20000u;

  // Release scan-result allocations before requesting a contiguous task stack.
  // The former fixed 10 KiB allocation frequently failed after navigating
  // through several radio screens despite enough aggregate free heap.
  WiFi.scanDelete();
  if (s_wardBleScanReady) {
    BLEScan* scan = BLEDevice::getScan();
    if (scan) scan->clearResults();
  }

  Serial.printf("[ward] start static worker stack=%u heap=%u largest=%u\n",
                (unsigned)kWardFgStackBytes, (unsigned)ESP.getFreeHeap(),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  s_fgScanTask = xTaskCreateStaticPinnedToCore(
      wardFgScanTask, "wardfg", kWardFgStackBytes, &logf, 1,
      s_fgScanStack, &s_fgScanTaskStorage, 0);
  if (s_fgScanTask) return true;

  Serial.println(F("[ward] static scan worker creation failed"));
  return false;
}

static void wardAbortRadioScans() {
  (void)esp_wifi_scan_stop();
  if (s_wardBleScanReady) {
    BLEScan* scan = BLEDevice::getScan();
    if (scan) scan->stop();
  }
}

static void wardStopForegroundScanTask() {
  if (!s_fgScanTask) {
    return;
  }
  s_fgScanStop = true;
  s_fgScanPaused = true;
  wardAbortRadioScans();
  for (int i = 0; i < 800 && !s_fgScanExited; i++) {
    delay(10);
  }
  if (s_fgScanTask) {
    if (!s_fgScanExited) {
      // Never delete a worker while its WardSdWindow owns the recursive SD
      // mutex. Wait for the bounded file batch to finish, then deletion is
      // safe even if a third-party radio scan failed to return cooperatively.
      while (s_wardScanIoActive) delay(10);
    }
    if (!s_fgScanExited) {
      Serial.println(F("[ward] forced cleanup outside SD transaction"));
    }
    vTaskDelete(s_fgScanTask);
    s_fgScanTask = nullptr;
    WiFi.scanDelete();
  }
  s_wardScanIoActive = false;
  s_fgScanStop = false;
  s_fgScanExited = false;
  s_fgScanPaused = false;
}

static void wardBgTask(void* /*param*/) {
  s_wardScanIoActive = false;
  lineLen = 0;
  rowCount = 0;
  lastGsvMs = 0;
  lastNavMs = 0;
  strncpy(utcStr, "--:--:--", sizeof(utcStr));
  strncpy(dateStr, "--/--/--", sizeof(dateStr));
  hdopLive = pdopLive = -1.f;
  fixQuality = 0;
  gsaFixMode = 1;
  satsUsedGga = 0;
  navLat = navLon = NAN;
  navAltM = NAN;
  rmcNavValid = false;

  char path[48];
  snprintf(path, sizeof(path), "/wd_%lu.csv", (unsigned long)millis());
  strncpy(s_bgPath, path, sizeof(s_bgPath));

  File logf;
  {
    WardSdWindow io;
    // The window already owns both GPS and SD recursive locks.  Re-entering
    // wardClaimSdBus() here used to create a redundant nested transition and a
    // second filesystem health probe while the background task was starting.
    if (io.locked() && sdValidateOrSoftRemount()) {
      logf = SD.open(path, FILE_WRITE);
      if (logf) {
        logf.println(
            "epoch_ms,utc,date,lat,lon,alt_m,fix,sats,hdop,radio,ssid,bssid,ch,rssi_dbm,auth");
        logf.flush();
      }
    }
  }
  if (!logf) {
    s_bgPath[0] = '\0';
    s_bgExited = true;
    vTaskSuspend(nullptr);
    return;
  }
  if (!gpsBeginUart()) {
    {
      WardSdWindow io;
      if (io.locked()) logf.close();
    }
    s_bgPath[0] = '\0';
    s_bgExited = true;
    vTaskSuspend(nullptr);
    return;
  }
  // Allocate the UART before bringing the Wi-Fi driver back. Auto Scan may
  // have left NimBLE resident, so doing Wi-Fi first creates the worst heap
  // fragmentation exactly when uart_driver_install() needs contiguous RAM.
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(80);
  const uint32_t gpsAcquireUntilMs = millis() + 20000u;

  uint32_t lines = 0;
  uint32_t scans = 0;
  uint32_t lastScan = 0;
  s_bgLines = 0;
  s_bgScans = 0;

  while (!s_bgStop) {
    feedSerial();
    const uint32_t now = millis();
    const bool gpsHasFix = (fixQuality > 0 || rmcNavValid) &&
                           !isnan(navLat) && !isnan(navLon);
    const bool gpsReadyForRadioScan =
        gpsHasFix || (int32_t)(now - gpsAcquireUntilMs) >= 0;
    if (s_bgLog && gpsReadyForRadioScan &&
        (uint32_t)(now - lastScan) >= s_cfgScanMs) {
      lastScan = now;
      uint32_t addL = 0;
      uint32_t oneScan = 0;
      wardRunScansForMode(logf, now, &addL, &oneScan);
      lines += addL;
      scans += oneScan;
      s_bgLines = lines;
      s_bgScans = scans;
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  gpsEndUart();
  {
    WardSdWindow io;
    if (io.locked()) {
      logf.flush();
      logf.close();
    }
  }
  quiesceWifiSubsystem(true);
  releaseSharedSpiWithoutSdMount();
  s_bgPath[0] = '\0';
  // The owner deletes this suspended static task. Clearing the handle and
  // self-deleting here allowed immediate foreground re-entry to reuse the same
  // StaticTask_t/stack before FreeRTOS had finished retiring the task.
  s_bgExited = true;
  vTaskSuspend(nullptr);
}

bool statusBarGpsIconActive() {
  return (s_bgTask != nullptr) || s_wardFgSessionForStatusBar;
}

void stopBackgroundIfRunning() {
  if (!s_bgTask) {
    return;
  }
  s_bgStop = true;
  wardAbortRadioScans();
  // Both scan implementations are now abortable; retain a generous fallback
  // without ever deleting the task while it owns the SD mutex.
  for (int i = 0; i < 800; i++) {
    delay(10);
    if (s_bgExited) {
      break;
    }
  }
  if (s_bgTask) {
    while (!s_bgExited && s_wardScanIoActive) delay(10);
    TaskHandle_t stuck = s_bgTask;
    s_bgTask = nullptr;
    vTaskDelete(stuck);
    if (!s_bgExited) {
      WiFi.scanDelete();
      gpsForceReleaseAfterTaskDelete();
      Serial.println(F("[ward] forced cleanup of stalled background worker"));
    }
    s_bgPath[0] = '\0';
  }
  s_wardScanIoActive = false;
  s_bgStop = false;
  s_bgExited = false;
  drawStatusBar(readBatteryVoltage(), true);
}

static void wardStartBackground() {
  if (s_bgTask) {
    wardNotify("Wardriver", "Background run already active.");
    return;
  }
  if (!wardSdAvailable()) {
    wardNotify("Wardriver", "SD required for background log.");
    return;
  }
  s_bgStop = false;
  s_bgExited = false;
  s_bgLog = true;
  s_bgLines = 0;
  s_bgScans = 0;
  s_bgPath[0] = '\0';
  WiFi.scanDelete();
  if (s_fgScanTask) {
    wardNotify("Wardriver", "Foreground worker is still active. Try again.");
    return;
  }
  // Foreground and background Wardriver are mutually exclusive. Reuse the
  // existing 14 KiB static worker storage instead of allocating an 8 KiB task
  // stack from an already fragmented heap. The dynamic allocation was leaving
  // less than 2 KiB before UART2 installation and caused a fatal abort.
  delay(5);
  s_bgTask = xTaskCreateStaticPinnedToCore(
      wardBgTask, "wardbg", kWardFgStackBytes, nullptr, 1,
      s_fgScanStack, &s_fgScanTaskStorage, 0);
  if (!s_bgTask) {
    s_bgExited = false;
    wardNotify("Wardriver", "Could not start background worker.");
    return;
  }
  wardNotify("Wardriver", "Running in background. Open Wardriver to stop.");
}

static int wardPollToolbarHit() {
  int x = 0, y = 0;
  if (!readTouchXYDismiss(x, y)) {
    return -1;
  }
  const uint32_t t = millis();
  if ((uint32_t)(t - s_lastTbMs) < 120u) {
    return -1;
  }
  if (!toolbarIconHitY(y, kWardIconRowY)) {
    return -1;
  }
  int16_t ix[4];
  wardToolbarIconXs(WardPage::Main, ix);
  for (int i = 0; i < 4; i++) {
    if (toolbarIconHitX(x, ix[i])) {
      s_lastTbMs = t;
      s_lastWardInputMs = t;
      return i;
    }
  }
  return -1;
}

static int wardPollSettingsCombinedHit() {
  int x = 0, y = 0;
  if (!readTouchXYDismiss(x, y)) {
    return -1;
  }
  const uint32_t t = millis();
  if ((uint32_t)(t - s_lastWardInputMs) < 120u) {
    return -1;
  }
  s_lastWardInputMs = t;

  if (toolbarIconHitY(y, kWardIconRowY)) {
    int16_t ix[4];
    wardToolbarIconXs(WardPage::Settings, ix);
    if (toolbarIconHitX(x, ix[0])) {
      s_lastTbMs = t;
      return 0;
    }
    if (toolbarIconHitX(x, ix[3])) {
      s_lastTbMs = t;
      return 3;
    }
    return -1;
  }

  wardLayoutSettingsButtons();
  const int btnCount = featureHasTouchNavBar() ? kWardSetBtnCount : kWardSetBtnTotal;
  const int h = FeatureUI::hit(s_wardSetBtns, btnCount, x, y);
  if (h < 0) {
    return -1;
  }
  return 10 + h;
}

static bool wardSessionShouldExit() {
  if (feature_exit_requested) {
    return true;
  }
  if (featureHasTouchNavBar()) {
    /* Center nav is Save or Exit by page — use wardPollNavButtons, not raw SELECT. */
    // Use the guarded combined reader.  The SELECT edge that opened Wardriver
    // is consumed until release; reading the PCF level directly here made a
    // physical entry immediately exit/fail while touch entry worked.
    return isButtonPressed(BTN_SELECT);
  }
  return isButtonPressed(BTN_SELECT) || touchRequestsExit();
}

void session() {
  feature_exit_requested = false;

  const bool bgWas = (s_bgTask != nullptr);

  // A physical SELECT press is also the action that opens Wardriver. Consume
  // that press before the session checks for Exit, and stop only unrelated
  // background scanners. This makes touch and physical entry follow one path.
  drainButtons();
  if (!bgWas) {
    pauseBackgroundRadioTasks();
    wardStopForegroundScanTask();
  }

  if (!bgWas && !wardClaimSdBus()) {
    tft.fillScreen(FEATURE_BG);
    drawStatusBar(readBatteryVoltage(), true, true);
    wardLogClear();
    wardLogPush("Wardrive");
    wardLogPush("SD required");
    if (wardWaitStartupFailureDismiss("Wardriver", "SD card required. Insert card and try again.")) {
      s_wardRetrySession = true;
    }
    quiesceWifiSubsystem(true);
    (void)sdValidateOrSoftRemount();
    return;
  }

  // Clear menu leftovers immediately on entry, before UART/SD setup can delay first paint.
  tft.fillScreen(FEATURE_BG);
  drawStatusBar(readBatteryVoltage(), true, true);
  wardLogClear();
  wardLogPush("Wardrive");
  wardLogPush("WiFi + BLE logging");

  WardPage page = WardPage::Main;
  bool fgLog = true;
  uint32_t linesWritten = 0;
  uint32_t scanCount = 0;
  uint32_t lastScanMs = 0;
  uint32_t lastUiMs = 0;
  char path[48] = "";

  File logf;
  bool fgFile = false;

  if (!bgWas) {
    lineLen = 0;
    strncpy(utcStr, "--:--:--", sizeof(utcStr));
    strncpy(dateStr, "--/--/--", sizeof(dateStr));
    hdopLive = pdopLive = -1.f;
    fixQuality = 0;
    gsaFixMode = 1;
    satsUsedGga = 0;
    navLat = navLon = NAN;
    navAltM = NAN;
    rmcNavValid = false;
    rowCount = 0;
    lastGsvMs = 0;
    lastNavMs = 0;

    snprintf(path, sizeof(path), "/wd_%lu.csv", (unsigned long)millis());
    {
      WardSdWindow io;
      // WardSdWindow is the complete GPS -> SD ownership transition; do not
      // nest another WardSdWindow through wardClaimSdBus().
      if (io.locked() && sdValidateOrSoftRemount()) {
        logf = SD.open(path, FILE_WRITE);
        if (logf) {
          logf.println(
              "epoch_ms,utc,date,lat,lon,alt_m,fix,sats,hdop,radio,ssid,bssid,ch,rssi_dbm,auth");
          logf.flush();
        }
      }
    }
    if (!logf) {
      if (wardWaitStartupFailureDismiss("Wardriver", "Could not create log file on SD.")) {
        s_wardRetrySession = true;
      }
      quiesceWifiSubsystem(true);
      if (!sdValidateOrSoftRemount()) restoreSdAfterSharedSpi();
      return;
    }
    fgFile = true;
    if (!gpsBeginUart()) {
      wardNotify("Wardriver", "GPS UART unavailable (low memory). Close other radio tools and retry.");
      {
        WardSdWindow io;
        if (io.locked()) logf.close();
      }
      quiesceWifiSubsystem(true);
      releaseSharedSpiWithoutSdMount();
      return;
    }
    // UART first, Wi-Fi second: this avoids the fatal UART allocation window
    // when Auto Scan has already initialised the resident NimBLE stack.
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    delay(80);
    wardLogPush("GPS acquisition window");
    if (!wardStartForegroundScanTask(logf)) {
      if (wardWaitStartupFailureDismiss("Wardriver", "Could not start scan worker.")) {
        s_wardRetrySession = true;
      }
      gpsEndUart();
      {
        WardSdWindow io;
        if (io.locked()) logf.close();
      }
      quiesceWifiSubsystem(true);
      {
        WardSdWindow io;
        if (io.locked() && !sdValidateOrSoftRemount()) {
          restoreSdAfterSharedSpi();
        }
      }
      return;
    }
    wardLogPushf("CSV %s", path);
  }

  s_editScanMs = s_cfgScanMs;
  s_editMaxAps = s_cfgMaxAps;
  s_editRadioMode = (WardRadioMode)s_cfgRadioMode;

  wardUiInvalidateAll();
  const bool initBgOn = (s_bgTask != nullptr);
  wardSetNavLabels(page, initBgOn, fgLog);
  uint32_t lastBarMs = millis();
  lastUiMs = lastBarMs - (uint32_t)WARDRIVE_UI_INTERVAL_MS;

  s_wardFgSessionForStatusBar = true;
  drawStatusBar(readBatteryVoltage(), true, true);

  while (true) {
    gWardSuppressBottomTouchExit = (page != WardPage::Main);
    wardPumpNavChrome();
    if (wardSessionShouldExit()) {
      break;
    }
    if (!bgWas) {
      feedSerial();
      const bool nf = (fixQuality > 0) && !isnan(navLat) && !isnan(navLon);
      if (s_wardGpsFixLog < 0) {
        s_wardGpsFixLog = (int8_t)(nf ? 1 : 0);
      } else {
        const int8_t pf = s_wardGpsFixLog;
        const int8_t nowSt = (int8_t)(nf ? 1 : 0);
        if (nowSt != pf) {
          s_wardGpsFixLog = nowSt;
          wardLogPush(nf ? "GPS: fix" : "GPS: lost");
        }
      }
    }

    const uint32_t now = millis();

    if (isNotificationVisible()) {
      int nx = 0, ny = 0;
      if (readTouchXYDismiss(nx, ny)) {
        s_lastWardInputMs = millis();
        const NotificationAction na = notificationHandleTouch(nx, ny);
        if (na != NotificationAction::None) {
          wardUiInvalidateAll();
          if (page == WardPage::WigleCfg) {
            s_wigleCfgDirty = true;
          }
          lastUiMs = now - (uint32_t)WARDRIVE_UI_INTERVAL_MS;
        }
        delay(4);
        continue;
      }
    }

    int hit = -1;
    const WardNavEvt navEvt = wardPollNavButtons(page);
    if (navEvt != WardNavEvt::None) {
      lastUiMs = now - (uint32_t)WARDRIVE_UI_INTERVAL_MS;
      s_lastWardInputMs = millis();
      if (page == WardPage::Main) {
        if (navEvt == WardNavEvt::Setup) {
          hit = 0;
        } else if (navEvt == WardNavEvt::LogToggle) {
          hit = 1;
        } else if (navEvt == WardNavEvt::Rss) {
          hit = 2;
        } else if (navEvt == WardNavEvt::Exit) {
          hit = 3;
        }
      } else if (navEvt == WardNavEvt::Back) {
        hit = 0;
      } else if (navEvt == WardNavEvt::Save) {
        hit = 3;
      } else if (page == WardPage::Settings && navEvt == WardNavEvt::Upload) {
        hit = 17;
      } else if (page == WardPage::Settings && navEvt == WardNavEvt::WigleCfg) {
        hit = 18;
      }
    }

    if (hit < 0) {
      if (page == WardPage::Settings) {
        hit = wardPollSettingsCombinedHit();
      } else if (page == WardPage::WigleCfg) {
        hit = wardPollWigleCfgCombinedHit();
      } else {
        hit = wardPollToolbarHit();
      }
    }
    if (hit >= 0) {
      lastUiMs = now - (uint32_t)WARDRIVE_UI_INTERVAL_MS;
      const bool bgOn = (s_bgTask != nullptr);
      const bool logOn = bgOn ? (bool)s_bgLog : fgLog;
      if (page == WardPage::WigleCfg) {
        if (hit >= 10) {
          const int bh = hit - 10;
          if (bh == 0) {
            wardWigleRunFieldEditor("API name", s_wigUser, sizeof(s_wigUser), 63, true);
          } else if (bh == 1) {
            wardWigleRunFieldEditor("API token", s_wigTok, sizeof(s_wigTok), 127, true);
          } else if (bh == 2) {
            if (s_wigUseSavedWifi) {
              wardNotify("WiGLE", "Turn Auto Wi-Fi off (tap bottom row) to edit SSID.");
            } else {
              wardWigleRunFieldEditor("Wi-Fi SSID", s_wigSsid, sizeof(s_wigSsid), 31, false);
            }
          } else if (bh == 3) {
            if (s_wigUseSavedWifi) {
              wardNotify("WiGLE", "Turn Auto Wi-Fi off to edit password.");
            } else {
              wardWigleRunFieldEditor("Wi-Fi password", s_wigPass, sizeof(s_wigPass), 63, false);
            }
          } else if (bh == 4) {
            s_wigUseSavedWifi = !s_wigUseSavedWifi;
            if (s_wigUseSavedWifi) {
              s_wigSsid[0] = '\0';
              s_wigPass[0] = '\0';
            }
            wardLogPush(s_wigUseSavedWifi ? "WiGLE: auto Wi-Fi ON" : "WiGLE: auto Wi-Fi OFF");
            s_wigleCfgDirty = true;
          }
        } else if (hit == 0) {
          wardLogPush("WiGLE cfg: back");
          page = WardPage::Settings;
          wardSetNavLabels(page, bgOn, logOn);
          wardUiInvalidateAll();
        } else if (hit == 3) {
          wardWigleSaveCfgToSd();
          wardLogPush("WiGLE cfg: saved");
          page = WardPage::Settings;
          wardSetNavLabels(page, bgOn, logOn);
          wardUiInvalidateAll();
        }
      } else if (page == WardPage::Settings) {
        if (hit >= 10) {
          const int bodyHit = hit - 10;
          if (bodyHit == 0) {
            s_editRadioMode = WardRadioMode::WiFi;
            wardLogPush("Pick: WiFi");
          } else if (bodyHit == 1) {
            s_editRadioMode = WardRadioMode::Ble;
            wardLogPush("Pick: BLE");
          } else if (bodyHit == 2) {
            s_editRadioMode = WardRadioMode::Both;
            wardLogPush("Pick: WiFi+BLE");
          } else if (bodyHit == 3) {
          if (s_editScanMs > 2500u) {
            s_editScanMs -= 500u;
              wardLogPushf("Scan %lums", (unsigned long)s_editScanMs);
          }
          } else if (bodyHit == 4) {
          if (s_editScanMs < 20000u) {
            s_editScanMs += 500u;
              wardLogPushf("Scan %lums", (unsigned long)s_editScanMs);
            }
          } else if (bodyHit == 5) {
            if (s_editMaxAps > 8) {
              s_editMaxAps -= 4;
              wardLogPushf("Cap %d", s_editMaxAps);
            }
          } else if (bodyHit == 6) {
            if (s_editMaxAps < 64) {
              s_editMaxAps += 4;
              wardLogPushf("Cap %d", s_editMaxAps);
            }
          } else if (bodyHit == 7) {
            if (s_bgTask) {
              wardNotify("WiGLE", "Stop background wardriver first.");
            } else if (!path[0]) {
              wardNotify("WiGLE", "No CSV (foreground log only).");
            } else {
              wardLogPush("WiGLE: upload tap");
              wardPerformWigleUpload(path, fgFile ? &logf : nullptr);
              wardUiInvalidateAll();
            }
          } else if (bodyHit == 8) {
            if (!wardSdAvailable()) {
              wardNotify("WiGLE", "SD required for WiGLE config.");
            } else {
              wardWigleLoadEditBuffers();
              page = WardPage::WigleCfg;
              wardSetNavLabels(page, bgOn, logOn);
              s_wigleCfgDirty = true;
              wardUiInvalidateAll();
              wardLogPush("WiGLE editor");
            }
          }
        } else if (hit == 17) {
          if (s_bgTask) {
            wardNotify("WiGLE", "Stop background wardriver first.");
          } else if (!path[0]) {
            wardNotify("WiGLE", "No CSV (foreground log only).");
          } else {
            wardLogPush("WiGLE: upload tap");
            wardPerformWigleUpload(path, fgFile ? &logf : nullptr);
            wardUiInvalidateAll();
          }
        } else if (hit == 18) {
          if (!wardSdAvailable()) {
            wardNotify("WiGLE", "SD required for WiGLE config.");
          } else {
            wardWigleLoadEditBuffers();
            page = WardPage::WigleCfg;
            wardSetNavLabels(page, bgOn, logOn);
            s_wigleCfgDirty = true;
            wardUiInvalidateAll();
            wardLogPush("WiGLE editor");
          }
        } else if (hit == 0) {
          wardLogPush("Setup: back");
          page = WardPage::Main;
          wardSetNavLabels(page, bgOn, logOn);
          wardUiInvalidateAll();
        } else if (hit == 3) {
          wardLogPush("Setup: saved");
          s_cfgScanMs = s_editScanMs;
          s_cfgMaxAps = s_editMaxAps;
          s_cfgRadioMode = (uint8_t)s_editRadioMode;
          wardLogPushf("Cfg %lums %s cap%d", (unsigned long)s_cfgScanMs,
                        wardRadioModeShort((WardRadioMode)s_cfgRadioMode), (int)s_cfgMaxAps);
          page = WardPage::Main;
          wardSetNavLabels(page, bgOn, logOn);
          wardUiInvalidateAll();
          drainButtons();
        }
      } else {
        if (hit == 0) {
          wardLogPush("Open setup");
          s_editScanMs = s_cfgScanMs;
          s_editMaxAps = s_cfgMaxAps;
          s_editRadioMode = (WardRadioMode)s_cfgRadioMode;
          page = WardPage::Settings;
          wardSetNavLabels(page, bgOn, logOn);
          wardUiInvalidateAll();
        } else if (hit == 1) {
          if (s_bgTask) {
            s_bgLog = !s_bgLog;
            wardLogPush(s_bgLog ? "BG log ON" : "BG log OFF");
          } else {
            fgLog = !fgLog;
            s_fgScanPaused = !fgLog;
            wardLogPush(fgLog ? "Log ON" : "Log OFF");
          }
          wardSetNavLabels(page, bgOn, s_bgTask ? (bool)s_bgLog : fgLog);
        } else if (hit == 2) {
          if (s_bgTask) {
            wardLogPush("Stop background");
            stopBackgroundIfRunning();
            wardSetNavLabels(page, false, fgLog);
          } else {
            if (!fgLog) {
              wardNotify("Wardriver", "Turn logging on (play), then tap RSS for Auto.");
            } else {
              wardLogPush("Handoff to BG");
              wardStopForegroundScanTask();
              gpsEndUart();
              {
                WardSdWindow io;
                if (io.locked()) {
                  logf.flush();
                  logf.close();
                }
              }
              fgFile = false;
              WiFi.scanDelete();
              wardStartBackground();
              s_wardFgSessionForStatusBar = false;
              drawStatusBar(readBatteryVoltage(), true);
              drainButtons();
              gWardSuppressBottomTouchExit = false;
              return;
            }
          }
        } else if (hit == 3) {
          wardLogPush("Exit");
          feature_exit_requested = true;
        }
      }
    }

    if ((uint32_t)(now - lastUiMs) >= (uint32_t)WARDRIVE_UI_INTERVAL_MS) {
      lastUiMs = now;
      if (lastBarMs == 0 || (uint32_t)(now - lastBarMs) >= 1000u) {
        lastBarMs = now;
        drawStatusBar(readBatteryVoltage(), false, true);
      }
      const bool bgOn = (s_bgTask != nullptr);
      const bool logOn = bgOn ? (bool)s_bgLog : fgLog;
      bool wardRepaintedBody = false;
      if (wardTbDirty(page, bgOn, logOn)) {
        wardDrawIconToolbar(page, bgOn, logOn);
        wardSetNavLabels(page, bgOn, logOn);
        wardTbSave(page, bgOn, logOn);
      }
      if (page == WardPage::WigleCfg) {
        if (s_wigleCfgDirty) {
          wardDrawWigleCfgPage();
          s_wigleCfgDirty = false;
          wardRepaintedBody = true;
        }
      } else if (page == WardPage::Settings) {
        if (wardSetDirty()) {
          wardDrawSettingsPage();
          wardSetSave();
          wardRepaintedBody = true;
        }
      } else {
        const bool bg = bgOn;
        const uint32_t dispL = bg ? s_bgLines : s_fgLines;
        const uint32_t dispS = bg ? s_bgScans : s_fgScans;
        const char* dispP = bg ? s_bgPath : path;
        if (wardMainDirty(dispL, dispS, dispP, bg ? s_bgLog : fgLog, bg)) {
          wardDrawBody(dispL, dispS, dispP, bg ? s_bgLog : fgLog, bg);
          wardMainSave(dispL, dispS, dispP, bg ? s_bgLog : fgLog, bg);
          wardRepaintedBody = true;
        }
      }
      if (wardRepaintedBody && isNotificationVisible()) {
        notificationRedrawIfVisible();
      }
    }

    if (!bgWas) {
      s_fgScanPaused = !fgLog || page != WardPage::Main || (uint32_t)(now - s_lastWardInputMs) < 650u;
      linesWritten = s_fgLines;
      scanCount = s_fgScans;
      lastScanMs = now;
    }

    static uint32_t s_lastWardLedMs = 0;
    if ((uint32_t)(now - s_lastWardLedMs) >= 250u) {
      const uint32_t dispScans = bgWas ? (uint32_t)s_bgScans : (uint32_t)s_fgScans;
      neopixelShowProgressColor(
          (uint8_t)constrain((int)(dispScans * 100u / 40u), 0, 100),
          160, 0, 255);
      s_lastWardLedMs = now;
    }

    delay(4);
  }
  gWardSuppressBottomTouchExit = false;
  s_wardFgSessionForStatusBar = false;

  if (!bgWas && fgFile) {
    wardStopForegroundScanTask();
    gpsEndUart();
    {
      WardSdWindow io;
      if (io.locked()) {
        logf.flush();
        logf.close();
      }
    }
    quiesceWifiSubsystem(true);
    releaseSharedSpiWithoutSdMount();
    Serial.printf("[ward] cleanup heap=%u largest=%u\n",
                  (unsigned)ESP.getFreeHeap(),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  }

  feature_exit_requested = false;
  drainButtons();
  drawStatusBar(readBatteryVoltage(), true);
}

void clearSessionRetry() { s_wardRetrySession = false; }

bool consumeSessionRetry() {
  if (!s_wardRetrySession) {
    return false;
  }
  s_wardRetrySession = false;
  return true;
}

}

// ─────────────────────────────────────────────────────────────────────────────
// GpsTrackLogger: GPX 1.1 Route Recorder, Distance/Speed/Altitude & RTC Sync
// ─────────────────────────────────────────────────────────────────────────────
namespace GpsTrackLogger {

static void pumpGpsSerialNonBlocking() {
  while (gpsSerial.available() > 0) {
    const char c = (char)gpsSerial.read();
    if (c == '\n') {
      lineBuf[lineLen] = '\0';
      if (lineLen > 6) dispatchNmeaLine(lineBuf);
      lineLen = 0;
    } else if (c != '\r' && lineLen + 1 < kLineCap) {
      lineBuf[lineLen++] = c;
    }
  }
}

void session() {
  GpsWardriver::stopBackgroundIfRunning();
  setTouchButtonInputEnabled(true);
  const uint32_t drainStart = millis();
  while ((isPhysicalButtonPressed(BTN_SELECT) || isTouchDownDismiss()) &&
         (uint32_t)(millis() - drainStart) < 1000u) {
    delay(10);
  }
  resetTouchNavHeldState();
  (void)isButtonPressedEdge(BTN_SELECT);
  const uint32_t enterMs = millis();

  const bool uartOk = gpsBeginUart();
  bool recording = false;
  String gpxPath = "";
  size_t gpxExpectedBytes = 0;
  uint32_t trkPoints = 0;
  double totalDistM = 0.0;
  double prevLat = NAN, prevLon = NAN;
  float maxSpeedKmh = 0.0f;
  int16_t altHist[56] = {0};
  int altCount = 0;
  uint32_t lastLogMs = 0;
  uint32_t lastUiMs = 0;
  static constexpr const char* kGpxReservePath = "/gps_tracks/.gpx_rsv";

  auto verifyOnDiskSize = [](const char* path, size_t expected) -> bool {
    File vf = SD.open(path, FILE_READ);
    if (!vf) return false;
    const size_t sz = (size_t)vf.size();
    vf.close();
    return sz == expected;
  };

  auto repairAndCloseGpxOnError = [&]() -> bool {
    recording = false;
    if (gpxPath.isEmpty()) return false;
    char ftr[40];
    const size_t ftrLen = GpsGeoCodec::formatGpxFooter(ftr, sizeof(ftr));
    if (ftrLen == 0) return false;
    size_t finalSz = 0;
    const bool ok = SdAtomic::closeGpxInPlace<fs::SDFS, File>(
        SD, gpxPath.c_str(), kGpxReservePath, gpxExpectedBytes, ftr, &finalSz);
    if (ok) gpxExpectedBytes = finalSz;
    return ok;
  };

  auto startGpxFile = [&]() -> bool {
    SdFileIoGuard io(1200);
    if (!io.locked()) return false;
    restoreSdAfterSharedSpi();
    if (!isSDCardAvailable()) return false;
    if (!SD.exists("/gps_tracks") && !SD.mkdir("/gps_tracks")) return false;

    // Pre-allocate a 512B cluster reserve so closing XML tags can always be written
    // cleanly even if the SD card hits 100% full mid-recording!
    uint8_t rsv[512];
    memset(rsv, 'R', sizeof(rsv));
    if (!SdAtomic::writeBufferAtomic<fs::SDFS, File>(
            SD, kGpxReservePath, "/gps_tracks/.rsv.tmp", "/gps_tracks/.rsv.bak",
            rsv, sizeof(rsv), false)) {
      return false;
    }

    char pbuf[64] = "";
    if (rtcSyncedFromGps && strlen(lastIso8601Utc) >= 19) {
      snprintf(pbuf, sizeof(pbuf), "/gps_tracks/trk_%.4s%.2s%.2s_%.2s%.2s%.2s.gpx",
               lastIso8601Utc, lastIso8601Utc + 5, lastIso8601Utc + 8,
               lastIso8601Utc + 11, lastIso8601Utc + 14, lastIso8601Utc + 17);
      if (SD.exists(pbuf)) {
        for (uint16_t suffix = 1; suffix < 100; ++suffix) {
          snprintf(pbuf, sizeof(pbuf), "/gps_tracks/trk_%.4s%.2s%.2s_%.2s%.2s%.2s_%02u.gpx",
                   lastIso8601Utc, lastIso8601Utc + 5, lastIso8601Utc + 8,
                   lastIso8601Utc + 11, lastIso8601Utc + 14, lastIso8601Utc + 17,
                   (unsigned)suffix);
          if (!SD.exists(pbuf)) break;
        }
      }
    } else {
      for (uint16_t i = 1; i < 9999; ++i) {
        snprintf(pbuf, sizeof(pbuf), "/gps_tracks/track_%04u.gpx", (unsigned)i);
        if (!SD.exists(pbuf)) break;
      }
    }
    if (SD.exists(pbuf)) {
      SD.remove(kGpxReservePath);
      return false;
    }
    gpxPath = String(pbuf);
    char hdr[240];
    const size_t n = GpsGeoCodec::formatGpxHeader(hdr, sizeof(hdr), "DIV V2.1 GPX");
    const String tmpPath = gpxPath + ".tmp";
    const String bakPath = gpxPath + ".bak";
    if (n == 0 || !SdAtomic::writeBufferAtomic<fs::SDFS, File>(
                      SD, gpxPath.c_str(), tmpPath.c_str(), bakPath.c_str(), hdr, n, false)) {
      SD.remove(kGpxReservePath);
      gpxPath = "";
      gpxExpectedBytes = 0;
      return false;
    }
    gpxExpectedBytes = n;
    trkPoints = 0;
    totalDistM = 0.0;
    prevLat = NAN;
    prevLon = NAN;
    soundBeep(3100, 45);
    return true;
  };

  auto appendGpxPoint = [&]() -> bool {
    if (!recording || gpxPath.isEmpty() || !hasFreshGpsFix(5000UL)) return false;
    SdFileIoGuard io(1000);
    if (!io.locked()) return false;
    restoreSdAfterSharedSpi();
    char pt[160];
    const double ele = isnan(navAltM) ? 0.0 : (double)navAltM;
    const size_t n = GpsGeoCodec::formatGpxTrkpt(pt, sizeof(pt), navLat, navLon, ele, lastIso8601Utc);
    if (n == 0) return false;

    File f = SD.open(gpxPath.c_str(), FILE_APPEND);
    size_t wr = 0;
    if (f) {
      wr = f.write((const uint8_t*)pt, n);
      f.flush();
      f.close();
    }
    if (wr != n || !verifyOnDiskSize(gpxPath.c_str(), gpxExpectedBytes + n)) {
      // Stop recording immediately and repair closing XML tags using freed reserve!
      repairAndCloseGpxOnError();
      soundBeep(900, 85);
      showNotification("GPX", tr("Write failed"));
      lastUiMs = 0;
      return false;
    }
    gpxExpectedBytes += n;

    if (!isnan(prevLat) && !isnan(prevLon)) {
      const double stepM = GpsGeoCodec::haversineMeters(prevLat, prevLon, navLat, navLon);
      if (stepM >= 1.5 && stepM < 5000.0) totalDistM += stepM;
    }
    prevLat = navLat;
    prevLon = navLon;
    ++trkPoints;

    if (altCount < 56) {
      altHist[altCount++] = (int16_t)lround(ele);
    } else {
      memmove(altHist, altHist + 1, 55 * sizeof(int16_t));
      altHist[55] = (int16_t)lround(ele);
    }
    return true;
  };

  auto closeGpxFile = [&]() -> bool {
    if (!recording || gpxPath.isEmpty()) return true;
    SdFileIoGuard io(1200);
    if (!io.locked()) return false;
    restoreSdAfterSharedSpi();
    if (repairAndCloseGpxOnError()) {
      soundBeep(2700, 55);
      return true;
    }
    soundBeep(900, 80);
    return false;
  };

  for (;;) {
    if (uartOk) pumpGpsSerialNonBlocking();
    if (navSpeedKmh > maxSpeedKmh) maxSpeedKmh = navSpeedKmh;

    if (((uint32_t)(millis() - enterMs) >= 450u) && isButtonPressedEdge(BTN_SELECT)) {
      if (recording && !closeGpxFile()) {
        recording = false; // Allow exit even if SD card was yanked mid-track
      }
      break;
    }
    if (isTouchNavButtonPressedEdge(BTN_LEFT) || isTouchNavButtonPressedEdge(BTN_RIGHT)) {
      if (!recording) {
        if (!startGpxFile()) showNotification("GPX", tr("Write failed"));
        else recording = true;
      } else {
        if (!closeGpxFile()) showNotification("GPX", tr("Write failed"));
      }
      lastUiMs = 0;
    }
    if (isTouchNavButtonPressedEdge(BTN_UP)) {
      totalDistM = 0.0;
      maxSpeedKmh = 0.0f;
      lastUiMs = 0;
    }

    int tx = 0, ty = 0;
    if (readTouchXY(tx, ty) && ty < touchNavContentBottomY()) {
      if (ty >= 224 && ty <= 258) {
        if (!recording) {
          if (!startGpxFile()) showNotification("GPX", tr("Write failed"));
          else recording = true;
        } else {
          if (!closeGpxFile()) showNotification("GPX", tr("Write failed"));
        }
        lastUiMs = 0;
      }
      while (isTouchDownDismiss()) delay(10);
    }

    const uint32_t now = millis();
    if (recording && hasFreshGpsFix(5000UL) && (now - lastLogMs) >= 2000u) {
      lastLogMs = now;
      appendGpxPoint();
    }

    if (lastUiMs == 0 || (now - lastUiMs) >= 550u) {
      lastUiMs = now;
      featureClearContent(UI_BG);
      drawStatusBar(readBatteryVoltage(), true);
      setTouchNavLabels(recording ? "Stop" : "Start", nullptr, "Exit", "Clear", recording ? "Stop" : "Start");
      maintainTouchNavBar();

      tft.setTextDatum(TL_DATUM);
      tft.setTextFont(2);
      tft.setTextColor(UI_ICON, UI_BG);
      tft.setCursor(10, 22);
      tft.print("GPX Track Logger");

      // RTC Sync badge (NÁVRH 01 style)
      tft.fillRoundRect(156, 21, 74, 20, 6, rtcSyncedFromGps ? UI_FOCUS_BG : UI_FG);
      tft.drawRoundRect(156, 21, 74, 20, 6, rtcSyncedFromGps ? UI_OK : UI_LINE);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(rtcSyncedFromGps ? UI_OK : UI_DIM_TEXT, rtcSyncedFromGps ? UI_FOCUS_BG : UI_FG);
      tft.drawString(rtcSyncedFromGps ? "RTC OK" : "WAIT GPS", 193, 31, 1);
      tft.setTextDatum(TL_DATUM);

      // Telemetry card (y = 46..152)
      tft.fillRoundRect(10, 46, 220, 106, 7, UI_FG);
      tft.drawRoundRect(10, 46, 220, 106, 7, recording ? D01_CORAL : UI_LINE);
      tft.setTextFont(1);
      char buf[64];
      if (!isnan(navLat) && !isnan(navLon)) {
        snprintf(buf, sizeof(buf), "Lat: %.6f  Lon: %.6f", navLat, navLon);
      } else {
        snprintf(buf, sizeof(buf), "Waiting for GNSS 3D Fix (Sats: %u)", (unsigned)satsUsedGga);
      }
      tft.setTextColor(UI_TEXT, UI_FG);
      tft.setCursor(16, 54); tft.print(buf);

      tft.setCursor(16, 72);
      tft.setTextColor(D01_BLUE, UI_FG); tft.print(tr("Distance:"));
      if (totalDistM >= 1000.0) snprintf(buf, sizeof(buf), " %.2f km  (%u pts)", totalDistM / 1000.0, (unsigned)trkPoints);
      else snprintf(buf, sizeof(buf), " %.0f m  (%u pts)", totalDistM, (unsigned)trkPoints);
      tft.setTextColor(UI_ACCENT, UI_FG); tft.print(buf);

      tft.setCursor(16, 90);
      tft.setTextColor(D01_BLUE, UI_FG); tft.print(tr("Speed:"));
      snprintf(buf, sizeof(buf), " %.1f km/h (Max %.1f)", navSpeedKmh, maxSpeedKmh);
      tft.setTextColor(UI_TEXT, UI_FG); tft.print(buf);

      snprintf(buf, sizeof(buf), "Alt: %.1f m   UTC: %s",
               isnan(navAltM) ? 0.0f : navAltM, utcStr);
      tft.setCursor(16, 108); tft.print(buf);

      tft.setTextColor(rtcSyncedFromGps ? UI_OK : UI_DIM_TEXT, UI_FG);
      tft.setCursor(16, 126);
      tft.print(gpxPath.length() ? gpxPath.substring(12) : String(tr("RTC Synced")));

      // Altitude profile sparkline (y = 158..216)
      tft.fillRoundRect(10, 158, 220, 58, 5, UI_LABLE);
      tft.drawRoundRect(10, 158, 220, 58, 5, UI_LINE);
      if (altCount >= 2) {
        int16_t lo = altHist[0], hi = altHist[0];
        for (int i = 1; i < altCount; ++i) {
          if (altHist[i] < lo) lo = altHist[i];
          if (altHist[i] > hi) hi = altHist[i];
        }
        if (hi - lo < 10) hi = lo + 10;
        for (int i = 0; i < altCount - 1; ++i) {
          const int x0 = 14 + (i * 210) / 55;
          const int x1 = 14 + ((i + 1) * 210) / 55;
          const int y0 = 211 - ((altHist[i] - lo) * 46) / (hi - lo);
          const int y1 = 211 - ((altHist[i + 1] - lo) * 46) / (hi - lo);
          tft.drawLine(x0, y0, x1, y1, UI_ACCENT);
        }
      } else {
        tft.setTextDatum(MC_DATUM);
        tft.setTextColor(UI_DIM_TEXT, UI_LABLE);
        tft.drawString("Elevation Profile (.gpx)", 120, 187, 1);
        tft.setTextDatum(TL_DATUM);
      }

      // Record / Stop GPX touch pill (y = 226..256)
      const uint16_t btnCol = recording ? D01_CORAL : UI_ACCENT;
      tft.fillRoundRect(10, 226, 220, 30, 7, btnCol);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(recording ? BG_Dark : UI_ON_ACCENT, btnCol);
      tft.drawString(recording ? "STOP & SAVE .GPX" : tr("Export GPX"), 120, 241, 2);
      tft.setTextDatum(TL_DATUM);
    }
    delay(15);
  }

  gpsEndUart();
  setTouchButtonInputEnabled(false);
  while (isButtonPressed(BTN_SELECT)) delay(10);
}

} // namespace GpsTrackLogger

// ─────────────────────────────────────────────────────────────────────────────
// GpsWaypointCompass: Vector 360° Bearing Compass + Saved Waypoints on SD
// ─────────────────────────────────────────────────────────────────────────────
namespace GpsWaypointCompass {

struct Waypoint {
  char name[24];
  double lat;
  double lon;
};

void session() {
  GpsWardriver::stopBackgroundIfRunning();
  setTouchButtonInputEnabled(true);
  const uint32_t drainStart = millis();
  while ((isPhysicalButtonPressed(BTN_SELECT) || isTouchDownDismiss()) &&
         (uint32_t)(millis() - drainStart) < 1000u) {
    delay(10);
  }
  resetTouchNavHeldState();
  (void)isButtonPressedEdge(BTN_SELECT);
  const uint32_t enterMs = millis();

  const bool uartOk = gpsBeginUart();
  Waypoint wps[12] = {};
  int wpCount = 0;
  int wpIdx = 0;

  auto loadWaypoints = [&]() {
    SdFileIoGuard io(1000);
    if (!io.locked()) return;
    restoreSdAfterSharedSpi();
    if (!isSDCardAvailable()) return;
    SdAtomic::recoverOrphanBackup(SD, "/gps_tracks/waypoints.csv", "/gps_tracks/waypoints.bak");
    if (!SD.exists("/gps_tracks/waypoints.csv")) return;
    File f = SD.open("/gps_tracks/waypoints.csv", FILE_READ);
    if (!f) return;
    int cnt = 0;
    while (f.available() && cnt < 12) {
      String line = f.readStringUntil('\n');
      line.trim();
      // Parse from the last two commas so names containing spaces/punctuation stay intact
      const int c2 = line.lastIndexOf(',');
      const int c1 = (c2 > 0) ? line.lastIndexOf(',', c2 - 1) : -1;
      if (c1 > 0 && c2 > c1) {
        String nm = line.substring(0, c1);
        nm.trim();
        if (nm.startsWith("\"") && nm.endsWith("\"") && nm.length() >= 2) {
          nm = nm.substring(1, nm.length() - 1);
        }
        snprintf(wps[cnt].name, sizeof(wps[cnt].name), "%s", nm.c_str());
        wps[cnt].lat = strtod(line.substring(c1 + 1, c2).c_str(), nullptr);
        wps[cnt].lon = strtod(line.substring(c2 + 1).c_str(), nullptr);
        ++cnt;
      }
    }
    f.close();
    if (cnt > 0) wpCount = cnt;
  };

  auto saveCurrentAsWaypoint = [&]() {
    // Require a genuine, fresh GNSS fix <= 5s old (never store stale or demo coords!)
    const bool freshFix = hasFreshGpsFix(5000UL);
    if (!freshFix) {
      soundBeep(950, 70);
      showNotification("GPS", tr("No fresh GPS fix"));
      resetTouchNavHeldState();
      return;
    }
    if (wpCount >= 12) {
      String ask = String(tr("Overwrite")) + " " + String(wps[wpIdx].name) + "?";
      showNotificationConfirm(tr("Save Waypoint"), ask.c_str());
      bool confirmed = false;
      while (isNotificationVisible()) {
        if (isPhysicalButtonPressed(BTN_LEFT)) {
          hideNotification();
          confirmed = false;
          break;
        }
        if (isPhysicalButtonPressed(BTN_SELECT)) {
          hideNotification();
          confirmed = true;
          break;
        }
        int cx = 0, cy = 0;
        if (readTouchXY(cx, cy)) {
          const NotificationAction act = notificationHandleTouch(cx, cy);
          if (act == NotificationAction::Save || act == NotificationAction::Ok) {
            hideNotification();
            confirmed = true;
            break;
          } else if (act == NotificationAction::Close) {
            hideNotification();
            confirmed = false;
            break;
          }
        }
        delay(15);
      }
      while (isPhysicalButtonPressed(BTN_SELECT) || isPhysicalButtonPressed(BTN_LEFT) || isTouchDownDismiss()) {
        delay(10);
      }
      resetTouchNavHeldState();
      (void)isButtonPressedEdge(BTN_SELECT);
      if (!confirmed) return;
    }

    const double latToSave = navLat;
    const double lonToSave = navLon;
    OnScreenKeyboardConfig cfg{};
    osKeyboardUseStandardLayout(cfg);
    cfg.titleLine1 = tr("Save Waypoint");
    cfg.titleLine2 = "Waypoint Name";
    cfg.maxLen = 20;
    cfg.backLabel = "Cancel";
    cfg.okLabel = "SAVE";
    cfg.requireNonEmpty = true;
    auto res = showOnScreenKeyboard(cfg, "Point " + String(min(12, wpCount + 1)));
    resetTouchNavHeldState();
    if (!res.accepted) return;

    String cleanName = res.text;
    cleanName.replace(",", " ");
    cleanName.replace("\"", "");
    cleanName.trim();
    if (cleanName.isEmpty()) cleanName = "Point";

    const int targetSlot = (wpCount < 12) ? wpCount : wpIdx;
    Waypoint prevWp = wps[targetSlot];
    const int prevCount = wpCount;
    snprintf(wps[targetSlot].name, sizeof(wps[targetSlot].name), "%s", cleanName.c_str());
    wps[targetSlot].lat = latToSave;
    wps[targetSlot].lon = lonToSave;
    if (wpCount < 12) ++wpCount;
    wpIdx = targetSlot;

    String csvText;
    csvText.reserve(512);
    for (int i = 0; i < wpCount; ++i) {
      char row[96];
      snprintf(row, sizeof(row), "%s,%.6f,%.6f\n", wps[i].name, wps[i].lat, wps[i].lon);
      csvText += row;
    }

    SdFileIoGuard io(1200);
    bool savedOk = false;
    if (io.locked() && csvText.length() > 0) {
      restoreSdAfterSharedSpi();
      if (isSDCardAvailable()) {
        if (!SD.exists("/gps_tracks")) SD.mkdir("/gps_tracks");
        savedOk = SdAtomic::writeBufferAtomic<fs::SDFS, File>(
            SD,
            "/gps_tracks/waypoints.csv",
            "/gps_tracks/waypoints.tmp",
            "/gps_tracks/waypoints.bak",
            csvText.c_str(),
            (size_t)csvText.length(),
            false);
      }
    }
    if (savedOk) {
      soundBeep(3300, 45);
    } else {
      wps[targetSlot] = prevWp;
      wpCount = prevCount;
      if (wpIdx >= wpCount) wpIdx = max(0, wpCount - 1);
      soundBeep(900, 80);
      showNotification(tr("Save Waypoint"), tr("Save failed"));
    }
  };

  loadWaypoints();
  uint32_t lastDrawMs = 0;

  for (;;) {
    if (uartOk) GpsTrackLogger::pumpGpsSerialNonBlocking();

    if (((uint32_t)(millis() - enterMs) >= 450u) && isButtonPressedEdge(BTN_SELECT)) {
      break;
    }
    if (isButtonPressedEdge(BTN_LEFT)) {
      if (wpCount > 0) {
        wpIdx = (wpIdx + wpCount - 1) % wpCount;
        lastDrawMs = 0;
      }
    } else if (isButtonPressedEdge(BTN_RIGHT)) {
      if (wpCount > 0) {
        wpIdx = (wpIdx + 1) % wpCount;
        lastDrawMs = 0;
      }
    } else if (isTouchNavButtonPressedEdge(BTN_UP) || isTouchNavButtonPressedEdge(BTN_DOWN)) {
      saveCurrentAsWaypoint();
      lastDrawMs = 0;
    }

    int tx = 0, ty = 0;
    if (readTouchXY(tx, ty) && ty < touchNavContentBottomY()) {
      if (ty >= 44 && ty <= 68 && wpCount > 0) {
        wpIdx = (tx < 120) ? ((wpIdx + wpCount - 1) % wpCount) : ((wpIdx + 1) % wpCount);
        lastDrawMs = 0;
      } else if (ty >= 232 && ty <= 262) {
        saveCurrentAsWaypoint();
        lastDrawMs = 0;
      }
      while (isTouchDownDismiss()) delay(10);
    }

    if (lastDrawMs == 0 || (millis() - lastDrawMs) >= 480u) {
      lastDrawMs = millis();
      featureClearContent(UI_BG);
      drawStatusBar(readBatteryVoltage(), true);
      setTouchNavLabels("Prev", "Save", "Exit", "Save", "Next");
      maintainTouchNavBar();

      tft.setTextDatum(TL_DATUM);
      tft.setTextFont(2);
      tft.setTextColor(UI_ICON, UI_BG);
      tft.setCursor(10, 22);
      tft.print("Waypoint Compass");

      // Target Waypoint selector pill (y = 44..66)
      tft.fillRoundRect(10, 44, 220, 22, 4, UI_FG);
      tft.drawRoundRect(10, 44, 220, 22, 4, UI_LINE);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(UI_ICON, UI_FG);
      tft.drawString("<", 20, 55, 2);
      tft.drawString(">", 220, 55, 2);
      tft.setTextColor(UI_TEXT, UI_FG);
      if (wpCount > 0) {
        tft.drawRawString(String(wps[wpIdx].name) + " (" + String(wpIdx + 1) + "/" + String(wpCount) + ")", 120, 55, 1);
      } else {
        tft.drawString("No waypoints saved (0/12)", 120, 55, 1);
      }

      const bool haveFix = hasFreshGpsFix(5000UL);
      const double curLat = haveFix ? navLat : 0.0;
      const double curLon = haveFix ? navLon : 0.0;
      const double tgtLat = (wpCount > 0) ? wps[wpIdx].lat : curLat;
      const double tgtLon = (wpCount > 0) ? wps[wpIdx].lon : curLon;
      const double distM = (haveFix && wpCount > 0) ? GpsGeoCodec::haversineMeters(curLat, curLon, tgtLat, tgtLon) : 0.0;
      const double brgDeg = (haveFix && wpCount > 0) ? GpsGeoCodec::initialBearingDeg(curLat, curLon, tgtLat, tgtLon) : 0.0;
      const double relDeg = fmod(brgDeg - (double)navCourseDeg + 360.0, 360.0);

      // Vector 360-degree Compass Rose (NÁVRH 01 radar style, center 120, 134, radius 52)
      constexpr int cx = 120, cy = 134, r = 52;
      tft.fillCircle(cx, cy, r, UI_LABLE);
      tft.drawCircle(cx, cy, r, UI_LINE);
      tft.drawCircle(cx, cy, r - 14, UI_LINE);
      tft.fillCircle(cx, cy, 3, UI_ACCENT);

      tft.setTextColor(D01_CORAL, UI_LABLE); tft.drawString("N", cx, cy - r + 8, 1);
      tft.setTextColor(UI_DIM_TEXT, UI_LABLE);
      tft.drawString("E", cx + r - 8, cy, 1);
      tft.drawString("S", cx, cy + r - 8, 1);
      tft.drawString("W", cx - r + 8, cy, 1);

      // Draw directional pointer triangle toward target waypoint
      const double rad = (relDeg - 90.0) * (M_PI / 180.0);
      const int tipX = cx + (int)lround(cos(rad) * (r - 12));
      const int tipY = cy + (int)lround(sin(rad) * (r - 12));
      const int b1X  = cx + (int)lround(cos(rad + 2.55) * 14.0);
      const int b1Y  = cy + (int)lround(sin(rad + 2.55) * 14.0);
      const int b2X  = cx + (int)lround(cos(rad - 2.55) * 14.0);
      const int b2Y  = cy + (int)lround(sin(rad - 2.55) * 14.0);
      tft.fillTriangle(tipX, tipY, b1X, b1Y, b2X, b2Y, UI_ACCENT);

      // Distance & Bearing readout (y = 194..228)
      tft.setTextDatum(TL_DATUM);
      tft.setTextFont(1);
      char info[64];
      tft.setCursor(14, 196);
      tft.setTextColor(LIGHT_GRAY, UI_BG); tft.print(tr("Bearing:"));
      snprintf(info, sizeof(info), " %.0f deg (%s)  |  ", brgDeg, GpsGeoCodec::bearingToCardinal(brgDeg));
      tft.setTextColor(UI_ICON, UI_BG); tft.print(info);
      tft.setTextColor(LIGHT_GRAY, UI_BG); tft.print(tr("Distance:"));
      if (distM >= 1000.0) snprintf(info, sizeof(info), " %.2f km", distM / 1000.0);
      else snprintf(info, sizeof(info), " %.0f m", distM);
      tft.setTextColor(UI_TEXT, UI_BG); tft.print(info);

      tft.setCursor(14, 212);
      tft.setTextColor(haveFix ? UI_OK : ORANGE, UI_BG);
      tft.print(haveFix ? "GNSS Fix Active (COG compensated)" : "Demo origin (waiting for GPS fix)");

      // Save Current Location as Waypoint button
      tft.fillRoundRect(10, 232, 220, 28, 5, UI_FG);
      tft.drawRoundRect(10, 232, 220, 28, 5, UI_ICON);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(UI_ICON, UI_FG);
      tft.drawString(tr("Save Waypoint"), 120, 246, 2);
      tft.setTextDatum(TL_DATUM);
    }
    delay(15);
  }

  gpsEndUart();
  setTouchButtonInputEnabled(false);
  while (isButtonPressed(BTN_SELECT)) delay(10);
}

} // namespace GpsWaypointCompass
