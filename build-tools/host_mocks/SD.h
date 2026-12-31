#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <map>
#include <set>
#include <string>
#include <vector>

#define FILE_READ "r"
#define FILE_WRITE "w"
#define FILE_APPEND "a"

struct HostSdState {
  std::map<std::string, std::vector<uint8_t>> files;
  std::set<std::string> dirs;
  bool cardPresent = true;
  // Total max bytes across all files to simulate a full FAT32 SD card!
  size_t maxTotalBytes = 1024 * 1024;
  bool failRenameToFinal = false;

  void reset() {
    files.clear();
    dirs.clear();
    dirs.insert("/");
    cardPresent = true;
    maxTotalBytes = 1024 * 1024;
    failRenameToFinal = false;
  }

  size_t usedBytes() const {
    size_t sum = 0;
    for (const auto& kv : files) sum += kv.second.size();
    return sum;
  }
};

extern HostSdState g_hostSd;

namespace fs {

class File {
 public:
  File() = default;
  File(const std::string& path, bool writable, bool inPlace = false, size_t initPos = 0)
      : path_(path), open_(true), writable_(writable), inPlace_(inPlace), pos_(initPos) {}

  explicit operator bool() const { return open_; }

  bool seek(size_t newPos) {
    if (!open_) return false;
    auto it = g_hostSd.files.find(path_);
    if (it == g_hostSd.files.end() || newPos > it->second.size()) return false;
    pos_ = newPos;
    return true;
  }

  size_t write(const uint8_t* buf, size_t len) {
    if (!open_ || !writable_ || !g_hostSd.cardPresent || !buf) return 0;
    auto& vec = g_hostSd.files[path_];
    if (inPlace_) {
      // Overwriting existing bytes in-place consumes 0 additional disk bytes;
      // only bytes extending past vec.size() consume remaining free quota!
      const size_t overwriteBytes = (pos_ < vec.size())
                                        ? ((len < (vec.size() - pos_)) ? len : (vec.size() - pos_))
                                        : 0;
      for (size_t i = 0; i < overwriteBytes; ++i) {
        vec[pos_ + i] = buf[i];
      }
      pos_ += overwriteBytes;
      const size_t appendNeed = len - overwriteBytes;
      if (appendNeed == 0) return overwriteBytes;
      const size_t used = g_hostSd.usedBytes();
      const size_t avail = (used < g_hostSd.maxTotalBytes) ? (g_hostSd.maxTotalBytes - used) : 0;
      const size_t toAppend = (appendNeed <= avail) ? appendNeed : avail;
      vec.insert(vec.end(), buf + overwriteBytes, buf + overwriteBytes + toAppend);
      pos_ += toAppend;
      return overwriteBytes + toAppend;
    }
    const size_t used = g_hostSd.usedBytes();
    const size_t avail = (used < g_hostSd.maxTotalBytes) ? (g_hostSd.maxTotalBytes - used) : 0;
    const size_t toWrite = (len <= avail) ? len : avail;
    vec.insert(vec.end(), buf, buf + toWrite);
    pos_ = vec.size();
    // CRITICAL: Reproduce real Arduino-ESP32 FS::File behavior where
    // getWriteError() ALWAYS remains 0 even after a short write on full SD!
    return toWrite;
  }

  size_t write(uint8_t b) { return write(&b, 1); }

  int read() {
    if (!open_) return -1;
    auto it = g_hostSd.files.find(path_);
    if (it == g_hostSd.files.end() || pos_ >= it->second.size()) return -1;
    return it->second[pos_++];
  }

  size_t read(uint8_t* dst, size_t cap) {
    if (!open_ || !dst) return 0;
    auto it = g_hostSd.files.find(path_);
    if (it == g_hostSd.files.end() || pos_ >= it->second.size()) return 0;
    const size_t rem = it->second.size() - pos_;
    const size_t n = (cap < rem) ? cap : rem;
    memcpy(dst, it->second.data() + pos_, n);
    pos_ += n;
    return n;
  }

  int available() const {
    if (!open_) return 0;
    auto it = g_hostSd.files.find(path_);
    if (it == g_hostSd.files.end() || pos_ >= it->second.size()) return 0;
    return static_cast<int>(it->second.size() - pos_);
  }

  size_t size() const {
    if (!open_) return 0;
    auto it = g_hostSd.files.find(path_);
    return (it == g_hostSd.files.end()) ? 0 : it->second.size();
  }

  // Matches Arduino-ESP32 FS::File where getWriteError() never flags SD full!
  int getWriteError() const { return 0; }
  void flush() {}
  void close() { open_ = false; }

 private:
  std::string path_;
  bool open_ = false;
  bool writable_ = false;
  bool inPlace_ = false;
  size_t pos_ = 0;
};

class SDFS {
 public:
  bool exists(const char* p) const {
    if (!g_hostSd.cardPresent || !p) return false;
    std::string s = norm(p);
    return g_hostSd.files.count(s) > 0 || g_hostSd.dirs.count(s) > 0;
  }

  bool mkdir(const char* p) {
    if (!g_hostSd.cardPresent || !p) return false;
    g_hostSd.dirs.insert(norm(p));
    return true;
  }

  File open(const char* p, const char* mode = FILE_READ) {
    if (!g_hostSd.cardPresent || !p || !mode) return File();
    std::string s = norm(p);
    if (strcmp(mode, "r+") == 0 || strcmp(mode, "r+b") == 0) {
      if (g_hostSd.files.count(s) == 0) return File();
      return File(s, true, true, 0);
    }
    if (mode[0] == 'w') {
      g_hostSd.files[s].clear();
      return File(s, true, false, 0);
    }
    if (mode[0] == 'a') {
      auto& v = g_hostSd.files[s];
      return File(s, true, false, v.size());
    }
    if (g_hostSd.files.count(s) == 0) return File();
    return File(s, false, false, 0);
  }

  bool remove(const char* p) {
    if (!g_hostSd.cardPresent || !p) return false;
    return g_hostSd.files.erase(norm(p)) > 0;
  }

  bool rename(const char* from, const char* to) {
    if (!g_hostSd.cardPresent || !from || !to) return false;
    std::string sf = norm(from);
    std::string st = norm(to);
    auto it = g_hostSd.files.find(sf);
    if (it == g_hostSd.files.end()) return false;
    if (g_hostSd.failRenameToFinal &&
        (sf.find(".tmp") != std::string::npos || sf.find(".part") != std::string::npos)) {
      return false;
    }
    if (g_hostSd.files.count(st) > 0) {
      // FAT32 rename fails if destination already exists!
      return false;
    }
    g_hostSd.files[st] = it->second;
    g_hostSd.files.erase(it);
    return true;
  }

 private:
  static std::string norm(const char* p) {
    std::string s(p);
    if (s.empty() || s[0] != '/') s = "/" + s;
    return s;
  }
};

}  // namespace fs

using File = fs::File;
extern fs::SDFS SD;
