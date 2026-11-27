#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace presenter {
using Millis = uint64_t;
using Seconds = int64_t; // Local civil seconds since 2000-01-01.
struct DateTime {
  int year = 2000, month = 1, day = 1, hour = 0, minute = 0, second = 0;
};
bool validDate(const DateTime& d);
Seconds toSeconds(const DateTime& d);
DateTime fromSeconds(Seconds s);
std::string elapsedText(uint64_t seconds);
std::string clockText(const DateTime& d);

class Clock {
 public:
  virtual ~Clock() = default;
  virtual std::optional<Seconds> read() = 0;
  virtual bool write(const DateTime& d) = 0;
};

enum class Signal { None, Accepted, Ready, Warning, Error, End };
class Timing {
 public:
  static constexpr int defaultMinutes = 10;
  bool startDuration(int minutes, std::optional<Seconds> wall, Millis now);
  bool startDeadline(Seconds target, std::optional<Seconds> wall, Millis now);
  void stop() { total_ = 0; planned_.reset(); }
  bool active() const { return total_ != 0; }
  int64_t remainingMs(Millis now) const;
  double fraction(Millis now) const;
  int totalSeconds() const { return total_; }
  Signal update(Millis now);
  std::optional<Seconds> planned() const { return planned_; }
  std::optional<Millis> lastPress;
 private:
  bool start(int seconds, std::optional<Seconds> planned, Millis now);
  Millis origin_ = 0;
  int total_ = 0;
  bool warned_ = false, ended_ = false;
  std::optional<Seconds> planned_;
};
class Haptics {
 public:
  void play(Signal event, Millis now);
  bool motor(Millis now);
  void cancelTiming();
 private:
  Signal playing_ = Signal::None;
  Millis start_ = 0;
  std::optional<Millis> lastError_;
};
}
