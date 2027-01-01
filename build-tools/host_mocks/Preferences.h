#pragma once

#include <stdint.h>
#include <map>
#include <string>

struct HostNvsState {
  std::map<std::string, std::map<std::string, uint64_t>> kv;
  bool failWrites = false;
  void clear() {
    kv.clear();
    failWrites = false;
  }
};

extern HostNvsState g_hostNvs;

class Preferences {
 public:
  bool begin(const char* ns, bool readOnly = false) {
    if (!ns) return false;
    ns_ = ns;
    ro_ = readOnly;
    open_ = true;
    return true;
  }
  void end() { open_ = false; }

  uint8_t getUChar(const char* k, uint8_t def = 0) const {
    auto itNs = g_hostNvs.kv.find(ns_);
    if (itNs == g_hostNvs.kv.end()) return def;
    auto it = itNs->second.find(k ? k : "");
    return (it == itNs->second.end()) ? def : static_cast<uint8_t>(it->second);
  }
  bool getBool(const char* k, bool def = false) const {
    return getUChar(k, def ? 1u : 0u) != 0u;
  }
  uint16_t getUShort(const char* k, uint16_t def = 0) const {
    auto itNs = g_hostNvs.kv.find(ns_);
    if (itNs == g_hostNvs.kv.end()) return def;
    auto it = itNs->second.find(k ? k : "");
    return (it == itNs->second.end()) ? def : static_cast<uint16_t>(it->second);
  }
  uint32_t getULong(const char* k, uint32_t def = 0) const {
    auto itNs = g_hostNvs.kv.find(ns_);
    if (itNs == g_hostNvs.kv.end()) return def;
    auto it = itNs->second.find(k ? k : "");
    return (it == itNs->second.end()) ? def : static_cast<uint32_t>(it->second);
  }

  size_t putUChar(const char* k, uint8_t v) {
    if (!open_ || ro_ || g_hostNvs.failWrites || !k) return 0;
    g_hostNvs.kv[ns_][k] = v;
    return sizeof(uint8_t);
  }
  size_t putBool(const char* k, bool v) {
    if (!open_ || ro_ || g_hostNvs.failWrites || !k) return 0;
    g_hostNvs.kv[ns_][k] = v ? 1u : 0u;
    return sizeof(bool);
  }
  size_t putUShort(const char* k, uint16_t v) {
    if (!open_ || ro_ || g_hostNvs.failWrites || !k) return 0;
    g_hostNvs.kv[ns_][k] = v;
    return sizeof(uint16_t);
  }
  size_t putULong(const char* k, uint32_t v) {
    if (!open_ || ro_ || g_hostNvs.failWrites || !k) return 0;
    g_hostNvs.kv[ns_][k] = v;
    return sizeof(uint32_t);
  }

 private:
  std::string ns_;
  bool ro_ = false;
  bool open_ = false;
};
