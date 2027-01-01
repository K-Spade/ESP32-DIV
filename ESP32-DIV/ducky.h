#pragma once

#include <Arduino.h>

namespace Ducky {
  void setup();
  void loop();
  void enter();
  bool active();
  void exit();
}

namespace MacroPad {
  void setup();
  void loop();
  void exit();
}
