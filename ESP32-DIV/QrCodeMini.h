#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * Self-contained ISO/IEC 18004 QR Code encoder (Versions 1..4, ECC Level L, Byte mode).
 * Zero external library dependencies, < 600 bytes of stack, up to 78 UTF-8 bytes.
 * Usable both on ESP32-S3 TFT and in host C++17 verification tests.
 */
namespace QrCodeMini {

static constexpr uint8_t kMaxSide = 33; // Version 4 = 33x33 modules

struct QrMatrix {
  uint8_t version = 0;  // 1..4 (0 = invalid)
  uint8_t side = 0;     // 21, 25, 29, or 33
  uint8_t bits[(kMaxSide * kMaxSide + 7) / 8] = {0};

  bool get(int r, int c) const {
    if (r < 0 || c < 0 || r >= side || c >= side) return false;
    const int idx = r * side + c;
    return (bits[idx >> 3] & (uint8_t)(1u << (idx & 7))) != 0;
  }

  void set(int r, int c, bool dark) {
    if (r < 0 || c < 0 || r >= side || c >= side) return;
    const int idx = r * side + c;
    if (dark) {
      bits[idx >> 3] |= (uint8_t)(1u << (idx & 7));
    } else {
      bits[idx >> 3] &= (uint8_t)~(1u << (idx & 7));
    }
  }
};

/** Encode UTF-8 string (1..78 bytes) into a scannable QR matrix. */
bool encodeBytes(const uint8_t* data, size_t len, QrMatrix& out);
bool encodeText(const char* utf8Text, QrMatrix& out);

#ifdef ARDUINO
/** Draw a centered QR code with a white quiet zone onto the global LocalizedTFT. */
void drawOnTft(int16_t centerX, int16_t centerY, int16_t maxBoxPx, const QrMatrix& qr);
#endif

} // namespace QrCodeMini
