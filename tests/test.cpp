#include "Fakes.h"
#include "RtcClock.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>

using namespace test;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(std::string(#expr) + " (line " + std::to_string(__LINE__) + ")"); } while (false)
namespace {
bool contains(const Scene& scene,const std::string& text) {
  return std::any_of(scene.rows.begin(),scene.rows.end(),[&](const Row& row){return row.text == text;});
}
void shortPress() {
  Rig r; r.connect();
  r.press(100,true); r.press(300,false);
  CHECK(r.hid.packets.size() == 5);
  CHECK(r.hid.packets[1].report[2] == 0x4b && r.hid.packets[3].report[2] == 0x4e);

  r.tap(Control::Settings,500);
  CHECK(contains(makeScene(r.app,500,82),"Presenter  A 前 / B 次"));
  r.tap(Control::Profile,510);
  CHECK(contains(makeScene(r.app,510,82),"Arrow  A 左 / B 右"));
  r.tap(Control::Back,520); r.step(550);
  r.press(600,true); r.press(800,false);
  CHECK(r.hid.packets.size() == 9);
  CHECK(r.hid.packets[5].report[2] == 0x50 && r.hid.packets[7].report[2] == 0x4f);
}
void debounce() {
  Rig r; r.connect();
  r.step(100,true); r.step(124); r.step(155);
  CHECK(r.hid.packets.size() == 1);
  r.step(200,true); r.step(225,true); r.step(250); r.step(265,true); r.step(290,true);
  CHECK(r.hid.packets.size() == 1);
  r.step(320); r.step(345); r.step(385);
  CHECK(r.hid.packets.size() == 3);
}
void longPress() {
  for (bool a : {true,false}) {
    Rig r; r.connect();
    r.press(100,a,800); r.press(1100,a,3000);
    CHECK(r.hid.packets.size() == 1);
    r.press(4500,a,799);
    CHECK(r.hid.packets.size() == 3);
  }
}
void chord() {
  Rig r; r.connect();
  r.step(100,true,true); r.step(126,true,true); r.step(170,false,true); r.step(200,false,true);
  r.step(205); r.step(230);
  r.step(300,true); r.step(330,true); r.step(400,true,true); r.step(440,true,true);
  r.step(450,true); r.step(480,true); r.step(510); r.step(540);
  CHECK(r.hid.packets.size() == 1);
  r.press(600); CHECK(r.hid.packets.size() == 3);
}
void bootHeld() {
  Rig r; r.hid.ready(0);
  r.step(0,false,true); r.step(220,false,true); r.step(230); r.step(260);
  CHECK(r.hid.packets.size() == 1);
  r.press(300); CHECK(r.hid.packets.size() == 3);
}
void transition() {
  Rig r; r.connect(); r.step(100,true); r.step(130,true);
  r.hid.route.invalidate(); r.step(140,true);
  r.hid.ready(160); r.step(160,true); r.step(170); r.step(205);
  CHECK(r.hid.packets.size() == 2);
  r.press(250); CHECK(r.hid.packets.size() == 4);
}
void mapping() {
  for (auto p : {Profile::Presenter,Profile::Arrow})
    for (auto a : {Action::Next,Action::Previous}) {
      Report expected{};
      expected[2] = (p == Profile::Presenter) ? (a == Action::Next ? 0x4e : 0x4b) : (a == Action::Next ? 0x4f : 0x50);
      CHECK(expected.size() == 8 && keyReport(p,a) == expected);
    }
}
void scheduler() {
  Rig r; r.connect();
  for (unsigned i=0;i<100;++i) r.press(100+200*i,i%2 == 0);
  CHECK(r.hid.packets.size() == 201);
  for (unsigned i=0;i<100;++i) {
    const auto& p = r.hid.packets[1+2*i];
    const auto& u = r.hid.packets[2+2*i];
    CHECK(u.report == Report{} && p.report[2] == (i%2 ? 0x4e : 0x4b));
    CHECK(u.time-p.time == 40 && u.generation == p.generation);
  }
}
void busy() {
  FakeHidTransport h; h.ready(0); KeySender sender(h);
  std::optional<Millis> origin;
  CHECK(sender.start(Profile::Arrow,Action::Next,h.status(),0));
  CHECK(!sender.start(Profile::Arrow,Action::Previous,h.status(),20));
  CHECK(sender.tick(h.status(),39,origin) == Signal::None && !origin);
  CHECK(sender.tick(h.status(),40,origin) == Signal::Accepted && origin == 0);
  CHECK(sender.tick(h.status(),9000,origin) == Signal::None && h.packets.size() == 3);
}
void lostRoute() {
  for (int failure=0;failure<3;++failure) {
    Rig r; r.connect();
    r.step(100,true); r.step(125,true); r.step(170); r.step(195);
    CHECK(r.app.sending());
    if (failure == 0) r.hid.route.invalidate();
    if (failure == 1) r.hid.route.subscribe(false);
    if (failure == 2) r.hid.failSend = true;
    r.step(240); CHECK(!r.app.sending() && !r.app.timing.lastPress);
    r.hid.failSend = false; r.connect(300);
    CHECK(r.hid.packets.size() == 3 && r.hid.packets.back().report == Report{});
  }
}
void generation() {
  FakeHidTransport h; h.ready(0); const auto old = h.status();
  h.route.invalidate(); h.ready(50);
  CHECK(old.generation != h.status().generation);
  CHECK(!h.submit(keyReport(Profile::Arrow,Action::Next),old.generation));
  auto before = h.status();
  h.route.subscribe(false); h.route.subscribe(true); h.route.initialize(true);
  CHECK(!h.submit({},before.generation));
}
void securityGates() {
  for (unsigned mask=0; mask<32; ++mask) {
    Route r; r.open(false,0);
    r.subscribe(mask & 8);
    r.secure(mask & 1,mask & 2,mask & 4,100);
    CHECK(r.initialize(mask & 16) == (mask == 31));
    CHECK((r.view.state == Link::Ready) == (mask == 31));
  }
}
void pairWindow() {
  Route r; r.invalidate(); CHECK(r.startPairing(100));
  r.open(false,101); CHECK(!r.expired(120099) && r.expired(120100));
  CHECK(!r.peerAllowed(false,120100));
  r.closePairing(LinkError::Timeout); CHECK(!r.canNotify() && !r.view.registered);
  CHECK(r.startPairing(120200)); r.closePairing(LinkError::None);
  CHECK(!r.peerAllowed(false,120201));
}
void unknownHost() {
  Route r; r.invalidate(); CHECK(!r.peerAllowed(false,1));
  CHECK(r.startPairing(2)); CHECK(r.peerAllowed(false,3));
  r.open(false,4); r.secure(true,true,true,5);
  CHECK(!r.peerAllowed(false,6) && r.peerAllowed(true,6));
  CHECK(!r.startPairing(7) && r.view.pairUntil == 0);
}
void forgetting() {
  Rig r; r.connect(); r.tap(Control::Settings,70); r.tap(Control::Forget,80);
  r.tap(Control::Back,90); CHECK(r.hid.deletes == 0 && r.app.link.registered);
  r.tap(Control::Settings,100); r.tap(Control::Forget,110); r.hid.failErase = true;
  r.tap(Control::ConfirmForget,120); CHECK(r.app.link.error == LinkError::Store && r.app.link.registered);
  r.tap(Control::Settings,130); r.tap(Control::Forget,140); r.hid.failErase = false;
  r.tap(Control::ConfirmForget,150); CHECK(!r.app.link.registered && r.app.link.state == Link::Unpaired);
  CHECK(!r.hid.route.peerAllowed(false,151));
  for (int n : {-1,1,2}) {
    int erases=0;
    CHECK(!removeSingleBond<int>([&](int&){return n;},[](int){return false;},[&](int){++erases;return true;}));
    CHECK(erases == 0);
  }
  CHECK(!removeSingleBond<int>([](int&){return 1;},[](int){return true;},[](int){return true;}));
}
void storage() {
  Rig r;
  for (auto v : {0x0000,0x0102,0x0201,0xffff}) {
    r.store.value = v; r.app.begin(0); CHECK(r.app.profile == Profile::Presenter);
  }
  r.tap(Control::Settings,10); r.tap(Control::Profile,20);
  CHECK(r.app.profile == Profile::Arrow && r.store.value == 0x0101);
  PresenterApp boot(r.hid,r.rtc,r.store); boot.begin(0);
  CHECK(boot.profile == Profile::Arrow);
  r.store.writable = false; r.tap(Control::Profile,30);
  CHECK(r.app.profile == Profile::Arrow && *r.app.message);
}
void lockAndSettings() {
  Rig r; r.connect(); r.tap(Control::Settings,80); r.step(105); r.press(150);
  r.tap(Control::Lock,300); r.tap(Control::Back,320); r.step(350);
  r.press(400); CHECK(r.hid.packets.size() == 1);
  r.step(600,true); r.step(630,true); r.tap(Control::Settings,640); r.tap(Control::Lock,650);
  r.tap(Control::Back,660); r.step(700); r.step(730);
  CHECK(r.hid.packets.size() == 1);
  r.press(760); CHECK(r.hid.packets.size() == 3);
}
void display() {
  Rig r; r.connect(); CHECK(r.app.brightness(30000) == 35);
  r.app.power(31000); r.app.beginTouch(Control::Timer,31010);
  r.press(32000); CHECK(r.hid.packets.size() == 3 && r.app.brightness(33000) == 0);
  r.app.power(34000); r.app.endTouch(Control::Timer,34100);
  CHECK(r.app.screen == Screen::Main && r.app.brightness(34100) == 160);
  r.step(34200,true); r.step(34225,true); r.step(34260); r.step(34285);
  CHECK(r.app.sending());
  r.app.preparePowerOff(34290);
  CHECK(!r.app.sending() && r.hid.packets.back().report == Report{} && !r.app.haptics.motor(34290));
}
void vibration() {
  Haptics h; h.play(Signal::Ready,0);
  CHECK(h.motor(119) && !h.motor(120) && h.motor(220) && !h.motor(340));
  for (int i=0;i<100;++i) h.play(Signal::Accepted,400+i);
  CHECK(!h.motor(580)); h.play(Signal::Error,600); h.play(Signal::Error,820);
  CHECK(!h.motor(850));
  Rig r; r.connect(); r.press(100); CHECK(r.hid.packets.back().report == Report{});
}
void longUptime() {
  Rig r; Millis base = (Millis(1)<<32)-80;
  r.connect(base); r.press(base+40); CHECK(r.app.timing.lastPress == base+125);
  for (unsigned i=0;i<800;++i) {
    r.hid.route.subscribe(false); r.hid.route.subscribe(true);
  }
  r.step(base+300); CHECK(!r.app.eligible());
  r.press(base+400); CHECK(r.hid.packets.size() == 3);
}
void lastAction() {
  Rig r; r.connect();
  CHECK(!r.app.timing.lastPress); r.press(100); CHECK(r.app.timing.lastPress == 185);
  r.press(500,false); CHECK(r.app.timing.lastPress == 585);
  CHECK(contains(makeScene(r.app,3601584,100),"1:00:00"));
  CHECK(elapsedText(UINT64_MAX/1000).size() > 12);
}
void failedAction() {
  Rig r; r.connect(); r.press(100); const auto saved=r.app.timing.lastPress;
  r.hid.failSend = true; r.press(350); CHECK(r.app.timing.lastPress == saved);
  r.hid.failSend = false; r.step(500,true); r.step(525,true); r.step(560); r.step(585);
  r.hid.route.invalidate(); r.step(600); r.connect(700);
  CHECK(r.app.timing.lastPress == saved);
}
void civilClock() {
  struct Chip : RtcHardware {
    uint8_t bits = 2;
    DateTime value;
    bool readOk = true, clearOk = true;
    bool flags(uint8_t& dest) override { dest = bits; return true; }
    bool readDate(DateTime& dest) override { dest = value; return readOk; }
    bool writeDate(const DateTime& d) override { value = d; return true; }
    bool clearVlf() override { if (clearOk) bits &= ~2; return clearOk; }
  } chip;
  RtcClock hardware(chip);
  CHECK(!hardware.read());
  chip.bits=0x80; CHECK(hardware.read() == 0);
  chip.bits=2; chip.readOk=false;
  CHECK(!hardware.write({2028,2,29}) && chip.bits == 2);
  chip.readOk=true; chip.clearOk=false; CHECK(!hardware.write({2028,2,29}));
  chip.clearOk=true; CHECK(hardware.write({2028,2,29}) && hardware.read() == toSeconds({2028,2,29}));
  Rig r; r.connect(); CHECK(contains(makeScene(r.app,30,-1),"時刻未設定"));
  r.press(50); CHECK(r.hid.packets.size() == 3);
  r.tap(Control::Settings,250); r.tap(Control::ClockEdit,260);
  r.app.edit = {2026,2,29}; r.tap(Control::Save,270); CHECK(r.rtc.writes == 0);
  r.app.edit = {2028,2,29,15,4}; r.rtc.writable = false; r.tap(Control::Save,280);
  CHECK(r.app.screen == Screen::ClockEdit);
  r.rtc.writable = true; r.rtc.reflect = false; r.tap(Control::Save,290); CHECK(*r.app.message);
  r.rtc.reflect = true; r.tap(Control::Save,300);
  CHECK(contains(makeScene(r.app,300,50),"15:04") && r.app.timing.lastPress == 135);
  for (DateTime d : {DateTime{2000,1,1},DateTime{2000,2,29},DateTime{2099,12,31,23,59,59}})
    CHECK(toSeconds(fromSeconds(toSeconds(d))) == toSeconds(d));
  r.rtc.wall.reset(); r.step(1600);
  CHECK(contains(makeScene(r.app,1600,50),"時刻未設定"));
}
void durations() {
  Rig r; r.tap(Control::Timer,10); r.tap(Control::Duration,20);
  CHECK(r.app.minutes == 10); r.tap(Control::Start,70000);
  CHECK(r.app.timing.remainingMs(70000) == 600000 && !r.app.timing.planned());
  CHECK(contains(makeScene(r.app,70001,100),"10:00"));
  CHECK(r.app.timing.fraction(370000) == 0.5);
  CHECK(makeScene(r.app,70001,100).ring == 360 && makeScene(r.app,370000,100).ring == 180);
  r.tap(Control::Stop,380000); r.tap(Control::Timer,380010); r.tap(Control::Duration,380020);
  CHECK(r.app.minutes == 10);
  Timing t; CHECK(!t.startDuration(0,{},0) && !t.startDuration(181,{},0));
  CHECK(t.startDuration(1,0,100) && t.planned() == 60); t.stop(); CHECK(t.startDuration(180,{},0));
}
void deadlines() {
  Rig r; r.rtc.wall=toSeconds({2028,2,29,23,59,50}); r.step(1000);
  r.tap(Control::Timer,1020); r.tap(Control::Deadline,1040);
  r.app.edit.hour = r.app.edit.minute = 0;
  r.tap(Control::Start,1060); CHECK(!r.app.timing.active());
  r.tap(Control::Day,1080); r.tap(Control::Start,1100);
  CHECK(r.app.timing.remainingMs(1100) == 10000 && r.app.timing.planned() == toSeconds({2028,3,1}));
  r.rtc.wall=1; r.step(2200); CHECK(r.app.timing.remainingMs(2200) == 8900);
  Timing t; CHECK(!t.startDeadline(100,{},0) && !t.startDeadline(100,100,0));
  CHECK(!t.startDeadline(86501,100,0) && t.startDeadline(86500,100,0));
  r.tap(Control::Stop,2300); r.tap(Control::Timer,2310); r.tap(Control::Deadline,2320);
  r.app.edit.hour=1; r.rtc.wall=3601;
  r.tap(Control::Start,2400); CHECK(!r.app.timing.active());
  r.rtc.wall=86400; r.step(3500);
  CHECK(contains(makeScene(r.app,3500,82),"指定日  2000/01/01"));
  r.tap(Control::Day,3600); CHECK(contains(makeScene(r.app,3600,82),"今日  2000/01/02"));
}
void independentTimer() {
  Rig r; r.connect(); CHECK(r.app.timing.startDuration(3,0,100));
  r.press(200); r.app.power(400); r.hid.route.invalidate(); r.step(60000);
  r.app.power(60010); r.tap(Control::Settings,60100); r.tap(Control::Lock,60200);
  r.app.activate(Control::ClockEdit,60300); CHECK(r.app.screen == Screen::Settings);
  CHECK(!r.app.timing.startDuration(180,{},65000) && r.app.timing.remainingMs(65100) == 115000);
  CHECK(r.app.timing.lastPress == 285 && r.store.writes == 0);
}
void boundaries() {
  Timing t; CHECK(t.startDuration(3,{},0));
  CHECK(t.update(59999) == Signal::None && t.update(60000) == Signal::Warning);
  CHECK(t.update(60001) == Signal::None && t.update(180000) == Signal::End);
  CHECK(t.update(180001) == Signal::None && t.fraction(190000) == 0);
  t.stop(); CHECK(t.startDuration(2,{},0)); CHECK(t.update(1) == Signal::None && t.update(120001) == Signal::End);
  t.stop(); CHECK(t.startDuration(3,{},0)); CHECK(t.update(181000) == Signal::End);
  Rig r; r.connect(); r.app.timing.startDuration(1,{},50); r.step(62050);
  CHECK(contains(makeScene(r.app,62050,50),"+00:02"));
  r.press(62100); CHECK(r.app.timing.lastPress == 62185);
}
void notificationPriority() {
  Haptics h; h.play(Signal::Accepted,0); h.play(Signal::Ready,1); h.play(Signal::Warning,2);
  h.play(Signal::Ready,100); CHECK(!h.motor(162) && h.motor(262));
  h.play(Signal::Error,300); h.play(Signal::Warning,320); CHECK(!h.motor(550));
  h.play(Signal::End,700); h.play(Signal::Error,900); CHECK(h.motor(1349) && !h.motor(1350));
  h.play(Signal::Warning,1400); h.cancelTiming(); CHECK(!h.motor(1401));
  Rig r; r.connect(); r.app.timing.startDuration(1,{},100);
  r.press(60000); CHECK(r.hid.packets.back().report == Report{} && r.app.timing.lastPress == 60085);
}
void restart() {
  Rig r; r.connect(); r.press(100); r.app.timing.startDuration(1,{},300);
  r.tap(Control::Settings,400); r.tap(Control::Lock,410); r.tap(Control::Back,420); r.tap(Control::Stop,430);
  CHECK(!r.app.timing.active() && r.app.locked && r.app.link.state == Link::Ready && r.app.timing.lastPress == 185);
  PresenterApp fresh(r.hid,r.rtc,r.store); fresh.begin(0);
  CHECK(!fresh.locked && !fresh.timing.active() && !fresh.timing.lastPress && r.store.writes == 0);
}
void timerTouch() {
  Rig r; r.connect(); r.tap(Control::Timer,100); r.tap(Control::Duration,110);
  r.step(140); r.press(170); CHECK(r.hid.packets.size() == 1);
  r.tap(Control::Back,320); CHECK(!r.app.timing.active());
  r.tap(Control::Timer,330); r.tap(Control::Duration,340);
  r.app.beginTouch(Control::Start,350); r.app.endTouch(Control::Back,360); CHECK(!r.app.timing.active());
  r.step(390,true); r.step(420,true); r.tap(Control::Start,430);
  r.app.endTouch(Control::Stop,440); CHECK(r.app.timing.active());
  r.step(460); r.step(485); CHECK(r.hid.packets.size() == 1);
  r.press(500); CHECK(r.hid.packets.size() == 3);
  r.app.beginTouch(Control::Stop,680); r.app.power(690); r.app.power(700); r.app.endTouch(Control::Stop,710);
  CHECK(r.app.timing.active()); r.tap(Control::Stop,720); CHECK(!r.app.timing.active());
}
}

int main(int argc,char** argv) {
  const int count = argc > 1 ? std::atoi(argv[1]) : 30;
  void (*cases[])() = {shortPress,debounce,longPress,chord,bootHeld,transition,mapping,scheduler,busy,lostRoute,
    generation,securityGates,pairWindow,unknownHost,forgetting,storage,lockAndSettings,display,vibration,longUptime,
    lastAction,failedAction,civilClock,durations,deadlines,independentTimer,boundaries,notificationPriority,restart,timerTouch};
  if (count != 20 && count != 30) return 2;
  for (int i=0;i<count;++i) {
    try { cases[i](); std::printf("UT-%02d PASS\n",i+1); }
    catch (const std::exception& err) { std::cerr << "UT-" << i+1 << " FAIL: " << err.what() << '\n'; return 1; }
  }
}
