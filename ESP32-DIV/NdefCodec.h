#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * Pure, zero-dependency NFC Forum Type-2 Tag NDEF TLV encoder/decoder and
 * Flipper Zero (.nfc Version 4) file parser/serializer.
 * Compiles identically on ESP32-S3 and desktop C++17 unit tests.
 */
namespace NdefCodec {

enum class RecordKind : uint8_t {
  Empty = 0,
  Uri = 1,
  Text = 2,
  Wifi = 3,
  VCard = 4,
  Unknown = 5
};

struct DecodedNdef {
  RecordKind kind = RecordKind::Empty;
  char title[32] = "";       // e.g. "HTTPS URL", "UTF-8 Text (cs)", "Wi-Fi Easy Connect", "vCard Contact"
  char primary[128] = "";    // Expanded URL, text body, Wi-Fi SSID, or Contact Name
  char secondary[96] = "";   // Wi-Fi Password, Phone/Email, or language tag
  char qrPayload[160] = "";  // Ready-to-encode string for QrCodeMini (URL, WIFI:T:WPA..., BEGIN:VCARD...)
};

/** Decode Type-2 user memory bytes (starting from Page 4 = byte 16 of tag, i.e. userBytes[0] == Page 4 byte 0). */
bool decodeType2UserMemory(const uint8_t* userBytes, size_t userLen, DecodedNdef& out);

/** Encode URI (automatically compresses http://, https://, tel:, mailto:, etc.) into Type-2 TLV bytes (4-byte aligned). */
size_t encodeUriTlv(const char* uri, uint8_t* outBuf, size_t maxOut);

/** Encode UTF-8 Text record with ISO language code (e.g. "cs", "en") into Type-2 TLV bytes (4-byte aligned). */
size_t encodeTextTlv(const char* utf8Text, const char* langIso, uint8_t* outBuf, size_t maxOut);

/** Encode WFA Wi-Fi Simple Config (application/vnd.wfa.wsc) pairing tag into Type-2 TLV bytes (4-byte aligned). */
size_t encodeWifiWscTlv(const char* ssid, const char* password, uint8_t* outBuf, size_t maxOut);

/** Encode compact vCard 3.0 contact (text/vcard) into Type-2 TLV bytes (4-byte aligned). */
size_t encodeVCardTlv(const char* fullName, const char* phone, uint8_t* outBuf, size_t maxOut);

/** Format a Type-2 NTAG/Ultralight dump into a Flipper Zero .nfc (v4) text buffer. Returns length written. */
size_t formatFlipperNfcType2(const uint8_t* uid, uint8_t uidLen,
                             uint16_t atqa, uint8_t sak,
                             const uint8_t (*pages)[4], uint16_t pageCount,
                             char* outText, size_t maxText);

/** Parse a Flipper Zero .nfc text buffer into UID and 4-byte pages. Returns number of pages parsed (>= 16 on valid tag). */
uint16_t parseFlipperNfcType2(const char* text,
                              uint8_t (&uidOut)[7], uint8_t& uidLenOut,
                              uint8_t (*pagesOut)[4], uint16_t maxPages);

} // namespace NdefCodec
