#pragma once
#include "Link.h"

namespace presenter {
enum class Screen { Main, Settings, Pairing, Forget, Timer, Duration, Deadline, ClockEdit, Error };
enum class Control {
  None, Settings, Back, Timer, Stop, Duration, Deadline, Start, Pair, CancelPair,
  Forget, ConfirmForget, Profile, Lock, ClockEdit, Minus, Plus, NextField, Day, Save
};
class SettingsStore {
 public:
  virtual ~SettingsStore() = default;
  virtual std::optional<uint16_t> load() = 0;
  virtual bool save(uint16_t value) = 0;
};
class PresenterApp {
 public:
  PresenterApp(Transport& hid, Clock& clock, SettingsStore& store);
  void begin(Millis now);
  void pollLink(Millis now);
  void buttons(bool a, bool b, Millis now);
  void tick(Millis now);
  void power(Millis now);
  void preparePowerOff(Millis now);
  void beginTouch(Control hit, Millis now);
  void endTouch(Control hit, Millis now);
  void activate(Control hit, Millis now);
  unsigned brightness(Millis now) const;
  bool sending() const { return keys_.busy(); }
  bool eligible() const;
  Timing timing;
  Haptics haptics;
  LinkView link;
  Screen screen = Screen::Main;
  Profile profile = Profile::Presenter;
  bool locked = false, off = false;
  int minutes = Timing::defaultMinutes, field = 0;
  DateTime edit;
  Seconds selectedDay = 0;
  bool tomorrow = false;
  std::optional<Seconds> wall;
  const char* message = "";
 private:
  void move(Screen next, Millis now);
  void refreshClock(Millis now);
  void adjust(int direction);
  void startTimer(Millis now);
  Transport& hid_;
  Clock& clock_;
  SettingsStore& store_;
  KeySender keys_;
  Input input_;
  Millis activity_ = 0, nextRead_ = 0;
  Control touch_ = Control::None;
};
}
