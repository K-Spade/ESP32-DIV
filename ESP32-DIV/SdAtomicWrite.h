#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace SdAtomic {

// Writes exact byte buffer and accumulates total expected byte count.
template <typename FileT>
inline bool writeExact(FileT& f, const void* data, size_t len, size_t& expectedTotal) {
  if (len == 0) return true;
  if (!data) return false;
  const size_t wr = f.write(static_cast<const uint8_t*>(data), len);
  if (wr != len) return false;
  expectedTotal += len;
  return true;
}

template <typename FileT>
inline bool writeCStr(FileT& f, const char* s, size_t& expectedTotal) {
  if (!s) return false;
  return writeExact(f, s, strlen(s), expectedTotal);
}

// Verifies on-disk size of tmpPath after close, then atomically swaps
// tmpPath -> finalPath via bakPath rollback so neither a full SD card
// (where Arduino-ESP32 File::getWriteError() stays 0!) nor a failed rename
// can corrupt or delete the previous file.
template <typename FsT, typename FileT>
inline bool verifyAndCommit(FsT& fs,
                            const char* tmpPath,
                            const char* finalPath,
                            const char* bakPath,
                            size_t expectedBytes,
                            bool keepBackup = false) {
  if (!tmpPath || !finalPath || !bakPath) return false;

  {
    FileT vf = fs.open(tmpPath, "r");
    if (!vf) {
      fs.remove(tmpPath);
      return false;
    }
    const size_t onDisk = static_cast<size_t>(vf.size());
    vf.close();
    if (onDisk != expectedBytes) {
      fs.remove(tmpPath);
      return false;
    }
  }

  const bool hadOld = fs.exists(finalPath);
  if (hadOld) {
    if (fs.exists(bakPath) && !fs.remove(bakPath)) {
      fs.remove(tmpPath);
      return false;
    }
    if (!fs.rename(finalPath, bakPath)) {
      fs.remove(tmpPath);
      return false;
    }
  }

  if (!fs.rename(tmpPath, finalPath)) {
    if (hadOld) {
      fs.rename(bakPath, finalPath);
    }
    fs.remove(tmpPath);
    return false;
  }

  if (hadOld && !keepBackup) {
    fs.remove(bakPath);
  }
  return true;
}

// One-shot atomic buffer write to finalPath via tmpPath + bakPath.
template <typename FsT, typename FileT>
inline bool writeBufferAtomic(FsT& fs,
                              const char* finalPath,
                              const char* tmpPath,
                              const char* bakPath,
                              const void* data,
                              size_t len,
                              bool keepBackup = false) {
  if (!finalPath || !tmpPath || !bakPath || (!data && len > 0)) return false;
  if (fs.exists(tmpPath)) {
    fs.remove(tmpPath);
  }
  FileT f = fs.open(tmpPath, "w");
  if (!f) return false;
  size_t expected = 0;
  const bool wrOk = writeExact(f, data, len, expected);
  f.flush();
  f.close();
  if (!wrOk || expected != len) {
    fs.remove(tmpPath);
    return false;
  }
  return verifyAndCommit<FsT, FileT>(fs, tmpPath, finalPath, bakPath, expected, keepBackup);
}

// If power failed between rename(final -> bak) and rename(tmp -> final),
// automatically restore bak -> final on next load so data is never orphaned.
template <typename FsT>
inline bool recoverOrphanBackup(FsT& fs, const char* finalPath, const char* bakPath) {
  if (!finalPath || !bakPath) return false;
  if (!fs.exists(finalPath) && fs.exists(bakPath)) {
    return fs.rename(bakPath, finalPath);
  }
  return false;
}

// Closes an open/interrupted GPX track IN-PLACE via "r+" seek without copying
// the entire track (so 20 KB / 205 KB / 50 MB tracks close cleanly even when
// only 1 freed reserve cluster remains on a 100%-full FAT32 SD card!).
// Any partial trailing "<trk..." bytes beyond validBodyBytes are overwritten
// in-place with XML whitespace (' ') followed by footerCStr.
template <typename FsT, typename FileT>
inline bool closeGpxInPlace(FsT& fs,
                            const char* gpxPath,
                            const char* reservePath,
                            size_t validBodyBytes,
                            const char* footerCStr,
                            size_t* outFinalBytes = nullptr) {
  if (!gpxPath || !footerCStr) return false;
  if (reservePath && fs.exists(reservePath)) {
    fs.remove(reservePath);
  }
  const size_t ftrLen = strlen(footerCStr);
  if (ftrLen == 0) return false;

  size_t currentSize = 0;
  {
    FileT rf = fs.open(gpxPath, "r");
    if (!rf) return false;
    currentSize = static_cast<size_t>(rf.size());
    rf.close();
  }
  if (currentSize < validBodyBytes) return false;

  const size_t tailGarbage = currentSize - validBodyBytes;
  const size_t padSpaces = (tailGarbage > ftrLen) ? (tailGarbage - ftrLen) : 0;
  const size_t targetFinalSize = validBodyBytes + padSpaces + ftrLen;

  {
    FileT wf = fs.open(gpxPath, "r+");
    if (!wf) return false;
    if (!wf.seek(validBodyBytes)) {
      wf.close();
      return false;
    }
    uint8_t spaces[64];
    memset(spaces, ' ', sizeof(spaces));
    size_t remPad = padSpaces;
    size_t written = 0;
    while (remPad > 0) {
      const size_t chunk = (remPad < sizeof(spaces)) ? remPad : sizeof(spaces);
      if (!writeExact(wf, spaces, chunk, written)) {
        wf.close();
        return false;
      }
      remPad -= chunk;
    }
    if (!writeExact(wf, footerCStr, ftrLen, written)) {
      wf.close();
      return false;
    }
    wf.flush();
    wf.close();
  }

  // Verify on-disk size AND exact trailing XML footer bytes
  FileT vf = fs.open(gpxPath, "r");
  if (!vf) return false;
  const size_t finalDiskSize = static_cast<size_t>(vf.size());
  if (finalDiskSize != targetFinalSize || !vf.seek(targetFinalSize - ftrLen)) {
    vf.close();
    return false;
  }
  char tailBuf[64];
  if (ftrLen > sizeof(tailBuf)) {
    vf.close();
    return false;
  }
  const size_t rd = vf.read(reinterpret_cast<uint8_t*>(tailBuf), ftrLen);
  vf.close();
  if (rd != ftrLen || memcmp(tailBuf, footerCStr, ftrLen) != 0) {
    return false;
  }
  if (outFinalBytes) *outFinalBytes = finalDiskSize;
  return true;
}

// Formats a parsed IR slot ("type: parsed\nprotocol_id: ...\nbits: ...\nvalue: 0x...\n")
// with strict truncation detection so 52/56/64-bit AC codes (e.g. 0xFEDCBA9876543210)
// are never truncated into a 32-byte buffer. Returns 0 if cap is insufficient.
inline size_t formatIrParsedEntry(int protoId,
                                  uint16_t bits,
                                  uint64_t value,
                                  char* out,
                                  size_t cap) {
  if (!out || cap < 64) return 0;
  const unsigned long long hi = static_cast<unsigned long long>(value);
  const int n = snprintf(out, cap,
                         "type: parsed\nprotocol_id: %d\nbits: %u\nvalue: 0x%llX\n",
                         protoId, static_cast<unsigned>(bits), hi);
  if (n <= 0 || static_cast<size_t>(n) >= cap) {
    out[0] = '\0';
    return 0;
  }
  return static_cast<size_t>(n);
}

inline bool parseIrParsedEntry(const char* text,
                               int& protoOut,
                               uint16_t& bitsOut,
                               uint64_t& valueOut) {
  if (!text) return false;
  const char* pProto = strstr(text, "protocol_id:");
  const char* pBits  = strstr(text, "bits:");
  const char* pVal   = strstr(text, "value:");
  if (!pProto || !pBits || !pVal) return false;
  protoOut = static_cast<int>(strtol(pProto + 12, nullptr, 10));
  bitsOut  = static_cast<uint16_t>(strtoul(pBits + 5, nullptr, 10));
  const char* vStart = pVal + 6;
  while (*vStart == ' ' || *vStart == '\t') ++vStart;
  char* endp = nullptr;
  valueOut = static_cast<uint64_t>(strtoull(vStart, &endp, 0));
  return endp != vStart && bitsOut > 0;
}

}  // namespace SdAtomic
