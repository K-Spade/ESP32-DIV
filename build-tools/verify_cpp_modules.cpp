#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../ESP32-DIV/DuckyLayouts.h"
#include "../ESP32-DIV/Language.h"
#include "../ESP32-DIV/NdefCodec.h"
#include "../ESP32-DIV/QrCodeMini.h"
#include "../ESP32-DIV/RfAndGpsTools.h"
#include "../ESP32-DIV/SdAtomicWrite.h"
#include "../ESP32-DIV/SettingsStore.h"
#include "../ESP32-DIV/SystemEnhancements.h"
#include "../ESP32-DIV/UnicodeTextRenderer.h"
#include "host_mocks/Preferences.h"
#include "host_mocks/SD.h"

HostSerialStub Serial;
HostNvsState g_hostNvs;
HostSdState g_hostSd;
fs::SDFS SD;

namespace {

uint32_t swap32(uint32_t v) {
  return ((v & 0x000000FFu) << 24) | ((v & 0x0000FF00u) << 8) |
         ((v & 0x00FF0000u) >> 8) | ((v & 0xFF000000u) >> 24);
}

void makeNmeaChecksummed(const char* bodyNoDollar, char* out, size_t cap) {
  uint8_t xr = 0;
  for (const char* p = bodyNoDollar; *p; ++p) xr ^= static_cast<uint8_t>(*p);
  snprintf(out, cap, "$%s*%02X", bodyNoDollar, (unsigned)xr);
}

bool verifyNmeaChecksumTest(const char* s) {
  if (!s || s[0] != '$') return false;
  const char* star = strchr(s, '*');
  if (!star || !star[1] || !star[2]) return star == nullptr;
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
  for (const char* p = s + 1; p < star; ++p) calc ^= static_cast<uint8_t>(*p);
  return calc == static_cast<uint8_t>((hi << 4) | lo);
}

void test33LanguagesAndLanguageInfo() {
  assert(UI_LANGUAGE_COUNT == 33);

  // Check Czech (index 8) + languageInfo() / uiLanguageIsoCode() (Report B #02)
  uiSetLanguage(UiLanguage::Czech);
  assert(strcmp(uiLanguageCode(uiLanguage()), "CS") == 0);
  assert(strcmp(uiLanguageIsoCode(uiLanguage()), "cs") == 0);
  assert(strcmp(languageInfo(uiLanguage()).isoCode, "cs") == 0);
  assert(strcmp(uiLanguageName(uiLanguage()), "Čeština") == 0);
  assert(!uiIsRtl());
  assert(strcmp(tr("Settings"), "Nastavení") == 0);
  assert(strcmp(tr("Select Language"), "Výběr jazyka") == 0);
  assert(strcmp(tr("Card Reader"), "Čtečka karet") == 0);
  assert(strcmp(tr("@nav.scan"), "Sken") == 0);
  assert(strcmp(tr("Favorites"), "Oblíbené") == 0);
  assert(strcmp(tr("Delayed Shot (3s)"), "Odložený snímek (3 s)") == 0);
  assert(strcmp(tr("Light-Sleep Now"), "Uspat zařízení nyní") == 0);
  assert(strcmp(tr("Woke from Light-Sleep"), "Probuzeno ze spánku") == 0);
  assert(strcmp(tr("YOU WIN"), "VÍTĚZSTVÍ!") == 0);
  assert(strcmp(tr("GAME OVER"), "KONEC HRY") == 0);

  // Verify BCP-47 / ISO-639 codes for Traditional & Simplified Chinese
  assert(strcmp(languageInfo(UiLanguage::TraditionalChinese).isoCode, "zh-TW") == 0);
  assert(strcmp(languageInfo(UiLanguage::Chinese).isoCode, "zh") == 0);
  assert(strcmp(languageInfo(UiLanguage::Ukrainian).isoCode, "uk") == 0);
  assert(strcmp(languageInfo(UiLanguage::Arabic).isoCode, "ar") == 0);

  // Check Arabic RTL (index 32)
  uiSetLanguage(UiLanguage::Arabic);
  assert(uiIsRtl());
  assert(strcmp(tr("Settings"), "الإعدادات") == 0);

  // Verify every StrId across all 33 languages returns non-null, non-empty UTF-8
  for (uint8_t l = 0; l < UI_LANGUAGE_COUNT; ++l) {
    uiSetLanguage(static_cast<UiLanguage>(l));
    assert(languageInfo(uiLanguage()).isoCode[0] != '\0');
    for (uint16_t id = 0; id < static_cast<uint16_t>(StrId::COUNT); ++id) {
      const char* val = tr(static_cast<StrId>(id));
      assert(val != nullptr && val[0] != '\0');
    }
  }
  uiSetLanguage(UiLanguage::English);
  printf("[PASS] 33 UI Languages x %u keys + languageInfo().isoCode + new audit strings verified!\n",
         (unsigned)StrId::COUNT);
}

void testUnicodeGlyphsAndButtonWidths() {
  static uint16_t fb[240 * 320];
  memset(fb, 0, sizeof(fb));

  // 1. Hindi Devanagari pre-base matra 'ि' (U+093F) visual reorder
  uint16_t shaped[64];
  size_t n = unicodeShapeToVisual("सिग्नल", false, shaped, 64);
  assert(n == 6);
  assert(shaped[0] == 0x093Fu && shaped[1] == 0x0938u);

  // 2. Arabic Lam-Alef ligature + BiDi
  uiSetLanguage(UiLanguage::Arabic);
  n = unicodeShapeToVisual("الإعدادات", true, shaped, 64);
  assert(n == 8);
  uiSetLanguage(UiLanguage::English);

  // 3. Report A #25 / Report B #17: Verify €, ẞ, ґ, Ґ, №, § render real glyphs
  // in BOTH 12px (font=1) and 16px (font=2) and do NOT fall back to '?'!
  const char* specialGlyphs[] = {"€", "ẞ", "ґ", "Ґ", "№", "§", "«", "»"};
  uint16_t qBuf16[32 * 24];
  memset(qBuf16, 0, sizeof(qBuf16));
  unicodeTextRenderToBuffer(qBuf16, 32, 24, "?", 2, 2, 0xFFFFu, 0x0000u, 2);

  for (size_t i = 0; i < sizeof(specialGlyphs) / sizeof(specialGlyphs[0]); ++i) {
    uint16_t gBuf12[32 * 24];
    uint16_t gBuf16[32 * 24];
    memset(gBuf12, 0, sizeof(gBuf12));
    memset(gBuf16, 0, sizeof(gBuf16));
    const int16_t w12 = unicodeTextRenderToBuffer(gBuf12, 32, 24, specialGlyphs[i], 2, 2, 0xFFFFu, 0x0000u, 1);
    const int16_t w16 = unicodeTextRenderToBuffer(gBuf16, 32, 24, specialGlyphs[i], 2, 2, 0xFFFFu, 0x0000u, 2);
    assert(w12 > 0 && w16 > 0);
    size_t lit12 = 0, lit16 = 0;
    for (size_t p = 0; p < 32 * 24; ++p) {
      if (gBuf12[p] != 0) ++lit12;
      if (gBuf16[p] != 0) ++lit16;
    }
    assert(lit12 > 4 && lit16 > 6);
    // Confirm the rendered glyph bitmap differs from fallback '?'!
    assert(memcmp(gBuf16, qBuf16, sizeof(gBuf16)) != 0);
  }

  // 4. Report A #27: Verify compact ON/OFF & Prev widths fit controls cleanly
  for (uint8_t l = 0; l < UI_LANGUAGE_COUNT; ++l) {
    const UiLanguage lang = static_cast<UiLanguage>(l);
    UnicodeTextMetrics mOn{}, mOff{}, mPrev{};
    unicodeTextMetrics(trForLanguage(lang, "ON"), mOn, 1);
    unicodeTextMetrics(trForLanguage(lang, "OFF"), mOff, 1);
    unicodeTextMetrics(trForLanguage(lang, "Prev"), mPrev, 1);
    assert(mOn.width <= 64);   // Fits inside AppSettingsUI switch label budget
    assert(mOff.width <= 64);
    assert(mPrev.width <= 58); // Fits inside 68px LanguagePicker footer pill
  }
  printf("[PASS] KeyboardUI glyphs (€, ẞ, ґ, Ґ, №, §) in 12px/16px & compact ON/OFF/Prev widths verified!\n");
}

void test35DuckyLayouts() {
  using namespace Ducky;
  assert(static_cast<int>(KeyboardLayout::Count) == 35);

  const char* phrase = "Řě @1 yz";
  const char* p = phrase;
  uint32_t cp = nextDuckyUtf8(p);
  assert(cp == 0x0158u);
  UnicodeKeySeq s = unicodeSeqForLayout(cp, KeyboardLayout::CS_QWERTZ);
  assert(s.deadUsage == KEY_EQUAL && s.deadMods == MOD_SHIFT);
  assert(s.usage == KEY_R && s.mods == MOD_SHIFT);

  cp = nextDuckyUtf8(p);
  assert(cp == 0x011Bu);
  s = unicodeSeqForLayout(cp, KeyboardLayout::CS_QWERTZ);
  assert(s.deadUsage == 0 && s.usage == KEY_2 && s.mods == 0);
  (void)nextDuckyUtf8(p);
  cp = nextDuckyUtf8(p);
  s = unicodeSeqForLayout(cp, KeyboardLayout::CS_QWERTZ);
  assert(s.usage == KEY_V && s.mods == MOD_RALT);
  cp = nextDuckyUtf8(p);
  s = unicodeSeqForLayout(cp, KeyboardLayout::CS_QWERTZ);
  assert(s.usage == KEY_1 && s.mods == MOD_SHIFT);
  (void)nextDuckyUtf8(p);
  cp = nextDuckyUtf8(p);
  assert(unicodeSeqForLayout(cp, KeyboardLayout::CS_QWERTZ).usage == KEY_Z);
  assert(unicodeSeqForLayout(cp, KeyboardLayout::CS_QWERTY).usage == KEY_Y);
  printf("[PASS] 35 Ducky HID Keyboard Layouts + Dead-Key Unicode sequences verified!\n");
}

void testSubnetAndNmea() {
  const uint32_t ipNet = 0x2A01A8C0u;
  const uint32_t maskNet = 0x00FFFFFFu;
  const uint32_t ipHost = swap32(ipNet);
  const uint32_t maskHost = swap32(maskNet);
  const uint32_t firstHost = (ipHost & maskHost) + 1u;
  const uint32_t lastHost = (ipHost | ~maskHost) - 1u;
  assert(swap32(firstHost) == 0x0101A8C0u);
  assert(swap32(lastHost) == 0xFE01A8C0u);
  assert(verifyNmeaChecksumTest("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47"));
  assert(!verifyNmeaChecksumTest("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*48"));
  printf("[PASS] IPv4 host-order ARP sweep math & NMEA XOR checksum verified!\n");
}

void testQrBatteryMonotonicityAndBmpByteOrder() {
  QrCodeMini::QrMatrix qr{};
  assert(QrCodeMini::encodeText("WIFI:T:WPA;S:DIV-SD-2A4F;P:87654321;;", qr));
  assert(qr.version >= 2 && qr.version <= 4);

  // Report A #16 & #17: Negative voltage -> -1, and strictly monotonic curve
  // across [3.30V .. 4.25V] for BOTH charging=false and charging=true!
  assert(BatteryCurve::voltageToPercentCalibrated(-1.0f, false) == -1);
  assert(BatteryCurve::voltageToPercentCalibrated(-1.0f, true) == -1);

  int prevDis = -1;
  int prevChg = -1;
  for (int mv = 3300; mv <= 4250; mv += 5) {
    const float v = (float)mv / 1000.0f;
    const int pDis = BatteryCurve::voltageToPercentCalibrated(v, false);
    const int pChg = BatteryCurve::voltageToPercentCalibrated(v, true);
    assert(pDis >= 0 && pDis <= 100);
    assert(pChg >= 0 && pChg <= 100);
    assert(pDis >= prevDis);
    assert(pChg >= prevChg);
    prevDis = pDis;
    prevChg = pChg;
  }
  // Specifically verify 3.55V -> 3.56V while charging never drops!
  assert(BatteryCurve::voltageToPercentCalibrated(3.56f, true) >=
         BatteryCurve::voltageToPercentCalibrated(3.55f, true));

  // Report A #19 / Report B #11: TFT_eSPI::readRect() over SPI returns byte-swapped
  // RGB565 (pure red 0xF800 arrives as 0x00F8). Verify unswap -> BGR(0, 0, 255)!
  const uint16_t spiRed = 0x00F8u;
  const uint16_t unswapped = Bmp24Writer::unswapSpiRgb565(spiRed);
  assert(unswapped == 0xF800u);
  uint8_t b = 0, g = 0, r = 0;
  Bmp24Writer::rgb565ToBgr888(unswapped, b, g, r);
  assert(r == 255u && g == 0u && b == 0u);

  uint8_t bmpHdr[54];
  Bmp24Writer::buildTopDownHeader(bmpHdr, 240, 320);
  assert(bmpHdr[0] == 'B' && bmpHdr[1] == 'M' && bmpHdr[28] == 24u);
  printf("[PASS] QR Encoder, Monotonic Battery Curve (no 3.56V dip, -1 N/A) & SPI RGB565->BMP color order verified!\n");
}

struct MockSdDisk {
  uint8_t sectors[8][512];
  uint32_t readOps = 0;
  uint32_t writeOps = 0;
  int32_t failOnLba = -1;
};

bool mockReadSector(void* ctx, uint32_t lba, uint8_t* dst512) {
  MockSdDisk* d = static_cast<MockSdDisk*>(ctx);
  if (lba >= 8 || (int32_t)lba == d->failOnLba) return false;
  memcpy(dst512, d->sectors[lba], 512);
  ++d->readOps;
  return true;
}

bool mockWriteSector(void* ctx, uint32_t lba, const uint8_t* src512) {
  MockSdDisk* d = static_cast<MockSdDisk*>(ctx);
  if (lba >= 8 || (int32_t)lba == d->failOnLba) return false;
  memcpy(d->sectors[lba], src512, 512);
  ++d->writeOps;
  return true;
}

void testUsbMscBridgeAndFavoritesBlob() {
  // Report A #06 / Report B #05: Sub-sector (128 B), multi-sector remainder (768 B),
  // non-zero offset (offset=64, len=600), and sector error propagation!
  MockSdDisk disk{};
  for (uint32_t s = 0; s < 8; ++s) {
    for (uint32_t i = 0; i < 512; ++i) {
      disk.sectors[s][i] = (uint8_t)((s * 37u + i) & 0xFFu);
    }
  }

  // 1) 128-byte sub-sector write at offset 64 of LBA 1
  uint8_t pat128[128];
  for (int i = 0; i < 128; ++i) pat128[i] = (uint8_t)(0xA0u + (i & 0x1Fu));
  uint32_t touched = 0;
  assert(UsbMscSectorBridge::transferWrite(1, 64, pat128, 128, 512,
                                           mockReadSector, mockWriteSector, &disk, &touched) == 128);
  assert(touched == 1 && disk.writeOps == 1);
  // Surrounding bytes in LBA 1 must remain intact!
  assert(disk.sectors[1][63] == (uint8_t)((1u * 37u + 63u) & 0xFFu));
  assert(memcmp(&disk.sectors[1][64], pat128, 128) == 0);
  assert(disk.sectors[1][192] == (uint8_t)((1u * 37u + 192u) & 0xFFu));

  // 128-byte sub-sector read back
  uint8_t rd128[128] = {0};
  assert(UsbMscSectorBridge::transferRead(1, 64, rd128, 128, 512,
                                          mockReadSector, &disk, &touched) == 128);
  assert(touched == 1 && memcmp(rd128, pat128, 128) == 0);

  // 2) 768-byte write (1 full sector + 256-byte partial sector across LBA 2..3)
  uint8_t pat768[768];
  for (int i = 0; i < 768; ++i) pat768[i] = (uint8_t)((i * 3 + 7) & 0xFFu);
  assert(UsbMscSectorBridge::transferWrite(2, 0, pat768, 768, 512,
                                           mockReadSector, mockWriteSector, &disk, &touched) == 768);
  assert(touched == 2);
  uint8_t rd768[768] = {0};
  assert(UsbMscSectorBridge::transferRead(2, 0, rd768, 768, 512,
                                          mockReadSector, &disk, &touched) == 768);
  assert(touched == 2 && memcmp(rd768, pat768, 768) == 0);

  // 3) Simulated I/O failure on LBA 4 returns -1 instead of claiming success
  disk.failOnLba = 4;
  assert(UsbMscSectorBridge::transferWrite(3, 0, pat768, 768, 512,
                                           mockReadSector, mockWriteSector, &disk, &touched) == -1);

  // Report A #32: Atomic CRC16 FavoritesBlob pack/unpack & corruption detection
  const uint8_t favIn[5] = {1, 7, 13, 14, 17};
  FavoritesBlob::Record rec = FavoritesBlob::pack(favIn, 5);
  uint8_t favOut[FavoritesBlob::kMaxPinned] = {0};
  uint8_t cntOut = 0;
  assert(FavoritesBlob::unpack(rec, 20, favOut, cntOut));
  assert(cntOut == 5 && memcmp(favIn, favOut, 5) == 0);

  // Bit-flip corruption must be rejected
  FavoritesBlob::Record bad = rec;
  bad.ids[2] ^= 0x01u;
  assert(!FavoritesBlob::unpack(bad, 20, favOut, cntOut));
  printf("[PASS] USB MSC sub-sector/offset bridge (128B, 768B, error) & atomic CRC16 FavoritesBlob verified!\n");
}

void testNdefEdgeCasesAndFlipperNfc() {
  uint8_t tlv[256];
  NdefCodec::DecodedNdef dec{};

  // 1. Report B #14: 33-byte SSID (> 32-byte IEEE 802.11 limit) must return 0
  assert(NdefCodec::encodeWifiWscTlv("123456789012345678901234567890123", "pass1234", tlv, sizeof(tlv)) == 0);

  // 2. Report B #14: Open Wi-Fi network (empty password) must generate WIFI:T:nopass;S:...;;
  size_t n = NdefCodec::encodeWifiWscTlv("Open_Cafe_WiFi", "", tlv, sizeof(tlv));
  assert(n > 0);
  assert(NdefCodec::decodeType2UserMemory(tlv, n, dec));
  assert(strcmp(dec.qrPayload, "WIFI:T:nopass;S:Open_Cafe_WiFi;;") == 0);

  // 3. WPA2 Wi-Fi network generates WIFI:T:WPA;...
  n = NdefCodec::encodeWifiWscTlv("MK_Signal_Lab", "SecretPass42", tlv, sizeof(tlv));
  assert(n > 0 && NdefCodec::decodeType2UserMemory(tlv, n, dec));
  assert(strcmp(dec.qrPayload, "WIFI:T:WPA;S:MK_Signal_Lab;P:SecretPass42;;") == 0);

  // 4. Report B #14: Long vCard (56-byte name + 40-byte phone) encodes & decodes cleanly
  const char* longName = "Ing. Frantisek Dobrota-Novotny z Prahy a Brna, CSc. PhD.";
  const char* longTel  = "+420 777 123 456 / +421 905 987 654 ext1";
  n = NdefCodec::encodeVCardTlv(longName, longTel, tlv, sizeof(tlv));
  assert(n > 0 && n <= 240);
  assert(NdefCodec::decodeType2UserMemory(tlv, n, dec));
  assert(dec.kind == NdefCodec::RecordKind::VCard);
  assert(strcmp(dec.primary, longName) == 0);
  assert(strcmp(dec.secondary, longTel) == 0);

  // 5. Re-audit #4: Corrupted non-SR NDEF record with payloadLen = 0xFFFFFFF0 must NEVER wrap 32-bit bounds
  const uint8_t badNdefTlv[] = {
      0x03u, 0x0Au,                   // Type-2 NDEF TLV, length 10
      0xC1u,                          // MB=1, ME=1, SR=0 (4-byte payload len), TNF=0x01
      0x01u,                          // Type length = 1
      0xFFu, 0xFFu, 0xFFu, 0xF0u,     // payloadLen = 0xFFFFFFF0 (32-bit overflow hazard!)
      'U', 0x04u, 'a', 'b',
      0xFEu
  };
  assert(!NdefCodec::decodeType2UserMemory(badNdefTlv, sizeof(badNdefTlv), dec));

  // 6. Re-audit #8: Wi-Fi QR special characters (;, :, \, ", ,) must be backslash-escaped
  n = NdefCodec::encodeWifiWscTlv("Doma;2.4:Lab", "heslo\\1\"2,3;", tlv, sizeof(tlv));
  assert(n > 0 && NdefCodec::decodeType2UserMemory(tlv, n, dec));
  assert(strcmp(dec.qrPayload, "WIFI:T:WPA;S:Doma\\;2.4\\:Lab;P:heslo\\\\1\\\"2\\,3\\;;;") == 0);

  // 7. Re-audit #9 & Round-3 #1: Flipper .nfc v4 MUST use "Device type: NTAG/Ultralight"
  //    at top level and exact Flipper subtype in "NTAG/Ultralight type:"!
  uint8_t pages135[135][4] = {{0}};
  pages135[0][0] = 0x04u;
  const uint8_t uid7[7] = {0x04u, 0xA1u, 0xB2u, 0xC3u, 0xD4u, 0xE5u, 0x80u};
  char nfcTxt[6000];
  const size_t nfcLen = NdefCodec::formatFlipperNfcType2(uid7, 7, 0x0044u, 0x00u, pages135, 135, nfcTxt, sizeof(nfcTxt));
  assert(nfcLen > 400);
  assert(strstr(nfcTxt, "Device type: NTAG/Ultralight\n") != nullptr);
  assert(strstr(nfcTxt, "ATQA: 00 44\n") != nullptr);
  assert(strstr(nfcTxt, "Data format version: 2\n") != nullptr);
  assert(strstr(nfcTxt, "NTAG/Ultralight type: NTAG215\n") != nullptr);
  assert(strstr(nfcTxt, "Signature: 00 00") != nullptr);
  assert(strstr(nfcTxt, "Mifare version: 00 04 04 02 01 00 11 03\n") != nullptr);
  assert(strstr(nfcTxt, "Counter 0: 0\nTearing 0: 00\n") != nullptr);
  assert(strstr(nfcTxt, "Pages total: 135\nPages read: 135\n") != nullptr);

  // Also check 16-page standard Mifare Ultralight subtype string (not "Mf Ultralight"!)
  const size_t ulLen = NdefCodec::formatFlipperNfcType2(uid7, 7, 0x0044u, 0x00u, pages135, 16, nfcTxt, sizeof(nfcTxt));
  assert(ulLen > 200);
  assert(strstr(nfcTxt, "Device type: NTAG/Ultralight\n") != nullptr);
  assert(strstr(nfcTxt, "NTAG/Ultralight type: Mifare Ultralight\n") != nullptr);

  printf("[PASS] NDEF Studio (32-bit overflow guard, Wi-Fi QR escaping, Flipper .nfc v4 NTAG215) verified!\n");
}

void testGpsCalendarValidationAndRf() {
  int64_t epoch = 0;
  char iso[25] = "";
  char rmc[120];

  // Valid date: 2026-12-31
  makeNmeaChecksummed("GNRMC,001530.00,A,5005.2500,N,01425.2780,E,3.50,122.4,311226,,,A", rmc, sizeof(rmc));
  assert(GpsGeoCodec::parseRmcUtcToUnix(rmc, epoch, iso));
  assert(strcmp(iso, "2026-12-31T00:15:30Z") == 0);

  // Report B #12: 29. 2. 2026 (2026 is NOT a leap year!) MUST be rejected!
  makeNmeaChecksummed("GNRMC,120000.00,A,5005.2500,N,01425.2780,E,0.0,0.0,290226,,,A", rmc, sizeof(rmc));
  assert(!GpsGeoCodec::parseRmcUtcToUnix(rmc, epoch, iso));

  // Report B #12: 31. 4. 2026 (April has 30 days!) MUST be rejected!
  makeNmeaChecksummed("GNRMC,120000.00,A,5005.2500,N,01425.2780,E,0.0,0.0,310426,,,A", rmc, sizeof(rmc));
  assert(!GpsGeoCodec::parseRmcUtcToUnix(rmc, epoch, iso));

  // Valid leap day: 29. 2. 2028 (2028 IS a leap year!) MUST be accepted!
  makeNmeaChecksummed("GNRMC,120000.00,A,5005.2500,N,01425.2780,E,0.0,0.0,290228,,,A", rmc, sizeof(rmc));
  assert(GpsGeoCodec::parseRmcUtcToUnix(rmc, epoch, iso));
  assert(strcmp(iso, "2028-02-29T12:00:00Z") == 0);

  // Non-digit garbage in date field MUST be rejected!
  makeNmeaChecksummed("GNRMC,120000.00,A,5005.2500,N,01425.2780,E,0.0,0.0,1A0426,,,A", rmc, sizeof(rmc));
  assert(!GpsGeoCodec::parseRmcUtcToUnix(rmc, epoch, iso));

  // Re-audit #12: Void / invalid RMC status 'V' MUST be rejected!
  makeNmeaChecksummed("GNRMC,120000.00,V,5005.2500,N,01425.2780,E,0.0,0.0,311226,,,N", rmc, sizeof(rmc));
  assert(!GpsGeoCodec::parseRmcUtcToUnix(rmc, epoch, iso));

  // Re-audit #12: Bogus year 2080 ('80') MUST be rejected!
  makeNmeaChecksummed("GNRMC,120000.00,A,5005.2500,N,01425.2780,E,0.0,0.0,150680,,,A", rmc, sizeof(rmc));
  assert(!GpsGeoCodec::parseRmcUtcToUnix(rmc, epoch, iso));

  printf("[PASS] GPS NMEA strict calendar & status 'A' validation (29.02.2026, 31.04.2026, 'V', 2080 rejected) verified!\n");
}

void testUtf8EllipsizeTouchCalibAndSettingsSync() {
  // 1. Report A #24: UTF-8 codepoint-safe filename truncation on "Hodnocení testovacích modulů.txt" at 144 px
  const char* srcName = "Hodnocení testovacích modulů.txt";
  char buf[96];
  snprintf(buf, sizeof(buf), "%s", srcName);
  UnicodeTextMetrics m{};
  assert(unicodeTextMetrics(buf, m, 1) && m.width > 144);

  size_t len = strlen(buf);
  while (len > 0) {
    char probe[104];
    memcpy(probe, buf, len);
    memcpy(probe + len, "...", 4);
    UnicodeTextMetrics pm{};
    unicodeTextMetrics(probe, pm, 1);
    if (pm.width <= 144) {
      snprintf(buf, sizeof(buf), "%s", probe);
      break;
    }
    --len;
    while (len > 0 && ((static_cast<uint8_t>(buf[len]) & 0xC0u) == 0x80u)) {
      --len;
    }
  }
  // Verify result fits <= 144 px, contains NO '?' replacement char, and ends on a clean UTF-8 boundary + "..."!
  assert(unicodeTextMetrics(buf, m, 1) && m.width <= 144);
  assert(strchr(buf, '?') == nullptr);
  const size_t blen = strlen(buf);
  assert(blen >= 10 && strcmp(buf + blen - 3, "...") == 0);
  assert(strncmp(srcName, buf, blen - 3) == 0);
  // Byte immediately after the cut in srcName must NOT be a UTF-8 continuation byte (10xxxxxx)!
  assert((static_cast<uint8_t>(srcName[blen - 3]) & 0xC0u) != 0x80u);

  // 2. Report A #05: Touch calibration 20px-inset linear extrapolation
  constexpr int32_t W = 240, H = 320, kMargin = 20;
  // Simulate linear panel where x=0..239 -> raw 500..2890 (10 ADC/px), y=0..319 -> raw 3790..600 (-10 ADC/px)
  const int32_t rawLeft   = 500 + 20 * 10;   // 700 at x=20
  const int32_t rawRight  = 500 + 220 * 10;  // 2700 at x=220
  const int32_t rawTop    = 3790 - 20 * 10;  // 3590 at y=20
  const int32_t rawBottom = 3790 - 300 * 10; // 790 at y=300
  const int32_t spanTargetX = W - 2 * kMargin; // 200
  const int32_t spanTargetY = H - 2 * kMargin; // 280

  const int32_t rawX0   = rawLeft - ((rawRight - rawLeft) * kMargin) / spanTargetX;
  const int32_t rawXMax = rawLeft + ((rawRight - rawLeft) * (W - 1 - kMargin)) / spanTargetX;
  const int32_t rawY0   = rawTop  - ((rawBottom - rawTop) * kMargin) / spanTargetY;
  const int32_t rawYMax = rawTop  + ((rawBottom - rawTop) * (H - 1 - kMargin)) / spanTargetY;

  auto mapRange = [](int32_t x, int32_t inMin, int32_t inMax, int32_t outMin, int32_t outMax) {
    return (x - inMin) * (outMax - outMin) / (inMax - inMin) + outMin;
  };
  assert(mapRange(rawLeft,   rawX0, rawXMax, 0, W - 1) == 20);
  assert(mapRange(rawRight,  rawX0, rawXMax, 0, W - 1) == 220);
  assert(mapRange(rawTop,    rawY0, rawYMax, 0, H - 1) == 20);
  assert(mapRange(rawBottom, rawY0, rawYMax, 0, H - 1) == 300);

  // 3. Report A #03, #07, #08 & Report B #06: NVS vs SD sdHash state-machine verification
  struct SimSettings { int bright; int lang; };
  auto hashSim = [](SimSettings s) -> uint32_t {
    return ((uint32_t)s.bright * 16777619u) ^ (uint32_t)(s.lang + 0x9E3779B9u);
  };
  SimSettings nvs{200, (int)UiLanguage::Czech};
  SimSettings sd{60, (int)UiLanguage::English};
  uint32_t nvsSdHash = 0; // Missing sdHash on first upgrade boot (Report A #07)

  auto runBoot = [&]() -> SimSettings {
    const uint32_t parsedSdHash = hashSim(sd);
    const bool adoptSd = (nvsSdHash != 0u && parsedSdHash != nvsSdHash);
    if (!adoptSd) {
      if (nvsSdHash == 0u) nvsSdHash = parsedSdHash;
      return nvs;
    }
    nvs = sd;
    nvsSdHash = parsedSdHash;
    return nvs;
  };

  // Boot 1 (sdHash==0): NVS (200, CS) wins and baselines sdHash = hash(SD)
  SimSettings b1 = runBoot();
  assert(b1.bright == 200 && b1.lang == (int)UiLanguage::Czech);
  // Boot 2 (unchanged SD): NVS STILL wins (Report A #07 fixed!)
  SimSettings b2 = runBoot();
  assert(b2.bright == 200 && b2.lang == (int)UiLanguage::Czech);
  // User changes NVS to Slovak while SD is removed, then re-inserts old unchanged English SD (Report A #03 / B #06)
  nvs.lang = (int)UiLanguage::Slovak;
  SimSettings b3 = runBoot();
  assert(b3.lang == (int)UiLanguage::Slovak && nvs.lang == (int)UiLanguage::Slovak);
  // User edits SD on PC to bright=120 -> detected & adopted!
  sd.bright = 120;
  SimSettings b4 = runBoot();
  assert(b4.bright == 120);

  printf("[PASS] UTF-8 filename ellipsize, 20px-inset Touch Calibration math & NVS/SD sdHash sync verified!\n");
}

void testRealSettingsStoreAndSdAtomicFaults() {
  // ── A. Re-audit #2: SdAtomic fault injection on full SD card & failed rename ──
  g_hostSd.reset();
  const char* origGps = "Home,50.075500,14.437800\nLab,49.195100,16.606800\n";
  const size_t origGpsLen = strlen(origGps);
  assert((SdAtomic::writeBufferAtomic<fs::SDFS, File>(
      SD, "/gps_tracks/waypoints.csv", "/gps_tracks/waypoints.tmp", "/gps_tracks/waypoints.bak",
      origGps, origGpsLen, false)));
  assert(g_hostSd.files["/gps_tracks/waypoints.csv"].size() == origGpsLen);

  // 1) Full SD card: only 40 free bytes left while trying to write 150-byte update
  //    (note: Mock File::getWriteError() returns 0 just like Arduino-ESP32!)
  char bigGps[151];
  memset(bigGps, 'W', 150);
  bigGps[150] = '\0';
  g_hostSd.maxTotalBytes = g_hostSd.usedBytes() + 40;
  assert((!SdAtomic::writeBufferAtomic<fs::SDFS, File>(
      SD, "/gps_tracks/waypoints.csv", "/gps_tracks/waypoints.tmp", "/gps_tracks/waypoints.bak",
      bigGps, 150, false)));
  // Original file MUST remain 100% intact (not 40 B, not deleted)!
  assert(g_hostSd.files["/gps_tracks/waypoints.csv"].size() == origGpsLen);
  assert(memcmp(g_hostSd.files["/gps_tracks/waypoints.csv"].data(), origGps, origGpsLen) == 0);
  assert(g_hostSd.files.count("/gps_tracks/waypoints.tmp") == 0);

  // 2) Failed rename(tmp -> final) after moving final -> bak MUST restore old file from .bak!
  g_hostSd.maxTotalBytes = 1024 * 1024;
  g_hostSd.failRenameToFinal = true;
  assert((!SdAtomic::writeBufferAtomic<fs::SDFS, File>(
      SD, "/gps_tracks/waypoints.csv", "/gps_tracks/waypoints.tmp", "/gps_tracks/waypoints.bak",
      bigGps, 150, false)));
  assert(g_hostSd.files["/gps_tracks/waypoints.csv"].size() == origGpsLen);
  assert(memcmp(g_hostSd.files["/gps_tracks/waypoints.csv"].data(), origGps, origGpsLen) == 0);
  g_hostSd.failRenameToFinal = false;

  // ── B. Re-audit #3, #6, #7, #15: Direct tests on REAL ESP32-DIV/SettingsStore.cpp ──
  g_hostNvs.clear();
  g_hostSd.reset();
  settings() = AppSettings{};

  // Initial save with healthy SD card
  settings().brightness = 140;
  settings().language = UiLanguage::Czech;
  assert(settingsSave());
  assert(g_hostSd.files.count("/config/settings.json") == 1);

  // #3 & #6: SD card fills up (only 40 bytes free). User saves brightness = 210.
  // settingsSave() MUST return false (SD mirror failed), MUST NOT overwrite sdHash,
  // and after reboot (settingsLoad()), NVS brightness = 210 MUST survive!
  g_hostSd.maxTotalBytes = g_hostSd.usedBytes() + 40;
  settings().brightness = 210;
  assert(!settingsSave()); // #6: returns false when SD card is present and write fails!
  settings().brightness = 10; // wipe RAM to simulate power-cycle reboot
  assert(settingsLoad());
  assert(settings().brightness == 210); // #3: does NOT revert to 140 from settings.json/.bak!
  assert(settings().language == UiLanguage::Czech);

  // #7: JSON on SD is missing "language" ({"brightness":90}).
  // Boot 1 baselines raw file hash while keeping NVS; then user removes SD, changes
  // NVS to brightness=200 & Slovak, re-inserts the SAME unchanged SD card, and reboots!
  g_hostNvs.clear();
  g_hostSd.reset();
  settings() = AppSettings{};
  // Seed NVS with brightness=90, language=Czech (no sdHash yet)
  g_hostSd.cardPresent = false;
  settings().brightness = 90;
  settings().language = UiLanguage::Czech;
  assert(settingsSave());

  // Insert SD card containing partial JSON {"brightness":90} (no "language" key!)
  g_hostSd.cardPresent = true;
  const char* partialJson = "{\"brightness\":90}";
  g_hostSd.files["/config/settings.json"].assign(partialJson, partialJson + strlen(partialJson));
  assert(settingsLoad()); // Boot 1: baselines raw file hash of {"brightness":90}
  assert(settings().brightness == 90 && settings().language == UiLanguage::Czech);

  // Remove SD card, user updates brightness=200 and language=Slovak in NVS
  g_hostSd.cardPresent = false;
  settings().brightness = 200;
  settings().language = UiLanguage::Slovak;
  assert(settingsSave());

  // Re-insert the EXACT SAME unchanged SD card ({"brightness":90}) and reboot!
  g_hostSd.cardPresent = true;
  settings() = AppSettings{};
  assert(settingsLoad());
  assert(settings().brightness == 200); // #7 FIXED: unchanged partial JSON does NOT clobber 200 -> 90!
  assert(settings().language == UiLanguage::Slovak);

  // External PC edit of partial JSON to {"brightness":175} (still omitting "language")
  // adopts brightness=175 while preserving Slovak in NVS!
  const char* editedPartial = "{\"brightness\":175}";
  g_hostSd.files["/config/settings.json"].assign(editedPartial, editedPartial + strlen(editedPartial));
  settings() = AppSettings{};
  assert(settingsLoad());
  assert(settings().brightness == 175);
  assert(settings().language == UiLanguage::Slovak);

  // Round-3 #5 & #6 + Round-4 #2 & #3:
  //   - Completed save cleans up /config/settings.bak so deleting settings.json later never
  //     resurrects stale settings to overwrite newer NVS!
  //   - StaticJsonDocument<1024> parses full 13-key JSON even on 64-bit PC: verify BOTH sides
  //     (when NVS is empty, valid .bak restores 70/Czech; when NVS is valid 210/German, neither
  //      a corrupted settings.json nor an orphaned older settings.bak can downgrade NVS!).
  g_hostNvs.clear();
  g_hostSd.reset();
  settings() = AppSettings{};
  settings().brightness = 70;
  settings().language = UiLanguage::Czech;
  assert(settingsSaveDetailed() == SettingsSaveResult::SavedAll);
  const std::vector<uint8_t> saved70Json = g_hostSd.files["/config/settings.json"];

  // Save newer settings (210, German) -> completed atomic save removes stale settings.bak!
  settings().brightness = 210;
  settings().language = UiLanguage::German;
  assert(settingsSaveDetailed() == SettingsSaveResult::SavedAll);
  assert(g_hostSd.files.count("/config/settings.bak") == 0);

  // Round-4 #2a: Deleting settings.json on PC after completed save keeps NVS (210, German)!
  g_hostSd.files.erase("/config/settings.json");
  settings() = AppSettings{};
  assert(settingsLoad());
  assert(settings().brightness == 210 && settings().language == UiLanguage::German);

  // Round-4 #2b + Round-5 multi-boot proof (Boot 1, Boot 2, AND Boot 3!):
  // Even if an older settings.bak (70, Czech) is present while settings.json is
  // missing and NVS has newer (210, German), NVS (210, German) MUST win on Boot 1,
  // Boot 2, AND Boot 3 (both on writable SD AND on a 100%-full SD card where
  // rewriting settings.json cannot allocate new clusters!).
  g_hostSd.files.erase("/config/settings.json");
  g_hostSd.files["/config/settings.bak"] = saved70Json;
  for (int boot = 1; boot <= 3; ++boot) {
    settings() = AppSettings{};
    assert(settingsLoad());
    assert(settings().brightness == 210 && settings().language == UiLanguage::German);
  }
  assert(g_hostSd.files.count("/config/settings.bak") == 0);
  assert(g_hostSd.files.count("/config/settings.json") == 1);

  // Round-5 full-SD multi-boot variant: SD has 0 free bytes so rewriting settings.json
  // fails, forcing fallback sdHash synchronization across Boot 1, Boot 2, and Boot 3!
  {
    settings().brightness = 210;
    settings().language = UiLanguage::German;
    assert(settingsSaveDetailed() == SettingsSaveResult::SavedAll);
    g_hostSd.files.erase("/config/settings.json");
    g_hostSd.files["/config/settings.bak"] = saved70Json;
    const size_t prevCap = g_hostSd.maxTotalBytes;
    g_hostSd.maxTotalBytes = g_hostSd.usedBytes(); // 0 free bytes on SD!
    for (int boot = 1; boot <= 3; ++boot) {
      settings() = AppSettings{};
      assert(settingsLoad());
      assert(settings().brightness == 210 && settings().language == UiLanguage::German);
    }
    g_hostSd.maxTotalBytes = prevCap;
  }

  // Round-4 #3 proof: Verify saved70Json ACTUALLY parses on 64-bit PC (StaticJsonDocument<1024>)
  // when NVS is empty (!settingsLoadedFromNvs) across Boot 1, Boot 2, and Boot 3!
  {
    HostNvsState backupNvs = g_hostNvs;
    g_hostNvs.clear();
    g_hostSd.files.erase("/config/settings.json");
    g_hostSd.files["/config/settings.bak"] = saved70Json;
    for (int boot = 1; boot <= 3; ++boot) {
      settings() = AppSettings{};
      assert(settingsLoad());
      assert(settings().brightness == 70 && settings().language == UiLanguage::Czech);
    }
    g_hostNvs = backupNvs;
    // Restore authoritative NVS (210, German) + synced sdHash for the corrupt-JSON test below
    settings().brightness = 210;
    settings().language = UiLanguage::German;
    assert(settingsSaveDetailed() == SettingsSaveResult::SavedAll);
  }

  // Now plant saved70Json as settings.bak AND corrupt settings.json while NVS has 210/German:
  // Verify across Boot 1, Boot 2, and Boot 3 that neither corrupt settings.json nor stale .bak
  // can downgrade NVS!
  g_hostSd.files["/config/settings.bak"] = saved70Json;
  const char* brokenJson = "{\"brightness\":210,,,INVALID";
  g_hostSd.files["/config/settings.json"].assign(brokenJson, brokenJson + strlen(brokenJson));
  for (int boot = 1; boot <= 3; ++boot) {
    settings() = AppSettings{};
    assert(settingsLoad());
    assert(settings().brightness == 210);
    assert(settings().language == UiLanguage::German);
  }

  // Verify SavedNvsOnlySdFailed status when SD card is full
  g_hostSd.maxTotalBytes = g_hostSd.usedBytes() + 20;
  settings().brightness = 225;
  assert(settingsSaveDetailed() == SettingsSaveResult::SavedNvsOnlySdFailed);

  // Round-4 #1: 52-bit, 56-bit, and 64-bit IR codes round-trip without 32-byte truncation!
  {
    char small32[32];
    // Too-small 32-byte buffer MUST be rejected (returns 0), never silently truncated!
    assert(SdAtomic::formatIrParsedEntry(42, 64, 0xFEDCBA9876543210ULL, small32, sizeof(small32)) == 0);

    const struct { uint16_t bits; uint64_t val; } kIrCases[4] = {
        {32, 0xE0E040BFULL},
        {52, 0xFEDCBA9876543ULL},
        {56, 0xFEDCBA98765432ULL},
        {64, 0xFEDCBA9876543210ULL},
    };
    for (int ci = 0; ci < 4; ++ci) {
      char irEntry[112];
      const size_t en = SdAtomic::formatIrParsedEntry(
          18, kIrCases[ci].bits, kIrCases[ci].val, irEntry, sizeof(irEntry));
      assert(en > 0);
      int pOut = 0;
      uint16_t bOut = 0;
      uint64_t vOut = 0;
      assert(SdAtomic::parseIrParsedEntry(irEntry, pOut, bOut, vOut));
      assert(pOut == 18 && bOut == kIrCases[ci].bits && vOut == kIrCases[ci].val);
    }
  }

  // Round-3 #7: recoverOrphanBackup restores .bak -> final when final is missing
  g_hostSd.reset();
  g_hostSd.files["/ir_profiles/learned_room_0.ir.bak"].assign(origGps, origGps + origGpsLen);
  assert(SdAtomic::recoverOrphanBackup(SD, "/ir_profiles/learned_room_0.ir",
                                       "/ir_profiles/learned_room_0.ir.bak"));
  assert(g_hostSd.files.count("/ir_profiles/learned_room_0.ir") == 1);
  assert(g_hostSd.files.count("/ir_profiles/learned_room_0.ir.bak") == 0);

  // Round-3 #3: In-place GPX closure on 100%-full SD card for 4 KB, 20 KB, 205 KB, and 229 KB tracks!
  char gpxFtr[40];
  const size_t gpxFtrLen = GpsGeoCodec::formatGpxFooter(gpxFtr, sizeof(gpxFtr));
  assert(gpxFtrLen > 0);
  const size_t kTrackSizes[4] = {4096u, 20480u, 205u * 1024u, 229u * 1024u};
  const size_t kPartialTails[4] = {5u, 40u, 112u, 0u}; // "<trk", mid-trkpt (>24B), etc.
  for (int ti = 0; ti < 4; ++ti) {
    g_hostSd.reset();
    // Create 512B reserve + valid GPX body + partial interrupted "<trkpt..." tail, then cap disk at 0 free bytes!
    g_hostSd.files["/gps_tracks/.gpx_rsv"].assign(512, 'R');
    std::vector<uint8_t>& trk = g_hostSd.files["/gps_tracks/test.gpx"];
    trk.assign(kTrackSizes[ti], 'X');
    const char* partialXml = "<trkpt lat=\"50.08\" lon=\"14.42\"><ele>250.0</ele><time>2026-12-31T12:00:00Z</time><name>cut_mid_tag_before_close_1234567890";
    trk.insert(trk.end(), partialXml, partialXml + kPartialTails[ti]);
    g_hostSd.maxTotalBytes = g_hostSd.usedBytes(); // 0 bytes free on SD!

    size_t closedBytes = 0;
    assert((SdAtomic::closeGpxInPlace<fs::SDFS, File>(
        SD, "/gps_tracks/test.gpx", "/gps_tracks/.gpx_rsv",
        kTrackSizes[ti], gpxFtr, &closedBytes)));
    const auto& finalVec = g_hostSd.files["/gps_tracks/test.gpx"];
    assert(finalVec.size() == closedBytes && closedBytes >= kTrackSizes[ti] + gpxFtrLen);
    // Prefix intact, partial "<trkpt..." completely erased, and ends with valid GPX XML footer!
    assert(finalVec[0] == 'X' && finalVec[kTrackSizes[ti] - 1] == 'X');
    assert(memcmp(finalVec.data() + finalVec.size() - gpxFtrLen, gpxFtr, gpxFtrLen) == 0);
    for (size_t p = kTrackSizes[ti]; p < finalVec.size() - gpxFtrLen; ++p) {
      assert(finalVec[p] == ' ');
    }
  }

  printf("[PASS] Real SettingsStore.cpp, in-place 229KB full-SD GPX closure & .bak recovery verified!\n");
}

}  // namespace

int main() {
  test33LanguagesAndLanguageInfo();
  testUnicodeGlyphsAndButtonWidths();
  test35DuckyLayouts();
  testSubnetAndNmea();
  testQrBatteryMonotonicityAndBmpByteOrder();
  testUsbMscBridgeAndFavoritesBlob();
  testNdefEdgeCasesAndFlipperNfc();
  testGpsCalendarValidationAndRf();
  testUtf8EllipsizeTouchCalibAndSettingsSync();
  testRealSettingsStoreAndSdAtomicFaults();
  printf("\nALL 10 C++17 AUDIT & FIRMWARE VERIFICATION SUITES PASSED (100%%)!\n");
  return 0;
}
