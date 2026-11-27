#pragma once
#include "Input.h"
#include <array>

namespace presenter {
using Report = std::array<uint8_t,8>;
enum class Profile : uint8_t { Presenter, Arrow };
enum class Link { Boot, Unpaired, Pairing, Reconnect, Securing, Initializing, Ready, Error };
enum class LinkError { None, Auth, Timeout, Subscription, Store, Radio, Send };
struct LinkView {
  Link state = Link::Boot;
  uint32_t generation = 0;
  bool registered = false;
  Millis pairUntil = 0;
  LinkError error = LinkError::None;
};
class Transport {
 public:
  virtual ~Transport() = default;
  virtual LinkView status() = 0;
  virtual bool submit(const Report& report, uint32_t generation) = 0;
  virtual void pair(bool open, Millis now) = 0;
  virtual void forget() = 0;
};
Report keyReport(Profile profile, Action action);

// Shared by the SDK adapter and tests. Generation changes on any route loss,
// including a CCCD disable/enable or protocol switch on the same connection.
class Route {
 public:
  void invalidate();
  void open(bool registered, Millis now);
  void secure(bool authorized, bool encrypted, bool bonded, Millis now);
  void subscribe(bool value);
  bool canNotify() const { return authorized_ && subscribed_; }
  bool initialize(bool accepted);
  LinkView view;
  bool startPairing(Millis now);
  void closePairing(LinkError cause);
  bool expired(Millis now) const { return view.pairUntil && now >= view.pairUntil; }
  bool peerAllowed(bool known, Millis now) const;
  Millis setupDeadline = 0;
 private:
  bool authorized_ = false, subscribed_ = false;
};
class KeySender {
 public:
  explicit KeySender(Transport& hid) : hid_(hid) {}
  bool start(Profile profile, Action action, const LinkView& link, Millis now);
  Signal tick(const LinkView& link, Millis now, std::optional<Millis>& lastPress);
  void cancel(const LinkView& link);
  bool busy() const { return active_; }
 private:
  Transport& hid_;
  bool active_ = false;
  uint32_t generation_ = 0;
  Millis pressed_ = 0;
};
}
