#include "RfAndGpsTools.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace RfWaterfallPalette {

static inline uint16_t pack565(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((uint16_t)(r & 0xF8u) << 8) |
                    ((uint16_t)(g & 0xFCu) << 3) |
                    ((uint16_t)b >> 3));
}

uint16_t rssiToHeat565(int dbm, int floorDbm, int ceilDbm) {
  if (ceilDbm <= floorDbm) ceilDbm = floorDbm + 1;
  int norm = ((dbm - floorDbm) * 255) / (ceilDbm - floorDbm);
  if (norm < 0) norm = 0;
  if (norm > 255) norm = 255;

  // NÁVRH 01 4-segment thermal waterfall gradient:
  //   0..63:    Midnight Slate (7,11,17) -> Sky Blue (56,189,248)
  //   64..127:  Sky Blue (56,189,248)    -> Mint Emerald (60,232,181)
  //   128..191: Mint Emerald (60,232,181)-> Warm Amber (251,191,36)
  //   192..255: Warm Amber (251,191,36)  -> Coral Red (248,113,113)
  uint8_t r = 0, g = 0, b = 0;
  if (norm < 64) {
    const int t = norm * 4;
    r = (uint8_t)(7 + ((49 * t) / 255));
    g = (uint8_t)(11 + ((178 * t) / 255));
    b = (uint8_t)(17 + ((231 * t) / 255));
  } else if (norm < 128) {
    const int t = (norm - 64) * 4;
    r = (uint8_t)(56 + ((4 * t) / 255));
    g = (uint8_t)(189 + ((43 * t) / 255));
    b = (uint8_t)(248 - ((67 * t) / 255));
  } else if (norm < 192) {
    const int t = (norm - 128) * 4;
    r = (uint8_t)(60 + ((191 * t) / 255));
    g = (uint8_t)(232 - ((41 * t) / 255));
    b = (uint8_t)(181 - ((145 * t) / 255));
  } else {
    const int t = (norm - 192) * 4;
    r = (uint8_t)(251 - ((3 * t) / 255));
    g = (uint8_t)(191 - ((78 * t) / 255));
    b = (uint8_t)(36 + ((77 * t) / 255));
  }
  return pack565(r, g, b);
}

} // namespace RfWaterfallPalette

namespace FlipperSubCodec {

void analyzePulses(const int32_t* pulsesUs, size_t count, PulseStats& out) {
  out = PulseStats{};
  if (!pulsesUs || count == 0) return;

  out.pulseCount = count;
  uint64_t totalMark = 0;
  uint64_t totalAll = 0;
  uint32_t minU = 0xFFFFFFFFu;
  uint32_t maxU = 0;

  // Estimate short Te as average of pulses in [80us .. 900us]
  uint64_t shortSum = 0;
  uint32_t shortCnt = 0;
  uint32_t longCnt = 0;

  for (size_t i = 0; i < count; ++i) {
    const int32_t p = pulsesUs[i];
    const uint32_t u = (uint32_t)(p < 0 ? -p : p);
    if (u == 0) continue;
    totalAll += u;
    if (p > 0) totalMark += u;
    if (u < minU) minU = u;
    if (u > maxU) maxU = u;
    if (u >= 80u && u <= 680u) {
      shortSum += u;
      ++shortCnt;
    } else if (u > 680u && u <= 3000u) {
      ++longCnt;
    }
  }

  out.totalDurationUs = (totalAll > 0xFFFFFFFFULL) ? 0xFFFFFFFFu : (uint32_t)totalAll;
  out.minPulseUs = (minU == 0xFFFFFFFFu) ? 0 : minU;
  out.maxPulseUs = maxU;
  out.dutyPct = (totalAll > 0) ? (uint8_t)((totalMark * 100ULL) / totalAll) : 0;
  out.shortTeUs = (shortCnt > 0) ? (uint32_t)(shortSum / shortCnt) : out.minPulseUs;
  out.estBaudHz = (out.shortTeUs > 0) ? (uint32_t)(1000000UL / (out.shortTeUs * 2UL)) : 0;

  if (shortCnt >= 6 && longCnt >= 4) {
    if (out.dutyPct >= 42 && out.dutyPct <= 58 && maxU < out.shortTeUs * 3u) {
      out.modulationHint = "Manchester OOK";
    } else {
      out.modulationHint = "PWM / Princeton OOK";
    }
  } else if (count >= 8) {
    out.modulationHint = "ASK / RAW OOK";
  }
}

size_t formatRawSubFile(uint32_t freqHz, const int32_t* pulsesUs, size_t count,
                        char* outText, size_t maxOut) {
  if (!pulsesUs || count == 0 || !outText || maxOut < 160) return 0;
  size_t pos = 0;
  const int hdr = snprintf(outText, maxOut,
                           "Filetype: Flipper SubGhz RAW File\n"
                           "Version: 1\n"
                           "Frequency: %u\n"
                           "Preset: FuriHalSubGhzPresetOok650Async\n"
                           "Protocol: RAW\n",
                           (unsigned)freqHz);
  if (hdr <= 0 || (size_t)hdr >= maxOut) return 0;
  pos = (size_t)hdr;

  for (size_t i = 0; i < count; ++i) {
    if ((i % 64u) == 0) {
      if (i > 0) {
        if (pos + 2 >= maxOut) break;
        outText[pos++] = '\n';
      }
      const int pre = snprintf(outText + pos, maxOut - pos, "RAW_Data:");
      if (pre <= 0 || pos + (size_t)pre >= maxOut) break;
      pos += (size_t)pre;
    }
    int32_t val = pulsesUs[i];
    if (val == 0) val = 100;
    // Ensure strict alternating signs (+mark, -space) expected by Flipper .sub parser
    if ((i % 2u) == 0 && val < 0) val = -val;
    if ((i % 2u) == 1 && val > 0) val = -val;
    const int n = snprintf(outText + pos, maxOut - pos, " %d", (int)val);
    if (n <= 0 || pos + (size_t)n + 2 >= maxOut) break;
    pos += (size_t)n;
  }
  if (pos + 1 < maxOut) {
    outText[pos++] = '\n';
    outText[pos] = '\0';
  }
  return pos;
}

size_t parseRawSubFile(const char* text, uint32_t& freqHzOut,
                       int32_t* pulsesOut, size_t maxPulses) {
  freqHzOut = 433920000UL;
  if (!text || !pulsesOut || maxPulses == 0) return 0;

  size_t count = 0;
  const char* line = text;
  while (*line) {
    while (*line == ' ' || *line == '\t' || *line == '\r' || *line == '\n') ++line;
    if (!*line) break;
    const char* eol = line;
    while (*eol && *eol != '\r' && *eol != '\n') ++eol;

    if (strncmp(line, "Frequency:", 10) == 0) {
      const unsigned long f = strtoul(line + 10, nullptr, 10);
      if (f >= 250000000UL && f <= 960000000UL) {
        freqHzOut = (uint32_t)f;
      }
    } else if (strncmp(line, "RAW_Data:", 9) == 0) {
      const char* p = line + 9;
      while (p < eol && count < maxPulses) {
        while (p < eol && (*p == ' ' || *p == '\t')) ++p;
        if (p >= eol) break;
        char* endp = nullptr;
        const long v = strtol(p, &endp, 10);
        if (endp == p) break;
        if (v != 0) {
          pulsesOut[count++] = (int32_t)v;
        }
        p = endp;
      }
    }
    line = eol;
  }
  return count;
}

} // namespace FlipperSubCodec

namespace GpsGeoCodec {

static inline double deg2rad(double d) { return d * (M_PI / 180.0); }
static inline double rad2deg(double r) { return r * (180.0 / M_PI); }

double haversineMeters(double lat1Deg, double lon1Deg, double lat2Deg, double lon2Deg) {
  constexpr double kEarthRadiusM = 6371008.8;
  const double dLat = deg2rad(lat2Deg - lat1Deg);
  const double dLon = deg2rad(lon2Deg - lon1Deg);
  const double rLat1 = deg2rad(lat1Deg);
  const double rLat2 = deg2rad(lat2Deg);

  const double sinLat = sin(dLat * 0.5);
  const double sinLon = sin(dLon * 0.5);
  double a = sinLat * sinLat + cos(rLat1) * cos(rLat2) * sinLon * sinLon;
  if (a < 0.0) a = 0.0;
  if (a > 1.0) a = 1.0;
  return 2.0 * kEarthRadiusM * atan2(sqrt(a), sqrt(1.0 - a));
}

double initialBearingDeg(double lat1Deg, double lon1Deg, double lat2Deg, double lon2Deg) {
  const double phi1 = deg2rad(lat1Deg);
  const double phi2 = deg2rad(lat2Deg);
  const double dLon = deg2rad(lon2Deg - lon1Deg);
  const double y = sin(dLon) * cos(phi2);
  const double x = cos(phi1) * sin(phi2) - sin(phi1) * cos(phi2) * cos(dLon);
  double brg = fmod(rad2deg(atan2(y, x)) + 360.0, 360.0);
  if (brg < 0.0) brg += 360.0;
  return brg;
}

const char* bearingToCardinal(double bearingDeg) {
  static const char* const kDirs[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  double b = fmod(bearingDeg + 360.0, 360.0);
  if (b < 0.0) b += 360.0;
  const int idx = (int)floor((b + 22.5) / 45.0) & 7;
  return kDirs[idx];
}

static bool verifyNmeaXor(const char* line) {
  if (!line || line[0] != '$') return false;
  const char* star = strchr(line, '*');
  if (!star || !star[1] || !star[2]) return false;
  uint8_t sum = 0;
  for (const char* p = line + 1; p < star; ++p) {
    sum ^= (uint8_t)(*p);
  }
  char hx[3] = {star[1], star[2], '\0'};
  char* endp = nullptr;
  const unsigned long expected = strtoul(hx, &endp, 16);
  return endp == hx + 2 && sum == (uint8_t)expected;
}

static bool isLeapYear(int y) {
  return ((y % 4) == 0 && (y % 100) != 0) || ((y % 400) == 0);
}

bool parseRmcUtcToUnix(const char* nmeaLine, int64_t& unixEpochOut, char (&iso8601Out)[25]) {
  unixEpochOut = 0;
  iso8601Out[0] = '\0';
  if (!verifyNmeaXor(nmeaLine)) return false;
  if (strncmp(nmeaLine + 3, "RMC,", 4) != 0) return false;

  // Split CSV fields up to field 9 (date ddmmyy):
  // $GNRMC,hhmmss.ss,A,lat,N,lon,E,spd,cog,ddmmyy,...
  char fields[12][20] = {{0}};
  int fIdx = 0;
  const char* p = nmeaLine;
  while (*p && *p != '*' && fIdx < 12) {
    const char* comma = p;
    while (*comma && *comma != ',' && *comma != '*') ++comma;
    size_t len = (size_t)(comma - p);
    if (len >= sizeof(fields[0])) len = sizeof(fields[0]) - 1;
    memcpy(fields[fIdx], p, len);
    fields[fIdx][len] = '\0';
    ++fIdx;
    p = (*comma == ',') ? (comma + 1) : comma;
  }
  if (fIdx < 10) return false;
  // Require active navigation status 'A' (reject 'V' receiver warning / void fix)
  if (fields[2][0] != 'A' || fields[2][1] != '\0') return false;
  // Require 6 valid decimal digits in hhmmss and 6 valid decimal digits in ddmmyy
  if (strlen(fields[1]) < 6 || strlen(fields[9]) < 6) return false;
  for (int i = 0; i < 6; ++i) {
    if (fields[1][i] < '0' || fields[1][i] > '9') return false;
    if (fields[9][i] < '0' || fields[9][i] > '9') return false;
  }

  const int hh = (fields[1][0] - '0') * 10 + (fields[1][1] - '0');
  const int mm = (fields[1][2] - '0') * 10 + (fields[1][3] - '0');
  const int ss = (fields[1][4] - '0') * 10 + (fields[1][5] - '0');

  const int dd = (fields[9][0] - '0') * 10 + (fields[9][1] - '0');
  const int mo = (fields[9][2] - '0') * 10 + (fields[9][3] - '0');
  const int yy = (fields[9][4] - '0') * 10 + (fields[9][5] - '0');
  const int year = 2000 + yy;

  static constexpr int kMonthDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (year < 2024 || year > 2050 || mo < 1 || mo > 12 ||
      hh < 0 || hh > 23 || mm < 0 || mm > 59 || ss < 0 || ss > 60) {
    return false;
  }
  const int maxDay = kMonthDays[mo - 1] + ((mo == 2 && isLeapYear(year)) ? 1 : 0);
  if (dd < 1 || dd > maxDay) {
    return false;
  }
  int64_t days = 0;
  for (int y = 1970; y < year; ++y) {
    days += isLeapYear(y) ? 366 : 365;
  }
  for (int m = 1; m < mo; ++m) {
    days += kMonthDays[m - 1];
    if (m == 2 && isLeapYear(year)) ++days;
  }
  days += (dd - 1);

  unixEpochOut = days * 86400LL + (int64_t)hh * 3600LL + (int64_t)mm * 60LL + (int64_t)ss;
  snprintf(iso8601Out, sizeof(iso8601Out), "%04d-%02d-%02dT%02d:%02d:%02dZ",
           year, mo, dd, hh, mm, ss);
  return true;
}

size_t formatGpxHeader(char* out, size_t cap, const char* trackName) {
  if (!out || cap < 160) return 0;
  const int n = snprintf(out, cap,
                         "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                         "<gpx version=\"1.1\" creator=\"MK SIGNAL DIV V2.1\" "
                         "xmlns=\"http://www.topografix.com/GPX/1/1\">\n"
                         "  <trk><name>%s</name><trkseg>\n",
                         (trackName && trackName[0]) ? trackName : "DIV Track");
  return (n > 0 && (size_t)n < cap) ? (size_t)n : 0;
}

size_t formatGpxTrkpt(char* out, size_t cap, double lat, double lon, double eleM, const char* isoTime) {
  if (!out || cap < 96) return 0;
  int n = 0;
  if (isoTime && isoTime[0]) {
    n = snprintf(out, cap,
                 "    <trkpt lat=\"%.6f\" lon=\"%.6f\"><ele>%.1f</ele><time>%s</time></trkpt>\n",
                 lat, lon, eleM, isoTime);
  } else {
    n = snprintf(out, cap,
                 "    <trkpt lat=\"%.6f\" lon=\"%.6f\"><ele>%.1f</ele></trkpt>\n",
                 lat, lon, eleM);
  }
  return (n > 0 && (size_t)n < cap) ? (size_t)n : 0;
}

size_t formatGpxFooter(char* out, size_t cap) {
  if (!out || cap < 32) return 0;
  const int n = snprintf(out, cap, "  </trkseg></trk>\n</gpx>\n");
  return (n > 0 && (size_t)n < cap) ? (size_t)n : 0;
}

} // namespace GpsGeoCodec

// ─────────────────────────────────────────────────────────────────────────────
// WifiWaterfall: 2.4 GHz 14-Channel Spectrum, Best-Channel Finder & Waterfall
// ─────────────────────────────────────────────────────────────────────────────
#ifdef ARDUINO
#include <Arduino.h>
#include <WiFi.h>
#include "Language.h"
#include "Touchscreen.h"
#include "config.h"
#include "shared.h"
#include "utils.h"

namespace WifiWaterfall {

namespace {
static constexpr int kPlotX = 10;
static constexpr int kPlotW = 220;
static constexpr int kSpecY = 48;
static constexpr int kSpecH = 54;
static constexpr int kWfY   = 108;
static constexpr int kWfH   = 136;

static uint16_t* s_wfImg = nullptr; // Allocated on demand: 220 * 136 * 2 = 59.8 KB
static int8_t s_chDbm[14];
static int8_t s_chPeak[14];
static int8_t s_binDbm[kPlotW];
static int8_t s_binPeak[kPlotW];
static bool s_peakHold = true;
static int s_cursorCh = 6; // 1..14
static int s_bestCleanCh = 1;
static int s_apCount = 0;
static uint32_t s_lastScanCheckMs = 0;
static uint32_t s_enterMs = 0;
static bool s_scanInFlight = false;

static void updateChannelSpectrumFromScan(int nAps) {
  s_apCount = (nAps > 0) ? nAps : 0;
  for (int c = 0; c < 14; ++c) s_chDbm[c] = -102;

  for (int i = 0; i < nAps; ++i) {
    const int ch = WiFi.channel(i);
    const int rssi = WiFi.RSSI(i);
    if (ch >= 1 && ch <= 14) {
      // 20 MHz 802.11 spectral mask spreads across +/- 2 adjacent 5 MHz channels
      for (int dc = -2; dc <= 2; ++dc) {
        const int tc = (ch - 1) + dc;
        if (tc < 0 || tc >= 14) continue;
        const int atten = (dc == 0) ? 0 : ((abs(dc) == 1) ? 4 : 11);
        const int contrib = rssi - atten;
        if (contrib > s_chDbm[tc]) s_chDbm[tc] = (int8_t)constrain(contrib, -102, -25);
      }
    }
  }
  for (int c = 0; c < 14; ++c) {
    if (s_chDbm[c] > s_chPeak[c]) s_chPeak[c] = s_chDbm[c];
  }

  // Pick cleanest non-overlapping Wi-Fi channel among 1, 6, 11
  static constexpr int kCand[3] = {1, 6, 11};
  int bestScore = 9999;
  for (int k = 0; k < 3; ++k) {
    const int idx = kCand[k] - 1;
    if (s_chDbm[idx] < bestScore) {
      bestScore = s_chDbm[idx];
      s_bestCleanCh = kCand[k];
    }
  }
}

static void interpolateBinsAndPushWaterfallRow() {
  for (int x = 0; x < kPlotW; ++x) {
    const float fCh = ((float)x / (float)(kPlotW - 1)) * 13.0f;
    const int c0 = constrain((int)floorf(fCh), 0, 12);
    const float frac = fCh - (float)c0;
    // Slight live jitter (-1..+1 dB) so active floor looks alive between async scans
    const int jit = (int)(esp_random() % 3u) - 1;
    const float interp = (1.0f - frac) * (float)s_chDbm[c0] + frac * (float)s_chDbm[c0 + 1] + (float)jit;
    const int8_t val = (int8_t)constrain((int)lroundf(interp), -105, -25);
    s_binDbm[x] = val;
    if (val > s_binPeak[x]) s_binPeak[x] = val;
  }

  if (!s_wfImg) return;
  memmove(s_wfImg + kPlotW, s_wfImg, (size_t)(kPlotW * (kWfH - 1) * sizeof(uint16_t)));
  for (int x = 0; x < kPlotW; ++x) {
    s_wfImg[x] = RfWaterfallPalette::rssiToHeat565(s_binDbm[x], -102, -32);
  }
}

static void drawWaterfallFrame(bool fullChrome) {
  if (fullChrome) {
    featureClearContent(UI_BG);
    drawStatusBar(readBatteryVoltage(), true);
    setTouchNavLabels("Ch-", "Peak", "Exit", "Reset", "Ch+");
    maintainTouchNavBar();

    tft.setTextDatum(TL_DATUM);
    tft.setTextFont(2);
    tft.setTextColor(UI_ICON, UI_BG);
    tft.setCursor(10, 22);
    tft.print("2.4GHz Waterfall");
  }

  // Info strip at y=22 right side & y=248 bottom (NÁVRH 01 pill badge)
  char topStat[36];
  snprintf(topStat, sizeof(topStat), "AP:%d Best:%d", s_apCount, s_bestCleanCh);
  tft.fillRoundRect(148, 21, 82, 20, 6, UI_FG);
  tft.drawRoundRect(148, 21, 82, 20, 6, UI_LINE);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(D01_BLUE, UI_FG);
  tft.drawString(topStat, 189, 31, 1);
  tft.setTextDatum(TL_DATUM);

  // Spectrum box
  tft.fillRect(kPlotX, kSpecY, kPlotW, kSpecH, UI_LABLE);
  tft.drawRoundRect(kPlotX - 1, kSpecY - 1, kPlotW + 2, kSpecH + 2, 4, UI_LINE);

  auto dbmToY = [](int dbm) -> int {
    const int cl = constrain(dbm, -105, -25);
    return kSpecY + kSpecH - 2 - ((cl + 105) * (kSpecH - 4)) / 80;
  };

  for (int x = 0; x < kPlotW - 1; ++x) {
    if (s_peakHold) {
      tft.drawPixel(kPlotX + x, dbmToY(s_binPeak[x]), D01_AMBER);
    }
    const int y0 = dbmToY(s_binDbm[x]);
    const int y1 = dbmToY(s_binDbm[x + 1]);
    tft.drawLine(kPlotX + x, y0, kPlotX + x + 1, y1, UI_ACCENT);
  }

  // Cursor marker on selected channel (1..14)
  const int curX = kPlotX + ((s_cursorCh - 1) * (kPlotW - 1)) / 13;
  tft.drawFastVLine(curX, kSpecY + 1, kSpecH - 2, UI_TEXT);

  // Waterfall bitmap push
  if (s_wfImg) {
    tft.drawRect(kPlotX - 1, kWfY - 1, kPlotW + 2, kWfH + 2, UI_LINE);
    tft.pushImage(kPlotX, kWfY, kPlotW, kWfH, s_wfImg);
  }

  // Channel legend + cursor readout
  tft.fillRect(10, 248, 220, 20, UI_BG);
  char bot[56];
  const int mhz = (s_cursorCh == 14) ? 2484 : (2407 + s_cursorCh * 5);
  snprintf(bot, sizeof(bot), "Ch %d (%dMHz): %ddBm  %s",
           s_cursorCh, mhz, (int)s_chDbm[s_cursorCh - 1],
           s_peakHold ? "[PEAK]" : "");
  tft.setTextFont(1);
  tft.setTextColor(UI_ICON, UI_BG);
  tft.setCursor(10, 252);
  tft.print(bot);
}

} // namespace

void setup() {
  pauseBackgroundRadioTasks();
  (void)BleScan::releaseControllerForWifi();
  setTouchButtonInputEnabled(true);
  resetTouchNavHeldState();

  if (!s_wfImg) {
    s_wfImg = static_cast<uint16_t*>(malloc(kPlotW * kWfH * sizeof(uint16_t)));
  }
  if (s_wfImg) {
    memset(s_wfImg, 0, kPlotW * kWfH * sizeof(uint16_t));
  }
  for (int i = 0; i < 14; ++i) { s_chDbm[i] = -102; s_chPeak[i] = -102; }
  for (int x = 0; x < kPlotW; ++x) { s_binDbm[x] = -102; s_binPeak[x] = -102; }

  s_cursorCh = 6;
  s_peakHold = true;
  WiFi.mode(WIFI_STA);
  delay(35);
  WiFi.disconnect(false, false);
  WiFi.scanDelete();
  WiFi.scanNetworks(true, true, true, 75);
  s_scanInFlight = true;
  s_lastScanCheckMs = millis();

  drawWaterfallFrame(true);

  const uint32_t drainStart = millis();
  while ((isPhysicalButtonPressed(BTN_SELECT) || isTouchDownDismiss()) &&
         (uint32_t)(millis() - drainStart) < 1000u) {
    delay(12);
  }
  resetTouchNavHeldState();
  (void)isButtonPressedEdge(BTN_SELECT);
  s_enterMs = millis();
}

void loop() {
  const bool pastGrace = ((uint32_t)(millis() - s_enterMs) >= 500u);
  if (pastGrace && isButtonPressedEdge(BTN_SELECT)) {
    feature_exit_requested = true;
    return;
  }

  if (isButtonPressedEdge(BTN_LEFT)) {
    s_cursorCh = (s_cursorCh <= 1) ? 14 : (s_cursorCh - 1);
  } else if (isButtonPressedEdge(BTN_RIGHT)) {
    s_cursorCh = (s_cursorCh >= 14) ? 1 : (s_cursorCh + 1);
  } else if (isButtonPressedEdge(BTN_DOWN)) {
    s_peakHold = !s_peakHold;
  } else if (isButtonPressedEdge(BTN_UP)) {
    for (int i = 0; i < 14; ++i) s_chPeak[i] = s_chDbm[i];
    for (int x = 0; x < kPlotW; ++x) s_binPeak[x] = s_binDbm[x];
  }

  int tx = 0, ty = 0;
  if (readTouchXY(tx, ty) && ty < touchNavContentBottomY()) {
    if (tx >= kPlotX && tx < kPlotX + kPlotW && ty >= kSpecY && ty <= kWfY + kWfH) {
      s_cursorCh = constrain(1 + ((tx - kPlotX) * 13 + (kPlotW / 2)) / (kPlotW - 1), 1, 14);
    }
  }

  if (s_scanInFlight) {
    const int st = WiFi.scanComplete();
    if (st >= 0) {
      updateChannelSpectrumFromScan(st);
      WiFi.scanDelete();
      WiFi.scanNetworks(true, true, true, 75);
    } else if (st == WIFI_SCAN_FAILED) {
      WiFi.scanNetworks(true, true, true, 75);
    }
  }

  if (millis() - s_lastScanCheckMs >= 95u) {
    s_lastScanCheckMs = millis();
    interpolateBinsAndPushWaterfallRow();
    drawWaterfallFrame(false);
  }
  delay(12);
}

void shutdown() {
  if (s_scanInFlight) {
    WiFi.scanDelete();
    s_scanInFlight = false;
  }
  if (s_wfImg) {
    free(s_wfImg);
    s_wfImg = nullptr;
  }
  quiesceWifiSubsystem(true);
}

} // namespace WifiWaterfall
#endif
