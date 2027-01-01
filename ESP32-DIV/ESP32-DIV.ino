#include <Arduino.h>
#include <PCF8574.h>
#include <TFT_eSPI.h>
#include <Wire.h>
#include "SettingsStore.h"
#include "Language.h"
#include "LocalizedTFT.h"
#include "Touchscreen.h"
#include "config.h"
#include "ducky.h"
#include "icon.h"
#include "ir.h"
#include "gps.h"
#include "NrfSupervisor.h"
#include "PinLock.h"
#include "rfid.h"
#include "SnakeGame.h"
#include "PongGame.h"
#include "TetrisGame.h"
#include "BreakoutGame.h"
#include "SpaceInvadersGame.h"
#include "MissileCommandGame.h"
#include "ConnectFourGame.h"
#include "BlackjackGame.h"
#include "FiveCardDrawGame.h"
#include "EightBallGame.h"
#include "GameFrameBuffer.h"
#include "RfAndGpsTools.h"
#include "SystemEnhancements.h"
#include "shared.h"
#include "utils.h"

#if !BOARD_HAS_ESP32S3
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"
#endif

LocalizedTFT tft;

PCF8574 pcf(PCF8574_I2C_ADDR);

void setBrightness(uint8_t value) {
  ledcWrite(PWM_CHANNEL, value);
}

bool feature_exit_requested = false;

const int NUM_MENU_ITEMS = 8;
const char *menu_items[NUM_MENU_ITEMS] = {
    "WiFi",
    "2.4GHz",
    "More",
    "Settings",
    "Bluetooth",
    "SubGHz",
    "Tools",
    "About"};

const MkMainMenuIcon main_menu_icons[NUM_MENU_ITEMS] = {
    MkMainMenuIcon::Wifi,
    MkMainMenuIcon::Radio24,
    MkMainMenuIcon::More,
    MkMainMenuIcon::Settings,
    MkMainMenuIcon::Bluetooth,
    MkMainMenuIcon::SubGhz,
    MkMainMenuIcon::Tools,
    MkMainMenuIcon::About};

int current_menu_index = 0;
bool is_main_menu = false;

const int NUM_SUBMENU_ITEMS = 13;
const char *submenu_items[NUM_SUBMENU_ITEMS] = {
    "Packet Monitor",
    "Beacon Spammer",
    "WiFi Deauther",
    "Probe Request Flood",
    "Deauth Detector",
    "WiFi Scanner",
    "Captive Portal",
    "Hidden SSID Revealer",
    "WPS Scanner",
    "ARP Scanner",
    "Karma Attack",
    "2.4GHz Waterfall",
    "Back to Main Menu"};

// WiFi submenu is split across two pages (features after Hidden SSID on page 2).
// Bottom row: icon | Main Menu                 Next/Prev Page | icon
static constexpr int WIFI_PAGE0_FEATURES = 8;
static constexpr int WIFI_PAGE1_FEATURES = 4;
static int wifi_submenu_page = 0;

const char *wifi_page0_items[WIFI_PAGE0_FEATURES] = {
    "Packet Monitor",
    "Beacon Spammer",
    "WiFi Deauther",
    "Probe Request Flood",
    "Deauth Detector",
    "WiFi Scanner",
    "Captive Portal",
    "Hidden SSID Revealer"};

const char *wifi_page1_items[WIFI_PAGE1_FEATURES] = {
    "WPS Scanner",
    "ARP Scanner",
    "Karma Attack",
    "2.4GHz Waterfall"};

// Bluetooth submenu uses the same paged footer layout as WiFi.
static constexpr int BT_PAGE0_FEATURES = 8;
static constexpr int BT_PAGE1_FEATURES = 5;
static int bluetooth_submenu_page = 0;

const char *bluetooth_page0_items[BT_PAGE0_FEATURES] = {
    "BLE Jammer",
    "BLE Spoofer",
    "BLE Spam All",
    "Apple Juice",
    "Sour Apple",
    "AirTag Spoofer",
    "AirTag Sniffer",
    "FindMy Attacks"};

const char *bluetooth_page1_items[BT_PAGE1_FEATURES] = {
    "Sniffer",
    "BLE Scanner",
    "BLE Rubber Ducky",
    "Skimmer Detect",
    "Macro Pad"};

static FeatureUI::Button s_pagedFooterBtns[2];
static int s_pagedFooterFocus = -1;  // 0=back, 1=page btn, -1=none

const int nrf_NUM_SUBMENU_ITEMS = 7;
const char *nrf_submenu_items[nrf_NUM_SUBMENU_ITEMS] = {
    "Scanner",
    "Proto Kill",
    "ESB Sniffer",
    "ESB Replay",
    "MouseJack Scan",
    "MouseJack Inject",
    "Back to Main Menu"};

const int subghz_NUM_SUBMENU_ITEMS = 8;
const char *subghz_submenu_items[subghz_NUM_SUBMENU_ITEMS] = {
    "Replay Attack",
    "SubGHz Jammer",
    "De Bruijn / Brute",
    "Jamming Detector",
    "Saved Profile",
    "RF Waterfall",
    "Pulse Analyzer",
    "Back to Main Menu"};

const int tools_NUM_SUBMENU_ITEMS = 8;
const char *tools_submenu_items[tools_NUM_SUBMENU_ITEMS] = {
    "Serial Monitor",
    "Touch Calibrate",
    "SD File Manager",
    "Web/USB SD Drive",
    "Power & Screen",
    "NRF Tuning",
    "PIN Device Lock",
    "Back to Main Menu"};

static constexpr uint8_t OTHER_LAYER_HOME = 0;
static constexpr uint8_t OTHER_LAYER_IR   = 1;
static constexpr uint8_t OTHER_LAYER_RFID = 2;
static constexpr uint8_t OTHER_LAYER_GPS  = 3;
static constexpr uint8_t OTHER_LAYER_GAMES = 4;

const int other_NUM_SUBMENU_ITEMS = 6;
static constexpr int OTHER_GRID_COLS = 2;
const char *other_submenu_items[other_NUM_SUBMENU_ITEMS] = {
    "IR Remote",
    "RFID/NFC",
    "GPS",
    "Games",
    "Favorites",
    "Main Menu"};

const int rfid_NUM_SUBMENU_ITEMS = 10;
const char *rfid_submenu_items[rfid_NUM_SUBMENU_ITEMS] = {
    "Card Reader",
    "Card Clone",
    "Erase",
    "Dump",
    "Decode Access",
    "Jam Reader",
    "Tag Disrupt",
    "Disrupt Emulate",
    "NDEF & QR Studio",
    "Back to Main Menu"};

const int gps_NUM_SUBMENU_ITEMS = 5;
const char *gps_submenu_items[gps_NUM_SUBMENU_ITEMS] = {
    "Wardriver",
    "Satellite Scanner",
    "GPX Track Logger",
    "Waypoint Compass",
    "Back to Main Menu"};

static constexpr int games_NUM_SUBMENU_ITEMS = 11;
const char *games_submenu_items[games_NUM_SUBMENU_ITEMS] = {
    "Snake",
    "Pong",
    "Tetris",
    "Breakout",
    "Space Invaders",
    "Missile Command",
    "Connect Four",
    "Blackjack",
    "Five Card Draw",
    "8 Ball Pool",
    "Back to Main Menu"};

const int ir_NUM_SUBMENU_ITEMS = 5;
const char *ir_submenu_items[ir_NUM_SUBMENU_ITEMS] = {
    "Record",
    "Saved Profile",
    "Universal Controller",
    "Learning Remote",
    "Back to Main Menu"};

const int about_NUM_SUBMENU_ITEMS = 1;
const char *about_submenu_items[about_NUM_SUBMENU_ITEMS] = {
    "Back to Main Menu"};

const int setting_NUM_SUBMENU_ITEMS = 1;
const char *setting_submenu_items[setting_NUM_SUBMENU_ITEMS] = {
    "Back to Main Menu"};

int current_submenu_index = 0;
bool in_sub_menu = false;
int last_submenu_index = -1;
bool submenu_initialized = false;
uint8_t other_layer = OTHER_LAYER_HOME;
int last_other_menu_index = -1;
bool other_menu_grid_initialized = false;

const char **active_submenu_items = nullptr;
int active_submenu_size = 0;

const unsigned char *wifi_submenu_icons[NUM_SUBMENU_ITEMS] = {
    bitmap_icon_wifi,
    bitmap_icon_antenna,
    bitmap_icon_wifi_jammer,
    bitmap_icon_Skull_3,
    bitmap_icon_eye2,
    bitmap_icon_jammer,
    bitmap_icon_bash,
    bitmap_icon_eye_blind,
    bitmap_icon_key,
    bitmap_icon_list,
    bitmap_icon_devil,
    bitmap_icon_window_oscillograph,
    bitmap_icon_go_back
};

const unsigned char *wifi_page0_icons[WIFI_PAGE0_FEATURES] = {
    bitmap_icon_wifi,
    bitmap_icon_antenna,
    bitmap_icon_wifi_jammer,
    bitmap_icon_Skull_3,
    bitmap_icon_eye2,
    bitmap_icon_jammer,
    bitmap_icon_bash,
    bitmap_icon_eye_blind
};

const unsigned char *wifi_page1_icons[WIFI_PAGE1_FEATURES] = {
    bitmap_icon_key,
    bitmap_icon_list,
    bitmap_icon_devil,
    bitmap_icon_window_oscillograph
};

const unsigned char *bluetooth_page0_icons[BT_PAGE0_FEATURES] = {
    bitmap_icon_ble_jammer,
    bitmap_icon_spoofer,
    bitmap_icon_Wireless_4,
    bitmap_icon_apple,
    bitmap_icon_apple,
    bitmap_icon_tags,
    bitmap_icon_magnifying_glass,
    bitmap_icon_tags
};

const unsigned char *bluetooth_page1_icons[BT_PAGE1_FEATURES] = {
    bitmap_icon_analyzer,
    bitmap_icon_graph,
    bitmap_icon_rubber_ducky,
    bitmap_icon_Wireless_4,
    bitmap_icon_selection
};

const unsigned char *nrf_submenu_icons[nrf_NUM_SUBMENU_ITEMS] = {
    bitmap_icon_scanner,
    bitmap_icon_kill,
    bitmap_icon_analyzer,
    bitmap_icon_follow,
    bitmap_icon_magnifying_glass,
    bitmap_icon_key,
    bitmap_icon_go_back
};

const unsigned char *subghz_submenu_icons[subghz_NUM_SUBMENU_ITEMS] = {
    bitmap_icon_antenna,
    bitmap_icon_no_signal,
    bitmap_icon_graph_self_loop,
    bitmap_icon_Voice_Id,
    bitmap_icon_list,
    bitmap_icon_window_oscillograph,
    bitmap_icon_chart_dot,
    bitmap_icon_go_back
};

const unsigned char *tools_submenu_icons[tools_NUM_SUBMENU_ITEMS] = {
    bitmap_icon_bash,
    bitmap_icon_follow,
    bitmap_icon_undo,
    bitmap_icon_document_gear,
    bitmap_icon_contrast,
    bitmap_icon_antenna,
    bitmap_icon_lock_closed,
    bitmap_icon_go_back
};

const unsigned char *other_submenu_icons[other_NUM_SUBMENU_ITEMS] = {
    bitmap_icon_led,
    bitmap_icon_rfid_chip,
    bitmap_icon_satellite,
    bitmap_icon_dot_matrix,
    bitmap_icon_bell,
    bitmap_icon_go_back
};

static int otherHomeCount() {
    return other_NUM_SUBMENU_ITEMS;
}

static const char** otherHomeItems() {
    return other_submenu_items;
}

static const unsigned char** otherHomeIcons() {
    return other_submenu_icons;
}

// Canonical action: 0=IR, 1=RFID, 2=GPS, 3=Games, 4=Back.
static int otherHomeAction(int visibleIndex) {
    return visibleIndex;
}

const unsigned char *rfid_submenu_icons[rfid_NUM_SUBMENU_ITEMS] = {
    bitmap_icon_magnifying_glass,
    bitmap_icon_follow,
    bitmap_icon_recycle,
    bitmap_icon_dot_matrix,
    bitmap_icon_key,
    bitmap_icon_kill,
    bitmap_icon_flash,
    bitmap_icon_devil,
    bitmap_icon_dot_matrix,
    bitmap_icon_go_back
};

const unsigned char *gps_submenu_icons[gps_NUM_SUBMENU_ITEMS] = {
    bitmap_icon_satellite,
    bitmap_icon_satellite_dish,
    bitmap_icon_chart_dot,
    bitmap_icon_follow,
    bitmap_icon_go_back
};

const unsigned char *games_submenu_icons[games_NUM_SUBMENU_ITEMS] = {
    bitmap_icon_game_snake,
    bitmap_icon_game_pong,
    bitmap_icon_game_tetris,
    bitmap_icon_game_breakout,
    bitmap_icon_game_invaders,
    bitmap_icon_game_missile,
    bitmap_icon_game_connect4,
    bitmap_icon_game_blackjack,
    bitmap_icon_game_poker,
    bitmap_icon_game_pool,
    bitmap_icon_go_back
};

const unsigned char *ir_submenu_icons[ir_NUM_SUBMENU_ITEMS] = {
    bitmap_icon_led,
    bitmap_icon_list,
    bitmap_icon_remote_control,
    bitmap_icon_remote_control,
    bitmap_icon_go_back
};

const unsigned char *about_submenu_icons[about_NUM_SUBMENU_ITEMS] = {
    bitmap_icon_go_back
};

const unsigned char *setting_submenu_icons[setting_NUM_SUBMENU_ITEMS] = {
    bitmap_icon_go_back
};

const unsigned char **active_submenu_icons = nullptr;

static int wifiFeatureCount() {
    return (wifi_submenu_page == 0) ? WIFI_PAGE0_FEATURES : WIFI_PAGE1_FEATURES;
}

static int bluetoothFeatureCount() {
    return (bluetooth_submenu_page == 0) ? BT_PAGE0_FEATURES : BT_PAGE1_FEATURES;
}

static int pagedFeatureCount() {
    if (current_menu_index == 4) {
        return bluetoothFeatureCount();
    }
    return wifiFeatureCount();
}

static int* pagedSubmenuPage() {
    return (current_menu_index == 4) ? &bluetooth_submenu_page : &wifi_submenu_page;
}

// Bottom row: [icon | Main Menu] ........ [Next/Prev Page | icon]
static int pagedBackBtnIndex() {
    return pagedFeatureCount();
}

static int pagedPageBtnIndex() {
    return pagedFeatureCount() + 1;
}

static int pagedNavRowY() {
    return tft.height() - 30;
}

static const char* pagedPageBtnLabel() {
    return (*pagedSubmenuPage() == 0) ? "Next Page" : "Prev Page";
}

static const unsigned char* pagedPageBtnIcon() {
    return (*pagedSubmenuPage() == 0) ? bitmap_icon_navigate_right : bitmap_icon_navigate_left;
}

static void layoutPagedFooterButtons() {
    const int y = pagedNavRowY();
    const int mid = tft.width() / 2;
    s_pagedFooterBtns[0] = {
        0, (int16_t)y, (int16_t)mid, 28,
        "Main Menu", FeatureUI::ButtonStyle::Secondary, false};
    s_pagedFooterBtns[1] = {
        (int16_t)mid, (int16_t)y, (int16_t)(tft.width() - mid), 28,
        pagedPageBtnLabel(), FeatureUI::ButtonStyle::Secondary, false};
}

static void drawD01Chevron(int16_t cx, int16_t cy, int8_t dirX, int8_t dirY,
                           uint16_t col) {
  if (dirX < 0) {
    // Left arrow '←'
    tft.drawLine(cx - 4, cy, cx + 4, cy, col);
    tft.drawLine(cx - 4, cy + 1, cx + 4, cy + 1, col);
    tft.drawLine(cx - 4, cy, cx - 1, cy - 3, col);
    tft.drawLine(cx - 4, cy + 1, cx - 1, cy + 4, col);
  } else if (dirX > 0) {
    // Right chevron '>'
    tft.drawLine(cx - 2, cy - 4, cx + 2, cy, col);
    tft.drawLine(cx + 2, cy, cx - 2, cy + 4, col);
    tft.drawLine(cx - 1, cy - 4, cx + 3, cy, col);
    tft.drawLine(cx + 3, cy, cx - 1, cy + 4, col);
  } else if (dirY < 0) {
    // Up chevron '∧'
    tft.drawLine(cx - 4, cy + 2, cx, cy - 2, col);
    tft.drawLine(cx, cy - 2, cx + 4, cy + 2, col);
    tft.drawLine(cx - 4, cy + 3, cx, cy - 1, col);
    tft.drawLine(cx, cy - 1, cx + 4, cy + 3, col);
  } else if (dirY > 0) {
    // Down chevron '∨'
    tft.drawLine(cx - 4, cy - 2, cx, cy + 2, col);
    tft.drawLine(cx, cy + 2, cx + 4, cy - 2, col);
    tft.drawLine(cx - 4, cy - 1, cx, cy + 3, col);
    tft.drawLine(cx, cy + 3, cx + 4, cy - 1, col);
  }
}

static void drawPagedFooterButtons() {
    // NÁVRH 01 Paged Submenu Footer (ESP32-DIV-Design-01.pdf 024, 025):
    // Top hairline, left '← Main Menu', center vertical divider, right 'Next >' / '< Prev'.
    layoutPagedFooterButtons();
    const int y = pagedNavRowY();
    const int rowH = 29;
    const int mid = tft.width() / 2;
    tft.fillRect(0, y - 1, tft.width(), rowH + 1, UI_BG);
    tft.drawFastHLine(0, y - 1, tft.width(), UI_LINE);
    tft.drawFastVLine(mid, y + 5, rowH - 10, UI_LINE);

    if (s_pagedFooterFocus == 0) {
        tft.fillRoundRect(4, y + 2, mid - 8, rowH - 4, 6, UI_FOCUS_BG);
        tft.drawRoundRect(4, y + 2, mid - 8, rowH - 4, 6, UI_ACCENT);
    }
    if (s_pagedFooterFocus == 1) {
        tft.fillRoundRect(mid + 4, y + 2, mid - 8, rowH - 4, 6, UI_FOCUS_BG);
        tft.drawRoundRect(mid + 4, y + 2, mid - 8, rowH - 4, 6, UI_ACCENT);
    }

    tft.setTextFont(2);
    tft.setTextSize(1);

    {
        const uint16_t bg = (s_pagedFooterFocus == 0) ? UI_FOCUS_BG : UI_BG;
        const uint16_t fg = (s_pagedFooterFocus == 0) ? UI_ACCENT : UI_TEXT;
        drawD01Chevron(16, y + rowH / 2, -1, 0, UI_ACCENT);
        tft.setTextDatum(ML_DATUM);
        tft.setTextColor(fg, bg);
        tft.drawString(tr("Main Menu"), 28, y + rowH / 2, 2);
    }

    {
        const bool isNext = (*pagedSubmenuPage() == 0);
        const uint16_t bg = (s_pagedFooterFocus == 1) ? UI_FOCUS_BG : UI_BG;
        const uint16_t fg = (s_pagedFooterFocus == 1) ? UI_ACCENT : UI_TEXT;
        tft.setTextColor(fg, bg);
        if (isNext) {
            tft.setTextDatum(MR_DATUM);
            tft.drawString(tr("Next Page"), tft.width() - 24, y + rowH / 2, 2);
            drawD01Chevron(tft.width() - 14, y + rowH / 2, 1, 0,
                           (s_pagedFooterFocus == 1) ? UI_ACCENT : UI_DIM_TEXT);
        } else {
            drawD01Chevron(mid + 14, y + rowH / 2, -1, 0,
                           (s_pagedFooterFocus == 1) ? UI_ACCENT : UI_DIM_TEXT);
            tft.setTextDatum(ML_DATUM);
            tft.drawString(tr("Prev Page"), mid + 24, y + rowH / 2, 2);
        }
    }
    tft.setTextDatum(TL_DATUM);
}

static void applyWifiSubmenuPage() {
    if (wifi_submenu_page == 0) {
        active_submenu_items = wifi_page0_items;
        active_submenu_icons = wifi_page0_icons;
    } else {
        active_submenu_items = wifi_page1_items;
        active_submenu_icons = wifi_page1_icons;
    }
    active_submenu_size = wifiFeatureCount() + 2;
    if (current_submenu_index >= active_submenu_size) {
        current_submenu_index = 0;
    }
    s_pagedFooterFocus = -1;
    last_submenu_index = -1;
    submenu_initialized = false;
}

static void applyBluetoothSubmenuPage() {
    if (bluetooth_submenu_page == 0) {
        active_submenu_items = bluetooth_page0_items;
        active_submenu_icons = bluetooth_page0_icons;
    } else {
        active_submenu_items = bluetooth_page1_items;
        active_submenu_icons = bluetooth_page1_icons;
    }
    active_submenu_size = bluetoothFeatureCount() + 2;
    if (current_submenu_index >= active_submenu_size) {
        current_submenu_index = 0;
    }
    s_pagedFooterFocus = -1;
    last_submenu_index = -1;
    submenu_initialized = false;
}

static void applyGamesSubmenuPage() {
    active_submenu_items = games_submenu_items;
    active_submenu_icons = games_submenu_icons;
    active_submenu_size = games_NUM_SUBMENU_ITEMS;
    if (current_submenu_index >= active_submenu_size) current_submenu_index = 0;
    last_submenu_index = -1;
    submenu_initialized = false;
}

void updateActiveSubmenu() {
    switch (current_menu_index) {
        case 0:
            wifi_submenu_page = 0;
            current_submenu_index = 0;
            applyWifiSubmenuPage();
            break;
        case 1:
            active_submenu_items = nrf_submenu_items;
            active_submenu_size = nrf_NUM_SUBMENU_ITEMS;
            active_submenu_icons = nrf_submenu_icons;
            break;
        case 2:
            if (other_layer == OTHER_LAYER_HOME) {
                active_submenu_items = otherHomeItems();
                active_submenu_size = otherHomeCount();
                active_submenu_icons = otherHomeIcons();
            } else if (other_layer == OTHER_LAYER_IR) {
                active_submenu_items = ir_submenu_items;
                active_submenu_size = ir_NUM_SUBMENU_ITEMS;
                active_submenu_icons = ir_submenu_icons;
            } else if (other_layer == OTHER_LAYER_RFID) {
                active_submenu_items = rfid_submenu_items;
                active_submenu_size = rfid_NUM_SUBMENU_ITEMS;
                active_submenu_icons = rfid_submenu_icons;
            } else if (other_layer == OTHER_LAYER_GPS) {
                active_submenu_items = gps_submenu_items;
                active_submenu_size = gps_NUM_SUBMENU_ITEMS;
                active_submenu_icons = gps_submenu_icons;
            } else if (other_layer == OTHER_LAYER_GAMES) {
                applyGamesSubmenuPage();
            } else {
                active_submenu_items = otherHomeItems();
                active_submenu_size = otherHomeCount();
                active_submenu_icons = otherHomeIcons();
            }
            break;
        case 3:
            active_submenu_items = nullptr;
            active_submenu_size = 0;
            active_submenu_icons = nullptr;
            break;
        case 4:
            bluetooth_submenu_page = 0;
            current_submenu_index = 0;
            applyBluetoothSubmenuPage();
            break;
        case 5:
            active_submenu_items = subghz_submenu_items;
            active_submenu_size = subghz_NUM_SUBMENU_ITEMS;
            active_submenu_icons = subghz_submenu_icons;
            break;
        case 6:
            active_submenu_items = tools_submenu_items;
            active_submenu_size = tools_NUM_SUBMENU_ITEMS;
            active_submenu_icons = tools_submenu_icons;
            break;
        case 7:
            active_submenu_items = nullptr;
            active_submenu_size = 0;
            active_submenu_icons = nullptr;
            break;

        default:
            active_submenu_items = nullptr;
            active_submenu_size = 0;
            active_submenu_icons = nullptr;
            break;
    }
}

static bool touchButtonInputEnabled = false;
static bool touchButtonCueDrawn = false;
static bool s_touchNavLabelsConfigured = false;
static bool s_touchNavHeld[5] = {false, false, false, false, false};
static bool s_menuTouchNeedsRelease = false;
// A SELECT edge is used to enter a menu/feature.  Keep that same physical or
// touch press from being observed as the feature's level-triggered Exit action
// until every SELECT source has been released once.
static bool s_selectPressConsumedUntilRelease = false;
#if HAS_PCF8574_BUTTONS
static bool s_pcfButtonLastState[8] = {false, false, false, false, false, false, false, false};
#endif
static FeatureUI::Button s_touchNavBtns[5];
static const char* s_touchNavLabels[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
static constexpr int16_t TOUCH_NAV_BAR_H = (FeatureUI::FOOTER_H * 4) / 5;  // 20% shorter than footer

static int touchNavPinForIndex(int idx) {
  switch (idx) {
    case 0: return BTN_LEFT;
    case 1: return BTN_DOWN;
    case 2: return BTN_SELECT;
    case 3: return BTN_UP;
    case 4: return BTN_RIGHT;
    default: return -1;
  }
}

void setTouchButtonInputEnabled(bool enabled) {
  if (touchButtonInputEnabled != enabled) {
    touchButtonCueDrawn = false;
    if (!enabled) {
      // A feature is returning to a menu. Do not let the finger that pressed
      // Exit become an immediate tap on the menu underneath it.
      s_menuTouchNeedsRelease = true;
      for (int i = 0; i < 5; ++i) {
        s_touchNavLabels[i] = nullptr;
      }
      s_touchNavLabelsConfigured = false;
      for (int i = 0; i < 5; ++i) {
        s_touchNavHeld[i] = false;
      }
    }
  }
  touchButtonInputEnabled = enabled;
#if TOUCH_BUTTON_CUE_ENABLED
  if (enabled && feature_active) {
    drawTouchNavBar();
    touchButtonCueDrawn = true;
  }
#endif
}

bool featureHasTouchNavBar() {
#if TOUCH_BUTTON_CUE_ENABLED
  return touchButtonInputEnabled && feature_active;
#else
  return false;
#endif
}

void setTouchNavLabels(const char* left, const char* down, const char* center,
                       const char* up, const char* right) {
  s_touchNavLabels[0] = left;
  s_touchNavLabels[1] = down;
  s_touchNavLabels[2] = center;
  s_touchNavLabels[3] = up;
  s_touchNavLabels[4] = right;
  s_touchNavLabelsConfigured = true;
  invalidateTouchButtonCue();
}

void invalidateTouchButtonCue() {
  touchButtonCueDrawn = false;
}

void resetTouchNavHeldState() {
  for (int i = 0; i < 5; ++i) {
    s_touchNavHeld[i] = false;
  }
}

static bool readMenuTouchXY(int& x, int& y) {
  const bool down = readTouchXY(x, y);
  if (s_menuTouchNeedsRelease) {
    if (!down) s_menuTouchNeedsRelease = false;
    return false;
  }
  return down;
}

void redrawTouchButtonBar() {
  invalidateTouchButtonCue();
  drawTouchButtonCue();
}

static void layoutTouchNavBtns() {
  const int barY = tft.height() - TOUCH_NAV_BAR_H;
  const int barH = TOUCH_NAV_BAR_H;
  const int totalW = tft.width();
  const int cellW = totalW / 5;

  for (int i = 0; i < 5; ++i) {
    const int x = i * cellW;
    const int w = (i == 4) ? (totalW - x) : cellW;
    s_touchNavBtns[i] = {
      (int16_t)x, (int16_t)barY, (int16_t)w, (int16_t)barH,
      nullptr, FeatureUI::ButtonStyle::Secondary, false};
  }
}

static const char* compactTouchNavKey(const char* label) {
  if (!label || uiLanguage() == UiLanguage::English) return label;
  struct NavKey { const char* source; const char* compact; };
  static constexpr NavKey keys[] = {
    {"Scan", "@nav.scan"},       {"Rescan", "@nav.rescan"},
    {"Prev", "@nav.prev"},       {"Next", "@nav.next"},
    {"View", "@nav.view"},       {"Back", "@nav.back"},
    {"Exit", "@nav.exit"},       {"Open", "@nav.open"},
    {"Refresh", "@nav.refresh"}, {"Reload", "@nav.refresh"},
    {"Start", "@nav.start"},     {"Stop", "@nav.stop"},
    {"Save", "@nav.save"},       {"Send", "@nav.send"},
    {"Toggle", "@nav.toggle"},   {"Auto", "@nav.auto"},
    {"Clear", "@nav.clear"},     {"Pause", "@nav.pause"},
    {"Play", "@nav.play"},       {"Run", "@nav.run"},
    {"Delete", "@nav.delete"},   {"Del", "@nav.delete"},
    {"Cancel", "@nav.cancel"},
  };
  for (const NavKey& key : keys) {
    if (strcmp(label, key.source) == 0) return key.compact;
  }
  return label;
}

static void removeLastUtf8CodePoint(String& text) {
  int pos = (int)text.length() - 1;
  while (pos > 0 && (((uint8_t)text[pos] & 0xC0u) == 0x80u)) --pos;
  if (pos >= 0) text.remove((unsigned int)pos);
}

static String fitTouchNavLabel(const char* label, int maxWidth) {
  if (!label || !label[0]) {
    return String();
  }
  String out = tr(compactTouchNavKey(label));
  if (tft.textWidth(out, 1) <= maxWidth) {
    return out;
  }
  while (out.length() > 1 && tft.textWidth(out + "…", 1) > maxWidth) {
    removeLastUtf8CodePoint(out);
  }
  return out + "…";
}

static void drawTouchNavBar() {
  // NÁVRH 01 5-zone bottom touch navigation bar (ESP32-DIV-Design-01.pdf 012, 013, 042):
  // Recessed slate strip, top hairline, 4 short vertical dividers, crisp vector icons.
  const int barY = tft.height() - TOUCH_NAV_BAR_H;
  const int barH = TOUCH_NAV_BAR_H;
  const int barW = tft.width();

  layoutTouchNavBtns();

  tft.fillRect(0, barY, barW, barH, UI_LABLE);
  tft.drawFastHLine(0, barY, barW, UI_LINE);

  for (int i = 0; i < 5; ++i) {
    const auto& b = s_touchNavBtns[i];
    if (i > 0) {
      tft.drawFastVLine(b.x, barY + 5, barH - 10, UI_LINE);
    }

    const int cx = b.x + b.w / 2;
    const int cy = b.y + b.h / 2;

    if (s_touchNavLabels[i] && s_touchNavLabels[i][0]) {
      tft.setTextDatum(MC_DATUM);
      uint16_t txtColor = (i == 2) ? UI_ACCENT : UI_TEXT;
      if (strcmp(s_touchNavLabels[i], "Delete") == 0 ||
          strcmp(s_touchNavLabels[i], "Del") == 0) {
        txtColor = D01_CORAL;
      }
      tft.setTextColor(txtColor, UI_LABLE);
      const String fit = fitTouchNavLabel(s_touchNavLabels[i], b.w - 6);
      tft.drawString(fit, cx, cy, 1);
    } else {
      const bool inactiveSlot = s_touchNavLabelsConfigured && !s_touchNavLabels[i];
      if (inactiveSlot) {
        tft.fillCircle(cx - 4, cy, 1, UI_LINE);
        tft.fillCircle(cx,     cy, 1, UI_LINE);
        tft.fillCircle(cx + 4, cy, 1, UI_LINE);
      } else {
        const uint16_t col = (i == 2) ? UI_ACCENT : UI_TEXT;
        switch (i) {
          case 0: drawD01Chevron(cx, cy, -1, 0, col); break;
          case 1: drawD01Chevron(cx, cy, 0, 1, col); break;
          case 2:
            tft.drawRoundRect(cx - 5, cy - 5, 11, 11, 3, col);
            tft.fillCircle(cx, cy, 2, col);
            break;
          case 3: drawD01Chevron(cx, cy, 0, -1, col); break;
          case 4: drawD01Chevron(cx, cy, 1, 0, col); break;
        }
      }
    }
  }

  tft.setTextDatum(TL_DATUM);
  tft.setTextFont(1);
  tft.setTextSize(1);
  tft.setTextColor(UI_TEXT, FEATURE_BG);
}

void maintainTouchNavBar() {
  PowerAndScreen::serviceBackgroundCapture();
#if TOUCH_BUTTON_CUE_ENABLED
  if (!touchButtonInputEnabled || !feature_active || touchButtonCueDrawn) {
    return;
  }
  drawTouchNavBar();
  touchButtonCueDrawn = true;
#endif
}

void featureClearContent(uint16_t color) {
  const int bottom = touchNavContentBottomY();
  if (bottom > 0) {
    tft.fillRect(0, 0, tft.width(), bottom, color);
  } else {
    tft.fillScreen(color);
  }
}

int16_t touchNavReservedHeight() {
#if TOUCH_BUTTON_CUE_ENABLED
  if (touchButtonInputEnabled && feature_active) {
    return TOUCH_NAV_BAR_H;
  }
#endif
  return 0;
}

int16_t touchNavContentBottomY() {
  return (int16_t)(tft.height() - touchNavReservedHeight());
}

void drawTouchButtonCue() {
#if TOUCH_BUTTON_CUE_ENABLED
  if (!touchButtonInputEnabled || !feature_active) {
    return;
  }
  drawTouchNavBar();
  touchButtonCueDrawn = true;
#endif
}

static int touchNavIndexForPin(int buttonPin) {
  for (int i = 0; i < 5; ++i) {
    if (touchNavPinForIndex(i) == buttonPin) {
      return i;
    }
  }
  return -1;
}

static bool isTouchNavSlotDown(int idx) {
  if (idx < 0 || !feature_active || !touchButtonInputEnabled) {
    return false;
  }

  int x = 0;
  int y = 0;
  if (!readTouchXYDismiss(x, y)) {
    return false;
  }

  layoutTouchNavBtns();

  const int stripTop = tft.height() - TOUCH_NAV_BAR_H;
  if (y < stripTop) {
    return false;
  }

  return FeatureUI::hit(s_touchNavBtns, 5, x, y) == idx;
}

bool isPhysicalButtonPressed(int buttonPin) {
#if HAS_PCF8574_BUTTONS
  // readPcfButtonPressedStable() also owns the delayed recovery path.  Calling
  // it while the address is temporarily unknown lets the physical controls
  // come back after a brownout or a failed boot-time I2C probe.
  return readPcfButtonPressedStable(buttonPin);
#endif
  return false;
}

bool isTouchNavButtonPressed(int buttonPin) {
  const int idx = touchNavIndexForPin(buttonPin);
  if (idx < 0) {
    return false;
  }
  return isTouchNavSlotDown(idx);
}

bool isButtonPressed(int buttonPin) {
  const bool physicalDown = isPhysicalButtonPressed(buttonPin);
  const bool touchDown = isTouchNavButtonPressed(buttonPin);

  if (buttonPin == BTN_SELECT && s_selectPressConsumedUntilRelease) {
    if (!physicalDown && !touchDown) {
      s_selectPressConsumedUntilRelease = false;
    }
    return false;
  }
  return physicalDown || touchDown;
}

bool isTouchNavButtonPressedEdge(int buttonPin) {
  if (!feature_active || !touchButtonInputEnabled) {
    return false;
  }

  const int navIdx = touchNavIndexForPin(buttonPin);
  if (navIdx < 0) {
    return false;
  }

  const bool down = isTouchNavSlotDown(navIdx);
  const bool edge = down && !s_touchNavHeld[navIdx];
  s_touchNavHeld[navIdx] = down;
  return edge;
}

bool isButtonPressedEdge(int buttonPin) {
  PowerAndScreen::serviceBackgroundCapture();
#if HAS_PCF8574_BUTTONS
  static uint32_t s_lastAcceptedEdgeMs[8] = {};
  const int idx = buttonPin % 8;
  const bool cur = readPcfButtonPressedStable(buttonPin);
  const bool edge = cur && !s_pcfButtonLastState[idx];
  s_pcfButtonLastState[idx] = cur;
  if (edge) {
    const uint32_t now = millis();
    const uint32_t guardMs = (buttonPin == BTN_SELECT) ? 280u : 90u;
    if (s_lastAcceptedEdgeMs[idx] == 0u ||
        (uint32_t)(now - s_lastAcceptedEdgeMs[idx]) >= guardMs) {
      s_lastAcceptedEdgeMs[idx] = now;
      if (buttonPin == BTN_SELECT) {
        s_selectPressConsumedUntilRelease = true;
      }
      return true;
    }
  }
#endif

  const bool touchEdge = isTouchNavButtonPressedEdge(buttonPin);
  if (touchEdge && buttonPin == BTN_SELECT) {
    s_selectPressConsumedUntilRelease = true;
  }
  return touchEdge;
}

bool featureExitButtonPressed() {
  PowerAndScreen::serviceBackgroundCapture();
  return isButtonPressed(BTN_SELECT);
}

static void showFeatureUnavailable(const char* featureName, const char* requirement) {
  feature_active = false;
  feature_exit_requested = false;
  showNotification(featureName, requirement);
  delay(250);
}

static void runBleDuckyFeature() {
#if FEATURE_BLE_DUCKY
  // Ducky does not use the common RF start cue, so apply the same foreground
  // lifecycle fence explicitly before it touches BLE and SD.
  pauseBackgroundRadioTasks();
  current_submenu_index = 5;
  in_sub_menu = true;
  feature_active = true;
  feature_exit_requested = false;
  Ducky::enter();
  while (current_submenu_index == 5 && !feature_exit_requested) {
      current_submenu_index = 5;
      in_sub_menu = true;
      Ducky::loop();
  }

  Ducky::exit();
  current_submenu_index = 2;
  if (feature_exit_requested) {
      in_sub_menu = true;
      is_main_menu = false;
      submenu_initialized = false;
      feature_active = false;
      feature_exit_requested = false;
      displaySubmenu();
      delay(200);
  }
#else
  showFeatureUnavailable("BLE Rubber Ducky", "This feature requires ESP32-S3.");
#endif
}

static void runMacroPadFeature() {
  pauseBackgroundRadioTasks();
  in_sub_menu = true;
  feature_active = true;
  feature_exit_requested = false;
  MacroPad::setup();
  while (!feature_exit_requested) {
    MacroPad::loop();
  }
  MacroPad::exit();
  current_submenu_index = 4;
  in_sub_menu = true;
  is_main_menu = false;
  submenu_initialized = false;
  feature_active = false;
  feature_exit_requested = false;
  setTouchButtonInputEnabled(false);
  resetTouchNavHeldState();
  displaySubmenu();
  delay(180);
  while (isButtonPressed(BTN_SELECT)) delay(10);
}

static void runWifiWaterfallFeature() {
  in_sub_menu = true;
  feature_active = true;
  feature_exit_requested = false;
  WifiWaterfall::setup();
  while (!feature_exit_requested) {
    WifiWaterfall::loop();
  }
  WifiWaterfall::shutdown();
  in_sub_menu = true;
  is_main_menu = false;
  submenu_initialized = false;
  feature_active = false;
  feature_exit_requested = false;
  setTouchButtonInputEnabled(false);
  resetTouchNavHeldState();
  displaySubmenu();
  delay(180);
  while (isButtonPressed(BTN_SELECT)) delay(10);
}

float currentBatteryVoltage = readBatteryVoltage();
unsigned long last_interaction_time = 0;

int last_menu_index = -1;
bool menu_initialized = false;

const int COLUMN_WIDTH = 116;
const int X_OFFSET_LEFT = 10;
const int X_OFFSET_RIGHT = X_OFFSET_LEFT + COLUMN_WIDTH;
const int Y_START = 28;
const int Y_SPACING = 71;
static constexpr int MENU_CARD_W = 104;
static constexpr int MENU_CARD_H = 62;

void displayOtherMenuGrid();
void displayPagedSubmenu();

static uint16_t submenuCategoryIconColor() {
    const uint16_t mintCol = (UI.bg == BG_Light) ? D01_MINT_LIGHT : D01_MINT;
    switch (current_menu_index) {
        case 0: return mintCol;      // WiFi
        case 1: return D01_VIOLET;   // 2.4 GHz
        case 2:
            if (other_layer == OTHER_LAYER_IR) return D01_AMBER;
            if (other_layer == OTHER_LAYER_RFID) return D01_BLUE;
            if (other_layer == OTHER_LAYER_GPS) return mintCol;
            if (other_layer == OTHER_LAYER_GAMES) return D01_VIOLET;
            return D01_AMBER;
        case 4: return D01_BLUE;     // Bluetooth
        case 5: return D01_PINK;     // SubGHz
        case 6: return mintCol;      // Tools
        default: return UI_ACCENT;
    }
}

static void drawOtherGridVectorIcon(int slot, int16_t cx, int16_t y, uint16_t col) {
    // NÁVRH 01 multi-color vector icons for Další (ESP32-DIV-Design-01.pdf 004):
    switch (slot) {
        case 0: // IR Remote (amber remote + top waves)
            tft.drawRoundRect(cx - 6, y + 7, 12, 16, 3, col);
            tft.fillCircle(cx, y + 11, 2, col);
            tft.fillRect(cx - 3, y + 16, 2, 2, col);
            tft.fillRect(cx + 1, y + 16, 2, 2, col);
            tft.drawLine(cx - 4, y + 4, cx, y + 2, col);
            tft.drawLine(cx, y + 2, cx + 4, y + 4, col);
            break;
        case 1: // RFID/NFC (sky-blue contactless card + waves)
            tft.drawRoundRect(cx - 10, y + 5, 14, 15, 2, col);
            tft.drawRoundRect(cx - 7, y + 9, 5, 5, 1, col);
            tft.drawLine(cx + 6, y + 8, cx + 8, y + 12, col);
            tft.drawLine(cx + 8, y + 12, cx + 6, y + 16, col);
            tft.drawLine(cx + 9, y + 6, cx + 11, y + 12, col);
            tft.drawLine(cx + 11, y + 12, cx + 9, y + 18, col);
            break;
        case 2: // GPS (mint orbital satellite)
            tft.drawRoundRect(cx - 3, y + 9, 7, 7, 1, col);
            tft.drawRect(cx - 11, y + 10, 7, 5, col);
            tft.drawRect(cx + 5, y + 10, 7, 5, col);
            tft.drawLine(cx, y + 16, cx, y + 20, col);
            tft.drawLine(cx - 3, y + 21, cx + 3, y + 21, col);
            break;
        case 3: // Games (violet modern gamepad)
            tft.drawRoundRect(cx - 11, y + 6, 22, 14, 5, col);
            tft.fillRect(cx - 7, y + 12, 5, 2, col);
            tft.fillRect(cx - 5, y + 10, 2, 6, col);
            tft.fillCircle(cx + 4, y + 14, 1, col);
            tft.fillCircle(cx + 7, y + 11, 1, col);
            break;
        case 4: // Favorites (amber star badge)
            tft.fillTriangle(cx, y + 3, cx - 4, y + 14, cx + 4, y + 14, col);
            tft.fillTriangle(cx - 9, y + 9, cx + 9, y + 9, cx, y + 17, col);
            tft.fillTriangle(cx, y + 13, cx - 6, y + 21, cx, y + 17, col);
            tft.fillTriangle(cx, y + 13, cx + 6, y + 21, cx, y + 17, col);
            break;
        case 5: // Main Menu (mint left arrow in rounded badge)
        default:
            tft.drawRoundRect(cx - 10, y + 4, 20, 17, 5, col);
            drawD01Chevron(cx, y + 12, -1, 0, col);
            break;
    }
}

// Last submenu item ("Back to Main Menu") is pinned to the bottom of the screen.
static int submenuItemY(int index) {
    if (active_submenu_size > 0 && index == active_submenu_size - 1) {
        return tft.height() - 30;
    }
    if (active_submenu_size >= 10) {
        return 26 + index * 26;
    }
    return 30 + index * 30;
}

static int submenuItemHeight() {
    return (active_submenu_size >= 10) ? 24 : 28;
}

static void drawD01SubmenuRow(int index, int yPos, int rowH, bool focused,
                              bool isBack, bool showBottomDivider) {
    // NÁVRH 01 List Row (ESP32-DIV-Design-01.pdf 005, 008, 024, 071, 079):
    // No "| " prefix; rounded teal/mint focus pill with accent border;
    // category-colored left icon; right '>' chevron; hairline divider.
    tft.fillRect(0, yPos - 1, tft.width(), rowH + 2, UI_BG);

    if (isBack) {
        tft.drawFastHLine(0, yPos - 1, tft.width(), UI_LINE);
        const uint16_t bg = focused ? UI_FOCUS_BG : UI_BG;
        const uint16_t fg = focused ? UI_ACCENT : UI_TEXT;
        if (focused) {
            tft.fillRoundRect(6, yPos + 2, tft.width() - 12, rowH - 3, 6, UI_FOCUS_BG);
            tft.drawRoundRect(6, yPos + 2, tft.width() - 12, rowH - 3, 6, UI_ACCENT);
        }
        drawD01Chevron(18, yPos + rowH / 2, -1, 0, UI_ACCENT);
        tft.setTextDatum(ML_DATUM);
        tft.setTextColor(fg, bg);
        const char* backLbl = (current_menu_index == 2 && other_layer != OTHER_LAYER_HOME)
            ? "Back" : active_submenu_items[index];
        tft.drawString(tr(backLbl), 34, yPos + rowH / 2, 2);
        tft.setTextDatum(TL_DATUM);
        return;
    }

    const uint16_t bg = focused ? UI_FOCUS_BG : UI_BG;
    const uint16_t fg = focused ? UI_ACCENT : UI_TEXT;
    const uint16_t ic = focused ? UI_ACCENT : submenuCategoryIconColor();

    if (focused) {
        tft.fillRoundRect(6, yPos, tft.width() - 12, rowH - 1, 6, UI_FOCUS_BG);
        tft.drawRoundRect(6, yPos, tft.width() - 12, rowH - 1, 6, UI_ACCENT);
    } else if (showBottomDivider) {
        tft.drawFastHLine(14, yPos + rowH - 1, tft.width() - 28, UI_LINE);
    }

    const int iconY = yPos + (rowH - 16) / 2;
    tft.drawBitmap(14, iconY, active_submenu_icons[index], 16, 16, ic);
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(fg, bg);
    tft.drawString(tr(active_submenu_items[index]), 38, yPos + (rowH - 1) / 2, 2);
    tft.setTextDatum(TL_DATUM);

    drawD01Chevron(tft.width() - 16, yPos + (rowH - 1) / 2, 1, 0,
                   focused ? UI_ACCENT : UI_DIM_TEXT);
}

void displaySubmenu() {
    featureFeedbackStop();
    soundStop();
    setTouchButtonInputEnabled(false);
    neopixelShowAccentIdle();

    if (current_menu_index == 2 && other_layer == OTHER_LAYER_HOME) {
        displayOtherMenuGrid();
        return;
    }

    if (current_menu_index == 0 || current_menu_index == 4) {
        displayPagedSubmenu();
        return;
    }

    menu_initialized = false;
    last_menu_index = -1;

    tft.setTextFont(2);
    tft.setTextSize(1);
    const int rowH = submenuItemHeight();

    if (!submenu_initialized) {
        tft.fillScreen(UI_BG);

        for (int i = 0; i < active_submenu_size; i++) {
            const int yPos = submenuItemY(i);
            const bool isBack = (i == active_submenu_size - 1);
            const bool showDiv = (!isBack && i < active_submenu_size - 2);
            drawD01SubmenuRow(i, yPos, rowH, i == current_submenu_index, isBack, showDiv);
        }

        submenu_initialized = true;
        last_submenu_index = current_submenu_index;
    } else if (last_submenu_index != current_submenu_index) {
        if (last_submenu_index >= 0 && last_submenu_index < active_submenu_size) {
            const int prevY = submenuItemY(last_submenu_index);
            const bool prevBack = (last_submenu_index == active_submenu_size - 1);
            const bool prevDiv = (!prevBack && last_submenu_index < active_submenu_size - 2);
            drawD01SubmenuRow(last_submenu_index, prevY, rowH, false, prevBack, prevDiv);
        }

        const int newY = submenuItemY(current_submenu_index);
        const bool newBack = (current_submenu_index == active_submenu_size - 1);
        const bool newDiv = (!newBack && current_submenu_index < active_submenu_size - 2);
        drawD01SubmenuRow(current_submenu_index, newY, rowH, true, newBack, newDiv);

        last_submenu_index = current_submenu_index;
    }

    drawStatusBar(currentBatteryVoltage, true);
}

void displayPagedSubmenu() {
    menu_initialized = false;
    last_menu_index = -1;

    const int featureCount = pagedFeatureCount();
    constexpr int rowH = 28;
    tft.setTextFont(2);
    tft.setTextSize(1);

    if (!submenu_initialized) {
        tft.fillScreen(UI_BG);
        if (current_submenu_index == pagedBackBtnIndex()) s_pagedFooterFocus = 0;
        else if (current_submenu_index == pagedPageBtnIndex()) s_pagedFooterFocus = 1;
        else s_pagedFooterFocus = -1;

        for (int i = 0; i < featureCount; i++) {
            const int yPos = 30 + i * 30;
            drawD01SubmenuRow(i, yPos, rowH, i == current_submenu_index, false,
                              i < featureCount - 1);
        }
        drawPagedFooterButtons();
        submenu_initialized = true;
        last_submenu_index = current_submenu_index;
    } else if (last_submenu_index != current_submenu_index) {
        if (last_submenu_index >= 0 && last_submenu_index < featureCount) {
            const int prevY = 30 + last_submenu_index * 30;
            drawD01SubmenuRow(last_submenu_index, prevY, rowH, false, false,
                              last_submenu_index < featureCount - 1);
        }

        if (current_submenu_index >= 0 && current_submenu_index < featureCount) {
            const int newY = 30 + current_submenu_index * 30;
            drawD01SubmenuRow(current_submenu_index, newY, rowH, true, false,
                              current_submenu_index < featureCount - 1);
            s_pagedFooterFocus = -1;
        } else if (current_submenu_index == pagedBackBtnIndex()) {
            s_pagedFooterFocus = 0;
        } else if (current_submenu_index == pagedPageBtnIndex()) {
            s_pagedFooterFocus = 1;
        } else {
            s_pagedFooterFocus = -1;
        }

        drawPagedFooterButtons();
        last_submenu_index = current_submenu_index;
    }

    drawStatusBar(currentBatteryVoltage, true);
}

void displayOtherMenuGrid() {
    applyThemeToPalette(settings().theme);

    submenu_initialized = false;
    last_submenu_index = -1;
    menu_initialized = false;
    last_menu_index = -1;

    const uint16_t mintCol = (UI.bg == BG_Light) ? D01_MINT_LIGHT : D01_MINT;
    const uint16_t slotColors[other_NUM_SUBMENU_ITEMS] = {
        D01_AMBER,   // IR Remote
        D01_BLUE,    // RFID/NFC
        mintCol,     // GPS
        D01_VIOLET,  // Games
        D01_AMBER,   // Favorites
        mintCol      // Main Menu
    };

    auto drawOtherTile = [&](int idx, bool focused) {
        const char** items = otherHomeItems();
        const int column = idx % OTHER_GRID_COLS;
        const int row = idx / OTHER_GRID_COLS;
        const int xPos = (column == 0) ? X_OFFSET_LEFT : X_OFFSET_RIGHT;
        const int yPos = Y_START + row * Y_SPACING;
        const uint16_t bg = focused ? UI_FOCUS_BG : UI_FG;
        const uint16_t fg = focused ? UI_ACCENT : UI_TEXT;
        const uint16_t ic = focused ? UI_ACCENT : slotColors[idx];

        drawArmoredMenuPanel(xPos, yPos, MENU_CARD_W, MENU_CARD_H, focused, false);
        drawOtherGridVectorIcon(idx, xPos + MENU_CARD_W / 2, yPos + 7, ic);

        tft.setTextDatum(MC_DATUM);
        tft.setTextColor(fg, bg);
        tft.drawString(tr(items[idx]), xPos + MENU_CARD_W / 2, yPos + 45, 2);
        tft.setTextDatum(TL_DATUM);
    };

    tft.setTextFont(2);
    const int itemCount = otherHomeCount();
    if (current_submenu_index >= itemCount) current_submenu_index = 0;

    if (!other_menu_grid_initialized) {
        drawGhostFleetWallpaper();
        for (int i = 0; i < itemCount; i++) {
            drawOtherTile(i, i == current_submenu_index);
        }
        other_menu_grid_initialized = true;
        last_other_menu_index = current_submenu_index;
    } else if (last_other_menu_index != current_submenu_index) {
        if (last_other_menu_index >= 0 && last_other_menu_index < itemCount) {
            drawOtherTile(last_other_menu_index, false);
        }
        drawOtherTile(current_submenu_index, true);
        last_other_menu_index = current_submenu_index;
    }

    drawStatusBar(currentBatteryVoltage, true);
}

void displayMenu() {

  // Centralized exit fence for every feature, including partial/failed setup
  // paths that return directly to the main menu.
  featureFeedbackStop();
  soundStop();
  setTouchButtonInputEnabled(false);
  neopixelShowAccentIdle();
  applyThemeToPalette(settings().theme);

  if (!feature_active && !in_sub_menu) {
    (void)resumeBackgroundRadioTasksAtMainMenu();
  }

  // NÁVRH 01 multi-color icon palette (ESP32-DIV-Design-01.pdf 001):
  const uint16_t mintCol = (UI.bg == BG_Light) ? D01_MINT_LIGHT : D01_MINT;
  const uint16_t icon_colors[NUM_MENU_ITEMS] = {
    mintCol,     // 0: WiFi
    D01_VIOLET,  // 1: 2.4GHz
    D01_AMBER,   // 2: More
    D01_BLUE,    // 3: Settings
    D01_BLUE,    // 4: Bluetooth
    D01_PINK,    // 5: SubGHz
    mintCol,     // 6: Tools
    D01_VIOLET   // 7: About
  };

  auto drawMainTile = [&](int idx, bool focused) {
    const int column = idx / 4;
    const int row = idx % 4;
    const int xPos = (column == 0) ? X_OFFSET_LEFT : X_OFFSET_RIGHT;
    const int yPos = Y_START + row * Y_SPACING;
    const uint16_t bg = focused ? UI_FOCUS_BG : UI_FG;
    const uint16_t fg = focused ? UI_ACCENT : UI_TEXT;
    const uint16_t ic = focused ? UI_ACCENT : icon_colors[idx];

    drawArmoredMenuPanel(xPos, yPos, MENU_CARD_W, MENU_CARD_H, focused, false);
    drawMkMainMenuIcon(main_menu_icons[idx], xPos + MENU_CARD_W / 2, yPos + 7, ic);

    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(fg, bg);
    tft.drawString(tr(menu_items[idx]), xPos + MENU_CARD_W / 2, yPos + 45, 2);
    tft.setTextDatum(TL_DATUM);
  };

  submenu_initialized = false;
  last_submenu_index = -1;
  other_menu_grid_initialized = false;
  last_other_menu_index = -1;
  tft.setTextFont(2);

  if (!menu_initialized) {
      drawGhostFleetWallpaper();
      for (int i = 0; i < NUM_MENU_ITEMS; i++) {
          drawMainTile(i, i == current_menu_index);
      }
      menu_initialized = true;
      last_menu_index = current_menu_index;
  } else if (last_menu_index != current_menu_index) {
      if (last_menu_index >= 0 && last_menu_index < NUM_MENU_ITEMS) {
          drawMainTile(last_menu_index, false);
      }
      drawMainTile(current_menu_index, true);
      last_menu_index = current_menu_index;
  }
  drawStatusBar(currentBatteryVoltage, true);
}

void handleWiFiSubmenuButtons() {
    if (isButtonPressedEdge(BTN_UP)) {
        current_submenu_index = (current_submenu_index - 1 + active_submenu_size) % active_submenu_size;
        last_interaction_time = millis();
        displaySubmenu();
        delay(200);
    }

    if (isButtonPressedEdge(BTN_DOWN)) {
        current_submenu_index = (current_submenu_index + 1) % active_submenu_size;
        last_interaction_time = millis();
        displaySubmenu();
        delay(200);
    }

    if (isButtonPressedEdge(BTN_SELECT)) {
        last_interaction_time = millis();
        delay(70);

        // Footer: Next / Prev
        if (current_submenu_index == pagedPageBtnIndex()) {
            wifi_submenu_page = (wifi_submenu_page == 0) ? 1 : 0;
            current_submenu_index = 0;
            applyWifiSubmenuPage();
            displaySubmenu();
            delay(200);
            return;
        }

        // Footer: Back to Main Menu
        if (current_submenu_index == pagedBackBtnIndex()) {
            in_sub_menu = false;
            feature_active = false;
            feature_exit_requested = false;
            wifi_submenu_page = 0;
            displayMenu();
            handleButtons();
            is_main_menu = false;
            return;
        }

        featureStartCue(FeatureFeedbackKind::WiFi,
                        (uint8_t)(wifi_submenu_page * 16 + current_submenu_index));

        if (wifi_submenu_page == 0 && current_submenu_index == 0) {
            current_submenu_index = 0;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            PacketMonitor::ptmSetup();
            while (current_submenu_index == 0 && !feature_exit_requested) {
                current_submenu_index = 0;
                in_sub_menu = true;
                PacketMonitor::ptmLoop();
                if (feature_exit_requested) {
                    break;
                }
            }
            PacketMonitor::ptmShutdown();
            in_sub_menu = true;
            is_main_menu = false;
            submenu_initialized = false;
            feature_active = false;
            feature_exit_requested = false;
            setTouchButtonInputEnabled(false);
            resetTouchNavHeldState();
            displaySubmenu();
        }

        if (wifi_submenu_page == 0 && current_submenu_index == 1) {
            current_submenu_index = 1;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            BeaconSpammer::beaconSpamSetup();
            while (current_submenu_index == 1 && !feature_exit_requested) {
                current_submenu_index = 1;
                in_sub_menu = true;
                BeaconSpammer::beaconSpamLoop();
                if (isButtonPressed(BTN_SELECT)) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            BeaconSpammer::beaconSpamShutdown();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (wifi_submenu_page == 0 && current_submenu_index == 2) {
            current_submenu_index = 2;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            Deauther::deautherSetup();
            while (current_submenu_index == 2 && !feature_exit_requested) {
                current_submenu_index = 2;
                in_sub_menu = true;
                Deauther::deautherLoop();
                if (isButtonPressed(BTN_SELECT)) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            Deauther::deautherShutdown();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (wifi_submenu_page == 0 && current_submenu_index == 3) {
            current_submenu_index = 3;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            ProbeRequestFlood::probeRequestFloodSetup();
            while (current_submenu_index == 3 && !feature_exit_requested) {
                current_submenu_index = 3;
                in_sub_menu = true;
                ProbeRequestFlood::probeRequestFloodLoop();
                if (isButtonPressed(BTN_SELECT)) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (wifi_submenu_page == 0 && current_submenu_index == 4) {
            current_submenu_index = 4;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            DeauthDetect::deauthdetectSetup();
            while (current_submenu_index == 4 && !feature_exit_requested) {
                current_submenu_index = 4;
                in_sub_menu = true;
                DeauthDetect::deauthdetectLoop();
                if (featureExitButtonPressed()) {
                    feature_exit_requested = true;
                    break;
                }
            }
            DeauthDetect::deauthdetectShutdown();
            in_sub_menu = true;
            is_main_menu = false;
            submenu_initialized = false;
            feature_active = false;
            feature_exit_requested = false;
            setTouchButtonInputEnabled(false);
            resetTouchNavHeldState();
            displaySubmenu();
        }

        if (wifi_submenu_page == 0 && current_submenu_index == 5) {
            current_submenu_index = 5;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            WifiScan::wifiscanSetup();
            while (current_submenu_index == 5 && !feature_exit_requested) {
                current_submenu_index = 5;
                in_sub_menu = true;
                WifiScan::wifiscanLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            WifiScan::wifiscanShutdown();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }
        if (wifi_submenu_page == 0 && current_submenu_index == 6) {
            current_submenu_index = 6;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            CaptivePortal::cportalSetup();
            while (current_submenu_index == 6 && !feature_exit_requested) {
                current_submenu_index = 6;
                in_sub_menu = true;
                CaptivePortal::cportalLoop();
                if (isButtonPressed(BTN_SELECT)) {
                    feature_exit_requested = true;
                    while (isButtonPressed(BTN_SELECT)) {
                        delay(10);
                    }
                    break;
                }
            }
            CaptivePortal::cportalShutdown();
            in_sub_menu = true;
            is_main_menu = false;
            submenu_initialized = false;
            feature_active = false;
            feature_exit_requested = false;
            displaySubmenu();
            delay(200);
        }
        if (wifi_submenu_page == 0 && current_submenu_index == 7) {
            current_submenu_index = 7;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            HiddenSsidReveal::hiddenSsidSetup();
            while (current_submenu_index == 7 && !feature_exit_requested) {
                current_submenu_index = 7;
                in_sub_menu = true;
                HiddenSsidReveal::hiddenSsidLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }
        if (wifi_submenu_page == 1 && current_submenu_index == 0) {
            current_submenu_index = 0;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            WpsScanner::wpsScannerSetup();
            while (wifi_submenu_page == 1 && current_submenu_index == 0 && !feature_exit_requested) {
                current_submenu_index = 0;
                in_sub_menu = true;
                WpsScanner::wpsScannerLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }
        if (wifi_submenu_page == 1 && current_submenu_index == 1) {
            current_submenu_index = 1;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            ArpScanner::arpScannerSetup();
            while (wifi_submenu_page == 1 && current_submenu_index == 1 && !feature_exit_requested) {
                current_submenu_index = 1;
                in_sub_menu = true;
                ArpScanner::arpScannerLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }
        if (wifi_submenu_page == 1 && current_submenu_index == 2) {
            current_submenu_index = 2;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            KarmaAttack::karmaSetup();
            while (wifi_submenu_page == 1 && current_submenu_index == 2 && !feature_exit_requested) {
                current_submenu_index = 2;
                in_sub_menu = true;
                KarmaAttack::karmaLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }
        if (wifi_submenu_page == 1 && current_submenu_index == 3) {
            runWifiWaterfallFeature();
        }
    }

    if (!feature_active) {
        int x, y;
        if (!readMenuTouchXY(x, y)) { return; }
        delay(10);

        layoutPagedFooterButtons();
        const int footerHit = FeatureUI::hit(s_pagedFooterBtns, 2, x, y);
        if (footerHit == 0) {
            // Left: Main Menu
            current_submenu_index = pagedBackBtnIndex();
            last_interaction_time = millis();
            displaySubmenu();
            delay(120);
            in_sub_menu = false;
            feature_active = false;
            feature_exit_requested = false;
            wifi_submenu_page = 0;
            displayMenu();
            handleButtons();
            is_main_menu = false;
            return;
        }
        if (footerHit == 1) {
            // Right: Next / Prev page
            current_submenu_index = pagedPageBtnIndex();
            last_interaction_time = millis();
            displaySubmenu();
            delay(120);
            wifi_submenu_page = (wifi_submenu_page == 0) ? 1 : 0;
            current_submenu_index = 0;
            applyWifiSubmenuPage();
            displaySubmenu();
            delay(200);
            return;
        }

        const int featureCount = wifiFeatureCount();
        for (int i = 0; i < featureCount; i++) {
            int yPos = 30 + i * 30;

            int button_x1 = 10;
            int button_y1 = yPos;
            int button_x2 = 220;
            int button_y2 = yPos + 30;

            if (x >= button_x1 && x <= button_x2 && y >= button_y1 && y <= button_y2) {
                current_submenu_index = i;
                last_interaction_time = millis();
                displaySubmenu();
                delay(200);
                featureStartCue(FeatureFeedbackKind::WiFi,
                                (uint8_t)(wifi_submenu_page * 16 + current_submenu_index));

                if (wifi_submenu_page == 0 && current_submenu_index == 0) {
                    current_submenu_index = 0;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    PacketMonitor::ptmSetup();
                    while (current_submenu_index == 0 && !feature_exit_requested) {
                        current_submenu_index = 0;
                        in_sub_menu = true;
                        PacketMonitor::ptmLoop();
                        if (feature_exit_requested) {
                            break;
                        }
                    }
                    PacketMonitor::ptmShutdown();
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    setTouchButtonInputEnabled(false);
                    resetTouchNavHeldState();
                    displaySubmenu();
                } else if (wifi_submenu_page == 0 && current_submenu_index == 1) {
                    current_submenu_index = 1;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    BeaconSpammer::beaconSpamSetup();
                    while (current_submenu_index == 1 && !feature_exit_requested) {
                        current_submenu_index = 1;
                        in_sub_menu = true;
                        BeaconSpammer::beaconSpamLoop();
                        if (isButtonPressed(BTN_SELECT)) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    BeaconSpammer::beaconSpamShutdown();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (wifi_submenu_page == 0 && current_submenu_index == 2) {
                    current_submenu_index = 2;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    Deauther::deautherSetup();
                    while (current_submenu_index == 2 && !feature_exit_requested) {
                        current_submenu_index = 2;
                        in_sub_menu = true;
                        Deauther::deautherLoop();
                        if (isButtonPressed(BTN_SELECT)) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    Deauther::deautherShutdown();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (wifi_submenu_page == 0 && current_submenu_index == 3) {
                    current_submenu_index = 3;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    ProbeRequestFlood::probeRequestFloodSetup();
                    while (current_submenu_index == 3 && !feature_exit_requested) {
                        current_submenu_index = 3;
                        in_sub_menu = true;
                        ProbeRequestFlood::probeRequestFloodLoop();
                        if (isButtonPressed(BTN_SELECT)) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (wifi_submenu_page == 0 && current_submenu_index == 4) {
                    current_submenu_index = 4;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    DeauthDetect::deauthdetectSetup();
                    while (current_submenu_index == 4 && !feature_exit_requested) {
                        current_submenu_index = 4;
                        in_sub_menu = true;
                        DeauthDetect::deauthdetectLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            feature_exit_requested = true;
                            break;
                        }
                    }
                    DeauthDetect::deauthdetectShutdown();
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    setTouchButtonInputEnabled(false);
                    resetTouchNavHeldState();
                    displaySubmenu();
                } else if (wifi_submenu_page == 0 && current_submenu_index == 5) {
                    current_submenu_index = 5;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    WifiScan::wifiscanSetup();
                    while (current_submenu_index == 5 && !feature_exit_requested) {
                        current_submenu_index = 5;
                        in_sub_menu = true;
                        WifiScan::wifiscanLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    WifiScan::wifiscanShutdown();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (wifi_submenu_page == 0 && current_submenu_index == 6) {
                    current_submenu_index = 6;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    CaptivePortal::cportalSetup();
                    while (current_submenu_index == 6 && !feature_exit_requested) {
                        current_submenu_index = 6;
                        in_sub_menu = true;
                        CaptivePortal::cportalLoop();
                        if (isButtonPressed(BTN_SELECT)) {
                            feature_exit_requested = true;
                            while (isButtonPressed(BTN_SELECT)) {
                                delay(10);
                            }
                            break;
                        }
                    }
                    CaptivePortal::cportalShutdown();
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                } else if (wifi_submenu_page == 0 && current_submenu_index == 7) {
                    current_submenu_index = 7;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    HiddenSsidReveal::hiddenSsidSetup();
                    while (current_submenu_index == 7 && !feature_exit_requested) {
                        current_submenu_index = 7;
                        in_sub_menu = true;
                        HiddenSsidReveal::hiddenSsidLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (wifi_submenu_page == 1 && current_submenu_index == 0) {
                    current_submenu_index = 0;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    WpsScanner::wpsScannerSetup();
                    while (wifi_submenu_page == 1 && current_submenu_index == 0 && !feature_exit_requested) {
                        current_submenu_index = 0;
                        in_sub_menu = true;
                        WpsScanner::wpsScannerLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (wifi_submenu_page == 1 && current_submenu_index == 1) {
                    current_submenu_index = 1;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    ArpScanner::arpScannerSetup();
                    while (wifi_submenu_page == 1 && current_submenu_index == 1 && !feature_exit_requested) {
                        current_submenu_index = 1;
                        in_sub_menu = true;
                        ArpScanner::arpScannerLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (wifi_submenu_page == 1 && current_submenu_index == 2) {
                    current_submenu_index = 2;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    KarmaAttack::karmaSetup();
                    while (wifi_submenu_page == 1 && current_submenu_index == 2 && !feature_exit_requested) {
                        current_submenu_index = 2;
                        in_sub_menu = true;
                        KarmaAttack::karmaLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (wifi_submenu_page == 1 && current_submenu_index == 3) {
                    runWifiWaterfallFeature();
                }
                break;
            }
        }
    }
}

static void runBleSpamFeature(bool spamAll) {
    in_sub_menu = true;
    feature_active = true;
    feature_exit_requested = false;
    BleSpam::setup(spamAll);
    while (!feature_exit_requested) {
        in_sub_menu = true;
        BleSpam::loop();
    }
    BleSpam::exit();
    in_sub_menu = true;
    is_main_menu = false;
    submenu_initialized = false;
    feature_active = false;
    feature_exit_requested = false;
    applyBluetoothSubmenuPage();
    displaySubmenu();
    delay(200);
    while (isButtonPressed(BTN_SELECT)) { delay(5); }
}

static void runFindMyAttacksFeature() {
    in_sub_menu = true;
    feature_active = true;
    feature_exit_requested = false;
    FindMyAttacks::setup();
    while (!feature_exit_requested) {
        in_sub_menu = true;
        FindMyAttacks::loop();
    }
    FindMyAttacks::exit();
    in_sub_menu = true;
    is_main_menu = false;
    submenu_initialized = false;
    feature_active = false;
    feature_exit_requested = false;
    applyBluetoothSubmenuPage();
    displaySubmenu();
    delay(200);
    while (isButtonPressed(BTN_SELECT)) { delay(5); }
}

void handleBluetoothSubmenuButtons() {
    if (isButtonPressedEdge(BTN_UP)) {
        current_submenu_index = (current_submenu_index - 1 + active_submenu_size) % active_submenu_size;
        last_interaction_time = millis();
        displaySubmenu();
        delay(200);
    }

    if (isButtonPressedEdge(BTN_DOWN)) {
        current_submenu_index = (current_submenu_index + 1) % active_submenu_size;
        last_interaction_time = millis();
        displaySubmenu();
        delay(200);
    }

    if (isButtonPressedEdge(BTN_SELECT)) {
        last_interaction_time = millis();
        delay(70);

        if (current_submenu_index == pagedPageBtnIndex()) {
            bluetooth_submenu_page = (bluetooth_submenu_page == 0) ? 1 : 0;
            current_submenu_index = 0;
            applyBluetoothSubmenuPage();
            displaySubmenu();
            delay(200);
            return;
        }

        if (current_submenu_index == pagedBackBtnIndex()) {
            in_sub_menu = false;
            feature_active = false;
            feature_exit_requested = false;
            bluetooth_submenu_page = 0;
            displayMenu();
            handleButtons();
            is_main_menu = false;
            return;
        }

        featureStartCue(FeatureFeedbackKind::Bluetooth,
                        (uint8_t)(bluetooth_submenu_page * 16 + current_submenu_index));

        if (bluetooth_submenu_page == 0 && current_submenu_index == 0) {
            current_submenu_index = 0;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            BleJammer::blejamSetup();
            while (bluetooth_submenu_page == 0 && current_submenu_index == 0 && !feature_exit_requested) {
                current_submenu_index = 0;
                in_sub_menu = true;
                BleJammer::blejamLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            BleJammer::exit();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (bluetooth_submenu_page == 0 && current_submenu_index == 1) {
            current_submenu_index = 1;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            BleSpoofer::spooferSetup();
            while (bluetooth_submenu_page == 0 && current_submenu_index == 1 && !feature_exit_requested) {
                current_submenu_index = 1;
                in_sub_menu = true;
                BleSpoofer::spooferLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            BleSpoofer::exit();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (bluetooth_submenu_page == 0 && current_submenu_index == 2) {
            runBleSpamFeature(true);
        }

        if (bluetooth_submenu_page == 0 && current_submenu_index == 3) {
            runBleSpamFeature(false);
        }

        if (bluetooth_submenu_page == 0 && current_submenu_index == 4) {
            current_submenu_index = 4;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            SourApple::sourappleSetup();
            while (bluetooth_submenu_page == 0 && current_submenu_index == 4 && !feature_exit_requested) {
                current_submenu_index = 4;
                in_sub_menu = true;
                SourApple::sourappleLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            SourApple::exit();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (bluetooth_submenu_page == 0 && current_submenu_index == 5) {
            current_submenu_index = 5;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            AirTagSpoofer::airTagSetup();
            while (bluetooth_submenu_page == 0 && current_submenu_index == 5 && !feature_exit_requested) {
                current_submenu_index = 5;
                in_sub_menu = true;
                AirTagSpoofer::airTagLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            AirTagSpoofer::exit();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (bluetooth_submenu_page == 0 && current_submenu_index == 6) {
            current_submenu_index = 6;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            AirTagSniffer::airTagSnifferSetup();
            while (bluetooth_submenu_page == 0 && current_submenu_index == 6 && !feature_exit_requested) {
                current_submenu_index = 6;
                in_sub_menu = true;
                AirTagSniffer::airTagSnifferLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            AirTagSniffer::exit();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (bluetooth_submenu_page == 0 && current_submenu_index == 7) {
            runFindMyAttacksFeature();
        }

        if (bluetooth_submenu_page == 1 && current_submenu_index == 0) {
            current_submenu_index = 0;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            BleSniffer::blesnifferSetup();
            while (bluetooth_submenu_page == 1 && current_submenu_index == 0 && !feature_exit_requested) {
                current_submenu_index = 0;
                in_sub_menu = true;
                BleSniffer::blesnifferLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            BleSniffer::exit();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (bluetooth_submenu_page == 1 && current_submenu_index == 1) {
            current_submenu_index = 1;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            BleScan::bleScanSetup();
            while (bluetooth_submenu_page == 1 && current_submenu_index == 1 && !feature_exit_requested) {
                current_submenu_index = 1;
                in_sub_menu = true;
                BleScan::bleScanLoop();
                // The scanner consumes physical SELECT to open/close details.
                // Touch Exit is converted to feature_exit_requested in its loop.
                if (feature_exit_requested) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            BleScan::exit();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }
        if (bluetooth_submenu_page == 1 && current_submenu_index == 2) {
            runBleDuckyFeature();
        }

        if (bluetooth_submenu_page == 1 && current_submenu_index == 3) {
            current_submenu_index = 3;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            BleSkimmer::bleSkimmerSetup();
            while (bluetooth_submenu_page == 1 && current_submenu_index == 3 && !feature_exit_requested) {
                current_submenu_index = 3;
                in_sub_menu = true;
                BleSkimmer::bleSkimmerLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            BleSkimmer::exit();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }
        if (bluetooth_submenu_page == 1 && current_submenu_index == 4) {
            runMacroPadFeature();
        }

    }

    if (!feature_active) {
        int x, y;
        if (!readMenuTouchXY(x, y)) { return; }
        delay(10);

        layoutPagedFooterButtons();
        const int footerHit = FeatureUI::hit(s_pagedFooterBtns, 2, x, y);
        if (footerHit == 0) {
            current_submenu_index = pagedBackBtnIndex();
            last_interaction_time = millis();
            displaySubmenu();
            delay(120);
            in_sub_menu = false;
            feature_active = false;
            feature_exit_requested = false;
            bluetooth_submenu_page = 0;
            displayMenu();
            handleButtons();
            is_main_menu = false;
            return;
        }
        if (footerHit == 1) {
            current_submenu_index = pagedPageBtnIndex();
            last_interaction_time = millis();
            displaySubmenu();
            delay(120);
            bluetooth_submenu_page = (bluetooth_submenu_page == 0) ? 1 : 0;
            current_submenu_index = 0;
            applyBluetoothSubmenuPage();
            displaySubmenu();
            delay(200);
            return;
        }

        const int featureCount = bluetoothFeatureCount();
        for (int i = 0; i < featureCount; i++) {
            int yPos = 30 + i * 30;

            int button_x1 = 10;
            int button_y1 = yPos;
            int button_x2 = 220;
            int button_y2 = yPos + 30;

            if (x >= button_x1 && x <= button_x2 && y >= button_y1 && y <= button_y2) {
                current_submenu_index = i;
                last_interaction_time = millis();
                displaySubmenu();
                delay(200);
                featureStartCue(FeatureFeedbackKind::Bluetooth,
                                (uint8_t)(bluetooth_submenu_page * 16 + current_submenu_index));

                if (bluetooth_submenu_page == 0 && current_submenu_index == 0) {
                    current_submenu_index = 0;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    BleJammer::blejamSetup();
                    while (bluetooth_submenu_page == 0 && current_submenu_index == 0 && !feature_exit_requested) {
                        current_submenu_index = 0;
                        in_sub_menu = true;
                        BleJammer::blejamLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    BleJammer::exit();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (bluetooth_submenu_page == 0 && current_submenu_index == 1) {
                    current_submenu_index = 1;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    BleSpoofer::spooferSetup();
                    while (bluetooth_submenu_page == 0 && current_submenu_index == 1 && !feature_exit_requested) {
                        current_submenu_index = 1;
                        in_sub_menu = true;
                        BleSpoofer::spooferLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    BleSpoofer::exit();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (bluetooth_submenu_page == 0 && current_submenu_index == 2) {
                    runBleSpamFeature(true);
                } else if (bluetooth_submenu_page == 0 && current_submenu_index == 3) {
                    runBleSpamFeature(false);
                } else if (bluetooth_submenu_page == 0 && current_submenu_index == 4) {
                    current_submenu_index = 4;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    SourApple::sourappleSetup();
                    while (bluetooth_submenu_page == 0 && current_submenu_index == 4 && !feature_exit_requested) {
                        current_submenu_index = 4;
                        in_sub_menu = true;
                        SourApple::sourappleLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    SourApple::exit();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (bluetooth_submenu_page == 0 && current_submenu_index == 5) {
                    current_submenu_index = 5;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    AirTagSpoofer::airTagSetup();
                    while (bluetooth_submenu_page == 0 && current_submenu_index == 5 && !feature_exit_requested) {
                        current_submenu_index = 5;
                        in_sub_menu = true;
                        AirTagSpoofer::airTagLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    AirTagSpoofer::exit();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (bluetooth_submenu_page == 0 && current_submenu_index == 6) {
                    current_submenu_index = 6;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    AirTagSniffer::airTagSnifferSetup();
                    while (bluetooth_submenu_page == 0 && current_submenu_index == 6 && !feature_exit_requested) {
                        current_submenu_index = 6;
                        in_sub_menu = true;
                        AirTagSniffer::airTagSnifferLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    AirTagSniffer::exit();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (bluetooth_submenu_page == 0 && current_submenu_index == 7) {
                    runFindMyAttacksFeature();
                } else if (bluetooth_submenu_page == 1 && current_submenu_index == 0) {
                    current_submenu_index = 0;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    BleSniffer::blesnifferSetup();
                    while (bluetooth_submenu_page == 1 && current_submenu_index == 0 && !feature_exit_requested) {
                        current_submenu_index = 0;
                        in_sub_menu = true;
                        BleSniffer::blesnifferLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    BleSniffer::exit();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (bluetooth_submenu_page == 1 && current_submenu_index == 1) {
                    current_submenu_index = 1;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    BleScan::bleScanSetup();
                    while (bluetooth_submenu_page == 1 && current_submenu_index == 1 && !feature_exit_requested) {
                        current_submenu_index = 1;
                        in_sub_menu = true;
                        BleScan::bleScanLoop();
                        // The scanner consumes physical SELECT to open/close details.
                        // Touch Exit is converted to feature_exit_requested in its loop.
                        if (feature_exit_requested) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    BleScan::exit();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (bluetooth_submenu_page == 1 && current_submenu_index == 2) {
                    runBleDuckyFeature();
                } else if (bluetooth_submenu_page == 1 && current_submenu_index == 3) {
                    current_submenu_index = 3;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    BleSkimmer::bleSkimmerSetup();
                    while (bluetooth_submenu_page == 1 && current_submenu_index == 3 && !feature_exit_requested) {
                        current_submenu_index = 3;
                        in_sub_menu = true;
                        BleSkimmer::bleSkimmerLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    BleSkimmer::exit();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (bluetooth_submenu_page == 1 && current_submenu_index == 4) {
                    runMacroPadFeature();
                }
                break;
            }
        }
    }
}

static void nrfReturnToMenuAfterTeardown() {
    in_sub_menu = true;
    is_main_menu = false;
    submenu_initialized = false;
    feature_active = false;
    feature_exit_requested = false;
    setTouchButtonInputEnabled(false);
    resetTouchNavHeldState();
    displaySubmenu();
}

static void launchNrfScannerStable() {
    current_submenu_index = 0;
    in_sub_menu = true;
    feature_active = true;
    feature_exit_requested = false;
    Scanner::scannerSetup();

    // scannerLoop owns its bounded scan loop and returns only after an exit
    // request.  Do not repaint the menu while the nRF still owns SPI: the old
    // nested wrapper did exactly that, then blocked visibly while exit()
    // attempted a synchronous SD remount underneath the already drawn menu.
    Scanner::scannerLoop();
    Scanner::exit();
    nrfReturnToMenuAfterTeardown();
}

void handleNRFSubmenuButtons() {
    if (isButtonPressedEdge(BTN_UP)) {
        current_submenu_index = (current_submenu_index - 1 + active_submenu_size) % active_submenu_size;
        if (current_submenu_index < 0) {
            current_submenu_index = NUM_SUBMENU_ITEMS - 1;
        }
        last_interaction_time = millis();
        displaySubmenu();
        delay(200);
    }

    if (isButtonPressedEdge(BTN_DOWN)) {
        current_submenu_index = (current_submenu_index + 1) % active_submenu_size;
        if (current_submenu_index >= NUM_SUBMENU_ITEMS) {
            current_submenu_index = 0;
        }
        last_interaction_time = millis();
        displaySubmenu();
        delay(200);
    }

    if (isButtonPressedEdge(BTN_SELECT)) {
        last_interaction_time = millis();
        delay(200);

        if (current_submenu_index == 6) {
            in_sub_menu = false;
            feature_active = false;
            feature_exit_requested = false;
            displayMenu();
            handleButtons();
            is_main_menu = false;
        }

        if (current_submenu_index < nrf_NUM_SUBMENU_ITEMS - 1)
            featureStartCue(FeatureFeedbackKind::Radio24,
                            (uint8_t)current_submenu_index);

        if (current_submenu_index == 0) {
            launchNrfScannerStable();
        }

        if (current_submenu_index == 1) {
            current_submenu_index = 1;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            ProtoKill::prokillSetup();
            while (current_submenu_index == 1 && !feature_exit_requested) {
                current_submenu_index = 1;
                in_sub_menu = true;
                ProtoKill::prokillLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            ProtoKill::exit();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (current_submenu_index == 2) {
            current_submenu_index = 2;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            EsbSniffer::esbSnifferSetup();
            while (current_submenu_index == 2 && !feature_exit_requested) {
                current_submenu_index = 2;
                in_sub_menu = true;
                EsbSniffer::esbSnifferLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            EsbSniffer::exit();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (current_submenu_index == 3) {
            current_submenu_index = 3;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            EsbReplay::esbReplaySetup();
            while (current_submenu_index == 3 && !feature_exit_requested) {
                current_submenu_index = 3;
                in_sub_menu = true;
                EsbReplay::esbReplayLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            EsbReplay::exit();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (current_submenu_index == 4) {
            current_submenu_index = 4;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            MouseJack::mouseJackSetup();
            while (current_submenu_index == 4 && !feature_exit_requested) {
                current_submenu_index = 4;
                in_sub_menu = true;
                MouseJack::mouseJackLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            MouseJack::exit();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (current_submenu_index == 5) {
            current_submenu_index = 5;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            MouseJackInject::mouseJackInjectSetup();
            while (current_submenu_index == 5 && !feature_exit_requested) {
                current_submenu_index = 5;
                in_sub_menu = true;
                MouseJackInject::mouseJackInjectLoop();
                if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            MouseJackInject::exit();
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }
    }

    if (!feature_active) {
        int x, y;
        if (!readMenuTouchXY(x, y)) { return; }
        delay(10);
        for (int i = 0; i < active_submenu_size; i++) {
            int yPos = submenuItemY(i);

            int button_x1 = 10;
            int button_y1 = yPos;
            int button_x2 = 220;
            int button_y2 = yPos + 28;

            if (x >= button_x1 && x <= button_x2 && y >= button_y1 && y <= button_y2) {
                current_submenu_index = i;
                last_interaction_time = millis();
                displaySubmenu();
                delay(200);

                if (current_submenu_index < nrf_NUM_SUBMENU_ITEMS - 1)
                    featureStartCue(FeatureFeedbackKind::Radio24,
                                    (uint8_t)current_submenu_index);

                if (current_submenu_index == 6) {
                    in_sub_menu = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displayMenu();
                    handleButtons();
                    is_main_menu = false;
                } else if (current_submenu_index == 0) {
                    launchNrfScannerStable();
                } else if (current_submenu_index == 1) {
                    current_submenu_index = 1;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    ProtoKill::prokillSetup();
                    while (current_submenu_index == 1 && !feature_exit_requested) {
                        current_submenu_index = 1;
                        in_sub_menu = true;
                        ProtoKill::prokillLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    ProtoKill::exit();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (current_submenu_index == 2) {
                    current_submenu_index = 2;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    EsbSniffer::esbSnifferSetup();
                    while (current_submenu_index == 2 && !feature_exit_requested) {
                        current_submenu_index = 2;
                        in_sub_menu = true;
                        EsbSniffer::esbSnifferLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    EsbSniffer::exit();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (current_submenu_index == 3) {
                    current_submenu_index = 3;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    EsbReplay::esbReplaySetup();
                    while (current_submenu_index == 3 && !feature_exit_requested) {
                        current_submenu_index = 3;
                        in_sub_menu = true;
                        EsbReplay::esbReplayLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    EsbReplay::exit();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (current_submenu_index == 4) {
                    current_submenu_index = 4;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    MouseJack::mouseJackSetup();
                    while (current_submenu_index == 4 && !feature_exit_requested) {
                        current_submenu_index = 4;
                        in_sub_menu = true;
                        MouseJack::mouseJackLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    MouseJack::exit();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (current_submenu_index == 5) {
                    current_submenu_index = 5;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    MouseJackInject::mouseJackInjectSetup();
                    while (current_submenu_index == 5 && !feature_exit_requested) {
                        current_submenu_index = 5;
                        in_sub_menu = true;
                        MouseJackInject::mouseJackInjectLoop();
                        if (isButtonPressed(BTN_SELECT) || featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    MouseJackInject::exit();
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                }
                break;
            }
        }
    }
}

static void handleSubGHzSubmenuButtonsLegacy() {
    if (isButtonPressedEdge(BTN_UP)) {
        current_submenu_index = (current_submenu_index - 1 + active_submenu_size) % active_submenu_size;
        if (current_submenu_index < 0) {
            current_submenu_index = NUM_SUBMENU_ITEMS - 1;
        }
        last_interaction_time = millis();
        displaySubmenu();
        delay(200);
    }

    if (isButtonPressedEdge(BTN_DOWN)) {
        current_submenu_index = (current_submenu_index + 1) % active_submenu_size;
        if (current_submenu_index >= NUM_SUBMENU_ITEMS) {
            current_submenu_index = 0;
        }
        last_interaction_time = millis();
        displaySubmenu();
        delay(200);
    }

    if (isButtonPressedEdge(BTN_SELECT)) {
        last_interaction_time = millis();
        delay(200);

        if (current_submenu_index == 5) {
            in_sub_menu = false;
            feature_active = false;
            feature_exit_requested = false;
            displayMenu();
            handleButtons();
            is_main_menu = false;
        }

        if (current_submenu_index < subghz_NUM_SUBMENU_ITEMS - 1)
            featureStartCue(FeatureFeedbackKind::SubGhz,
                            (uint8_t)current_submenu_index);

        if (current_submenu_index == 0) {
            current_submenu_index = 0;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            replayat::ReplayAttackSetup();
            while (current_submenu_index == 0 && !feature_exit_requested) {
                current_submenu_index = 0;
                in_sub_menu = true;
                replayat::ReplayAttackLoop();
                if (featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            SubGhzLifecycle::shutdown(true);
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (current_submenu_index == 1) {
            current_submenu_index = 1;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            subjammer::subjammerSetup();
            while (current_submenu_index == 1 && !feature_exit_requested) {
                current_submenu_index = 1;
                in_sub_menu = true;
                subjammer::subjammerLoop();
                if (featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            SubGhzLifecycle::shutdown(true);
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (current_submenu_index == 2) {
            current_submenu_index = 2;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            SubBrute::subBruteSetup();
            while (current_submenu_index == 2 && !feature_exit_requested) {
                current_submenu_index = 2;
                in_sub_menu = true;
                SubBrute::subBruteLoop();
                if (featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            SubGhzLifecycle::shutdown(true);
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (current_submenu_index == 3) {
            current_submenu_index = 3;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            jammingdetector::Setup();
            while (current_submenu_index == 3 && !feature_exit_requested) {
                current_submenu_index = 3;
                in_sub_menu = true;
                jammingdetector::Loop();
                if (featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            SubGhzLifecycle::shutdown(true);
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }

        if (current_submenu_index == 4) {
            current_submenu_index = 4;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            SavedProfile::saveSetup();
            while (current_submenu_index == 4 && !feature_exit_requested) {
                current_submenu_index = 4;
                in_sub_menu = true;
                SavedProfile::saveLoop();
                if (featureExitButtonPressed()) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                    while (isButtonPressed(BTN_SELECT)) {
                    }
                    break;
                }
            }
            SubGhzLifecycle::shutdown(true);
            if (feature_exit_requested) {
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                displaySubmenu();
                delay(200);
            }
        }
    }

    if (!feature_active) {
        int x, y;
        if (!readTouchXY(x, y)) { return; }
        delay(10);
        for (int i = 0; i < active_submenu_size; i++) {
            int yPos = submenuItemY(i);

            int button_x1 = 10;
            int button_y1 = yPos;
            int button_x2 = 220;
            int button_y2 = yPos + 28;

            if (x >= button_x1 && x <= button_x2 && y >= button_y1 && y <= button_y2) {
                current_submenu_index = i;
                last_interaction_time = millis();
                displaySubmenu();
                delay(200);

                if (current_submenu_index < subghz_NUM_SUBMENU_ITEMS - 1)
                    featureStartCue(FeatureFeedbackKind::SubGhz,
                                    (uint8_t)current_submenu_index);

                if (current_submenu_index == 5) {
                    in_sub_menu = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displayMenu();
                    handleButtons();
                    is_main_menu = false;
                } else if (current_submenu_index == 0) {
                    current_submenu_index = 0;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    replayat::ReplayAttackSetup();
                    while (current_submenu_index == 0 && !feature_exit_requested) {
                        current_submenu_index = 0;
                        in_sub_menu = true;
                        replayat::ReplayAttackLoop();
                        if (featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    SubGhzLifecycle::shutdown(true);
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (current_submenu_index == 1) {
                    current_submenu_index = 1;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    subjammer::subjammerSetup();
                    while (current_submenu_index == 1 && !feature_exit_requested) {
                        current_submenu_index = 1;
                        in_sub_menu = true;
                        subjammer::subjammerLoop();
                        if (featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    SubGhzLifecycle::shutdown(true);
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (current_submenu_index == 2) {
                    current_submenu_index = 2;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    SubBrute::subBruteSetup();
                    while (current_submenu_index == 2 && !feature_exit_requested) {
                        current_submenu_index = 2;
                        in_sub_menu = true;
                        SubBrute::subBruteLoop();
                        if (featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    SubGhzLifecycle::shutdown(true);
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (current_submenu_index == 3) {
                    current_submenu_index = 3;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    jammingdetector::Setup();
                    while (current_submenu_index == 3 && !feature_exit_requested) {
                        current_submenu_index = 3;
                        in_sub_menu = true;
                        jammingdetector::Loop();
                        if (featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    SubGhzLifecycle::shutdown(true);
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                } else if (current_submenu_index == 4) {
                    current_submenu_index = 4;
                    in_sub_menu = true;
                    feature_active = true;
                    feature_exit_requested = false;
                    SavedProfile::saveSetup();
                    while (current_submenu_index == 4 && !feature_exit_requested) {
                        current_submenu_index = 4;
                        in_sub_menu = true;
                        SavedProfile::saveLoop();
                        if (featureExitButtonPressed()) {
                            in_sub_menu = true;
                            is_main_menu = false;
                            submenu_initialized = false;
                            feature_active = false;
                            feature_exit_requested = false;
                            displaySubmenu();
                            delay(200);
                            while (isButtonPressed(BTN_SELECT)) {
                            }
                            break;
                        }
                    }
                    SubGhzLifecycle::shutdown(true);
                    if (feature_exit_requested) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                    }
                }
                break;
            }
        }
    }
}

static void subGhzReturnToMenuAfterTeardown() {
    // Teardown first, paint second. The legacy paths repainted the submenu
    // while CC1101 still owned SPI and then remounted SD underneath the live
    // TFT/menu code, which explains resets and the transient two-pixel LED
    // state observed specifically on SubGHz exit.
    SubGhzLifecycle::shutdown(true);
    in_sub_menu = true;
    is_main_menu = false;
    submenu_initialized = false;
    feature_active = false;
    feature_exit_requested = false;
    setTouchButtonInputEnabled(false);
    resetTouchNavHeldState();
    displaySubmenu();
}

static void launchSubGhzFeatureStable(int idx) {
    if (idx == subghz_NUM_SUBMENU_ITEMS - 1) {
        SubGhzLifecycle::shutdown(true);
        in_sub_menu = false;
        feature_active = false;
        feature_exit_requested = false;
        displayMenu();
        is_main_menu = false;
        return;
    }

    featureStartCue(FeatureFeedbackKind::SubGhz, (uint8_t)idx);
    current_submenu_index = idx;
    in_sub_menu = true;
    feature_active = true;
    feature_exit_requested = false;

    switch (idx) {
        case 0: replayat::ReplayAttackSetup(); break;
        case 1: subjammer::subjammerSetup(); break;
        case 2: SubBrute::subBruteSetup(); break;
        case 3: jammingdetector::Setup(); break;
        case 4: SavedProfile::saveSetup(); break;
        case 5: SubGhzWaterfall::Setup(); break;
        case 6: SubGhzPulseAnalyzer::Setup(); break;
        default:
            feature_exit_requested = true;
            break;
    }

    while (!feature_exit_requested && current_submenu_index == idx) {
        switch (idx) {
            case 0: replayat::ReplayAttackLoop(); break;
            case 1: subjammer::subjammerLoop(); break;
            case 2: SubBrute::subBruteLoop(); break;
            case 3: jammingdetector::Loop(); break;
            case 4: SavedProfile::saveLoop(); break;
            case 5: SubGhzWaterfall::Loop(); break;
            case 6: SubGhzPulseAnalyzer::Loop(); break;
            default: feature_exit_requested = true; break;
        }
        if (!feature_exit_requested && featureExitButtonPressed()) {
            feature_exit_requested = true;
        }
        delay(1);
    }

    subGhzReturnToMenuAfterTeardown();
}

void handleSubGHzSubmenuButtons() {
    if (isButtonPressedEdge(BTN_UP)) {
        current_submenu_index =
            (current_submenu_index - 1 + active_submenu_size) % active_submenu_size;
        last_interaction_time = millis();
        displaySubmenu();
        return;
    }

    if (isButtonPressedEdge(BTN_DOWN)) {
        current_submenu_index = (current_submenu_index + 1) % active_submenu_size;
        last_interaction_time = millis();
        displaySubmenu();
        return;
    }

    if (isButtonPressedEdge(BTN_SELECT)) {
        last_interaction_time = millis();
        launchSubGhzFeatureStable(current_submenu_index);
        return;
    }

    if (!feature_active) {
        int x = 0;
        int y = 0;
        if (!readMenuTouchXY(x, y)) return;
        for (int i = 0; i < active_submenu_size; ++i) {
            const int yPos = submenuItemY(i);
            if (x >= 10 && x <= 220 && y >= yPos && y <= yPos + 28) {
                current_submenu_index = i;
                last_interaction_time = millis();
                // Paint the touched item with the current accent before
                // launching it, matching physical-button navigation.
                displaySubmenu();
                delay(45);
                launchSubGhzFeatureStable(i);
                return;
            }
        }
    }
}

constexpr int TOOLS_IDX_TERMINAL   = 0;
constexpr int TOOLS_IDX_TOUCH      = 1;
constexpr int TOOLS_IDX_SD_FILES   = 2;
constexpr int TOOLS_IDX_WEB_USB_SD = 3;
constexpr int TOOLS_IDX_POWER_SCR  = 4;
constexpr int TOOLS_IDX_NRF        = 5;
constexpr int TOOLS_IDX_PIN_LOCK   = 6;
constexpr int TOOLS_IDX_BACK       = 7;

static void runToolsFeatureExitCleanup() {
    in_sub_menu = true;
    is_main_menu = false;
    submenu_initialized = false;
    feature_active = false;
    feature_exit_requested = false;
    setTouchButtonInputEnabled(false);
    setTouchNavLabels(nullptr, nullptr, nullptr, nullptr, nullptr);
    resetTouchNavHeldState();
    displaySubmenu();
    delay(200);
    while (isButtonPressed(BTN_SELECT)) {
    }
}

static void runToolsFeature(int idx, void (*setupFn)(), void (*loopFn)()) {
    const bool useTouchNav = (idx != TOOLS_IDX_TOUCH);
    // Tools may allocate SD, NVS, serial or touch resources.  They must never
    // overlap a retained Wardriver/Wi-Fi/BLE worker from the previous screen.
    pauseBackgroundRadioTasks();
    current_submenu_index = idx;
    in_sub_menu = true;
    feature_active = true;
    feature_exit_requested = false;
    if (useTouchNav) {
        setTouchButtonInputEnabled(true);
    }
    setupFn();
    while (current_submenu_index == idx && !feature_exit_requested) {
        current_submenu_index = idx;
        in_sub_menu = true;
        loopFn();
        if (feature_exit_requested) {
            break;
        }
        if (!useTouchNav && isButtonPressed(BTN_SELECT)) {
            break;
        }
    }
    if (idx == TOOLS_IDX_SD_FILES) {
        SdFileManager::shutdown();
    } else if (idx == TOOLS_IDX_WEB_USB_SD) {
        SdWebUsbDrive::shutdown();
    }
    runToolsFeatureExitCleanup();
}

static void launchToolsFeature(int idx) {
    switch (idx) {
        case TOOLS_IDX_TERMINAL:
            runToolsFeature(idx, Terminal::terminalSetup, Terminal::terminalLoop);
            break;
        case TOOLS_IDX_TOUCH:
            runToolsFeature(idx, TouchCalib::setup, TouchCalib::loop);
            break;
        case TOOLS_IDX_SD_FILES:
            runToolsFeature(idx, SdFileManager::setup, SdFileManager::loop);
            break;
        case TOOLS_IDX_WEB_USB_SD:
            runToolsFeature(idx, SdWebUsbDrive::setup, SdWebUsbDrive::loop);
            break;
        case TOOLS_IDX_POWER_SCR:
            runToolsFeature(idx, PowerAndScreen::setup, PowerAndScreen::loop);
            break;
        case TOOLS_IDX_NRF:
            runToolsFeature(idx, NrfTuningUI::setup, NrfTuningUI::loop);
            break;
        case TOOLS_IDX_PIN_LOCK:
            pauseBackgroundRadioTasks();
            current_submenu_index = idx;
            in_sub_menu = true;
            feature_active = true;
            feature_exit_requested = false;
            PinLock::manage();
            runToolsFeatureExitCleanup();
            break;
        default:
            break;
    }
}

void handleToolsSubmenuButtons() {
    if (isButtonPressedEdge(BTN_UP)) {
        current_submenu_index = (current_submenu_index - 1 + active_submenu_size) % active_submenu_size;
        last_interaction_time = millis();
        displaySubmenu();
        delay(200);
    }

    if (isButtonPressedEdge(BTN_DOWN)) {
        current_submenu_index = (current_submenu_index + 1) % active_submenu_size;
        last_interaction_time = millis();
        displaySubmenu();
        delay(200);
    }

    if (isButtonPressedEdge(BTN_SELECT)) {
        last_interaction_time = millis();
        delay(200);

        if (current_submenu_index == TOOLS_IDX_BACK) {
            in_sub_menu = false;
            feature_active = false;
            feature_exit_requested = false;
            displayMenu();
            handleButtons();
            is_main_menu = false;
            return;
        }

        launchToolsFeature(current_submenu_index);
        return;
    }

    if (!feature_active) {
        int x, y;
        if (!readMenuTouchXY(x, y)) {
            return;
        }

        for (int i = 0; i < active_submenu_size; i++) {
            int yPos = submenuItemY(i);

            int button_x1 = 10;
            int button_y1 = yPos;
            int button_x2 = 220;
            int button_y2 = yPos + 28;

            if (x >= button_x1 && x <= button_x2 && y >= button_y1 && y <= button_y2) {
                current_submenu_index = i;
                last_interaction_time = millis();
                displaySubmenu();
                delay(200);

                if (current_submenu_index == TOOLS_IDX_BACK) {
                    in_sub_menu = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displayMenu();
                    handleButtons();
                    is_main_menu = false;
                } else {
                    launchToolsFeature(current_submenu_index);
                }
                break;
            }
        }
    }
}

static void otherDismissPlaceholder() {
    delay(25);
    while (isButtonPressed(BTN_SELECT) || isButtonPressed(BTN_LEFT)) {
        delay(5);
    }
    while (!isButtonPressed(BTN_SELECT) && !isButtonPressed(BTN_LEFT)) {
        int x = 0, y = 0;
        if (!readTouchXYDismiss(x, y) && !readTouchXY(x, y)) {
            delay(12);
            continue;
        }
        if (isNotificationVisible()) {
            NotificationAction a = notificationHandleTouch(x, y);
            if (a != NotificationAction::None) {
                break;
            }
            hideNotification();
        }
        break;
    }
    if (in_sub_menu) {
        submenu_initialized = false;
        if (current_menu_index == 2 && other_layer == OTHER_LAYER_HOME) {
            other_menu_grid_initialized = false;
            last_other_menu_index = -1;
        }
        displaySubmenu();
    }
}

static bool otherDialogPhysicalButtonDown() {
    return isButtonPressed(BTN_SELECT) || isButtonPressed(BTN_LEFT) ||
           isButtonPressed(BTN_RIGHT) || isButtonPressed(BTN_UP) ||
           isButtonPressed(BTN_DOWN);
}

/** Consume the menu-entry press and require a genuinely released input state. */
static void otherWaitDialogInputReleased(uint32_t stableMs = 180) {
    uint32_t releasedSince = millis();
    for (;;) {
        if (otherDialogPhysicalButtonDown()) {
            releasedSince = millis();
        } else if ((uint32_t)(millis() - releasedSince) >= stableMs) {
            resetTouchNavHeldState();
            return;
        }
        delay(6);
    }
}

/**
 * NFC owns pins reused by other peripherals on DIV V2.1.  Enter only after a
 * complete new short press: a held menu press and long/bouncing presses are
 * consumed, never interpreted as confirmation.
 */
static bool otherConfirmNfcEntry() {
    showNotificationConfirm(
        tr("NFC shared hardware"),
        tr("Leaving NFC safely requires reading a tag. SELECT: Continue. LEFT: Cancel."));
    otherWaitDialogInputReleased();

    for (;;) {
        int x = 0;
        int y = 0;
        if (readTouchXYDismiss(x, y) || readTouchXY(x, y)) {
            const NotificationAction action = notificationHandleTouch(x, y);
            if (action == NotificationAction::Ok) {
                otherWaitDialogInputReleased(100);
                return true;
            }
            if (action == NotificationAction::Close) {
                otherWaitDialogInputReleased(100);
                return false;
            }
        }

        const bool selectDown = isButtonPressed(BTN_SELECT);
        const bool cancelDown = isButtonPressed(BTN_LEFT);
        if (selectDown || cancelDown) {
            const int pin = selectDown ? BTN_SELECT : BTN_LEFT;
            const uint32_t pressedAt = millis();
            delay(28);
            if (!isButtonPressed(pin)) {
                continue;
            }
            while (isButtonPressed(pin) &&
                   (uint32_t)(millis() - pressedAt) < 750u) {
                delay(6);
            }
            const bool longPress = isButtonPressed(pin) ||
                                   (uint32_t)(millis() - pressedAt) >= 750u;
            while (isButtonPressed(pin)) {
                delay(6);
            }
            otherWaitDialogInputReleased(140);
            if (longPress) {
                // A sustained press is deliberately ignored. Keep the modal
                // visible and wait for a deliberate short press or touch.
                notificationRedrawIfVisible();
                continue;
            }
            hideNotification();
            return selectDown;
        }
        delay(8);
    }
}

static bool otherIrHardwareReady() {
    if (nrfIrHardwareAvailable()) {
        return true;
    }

    // IR presence is probed independently from NRF3. This supports both the
    // original two-radio/VS1838B PCB and custom boards; a third nRF alone is
    // no longer treated as proof that the receiver is absent.
    feature_active = true;
    showNotification("IR hardware unavailable",
                     "VS1838B receiver was not detected on GPIO21.");
    otherDismissPlaceholder();
    feature_active = false;
    return false;
}

static void otherEnterIrMenu() {
    if (!otherIrHardwareReady()) {
        return;
    }
    other_layer = OTHER_LAYER_IR;
    other_menu_grid_initialized = false;
    last_other_menu_index = -1;
    current_submenu_index = 0;
    updateActiveSubmenu();
    submenu_initialized = false;
    displaySubmenu();
}

static void otherRfidReturnGuard() {
    delay(120);
    for (int i = 0; i < 120; i++) {
        if (!isButtonPressed(BTN_SELECT) && !isButtonPressed(BTN_LEFT) &&
            !isButtonPressed(BTN_RIGHT) && !isButtonPressed(BTN_UP) &&
            !isButtonPressed(BTN_DOWN) && !isTouchDownDismiss()) {
            break;
        }
        delay(5);
    }
    delay(120);
}

static void otherRfidPlaceholderAction(int idx) {
    if (idx == 8) {
        pauseBackgroundRadioTasks();
        feature_active = true;
        featureStartCue(FeatureFeedbackKind::Nfc, 8);
        RfidNfc::beginGuardedSession();
        feature_exit_requested = false;
        setTouchButtonInputEnabled(true);
        RfidNfc::sessionNdefStudio();
        RfidNfc::ensureTagReadBeforeExit();
        setTouchButtonInputEnabled(false);
        feature_exit_requested = false;
        nrfSupervisorInit();
        otherRfidReturnGuard();
        submenu_initialized = false;
        displaySubmenu();
        feature_active = false;
        return;
    }
    feature_active = true;
    if (!RfidNfc::begin()) {
        showNotification("RFID/NFC", "PN532 not found. Check SPI wiring/pins.");
        otherDismissPlaceholder();
        feature_active = false;
        return;
    }
    featureStartCue(FeatureFeedbackKind::Nfc, (uint8_t)idx);
    RfidNfc::beginGuardedSession();
    feature_exit_requested = false;
    setTouchButtonInputEnabled(true);
    for (;;) {
        RfidNfc::clearSessionRetry();
        switch (idx) {
            case 0:
                RfidNfc::sessionCardReader();
                break;
            case 1:
                RfidNfc::sessionClone();
                break;
            case 2:
                RfidNfc::sessionErase();
                break;
            case 3:
                RfidNfc::sessionDump();
                break;
            case 4:
                RfidNfc::sessionDecodeAccess();
                break;
            case 5:
                RfidNfc::sessionJamReader();
                break;
            case 6:
                RfidNfc::sessionTagDisrupt();
                break;
            case 7:
                RfidNfc::sessionDisruptEmulate();
                break;
            default:
                feature_active = false;
                restoreSdAfterSharedSpi();
                return;
        }
        if (feature_exit_requested || !RfidNfc::consumeSessionRetry()) {
            break;
        }
        feature_exit_requested = false;
    }
    RfidNfc::ensureTagReadBeforeExit();
    feature_exit_requested = false;
    nrfSupervisorInit();
    otherRfidReturnGuard();
    submenu_initialized = false;
    displaySubmenu();
    feature_active = false;
}

static void otherGpsPlaceholderAction(int idx) {
    // Keep both GPS entry points symmetrical.  Wardriver already performs this
    // internally, but Satellite Scanner previously depended on caller history.
    pauseBackgroundRadioTasks();
    feature_active = true;
    featureStartCue(FeatureFeedbackKind::Gps, (uint8_t)idx);
    if (idx == 0) {
        feature_exit_requested = false;
        setTouchButtonInputEnabled(true);
        for (;;) {
            GpsWardriver::clearSessionRetry();
            GpsWardriver::session();
            if (feature_exit_requested || !GpsWardriver::consumeSessionRetry()) {
                break;
            }
            feature_exit_requested = false;
        }
        setTouchButtonInputEnabled(false);
    } else {
        switch (idx) {
            case 1:
                GpsSatelliteScanner::session();
                break;
            case 2:
                GpsTrackLogger::session();
                break;
            case 3:
                GpsWaypointCompass::session();
                break;
            default:
                feature_active = false;
                return;
        }
    }
    otherRfidReturnGuard();
    submenu_initialized = false;
    displaySubmenu();
    feature_active = false;
}

static void otherGameAction(int idx) {
    featureFeedbackStop();
    feature_active = true;
    feature_exit_requested = false;
    pauseBackgroundRadioTasks();
    setTouchButtonInputEnabled(true);
    resetTouchNavHeldState();

    switch (idx) {
      case 0:
        setTouchNavLabels("Left", "Down", "Exit", "Up", "Right");
        SnakeGame::setup();
        while (!feature_exit_requested) SnakeGame::loop();
        SnakeGame::shutdown();
        break;
      case 1:
        setTouchNavLabels(nullptr, "Down", "Exit", "Up", nullptr);
        PongGame::run();
        break;
      case 2:
        setTouchNavLabels("Left", "Down", "Exit", "Rotate", "Right");
        TetrisGame::run();
        break;
      case 3:
        setTouchNavLabels("Left", nullptr, "Exit", "Launch", "Right");
        BreakoutGame::run();
        break;
      case 4:
        setTouchNavLabels("Left", nullptr, "Exit", "Fire", "Right");
        SpaceInvadersGame::run();
        break;
      case 5:
        setTouchNavLabels("Left", "Down", "Fire/Hold", "Up", "Right");
        MissileCommandGame::run();
        break;
      case 6:
        setTouchNavLabels("Left", "Exit", "Drop", nullptr, "Right");
        ConnectFourGame::run();
        break;
      case 7:
        setTouchNavLabels("Hit", "Stand", "Next/Hold", "Hit", "Stand");
        BlackjackGame::run();
        break;
      case 8:
        setTouchNavLabels("Prev", "Hold", "Draw/Hold", "Hold", "Next");
        FiveCardDrawGame::run();
        break;
      case 9:
        setTouchNavLabels("Aim-", "Power-", "Shoot/Hold", "Power+", "Aim+");
        EightBallGame::run();
        break;
      default:
        break;
    }

    releaseReservedGameFrameBuffer();
    setTouchNavLabels(nullptr, nullptr, nullptr, nullptr, nullptr);
    setTouchButtonInputEnabled(false);
    feature_exit_requested = false;
    otherRfidReturnGuard();
    submenu_initialized = false;
    displaySubmenu();
    feature_active = false;
}

static void runFavoritesLauncher() {
    pauseBackgroundRadioTasks();
    feature_active = true;
    feature_exit_requested = false;
    FavoritesUI::FavToolId chosen = FavoritesUI::FavToolId::WifiScanner;
    const bool picked = FavoritesUI::runModalAndPick(chosen);
    feature_active = false;
    feature_exit_requested = false;

    if (picked) {
        using FT = FavoritesUI::FavToolId;
        switch (chosen) {
            case FT::WifiScanner:
                feature_active = true; WifiScan::wifiscanSetup();
                while (!feature_exit_requested && !featureExitButtonPressed()) WifiScan::wifiscanLoop();
                WifiScan::wifiscanShutdown(); break;
            case FT::WifiWaterfall:
                runWifiWaterfallFeature(); break;
            case FT::ArpScanner:
                feature_active = true; ArpScanner::arpScannerSetup();
                while (!feature_exit_requested && !featureExitButtonPressed()) ArpScanner::arpScannerLoop();
                break;
            case FT::PacketMonitor:
                feature_active = true; PacketMonitor::ptmSetup();
                while (!feature_exit_requested) PacketMonitor::ptmLoop();
                PacketMonitor::ptmShutdown(); break;
            case FT::BleScanner:
                feature_active = true; BleScan::bleScanSetup();
                while (!feature_exit_requested) BleScan::bleScanLoop();
                BleScan::exit(); break;
            case FT::BleDucky:
                runBleDuckyFeature(); break;
            case FT::MacroPad:
                runMacroPadFeature(); break;
            case FT::SubGhzWaterfall:
                launchSubGhzFeatureStable(5); break;
            case FT::PulseAnalyzer:
                launchSubGhzFeatureStable(6); break;
            case FT::SubGhzSaved:
                launchSubGhzFeatureStable(4); break;
            case FT::IrLearningRemote:
                feature_active = true; IRLearningRemote::setup();
                while (!feature_exit_requested) IRLearningRemote::loop();
                IRLearningRemote::shutdown(); break;
            case FT::IrUniversal:
                feature_active = true; IRUniversalController::setup();
                while (!feature_exit_requested) IRUniversalController::loop();
                IRUniversalController::shutdown(); break;
            case FT::NfcCardReader:
                otherRfidPlaceholderAction(0); break;
            case FT::NfcNdefStudio:
                otherRfidPlaceholderAction(8); break;
            case FT::GpsTrackLogger:
                otherGpsPlaceholderAction(2); break;
            case FT::GpsWaypointCompass:
                otherGpsPlaceholderAction(3); break;
            case FT::GpsSatellites:
                otherGpsPlaceholderAction(1); break;
            case FT::SdWebUsbDrive:
                runToolsFeature(TOOLS_IDX_WEB_USB_SD, SdWebUsbDrive::setup, SdWebUsbDrive::loop); break;
            case FT::PowerAndScreen:
                runToolsFeature(TOOLS_IDX_POWER_SCR, PowerAndScreen::setup, PowerAndScreen::loop); break;
            case FT::SdFileManager:
                runToolsFeature(TOOLS_IDX_SD_FILES, SdFileManager::setup, SdFileManager::loop); break;
            default: break;
        }
    }

    feature_active = false;
    feature_exit_requested = false;
    setTouchButtonInputEnabled(false);
    resetTouchNavHeldState();
    current_menu_index = 2;
    other_layer = OTHER_LAYER_HOME;
    in_sub_menu = true;
    other_menu_grid_initialized = false;
    last_other_menu_index = -1;
    updateActiveSubmenu();
    displaySubmenu();
}

static void handleGamesSelection() {
    if (current_submenu_index == games_NUM_SUBMENU_ITEMS - 1) {
        other_layer = OTHER_LAYER_HOME;
        other_menu_grid_initialized = false;
        last_other_menu_index = -1;
        current_submenu_index = 0;
        updateActiveSubmenu();
        submenu_initialized = false;
        displaySubmenu();
        is_main_menu = false;
        return;
    }

    otherGameAction(current_submenu_index);
}

void handleOtherSubmenuButtons() {
    if (other_layer == OTHER_LAYER_HOME) {
        const int itemCount = otherHomeCount();

        if (isButtonPressedEdge(BTN_UP)) {
            current_submenu_index =
                (current_submenu_index - OTHER_GRID_COLS + itemCount) % itemCount;
            last_interaction_time = millis();
            displaySubmenu();
            delay(200);
        }

        if (isButtonPressedEdge(BTN_DOWN)) {
            current_submenu_index =
                (current_submenu_index + OTHER_GRID_COLS) % itemCount;
            last_interaction_time = millis();
            displaySubmenu();
            delay(200);
        }

        if (isButtonPressedEdge(BTN_LEFT)) {
            current_submenu_index = (current_submenu_index - 1 + itemCount) % itemCount;
            last_interaction_time = millis();
            displaySubmenu();
            delay(200);
        }

        if (isButtonPressedEdge(BTN_RIGHT)) {
            current_submenu_index = (current_submenu_index + 1) % itemCount;
            last_interaction_time = millis();
            displaySubmenu();
            delay(200);
        }
    } else {
        if (isButtonPressedEdge(BTN_UP)) {
            current_submenu_index =
                (current_submenu_index - 1 + active_submenu_size) % active_submenu_size;
            last_interaction_time = millis();
            displaySubmenu();
            delay(200);
        }

        if (isButtonPressedEdge(BTN_DOWN)) {
            current_submenu_index = (current_submenu_index + 1) % active_submenu_size;
            last_interaction_time = millis();
            displaySubmenu();
            delay(200);
        }
    }

    if (isButtonPressedEdge(BTN_SELECT)) {
        last_interaction_time = millis();
        delay(200);

        if (other_layer == OTHER_LAYER_HOME) {
            const int action = otherHomeAction(current_submenu_index);
            if (action == 5) {
                in_sub_menu = false;
                feature_active = false;
                feature_exit_requested = false;
                displayMenu();
                handleButtons();
                is_main_menu = false;
            } else if (action == 4) {
                runFavoritesLauncher();
            } else if (action == 0) {
                otherEnterIrMenu();
            } else if (action == 1) {
                other_layer = OTHER_LAYER_RFID;
                other_menu_grid_initialized = false;
                last_other_menu_index = -1;
                current_submenu_index = 0;
                updateActiveSubmenu();
                submenu_initialized = false;
                displaySubmenu();
            } else if (action == 2) {
                other_layer = OTHER_LAYER_GPS;
                other_menu_grid_initialized = false;
                last_other_menu_index = -1;
                current_submenu_index = 0;
                updateActiveSubmenu();
                submenu_initialized = false;
                displaySubmenu();
            } else if (action == 3) {
                other_layer = OTHER_LAYER_GAMES;
                other_menu_grid_initialized = false;
                last_other_menu_index = -1;
                current_submenu_index = 0;
                updateActiveSubmenu();
                submenu_initialized = false;
                displaySubmenu();
            }
        } else if (other_layer == OTHER_LAYER_IR) {
            if (current_submenu_index == ir_NUM_SUBMENU_ITEMS - 1) {
                other_layer = OTHER_LAYER_HOME;
                other_menu_grid_initialized = false;
                last_other_menu_index = -1;
                current_submenu_index = 0;
                feature_active = false;
                feature_exit_requested = false;
                updateActiveSubmenu();
                submenu_initialized = false;
                displaySubmenu();
                is_main_menu = false;
            } else if (current_submenu_index == 0) {
                current_submenu_index = 0;
                in_sub_menu = true;
                feature_active = true;
                feature_exit_requested = false;
                IRRemoteFeature::setup();
                while (current_submenu_index == 0 && !feature_exit_requested) {
                    current_submenu_index = 0;
                    in_sub_menu = true;
                    IRRemoteFeature::loop();
                    if (featureExitButtonPressed()) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                        while (featureExitButtonPressed()) {
                        }
                        break;
                    }
                }
                IRRemoteFeature::shutdown();
                if (feature_exit_requested) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                }
            } else if (current_submenu_index == 1) {
                current_submenu_index = 1;
                in_sub_menu = true;
                feature_active = true;
                feature_exit_requested = false;
                IRSavedProfile::setup();
                while (current_submenu_index == 1 && !feature_exit_requested) {
                    current_submenu_index = 1;
                    in_sub_menu = true;
                    IRSavedProfile::loop();
                    if (featureExitButtonPressed()) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                        while (featureExitButtonPressed()) {
                        }
                        break;
                    }
                }
                IRSavedProfile::shutdown();
                if (feature_exit_requested) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                }
            } else if (current_submenu_index == 2) {
                current_submenu_index = 2;
                in_sub_menu = true;
                feature_active = true;
                feature_exit_requested = false;
                IRUniversalController::setup();
                while (current_submenu_index == 2 && !feature_exit_requested) {
                    current_submenu_index = 2;
                    in_sub_menu = true;
                    IRUniversalController::loop();
                    if (featureExitButtonPressed()) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                        while (featureExitButtonPressed()) {
                        }
                        break;
                    }
                }
                IRUniversalController::shutdown();
                if (feature_exit_requested) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                }
            } else if (current_submenu_index == 3) {
                current_submenu_index = 3;
                in_sub_menu = true;
                feature_active = true;
                feature_exit_requested = false;
                IRLearningRemote::setup();
                while (current_submenu_index == 3 && !feature_exit_requested) {
                    current_submenu_index = 3;
                    in_sub_menu = true;
                    IRLearningRemote::loop();
                }
                IRLearningRemote::shutdown();
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                setTouchButtonInputEnabled(false);
                resetTouchNavHeldState();
                displaySubmenu();
                delay(180);
            }
        } else if (other_layer == OTHER_LAYER_RFID) {
            if (current_submenu_index == rfid_NUM_SUBMENU_ITEMS - 1) {
                other_layer = OTHER_LAYER_HOME;
                other_menu_grid_initialized = false;
                last_other_menu_index = -1;
                current_submenu_index = 0;
                updateActiveSubmenu();
                submenu_initialized = false;
                displaySubmenu();
                is_main_menu = false;
            } else {
                otherRfidPlaceholderAction(current_submenu_index);
            }
        } else if (other_layer == OTHER_LAYER_GPS) {
            if (current_submenu_index == gps_NUM_SUBMENU_ITEMS - 1) {
                other_layer = OTHER_LAYER_HOME;
                other_menu_grid_initialized = false;
                last_other_menu_index = -1;
                current_submenu_index = 0;
                updateActiveSubmenu();
                submenu_initialized = false;
                displaySubmenu();
                is_main_menu = false;
            } else {
                otherGpsPlaceholderAction(current_submenu_index);
            }
        } else if (other_layer == OTHER_LAYER_GAMES) {
            handleGamesSelection();
        }
    }

    if (!feature_active) {
        int x, y;
        if (!readMenuTouchXY(x, y)) { return; }
        delay(10);

        int touched_slot = -1;
        if (other_layer == OTHER_LAYER_HOME) {
            for (int i = 0; i < otherHomeCount(); i++) {
                int column = i % OTHER_GRID_COLS;
                int row = i / OTHER_GRID_COLS;
                int x_position = (column == 0) ? X_OFFSET_LEFT : X_OFFSET_RIGHT;
                int y_position = Y_START + row * Y_SPACING;
                int button_x1 = x_position;
                int button_y1 = y_position;
                int button_x2 = x_position + MENU_CARD_W;
                int button_y2 = y_position + MENU_CARD_H;
                if (x >= button_x1 && x <= button_x2 && y >= button_y1 && y <= button_y2) {
                    touched_slot = i;
                    break;
                }
            }
        } else {
            for (int i = 0; i < active_submenu_size; i++) {
                int yPos = submenuItemY(i);

                int button_x1 = 6;
                int button_y1 = yPos;
                int button_x2 = 234;
                int button_y2 = yPos + submenuItemHeight();

                if (x >= button_x1 && x <= button_x2 && y >= button_y1 && y <= button_y2) {
                    touched_slot = i;
                    break;
                }
            }
        }

        if (touched_slot < 0) {
            return;
        }

        current_submenu_index = touched_slot;
        last_interaction_time = millis();
        displaySubmenu();
        delay(200);

        if (other_layer == OTHER_LAYER_HOME) {
            const int action = otherHomeAction(current_submenu_index);
            if (action == 5) {
                in_sub_menu = false;
                feature_active = false;
                feature_exit_requested = false;
                displayMenu();
                handleButtons();
                is_main_menu = false;
            } else if (action == 4) {
                runFavoritesLauncher();
            } else if (action == 0) {
                otherEnterIrMenu();
            } else if (action == 1) {
                other_layer = OTHER_LAYER_RFID;
                other_menu_grid_initialized = false;
                last_other_menu_index = -1;
                current_submenu_index = 0;
                updateActiveSubmenu();
                submenu_initialized = false;
                displaySubmenu();
            } else if (action == 2) {
                other_layer = OTHER_LAYER_GPS;
                other_menu_grid_initialized = false;
                last_other_menu_index = -1;
                current_submenu_index = 0;
                updateActiveSubmenu();
                submenu_initialized = false;
                displaySubmenu();
            } else if (action == 3) {
                other_layer = OTHER_LAYER_GAMES;
                other_menu_grid_initialized = false;
                last_other_menu_index = -1;
                current_submenu_index = 0;
                updateActiveSubmenu();
                submenu_initialized = false;
                displaySubmenu();
            }
        } else if (other_layer == OTHER_LAYER_IR) {
            if (current_submenu_index == ir_NUM_SUBMENU_ITEMS - 1) {
                other_layer = OTHER_LAYER_HOME;
                other_menu_grid_initialized = false;
                last_other_menu_index = -1;
                current_submenu_index = 0;
                feature_active = false;
                feature_exit_requested = false;
                updateActiveSubmenu();
                submenu_initialized = false;
                displaySubmenu();
                is_main_menu = false;
            } else if (current_submenu_index == 0) {
                current_submenu_index = 0;
                in_sub_menu = true;
                feature_active = true;
                feature_exit_requested = false;
                IRRemoteFeature::setup();
                while (current_submenu_index == 0 && !feature_exit_requested) {
                    current_submenu_index = 0;
                    in_sub_menu = true;
                    IRRemoteFeature::loop();
                    if (featureExitButtonPressed()) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                        while (featureExitButtonPressed()) {
                        }
                        break;
                    }
                }
                IRRemoteFeature::shutdown();
                if (feature_exit_requested) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                }
            } else if (current_submenu_index == 1) {
                current_submenu_index = 1;
                in_sub_menu = true;
                feature_active = true;
                feature_exit_requested = false;
                IRSavedProfile::setup();
                while (current_submenu_index == 1 && !feature_exit_requested) {
                    current_submenu_index = 1;
                    in_sub_menu = true;
                    IRSavedProfile::loop();
                    if (featureExitButtonPressed()) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                        while (featureExitButtonPressed()) {
                        }
                        break;
                    }
                }
                IRSavedProfile::shutdown();
                if (feature_exit_requested) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                }
            } else if (current_submenu_index == 2) {
                current_submenu_index = 2;
                in_sub_menu = true;
                feature_active = true;
                feature_exit_requested = false;
                IRUniversalController::setup();
                while (current_submenu_index == 2 && !feature_exit_requested) {
                    current_submenu_index = 2;
                    in_sub_menu = true;
                    IRUniversalController::loop();
                    if (featureExitButtonPressed()) {
                        in_sub_menu = true;
                        is_main_menu = false;
                        submenu_initialized = false;
                        feature_active = false;
                        feature_exit_requested = false;
                        displaySubmenu();
                        delay(200);
                        while (featureExitButtonPressed()) {
                        }
                        break;
                    }
                }
                IRUniversalController::shutdown();
                if (feature_exit_requested) {
                    in_sub_menu = true;
                    is_main_menu = false;
                    submenu_initialized = false;
                    feature_active = false;
                    feature_exit_requested = false;
                    displaySubmenu();
                    delay(200);
                }
            } else if (current_submenu_index == 3) {
                current_submenu_index = 3;
                in_sub_menu = true;
                feature_active = true;
                feature_exit_requested = false;
                IRLearningRemote::setup();
                while (current_submenu_index == 3 && !feature_exit_requested) {
                    current_submenu_index = 3;
                    in_sub_menu = true;
                    IRLearningRemote::loop();
                }
                IRLearningRemote::shutdown();
                in_sub_menu = true;
                is_main_menu = false;
                submenu_initialized = false;
                feature_active = false;
                feature_exit_requested = false;
                setTouchButtonInputEnabled(false);
                resetTouchNavHeldState();
                displaySubmenu();
                delay(180);
            }
        } else if (other_layer == OTHER_LAYER_RFID) {
            if (current_submenu_index == rfid_NUM_SUBMENU_ITEMS - 1) {
                other_layer = OTHER_LAYER_HOME;
                other_menu_grid_initialized = false;
                last_other_menu_index = -1;
                current_submenu_index = 0;
                updateActiveSubmenu();
                submenu_initialized = false;
                displaySubmenu();
                is_main_menu = false;
            } else {
                otherRfidPlaceholderAction(current_submenu_index);
            }
        } else if (other_layer == OTHER_LAYER_GPS) {
            if (current_submenu_index == gps_NUM_SUBMENU_ITEMS - 1) {
                other_layer = OTHER_LAYER_HOME;
                other_menu_grid_initialized = false;
                last_other_menu_index = -1;
                current_submenu_index = 0;
                updateActiveSubmenu();
                submenu_initialized = false;
                displaySubmenu();
                is_main_menu = false;
            } else {
                otherGpsPlaceholderAction(current_submenu_index);
            }
        } else if (other_layer == OTHER_LAYER_GAMES) {
            handleGamesSelection();
        }
    }
}

void handleAboutPage() {
  feature_active = true;
  feature_exit_requested = false;

  tft.fillScreen(UI_BG);
  currentBatteryVoltage = readBatteryVoltage();
  drawStatusBar(currentBatteryVoltage, true);

  tft.setTextDatum(TL_DATUM);
  tft.setTextSize(1);

  tft.setTextFont(2);
  tft.setTextColor(UI_ICON, UI_BG);
  tft.setCursor(12, 38);
  tft.print("MK SIGNAL DIV V2.1");

  tft.setTextFont(1);
  tft.setTextColor(UI_DIM_TEXT, UI_BG);
  tft.setCursor(12, 60);
  tft.printRaw("2.1.0-navrh01-33langs (MK SIGNAL)");

  tft.drawFastHLine(12, 78, 216, UI_LINE);

  // Keep translated labels on their own line. Several localized labels are
  // wider than their English key (for example Spanish "Compilacion" and the
  // Cyrillic/CJK variants), so a fixed two-column layout caused collisions
  // with the value. Stacked rows remain stable in every supported language.
  const int xLabel = 14;
  const int labelY = 88;
  const int valueOffset = 14;
  const int blockStep = 34;

  auto drawAboutRow = [&](int y, const char* label, const char* value) {
    tft.setTextColor(D01_BLUE, UI_BG);
    tft.setCursor(xLabel, y);
    tft.print(label);
    tft.setTextColor(UI_TEXT, UI_BG);
    tft.setCursor(xLabel, y + valueOffset);
    tft.print(value);
  };

  drawAboutRow(labelY, "Board", "ESP32 DIV V2.1 by MK");
  drawAboutRow(labelY + blockStep, "Build", "V2.1 Enhanced by MK SIGNAL");
  drawAboutRow(labelY + blockStep * 2, "Source Code",
               "github.com/K-Spade/ESP32-DIV");

  const int creditsY = labelY + blockStep * 3;
  tft.setTextColor(D01_BLUE, UI_BG);
  tft.setCursor(xLabel, creditsY);
  tft.print("Credits");
  tft.setTextColor(UI_TEXT, UI_BG);
  tft.setCursor(xLabel, creditsY + 14);
  tft.print("CiferTech ESP32 DIV Project");

  tft.setCursor(xLabel, creditsY + 29);
  tft.print("MK SIGNAL");
  tft.setCursor(xLabel, creditsY + 44);
  tft.print("tyrannosaurus_pcb");
  tft.setCursor(xLabel, creditsY + 59);
  tft.print("netcat_0");

  // NÁVRH 01 About screen (003): mint hearts flanking centered tribute text.
  auto drawCreditHeart = [](int16_t cx, int16_t cy, uint16_t color) {
    tft.fillCircle(cx - 2, cy - 2, 2, color);
    tft.fillCircle(cx + 2, cy - 2, 2, color);
    tft.fillTriangle(cx - 5, cy - 1, cx + 5, cy - 1, cx, cy + 5, color);
  };
  const char* thankYou = "Thank you CiferTech for your work";
  tft.setTextColor(UI_TEXT, UI_BG);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(thankYou, TFT_WIDTH / 2, 282);
  drawCreditHeart(11, 282, UI_ACCENT);
  drawCreditHeart(TFT_WIDTH - 11, 282, UI_ACCENT);
  tft.setTextDatum(TL_DATUM);

  tft.setTextColor(UI_DIM_TEXT, UI_BG);
  tft.setCursor(16, 304);
  tft.print("SELECT / tap to go back");

  while (!feature_exit_requested) {
    if (isButtonPressed(BTN_SELECT) || isButtonPressed(BTN_LEFT)) {
      last_interaction_time = millis();
      feature_exit_requested = true;
      delay(200);
      break;
    }

    int x, ty;
    if (readTouchXY(x, ty)) {
      last_interaction_time = millis();
      feature_exit_requested = true;
      delay(200);
      break;
    }

    delay(20);
  }

  feature_active = false;
  feature_exit_requested = false;
  in_sub_menu = false;
  submenu_initialized = false;

  menu_initialized = false;
  last_menu_index = -1;
  is_main_menu = false;
  displayMenu();
}

void handleSettingsSubmenuButtons() {

  feature_active = true;
  feature_exit_requested = false;

  AppSettingsUI::setup();
  while (!feature_exit_requested) {
    AppSettingsUI::loop();
  }

  feature_active = false;
  feature_exit_requested = false;

  in_sub_menu = false;
  submenu_initialized = false;

  menu_initialized = false;
  last_menu_index = -1;
  is_main_menu = false;
  displayMenu();
}

void handleButtons() {
    if (in_sub_menu) {
        switch (current_menu_index) {

            case 0: handleWiFiSubmenuButtons(); break;
            case 1: handleNRFSubmenuButtons(); break;
            case 2: handleOtherSubmenuButtons(); break;
            case 3: /* Settings: full-screen AppSettings, not list submenu */ break;
            case 4: handleBluetoothSubmenuButtons(); break;
            case 5: handleSubGHzSubmenuButtons(); break;
            case 6: handleToolsSubmenuButtons(); break;
            default: break;
        }
    } else {

        if (isButtonPressedEdge(BTN_UP) && !is_main_menu) {
            current_menu_index--;
            if (current_menu_index < 0) {
                current_menu_index = NUM_MENU_ITEMS - 1;
            }
            last_interaction_time = millis();
            displayMenu();
            delay(200);
        }

        if (isButtonPressedEdge(BTN_DOWN) && !is_main_menu) {
            current_menu_index++;
            if (current_menu_index >= NUM_MENU_ITEMS) {
                current_menu_index = 0;
            }
            last_interaction_time = millis();
            displayMenu();
            delay(200);
        }

        if (isButtonPressedEdge(BTN_LEFT) && !is_main_menu) {
            int row = current_menu_index % 4;
            if (current_menu_index >= 4) {
                current_menu_index = row;
            } else if (current_menu_index == 0) {
                current_menu_index = 3;
            } else {
                current_menu_index = row - 1;
            }
            last_interaction_time = millis();
            displayMenu();
            delay(200);
        }

        if (isButtonPressedEdge(BTN_RIGHT) && !is_main_menu) {
            int row = current_menu_index % 4;
            if (current_menu_index < 4) {
                current_menu_index = row + 4;
            } else if (current_menu_index == 7) {
                current_menu_index = 0;
            } else {
                current_menu_index = row + 5;
            }
            last_interaction_time = millis();
            displayMenu();
            delay(200);
        }

        if (isButtonPressedEdge(BTN_SELECT)) {
            last_interaction_time = millis();
            delay(200);

            if (current_menu_index == 3) {
                handleSettingsSubmenuButtons();
            } else if (current_menu_index == 7) {
                handleAboutPage();
            } else {
                updateActiveSubmenu();

                if (active_submenu_items && active_submenu_size > 0) {
                    current_submenu_index = 0;
                    if (current_menu_index == 2) {
                        other_layer = OTHER_LAYER_HOME;
                        other_menu_grid_initialized = false;
                        last_other_menu_index = -1;
                    }
                    in_sub_menu = true;
                    submenu_initialized = false;
                    displaySubmenu();
                }

                if (is_main_menu) {
                    is_main_menu = false;
                    displayMenu();
                } else {
                    is_main_menu = true;
                }
            }
        }

        static unsigned long lastTouchTime = 0;
        const unsigned long touchFeedbackDelay = 100;

        if (!feature_active && (millis() - lastTouchTime >= touchFeedbackDelay)) {
            int x, y;
            if (!readMenuTouchXY(x, y)) { return; }
            delay(10);
        for (int i = 0; i < NUM_MENU_ITEMS; i++) {
                int column = i / 4;
                int row = i % 4;
                int x_position = (column == 0) ? X_OFFSET_LEFT : X_OFFSET_RIGHT;
                int y_position = Y_START + row * Y_SPACING;

                int button_x1 = x_position;
                int button_y1 = y_position;
                int button_x2 = x_position + MENU_CARD_W;
                int button_y2 = y_position + MENU_CARD_H;

                if (x >= button_x1 && x <= button_x2 && y >= button_y1 && y <= button_y2) {
                    current_menu_index = i;
                    last_interaction_time = millis();
                    displayMenu();

                    // One tap selects and opens. The old code only opened the
                    // item when the finger was still down after 100 ms, so
                    // ordinary short taps appeared to be ignored. Wait for a
                    // clean release before drawing the next screen to prevent
                    // the same touch from activating an item there as well.
                    unsigned long startTime = millis();
                    bool released = false;
                    while (millis() - startTime < 600u) {
                        if (!isTouchDownDismiss()) {
                            released = true;
                            break;
                        }
                        delay(5);
                    }

                    if (released) {
                        if (current_menu_index == 3) {
                            handleSettingsSubmenuButtons();
                        } else if (current_menu_index == 7) {
                            handleAboutPage();
                        } else {
                            updateActiveSubmenu();

                            if (active_submenu_items && active_submenu_size > 0) {
                                current_submenu_index = 0;
                                if (current_menu_index == 2) {
                                    other_layer = OTHER_LAYER_HOME;
                                    other_menu_grid_initialized = false;
                                    last_other_menu_index = -1;
                                }
                                in_sub_menu = true;
                                submenu_initialized = false;
                                displaySubmenu();
                            } else {
                                if (is_main_menu) {
                                    is_main_menu = false;
                                    displayMenu();
                                } else {
                                    is_main_menu = true;
                                }
                            }
                        }
                    }
                    lastTouchTime = millis();
                    delay(40);
                    break;
                }
            }
        }
    }
}

void setup() {
  Serial.begin(115200);
  delay(50);
  Serial.println("[boot] start");

#if !BOARD_HAS_ESP32S3
  // Weak USB / backlight load can brownout classic ESP32 during intro.
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);
#endif

  tft.init();
  tft.setRotation(TFT_ROTATION);

  ledcSetup(PWM_CHANNEL, PWM_FREQ, PWM_RESOLUTION);
  ledcAttachPin(BACKLIGHT_PIN, PWM_CHANNEL);
  setBrightness(80);

  // Restore the language, theme and calibrated touch coordinates from the
  // internal NVS snapshot before the optional PIN gate. No SD or radio bus is
  // touched by this early UI path.
  settingsLoadEarlyUi();
  applyThemeToPalette(settings().theme);

  tft.fillScreen(TFT_BLACK);

  loading(100, UI_ICON, 0, 0, 2, true);

  tft.fillScreen(TFT_BLACK);
  displayLogo(MK_SIGNAL_GREEN, 450);

  // Initialise touch AND PCF8574 physical buttons BEFORE the PIN gate so
  // physical D-pad controls work even if touchscreen calibration is off!
  setupTouchscreen();
#if HAS_PCF8574_BUTTONS
  if (!initPcf8574Buttons()) {
    Serial.println("PCF8574 buttons unavailable");
  }
#else
  Serial.println("PCF8574 buttons disabled for this board");
#endif
  PinLock::bootGate();

  // Probe nRF hardware before the first SD.begin(). Some otherwise usable
  // cards retain MISO after initialisation and used to make every radio look
  // absent until the card was removed.
  nrfSupervisorInit(false);

  initSDCard();

#if BOARD_HAS_ESP32S3
  settingsLoad();
#else
  // Avoid SD mount via settingsLoad on v1 (same crash as step 3).
  settingsApplyBoardTouchDefaults();
  Serial.println("[boot] settings defaults (v1, SD deferred)");
#endif
  applyThemeToPalette(settings().theme);
  setBrightness(settings().brightness);
  nrfApplyActiveRadioSelection();

  // Both devices share I2C on the V2.1 PCB.  Initialise the PMIC only after
  // Wire/PCF setup, then initialise the real four-pixel chain on GPIO1.
  ip5306Init();
  neopixelInit();
  neopixelApplySettings();
  GpsSatelliteScanner::prepareDisplayBuffer();

#if !BOARD_HAS_ESP32S3
  // Classic ESP32: defer NimBLE; also skip boot-time WiFi scan task (heap/WDT).
  Serial.println("[boot] BLE/WiFi-bg deferred (v1)");
#endif

#if BOARD_HAS_ESP32S3
  // displayMenu() performs the only legal background-scan resume after it has
  // parked the boot-time Settings/SD mount. Starting here used to overlap the
  // initial FatFS session.
  startStatusBarTask();
#else
  // Keep boot lightweight on ESP32 — status bar updates from loop() instead.
#endif

  menu_initialized = false;
  currentBatteryVoltage = readBatteryVoltage();
  displayMenu();
  drawStatusBar(currentBatteryVoltage, false);

  last_interaction_time = millis();
  Serial.println("[boot] ready");
  soundPlayStartup();
}

void loop() {
  soundPoll();
  PowerAndScreen::pollGlobal(last_interaction_time, feature_active);
  applyThemeToPalette(settings().theme);
  handleButtons();
  updateStatusBar();
}
