#pragma once

#ifdef ARDUINO
#include <Arduino.h>
#else
#include <stdint.h>
#include <stddef.h>
#endif
#include "StrId.h"

enum class UiLanguage : uint8_t {
  English = 0,
  Spanish = 1,
  Russian = 2,
  Portuguese = 3,
  Japanese = 4,
  Thai = 5,
  Korean = 6,
  Chinese = 7,
  Czech = 8,
  Slovak = 9,
  Polish = 10,
  German = 11,
  French = 12,
  Italian = 13,
  Dutch = 14,
  Hungarian = 15,
  Romanian = 16,
  Croatian = 17,
  Ukrainian = 18,
  Bulgarian = 19,
  Greek = 20,
  Turkish = 21,
  Swedish = 22,
  Finnish = 23,
  Danish = 24,
  Norwegian = 25,
  Vietnamese = 26,
  Indonesian = 27,
  Malay = 28,
  Filipino = 29,
  TraditionalChinese = 30,
  Hindi = 31,
  Arabic = 32,
};

struct UiLanguageInfo {
  const char* code;
  const char* isoCode;
  const char* nativeName;
  const char* englishName;
  bool rtl;
};

constexpr uint8_t UI_LANGUAGE_COUNT = 33;
void uiSetLanguage(UiLanguage language);
UiLanguage uiLanguage();
const char* uiLanguageName(UiLanguage language);
const char* uiLanguageEnglishName(UiLanguage language);
const char* uiLanguageCode(UiLanguage language);
const char* uiLanguageIsoCode(UiLanguage language);
UiLanguageInfo languageInfo(UiLanguage language);
bool uiIsRtl(UiLanguage language);
bool uiIsRtl();
const char* tr(StrId id);
const char* tr(const char* english);
const char* trForLanguage(UiLanguage language, const char* english);
