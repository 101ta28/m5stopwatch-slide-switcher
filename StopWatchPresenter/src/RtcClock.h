#pragma once
#include "Timing.h"

namespace presenter {
struct RtcHardware {
  virtual ~RtcHardware() = default;
  virtual bool flags(uint8_t& bits) = 0;
  virtual bool readDate(DateTime& d) = 0;
  virtual bool writeDate(const DateTime& d) = 0;
  virtual bool clearVlf() = 0;
};

class RtcClock final : public Clock {
 public:
  explicit RtcClock(RtcHardware& chip) : chip_(chip) {}
  std::optional<Seconds> read() override {
    uint8_t flags;
    DateTime d;
    // RX8130 VLF (bit 1) records stopped oscillation. VBLF (bit 7)
    // signals low voltage and does not by itself invalidate the time.
    if (!chip_.flags(flags) || (flags & 0x02) || !chip_.readDate(d) || !validDate(d)) return {};
    return toSeconds(d);
  }
  bool write(const DateTime& d) override {
    if (!validDate(d) || !chip_.writeDate(d)) return false;
    DateTime check;
    if (!chip_.readDate(check) || !validDate(check)) return false;
    const auto want = toSeconds(d);
    const auto delta = toSeconds(check)-want;
    if (delta < 0 || delta > 1 || !chip_.clearVlf()) return false;
    const auto verified = read();
    return verified && *verified >= want && *verified <= want+1;
  }
 private:
  RtcHardware& chip_;
};
}
