#include "PresenterApp.h"
#include <algorithm>

namespace presenter {
PresenterApp::PresenterApp(Transport& hid, Clock& c, SettingsStore& s)
  : hid_(hid),clock_(c),store_(s),keys_(hid) {}
void PresenterApp::begin(Millis now) {
  const auto saved = store_.load();
  profile = saved == 0x0101 ? Profile::Arrow : Profile::Presenter;
  activity_ = now;
  refreshClock(now);
  input_.inhibit(now);
}
bool PresenterApp::eligible() const { return screen == Screen::Main && !locked && link.state == Link::Ready; }
void PresenterApp::refreshClock(Millis now) {
  wall = clock_.read();
  nextRead_ = now+1000;
}
void PresenterApp::pollLink(Millis now) {
  const auto next = hid_.status();
  const bool transition = next.generation != link.generation || next.state != link.state;
  link = next;
  if (transition) {
    input_.inhibit(now);
    if (link.state == Link::Ready) haptics.play(Signal::Ready,now);
  }
  haptics.play(keys_.tick(link,now,timing.lastPress),now);
  if (screen == Screen::Pairing && !link.pairUntil) {
    if (link.state == Link::Ready || link.registered) move(Screen::Main,now);
    else if (link.error != LinkError::None || link.state == Link::Error) move(Screen::Error,now);
    else if (link.state != Link::Securing && link.state != Link::Initializing) move(Screen::Main,now);
  }
}
void PresenterApp::buttons(bool a, bool b, Millis now) {
  if (a || b) activity_ = now;
  const auto action = input_.sample(a,b,now);
  if (action != Action::None && (!eligible() || !keys_.start(profile,action,link,now))) {
    haptics.play(Signal::Error,now);
  }
}
void PresenterApp::tick(Millis now) {
  haptics.play(timing.update(now),now);
  if (!keys_.busy() && now >= nextRead_) refreshClock(now);
}
void PresenterApp::move(Screen next, Millis now) {
  keys_.cancel(link);
  input_.inhibit(now);
  touch_ = Control::None;
  screen = next;
  message = "";
}
void PresenterApp::power(Millis now) {
  off = !off;
  touch_ = Control::None;
  activity_ = now;
}
void PresenterApp::preparePowerOff(Millis now) {
  keys_.cancel(link);
  input_.inhibit(now);
  touch_ = Control::None;
  haptics = Haptics{};
}
unsigned PresenterApp::brightness(Millis now) const { return off ? 0 : now-activity_ >= 30000 ? 35 : 160; }
void PresenterApp::beginTouch(Control c, Millis now) {
  touch_ = off ? Control::None : c;
  if (!off) activity_ = now;
}
void PresenterApp::endTouch(Control c, Millis now) {
  const auto first = touch_;
  touch_ = Control::None;
  if (!off && c != Control::None && first == c) activate(c,now);
}
void PresenterApp::adjust(int direction) {
  if (screen == Screen::Duration) {
    minutes = std::clamp(minutes+direction,1,180);
    return;
  }
  int* fields[] = {&edit.year,&edit.month,&edit.day,&edit.hour,&edit.minute};
  const int min[] = {2000,1,1,0,0}, max[] = {2099,12,31,23,59};
  auto& value = *fields[field];
  value += direction;
  if (value < min[field]) value = max[field];
  if (value > max[field]) value = min[field];
}
void PresenterApp::startTimer(Millis now) {
  refreshClock(now);
  const Seconds target = selectedDay + (tomorrow ? 86400 : 0) + edit.hour*3600 + edit.minute*60;
  const bool started = screen == Screen::Duration ? timing.startDuration(minutes,wall,now)
    : timing.startDeadline(target,wall,now);
  if (started) move(Screen::Main,now);
  else message = wall ? "24時間以内の未来を指定" : "時計を設定してください";
}
void PresenterApp::activate(Control c, Millis now) {
  switch (c) {
    case Control::Settings: move(Screen::Settings,now); break;
    case Control::Back: move(Screen::Main,now); break;
    case Control::Timer: if (!timing.active()) move(Screen::Timer,now); break;
    case Control::Stop:
      timing.stop(); haptics.cancelTiming(); touch_ = Control::None; break;
    case Control::Duration:
      if (!timing.active()) { minutes = Timing::defaultMinutes; move(Screen::Duration,now); }
      break;
    case Control::Deadline:
      refreshClock(now);
      if (wall && !timing.active()) {
        selectedDay = *wall / 86400 * 86400;
        tomorrow = false;
        edit = fromSeconds(*wall);
        field = 3;
        move(Screen::Deadline,now);
      }
      break;
    case Control::Day:
      refreshClock(now);
      if (wall) {
        const Seconds today = *wall / 86400 * 86400;
        tomorrow = selectedDay + (tomorrow ? 86400 : 0) == today;
        selectedDay = today;
      }
      break;
    case Control::Start:
      if (screen == Screen::Duration || screen == Screen::Deadline) startTimer(now);
      break;
    case Control::Pair:
      if (!link.registered) { hid_.pair(true,now); move(Screen::Pairing,now); pollLink(now); }
      break;
    case Control::CancelPair: hid_.pair(false,now); move(Screen::Main,now); break;
    case Control::Forget: if (link.registered) move(Screen::Forget,now); break;
    case Control::ConfirmForget:
      if (screen == Screen::Forget) { hid_.forget(); move(Screen::Main,now); pollLink(now); }
      break;
    case Control::Lock:
      locked = !locked;
      keys_.cancel(link);
      input_.inhibit(now);
      break;
    case Control::Profile: {
      if (keys_.busy()) break;
      auto next = profile == Profile::Arrow ? Profile::Presenter : Profile::Arrow;
      if (store_.save(0x0100 | static_cast<uint8_t>(next))) { profile = next; message = ""; }
      else message = "保存できません";
      break;
    }
    case Control::ClockEdit:
      if (timing.active()) break;
      refreshClock(now);
      edit = wall ? fromSeconds(*wall) : DateTime{};
      edit.second = 0;
      field = 0;
      move(Screen::ClockEdit,now);
      break;
    case Control::Plus: case Control::Minus:
      adjust(c == Control::Plus ? 1 : -1); message = ""; break;
    case Control::NextField:
      field = (field+1)%5;
      if (screen == Screen::Deadline && field < 3) field = 3;
      break;
    case Control::Save:
      if (screen != Screen::ClockEdit || timing.active()) break;
      if (!validDate(edit)) { message = "日付を確認してください"; break; }
      if (!clock_.write(edit)) { message = "時計の保存に失敗"; break; }
      refreshClock(now);
      if (!wall || *wall < toSeconds(edit) || *wall > toSeconds(edit)+1) message = "読戻しに失敗";
      else move(Screen::Main,now);
      break;
    default: break;
  }
}
}
