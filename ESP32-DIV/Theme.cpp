#include "shared.h"
#include "SettingsStore.h"


UiPalette UI = {BG_Dark, FG_Dark, ICON_Dark, TEXT_Dark, MK_SIGNAL_GREEN,
                LINE_Dark, L_Dark, MK_SIGNAL_GREEN, GREEN,
                HIGHLIGHT_Dark, SHADOW_Dark, MOTIF_Dark};

uint16_t uiUniversalColor() {
  return UI.warn;
}

void applyThemeToPalette(Theme t) {
  uint16_t universal = accentColor565(settings().accentColor);

  if (t == Theme::Light) {
    // Match ESP32-DIV-Design-01.pdf Light Theme (Page 1 center): high-contrast
    // deep emerald #0F7B60 when MK Green or White preset is active on pale surface.
    if (settings().accentColor == 2 || settings().accentColor == 7) {
      universal = D01_MINT_LIGHT;
    }
    UI.bg     =  BG_Light;
    UI.fg     =  FG_Light;
    UI.icon   =  universal;
    UI.text   =  TEXT_Light;
    UI.line   =  LINE_Light;
    UI.accent =  universal;
    UI.lable  =  L_Light;
    UI.warn   =  D01_AMBER;
    UI.ok     =  D01_MINT_LIGHT;
    UI.highlight = HIGHLIGHT_Light;
    UI.shadow    = SHADOW_Light;
    UI.motif     = MOTIF_Light;
  } else {
    UI.bg     =  BG_Dark;
    UI.fg     =  FG_Dark;
    UI.icon   =  universal;
    UI.text   =  TEXT_Dark;
    UI.line   =  LINE_Dark;
    UI.accent =  universal;
    UI.lable  =  L_Dark;
    UI.warn   =  D01_AMBER;
    UI.ok     =  D01_MINT;
    UI.highlight = HIGHLIGHT_Dark;
    UI.shadow    = SHADOW_Dark;
    UI.motif     = MOTIF_Dark;
  }
}
