#include <Arduino.h>
#include "sdkconfig.h"
#include "shared.h"

#if (defined(CONFIG_IDF_TARGET_ESP32S3) || defined(BOARD_HAS_ESP32S3)) && defined(CONFIG_TINYUSB_ENABLED)
#include <USB.h>
#include <USBHIDKeyboard.h>
#include <USBHIDConsumerControl.h>
#define DIV_HAS_TINYUSB_HID 1
#else
#define DIV_HAS_TINYUSB_HID 0
#endif

#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <PCF8574.h>
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <vector>
#include "Touchscreen.h"
#include "icon.h"
#include "SettingsStore.h"
#include "utils.h"

extern PCF8574 pcf;

extern bool feature_exit_requested;

#include "LocalizedTFT.h"
extern LocalizedTFT tft;

#ifdef TFT_BLACK
#undef TFT_BLACK
#endif
#define TFT_BLACK FEATURE_BG

#ifndef FEATURE_TEXT
#define FEATURE_TEXT UI_ACCENT
#endif
#ifndef FEATURE_WHITE
#define FEATURE_WHITE UI_TEXT
#endif

#ifdef TFT_WHITE
#undef TFT_WHITE
#endif
#define TFT_WHITE UI_TEXT

#ifdef WHITE
#undef WHITE
#endif
#define WHITE FEATURE_WHITE

#ifdef DARK_GRAY
#undef DARK_GRAY
#endif
#define DARK_GRAY UI_FG

#include "DuckyLayouts.h"

namespace Ducky {

static const char* DUCKY_DIR = "/ducky";
static const char* DEV_NAME  = "ESP32S3 Ducky";

#define COL_BG     TFT_BLACK
#define COL_FG     TFT_WHITE
#define COL_ACCENT FEATURE_TEXT
#define COL_WARN   UI_WARN
#define COL_ROWSEL UI_FOCUS_BG

static const int HEADER_H    = 20;

static const int TEXT_HEADER_H = HEADER_H;
static const int FOOTER_H    = FeatureUI::FOOTER_H;
static const int BTN_H       = FeatureUI::BTN_H;
static const int BTN_GAP     = FeatureUI::GAP_X;

static const int LIST_ROW_H  = 40;

static const int LIST_ROW_GAP = 6;
static const int PADDING     = FeatureUI::PAD_X;

static const int TOOLBAR_Y      = 37;
static const int TOOLBAR_HEIGHT = HEADER_H;

static int duckyFooterReserve() {
  return featureHasTouchNavBar() ? touchNavReservedHeight() : FOOTER_H;
}

static int duckyToastTop() {
  return DISPLAY_HEIGHT - duckyFooterReserve() - 28;
}

static int duckyToastCenterY() {
  return DISPLAY_HEIGHT - duckyFooterReserve() - 24;
}

static bool sd_mounted = false;
static bool ui_inited  = false;
static bool ui_busy    = false;
static bool needsRedraw = false;

static bool ducky_active = false;

struct EdgeBtn {
  uint8_t pin;
  bool last;
  uint32_t tLast;
  EdgeBtn(): pin(0), last(true), tLast(0) {}
  explicit EdgeBtn(uint8_t p): pin(p), last(true), tLast(0) {}
};

static EdgeBtn ebUp{BTN_UP}, ebDown{BTN_DOWN}, ebLeft{BTN_LEFT}, ebRight{BTN_RIGHT}, ebSelect{BTN_SELECT};

static bool uiDrawn = false;
static unsigned long lastAnimationTime = 0;
static int animationState = 0;
static int activeIcon = -1;

static const int ICON_NUM = 2;
static int iconX[ICON_NUM] = {210, 10};
static int iconY = 20;

static const unsigned char* icons[ICON_NUM] = {
    bitmap_icon_list,
    bitmap_icon_go_back
};

static const int ICON_SIZE = 16;

static bool pcfPressedEdge(EdgeBtn& eb, uint16_t debounceMs=40) {
  bool cur = isButtonPressed(eb.pin) ? LOW : HIGH;
  uint32_t now = millis();
  bool pressedEvent = (!cur && eb.last && (now - eb.tLast) > debounceMs);
  if (pressedEvent) eb.tLast = now;
  eb.last = cur;
  return pressedEvent;
}

static NimBLEHIDDevice*      hid = nullptr;
static NimBLECharacteristic* inputChr = nullptr;
static NimBLECharacteristic* consumerInputChr = nullptr;
static NimBLECharacteristic* outputChr = nullptr;
static volatile bool         bleConnected = false;
static volatile bool         bleSubscribed = false;
static volatile bool         bleEncrypted = false;
static volatile bool         bleAdvertising = false;
// NimBLE removes a peer from its connection vector before invoking the
// application disconnect callback.  exit() must therefore wait for this
// counter as well as getConnectedCount()==0 before stopping the host.
static volatile uint32_t     bleDisconnectEvents = 0;
static uint32_t              hidStackGeneration = 0;

static bool                  s_usbHidMode = false;
static bool                  s_usbHidStarted = false;
#if DIV_HAS_TINYUSB_HID
static USBHIDKeyboard        s_usbKbd;
static USBHIDConsumerControl s_usbConsumer;
#endif

static bool ensureUsbHidReady() {
#if DIV_HAS_TINYUSB_HID
  if (!s_usbHidStarted) {
    s_usbKbd.begin();
    s_usbConsumer.begin();
    USB.begin();
    s_usbHidStarted = true;
    delay(25);
  }
  return true;
#else
  return false;
#endif
}

static bool duckyReady() {
  if (s_usbHidMode) {
    return s_usbHidStarted;
  }
  return bleConnected && bleSubscribed && inputChr != nullptr;
}

struct ScriptItem { String path, name, desc; uint32_t size = 0; };
static std::vector<ScriptItem> items;
static int  sel = 0;

enum class Page { List, Details, Settings };
static Page page = Page::List;

static void duckyUpdateNavLabels() {
  if (!featureHasTouchNavBar()) {
    return;
  }
  if (page == Page::List) {
    // Match the physical D-pad: UP/DOWN always navigate the script list.
    // Reload remains available on RIGHT and SELECT opens the highlighted item.
    setTouchNavLabels("Exit", "Next", "Open", "Prev", "Reload");
  } else if (page == Page::Details) {
    setTouchNavLabels("Back", "Delete", "Run", "List", "Run");
  } else if (page == Page::Settings) {
    setTouchNavLabels("Back", "Next", "Use", "Prev", "Next");
  }
  redrawTouchButtonBar();
}

enum class Dialog { None, ConfirmDelete };
static Dialog dialog = Dialog::None;

static uint32_t defaultDelay = 0;
static String   lastError;

static String trimCR(const String& s) {
  String x = s; if (x.endsWith("\r")) x.remove(x.length() - 1); return x;
}
static void clampSel() {
  int last = (int)items.size() - 1; if (last < 0) last = 0;
  if (sel > last) sel = last; if (sel < 0) sel = 0;
}
static String fitText(const String& s, int pixWidth, int font = 2) {
  String out = s;
  while (tft.textWidth(out, font) > pixWidth && out.length() > 1) {
    out.remove(out.length() - 1);
  }
  if (out.length() < s.length() && pixWidth >= tft.textWidth("…", font) + 4) out += "…";
  return out;
}

static int wrapLineNoEllipsis(const String& s, int pixWidth, int font, String& outLine) {
  if (s.length() == 0) { outLine = ""; return 0; }

  int nl = s.indexOf('\n');
  if (nl >= 0) {
    String pre = s.substring(0, nl);
    if (tft.textWidth(pre, font) <= pixWidth) {
      outLine = pre;
      outLine.trim();
      return nl + 1;
    }
  }

  int best = 0;
  int len = (int)s.length();
  for (int i = 1; i <= len; i++) {
    String sub = s.substring(0, i);
    if (tft.textWidth(sub, font) <= pixWidth) best = i;
    else break;
  }
  if (best <= 0) best = 1;

  int breakAt = best;
  int lastSpace = -1;
  for (int i = best - 1; i >= 0; i--) {
    if (s[i] == ' ') { lastSpace = i; break; }
  }
  if (lastSpace > 0) {
    const int tail = best - lastSpace;

    if (tail <= 12) breakAt = lastSpace;
  }
  if (breakAt <= 0) breakAt = best;

  outLine = s.substring(0, breakAt);
  outLine.trim();
  return breakAt;
}

struct Tap {
  bool has = false;
  int  x = 0, y = 0;
  unsigned long time = 0;
};

static bool touching = false;
static uint32_t touchDownMs = 0;
static int lastX = 0, lastY = 0;
static const uint32_t TOUCH_DEBOUNCE_MS = 120;

static Tap readTap() {
  Tap t{};
  int x, y;
  bool now = readTouchXY(x, y);
  uint32_t ms = millis();

  if (!touching && now) {
    touching = true; touchDownMs = ms; lastX = x; lastY = y;
  } else if (touching && now) {
    lastX = x; lastY = y;
  } else if (touching && !now) {
    touching = false;
    if (ms - touchDownMs >= 20 && ms - touchDownMs <= 800) {
      t.has = true; t.x = lastX; t.y = lastY; t.time = ms;
    }
  }
  return t;
}

// Track the logical script row instead of raw screen coordinates.  The first
// tap redraws the selection and that redraw can exceed the old 300 ms window;
// it also shifts a scrolling list, making coordinate-only matching unreliable.
static int lastScriptTapIndex = -1;
static uint32_t lastScriptTapTime = 0;
static int lastScriptTapX = 0;
static int lastScriptTapY = 0;
static const uint32_t SCRIPT_DOUBLE_TAP_MS = 700;

static int registerScriptRowTap(int index, const Tap& tap) {
  if (!tap.has || index < 0) return -1;
  const uint32_t elapsed = (uint32_t)(tap.time - lastScriptTapTime);
  const int distance = abs(tap.x - lastScriptTapX) + abs(tap.y - lastScriptTapY);
  // A selection redraw may recenter the visible list between both releases.
  // Accept either the same logical item or the same physical double-tap area,
  // and always execute the item selected by the first tap.
  const bool isDouble = lastScriptTapIndex >= 0 &&
      elapsed <= SCRIPT_DOUBLE_TAP_MS &&
      (lastScriptTapIndex == index || distance <= 70);
  if (isDouble) {
    const int target = lastScriptTapIndex;
    // Consume the gesture so a third tap starts a fresh pair.
    lastScriptTapIndex = -1;
    lastScriptTapTime = 0;
    return target;
  } else {
    lastScriptTapIndex = index;
    lastScriptTapTime = tap.time;
    lastScriptTapX = tap.x;
    lastScriptTapY = tap.y;
  }
  return -1;
}

static bool execFile(const String& path);
static void drawListPage(bool forceReload = false);
static void updateListSelection(int newSel);
static void drawDetailsPage();
static void drawSettingsPage();

static void drawIconHeader() {
    if (!uiDrawn) {
        tft.drawFastHLine(0, 19, 240, UI_LINE);
        tft.fillRect(0, 20, 240, 20, DARK_GRAY);

        for (int i = 0; i < ICON_NUM; i++) {
            if (icons[i] != NULL) {
                drawToolbarIcon(iconX[i], iconY, icons[i], TFT_WHITE);
            }
        }
        tft.drawFastHLine(0, 40, 240, UI_LINE);
        uiDrawn = true;
    }
}

static void handleIconTouch(int x, int y) {

    const int y0 = iconY - 4;
    const int y1 = iconY + ICON_SIZE + 4;
    if (y >= y0 && y <= y1) {
        for (int i = 0; i < ICON_NUM; i++) {
            const int x0 = iconX[i] - 6;
            const int x1 = iconX[i] + ICON_SIZE + 6;
            if (x >= x0 && x <= x1) {
                if (icons[i] != NULL && animationState == 0) {

                    if (i == 1) {
                        feature_exit_requested = true;
                        break;
                    }

                    if (i == 0) {
                        if (page != Page::Settings) {
                            page = Page::Settings;
                            drawSettingsPage();
                        } else {
                            page = Page::List;
                            drawListPage();
                        }

                        drawToolbarIcon(iconX[i], iconY, icons[i], TFT_BLACK);
                        animationState = 1;
                        activeIcon = i;
                        lastAnimationTime = millis();
                    }
                }
                break;
            }
        }
    }
}

static void updateIconAnimation() {
    if (animationState > 0 && millis() - lastAnimationTime >= TOOLBAR_ANIMATION_MS) {
        if (animationState == 1) {
            drawToolbarIcon(iconX[activeIcon], iconY, icons[activeIcon], TFT_WHITE);
            animationState = 2;
        } else if (animationState == 2) {
            animationState = 0;
            activeIcon = -1;
        }
        lastAnimationTime = millis();
    }
}

static bool mountSD() {
  sd_mounted = isSDCardAvailable();
  return sd_mounted;
}
static bool ensureDuckyDir() {
  SdFileIoGuard io(1500);
  if (!io.locked()) return false;
  if (!mountSD()) return false;
  if (!SD.exists(DUCKY_DIR)) return SD.mkdir(DUCKY_DIR);
  return true;
}

static void parseMeta(File& f, ScriptItem& it) {
  it.desc = "";
  f.seek(0);
  for (int i = 0; i < 10 && f.available(); ++i) {
    String line = trimCR(f.readStringUntil('\n'));
    if (!line.startsWith("REM")) continue;
    String body = line.substring(3); body.trim();
    if (body.startsWith("Name:"))        { it.name = body.substring(5); it.name.trim(); }
    else if (body.startsWith("Description:")) { it.desc = body.substring(12); it.desc.trim(); }
  }
  if (!it.name.length()) {
    String fn = it.path.substring(it.path.lastIndexOf('/') + 1);
    int dot = fn.lastIndexOf('.'); if (dot > 0) fn.remove(dot);
    it.name = fn;
  }
}
static void reloadList() {
  SdFileIoGuard io(1500);
  if (!io.locked()) return;
  items.clear();
  if (!ensureDuckyDir()) return;
  File d = SD.open(DUCKY_DIR); if (!d) return;
  for (;;) {
    File f = d.openNextFile(); if (!f) break;
    if (f.isDirectory()) { f.close(); continue; }
    String p = String(DUCKY_DIR) + "/" + f.name();
    String ext = p.substring(p.lastIndexOf('.') + 1); ext.toLowerCase();
    if (!(ext == "duck" || ext == "txt")) { f.close(); continue; }
    ScriptItem it; it.path = p; it.size = f.size();
    parseMeta(f, it);
    items.push_back(it);
    f.close();
  }
  d.close();
  clampSel();
}

struct __attribute__((packed)) KbdReport { uint8_t modifiers; uint8_t reserved; uint8_t keys[6]; };
struct __attribute__((packed)) ConsumerReport { uint16_t usage; };

static KeyboardLayout selectedLayout = KeyboardLayout::US;
static KeyboardLayout activeLayout = KeyboardLayout::US;
static KeyStroke customLayout[95];
static bool customLayoutLoaded = false;

static bool parseLayoutCode(String code, KeyboardLayout& layout) {
  return parseLayoutCodeRaw(code.c_str(), layout);
}

static KeyboardLayout defaultLayoutForUiLanguage() {
  return defaultLayoutForLanguage(settings().language);
}

static void loadKeyboardLayoutPreference() {
  Preferences prefs;
  uint8_t saved = 0xFF;
  String savedCode;
  if (prefs.begin("mk-signal", true)) {
    savedCode = prefs.getString("duckyCode", "");
    saved = prefs.getUChar("duckyLayout", 0xFF);
    prefs.end();
  }
  KeyboardLayout parsed = KeyboardLayout::US;
  if (savedCode.length() > 0 && parseLayoutCode(savedCode, parsed)) {
    selectedLayout = parsed;
  } else if (saved < (uint8_t)KeyboardLayout::Count) {
    selectedLayout = (KeyboardLayout)saved;
  } else {
    selectedLayout = defaultLayoutForUiLanguage();
  }
  if (selectedLayout == KeyboardLayout::Custom && !customLayoutLoaded) {
    selectedLayout = defaultLayoutForUiLanguage();
  }
  activeLayout = selectedLayout;
}

static void saveKeyboardLayoutPreference() {
  Preferences prefs;
  if (!prefs.begin("mk-signal", false)) return;
  prefs.putUChar("duckyLayout", (uint8_t)selectedLayout);
  prefs.putString("duckyCode", layoutCode(selectedLayout));
  prefs.end();
}

class ServerCB : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*) override {
    bleConnected = true;
    bleSubscribed = false;
    bleEncrypted = false;
    bleAdvertising = false;
    Serial.println(F("[ducky] BLE host connected; waiting for HID subscription"));
  }
  void onConnect(NimBLEServer* server, ble_gap_conn_desc* desc) override {
    if (server && desc) {
      server->updateConnParams(desc->conn_handle, 6, 12, 0, 300);
      Serial.printf("[ducky] peer=%s handle=%u\n",
                    NimBLEAddress(desc->peer_ota_addr).toString().c_str(),
                    (unsigned)desc->conn_handle);
    }
  }
  void onDisconnect(NimBLEServer*) override {
    bleConnected = false;
    bleSubscribed = false;
    bleEncrypted = false;

    if (ducky_active) {
      bleAdvertising = NimBLEDevice::startAdvertising();
      Serial.printf("[ducky] disconnected; advertising restart=%s\n",
                    bleAdvertising ? "OK" : "FAILED");
    }
    ++bleDisconnectEvents;
  }
  void onAuthenticationComplete(ble_gap_conn_desc* desc) override {
    bleEncrypted = desc && desc->sec_state.encrypted;
    Serial.printf("[ducky] pairing encrypted=%u authenticated=%u bonded=%u\n",
                  bleEncrypted ? 1u : 0u,
                  desc ? (unsigned)desc->sec_state.authenticated : 0u,
                  desc ? (unsigned)desc->sec_state.bonded : 0u);
    if (desc && !bleEncrypted) {
      NimBLEServer* server = NimBLEDevice::getServer();
      if (server) server->disconnect(desc->conn_handle);
    }
  }
};

class InputCB : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic*, ble_gap_conn_desc* desc,
                   uint16_t subValue) override {
    bleSubscribed = (subValue & 0x0001u) != 0;
    Serial.printf("[ducky] HID notifications=%s handle=%u\n",
                  bleSubscribed ? "ON" : "OFF",
                  desc ? (unsigned)desc->conn_handle : 0u);
  }
};

class OutputCB : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c) override { (void)c; }
};

static ServerCB s_serverCallbacks;
static InputCB s_inputCallbacks;
static OutputCB s_outputCallbacks;

static void dispatchKbdReport(const KbdReport& rpt) {
  if (s_usbHidMode) {
#if DIV_HAS_TINYUSB_HID
    if (s_usbHidStarted) {
      s_usbKbd.sendReport((KeyReport*)&rpt);
    }
#endif
    return;
  }
  if (inputChr) {
    inputChr->setValue((uint8_t*)&rpt, sizeof(rpt));
    inputChr->notify();
  }
}

static void sendKey(uint8_t usage, uint8_t mods = 0, uint16_t downMs = 10) {
  if (!duckyReady()) return;
  KbdReport idle{};
  dispatchKbdReport(idle); delay(3);
  KbdReport rpt{}; rpt.modifiers = mods; rpt.keys[0]=usage;
  dispatchKbdReport(rpt); delay(downMs);
  dispatchKbdReport(idle); delay(5);
}

static KeyStroke keyForLayout(char c, KeyboardLayout layout) {
  const UnicodeKeySeq seq =
      asciiSeqForLayout(c, layout, customLayout, customLayoutLoaded);
  return KeyStroke(seq.usage, seq.mods);
}

static void sendUnicodeSeq(const UnicodeKeySeq& seq, uint16_t charDown = 10) {
  if (seq.deadUsage) {
    sendKey(seq.deadUsage, seq.deadMods, charDown);
  }
  if (seq.usage) {
    sendKey(seq.usage, seq.mods, charDown);
  }
}

static void typeUTF8(const String& s, uint16_t charDown = 10) {
  const char* p = s.c_str();
  while (*p) {
    const uint32_t cp = nextDuckyUtf8(p);
    if (cp == 0) break;
    const UnicodeKeySeq seq =
        unicodeSeqForLayout(cp, activeLayout, customLayout, customLayoutLoaded);
    sendUnicodeSeq(seq, charDown);
  }
}

static bool loadCustomKeyboardLayout() {
  customLayoutLoaded = false;
  for (uint8_t c=0x20; c<=0x7E; ++c) customLayout[c-0x20]=usKeyFromChar((char)c);
  if (!sd_mounted || !SD.exists("/ducky/layout.kmap")) return false;
  File f=SD.open("/ducky/layout.kmap",FILE_READ);
  if(!f) return false;
  uint16_t mapped=0;
  while(f.available()){
    String line=trimCR(f.readStringUntil('\n')); line.trim();
    if(!line.length() || line.startsWith("#") || line.startsWith("REM")) continue;
    int eq=line.indexOf('='); int comma=line.indexOf(',',eq+1);
    if(eq<=0 || comma<=eq) continue;
    String charHex=line.substring(0,eq); String usageHex=line.substring(eq+1,comma);
    String modsHex=line.substring(comma+1);
    charHex.trim(); usageHex.trim(); modsHex.trim();
    const uint32_t ch=strtoul(charHex.c_str(),nullptr,16);
    const uint32_t usage=strtoul(usageHex.c_str(),nullptr,16);
    const uint32_t mods=strtoul(modsHex.c_str(),nullptr,16);
    if(ch<0x20 || ch>0x7E || usage>0x73 || mods>0xFF) continue;
    customLayout[ch-0x20]={(uint8_t)usage,(uint8_t)mods};
    ++mapped;
  }
  f.close();
  customLayoutLoaded=mapped>0;
  Serial.printf("[ducky] custom keyboard layout entries=%u\n",(unsigned)mapped);
  return customLayoutLoaded;
}

static bool resolveKeyWord(const String& kw, uint8_t& usage, uint8_t& mods) {
  String k=kw; k.toUpperCase(); usage=0; mods=0;
  if (k=="ENTER"||k=="RETURN") usage=KEY_ENTER;
  else if (k=="ESC"||k=="ESCAPE") usage=KEY_ESC;
  else if (k=="TAB") usage=KEY_TAB;
  else if (k=="SPACE") usage=KEY_SPACE;
  else if (k=="BACKSPACE") usage=KEY_BACKSPACE;
  else if (k=="DELETE"||k=="DEL") usage=KEY_DELETE;
  else if (k=="INSERT"||k=="INS") usage=KEY_INSERT;
  else if (k=="PRINTSCREEN"||k=="PRTSC"||k=="PRINT_SCREEN") usage=KEY_PRINTSCREEN;
  else if (k=="PAUSE"||k=="BREAK") usage=KEY_PAUSE;
  else if (k=="MENU"||k=="APP"||k=="APPLICATION") usage=KEY_APP;
  else if (k=="CAPSLOCK"||k=="CAPS_LOCK") usage=KEY_CAPSLOCK;
  else if (k=="NUMLOCK"||k=="NUM_LOCK") usage=KEY_NUMLOCK;
  else if (k=="SCROLLLOCK"||k=="SCROLL_LOCK") usage=KEY_SCROLLLOCK;
  else if (k=="UP"||k=="UPARROW") usage=KEY_UP;
  else if (k=="DOWN"||k=="DOWNARROW") usage=KEY_DOWN;
  else if (k=="LEFT"||k=="LEFTARROW") usage=KEY_LEFT;
  else if (k=="RIGHT"||k=="RIGHTARROW") usage=KEY_RIGHT;
  else if (k=="HOME") usage=KEY_HOME;
  else if (k=="END") usage=KEY_END;
  else if (k=="PGUP"||k=="PAGEUP") usage=KEY_PAGEUP;
  else if (k=="PGDN"||k=="PAGEDOWN") usage=KEY_PAGEDOWN;
  else if (k=="KP_SLASH") usage=KEY_KP_SLASH;
  else if (k=="KP_ASTERISK") usage=KEY_KP_ASTERISK;
  else if (k=="KP_MINUS") usage=KEY_KP_MINUS;
  else if (k=="KP_PLUS") usage=KEY_KP_PLUS;
  else if (k=="KP_ENTER") usage=KEY_KP_ENTER;
  else if (k=="KP_DOT"||k=="KP_DECIMAL") usage=KEY_KP_DOT;
  else if (k=="KP_EQUAL"||k=="KP_EQUALS") usage=KEY_KP_EQUAL;
  else if (k.startsWith("KP_") && k.length()==4 && isDigit(k[3])) {
    int n=k.substring(3).toInt(); usage=(n==0)?KEY_KP_0:(KEY_KP_1+(n-1));
  }
  else if (k.startsWith("F")) {
    int n=k.substring(1).toInt();
    if(n>=1&&n<=12) usage = KEY_F1+(n-1);
    else if(n>=13&&n<=24) usage = KEY_F13+(n-13);
  }
  if (usage) return true;
  if (k.length()==1){
    char c=k[0];
    // A key name inside a shortcut describes the physical key, not a typed
    // character.  COMMAND Q must therefore be GUI+Q, never GUI+SHIFT+Q.
    if(c>='A' && c<='Z') { usage=KEY_A+(c-'A'); return true; }
    KeyStroke stroke=keyForLayout(c,activeLayout);
    if(stroke.usage){usage=stroke.usage; mods=stroke.mods; return true;}
  }
  return false;
}
static bool modifierFromToken(const String& token, uint8_t& modifier) {
  String t=token; t.toUpperCase(); modifier=0;
  if(t=="CTRL"||t=="CONTROL") modifier=MOD_CTRL;
  else if(t=="SHIFT") modifier=MOD_SHIFT;
  else if(t=="ALT"||t=="OPTION"||t=="OPT"||t=="OPTIOM") modifier=MOD_ALT;
  else if(t=="GUI"||t=="WIN"||t=="WINDOWS"||t=="CMD"||t=="COMMAND") modifier=MOD_GUI;
  else if(t=="RCTRL"||t=="RCONTROL") modifier=MOD_RCTRL;
  else if(t=="RSHIFT") modifier=MOD_RSHIFT;
  else if(t=="RALT"||t=="ROPTION") modifier=MOD_RALT;
  else if(t=="RGUI"||t=="RWINDOWS"||t=="RWIN"||t=="RCMD"||t=="RCOMMAND") modifier=MOD_RGUI;
  return modifier != 0;
}
static bool resolveConsumerWord(const String& kw, uint16_t& usage) {
  String k=kw; k.toUpperCase(); usage=0;
  if(k=="MK_VOLUP"||k=="VOLUMEUP"||k=="VOLUME_UP") usage=0x00E9;
  else if(k=="MK_VOLDOWN"||k=="VOLUMEDOWN"||k=="VOLUME_DOWN") usage=0x00EA;
  else if(k=="MK_MUTE"||k=="MUTE") usage=0x00E2;
  else if(k=="MK_PREV"||k=="MEDIA_PREV") usage=0x00B6;
  else if(k=="MK_NEXT"||k=="MEDIA_NEXT") usage=0x00B5;
  else if(k=="MK_PP"||k=="MEDIA_PLAY_PAUSE"||k=="PLAY_PAUSE") usage=0x00CD;
  else if(k=="MK_STOP"||k=="MEDIA_STOP") usage=0x00B7;
  return usage != 0;
}
static void pressChord(const uint8_t* usages, size_t usageCount, uint8_t mods, uint16_t downMs=50){
  if(!duckyReady()) return;
  KbdReport idle{}; dispatchKbdReport(idle); delay(3);
  KbdReport rpt{}; rpt.modifiers=mods;
  const size_t count = usageCount > sizeof(rpt.keys) ? sizeof(rpt.keys) : usageCount;
  for(size_t i=0; i<count; ++i) rpt.keys[i]=usages[i];
  dispatchKbdReport(rpt); delay(downMs);
  dispatchKbdReport(idle); delay(5);
}
static void pressCombo(uint8_t usage, uint8_t mods, uint16_t downMs=50){
  pressChord(&usage,1,mods,downMs);
}
static void pressModifiers(uint8_t mods, uint16_t downMs=50){
  if(!duckyReady()) return;
  KbdReport idle{}; dispatchKbdReport(idle); delay(3);
  KbdReport rpt{}; rpt.modifiers=mods;
  dispatchKbdReport(rpt); delay(downMs);
  dispatchKbdReport(idle); delay(5);
}
static void sendConsumer(uint16_t usage, uint16_t downMs=50){
  if(!duckyReady()) return;
  if(s_usbHidMode) {
#if DIV_HAS_TINYUSB_HID
    if(s_usbHidStarted) {
      s_usbConsumer.press(usage); delay(downMs); s_usbConsumer.release(); delay(5);
    }
#endif
    return;
  }
  if(!consumerInputChr) return;
  ConsumerReport rpt{usage};
  consumerInputChr->setValue((uint8_t*)&rpt,sizeof(rpt)); consumerInputChr->notify(); delay(downMs);
  ConsumerReport idle{0};
  consumerInputChr->setValue((uint8_t*)&idle,sizeof(idle)); consumerInputChr->notify(); delay(5);
}
static void tokenize(const String& line, std::vector<String>& out){
  out.clear(); String tmp;
  for(size_t i=0;i<line.length();++i){
    char c=line[i];
    if(c==' '||c=='\t'){ if(tmp.length()){out.push_back(tmp); tmp="";} }
    else tmp+=c;
  }
  if(tmp.length()) out.push_back(tmp);
}
static bool parseUnsignedArg(const std::vector<String>& tok, uint32_t& value){
  if(tok.size()!=2 || !tok[1].length()) return false;
  uint64_t parsed=0;
  for(size_t i=0;i<tok[1].length();++i){
    if(!isDigit(tok[1][i])) return false;
    parsed=parsed*10u+(uint8_t)(tok[1][i]-'0');
    if(parsed>600000u) parsed=600000u;
  }
  value=(uint32_t)parsed;
  return true;
}
static bool execLine(const String& raw, uint32_t& interDelay, String& err,
                     String& previousCommand, bool repeated, bool& didExecute){
  didExecute=false;
  String line=raw; line.trim(); if(!line.length()) return true;
  if(line.startsWith("REM")) return true;

  std::vector<String> tok; tokenize(line,tok);
  if(tok.empty()) return true;

  String cmd=tok[0]; String rest=line.substring(cmd.length()); rest.trim();
  String ucmd=cmd; ucmd.toUpperCase();

  if(ucmd=="REPEAT"){
    if(repeated){ err="Nested REPEAT is not allowed"; return false; }
    uint32_t count=0;
    if(!parseUnsignedArg(tok,count)){ err="REPEAT requires one numeric count"; return false; }
    if(!previousCommand.length()){ err="REPEAT has no previous command"; return false; }
    const String replay=previousCommand;
    while(count--){
      bool replayExecuted=false;
      if(!execLine(replay,interDelay,err,previousCommand,true,replayExecuted)) return false;
      if(replayExecuted && defaultDelay) delay(defaultDelay);
    }
    return true;
  }
  if(ucmd=="DELAY"){
    uint32_t value=0; if(!parseUnsignedArg(tok,value)){err="DELAY requires one numeric value";return false;}
    interDelay=value; delay(interDelay); didExecute=true; if(!repeated) previousCommand=line; return true;
  }
  if(ucmd=="DEFAULT_DELAY"||ucmd=="DEFAULTDELAY"){
    uint32_t value=0; if(!parseUnsignedArg(tok,value)){err="DEFAULT_DELAY requires one numeric value";return false;}
    defaultDelay=value; return true;
  }
  if(ucmd=="DUCKY_LANG"||ucmd=="LANG"||ucmd=="KEYBOARD_LAYOUT"){
    if(tok.size()!=2){err="Keyboard layout requires one code";return false;}
    KeyboardLayout requested;
    if(!parseLayoutCode(tok[1],requested)){err=String("Unknown keyboard layout: ")+tok[1];return false;}
    if(requested==KeyboardLayout::Custom && !customLayoutLoaded){err="Custom layout.kmap not found";return false;}
    activeLayout=requested;
    return true;
  }
  if(ucmd=="WAIT_FOR"){
    uint32_t value=0; if(!parseUnsignedArg(tok,value)){err="WAIT_FOR requires one numeric value";return false;}
    delay(value); didExecute=true; if(!repeated) previousCommand=line; return true;
  }
  if(ucmd=="STRING"){ typeUTF8(rest); didExecute=true; if(!repeated) previousCommand=line; return true; }
  if(ucmd=="STRINGLN"){ typeUTF8(rest); sendKey(KEY_ENTER,0); didExecute=true; if(!repeated) previousCommand=line; return true; }

  // Parse the whole line as one HID chord.  A boot-keyboard report can carry
  // eight modifiers plus six simultaneous ordinary keys, so combinations such
  // as COMMAND OPTION M H and COMMAND CONTROL Q are sent atomically.
  uint8_t mods=0;
  uint8_t keys[6]={0,0,0,0,0,0};
  size_t keyCount=0;
  for(size_t i=0; i<tok.size(); ++i){
    uint8_t oneMod=0;
    if(modifierFromToken(tok[i],oneMod)) { mods|=oneMod; continue; }

    uint16_t consumer=0;
    if(resolveConsumerWord(tok[i],consumer)){
      if(tok.size()!=1){ err="Media keys cannot be used in a chord"; return false; }
      sendConsumer(consumer); didExecute=true; if(!repeated) previousCommand=line; return true;
    }

    uint8_t usage=0,keyMods=0;
    if(!resolveKeyWord(tok[i],usage,keyMods)){
      err=String("Unknown key: ")+tok[i]; return false;
    }
    mods|=keyMods;

    bool duplicate=false;
    for(size_t k=0; k<keyCount; ++k) if(keys[k]==usage){ duplicate=true; break; }
    if(duplicate) continue;
    if(keyCount>=sizeof(keys)){ err="Too many keys in chord (maximum 6)"; return false; }
    keys[keyCount++]=usage;
  }

  if(keyCount){
    pressChord(keys,keyCount,mods); didExecute=true; if(!repeated) previousCommand=line; return true;
  }
  if(mods){
    pressModifiers(mods); didExecute=true; if(!repeated) previousCommand=line; return true;
  }
  err=String("Unknown command: ")+cmd; return false;
}

struct ExecHistoryEntry {
  uint32_t number=0;
  String text;
};

static String executionCommandLabel(const String& raw){
  String line=raw; line.trim();
  std::vector<String> tok; tokenize(line,tok);
  if(tok.size()<2) return line;

  bool chord=true;
  for(size_t i=0; i<tok.size(); ++i){
    uint8_t modifier=0,usage=0,keyMods=0;
    if(modifierFromToken(tok[i],modifier)) continue;
    if(resolveKeyWord(tok[i],usage,keyMods)) continue;
    chord=false; break;
  }
  if(!chord) return line;

  String result;
  for(size_t i=0; i<tok.size(); ++i){
    String part=tok[i]; part.toUpperCase();
    if(result.length()) result += " + ";
    result += part;
  }
  return result;
}

static void drawExecutionFrame(const String& path, int top){
  tft.fillRect(0,top,DISPLAY_WIDTH,DISPLAY_HEIGHT-top,COL_BG);
  tft.setTextColor(COL_ACCENT,COL_BG);
  tft.drawString("LIVE EXECUTION",PADDING,top+3,2);
  tft.setTextColor(UI_DIM_TEXT,COL_BG);
  int slash=path.lastIndexOf('/');
  String name=(slash>=0)?path.substring(slash+1):path;
  tft.drawString(fitText(name,DISPLAY_WIDTH-2*PADDING,1),PADDING,top+23,1);
  tft.drawFastHLine(PADDING,top+36,DISPLAY_WIDTH-2*PADDING,UI_LINE);
  tft.setTextColor(UI_DIM_TEXT,COL_BG);
  tft.drawString("CURRENT COMMAND",PADDING,top+55,1);
  tft.drawString("RECENT ACTIVITY",PADDING,top+113,1);
}

static void drawExecutionProgress(int top, uint8_t percent, uint32_t commandNo){
  const int x=PADDING, y=top+40, w=DISPLAY_WIDTH-2*PADDING, h=8;
  tft.fillRoundRect(x,y,w,h,3,COL_ROWSEL);
  const int fill=(int)((uint32_t)(w-2)*percent/100u);
  if(fill>0) tft.fillRoundRect(x+1,y+1,fill,h-2,2,COL_ACCENT);
  tft.fillRect(DISPLAY_WIDTH-78,top+2,78,15,COL_BG);
  tft.setTextColor(COL_FG,COL_BG);
  tft.setTextDatum(TR_DATUM);
  tft.drawString(String(percent)+"%  #"+String(commandNo),DISPLAY_WIDTH-PADDING,top+3,1);
  tft.setTextDatum(TL_DATUM);
}

static void drawExecutionCurrent(int top, const String& command, const String& state, uint16_t color){
  const int x=PADDING, y=top+68, w=DISPLAY_WIDTH-2*PADDING, h=39;
  tft.fillRoundRect(x,y,w,h,6,COL_ROWSEL);
  tft.drawRoundRect(x,y,w,h,6,color);
  tft.fillRoundRect(x+5,y+7,34,24,5,color);
  tft.setTextColor(COL_BG,color);
  tft.drawCentreString(state,x+22,y+12,1);
  tft.setTextColor(COL_FG,COL_ROWSEL);
  tft.drawString(fitText(command,w-49,2),x+44,y+11,2);
}

static void drawExecutionHistory(int top, const ExecHistoryEntry* history, size_t count){
  const int x=PADDING, startY=top+127, w=DISPLAY_WIDTH-2*PADDING, rowH=23;
  tft.fillRect(x,startY,w,rowH*4,COL_BG);
  for(size_t i=0; i<count && i<4; ++i){
    const int y=startY+(int)i*rowH;
    tft.fillRoundRect(x,y,w,rowH-3,4,COL_ROWSEL);
    tft.setTextColor(UI_OK,COL_ROWSEL);
    tft.drawString(String(history[i].number),x+5,y+6,1);
    tft.setTextColor(UI_TEXT,COL_ROWSEL);
    tft.drawString(fitText(history[i].text,w-35,1),x+29,y+6,1);
  }
}

static void pushExecutionHistory(ExecHistoryEntry* history, size_t& count, uint32_t number, const String& text){
  if(count<4) ++count;
  for(size_t i=count-1; i>0; --i) history[i]=history[i-1];
  history[0].number=number;
  history[0].text=text.length()>80?text.substring(0,80):text;
}

static void drawExecutionResult(int top, const String& label, uint16_t color){
  const int y=DISPLAY_HEIGHT-25;
  tft.fillRoundRect(PADDING,y,DISPLAY_WIDTH-2*PADDING,20,5,color);
  tft.setTextColor(COL_BG,color);
  tft.drawCentreString(label,DISPLAY_WIDTH/2,y+5,1);
}

static bool anyDuckyPhysicalButtonPressed() {
  return isPhysicalButtonPressed(BTN_UP) || isPhysicalButtonPressed(BTN_DOWN) ||
         isPhysicalButtonPressed(BTN_LEFT) || isPhysicalButtonPressed(BTN_RIGHT) ||
         isPhysicalButtonPressed(BTN_SELECT);
}

static void waitForDuckyPhysicalButton(int top) {
  drawExecutionCurrent(top,"Press any physical button","WAIT",UI_WARN);
  drawExecutionResult(top,"SCRIPT PAUSED",UI_WARN);
  const int y=top+108;
  tft.fillRect(PADDING,y,DISPLAY_WIDTH-2*PADDING,18,COL_BG);
  tft.setTextColor(UI_TEXT,COL_BG);
  tft.drawCentreString("Waiting for a new button press",DISPLAY_WIDTH/2,y+4,1);

  // Audible confirmation is emitted once when the interpreter reaches the
  // wait instruction. soundBeep() honours the user's Sound setting and always
  // returns GPIO2 to input mode, which is required by the battery divider.
  soundBeep(2450, 58);
  delay(42);
  soundBeep(3150, 68);

  // Do not consume the button that launched the script.  The instruction
  // resumes only after all controls have first been released and a fresh
  // physical PCF8574 button press is observed.
  while(anyDuckyPhysicalButtonPressed()){ delay(10); yield(); }
  delay(35);
  while(!anyDuckyPhysicalButtonPressed()){ delay(10); yield(); }
  while(anyDuckyPhysicalButtonPressed()){ delay(10); yield(); }

  const uint32_t now=millis();
  ebUp.last=ebDown.last=ebLeft.last=ebRight.last=ebSelect.last=true;
  ebUp.tLast=ebDown.tLast=ebLeft.tLast=ebRight.tLast=ebSelect.tLast=now;
  drawExecutionResult(top,"SCRIPT RESUMED",UI_OK);
  delay(180);
}

static bool execFile(const String& path) {
  SdFileIoGuard io(1500);
  if (!io.locked()) { lastError="SD bus busy"; return false; }
  lastError = "";
  if (!duckyReady()) { lastError="BLE keyboard not ready"; return false; }
  if (!mountSD())    { lastError="SD not mounted";   return false; }
  File f = SD.open(path, FILE_READ); if(!f){ lastError="Open failed"; return false; }

  defaultDelay = 0; uint32_t interDelay = 0; String previousCommand;
  activeLayout=selectedLayout;

  const int execTop = TOOLBAR_Y + HEADER_H + HEADER_H + 1;
  drawExecutionFrame(path,execTop);
  drawExecutionProgress(execTop,0,0);
  drawExecutionCurrent(execTop,"Waiting for first command","READY",UI_ACCENT);

  if (duckyReady()) { KbdReport idle{}; inputChr->setValue((uint8_t*)&idle,sizeof(idle)); inputChr->notify(); delay(10); }

  ExecHistoryEntry history[4];
  size_t historyCount=0;
  uint32_t commandNo=0;
  const uint32_t fileSize=(uint32_t)f.size();

  ui_busy = true;

  while (f.available()) {
    String line = trimCR(f.readStringUntil('\n'));
    String trimmed=line; trimmed.trim();
    if(!trimmed.length() || trimmed.startsWith("REM")) { yield(); continue; }
    ++commandNo;
    const String commandLabel=executionCommandLabel(trimmed);
    const uint8_t beforePct=fileSize?(uint8_t)(((uint64_t)f.position()*100u)/fileSize):0;
    drawExecutionProgress(execTop,beforePct,commandNo);
    drawExecutionCurrent(execTop,commandLabel,"RUN",COL_ACCENT);

    String upperCommand=trimmed; upperCommand.toUpperCase();
    if(upperCommand=="WAIT_FOR_BUTTON_PRESS" || upperCommand=="WAIT_FOR_BUTTON" ||
       upperCommand=="WAIT_BUTTON"){
      const uint32_t resumePosition=(uint32_t)f.position();
      f.close();
      io.release();
      waitForDuckyPhysicalButton(execTop);
      if(!io.acquire(1500) || !mountSD()){
        activeLayout=selectedLayout;
        lastError="SD unavailable after pause";
        drawExecutionCurrent(execTop,lastError,"ERR",COL_WARN);
        drawExecutionResult(execTop,"SCRIPT ERROR",COL_WARN);
        ui_busy=false;
        delay(900);
        return false;
      }
      f=SD.open(path,FILE_READ);
      if(!f || !f.seek(resumePosition)){
        if(f) f.close();
        activeLayout=selectedLayout;
        lastError="Cannot resume script file";
        drawExecutionCurrent(execTop,lastError,"ERR",COL_WARN);
        drawExecutionResult(execTop,"SCRIPT ERROR",COL_WARN);
        ui_busy=false;
        delay(900);
        return false;
      }
      pushExecutionHistory(history,historyCount,commandNo,"WAIT_FOR_BUTTON_PRESS");
      drawExecutionHistory(execTop,history,historyCount);
      drawExecutionCurrent(execTop,"Physical button received","OK",UI_OK);
      continue;
    }

    String err;
    bool didExecute=false;
    if (!execLine(line, interDelay, err, previousCommand, false, didExecute)) {
      lastError = err; f.close(); activeLayout=selectedLayout;
      if (duckyReady()) { KbdReport idle{}; inputChr->setValue((uint8_t*)&idle,sizeof(idle)); inputChr->notify(); delay(10); }
      drawExecutionCurrent(execTop,fitText(err,DISPLAY_WIDTH-58,1),"ERR",COL_WARN);
      drawExecutionResult(execTop,"SCRIPT ERROR",COL_WARN);
      ui_busy = false;
      delay(900);
      return false;
    }
    if (didExecute && defaultDelay) delay(defaultDelay);
    pushExecutionHistory(history,historyCount,commandNo,commandLabel);
    drawExecutionHistory(execTop,history,historyCount);
    const uint8_t afterPct=fileSize?(uint8_t)(((uint64_t)f.position()*100u)/fileSize):100;
    drawExecutionProgress(execTop,afterPct,commandNo);
    yield();
  }
  f.close();
  activeLayout=selectedLayout;

  if (duckyReady()) { KbdReport idle{}; inputChr->setValue((uint8_t*)&idle,sizeof(idle)); inputChr->notify(); delay(20); }

  drawExecutionProgress(execTop,100,commandNo);
  drawExecutionCurrent(execTop,commandNo?history[0].text:"No executable commands","DONE",UI_OK);
  drawExecutionResult(execTop,"SCRIPT COMPLETED",UI_OK);

  ui_busy = false;
  delay(700);
  return true;
}

static FeatureUI::Button listBtns[3];
static FeatureUI::Button detailsBtns[3];
static FeatureUI::Button confirmBtns[2];
static FeatureUI::Button infoBtn;

enum class HeaderType { TextOnly, IconBar, TextWithInfo };

static void drawHeader(HeaderType type, const String& title = "", bool drawFooterBg = true) {
  int currentY = TOOLBAR_Y;

  if (type == HeaderType::IconBar) {
    drawIconHeader();

    currentY = TOOLBAR_Y;
  }

  if (type == HeaderType::TextOnly || type == HeaderType::TextWithInfo) {

    tft.fillRect(0, currentY, DISPLAY_WIDTH, TEXT_HEADER_H, COL_BG);

    if (type == HeaderType::TextOnly && !title.isEmpty()) {

      tft.setTextColor(COL_FG, COL_BG);
      tft.setTextFont(2);
      tft.drawString(title, PADDING, currentY + 1, 2);
    }

    if (type == HeaderType::TextWithInfo) {

      int infoY = currentY + 6;
      tft.setTextFont(1);

      const bool ready = duckyReady();
      const char* bleTxt = s_usbHidMode ? (ready ? "USB-HID: Ready" : "USB-HID: N/A") :
                           (ready ? "BLE: Ready" :
                            (bleConnected ? "BLE: Pairing" :
                             (bleAdvertising ? "BLE: Pair keyboard" : "BLE: Offline")));
      tft.setTextColor(ready ? UI_OK : (bleAdvertising ? UI_ACCENT : UI_WARN), COL_BG);
      tft.drawString(bleTxt, PADDING, infoY, 1);

      tft.setTextColor(sd_mounted ? UI_OK : UI_WARN, COL_BG);
      const char* sdTxt = sd_mounted ? "SD: OK" : "SD: Not mounted";
      int sdTw = tft.textWidth(sdTxt, 1);
      tft.drawString(sdTxt, DISPLAY_WIDTH - PADDING - sdTw, infoY, 1);
    }

    tft.drawLine(
      0,
      currentY + TEXT_HEADER_H,
      DISPLAY_WIDTH,
      currentY + TEXT_HEADER_H,
      UI_LINE
    );
  }

  if (drawFooterBg && type != HeaderType::IconBar && !featureHasTouchNavBar()) {
    FeatureUI::drawFooterBg();
  }
}

static uint32_t lastStatusPollMs = 0;
static uint8_t lastHeaderBleState = 0xFF;
static bool lastHeaderSd  = false;

static uint8_t currentHeaderBleState() {
  if (duckyReady()) return 3;
  if (bleConnected) return 2;
  if (bleAdvertising) return 1;
  return 0;
}

static void refreshHeaderStatusIfNeeded(bool force = false) {
  auto showAndExitNoSD = [&](const char* title, const char* subtitle) {
    sd_mounted = false;

    tft.fillRect(0, TOOLBAR_Y - 1, DISPLAY_WIDTH, DISPLAY_HEIGHT - (TOOLBAR_Y - 1), COL_BG);
    tft.setTextColor(UI_WARN, COL_BG);
    tft.setTextFont(2);
    tft.drawCentreString(title, DISPLAY_WIDTH/2, DISPLAY_HEIGHT/2 - 14, 2);
    tft.setTextFont(1);
    tft.setTextColor(UI_TEXT, COL_BG);
    tft.drawCentreString(subtitle, DISPLAY_WIDTH/2, DISPLAY_HEIGHT/2 + 10, 1);
    delay(900);

    ducky_active = false;
    feature_exit_requested = true;
  };

  static bool lastCardPresent = true;
  const uint32_t now = millis();
  if (force || (now - lastStatusPollMs) > 500) {
    lastStatusPollMs = now;
#ifdef SD_CD
    pinMode(SD_CD, INPUT_PULLUP);
    bool cardPresent = !digitalRead(SD_CD);
#else
    bool cardPresent = true;
#endif

    if (lastCardPresent && !cardPresent) {
      showAndExitNoSD("SD card removed", "Returning...");
      lastCardPresent = cardPresent;
      return;
    }
    lastCardPresent = cardPresent;
    if (!cardPresent) {
      sd_mounted = false;
    } else if (cardPresent && !sd_mounted) {

      mountSD();
    }
  }

  const uint8_t bleState = currentHeaderBleState();
  if (force || lastHeaderBleState != bleState || lastHeaderSd != sd_mounted) {
    uiDrawn = false;
    drawIconHeader();

    drawHeader(HeaderType::TextWithInfo, "", false);
    lastHeaderBleState = bleState;
    lastHeaderSd  = sd_mounted;
  }
}

static bool listUiValid = false;
static bool listLoadedOnce = false;
static int  lastListCount = -1;
static int  lastListStartItem = -1;
static int  lastListMaxVisible = -1;
static bool lastListHasScrollbar = false;
static int  lastListHeaderBottom = 0;
static int  lastListHintY = 0;
static int  lastListTop = 0;
static int  lastListRowStride = 0;
static int  lastListRw = 0;
static int  lastListRh = 0;

static void calcListLayout(int& headerBottom, int& hintY, int& listTop,
                           int& rowStride, int& maxVisibleItems,
                           bool& hasScrollbar, int& rw, int& rh) {
  const int barY = TOOLBAR_Y;
  headerBottom = barY + TEXT_HEADER_H + 1;
  rowStride = LIST_ROW_H + LIST_ROW_GAP;

  const int contentBottom = DISPLAY_HEIGHT - duckyFooterReserve();
  const int hintBandH = 18;
  hintY = headerBottom + 6;
  const int listAreaTop = headerBottom + hintBandH;
  const int listAreaH = contentBottom - listAreaTop - 4;

  maxVisibleItems = listAreaH / rowStride;
  if (maxVisibleItems < 1) maxVisibleItems = 1;

  const int itemCount = (int)items.size();
  const int viewportH = maxVisibleItems * rowStride - LIST_ROW_GAP;
  if (itemCount > 0 && itemCount < maxVisibleItems) {
    const int blockH = itemCount * rowStride - LIST_ROW_GAP;
    listTop = listAreaTop + (listAreaH - blockH) / 2;
  } else {
    listTop = listAreaTop + (listAreaH - viewportH) / 2;
  }

  hasScrollbar = (itemCount > maxVisibleItems);
  rw = DISPLAY_WIDTH - 2*PADDING - (hasScrollbar ? 12 : 0);
  rh = LIST_ROW_H - 2;
}

static void calcListWindow(int maxVisibleItems, int& startItem, int& endItem) {
  startItem = max(0, sel - maxVisibleItems / 2);
  endItem = min((int)items.size(), startItem + maxVisibleItems);
}

static void drawListHints(int hintY) {

  tft.fillRect(0, hintY - 1, DISPLAY_WIDTH, 14, COL_BG);
  if (items.empty()) return;

  tft.setTextFont(1);
  tft.setTextColor(UI_TEXT, COL_BG);

  char counter[20];
  snprintf(counter, sizeof(counter), "%d/%d", sel + 1, (int)items.size());
  int counterWidth = tft.textWidth(counter, 1);
  tft.drawString(counter, DISPLAY_WIDTH - counterWidth - PADDING, hintY, 1);

  tft.drawString("Double-tap to execute", PADDING, hintY, 1);
}

static void drawListScrollbar(int listTop, int rowStride, int maxVisibleItems, int startItem) {
  if ((int)items.size() <= maxVisibleItems) return;
  int scrollBarX = DISPLAY_WIDTH - 8;
  const int viewportH = maxVisibleItems * rowStride - LIST_ROW_GAP;
  int scrollBarHeight = viewportH - 8;
  int scrollBarY = listTop + 4;
  int indicatorHeight = (maxVisibleItems * scrollBarHeight) / (int)items.size();
  int indicatorY = scrollBarY + (startItem * (scrollBarHeight - indicatorHeight)) / (int)items.size();

  tft.fillRect(scrollBarX, scrollBarY, 4, scrollBarHeight, UI_LINE);
  tft.fillRect(scrollBarX, indicatorY, 4, indicatorHeight, COL_ACCENT);
}

static void drawListRow(int i, int startItem, int listTop, int rowStride,
                        int rx, int rw, int rh) {
  const int maxVisibleItems = lastListMaxVisible;
  const int endItem = min((int)items.size(), startItem + maxVisibleItems);
  if (i < startItem || i >= endItem) return;

  int y = listTop + (i - startItem) * rowStride;
  bool selected = (i == sel);
  uint16_t body = selected ? COL_ROWSEL : UI_FG;
  uint16_t border = selected ? COL_ACCENT : UI_LINE;

  int wedgeX = rx - 8; if (wedgeX < 0) wedgeX = 0;
  tft.fillRect(wedgeX, y, rx - wedgeX, rh, COL_BG);

  tft.fillRoundRect(rx, y, rw, rh, 6, body);
  tft.drawRoundRect(rx, y, rw, rh, 6, border);

  if (selected) {
    tft.fillTriangle(rx - 6, y + rh/2 - 4, rx - 6, y + rh/2 + 4, rx - 2, y + rh/2, COL_ACCENT);
  }

  tft.setTextColor(COL_FG, body);
  tft.setTextFont(2);
  String name = fitText(items[i].name, rw - 40, 2);
  tft.drawString(name, rx + 12, y + 6, 2);

  uint32_t kb = (items[i].size + 1023) / 1024;
  char sbuf[16];
  snprintf(sbuf, sizeof(sbuf), "%lukB", (unsigned long)kb);
  tft.setTextFont(1);
  int sx = rx + rw - tft.textWidth(sbuf, 1) - 8;
  tft.setTextColor(selected ? UI_OK : UI_TEXT, body);
  tft.drawString(sbuf, sx, y + 8, 1);

  tft.setTextFont(1);
  String desc = items[i].desc.length() ? items[i].desc : "(no description)";
  desc = fitText(desc, rw - 24, 1);
  tft.setTextColor(UI_TEXT, body);
  tft.drawString(desc, rx + 12, y + 26, 1);
}

static void drawListContentFull() {
  const int rx = PADDING;

  int headerBottom, hintY, listTop, rowStride, maxVisibleItems, rw, rh;
  bool hasScrollbar;
  calcListLayout(headerBottom, hintY, listTop, rowStride, maxVisibleItems, hasScrollbar, rw, rh);

  tft.fillRect(0, headerBottom, DISPLAY_WIDTH, DISPLAY_HEIGHT - headerBottom - duckyFooterReserve(), COL_BG);

  int startItem, endItem;
  calcListWindow(maxVisibleItems, startItem, endItem);

  drawListScrollbar(listTop, rowStride, maxVisibleItems, startItem);

  int y = listTop;
  for (int i = startItem; i < endItem; ++i) {
    bool selected = (i == sel);
    uint16_t body = selected ? COL_ROWSEL : UI_FG;
    uint16_t border = selected ? COL_ACCENT : UI_LINE;

    tft.fillRoundRect(rx, y, rw, rh, 6, body);
    tft.drawRoundRect(rx, y, rw, rh, 6, border);
    if (selected) {
      tft.fillTriangle(rx - 6, y + rh/2 - 4, rx - 6, y + rh/2 + 4, rx - 2, y + rh/2, COL_ACCENT);
    }

    tft.setTextColor(COL_FG, body);
    tft.setTextFont(2);
    String name = fitText(items[i].name, rw - 40, 2);
    tft.drawString(name, rx + 12, y + 6, 2);

    uint32_t kb = (items[i].size + 1023) / 1024;
    char sbuf[16];
    snprintf(sbuf, sizeof(sbuf), "%lukB", (unsigned long)kb);
    tft.setTextFont(1);
    int sx = rx + rw - tft.textWidth(sbuf, 1) - 8;
    tft.setTextColor(selected ? UI_OK : UI_TEXT, body);
    tft.drawString(sbuf, sx, y + 8, 1);

    tft.setTextFont(1);
    String desc = items[i].desc.length() ? items[i].desc : "(no description)";
    desc = fitText(desc, rw - 24, 1);
    tft.setTextColor(UI_TEXT, body);
    tft.drawString(desc, rx + 12, y + 26, 1);

    y += rowStride;
  }

  drawListHints(hintY);

  listUiValid = true;
  lastListCount = (int)items.size();
  lastListStartItem = startItem;
  lastListMaxVisible = maxVisibleItems;
  lastListHasScrollbar = hasScrollbar;
  lastListHeaderBottom = headerBottom;
  lastListHintY = hintY;
  lastListTop = listTop;
  lastListRowStride = rowStride;
  lastListRw = rw;
  lastListRh = rh;
}

static void updateListSelection(int newSel) {
  if (newSel == sel) return;
  int oldSel = sel;
  sel = newSel;
  clampSel();

  if (!sd_mounted || items.empty() || !listUiValid) {
    drawListPage(false);
    return;
  }

  int headerBottom, hintY, listTop, rowStride, maxVisibleItems, rw, rh;
  bool hasScrollbar;
  calcListLayout(headerBottom, hintY, listTop, rowStride, maxVisibleItems, hasScrollbar, rw, rh);

  int startItem, endItem;
  calcListWindow(maxVisibleItems, startItem, endItem);

  if ((int)items.size() != lastListCount ||
      startItem != lastListStartItem ||
      maxVisibleItems != lastListMaxVisible ||
      hasScrollbar != lastListHasScrollbar ||
      headerBottom != lastListHeaderBottom ||
      hintY != lastListHintY ||
      listTop != lastListTop ||
      rowStride != lastListRowStride ||
      rw != lastListRw ||
      rh != lastListRh) {
    drawListContentFull();
    return;
  }

  const int rx = PADDING;
  drawListRow(oldSel, startItem, listTop, rowStride, rx, rw, rh);
  drawListRow(sel,    startItem, listTop, rowStride, rx, rw, rh);
  drawListHints(hintY);
}

static void drawListPage(bool forceReload) {
  dialog = Dialog::None;

  mountSD();

  drawHeader(HeaderType::IconBar);
  drawHeader(HeaderType::TextWithInfo, "BLE Ducky");

  listUiValid = false;

  if (!sd_mounted) {
    listLoadedOnce = false;
    tft.setTextColor(COL_FG, COL_BG);
    tft.drawCentreString("SD not mounted", DISPLAY_WIDTH/2, DISPLAY_HEIGHT/2 - 8, 2);
  } else {
    if (forceReload || !listLoadedOnce) {
      reloadList();
      listLoadedOnce = true;
    }
    clampSel();
    drawListContentFull();
  }
  if (featureHasTouchNavBar()) {
    duckyUpdateNavLabels();
  } else {
    FeatureUI::layoutFooter3(
      listBtns,
      "Open",    FeatureUI::ButtonStyle::Primary,
      "Refresh", FeatureUI::ButtonStyle::Secondary,
      "Exit",    FeatureUI::ButtonStyle::Secondary
    );
    for (auto& b: listBtns) FeatureUI::drawButton(b);
  }
}

static void drawDetailsPage() {

  drawHeader(HeaderType::IconBar);
  drawHeader(HeaderType::TextWithInfo, "Script details");

  tft.setTextColor(COL_FG, COL_BG);
  const int barY = TOOLBAR_Y;
  const int baseY = barY + TEXT_HEADER_H + 1;

  tft.fillRect(0, baseY, DISPLAY_WIDTH, DISPLAY_HEIGHT - baseY - duckyFooterReserve(), COL_BG);

  if (items.empty()) {
    tft.drawCentreString("No script selected", DISPLAY_WIDTH/2, baseY+24, 2);
    tft.setTextFont(1);
    tft.setTextColor(UI_TEXT, COL_BG);
    tft.drawCentreString("Use 'Refresh' to scan for scripts", DISPLAY_WIDTH/2, baseY+48, 1);
  }
  else {
    auto& it = items[sel];
    int y = baseY + 8;

    tft.setTextFont(2);

    tft.setTextColor(UI_TEXT, COL_BG);
    String displayName = fitText(it.name, DISPLAY_WIDTH - 2*PADDING, 2);
    tft.drawString(displayName, PADDING, y, 2);
    y += 24;

    tft.drawLine(PADDING, y, DISPLAY_WIDTH - PADDING, y, UI_LINE);
    y += 8;

    tft.setTextFont(2);
    tft.setTextColor(COL_FG, COL_BG);

    tft.drawString("Size:", PADDING, y, 2);
    tft.drawNumber(it.size, 100, y, 2);
    tft.drawString("bytes", 140, y, 2);
    y += 28;

    tft.drawString("Path:", PADDING, y, 2);
    tft.setTextFont(1);
    String path = fitText(it.path, DISPLAY_WIDTH - 100 - PADDING, 1);
    tft.drawString(path, 100, y + 2, 1);
    y += 28;

    tft.setTextFont(2);
    tft.drawString("Description:", PADDING, y, 2);
    y += 24;

    tft.setTextFont(1);
    String desc = it.desc.length() ? it.desc : "No description available";

    int descY = y;
    int maxWidth = DISPLAY_WIDTH - 2*PADDING;
    String remaining = desc;
    const int bottomY = DISPLAY_HEIGHT - duckyFooterReserve() - 6;
    while (remaining.length() > 0 && descY < bottomY) {
      String line;
      int consumed = wrapLineNoEllipsis(remaining, maxWidth, 1, line);
      if (consumed <= 0) break;
      tft.drawString(line, PADDING, descY, 1);
      remaining = remaining.substring(consumed);
      remaining.trim();
      descY += 14;
    }

  }
  if (featureHasTouchNavBar()) {
    duckyUpdateNavLabels();
  } else {
    FeatureUI::layoutFooter3(
      detailsBtns,
      "Execute", FeatureUI::ButtonStyle::Primary,
      "Delete",  FeatureUI::ButtonStyle::Danger,
      "Back",    FeatureUI::ButtonStyle::Secondary
    );
    for (auto& b: detailsBtns) FeatureUI::drawButton(b);
  }
}

static void drawSettingsPage() {

  drawHeader(HeaderType::IconBar);
  drawHeader(HeaderType::TextWithInfo, "BLE Ducky setup");

  tft.setTextColor(COL_FG, COL_BG);
  const int barY = TOOLBAR_Y;
  const int baseY = barY + TEXT_HEADER_H + 1;

  tft.fillRect(0, baseY, DISPLAY_WIDTH, DISPLAY_HEIGHT - baseY - duckyFooterReserve(), COL_BG);

  const int x=PADDING, w=DISPLAY_WIDTH-2*PADDING;
  int y=baseY+7;
  const char* status = s_usbHidMode
      ? (s_usbHidStarted ? "Connected" : "Offline")
      : (duckyReady()?"Connected":(bleConnected?"Pairing":(bleAdvertising?"Ready to pair":"Offline")));
  const uint16_t statusColor=duckyReady()?UI_OK:(bleAdvertising?UI_ACCENT:UI_WARN);

  tft.fillRoundRect(x,y,w,42,7,COL_ROWSEL);
  tft.drawRoundRect(x,y,w,42,7,statusColor);
  tft.fillCircle(x+17,y+21,6,statusColor);
  tft.setTextFont(1); tft.setTextColor(UI_DIM_TEXT,COL_ROWSEL);
  tft.drawString(s_usbHidMode ? "USB-HID Mode" : "BLE-HID Mode",x+31,y+7,1);
  tft.setTextColor(COL_ACCENT,COL_ROWSEL);
  tft.drawString("[Tap]",x+w-36,y+7,1);
  tft.setTextFont(2); tft.setTextColor(COL_FG,COL_ROWSEL);
  tft.drawString(status,x+31,y+20,2);
  y+=49;

  const int miniGap=6, miniW=(w-miniGap)/2;
  tft.fillRoundRect(x,y,miniW,39,6,COL_ROWSEL);
  tft.drawRoundRect(x,y,miniW,39,6,UI_LINE);
  tft.setTextFont(1); tft.setTextColor(UI_DIM_TEXT,COL_ROWSEL); tft.drawString("STORAGE",x+8,y+5,1);
  tft.setTextFont(2); tft.setTextColor(sd_mounted?UI_OK:UI_WARN,COL_ROWSEL);
  tft.drawString(sd_mounted?"SD ready":"No SD",x+8,y+18,2);
  const int x2=x+miniW+miniGap;
  tft.fillRoundRect(x2,y,miniW,39,6,COL_ROWSEL);
  tft.drawRoundRect(x2,y,miniW,39,6,UI_LINE);
  tft.setTextFont(1); tft.setTextColor(UI_DIM_TEXT,COL_ROWSEL); tft.drawString("SCRIPTS",x2+8,y+5,1);
  tft.setTextFont(2); tft.setTextColor(COL_FG,COL_ROWSEL); tft.drawNumber((int)items.size(),x2+8,y+18,2);
  y+=46;

  tft.fillRoundRect(x,y,w,55,7,COL_ROWSEL);
  tft.drawRoundRect(x,y,w,55,7,COL_ACCENT);
  tft.setTextFont(1); tft.setTextColor(UI_DIM_TEXT,COL_ROWSEL);
  tft.drawString("KEYBOARD LAYOUT",x+10,y+6,1);
  tft.setTextColor(COL_ACCENT,COL_ROWSEL);
  tft.drawString("<",x+10,y+29,2);
  tft.drawString(">",x+w-20,y+29,2);
  tft.setTextDatum(TC_DATUM); tft.setTextFont(2); tft.setTextColor(COL_FG,COL_ROWSEL);
  tft.drawString(layoutName(selectedLayout),x+w/2,y+24,2);
  tft.setTextDatum(TL_DATUM);
  y+=62;

  tft.fillRoundRect(x,y,w,36,6,COL_ROWSEL);
  tft.drawRoundRect(x,y,w,36,6,UI_LINE);
  tft.setTextFont(1); tft.setTextColor(UI_DIM_TEXT,COL_ROWSEL); tft.drawString("DEVICE",x+8,y+5,1);
  tft.setTextColor(COL_FG,COL_ROWSEL); tft.drawString(DEV_NAME,x+8,y+18,1);
  tft.setTextColor(UI_TEXT,COL_BG);
  tft.drawCentreString("UP/DOWN changes layout",DISPLAY_WIDTH/2,y+42,1);

  if (featureHasTouchNavBar()) {
    duckyUpdateNavLabels();
  } else {
    FeatureUI::layoutFooter1(infoBtn, "Back", FeatureUI::ButtonStyle::Secondary);
    FeatureUI::drawButton(infoBtn);
  }
}

static void cycleKeyboardLayout(int direction) {
  int value=(int)selectedLayout;
  const int count=(int)KeyboardLayout::Count;
  do {
    value=(value+direction+count)%count;
  } while(value==(int)KeyboardLayout::Custom && !customLayoutLoaded);
  selectedLayout=(KeyboardLayout)value;
  activeLayout=selectedLayout;
  saveKeyboardLayoutPreference();
  drawSettingsPage();
}

static void drawConfirmDelete() {

  const int w = DISPLAY_WIDTH - 2*PADDING;
  const int h = 96;
  const int x = PADDING;
  const int y = DISPLAY_HEIGHT/2 - h/2;

  tft.fillRoundRect(x, y, w, h, 8, UI_FG);
  tft.drawRoundRect(x, y, w, h, 8, UI_LINE);
  tft.setTextColor(UI_TEXT, UI_FG);
  tft.drawCentreString("Delete this script?", DISPLAY_WIDTH/2, y + 10, 2);
  tft.setTextColor(UI_TEXT, UI_FG);
  tft.drawCentreString("(This cannot be undone)", DISPLAY_WIDTH/2, y + 30, 2);

  int bw = (w - 3*PADDING)/2;
  int bx1 = x + PADDING;
  int bx2 = x + 2*PADDING + bw;
  int by  = y + h - PADDING - BTN_H;

  confirmBtns[0] = { (int16_t)bx1, (int16_t)by, (int16_t)bw, (int16_t)BTN_H, "Yes", FeatureUI::ButtonStyle::Danger, false };
  confirmBtns[1] = { (int16_t)bx2, (int16_t)by, (int16_t)bw, (int16_t)BTN_H, "No",  FeatureUI::ButtonStyle::Secondary, false };

  FeatureUI::drawButton(confirmBtns[0]);
  FeatureUI::drawButton(confirmBtns[1]);
}

static bool configureDuckyAdvertising(const char* devName) {
  NimBLEDevice::setDeviceName(devName);

  // Keep the 0x1812 HID service in the primary advertisement and the complete
  // name in the scan response.  The previous packet duplicated the name but
  // omitted 0x1812, so several Android/Windows hosts discovered the DIV as a
  // generic BLE peripheral and never completed keyboard pairing.
  NimBLEAdvertisementData advData;
  advData.setFlags(0x06);
  advData.setAppearance(0x03C1);
  advData.setCompleteServices(NimBLEUUID((uint16_t)0x1812));

  NimBLEAdvertisementData scanRsp;
  scanRsp.setName(devName);

  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  if (!adv) {
    bleAdvertising = false;
    Serial.println(F("[ducky] advertising object unavailable"));
    return false;
  }

  adv->stop();
  adv->reset();
  adv->setAdvertisementData(advData);
  adv->setScanResponseData(scanRsp);
  adv->setAdvertisementType(BLE_GAP_CONN_MODE_UND);
  adv->setMinInterval(0x0030);
  adv->setMaxInterval(0x0060);
  bleAdvertising = adv->start();
  Serial.printf("[ducky] HID advertise=%s name='%s' service=0x1812 generation=%u\n",
                bleAdvertising ? "OK" : "FAILED", devName,
                (unsigned)bleStackGeneration());
  return bleAdvertising;
}

static bool startBleKeyboard(const char* devName) {
  // The background autoscan supervisor deliberately parks NimBLE when no BLE
  // foreground feature owns the controller.  Calling setPower() while parked
  // reaches NimBLE's uninitialised mutex and asserts.  Ducky is the only BLE
  // feature with its own HID server, so it must explicitly reacquire the stack
  // before touching any NimBLE object.
  if (!ensureBleStackReady()) {
    Serial.println("[ducky] BLE stack unavailable; HID start aborted");
    return false;
  }

  Serial.printf("[ducky] BLE stack ready, heap=%u\n", (unsigned)ESP.getFreeHeap());
  NimBLEDevice::setPower(ESP_PWR_LVL_P9);
  NimBLEDevice::setDeviceName(devName);

  NimBLEServer* server = NimBLEDevice::createServer();
  if (!server) {
    Serial.println(F("[ducky] server creation failed"));
    return false;
  }
  server->setCallbacks(&s_serverCallbacks, false);

  hid = new NimBLEHIDDevice(server);
  if (!hid) {
    Serial.println(F("[ducky] HID allocation failed"));
    return false;
  }
  inputChr  = hid->inputReport(1);
  consumerInputChr = hid->inputReport(2);
  outputChr = hid->outputReport(1);
  inputChr->setCallbacks(&s_inputCallbacks);
  outputChr->setCallbacks(&s_outputCallbacks);

  static const uint8_t REPORT_MAP[] = {
    0x05,0x01, 0x09,0x06, 0xA1,0x01,
    0x85,0x01, 0x05,0x07, 0x19,0xE0, 0x29,0xE7,
    0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x08, 0x81,0x02,
    0x75,0x08, 0x95,0x01, 0x81,0x01,
    0x75,0x08, 0x95,0x06, 0x15,0x00, 0x25,0x73, 0x05,0x07, 0x19,0x00, 0x29,0x73, 0x81,0x00,
    0x05,0x08, 0x19,0x01, 0x29,0x05, 0x95,0x05, 0x75,0x01, 0x91,0x02,
    0x95,0x01, 0x75,0x03, 0x91,0x01,
    0xC0,
    0x05,0x0C, 0x09,0x01, 0xA1,0x01, 0x85,0x02,
    0x15,0x00, 0x26,0xFF,0x03, 0x19,0x00, 0x2A,0xFF,0x03,
    0x75,0x10, 0x95,0x01, 0x81,0x00, 0xC0
  };

  hid->manufacturer()->setValue("MK SIGNAL");
  hid->pnp(0x02, 0x303A, 0x4001, 0x0185);
  hid->hidInfo(0x00, 0x02);
  hid->reportMap((uint8_t*)REPORT_MAP, sizeof(REPORT_MAP));
  hid->startServices();
  hid->setBatteryLevel(100);

  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);

  hidStackGeneration = bleStackGeneration();
  bleConnected = false;
  bleSubscribed = false;
  bleEncrypted = false;
  return configureDuckyAdvertising(devName);
}

static bool resumeBleKeyboard(const char* devName) {
  if (!ensureBleStackReady()) return false;

  const uint32_t generation = bleStackGeneration();
  if (!hid) return startBleKeyboard(devName);

  NimBLEServer* server = NimBLEDevice::getServer();
  if (!server || !inputChr || !outputChr) {
    Serial.println(F("[ducky] retained HID state is incomplete"));
    return false;
  }

  server->setCallbacks(&s_serverCallbacks, false);
  inputChr->setCallbacks(&s_inputCallbacks);
  outputChr->setCallbacks(&s_outputCallbacks);

  if (hidStackGeneration != generation) {
    // deinit(false) intentionally retains C++ objects to save heap churn, but
    // a freshly started NimBLE host has an empty GATT registry.  Re-register
    // the retained HID services before advertising them again.
    Serial.printf("[ducky] restoring HID GATT generation %u -> %u\n",
                  (unsigned)hidStackGeneration, (unsigned)generation);
    bleConnected = false;
    bleSubscribed = false;
    bleEncrypted = false;
    server->serviceChanged();
    hidStackGeneration = generation;
  }

  NimBLEDevice::setPower(ESP_PWR_LVL_P9);
  return configureDuckyAdvertising(devName);
}

void enter() {

#ifdef SD_CD
  pinMode(SD_CD, INPUT_PULLUP);
  if (digitalRead(SD_CD)) {

    tft.fillRect(0, TOOLBAR_Y - 1, DISPLAY_WIDTH, DISPLAY_HEIGHT - (TOOLBAR_Y - 1), COL_BG);
    tft.setTextColor(UI_WARN, COL_BG);
    tft.setTextFont(2);
    tft.drawCentreString("SD card not detected", DISPLAY_WIDTH/2, DISPLAY_HEIGHT/2 - 14, 2);
    tft.setTextFont(1);
    tft.setTextColor(UI_TEXT, COL_BG);
    tft.drawCentreString("Returning...", DISPLAY_WIDTH/2, DISPLAY_HEIGHT/2 + 10, 1);
    delay(900);
    ducky_active = false;
    feature_exit_requested = true;
    return;
  }
#endif

  ducky_active = true;
  lastScriptTapIndex = -1;
  lastScriptTapTime = 0;
  setTouchButtonInputEnabled(true);
  ui_busy = false;
  dialog = Dialog::None;
  ui_inited = false;

  // Reacquire NimBLE before startBleKeyboard() or before reusing a retained
  // HID/advertising object after BLEDevice::deinit(false).  This is safe both
  // on a cold entry and after autoscan has parked the controller.
  if (!ensureBleStackReady()) {
    Serial.println("[ducky] entry cancelled: BLE stack could not be started");
    tft.fillRect(0, TOOLBAR_Y - 1, DISPLAY_WIDTH,
                 DISPLAY_HEIGHT - (TOOLBAR_Y - 1), COL_BG);
    tft.setTextColor(UI_WARN, COL_BG);
    tft.setTextFont(2);
    tft.drawCentreString("BLE unavailable", DISPLAY_WIDTH / 2,
                         DISPLAY_HEIGHT / 2 - 14, 2);
    tft.setTextFont(1);
    tft.setTextColor(UI_TEXT, COL_BG);
    tft.drawCentreString("Returning...", DISPLAY_WIDTH / 2,
                         DISPLAY_HEIGHT / 2 + 10, 1);
    delay(900);
    ducky_active = false;
    feature_exit_requested = true;
    return;
  }

  if (!resumeBleKeyboard(DEV_NAME)) {
    Serial.println(F("[ducky] entry cancelled: HID advertising failed"));
    tft.fillRect(0, TOOLBAR_Y - 1, DISPLAY_WIDTH,
                 DISPLAY_HEIGHT - (TOOLBAR_Y - 1), COL_BG);
    tft.setTextColor(UI_WARN, COL_BG);
    tft.setTextFont(2);
    tft.drawCentreString("BLE HID start failed", DISPLAY_WIDTH / 2,
                         DISPLAY_HEIGHT / 2 - 14, 2);
    tft.setTextFont(1);
    tft.setTextColor(UI_TEXT, COL_BG);
    tft.drawCentreString("Restart Bluetooth and retry", DISPLAY_WIDTH / 2,
                         DISPLAY_HEIGHT / 2 + 10, 1);
    delay(1200);
    ducky_active = false;
    feature_exit_requested = true;
    return;
  }

  if (hid && inputChr && duckyReady()) {
    KbdReport idle{}; inputChr->setValue((uint8_t*)&idle, sizeof(idle)); inputChr->notify();
  }

  if (!mountSD() || !ensureDuckyDir()) {
    tft.fillRect(0, TOOLBAR_Y - 1, DISPLAY_WIDTH,
                 DISPLAY_HEIGHT - (TOOLBAR_Y - 1) - duckyFooterReserve(), COL_BG);
    tft.setTextColor(UI_WARN, COL_BG);
    tft.setTextFont(2);
    tft.drawCentreString("SD mount failed", DISPLAY_WIDTH/2, DISPLAY_HEIGHT/2 - 14, 2);
    tft.setTextFont(1);
    tft.setTextColor(UI_TEXT, COL_BG);
    tft.drawCentreString("Returning...", DISPLAY_WIDTH/2, DISPLAY_HEIGHT/2 + 10, 1);
    delay(900);
    ducky_active = false;
    feature_exit_requested = true;
    return;
  }
  loadCustomKeyboardLayout();
  loadKeyboardLayoutPreference();
  Serial.printf("[ducky] keyboard layout=%s\n",layoutCode(selectedLayout));
  needsRedraw = true;
}

bool active() { return ducky_active; }

void exit() {

  ducky_active = false;
  setTouchButtonInputEnabled(false);
  setTouchNavLabels(nullptr, nullptr, nullptr, nullptr, nullptr);
  ui_busy = false;
  dialog = Dialog::None;
  uiDrawn = false;

  if (hid && inputChr && duckyReady()) {
    KbdReport idle{};
    inputChr->setValue((uint8_t*)&idle, sizeof(idle));
    inputChr->notify();
  }

  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  if (adv) {
    adv->stop();

    NimBLEAdvertisementData empty;
    adv->setAdvertisementData(empty);
    adv->setScanResponseData(empty);
  }
  bleAdvertising = false;

  // End any HID session owned by this foreground feature.  Leaving a host
  // connected while the supervisor later parks NimBLE produces a stale bond
  // and makes the next entry look connected without a subscribed input report.
  NimBLEServer* server = NimBLEDevice::getServer();
  bool gapShutdownClean = true;
  if (server && server->getConnectedCount() > 0) {
    // NimBLEServer normally restarts advertising after a disconnect.  That
    // happens after our callback returns and used to race deinit(false).
    server->advertiseOnDisconnect(false);
    const std::vector<uint16_t> peers = server->getPeerDevices();
    const uint32_t callbackBaseline = bleDisconnectEvents;
    uint32_t expectedCallbacks = 0;
    for (uint16_t handle : peers) {
      const int rc = server->disconnect(handle);
      Serial.printf("[ducky] disconnect handle=%u rc=%d\n",
                    (unsigned)handle, rc);
      if (rc == 0) ++expectedCallbacks;
    }

    // GAP termination is asynchronous.  getConnectedCount() becomes zero
    // before NimBLE finishes the application callback, so both conditions are
    // required before the host/controller can be stopped safely.
    const uint32_t deadline = millis() + 2500u;
    while ((server->getConnectedCount() > 0 ||
            (uint32_t)(bleDisconnectEvents - callbackBaseline) < expectedCallbacks) &&
           static_cast<int32_t>(deadline - millis()) > 0) {
      delay(10);
    }

    gapShutdownClean = server->getConnectedCount() == 0 &&
        (uint32_t)(bleDisconnectEvents - callbackBaseline) >= expectedCallbacks;
    if (!gapShutdownClean) {
      // Never tear down NimBLE underneath an unfinished GAP callback.  The
      // disconnect request remains active and will finish asynchronously.
      Serial.println(F("[ducky] GAP disconnect timeout; controller kept alive"));
    } else {
      Serial.println(F("[ducky] host disconnected"));
      // Let the host task return from BLE_GAP_EVENT_DISCONNECT completely.
      delay(90);
    }
  }

  // BLE HID is foreground-owned.  Stop the host/controller even when GAP
  // reported a clean disconnect so iOS, macOS and Windows cannot keep the DIV
  // shown as an actively connected keyboard after leaving this feature.
  // clearAll=false preserves the reusable NimBLE objects expected by the
  // firmware supervisor; resumeBleKeyboard() restores them on the next entry.
  if (gapShutdownClean && NimBLEDevice::getInitialized()) {
    // Advertising stop is also delivered through the NimBLE host task.  Give
    // it one scheduler window before stopping the port, even when no phone was
    // connected during this session.
    delay(40);
    NimBLEDevice::deinit(false);
    Serial.printf("[ducky] HID controller stopped=%s\n",
                  NimBLEDevice::getInitialized() ? "NO" : "YES");
  } else if (!gapShutdownClean) {
    Serial.println(F("[ducky] HID controller shutdown deferred"));
  }
  bleConnected = false;
  bleSubscribed = false;
  bleEncrypted = false;
}
void setup() {
  ducky_active = false;
  tft.setTextDatum(TL_DATUM);
  mountSD(); ensureDuckyDir();

  ui_inited = false; needsRedraw = true; ui_busy = false; dialog = Dialog::None; uiDrawn = false;
}

void loop() {

  if (!ui_inited) {

    tft.fillRect(0, TOOLBAR_Y - 1, DISPLAY_WIDTH,
                 DISPLAY_HEIGHT - (TOOLBAR_Y - 1) - duckyFooterReserve(), COL_BG);
    sel = 0;
    page = Page::List;
    uiDrawn = false;
    drawListPage();
    ui_inited = true;
    needsRedraw = false;
    refreshHeaderStatusIfNeeded(true);
  }

  updateIconAnimation();

  refreshHeaderStatusIfNeeded(false);
  if (feature_exit_requested) return;

  if (ui_busy) { delay(5); return; }

  if (dialog != Dialog::ConfirmDelete) {
    if (page == Page::List) {
      if (featureHasTouchNavBar()) {
        if (pcfPressedEdge(ebUp))   { if (sel > 0) { updateListSelection(sel - 1); } return; }
        if (pcfPressedEdge(ebDown)) { if (sel < (int)items.size() - 1) { updateListSelection(sel + 1); } return; }
        if (pcfPressedEdge(ebRight)) { drawListPage(true); return; }
        if (pcfPressedEdge(ebSelect)) {
          if (!items.empty()) { page = Page::Details; drawDetailsPage(); }
          return;
        }
        if (pcfPressedEdge(ebLeft)) {
          ducky_active = false;
          feature_exit_requested = true;
          return;
        }
      } else {
        if (pcfPressedEdge(ebUp))   { if (sel>0){ updateListSelection(sel - 1); } else {  } return; }
        if (pcfPressedEdge(ebDown)) { if (sel < (int)items.size()-1){ updateListSelection(sel + 1); } return; }
        if (pcfPressedEdge(ebRight) || pcfPressedEdge(ebSelect)) { if (!items.empty()) { page = Page::Details; drawDetailsPage(); } return; }
        if (pcfPressedEdge(ebLeft)) {
          ducky_active = false;
          feature_exit_requested = true;
          return;
        }
      }
    } else if (page == Page::Details) {
      if (featureHasTouchNavBar()) {
        if (pcfPressedEdge(ebUp)) { page = Page::List; drawListPage(false); return; }
        if (pcfPressedEdge(ebDown)) {
          dialog = Dialog::ConfirmDelete;
          drawConfirmDelete();
          return;
        }
        if (pcfPressedEdge(ebRight) || pcfPressedEdge(ebSelect)) {
          if (!duckyReady()) {
            tft.fillRoundRect(PADDING, duckyToastTop(), DISPLAY_WIDTH - 2*PADDING, 22, 6, COL_WARN);
            tft.setTextColor(COL_BG, COL_WARN);
            tft.drawCentreString("Pair keyboard first", DISPLAY_WIDTH/2, duckyToastCenterY(), 2);
          } else if (!items.empty()) {
            bool ok = execFile(items[sel].path);
            drawDetailsPage();
            if (!ok) {
              tft.fillRoundRect(PADDING, duckyToastTop(), DISPLAY_WIDTH - 2*PADDING, 22, 6, COL_WARN);
              tft.setTextColor(COL_BG, COL_WARN);
              tft.drawCentreString(String("Error: ") + lastError, DISPLAY_WIDTH/2, duckyToastCenterY(), 2);
            }
          }
          return;
        }
        if (pcfPressedEdge(ebLeft)) { page = Page::List; drawListPage(false); return; }
      } else {
        if (pcfPressedEdge(ebRight) || pcfPressedEdge(ebSelect)) {
          if (!duckyReady()) {
            tft.fillRoundRect(PADDING, duckyToastTop(), DISPLAY_WIDTH - 2*PADDING, 22, 6, COL_WARN);
            tft.setTextColor(COL_BG, COL_WARN);
            tft.drawCentreString("Pair keyboard first", DISPLAY_WIDTH/2, duckyToastCenterY(), 2);
          } else if (!items.empty()) {
            bool ok = execFile(items[sel].path);
            drawDetailsPage();
            if (!ok) {
              tft.fillRoundRect(PADDING, duckyToastTop(), DISPLAY_WIDTH - 2*PADDING, 22, 6, COL_WARN);
              tft.setTextColor(COL_BG, COL_WARN);
              tft.drawCentreString(String("Error: ") + lastError, DISPLAY_WIDTH/2, duckyToastCenterY(), 2);
            }
          }
          return;
        }
        if (pcfPressedEdge(ebLeft)) { page = Page::List; drawListPage(false); return; }
      }
    } else if (page == Page::Settings) {
      if (pcfPressedEdge(ebLeft)) { page = Page::List; drawListPage(false); return; }
      if (pcfPressedEdge(ebUp)) { cycleKeyboardLayout(-1); return; }
      if (pcfPressedEdge(ebDown) || pcfPressedEdge(ebRight) || pcfPressedEdge(ebSelect)) {
        cycleKeyboardLayout(1); return;
      }
    }
  }
Tap tap = readTap();
  if (!tap.has) { delay(5); return; }

  if (dialog == Dialog::ConfirmDelete) {
    int id = FeatureUI::hit(confirmBtns, 2, tap.x, tap.y);
    if (id == 0) {
      SdFileIoGuard io(1500);
      if (io.locked() && !items.empty() && mountSD() && SD.exists(items[sel].path)) {
        SD.remove(items[sel].path.c_str());
        reloadList();
        page = Page::List;
        dialog = Dialog::None;
        drawListPage(false);
      } else {
        dialog = Dialog::None;
        drawDetailsPage();
      }
    } else if (id == 1) {
      dialog = Dialog::None;
      drawDetailsPage();
    } else {

    }
    return;
  }

  handleIconTouch(tap.x, tap.y);

  if (page == Page::List) {
    bool handledFooter = false;
    if (!featureHasTouchNavBar()) {
      int id = FeatureUI::hit(listBtns, 3, tap.x, tap.y);
      if (id == 0) {
        if (!items.empty()) { page = Page::Details; drawDetailsPage(); }
        handledFooter = true;
      } else if (id == 1) {
        drawListPage(true);
        handledFooter = true;
      } else if (id == 2) {
        ducky_active = false;
        feature_exit_requested = true;
        return;
      }
    }

    if (!handledFooter) {
      int headerBottom, hintY, listTop, rowStride, maxVisibleItems, rw, rh;
      bool hasScrollbar;
      calcListLayout(headerBottom, hintY, listTop, rowStride, maxVisibleItems, hasScrollbar, rw, rh);

      int y = tap.y;
      if (y >= listTop && y < DISPLAY_HEIGHT - duckyFooterReserve()) {
        int startItem, endItem;
        calcListWindow(maxVisibleItems, startItem, endItem);
        int clickedRow = (y - listTop) / rowStride;
        int actualIdx = startItem + clickedRow;

        if (actualIdx >= 0 && actualIdx < (int)items.size()) {
          const int executeIdx = registerScriptRowTap(actualIdx, tap);
          if (executeIdx >= 0 && executeIdx < (int)items.size()) {
            if (!duckyReady()) {
              tft.fillRoundRect(PADDING, duckyToastTop(), DISPLAY_WIDTH - 2*PADDING, 22, 6, COL_WARN);
              tft.setTextColor(COL_BG, COL_WARN);
              tft.drawCentreString("Pair keyboard first", DISPLAY_WIDTH/2, duckyToastCenterY(), 2);
            } else {
              sel = executeIdx;
              bool ok = execFile(items[executeIdx].path);
              drawListPage(false);
              if (!ok) {
                tft.fillRoundRect(PADDING, duckyToastTop(), DISPLAY_WIDTH - 2*PADDING, 22, 6, COL_WARN);
                tft.setTextColor(COL_BG, COL_WARN);
                tft.drawCentreString(String("Error: ") + lastError, DISPLAY_WIDTH/2, duckyToastCenterY(), 2);
              }
            }
          } else {
            updateListSelection(actualIdx);
          }
        }
      }
    }

  } else if (page == Page::Details) {
    if (!featureHasTouchNavBar()) {
      int id = FeatureUI::hit(detailsBtns, 3, tap.x, tap.y);
      if (id == 0) {
        if (!duckyReady()) {
          tft.fillRoundRect(PADDING, duckyToastTop(), DISPLAY_WIDTH - 2*PADDING, 22, 6, COL_WARN);
          tft.setTextColor(COL_BG, COL_WARN);
          tft.drawCentreString("Pair keyboard first", DISPLAY_WIDTH/2, duckyToastCenterY(), 2);
        } else if (!items.empty()) {
          bool ok = execFile(items[sel].path);
          drawDetailsPage();
          if (!ok) {
            tft.fillRoundRect(PADDING, duckyToastTop(), DISPLAY_WIDTH - 2*PADDING, 22, 6, COL_WARN);
            tft.setTextColor(COL_BG, COL_WARN);
            tft.drawCentreString(String("Error: ") + lastError, DISPLAY_WIDTH/2, duckyToastCenterY(), 2);
          }
        }
      } else if (id == 1) {
        dialog = Dialog::ConfirmDelete;
        drawConfirmDelete();
      } else if (id == 2) {
        page = Page::List; drawListPage(false);
      }
    }
  } else if (page == Page::Settings) {
    const int topCardY = TOOLBAR_Y + TEXT_HEADER_H + 1 + 7;
    if (tap.y >= topCardY && tap.y <= topCardY + 44) {
      if (!s_usbHidMode) {
        if (ensureUsbHidReady()) {
          s_usbHidMode = true;
        }
      } else {
        s_usbHidMode = false;
        resumeBleKeyboard(DEV_NAME);
      }
      lastHeaderBleState = 0xFF;
      drawSettingsPage();
      return;
    }
    // Allow tapping < or > on the KEYBOARD LAYOUT card (y ~ 158..218)
    const int layoutCardY = TOOLBAR_Y + TEXT_HEADER_H + 1 + 7 + 49 + 46;
    if (tap.y >= layoutCardY && tap.y <= layoutCardY + 58) {
      if (tap.x < DISPLAY_WIDTH / 2) cycleKeyboardLayout(-1);
      else cycleKeyboardLayout(1);
      return;
    }
    if (!featureHasTouchNavBar()) {
      int id = FeatureUI::hit(&infoBtn, 1, tap.x, tap.y);
      if (id == 0) {
        page = Page::List; drawListPage(false);
      }
    }
  }

  delay(5);
}

// Expose internal helpers to MacroPad within the same translation unit
bool internalStartTransport(bool preferUsb) {
  mountSD();
  loadCustomKeyboardLayout();
  loadKeyboardLayoutPreference();
  if (preferUsb && ensureUsbHidReady()) {
    s_usbHidMode = true;
    return true;
  }
  s_usbHidMode = false;
  if (ensureBleStackReady()) {
    return resumeBleKeyboard(DEV_NAME);
  }
  return false;
}

bool internalToggleTransport() {
  if (!s_usbHidMode) {
    if (ensureUsbHidReady()) {
      s_usbHidMode = true;
      return true;
    }
    return false;
  }
  s_usbHidMode = false;
  if (ensureBleStackReady()) {
    return resumeBleKeyboard(DEV_NAME);
  }
  return false;
}

bool internalIsUsbMode() { return s_usbHidMode; }
bool internalIsReady() { return duckyReady(); }
const char* internalLayoutCode() { return layoutCode(selectedLayout); }
void internalCycleLayout() {
  int v = ((int)selectedLayout + 1) % (int)KeyboardLayout::Count;
  if (v == (int)KeyboardLayout::Custom && !customLayoutLoaded) v = 0;
  selectedLayout = (KeyboardLayout)v;
  activeLayout = selectedLayout;
  saveKeyboardLayoutPreference();
}
bool internalExecOneLine(const String& cmdLine, String& errOut) {
  if (!duckyReady()) { errOut = "Connect USB/BLE first"; return false; }
  uint32_t d = 0;
  String prev;
  bool did = false;
  return execLine(cmdLine, d, errOut, prev, false, did);
}

} // namespace Ducky

namespace MacroPad {

namespace {
struct PadTile {
  char label[16];
  char cmd[64];
  uint16_t accent;
};

static PadTile s_tiles[9];
static int s_sel = 0;
static int s_flashTile = -1;
static uint32_t s_flashUntilMs = 0;
static String s_statusLine;
static bool s_dirty = true;

static void loadPadTiles() {
  static const PadTile kDefaults[9] = {
      {"Copy",      "CTRL C",          D01_BLUE},
      {"Paste",     "CTRL V",          D01_MINT},
      {"Undo",      "CTRL Z",          D01_AMBER},
      {"Terminal",  "GUI R",           D01_VIOLET},
      {"Lock PC",   "GUI L",           D01_CORAL},
      {"Task Mgr",  "CTRL SHIFT ESC",  D01_AMBER},
      {"Snap Shot", "GUI SHIFT S",     D01_BLUE},
      {"Mute",      "MK_MUTE",         D01_PINK},
      {"Hello!",    "STRINGLN MK SIGNAL DIV V2.1 Ready!", D01_MINT},
  };
  for (int i = 0; i < 9; ++i) s_tiles[i] = kDefaults[i];

  SdFileIoGuard guard(800);
  if (!guard.locked()) return;
  restoreSdAfterSharedSpi();
  if (!isSDCardAvailable() || !SD.exists("/ducky/macropad.txt")) return;
  File f = SD.open("/ducky/macropad.txt", FILE_READ);
  if (!f) return;
  int idx = 0;
  while (f.available() && idx < 9) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.isEmpty() || line.startsWith("#")) continue;
    const int bar = line.indexOf('|');
    if (bar > 0) {
      String lbl = line.substring(0, bar); lbl.trim();
      String cmd = line.substring(bar + 1); cmd.trim();
      snprintf(s_tiles[idx].label, sizeof(s_tiles[idx].label), "%s", lbl.c_str());
      snprintf(s_tiles[idx].cmd, sizeof(s_tiles[idx].cmd), "%s", cmd.c_str());
      ++idx;
    }
  }
  f.close();
}

static void drawPad() {
  featureClearContent(UI_BG);
  drawStatusBar(readBatteryVoltage(), true);
  setTouchNavLabels("Mode", "Next", "Exit", "Prev", "Send");
  maintainTouchNavBar();

  tft.setTextDatum(TL_DATUM);
  tft.setTextFont(2);
  tft.setTextColor(UI_ICON, UI_BG);
  tft.setCursor(10, 22);
  tft.print("Macro Pad");

  // Transport badge [USB-HID] / [BLE-HID] + Layout badge [CS]
  const bool usb = Ducky::internalIsUsbMode();
  const bool rdy = Ducky::internalIsReady();
  tft.fillRoundRect(118, 21, 64, 20, 6, rdy ? UI_ACCENT : UI_FG);
  tft.drawRoundRect(118, 21, 64, 20, 6, rdy ? UI_ACCENT : D01_AMBER);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(rdy ? UI_ON_ACCENT : D01_AMBER, rdy ? UI_ACCENT : UI_FG);
  tft.drawString(usb ? "USB-HID" : "BLE-HID", 150, 31, 1);

  tft.fillRoundRect(186, 21, 44, 20, 6, UI_FG);
  tft.drawRoundRect(186, 21, 44, 20, 6, UI_LINE);
  tft.setTextColor(D01_BLUE, UI_FG);
  tft.drawString(Ducky::internalLayoutCode(), 208, 31, 1);
  tft.setTextDatum(TL_DATUM);

  // 3x3 Macro Grid (y = 48..248) - NÁVRH 01 tiles
  for (int i = 0; i < 9; ++i) {
    const int col = i % 3;
    const int row = i / 3;
    const int gx = 10 + col * 75;
    const int gy = 48 + row * 68;
    const bool foc = (i == s_sel);
    const bool fired = (i == s_flashTile && millis() < s_flashUntilMs);
    const uint16_t bg = fired ? UI_ACCENT : (foc ? UI_FOCUS_BG : UI_FG);
    const uint16_t border = fired ? UI_ACCENT : (foc ? UI_ACCENT : UI_LINE);

    tft.fillRoundRect(gx, gy, 70, 62, 8, bg);
    tft.drawRoundRect(gx, gy, 70, 62, 8, border);
    if (foc && !fired) {
      tft.drawRoundRect(gx + 1, gy + 1, 68, 60, 7, UI_ACCENT);
      tft.fillRect(gx + 26, gy + 57, 18, 2, UI_ACCENT);
    }
    tft.fillRoundRect(gx + 10, gy + 6, 50, 3, 1, fired ? UI_ON_ACCENT : s_tiles[i].accent);

    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(fired ? UI_ON_ACCENT : (foc ? UI_ACCENT : UI_TEXT), bg);
    tft.drawString(s_tiles[i].label, gx + 35, gy + 28, 2);

    String shortCmd(s_tiles[i].cmd);
    if (shortCmd.length() > 10) shortCmd = shortCmd.substring(0, 9) + "…";
    tft.setTextColor(fired ? UI_ON_ACCENT : UI_DIM_TEXT, bg);
    tft.drawString(shortCmd, gx + 35, gy + 48, 1);
  }
  tft.setTextDatum(TL_DATUM);

  tft.setTextFont(1);
  tft.setTextColor(rdy ? UI_ICON : ORANGE, UI_BG);
  tft.setCursor(12, 256);
  if (s_statusLine.length() > 0) {
    tft.print(s_statusLine);
  } else {
    tft.print(rdy ? "Tap any tile to send HID macro" : tr("Pair keyboard first"));
  }
}

static void fireTile(int idx) {
  s_sel = idx;
  String err;
  if (Ducky::internalExecOneLine(String(s_tiles[idx].cmd), err)) {
    s_flashTile = idx;
    s_flashUntilMs = millis() + 220u;
    s_statusLine = String("Sent: ") + s_tiles[idx].label;
    soundBeep(3200, 35);
  } else {
    s_statusLine = err;
    soundBeep(900, 70);
  }
  s_dirty = true;
}

} // namespace

void setup() {
  setTouchButtonInputEnabled(true);
  resetTouchNavHeldState();
  loadPadTiles();
  // Prefer USB-HID if TinyUSB is compiled in, else BLE-HID (toggleable in 1 tap!)
  Ducky::internalStartTransport(false);
  s_sel = 0;
  s_flashTile = -1;
  s_statusLine = "";
  s_dirty = true;
  drawPad();
  s_dirty = false;
}

void loop() {
  if (s_flashTile >= 0 && millis() >= s_flashUntilMs) {
    s_flashTile = -1;
    s_dirty = true;
  }
  if (isTouchNavButtonPressedEdge(BTN_SELECT)) {
    feature_exit_requested = true;
    return;
  }
  if (isTouchNavButtonPressedEdge(BTN_LEFT)) {
    Ducky::internalToggleTransport();
    s_statusLine = Ducky::internalIsUsbMode() ? tr("USB-HID Mode") : tr("BLE-HID Mode");
    s_dirty = true;
  } else if (isTouchNavButtonPressedEdge(BTN_DOWN)) {
    s_sel = (s_sel + 1) % 9;
    s_dirty = true;
  } else if (isTouchNavButtonPressedEdge(BTN_UP)) {
    s_sel = (s_sel + 8) % 9;
    s_dirty = true;
  } else if (isTouchNavButtonPressedEdge(BTN_RIGHT)) {
    fireTile(s_sel);
  }

  // Physical 5-way D-pad 2D navigation across the 3x3 grid
  if (isPhysicalButtonPressed(BTN_RIGHT)) { s_sel = (s_sel + 1) % 9; s_dirty = true; delay(140); }
  if (isPhysicalButtonPressed(BTN_LEFT))  { s_sel = (s_sel + 8) % 9; s_dirty = true; delay(140); }
  if (isPhysicalButtonPressed(BTN_DOWN))  { s_sel = (s_sel + 3) % 9; s_dirty = true; delay(140); }
  if (isPhysicalButtonPressed(BTN_UP))    { s_sel = (s_sel + 6) % 9; s_dirty = true; delay(140); }

  int tx = 0, ty = 0;
  if (readTouchXY(tx, ty) && ty < touchNavContentBottomY()) {
    if (ty >= 18 && ty <= 44) {
      if (tx >= 114 && tx <= 183) {
        Ducky::internalToggleTransport();
        s_statusLine = Ducky::internalIsUsbMode() ? tr("USB-HID Mode") : tr("BLE-HID Mode");
        s_dirty = true;
      } else if (tx >= 184) {
        Ducky::internalCycleLayout();
        s_dirty = true;
      }
    } else if (ty >= 48 && ty < 252) {
      const int col = (tx - 10) / 75;
      const int row = (ty - 48) / 68;
      if (col >= 0 && col < 3 && row >= 0 && row < 3) {
        fireTile(row * 3 + col);
      }
    }
    while (isTouchDownDismiss()) delay(10);
  }

  static bool s_lastReady = false;
  if (Ducky::internalIsReady() != s_lastReady) {
    s_lastReady = Ducky::internalIsReady();
    s_dirty = true;
  }

  if (s_dirty) {
    drawPad();
    s_dirty = false;
  }
  delay(15);
}

void exit() {
  Ducky::exit();
}

} // namespace MacroPad
