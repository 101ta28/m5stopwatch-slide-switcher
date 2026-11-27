#pragma once
#include "Timing.h"

namespace presenter {
enum class Action { None, Next, Previous };
class Input {
 public:
  void inhibit(Millis now);
  Action sample(bool a, bool b, Millis now);
 private:
  struct Button {
    bool raw = false, down = false;
    Millis changed = 0, pressed = 0;
    bool update(bool level, Millis now);
  } a_, b_;
  bool blocked_ = true;
  Millis barrier_ = 0;
};
}
