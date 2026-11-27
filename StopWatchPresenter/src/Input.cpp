#include "Input.h"
#include <algorithm>

namespace presenter {
void Input::inhibit(Millis now) {
  blocked_ = true;
  barrier_ = now;
}
bool Input::Button::update(bool level, Millis now) {
  if (level != raw) { raw = level; changed = now; }
  if (raw == down || now-changed < 25) return false;
  down = raw;
  if (down) { pressed = changed; return false; }
  return changed-pressed < 800;
}
Action Input::sample(bool a, bool b, Millis now) {
  const bool prev = a_.update(a,now);
  const bool next = b_.update(b,now);
  if ((a && b) || (a_.down && b_.down)) inhibit(now);
  if (blocked_) {
    if (!a && !b && !a_.down && !b_.down &&
        now-std::max({barrier_,a_.changed,b_.changed}) >= 25) blocked_ = false;
    return Action::None;
  }
  if (next) return Action::Next;
  return prev ? Action::Previous : Action::None;
}
}
