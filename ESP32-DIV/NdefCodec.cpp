#include "NdefCodec.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace NdefCodec {

namespace {

static const char* const kUriPrefixes[36] = {
    "",                           "http://www.",       "https://www.",
    "http://",                    "https://",          "tel:",
    "mailto:",                    "ftp://anonymous:anonymous@", "ftp://ftp.",
    "ftps://",                    "sftp://",           "smb://",
    "nfs://",                     "ftp://",            "dav://",
    "news:",                      "telnet://",         "imap:",
    "rtsp://",                    "urn:",              "pop:",
    "sip:",                       "sips:",             "tftp:",
    "btspp://",                   "btl2cap://",        "btgoep://",
    "tcpobex://",                 "irdaobex://",       "file://",
    "urn:epc:id:",                "urn:epc:tag:",      "urn:epc:pat:",
    "urn:epc:raw:",               "urn:epc:",          "urn:nfc:",
};

static size_t wrapInType2Tlv(const uint8_t* ndefMsg, size_t msgLen,
                             uint8_t* outBuf, size_t maxOut) {
  const size_t hdrLen = (msgLen < 0xFFu) ? 2u : 4u;
  const size_t rawTotal = hdrLen + msgLen + 1u; // + 0xFE terminator
  const size_t aligned = (rawTotal + 3u) & ~((size_t)3u);
  if (!outBuf || aligned > maxOut) return 0;

  memset(outBuf, 0, aligned);
  size_t pos = 0;
  outBuf[pos++] = 0x03u; // NDEF Message TLV
  if (msgLen < 0xFFu) {
    outBuf[pos++] = (uint8_t)msgLen;
  } else {
    outBuf[pos++] = 0xFFu;
    outBuf[pos++] = (uint8_t)((msgLen >> 8) & 0xFFu);
    outBuf[pos++] = (uint8_t)(msgLen & 0xFFu);
  }
  memcpy(outBuf + pos, ndefMsg, msgLen);
  pos += msgLen;
  outBuf[pos] = 0xFEu; // Terminator TLV
  return aligned;
}

static void extractLineValue(const char* text, const char* prefix,
                             char* out, size_t outCap) {
  if (!out || outCap == 0) return;
  out[0] = '\0';
  const char* p = strstr(text, prefix);
  if (!p) return;
  p += strlen(prefix);
  size_t i = 0;
  while (p[i] && p[i] != '\r' && p[i] != '\n' && i + 1 < outCap) {
    out[i] = p[i];
    ++i;
  }
  out[i] = '\0';
}

} // namespace

bool decodeType2UserMemory(const uint8_t* userBytes, size_t userLen, DecodedNdef& out) {
  out = DecodedNdef{};
  if (!userBytes || userLen < 5) return false;

  // Locate TLV 0x03 (NDEF Message)
  size_t pos = 0;
  const uint8_t* msg = nullptr;
  size_t msgLen = 0;
  while (pos < userLen) {
    const uint8_t tag = userBytes[pos++];
    if (tag == 0x00u) continue;
    if (tag == 0xFEu) break;
    if (pos >= userLen) break;
    size_t tlvLen = userBytes[pos++];
    if (tlvLen == 0xFFu) {
      if (userLen - pos < 2u) break;
      tlvLen = ((size_t)userBytes[pos] << 8) | userBytes[pos + 1];
      pos += 2;
    }
    if (tlvLen > userLen - pos) {
      tlvLen = userLen - pos;
    }
    if (tag == 0x03u) {
      msg = userBytes + pos;
      msgLen = tlvLen;
      break;
    }
    pos += tlvLen;
  }

  if (!msg || msgLen < 3) return false;

  // Parse first NDEF record header
  size_t rpos = 0;
  const uint8_t hdr = msg[rpos++];
  const bool sr = (hdr & 0x10u) != 0;
  const bool il = (hdr & 0x08u) != 0;
  const uint8_t tnf = (uint8_t)(hdr & 0x07u);

  if (rpos >= msgLen) return false;
  const uint8_t typeLen = msg[rpos++];

  uint32_t payloadLen = 0;
  if (sr) {
    if (rpos >= msgLen) return false;
    payloadLen = msg[rpos++];
  } else {
    if (msgLen - rpos < 4u) return false;
    payloadLen = ((uint32_t)msg[rpos] << 24) | ((uint32_t)msg[rpos + 1] << 16) |
                 ((uint32_t)msg[rpos + 2] << 8) | msg[rpos + 3];
    rpos += 4;
  }

  uint8_t idLen = 0;
  if (il) {
    if (rpos >= msgLen) return false;
    idLen = msg[rpos++];
  }
  if ((size_t)typeLen + (size_t)idLen > msgLen - rpos) return false;

  const uint8_t* typePtr = msg + rpos;
  rpos += (size_t)typeLen + (size_t)idLen;
  // Subtraction bounds check avoids 32-bit unsigned wraparound when payloadLen >= 0xFFFFFFF0!
  if (payloadLen > (uint32_t)(msgLen - rpos)) {
    return false;
  }
  const uint8_t* payload = msg + rpos;

  // 1. TNF Well-Known (0x01)
  if (tnf == 0x01u && typeLen == 1 && typePtr[0] == 'U' && payloadLen >= 1) {
    out.kind = RecordKind::Uri;
    const uint8_t code = payload[0];
    const char* pre = (code < 36) ? kUriPrefixes[code] : "";
    snprintf(out.title, sizeof(out.title), "NDEF URI");
    const size_t bodyLen = payloadLen - 1;
    char body[120];
    const size_t cpy = (bodyLen < sizeof(body) - 1) ? bodyLen : (sizeof(body) - 1);
    memcpy(body, payload + 1, cpy);
    body[cpy] = '\0';
    snprintf(out.primary, sizeof(out.primary), "%s%s", pre, body);
    snprintf(out.qrPayload, sizeof(out.qrPayload), "%s", out.primary);
    return true;
  }

  if (tnf == 0x01u && typeLen == 1 && typePtr[0] == 'T' && payloadLen >= 1) {
    out.kind = RecordKind::Text;
    const uint8_t status = payload[0];
    const uint8_t langLen = (uint8_t)(status & 0x3Fu);
    if ((uint32_t)langLen > payloadLen - 1u) return false;
    const size_t lcpy = (langLen < sizeof(out.secondary) - 1) ? langLen : (sizeof(out.secondary) - 1);
    memcpy(out.secondary, payload + 1, lcpy);
    out.secondary[lcpy] = '\0';
    snprintf(out.title, sizeof(out.title), "NDEF Text (%.8s)", out.secondary[0] ? out.secondary : "utf8");

    const size_t txtLen = payloadLen - 1u - langLen;
    const size_t tcpy = (txtLen < sizeof(out.primary) - 1) ? txtLen : (sizeof(out.primary) - 1);
    memcpy(out.primary, payload + 1u + langLen, tcpy);
    out.primary[tcpy] = '\0';
    snprintf(out.qrPayload, sizeof(out.qrPayload), "%s", out.primary);
    return true;
  }

  // 2. TNF MIME Media (0x02)
  if (tnf == 0x02u) {
    char mime[48];
    const size_t mcpy = (typeLen < sizeof(mime) - 1) ? typeLen : (sizeof(mime) - 1);
    memcpy(mime, typePtr, mcpy);
    mime[mcpy] = '\0';

    if (strcmp(mime, "application/vnd.wfa.wsc") == 0) {
      out.kind = RecordKind::Wifi;
      snprintf(out.title, sizeof(out.title), "Wi-Fi Easy Connect");
      // Scan WSC big-endian TLVs (2-byte attr, 2-byte len) inside optional 0x100E Credential container
      size_t p = 0;
      uint16_t authType = 0;
      while (payloadLen - p >= 4u) {
        const uint16_t attr = (uint16_t)(((uint16_t)payload[p] << 8) | payload[p + 1]);
        const uint16_t alen = (uint16_t)(((uint16_t)payload[p + 2] << 8) | payload[p + 3]);
        p += 4;
        if (attr == 0x100Eu) {
          // Step inside Credential container attributes directly!
          continue;
        }
        if ((uint32_t)alen > payloadLen - p) break;
        if (attr == 0x1045u) { // SSID
          const size_t n = (alen < sizeof(out.primary) - 1) ? alen : (sizeof(out.primary) - 1);
          memcpy(out.primary, payload + p, n);
          out.primary[n] = '\0';
        } else if (attr == 0x1003u && alen == 2u) { // Authentication Type
          authType = (uint16_t)(((uint16_t)payload[p] << 8) | payload[p + 1]);
        } else if (attr == 0x1027u) { // Network Key
          const size_t n = (alen < sizeof(out.secondary) - 1) ? alen : (sizeof(out.secondary) - 1);
          memcpy(out.secondary, payload + p, n);
          out.secondary[n] = '\0';
        }
        p += alen;
      }
      auto escapeWifiQr = [](const char* src, char* dst, size_t dstCap) {
        size_t o = 0;
        for (size_t i = 0; src[i] != '\0' && o + 1 < dstCap; ++i) {
          const char c = src[i];
          if (c == '\\' || c == ';' || c == ',' || c == '"' || c == ':') {
            if (o + 2 >= dstCap) break;
            dst[o++] = '\\';
          }
          dst[o++] = c;
        }
        dst[o] = '\0';
      };
      char escSsid[96];
      char escPass[140];
      escapeWifiQr(out.primary, escSsid, sizeof(escSsid));
      escapeWifiQr(out.secondary, escPass, sizeof(escPass));
      if (out.secondary[0] == '\0' || authType == 0x0001u) {
        snprintf(out.qrPayload, sizeof(out.qrPayload), "WIFI:T:nopass;S:%s;;", escSsid);
      } else {
        snprintf(out.qrPayload, sizeof(out.qrPayload), "WIFI:T:WPA;S:%s;P:%s;;",
                 escSsid, escPass);
      }
      return out.primary[0] != '\0';
    }

    if (strstr(mime, "vcard") != nullptr) {
      out.kind = RecordKind::VCard;
      snprintf(out.title, sizeof(out.title), "vCard Contact");
      char raw[220];
      const size_t rcpy = (payloadLen < sizeof(raw) - 1) ? payloadLen : (sizeof(raw) - 1);
      memcpy(raw, payload, rcpy);
      raw[rcpy] = '\0';
      extractLineValue(raw, "FN:", out.primary, sizeof(out.primary));
      extractLineValue(raw, "TEL:", out.secondary, sizeof(out.secondary));
      const size_t qcpy = (rcpy < sizeof(out.qrPayload) - 1) ? rcpy : (sizeof(out.qrPayload) - 1);
      memcpy(out.qrPayload, raw, qcpy);
      out.qrPayload[qcpy] = '\0';
      return true;
    }
  }

  out.kind = RecordKind::Unknown;
  snprintf(out.title, sizeof(out.title), "NDEF TNF=%u", (unsigned)tnf);
  const size_t pcpy = (payloadLen < sizeof(out.primary) - 1) ? payloadLen : (sizeof(out.primary) - 1);
  memcpy(out.primary, payload, pcpy);
  out.primary[pcpy] = '\0';
  snprintf(out.qrPayload, sizeof(out.qrPayload), "%s", out.primary);
  return true;
}

size_t encodeUriTlv(const char* uri, uint8_t* outBuf, size_t maxOut) {
  if (!uri || !uri[0]) return 0;
  // Find longest matching NFC Forum URI prefix (1..35)
  uint8_t bestCode = 0;
  size_t bestLen = 0;
  for (uint8_t code = 1; code < 36; ++code) {
    const size_t plen = strlen(kUriPrefixes[code]);
    if (plen > bestLen && strncmp(uri, kUriPrefixes[code], plen) == 0) {
      bestCode = code;
      bestLen = plen;
    }
  }
  const char* rest = uri + bestLen;
  const size_t restLen = strlen(rest);
  if (restLen + 1 > 240) return 0;

  uint8_t msg[250];
  size_t m = 0;
  msg[m++] = 0xD1u; // MB=1, ME=1, SR=1, TNF=0x01 (Well-Known)
  msg[m++] = 0x01u; // Type length = 1
  msg[m++] = (uint8_t)(1u + restLen);
  msg[m++] = 'U';
  msg[m++] = bestCode;
  memcpy(msg + m, rest, restLen);
  m += restLen;
  return wrapInType2Tlv(msg, m, outBuf, maxOut);
}

size_t encodeTextTlv(const char* utf8Text, const char* langIso, uint8_t* outBuf, size_t maxOut) {
  if (!utf8Text) return 0;
  if (!langIso || !langIso[0]) langIso = "en";
  const size_t langLen = strlen(langIso);
  const size_t txtLen = strlen(utf8Text);
  if (langLen > 8 || 1u + langLen + txtLen > 240) return 0;

  uint8_t msg[252];
  size_t m = 0;
  msg[m++] = 0xD1u; // MB=1, ME=1, SR=1, TNF=0x01
  msg[m++] = 0x01u;
  msg[m++] = (uint8_t)(1u + langLen + txtLen);
  msg[m++] = 'T';
  msg[m++] = (uint8_t)(langLen & 0x3Fu); // UTF-8 (bit7=0) + lang length
  memcpy(msg + m, langIso, langLen);
  m += langLen;
  memcpy(msg + m, utf8Text, txtLen);
  m += txtLen;
  return wrapInType2Tlv(msg, m, outBuf, maxOut);
}

size_t encodeWifiWscTlv(const char* ssid, const char* password, uint8_t* outBuf, size_t maxOut) {
  if (!ssid || !ssid[0]) return 0;
  if (!password) password = "";
  const size_t sLen = strlen(ssid);
  const size_t pLen = strlen(password);
  if (sLen > 32 || pLen > 64) return 0;

  static const char kMime[] = "application/vnd.wfa.wsc";
  const size_t mimeLen = sizeof(kMime) - 1;

  // Build inner Credential attributes
  uint8_t cred[140];
  size_t c = 0;
  auto pushAttr = [&](uint16_t id, const void* data, uint16_t len) {
    cred[c++] = (uint8_t)(id >> 8);
    cred[c++] = (uint8_t)(id & 0xFFu);
    cred[c++] = (uint8_t)(len >> 8);
    cred[c++] = (uint8_t)(len & 0xFFu);
    memcpy(cred + c, data, len);
    c += len;
  };
  const uint8_t netIdx = 0x01u;
  const uint8_t authWpa2[2] = {0x00u, (uint8_t)(pLen > 0 ? 0x20u : 0x01u)}; // WPA2-PSK or Open
  const uint8_t encAes[2] = {0x00u, (uint8_t)(pLen > 0 ? 0x08u : 0x01u)};   // AES or None
  const uint8_t macBroadcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

  pushAttr(0x1026u, &netIdx, 1);
  pushAttr(0x1045u, ssid, (uint16_t)sLen);
  pushAttr(0x1003u, authWpa2, 2);
  pushAttr(0x100Fu, encAes, 2);
  pushAttr(0x1027u, password, (uint16_t)pLen);
  pushAttr(0x1020u, macBroadcast, 6);

  uint8_t msg[220];
  size_t m = 0;
  msg[m++] = 0xD2u; // MB=1, ME=1, SR=1, TNF=0x02 (MIME)
  msg[m++] = (uint8_t)mimeLen;
  msg[m++] = (uint8_t)(4u + c); // 0x100E Credential container header + cred
  memcpy(msg + m, kMime, mimeLen);
  m += mimeLen;
  msg[m++] = 0x10u; msg[m++] = 0x0Eu;
  msg[m++] = (uint8_t)(c >> 8); msg[m++] = (uint8_t)(c & 0xFFu);
  memcpy(msg + m, cred, c);
  m += c;
  return wrapInType2Tlv(msg, m, outBuf, maxOut);
}

size_t encodeVCardTlv(const char* fullName, const char* phone, uint8_t* outBuf, size_t maxOut) {
  if (!fullName || !fullName[0]) return 0;
  if (!phone) phone = "";
  char vcard[224];
  const int vlen = snprintf(vcard, sizeof(vcard),
                            "BEGIN:VCARD\nVERSION:3.0\nFN:%s\nTEL:%s\nEND:VCARD",
                            fullName, phone);
  if (vlen <= 0 || vlen >= (int)sizeof(vcard)) return 0;

  static const char kMime[] = "text/vcard";
  const size_t mimeLen = sizeof(kMime) - 1;
  uint8_t msg[256];
  size_t m = 0;
  msg[m++] = 0xD2u; // MB=1, ME=1, SR=1, TNF=0x02
  msg[m++] = (uint8_t)mimeLen;
  msg[m++] = (uint8_t)vlen;
  memcpy(msg + m, kMime, mimeLen);
  m += mimeLen;
  memcpy(msg + m, vcard, (size_t)vlen);
  m += (size_t)vlen;
  return wrapInType2Tlv(msg, m, outBuf, maxOut);
}

size_t formatFlipperNfcType2(const uint8_t* uid, uint8_t uidLen,
                             uint16_t atqa, uint8_t sak,
                             const uint8_t (*pages)[4], uint16_t pageCount,
                             char* outText, size_t maxText) {
  if (!uid || !pages || !outText || pageCount == 0 || maxText < 256) return 0;
  size_t pos = 0;
  bool overflow = false;
  auto appendFmt = [&](const char* line) {
    const size_t n = strlen(line);
    if (pos + n + 1 <= maxText) {
      memcpy(outText + pos, line, n);
      pos += n;
      outText[pos] = '\0';
    } else {
      overflow = true;
    }
  };

  // Match Flipper Zero nfc_device.c + mf_ultralight.c v4 schema:
  //   Top-level protocol header MUST be "Device type: NTAG/Ultralight"
  //   Protocol subtype field "NTAG/Ultralight type:" uses exact Flipper names.
  const char* subType = "NTAG213";
  uint8_t verStorage = 0x0Fu;
  bool hasVersionBlock = true;
  if (pageCount >= 220) {
    subType = "NTAG216";
    verStorage = 0x13u;
  } else if (pageCount >= 130) {
    subType = "NTAG215";
    verStorage = 0x11u;
  } else if (pageCount < 36) {
    subType = "Mifare Ultralight";
    verStorage = 0x00u;
    hasVersionBlock = false;
  }

  char hdr[600];
  snprintf(hdr, sizeof(hdr),
           "Filetype: Flipper NFC device\n"
           "Version: 4\n"
           "Device type: NTAG/Ultralight\n"
           "UID:");
  appendFmt(hdr);

  char tmp[128];
  for (uint8_t i = 0; i < uidLen; ++i) {
    snprintf(tmp, sizeof(tmp), " %02X", uid[i]);
    appendFmt(tmp);
  }
  const char* verLine = hasVersionBlock
                            ? "00 04 04 02 01 00 %02X 03"
                            : "00 00 00 00 00 00 %02X 00";
  char verFormatted[48];
  snprintf(verFormatted, sizeof(verFormatted), verLine, (unsigned)verStorage);

  snprintf(hdr, sizeof(hdr),
           "\nATQA: %02X %02X\n"
           "SAK: %02X\n"
           "Data format version: 2\n"
           "NTAG/Ultralight type: %s\n"
           "Signature: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00\n"
           "Mifare version: %s\n"
           "Counter 0: 0\n"
           "Tearing 0: 00\n"
           "Counter 1: 0\n"
           "Tearing 1: 00\n"
           "Counter 2: 0\n"
           "Tearing 2: 00\n"
           "Pages total: %u\n"
           "Pages read: %u\n",
           (unsigned)((atqa >> 8) & 0xFFu), (unsigned)(atqa & 0xFFu),
           (unsigned)sak, subType, verFormatted,
           (unsigned)pageCount, (unsigned)pageCount);
  appendFmt(hdr);

  for (uint16_t p = 0; p < pageCount; ++p) {
    snprintf(tmp, sizeof(tmp), "Page %u: %02X %02X %02X %02X\n",
             (unsigned)p, pages[p][0], pages[p][1], pages[p][2], pages[p][3]);
    appendFmt(tmp);
  }
  appendFmt("Failed authentication attempts: 0\n");
  if (overflow) {
    outText[0] = '\0';
    return 0;
  }
  return pos;
}

uint16_t parseFlipperNfcType2(const char* text,
                              uint8_t (&uidOut)[7], uint8_t& uidLenOut,
                              uint8_t (*pagesOut)[4], uint16_t maxPages) {
  uidLenOut = 0;
  memset(uidOut, 0, sizeof(uidOut));
  if (!text || !pagesOut || maxPages == 0) return 0;

  uint16_t maxPageSeen = 0;
  bool anyPage = false;
  const char* line = text;
  while (*line) {
    while (*line == ' ' || *line == '\t' || *line == '\r' || *line == '\n') ++line;
    if (!*line) break;
    const char* eol = line;
    while (*eol && *eol != '\r' && *eol != '\n') ++eol;

    if (strncmp(line, "UID:", 4) == 0) {
      const char* p = line + 4;
      while (p < eol && uidLenOut < 7) {
        while (p < eol && *p == ' ') ++p;
        if (p + 2 <= eol) {
          char hx[3] = {p[0], p[1], '\0'};
          uidOut[uidLenOut++] = (uint8_t)strtoul(hx, nullptr, 16);
          p += 2;
        } else {
          break;
        }
      }
    } else if (strncmp(line, "Page ", 5) == 0) {
      char* afterNum = nullptr;
      const unsigned long pg = strtoul(line + 5, &afterNum, 10);
      if (afterNum && *afterNum == ':' && pg < maxPages) {
        const char* p = afterNum + 1;
        uint8_t bcount = 0;
        for (int b = 0; b < 4 && p < eol; ++b) {
          while (p < eol && *p == ' ') ++p;
          if (p + 2 <= eol) {
            char hx[3] = {p[0], p[1], '\0'};
            if (hx[0] == '?') hx[0] = hx[1] = '0';
            pagesOut[pg][b] = (uint8_t)strtoul(hx, nullptr, 16);
            ++bcount;
            p += 2;
          }
        }
        if (bcount == 4) {
          anyPage = true;
          if (pg + 1 > maxPageSeen) maxPageSeen = (uint16_t)(pg + 1);
        }
      }
    }
    line = eol;
  }
  return anyPage ? maxPageSeen : 0;
}

} // namespace NdefCodec
