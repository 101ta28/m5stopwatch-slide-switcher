#pragma once
#include "Link.h"

namespace presenter {
class BleHidTransport final : public Transport {
 public:
  bool begin();
  void poll(Millis now);
  void battery(int percent);
  LinkView status() override;
  bool submit(const Report&, uint32_t generation) override;
  void pair(bool open, Millis now) override;
  void forget() override;
};
}
