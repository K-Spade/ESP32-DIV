#include <ArduinoJson.h>
#include <Preferences.h>
#include <SD.h>
#include "SdAtomicWrite.h"
#include "SettingsStore.h"
#ifdef DIV_HOST_UNIT_TEST
#include <host_nrf_utils.h>
#else
#include "NrfSupervisor.h"
#include "utils.h"
#endif


#if defined(__GNUC__)
#define DIV_NOINLINE __attribute__((noinline))
#else
#define DIV_NOINLINE
#endif

static AppSettings g_settings;
AppSettings& settings() { return g_settings; }

static const AccentOption kAccentPresets[] = {
  {"Orange",   0xFD48}, // #F4A940 (028 Barva zvýraznění)
  {"Green",    0x3693}, // #34D399
  {"MK Green", MK_SIGNAL_GREEN}, // #3CE8B5 (002 Zelená MK)
  {"Red",      D01_CORAL},
  {"Cyan",     D01_BLUE},
  {"Purple",   D01_VIOLET},
  {"Yellow",   D01_AMBER},
  {"White",    0xEF7F},
};

uint8_t accentPresetClamp(uint8_t preset) {
  if (preset >= ACCENT_PRESET_COUNT) return 0;
  return preset;
}

uint16_t accentColor565(uint8_t preset) {
  return kAccentPresets[accentPresetClamp(preset)].color565;
}

const char* accentPresetName(uint8_t preset) {
  return kAccentPresets[accentPresetClamp(preset)].name;
}

uint8_t activeNrfCountClamp(uint8_t count) {
  return count == 2 ? 2 : 3;
}

bool thirdNrfEnabled() {
  return activeNrfCountClamp(g_settings.activeNrfCount) == 3 &&
         nrfDetectedHardwareCount() >= 3u;
}

void nrfApplyActiveRadioSelection() {
  g_settings.activeNrfCount = activeNrfCountClamp(g_settings.activeNrfCount);
  // Setting the inactive radio's CE low and CSN high is sufficient to keep it
  // out of RX/TX and off the SPI bus. Do not call begin()/powerDown(): those
  // commands would still select and communicate with NRF3.
  if (!thirdNrfEnabled()) {
    pinMode(CE_PIN_3, OUTPUT);
    digitalWrite(CE_PIN_3, LOW);
    if (nrfDetectedHardwareCount() < 3u && nrfIrHardwareAvailable()) {
      // GPIO21 is VS1838B OUT on the original two-radio PCB. Driving it HIGH
      // masked every received pulse and produced the misleading "GPIO
      // reserved" behaviour. Leave only that net as an input; GPIO14 remains
      // LOW so the IR transistor is off until an IR feature starts.
      pinMode(CSN_PIN_3, INPUT_PULLUP);
    } else {
      pinMode(CSN_PIN_3, OUTPUT);
      digitalWrite(CSN_PIN_3, HIGH);
    }
  }
}

bool nrfLoadActiveRadioSelection() {
  Preferences prefs;
  if (!prefs.begin("mk-signal", true)) return false;
  const uint8_t saved = prefs.getUChar("nrfCount", 0xFFu);
  prefs.end();
  if (saved != 2u && saved != 3u) return false;
  g_settings.activeNrfCount = saved;
  nrfApplyActiveRadioSelection();
  return true;
}

bool nrfSaveActiveRadioSelection() {
  Preferences prefs;
  if (!prefs.begin("mk-signal", false)) return false;
  const uint8_t value = activeNrfCountClamp(g_settings.activeNrfCount);
  const size_t written = prefs.putUChar("nrfCount", value);
  prefs.end();
  return written == sizeof(uint8_t);
}

bool settingsLoadBootLanguage() {
  Preferences prefs;
  if (!prefs.begin("mk-signal", true)) return false;
  uint8_t saved = prefs.getUChar("lang", 0xFFu);
  if (saved >= UI_LANGUAGE_COUNT) {
    saved = prefs.getUChar("language", 0xFFu);
  }
  prefs.end();
  if (saved >= UI_LANGUAGE_COUNT) return false;
  g_settings.language = (UiLanguage)saved;
  uiSetLanguage(g_settings.language);
  return true;
}

bool settingsSaveBootLanguage() {
  Preferences prefs;
  if (!prefs.begin("mk-signal", false)) return false;
  const uint8_t value = (uint8_t)g_settings.language;
  bool ok = prefs.putUChar("language", value) == sizeof(uint8_t);
  ok &= prefs.putUChar("lang", value) == sizeof(uint8_t);
  prefs.end();
  return ok;
}

static uint32_t computeRawBytesHash(const char* data, size_t len) {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < len; ++i) {
    h ^= static_cast<uint8_t>(data[i]);
    h *= 16777619u;
  }
  return (h == 0u) ? 1u : h;
}

static bool touchCalibrationSane(const AppSettings& s);

// Keep the user-interface settings in internal NVS as the authoritative,
// bus-independent copy. The SD JSON remains a human-readable mirror, but a
// busy or marginal card must never make the Settings screen report a false
// save or discard a toggle on the next boot.
static bool settingsLoadNvsSnapshot() {
  Preferences prefs;
  if (!prefs.begin("mk-signal", true)) return false;
  const uint8_t version = prefs.getUChar("settingsV", 0u);
  if (version != 1u) {
    prefs.end();
    return false;
  }

  auto& s = g_settings;
  s.brightness = prefs.getUChar("bright", s.brightness);
  s.theme = (Theme)constrain((int)prefs.getUChar("theme", (uint8_t)s.theme), 0, 1);
  s.accentColor = accentPresetClamp(prefs.getUChar("accent", s.accentColor));
  s.language = (UiLanguage)constrain((int)prefs.getUChar("lang", (uint8_t)s.language),
                                    0, (int)UI_LANGUAGE_COUNT - 1);
  s.neopixelEnabled = prefs.getBool("pixels", s.neopixelEnabled);
  s.soundEnabled = prefs.getBool("sound", s.soundEnabled);
  const bool autoScan = prefs.getBool("autoScan", false);
  s.autoWifiScan = autoScan;
  s.autoBleScan = autoScan;
  s.touchXMin = prefs.getUShort("touchX0", s.touchXMin);
  s.touchXMax = prefs.getUShort("touchX1", s.touchXMax);
  s.touchYMin = prefs.getUShort("touchY0", s.touchYMin);
  s.touchYMax = prefs.getUShort("touchY1", s.touchYMax);
  prefs.end();

  if (!touchCalibrationSane(s)) settingsApplyBoardTouchDefaults();
  uiSetLanguage(s.language);
  return true;
}

bool settingsLoadEarlyUi() {
  settingsApplyBoardTouchDefaults();
  if (settingsLoadNvsSnapshot()) return true;
  return settingsLoadBootLanguage();
}

static bool settingsSaveNvsSnapshot() {
  Preferences prefs;
  if (!prefs.begin("mk-signal", false)) return false;
  const auto& s = g_settings;
  bool ok = true;
  ok &= prefs.putUChar("bright", s.brightness) == sizeof(uint8_t);
  ok &= prefs.putUChar("theme", (uint8_t)s.theme) == sizeof(uint8_t);
  ok &= prefs.putUChar("accent", accentPresetClamp(s.accentColor)) == sizeof(uint8_t);
  ok &= prefs.putUChar("lang", (uint8_t)s.language) == sizeof(uint8_t);
  ok &= prefs.putUChar("language", (uint8_t)s.language) == sizeof(uint8_t);
  ok &= prefs.putBool("pixels", s.neopixelEnabled) == sizeof(bool);
  ok &= prefs.putBool("sound", s.soundEnabled) == sizeof(bool);
  ok &= prefs.putBool("autoScan", s.autoWifiScan || s.autoBleScan) == sizeof(bool);
  ok &= prefs.putUShort("touchX0", s.touchXMin) == sizeof(uint16_t);
  ok &= prefs.putUShort("touchX1", s.touchXMax) == sizeof(uint16_t);
  ok &= prefs.putUShort("touchY0", s.touchYMin) == sizeof(uint16_t);
  ok &= prefs.putUShort("touchY1", s.touchYMax) == sizeof(uint16_t);
  ok &= prefs.putUChar("settingsV", 1u) == sizeof(uint8_t);
  prefs.end();
  return ok;
}

const char* settingsBoardProfileId() {
  return TOUCH_PROFILE_ID;
}

void settingsApplyBoardTouchDefaults() {
  auto& s = g_settings;
  s.touchXMin = TOUCH_X_MIN;
  s.touchXMax = TOUCH_X_MAX;
  s.touchYMin = TOUCH_Y_MIN;
  s.touchYMax = TOUCH_Y_MAX;
}

static bool settingsTouchSavedForBoard(const StaticJsonDocument<1024>& doc) {
  JsonObjectConst touch = doc["touch"];
  if (touch.isNull()) {
    return false;
  }
  if (!touch["xMin"].is<uint16_t>() || !touch["xMax"].is<uint16_t>() ||
      !touch["yMin"].is<uint16_t>() || !touch["yMax"].is<uint16_t>()) {
    return false;
  }
  const char* savedBoard = doc["board"] | "";
  if (savedBoard[0] == '\0') {
    return true;
  }
  return strcmp(savedBoard, TOUCH_PROFILE_ID) == 0;
}

static bool touchCalibrationSane(const AppSettings& s) {
  const int xSpan = abs((int)s.touchXMax - (int)s.touchXMin);
  const int ySpan = abs((int)s.touchYMax - (int)s.touchYMin);
  return s.touchXMin <= 4095 && s.touchXMax <= 4095 &&
         s.touchYMin <= 4095 && s.touchYMax <= 4095 &&
         xSpan >= 1800 && ySpan >= 1800;
}

static bool sd_mounted = false;
static bool mountSD() {
  sd_mounted = isSDCardAvailable();
  return sd_mounted;
}

static bool ensureDir(const char* dirPath) {
  if (!mountSD()) return false;
  if (!SD.exists(dirPath)) {
    if (SD.mkdir(dirPath)) return true;

    if (dirPath && dirPath[0] == '/') {
      return SD.mkdir(dirPath + 1);
    }
    return false;
  }
  return true;
}

struct ParsedSdSettings {
  AppSettings candidate{};
  uint32_t rawHash = 0u;
  uint8_t rawNrfCount = 3u;
  bool hasBrightness = false;
  bool hasTheme = false;
  bool hasAccent = false;
  bool hasLanguage = false;
  bool hasNeopixel = false;
  bool hasSound = false;
  bool hasBgScan = false;
  bool hasNrfCount = false;
  bool hasTouch = false;
  bool touchSavedForBoard = false;
};

// Isolated in a noinline frame so StaticJsonDocument<1024> + rawBuf[768]
// (~1.8 KB) are popped off the stack immediately before any SD write runs.
static DIV_NOINLINE bool parseSdSettingsFile(const char* path,
                                             uint8_t defaultActiveNrfCount,
                                             ParsedSdSettings& out) {
  out = ParsedSdSettings{};
  File jf = SD.open(path, FILE_READ);
  if (!jf) return false;
  char rawBuf[768];
  const size_t rawLen = jf.read(reinterpret_cast<uint8_t*>(rawBuf), sizeof(rawBuf) - 1u);
  const bool tooBig = jf.available() > 0;
  jf.close();
  if (rawLen == 0 || tooBig) return false;
  rawBuf[rawLen] = '\0';

  // Compute raw byte hash BEFORE deserializeJson (and pass const char* so
  // ArduinoJson never mutates rawBuf in-place via zero-copy mode!).
  out.rawHash = computeRawBytesHash(rawBuf, rawLen);
  StaticJsonDocument<1024> doc;
  if (deserializeJson(doc, static_cast<const char*>(rawBuf), rawLen)) {
    out.rawHash = 0u;
    return false;
  }

  AppSettings& sdCandidate = out.candidate;
  sdCandidate.touchXMin = TOUCH_X_MIN;
  sdCandidate.touchXMax = TOUCH_X_MAX;
  sdCandidate.touchYMin = TOUCH_Y_MIN;
  sdCandidate.touchYMax = TOUCH_Y_MAX;
  sdCandidate.activeNrfCount = defaultActiveNrfCount;

  out.hasBrightness = doc.containsKey("brightness");
  out.hasTheme      = doc.containsKey("theme");
  out.hasAccent     = doc.containsKey("accentColor");
  out.hasLanguage   = doc.containsKey("language");
  out.hasNeopixel   = doc.containsKey("neopixelEnabled");
  out.hasSound      = doc.containsKey("soundEnabled");
  out.hasBgScan     = doc.containsKey("backgroundScanOptIn") ||
                      doc.containsKey("autoWifiScan") ||
                      doc.containsKey("autoBleScan");
  out.hasNrfCount   = doc.containsKey("activeNrfCount");
  out.rawNrfCount   = activeNrfCountClamp(doc["activeNrfCount"] | defaultActiveNrfCount);
  out.hasTouch      = doc.containsKey("touch");

  sdCandidate.brightness = doc["brightness"] | sdCandidate.brightness;
  sdCandidate.theme = (Theme)constrain((int)(doc["theme"] | (uint8_t)sdCandidate.theme), 0, 1);
  sdCandidate.accentColor = accentPresetClamp(doc["accentColor"] | sdCandidate.accentColor);
  if (out.hasLanguage) {
    sdCandidate.language = (UiLanguage)constrain((int)(doc["language"] | 0),
                                                 0, (int)UI_LANGUAGE_COUNT - 1);
  }
  sdCandidate.neopixelEnabled = doc["neopixelEnabled"] | sdCandidate.neopixelEnabled;
  sdCandidate.soundEnabled    = doc["soundEnabled"]    | sdCandidate.soundEnabled;

  // Old settings files enabled background scans by default. Require an
  // explicit opt-in marker written by this stable build.
  const bool backgroundOptIn = doc["backgroundScanOptIn"] | false;
  sdCandidate.autoWifiScan = backgroundOptIn && (doc["autoWifiScan"] | false);
  sdCandidate.autoBleScan  = backgroundOptIn && (doc["autoBleScan"] | false);
  if (sdCandidate.autoWifiScan != sdCandidate.autoBleScan) {
    const bool en = (sdCandidate.autoWifiScan || sdCandidate.autoBleScan);
    sdCandidate.autoWifiScan = en;
    sdCandidate.autoBleScan  = en;
  }

  out.touchSavedForBoard = settingsTouchSavedForBoard(doc);
  if (out.touchSavedForBoard) {
    JsonObjectConst touch = doc["touch"];
    sdCandidate.touchXMin = touch["xMin"] | sdCandidate.touchXMin;
    sdCandidate.touchXMax = touch["xMax"] | sdCandidate.touchXMax;
    sdCandidate.touchYMin = touch["yMin"] | sdCandidate.touchYMin;
    sdCandidate.touchYMax = touch["yMax"] | sdCandidate.touchYMax;
    if (!touchCalibrationSane(sdCandidate)) {
      Serial.printf("[touch] rejected invalid calibration X=%u..%u Y=%u..%u\n",
                    sdCandidate.touchXMin, sdCandidate.touchXMax,
                    sdCandidate.touchYMin, sdCandidate.touchYMax);
      sdCandidate.touchXMin = TOUCH_X_MIN;
      sdCandidate.touchXMax = TOUCH_X_MAX;
      sdCandidate.touchYMin = TOUCH_Y_MIN;
      sdCandidate.touchYMax = TOUCH_Y_MAX;
    }
  }
  return true;
}

// Isolated in a noinline frame so StaticJsonDocument<1024> (~1 KB) is popped
// off the stack before FatFS / SPI file writes execute (keeping total stack
// depth in settingsSaveDetailed under ~1.9 KB instead of ~2.8 KB).
static DIV_NOINLINE size_t serializeSettingsJson(const AppSettings& s,
                                                 char* jsonBuf,
                                                 size_t jsonCap) {
  if (!jsonBuf || jsonCap < 256u) return 0u;
  StaticJsonDocument<1024> doc;
  doc["board"]           = TOUCH_PROFILE_ID;
  doc["brightness"]      = s.brightness;
  doc["theme"]           = (uint8_t)s.theme;
  doc["accentColor"]     = s.accentColor;
  doc["language"]        = (uint8_t)s.language;
  doc["neopixelEnabled"] = s.neopixelEnabled;
  doc["soundEnabled"]    = s.soundEnabled;

  doc["autoWifiScan"]    = s.autoWifiScan;
  doc["autoBleScan"]     = s.autoBleScan;
  doc["backgroundScanOptIn"] = (s.autoWifiScan || s.autoBleScan);
  doc["activeNrfCount"]  = activeNrfCountClamp(s.activeNrfCount);

  JsonObject t = doc.createNestedObject("touch");
  t["xMin"] = s.touchXMin;
  t["xMax"] = s.touchXMax;
  t["yMin"] = s.touchYMin;
  t["yMax"] = s.touchYMax;

  const size_t n = serializeJson(doc, jsonBuf, jsonCap);
  if (n == 0u || n >= jsonCap - 1u) return 0u;
  return n;
}

// Atomically writes g_settings to /config/settings.json (removing stale .bak),
// verifies exact read-back hash on SD, and updates sdHash in NVS. Caller must
// hold SdFileIoGuard and have SD mounted. Does NOT call restoreSdAfterSharedSpi()
// so it is safe during boot (settingsLoad) as well as runtime saves.
static DIV_NOINLINE bool settingsWriteSdMirrorLocked() {
  if (!ensureDir("/config")) {
    sd_mounted = false;
    if (!ensureDir("/config")) {
      Serial.println("[settings] SD mirror failed: directory unavailable");
      return false;
    }
  }

  char buf[768];
  const size_t jsonLen = serializeSettingsJson(g_settings, buf, sizeof(buf));
  if (jsonLen == 0u) {
    return false;
  }
  const uint32_t expectedRawHash = computeRawBytesHash(buf, jsonLen);

  constexpr const char* kTmp = "/config/settings.tmp";
  constexpr const char* kBak = "/config/settings.bak";
  if (!SdAtomic::writeBufferAtomic<fs::SDFS, File>(
          SD, SETTINGS_PATH, kTmp, kBak, buf, jsonLen, false)) {
    return false;
  }

  // Mandatory read-back verification (reusing buf to save 768 B of stack)
  // before recording sdHash in NVS so a full or faulty SD card can NEVER
  // update sdHash to a value not actually stored on SD!
  File vf = SD.open(SETTINGS_PATH, FILE_READ);
  if (!vf) return false;
  const size_t verifyLen = vf.read(reinterpret_cast<uint8_t*>(buf), sizeof(buf));
  vf.close();
  if (verifyLen != jsonLen || computeRawBytesHash(buf, verifyLen) != expectedRawHash) {
    return false;
  }

  Preferences prefs;
  if (!prefs.begin("mk-signal", false)) {
    return false;
  }
  const bool hashSaved = prefs.putULong("sdHash", expectedRawHash) == sizeof(uint32_t);
  prefs.end();
  return hashSaved;
}

bool settingsLoad() {
  settingsApplyBoardTouchDefaults();
  // NRF Tuning is stored independently in internal NVS so changing 2/ALL
  // never needs to access the shared SD/radio SPI bus. Keep the JSON field as
  // a migration fallback for installations that predate this separation.
  const bool nrfLoadedFromNvs = nrfLoadActiveRadioSelection();
  const bool settingsLoadedFromNvs = settingsLoadNvsSnapshot();
  sdRetryMount();
  SdFileIoGuard io(1500);
  if (!io.locked()) return settingsLoadedFromNvs;
  // initSDCard() already mounted and validated the card immediately before
  // settingsLoad() during boot. Calling restoreSdAfterSharedSpi() here used
  // SPI.end() under that live FatFS mount, so the first mount reported OK and
  // the very next settings read poisoned diskio with no-token/select errors.
  // mountSD() preserves a healthy binding and performs recovery itself when
  // the first mount really failed.
  if (!mountSD()) {
    Serial.printf("[touch] source=factory board=%s X=%u..%u Y=%u..%u (SD unavailable)\n",
                  TOUCH_PROFILE_ID, g_settings.touchXMin, g_settings.touchXMax,
                  g_settings.touchYMin, g_settings.touchYMax);
    return settingsLoadedFromNvs;
  }
  // If power failed mid-swap when settings.json is absent, restore .bak -> .json,
  // but remember it came from .bak so an older backup never masquerades as a
  // brand-new external PC edit to overwrite newer valid NVS settings on Boot 1, 2, or 3!
  const bool recoveredFromBak =
      SdAtomic::recoverOrphanBackup(SD, SETTINGS_PATH, "/config/settings.bak");
  const char* sourcePath = SETTINGS_PATH;
  if (!SD.exists(sourcePath)) {
    Serial.printf("[touch] source=factory board=%s X=%u..%u Y=%u..%u (no settings file)\n",
                  TOUCH_PROFILE_ID, g_settings.touchXMin, g_settings.touchXMax,
                  g_settings.touchYMin, g_settings.touchYMax);
    return true;
  }

  ParsedSdSettings parsed{};
  bool parsedOk = parseSdSettingsFile(sourcePath, g_settings.activeNrfCount, parsed);
  // Only fall back to /config/settings.bak when internal NVS has NO valid
  // snapshot yet! If settings.json has a syntax typo from manual PC editing
  // while NVS is valid, falling back to an older .bak would see a different
  // hash and overwrite newer NVS values with stale backup settings.
  if (!parsedOk && !settingsLoadedFromNvs &&
      strcmp(sourcePath, SETTINGS_PATH) == 0 &&
      SD.exists("/config/settings.bak")) {
    if (parseSdSettingsFile("/config/settings.bak", g_settings.activeNrfCount, parsed)) {
      sourcePath = "/config/settings.bak";
      parsedOk = true;
    }
  }
  if (!parsedOk) {
    if (recoveredFromBak && settingsLoadedFromNvs) {
      settingsWriteSdMirrorLocked();
    }
    uiSetLanguage(g_settings.language);
    return settingsLoadedFromNvs;
  }

  if (!nrfLoadedFromNvs && (!recoveredFromBak || !settingsLoadedFromNvs)) {
    g_settings.activeNrfCount = activeNrfCountClamp(
        parsed.hasNrfCount ? parsed.rawNrfCount : g_settings.activeNrfCount);
    parsed.candidate.activeNrfCount = g_settings.activeNrfCount;
    nrfSaveActiveRadioSelection();
  }
  nrfApplyActiveRadioSelection();

  uint32_t lastMirroredSdHash = 0;
  {
    Preferences prefs;
    if (prefs.begin("mk-signal", true)) {
      lastMirroredSdHash = prefs.getULong("sdHash", 0u);
      prefs.end();
    }
  }

  const uint32_t rawSdFileHash = parsed.rawHash;
  const bool adoptSd = !settingsLoadedFromNvs ||
                       (!recoveredFromBak && lastMirroredSdHash != 0u &&
                        rawSdFileHash != lastMirroredSdHash);
  if (!adoptSd) {
    uiSetLanguage(g_settings.language);
    if (recoveredFromBak) {
      // Authoritative NVS won over an older recovered settings.bak: overwrite
      // settings.json with authoritative NVS (which also updates sdHash) so the
      // stale backup cannot win on the 2nd boot or confuse PC edits. If SD is
      // full/read-only so rewriting fails, record rawSdFileHash in sdHash so
      // subsequent boots still recognize the recovered file as already seen!
      if (!settingsWriteSdMirrorLocked() && rawSdFileHash != 0u) {
        Preferences prefs;
        if (prefs.begin("mk-signal", false)) {
          prefs.putULong("sdHash", rawSdFileHash);
          prefs.end();
        }
      }
    } else if (lastMirroredSdHash == 0u) {
      Preferences prefs;
      if (prefs.begin("mk-signal", false)) {
        prefs.putULong("sdHash", rawSdFileHash);
        prefs.end();
      }
    }
    Serial.printf("[touch] source=NVS board=%s X=%u..%u Y=%u..%u\n",
                  TOUCH_PROFILE_ID, g_settings.touchXMin, g_settings.touchXMax,
                  g_settings.touchYMin, g_settings.touchYMax);
  } else {
    // Only overwrite fields actually present in an externally edited JSON file
    // when NVS already existed, so editing just {"brightness": 180} on PC does
    // not reset an omitted "language" field back to English!
    const AppSettings& sdCandidate = parsed.candidate;
    if (settingsLoadedFromNvs) {
      if (parsed.hasBrightness) g_settings.brightness = sdCandidate.brightness;
      if (parsed.hasTheme) g_settings.theme = sdCandidate.theme;
      if (parsed.hasAccent) g_settings.accentColor = sdCandidate.accentColor;
      if (parsed.hasLanguage) g_settings.language = sdCandidate.language;
      if (parsed.hasNeopixel) g_settings.neopixelEnabled = sdCandidate.neopixelEnabled;
      if (parsed.hasSound) g_settings.soundEnabled = sdCandidate.soundEnabled;
      if (parsed.hasBgScan) {
        g_settings.autoWifiScan = sdCandidate.autoWifiScan;
        g_settings.autoBleScan  = sdCandidate.autoBleScan;
      }
      if (parsed.hasTouch) {
        g_settings.touchXMin = sdCandidate.touchXMin;
        g_settings.touchXMax = sdCandidate.touchXMax;
        g_settings.touchYMin = sdCandidate.touchYMin;
        g_settings.touchYMax = sdCandidate.touchYMax;
      }
    } else {
      g_settings = sdCandidate;
    }
    uiSetLanguage(g_settings.language);
    nrfApplyActiveRadioSelection();
    const bool nvsSaved = settingsSaveNvsSnapshot() && settingsSaveBootLanguage();
    if (nvsSaved) {
      Preferences prefs;
      if (prefs.begin("mk-signal", false)) {
        prefs.putULong("sdHash", rawSdFileHash);
        prefs.end();
      }
      if (strcmp(sourcePath, "/config/settings.bak") == 0) {
        settingsWriteSdMirrorLocked();
      }
    }
    Serial.printf("[touch] source=%s board=%s X=%u..%u Y=%u..%u\n",
                  parsed.touchSavedForBoard ? "SD" : "factory",
                  TOUCH_PROFILE_ID, g_settings.touchXMin, g_settings.touchXMax,
                  g_settings.touchYMin, g_settings.touchYMax);
  }
  return true;
}

SettingsSaveResult settingsSaveDetailed() {
  const bool nvsOk = settingsSaveNvsSnapshot() && settingsSaveBootLanguage();
  if (!nvsOk) {
    return SettingsSaveResult::FailedNvs;
  }
  sdRetryMount();
  SdFileIoGuard io(1500);
  if (!io.locked()) {
    Serial.println("[settings] SD mirror failed: bus busy");
    return isSDCardAvailable() ? SettingsSaveResult::SavedNvsOnlySdFailed
                               : SettingsSaveResult::SavedAll;
  }
  restoreSdAfterSharedSpi();

  // If no SD card is physically present/mounted, NVS-only save is authoritative.
  if (!isSDCardAvailable()) {
    return SettingsSaveResult::SavedAll;
  }

  return settingsWriteSdMirrorLocked() ? SettingsSaveResult::SavedAll
                                       : SettingsSaveResult::SavedNvsOnlySdFailed;
}

bool settingsSave() {
  return settingsSaveDetailed() == SettingsSaveResult::SavedAll;
}
