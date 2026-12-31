#include "QrCodeMini.h"
#include <string.h>

#ifdef ARDUINO
#include "utils.h"
#endif

namespace QrCodeMini {

namespace {

struct VerParams {
  uint8_t version;
  uint8_t side;
  uint8_t totalCw;
  uint8_t dataCw;
  uint8_t eccCw;
  uint8_t alignPos; // 0 if none, else second alignment coord paired with 6
};

// ISO/IEC 18004 ECC Level L parameters (all single-block!)
static constexpr VerParams kVerTable[4] = {
    {1, 21, 26, 19, 7, 0},
    {2, 25, 44, 34, 10, 18},
    {3, 29, 70, 55, 15, 22},
    {4, 33, 100, 80, 20, 26},
};

static uint8_t gfMul(uint8_t a, uint8_t b) {
  uint8_t p = 0;
  for (int i = 0; i < 8; ++i) {
    if (b & 1u) p ^= a;
    const bool hi = (a & 0x80u) != 0;
    a <<= 1;
    if (hi) a ^= 0x1Du; // x^8 + x^4 + x^3 + x^2 + 1 (0x11D)
    b >>= 1;
  }
  return p;
}

static void rsComputeEcc(const uint8_t* data, uint8_t dataLen,
                         uint8_t* eccOut, uint8_t eccLen) {
  // Build generator polynomial g(x) = prod_{i=0..eccLen-1} (x - 2^i)
  // Store monic tail coefficients gen[0..eccLen-1] where g(x) = x^eccLen + gen[0]*x^(eccLen-1) + ...
  uint8_t gen[24] = {0};
  gen[eccLen - 1] = 1;
  uint8_t root = 1;
  for (uint8_t i = 0; i < eccLen; ++i) {
    for (uint8_t j = 0; j < eccLen; ++j) {
      gen[j] = gfMul(gen[j], root);
      if (j + 1 < eccLen) {
        gen[j] ^= gen[j + 1];
      }
    }
    root = gfMul(root, 0x02u);
  }

  memset(eccOut, 0, eccLen);
  for (uint8_t i = 0; i < dataLen; ++i) {
    const uint8_t factor = data[i] ^ eccOut[0];
    memmove(eccOut, eccOut + 1, eccLen - 1);
    eccOut[eccLen - 1] = 0;
    for (uint8_t j = 0; j < eccLen; ++j) {
      eccOut[j] ^= gfMul(gen[j], factor);
    }
  }
}

static uint16_t formatInfoBitsEccL(uint8_t mask) {
  // ECC Level L = 01
  const uint16_t data5 = (uint16_t)((0x01u << 3) | (mask & 0x07u));
  uint16_t rem = (uint16_t)(data5 << 10);
  for (int bit = 14; bit >= 10; --bit) {
    if (rem & (1u << bit)) {
      rem ^= (uint16_t)(0x537u << (bit - 10));
    }
  }
  return (uint16_t)(((data5 << 10) | (rem & 0x3FFu)) ^ 0x5412u);
}

static bool maskCondition(uint8_t mask, int r, int c) {
  switch (mask & 7u) {
    case 0: return ((r + c) % 2) == 0;
    case 1: return (r % 2) == 0;
    case 2: return (c % 3) == 0;
    case 3: return ((r + c) % 3) == 0;
    case 4: return (((r / 2) + (c / 3)) % 2) == 0;
    case 5: return ((r * c) % 2 + (r * c) % 3) == 0;
    case 6: return ((((r * c) % 2) + ((r * c) % 3)) % 2) == 0;
    default: return ((((r + c) % 2) + ((r * c) % 3)) % 2) == 0;
  }
}

struct Builder {
  uint8_t side = 0;
  uint8_t isFunc[(kMaxSide * kMaxSide + 7) / 8] = {0};
  QrMatrix mat;

  void setFunc(int r, int c, bool dark) {
    if (r < 0 || c < 0 || r >= side || c >= side) return;
    const int idx = r * side + c;
    isFunc[idx >> 3] |= (uint8_t)(1u << (idx & 7));
    mat.set(r, c, dark);
  }

  bool funcAt(int r, int c) const {
    const int idx = r * side + c;
    return (isFunc[idx >> 3] & (uint8_t)(1u << (idx & 7))) != 0;
  }

  void drawFinder(int topR, int leftC) {
    for (int dr = -1; dr <= 7; ++dr) {
      for (int dc = -1; dc <= 7; ++dc) {
        const int r = topR + dr;
        const int c = leftC + dc;
        if (r < 0 || c < 0 || r >= side || c >= side) continue;
        const bool border = (dr == 0 || dr == 6 || dc == 0 || dc == 6) &&
                            (dr >= 0 && dr <= 6 && dc >= 0 && dc <= 6);
        const bool center = (dr >= 2 && dr <= 4 && dc >= 2 && dc <= 4);
        setFunc(r, c, border || center);
      }
    }
  }

  void drawAlignment(int centerR, int centerC) {
    for (int dr = -2; dr <= 2; ++dr) {
      for (int dc = -2; dc <= 2; ++dc) {
        const bool dark = (dr == -2 || dr == 2 || dc == -2 || dc == 2 || (dr == 0 && dc == 0));
        setFunc(centerR + dr, centerC + dc, dark);
      }
    }
  }

  void writeFormatBits(uint8_t mask) {
    const uint16_t fmt = formatInfoBitsEccL(mask);
    auto bit = [&](int i) -> bool { return ((fmt >> i) & 1u) != 0; };

    // Copy 1 around top-left
    static constexpr uint8_t kTlR[15] = {0, 1, 2, 3, 4, 5, 7, 8, 8, 8, 8, 8, 8, 8, 8};
    static constexpr uint8_t kTlC[15] = {8, 8, 8, 8, 8, 8, 8, 8, 7, 5, 4, 3, 2, 1, 0};
    for (int i = 0; i < 15; ++i) {
      setFunc(kTlR[i], kTlC[i], bit(i));
    }

    // Copy 2 along top-right and bottom-left
    for (int i = 0; i < 8; ++i) {
      setFunc(8, side - 1 - i, bit(i));
    }
    for (int i = 8; i < 15; ++i) {
      setFunc(side - 15 + i, 8, bit(i));
    }
    // Dark module
    setFunc(side - 8, 8, true);
  }
};

static uint32_t penaltyScore(const QrMatrix& m) {
  uint32_t score = 0;
  const int n = m.side;
  // Adjacent runs horizontally & vertically
  for (int r = 0; r < n; ++r) {
    int runH = 1, runV = 1;
    for (int c = 1; c < n; ++c) {
      if (m.get(r, c) == m.get(r, c - 1)) {
        if (++runH == 5) score += 3;
        else if (runH > 5) score += 1;
      } else {
        runH = 1;
      }
      if (m.get(c, r) == m.get(c - 1, r)) {
        if (++runV == 5) score += 3;
        else if (runV > 5) score += 1;
      } else {
        runV = 1;
      }
    }
  }
  // 2x2 blocks
  for (int r = 0; r < n - 1; ++r) {
    for (int c = 0; c < n - 1; ++c) {
      const bool v = m.get(r, c);
      if (m.get(r, c + 1) == v && m.get(r + 1, c) == v && m.get(r + 1, c + 1) == v) {
        score += 3;
      }
    }
  }
  return score;
}

} // namespace

bool encodeBytes(const uint8_t* data, size_t len, QrMatrix& out) {
  out = QrMatrix{};
  if (!data || len == 0 || len > 78) return false;

  // Pick smallest version 1..4 where 4 (mode) + 8 (count) + 8*len <= 8 * dataCw
  const VerParams* vp = nullptr;
  for (int i = 0; i < 4; ++i) {
    const size_t capBytes = kVerTable[i].dataCw - 2; // 12 header bits + 4 terminator bits = 2 bytes
    if (len <= capBytes) {
      vp = &kVerTable[i];
      break;
    }
  }
  if (!vp) return false;

  // Assemble data codewords: 4-bit Byte mode (0100) + 8-bit length + bytes + 0000 terminator + 0xEC/0x11 pad
  uint8_t codewords[104] = {0};
  uint16_t bitPos = 0;
  auto pushBits = [&](uint16_t val, uint8_t count) {
    for (int i = count - 1; i >= 0; --i) {
      if ((val >> i) & 1u) {
        codewords[bitPos >> 3] |= (uint8_t)(0x80u >> (bitPos & 7u));
      }
      ++bitPos;
    }
  };

  pushBits(0x04u, 4);               // Byte mode
  pushBits((uint16_t)len, 8);       // Character count (8 bits for v1..9)
  for (size_t i = 0; i < len; ++i) {
    pushBits(data[i], 8);
  }
  const uint16_t maxDataBits = (uint16_t)(vp->dataCw * 8u);
  const uint8_t termBits = (maxDataBits - bitPos >= 4) ? 4 : (uint8_t)(maxDataBits - bitPos);
  pushBits(0, termBits);
  while ((bitPos & 7u) != 0) pushBits(0, 1);

  uint8_t padIdx = 0;
  while ((bitPos >> 3) < vp->dataCw) {
    pushBits((padIdx++ & 1u) ? 0x11u : 0xECu, 8);
  }

  // Append Reed-Solomon ECC codewords
  rsComputeEcc(codewords, vp->dataCw, codewords + vp->dataCw, vp->eccCw);

  // Build base functional matrix
  Builder base;
  base.side = vp->side;
  base.mat.version = vp->version;
  base.mat.side = vp->side;

  base.drawFinder(0, 0);
  base.drawFinder(0, vp->side - 7);
  base.drawFinder(vp->side - 7, 0);

  for (int i = 8; i < vp->side - 8; ++i) {
    base.setFunc(6, i, (i % 2) == 0);
    base.setFunc(i, 6, (i % 2) == 0);
  }

  if (vp->alignPos > 0) {
    // Version 2..4 single bottom-right alignment pattern at (alignPos, alignPos)
    base.drawAlignment(vp->alignPos, vp->alignPos);
  }
  // Reserve format info slots before placing data bits
  base.writeFormatBits(0);

  // Place data + ECC bits in standard 2-column zigzag from bottom-right
  const int totalBits = vp->totalCw * 8;
  int bitIdx = 0;
  bool upward = true;
  for (int rightCol = vp->side - 1; rightCol >= 1; rightCol -= 2) {
    if (rightCol == 6) rightCol = 5; // Skip vertical timing column
    for (int step = 0; step < vp->side; ++step) {
      const int r = upward ? (vp->side - 1 - step) : step;
      for (int dx = 0; dx < 2; ++dx) {
        const int c = rightCol - dx;
        if (base.funcAt(r, c)) continue;
        bool dark = false;
        if (bitIdx < totalBits) {
          dark = ((codewords[bitIdx >> 3] >> (7 - (bitIdx & 7))) & 1u) != 0;
          ++bitIdx;
        }
        base.mat.set(r, c, dark);
      }
    }
    upward = !upward;
  }

  // Evaluate 8 masks and select lowest penalty
  uint32_t bestPenalty = 0xFFFFFFFFu;
  uint8_t bestMask = 0;
  for (uint8_t mask = 0; mask < 8; ++mask) {
    Builder cand = base;
    for (int r = 0; r < vp->side; ++r) {
      for (int c = 0; c < vp->side; ++c) {
        if (!cand.funcAt(r, c) && maskCondition(mask, r, c)) {
          cand.mat.set(r, c, !cand.mat.get(r, c));
        }
      }
    }
    cand.writeFormatBits(mask);
    const uint32_t pen = penaltyScore(cand.mat);
    if (pen < bestPenalty) {
      bestPenalty = pen;
      bestMask = mask;
      out = cand.mat;
    }
  }
  (void)bestMask;
  return true;
}

bool encodeText(const char* utf8Text, QrMatrix& out) {
  if (!utf8Text) return false;
  const size_t n = strlen(utf8Text);
  return encodeBytes(reinterpret_cast<const uint8_t*>(utf8Text), n, out);
}

#ifdef ARDUINO
void drawOnTft(int16_t centerX, int16_t centerY, int16_t maxBoxPx, const QrMatrix& qr) {
  if (qr.side == 0 || maxBoxPx < qr.side + 4) return;
  const int16_t quiet = 2; // 2-module quiet zone on each side
  int16_t scale = maxBoxPx / (qr.side + quiet * 2);
  if (scale < 1) scale = 1;
  const int16_t boxPx = (qr.side + quiet * 2) * scale;
  const int16_t x0 = centerX - boxPx / 2;
  const int16_t y0 = centerY - boxPx / 2;

  // NÁVRH 01 QR card: elevated slate outer frame + crisp white quiet-zone card.
  tft.fillRoundRect(x0 - 8, y0 - 8, boxPx + 16, boxPx + 16, 8, UI_FG);
  tft.drawRoundRect(x0 - 8, y0 - 8, boxPx + 16, boxPx + 16, 8, UI_ACCENT);
  tft.fillRoundRect(x0 - 2, y0 - 2, boxPx + 4, boxPx + 4, 5, 0xFFFF);
  const int16_t qx = x0 + quiet * scale;
  const int16_t qy = y0 + quiet * scale;
  for (int r = 0; r < qr.side; ++r) {
    for (int c = 0; c < qr.side; ++c) {
      if (qr.get(r, c)) {
        tft.fillRect(qx + c * scale, qy + r * scale, scale, scale, BG_Dark);
      }
    }
  }
}
#endif

} // namespace QrCodeMini
