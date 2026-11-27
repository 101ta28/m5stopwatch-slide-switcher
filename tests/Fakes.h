#pragma once
#include "PresenterUi.h"
#include "BondStore.h"
#include <stdexcept>
#include <vector>

namespace test {
using namespace presenter;
struct FakeClock : Clock {
  std::optional<Seconds> wall;
  bool writable = true, reflect = true;
  int writes = 0;
  std::optional<Seconds> read() override { return wall; }
  bool write(const DateTime& date) override {
    ++writes;
    if (writable && reflect) wall = toSeconds(date);
    return writable;
  }
};
struct FakeSettingsStore : SettingsStore {
  std::optional<uint16_t> value;
  bool writable = true;
  int writes = 0;
  std::optional<uint16_t> load() override { return value; }
  bool save(uint16_t v) override {
    ++writes;
    if (writable) value = v;
    return writable;
  }
};
struct Packet { Report report; uint32_t generation; Millis time; };
struct FakeHidTransport : Transport {
  Route route;
  Millis now = 0;
  bool failSend = false, failErase = false;
  std::vector<Packet> packets;
  int deletes = 0;
  FakeHidTransport() { route.invalidate(); }
  LinkView status() override { return route.view; }
  bool submit(const Report& report, uint32_t generation) override {
    if (!route.canNotify() || route.view.generation != generation || failSend) return false;
    packets.push_back({report,generation,now});
    return true;
  }
  void pair(bool open, Millis t) override {
    if (open) route.startPairing(t);
    else route.closePairing(LinkError::None);
  }
  void forget() override {
    int count = route.view.registered ? 1 : 0;
    const auto ok = removeSingleBond<int>([&](int&) { return count; },[](int) { return true; },
      [&](int) { ++deletes; if (!failErase) count = 0; return !failErase; });
    route.view.registered = count != 0;
    route.invalidate();
    if (!ok) { route.view.state = Link::Error; route.view.error = LinkError::Store; }
  }
  void ready(Millis t) {
    now = t;
    route.open(true,t);
    route.secure(true,true,true,t);
    route.subscribe(true);
    route.initialize(submit({},route.view.generation));
  }
};
struct Rig {
  FakeHidTransport hid;
  FakeClock rtc;
  FakeSettingsStore store;
  PresenterApp app{hid,rtc,store};
  Rig() { app.begin(0); }
  void step(Millis t,bool a=false,bool b=false) {
    hid.now = t;
    app.pollLink(t);
    app.buttons(a,b,t);
    app.tick(t);
  }
  void connect(Millis t=0) { hid.ready(t); step(t); step(t+25); }
  void press(Millis t,bool a=true,unsigned held=60) {
    step(t,a,!a); step(t+25,a,!a); step(t+held); step(t+held+25); step(t+held+65);
  }
  void tap(Control c, Millis t) {
    Scene scene = makeScene(app,t,82);
    for (const auto& row : scene.rows) {
      if (row.control == c && c != Control::None) {
        auto hit = scene.hit(row.x,row.y);
        app.beginTouch(hit,t);
        app.endTouch(hit,t);
        return;
      }
    }
    throw std::runtime_error("control unavailable");
  }
};
}
