#pragma once

#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>

#ifndef PROGMEM
#define PROGMEM
#endif

#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define LOW 0
#define HIGH 1

inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}

template <typename T, typename A, typename B>
inline T constrain(T x, A lo, B hi) {
  if (x < static_cast<T>(lo)) return static_cast<T>(lo);
  if (x > static_cast<T>(hi)) return static_cast<T>(hi);
  return x;
}

struct HostSerialStub {
  void println(const char*) {}
  void printf(const char*, ...) {}
};
extern HostSerialStub Serial;
