#include "Link.h"

namespace presenter {
Report keyReport(Profile profile, Action action) {
  Report r{};
  if (action == Action::Next) r[2] = profile == Profile::Presenter ? 0x4e : 0x4f;
  if (action == Action::Previous) r[2] = profile == Profile::Presenter ? 0x4b : 0x50;
  return r;
}
void Route::invalidate() {
  ++view.generation;
  authorized_ = subscribed_ = false;
  setupDeadline = 0;
  view.state = view.registered ? Link::Reconnect : Link::Unpaired;
}
void Route::open(bool registered, Millis now) {
  view.registered = registered;
  invalidate();
  setupDeadline = now+10000;
  view.state = Link::Securing;
}
bool Route::peerAllowed(bool known, Millis now) const {
  return view.registered ? known : view.pairUntil > now;
}
bool Route::startPairing(Millis now) {
  if (view.registered || view.state != Link::Unpaired) return false;
  view.error = LinkError::None;
  view.pairUntil = now+120000;
  view.state = Link::Pairing;
  return true;
}
void Route::closePairing(LinkError cause) {
  view.pairUntil = 0;
  invalidate();
  view.error = cause;
}
void Route::secure(bool authorized, bool encrypted, bool bonded, Millis now) {
  authorized_ = authorized && encrypted && bonded;
  if (!authorized_) { invalidate(); view.error = LinkError::Auth; return; }
  view.registered = true;
  view.pairUntil = 0;
  view.state = Link::Initializing;
  setupDeadline = now+10000;
}
void Route::subscribe(bool value) {
  if (subscribed_ && !value) {
    ++view.generation;
    if (authorized_) view.state = Link::Initializing;
  }
  subscribed_ = value;
}
bool Route::initialize(bool accepted) {
  if (!accepted || !canNotify() || view.state != Link::Initializing) return false;
  view.state = Link::Ready;
  view.error = LinkError::None;
  return true;
}
bool KeySender::start(Profile p, Action a, const LinkView& link, Millis now) {
  if (active_ || a == Action::None || link.state != Link::Ready ||
      !hid_.submit(keyReport(p,a),link.generation)) return false;
  generation_ = link.generation;
  pressed_ = now;
  active_ = true;
  return true;
}
void KeySender::cancel(const LinkView& link) {
  if (active_ && link.state == Link::Ready && link.generation == generation_) hid_.submit({},generation_);
  active_ = false;
}
Signal KeySender::tick(const LinkView& link, Millis now, std::optional<Millis>& lastPress) {
  if (!active_) return Signal::None;
  if (link.state != Link::Ready || link.generation != generation_) {
    active_ = false;
    return Signal::Error;
  }
  if (now-pressed_ < 40) return Signal::None;
  active_ = false;
  if (!hid_.submit({},generation_)) return Signal::Error;
  lastPress = pressed_;
  return Signal::Accepted;
}
}
