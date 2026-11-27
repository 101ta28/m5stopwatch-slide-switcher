#include "Timing.h"
#include <algorithm>
#include <cstdio>

namespace presenter {
namespace {
int monthDays(int year, int month) {
  static constexpr int lengths[] = {31,28,31,30,31,30,31,31,30,31,30,31};
  return lengths[month-1] + (month == 2 && year % 4 == 0 && (year % 100 || year % 400 == 0));
}
struct Pattern { unsigned pulse, count; };
Pattern pattern(Signal s) {
  switch (s) {
    case Signal::Accepted: return {80,1};
    case Signal::Ready: return {120,2};
    case Signal::Warning: return {160,3};
    case Signal::Error: return {250,1};
    case Signal::End: return {650,1};
    default: return {0,0};
  }
}
}
bool validDate(const DateTime& d) {
  return d.year >= 2000 && d.year <= 2099 && d.month >= 1 && d.month <= 12 &&
    d.day >= 1 && d.day <= monthDays(d.year,d.month) && d.hour >= 0 && d.hour < 24 &&
    d.minute >= 0 && d.minute < 60 && d.second >= 0 && d.second < 60;
}
Seconds toSeconds(const DateTime& d) {
  Seconds days = 0;
  for (int y = 2000; y < d.year; ++y) days += 337 + monthDays(y,2);
  for (int m = 1; m < d.month; ++m) days += monthDays(d.year,m);
  return (days + d.day-1)*86400 + d.hour*3600 + d.minute*60 + d.second;
}
DateTime fromSeconds(Seconds s) {
  DateTime d;
  d.hour = s / 3600 % 24;
  d.minute = s / 60 % 60;
  d.second = s % 60;
  Seconds days = s / 86400;
  while (days >= 337 + monthDays(d.year,2)) days -= 337 + monthDays(d.year++,2);
  while (days >= monthDays(d.year,d.month)) days -= monthDays(d.year,d.month++);
  d.day = static_cast<int>(days) + 1;
  return d;
}
std::string clockText(const DateTime& d) {
  char text[24];
  std::snprintf(text,sizeof(text),"%02d:%02d",d.hour,d.minute);
  return text;
}
std::string elapsedText(uint64_t s) {
  char text[40];
  if (s >= 3600)
    std::snprintf(text,sizeof(text),"%llu:%02u:%02u",static_cast<unsigned long long>(s/3600),
                  unsigned(s/60%60),unsigned(s%60));
  else std::snprintf(text,sizeof(text),"%02u:%02u",unsigned(s/60),unsigned(s%60));
  return text;
}
bool Timing::start(int seconds, std::optional<Seconds> planned, Millis now) {
  if (active()) return false;
  total_ = seconds;
  origin_ = now;
  planned_ = planned;
  warned_ = seconds <= 120;
  ended_ = false;
  return true;
}
bool Timing::startDuration(int minutes, std::optional<Seconds> wall, Millis now) {
  if (minutes < 1 || minutes > 180) return false;
  return start(minutes*60,wall ? std::optional<Seconds>(*wall+minutes*60) : std::nullopt,now);
}
bool Timing::startDeadline(Seconds target, std::optional<Seconds> wall, Millis now) {
  if (!wall || target <= *wall || target-*wall > 86400 || target >= toSeconds({2100,1,1})) return false;
  return start(static_cast<int>(target-*wall),target,now);
}
int64_t Timing::remainingMs(Millis now) const {
  return int64_t(total_)*1000 - static_cast<int64_t>(now-origin_);
}
double Timing::fraction(Millis now) const {
  return active() ? std::max<int64_t>(0,remainingMs(now))/(total_*1000.0) : 0;
}
Signal Timing::update(Millis now) {
  if (!active() || ended_) return Signal::None;
  const auto left = remainingMs(now);
  if (left <= 0) { ended_ = true; return Signal::End; }
  if (left <= 120000 && !warned_) { warned_ = true; return Signal::Warning; }
  return Signal::None;
}
bool Haptics::motor(Millis now) {
  const auto p = pattern(playing_);
  if (!p.count) return false;
  const auto age = now-start_;
  if (age >= p.pulse*p.count + 100*(p.count-1)) { playing_ = Signal::None; return false; }
  return age % (p.pulse+100) < p.pulse;
}
void Haptics::play(Signal s, Millis now) {
  motor(now);
  if (s == Signal::None || s < playing_) return;
  if (s == Signal::Error) {
    if (lastError_ && now-*lastError_ < 500) return;
    lastError_ = now;
  }
  playing_ = s;
  start_ = now;
}
void Haptics::cancelTiming() {
  if (playing_ == Signal::Warning || playing_ == Signal::End) playing_ = Signal::None;
}
}
