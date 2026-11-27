#include "Device.h"
#include "BleHidTransport.h"
#include "Render.h"
#include "RtcClock.h"
#include <M5Unified.h>
#include <utility/M5IOE1_Class.hpp>
#include <lgfx/v1/panel/Panel_CO5300.hpp>
#include <esp_timer.h>
#include <nvs.h>

namespace {
using namespace presenter;
class Rx8130 final : public RtcHardware {
 public:
  bool flags(uint8_t& value) override {
    auto* chip = M5.Rtc.getRtcInstancePtr();
    return M5.Rtc.isEnabled() && chip && chip->readRegister(0x1D,&value,1);
  }
  bool readDate(DateTime& d) override {
    m5::rtc_datetime_t rtc;
    if (!M5.Rtc.getDateTime(&rtc)) return false;
    d = {rtc.date.year,rtc.date.month,rtc.date.date,rtc.time.hours,rtc.time.minutes,rtc.time.seconds};
    return true;
  }
  bool writeDate(const DateTime& d) override {
    auto* chip = M5.Rtc.getRtcInstancePtr();
    if (!M5.Rtc.isEnabled() || !chip) return false;
    m5::rtc_datetime_t rtc;
    rtc.date.year = d.year;
    rtc.date.month = d.month;
    rtc.date.date = d.day;
    rtc.date.weekDay = (toSeconds(d)/86400+6)%7;
    rtc.time.hours = d.hour;
    rtc.time.minutes = d.minute;
    rtc.time.seconds = d.second;
    return chip->setDateTime(&rtc.date,&rtc.time);
  }
  bool clearVlf() override {
    auto* chip = M5.Rtc.getRtcInstancePtr();
    // Register 0x1D is W0C. Clear VLF, preserve other flags, leave reserved bit 6 at zero.
    return chip && chip->writeRegister8(0x1D,0xBD);
  }
};

class NvsSettings final : public SettingsStore {
 public:
  std::optional<uint16_t> load() override {
    nvs_handle_t h;
    uint16_t value = 0;
    auto rc = nvs_open("presenter",NVS_READONLY,&h);
    if (rc == ESP_OK) { rc = nvs_get_u16(h,"settings-v1",&value); nvs_close(h); }
    if (rc != ESP_OK || (value != 0x0100 && value != 0x0101)) {
      Serial.printf("[settings] default (read=%d)\n",int(rc));
      return std::nullopt;
    }
    Serial.println("[settings] restored");
    return value;
  }
  bool save(uint16_t value) override {
    nvs_handle_t h;
    if (nvs_open("presenter",NVS_READWRITE,&h) != ESP_OK) return false;
    bool ok = nvs_set_u16(h,"settings-v1",value) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    ok = ok && load() == value;
    Serial.printf("[settings] saved=%d\n",ok);
    return ok;
  }
};
bool scanBeforeWake = false, scanAfterWake = false;
int panelPowerLevel = -1, panelResetLevel = -1, panelMode = -1, panelOutput = -1;
int panelRevision = -1, pmicPower = -1;
const char* panelStartup = "pending";
volatile bool scanEdge = false;
void ARDUINO_ISR_ATTR onScanEdge() { scanEdge = true; }

int readRegister(const m5::I2C_Device& device, uint8_t reg) {
  uint8_t value;
  return device.readRegister(reg, &value, 1) ? value : -1;
}

bool retainRtcPower(m5::M5PM1_Class& pmic) {
  // C152 L1 supplies the RTC and IMU. As in the factory firmware, latch the
  // enabled LDO for power-button shutdown. The PM1 resets HOLD_CFG on boot.
  constexpr uint8_t ldoEnable = 1u << 2;  // PWR_CFG (0x06)
  constexpr uint8_t ldoHold = 1u << 5;    // HOLD_CFG (0x07)
  for (int attempt = 0; attempt < 3; ++attempt) {
    uint8_t power = 0, hold = 0;
    if (pmic.setLDOOutput(true) && pmic.bitOn(0x07, ldoHold)
        && pmic.readRegister(0x06, &power, 1) && (power & ldoEnable)
        && pmic.readRegister(0x07, &hold, 1) && (hold & ldoHold)) return true;
    delay(2);
  }
  return false;
}

bool enablePowerButtonClicks(m5::M5PM1_Class& pmic) {
  // PM1 only latches click events while a GPIO is assigned to IRQ.
  // On C152 that pin is PMG1 (ESP32 G12). M5.update() polls its status.
  constexpr uint8_t buttonIrqMask = 0x45, singleClick = 1u << 0;
  constexpr uint8_t buttonConfig = 0x49, disableSingleReset = 1u << 0;
  for (int attempt = 0; attempt < 3; ++attempt) {
    uint8_t config = 0;
    if (pmic.setGPIOFunction(m5::M5PM1_Class::gpio1, m5::M5PM1_Class::irq)
        && pmic.bitOff(buttonIrqMask, singleClick)
        && pmic.bitOn(buttonConfig, disableSingleReset)
        && pmic.readRegister(buttonConfig, &config, 1) && (config & disableSingleReset)) return true;
    delay(2);
  }
  return false;
}

constexpr uint8_t powerBit = 1u << m5::M5IOE1_Class::gpio8;
constexpr uint8_t resetBit = 1u << m5::M5IOE1_Class::gpio5;

// The factory IOE1 driver transfers both bytes of each GPIO register, then
// reads the output latch back. Preserve all pins except the two panel pins.
bool setPanelBits(m5::IOExpander_Base& ioe, uint8_t reg, uint8_t mask, uint8_t bits) {
  uint8_t pair[2];
  if (!ioe.readRegister(reg, pair, sizeof(pair))) return false;
  delay(1);
  pair[0] = (pair[0] & ~mask) | bits;
  if (!ioe.writeRegister(reg, pair, sizeof(pair))) return false;
  delay(1);
  return ioe.readRegister(reg, pair, sizeof(pair)) && (pair[0] & mask) == bits;
}

void samplePanelPins(m5::IOExpander_Base& ioe) {
  uint8_t inputs[2];
  const int pins = ioe.readRegister(0x07, inputs, sizeof(inputs)) ? inputs[0] : -1;
  panelPowerLevel = pins < 0 ? -1 : !!(pins & powerBit);
  panelResetLevel = pins < 0 ? -1 : !!(pins & resetBit);
}

void recoverStopWatchPanel(m5::M5IOE1_Class& ioe) {
  // L3B_EN is also PWM2. Keep the rail enabled while pulsing only OLED_RST.
  constexpr uint8_t pins = powerBit | resetBit;
  for (unsigned attempt = 0; attempt < 5; ++attempt) {
    const bool pwmOff = ioe.setPwmDuty12bit(m5::M5IOE1_Class::pwm_ch2, 0,
                                            m5::pwm_polarity_t::normal, false);
    delay(1);
    const bool configured = pwmOff && setPanelBits(ioe, 0x13, pins, 0) // push-pull
                         && setPanelBits(ioe, 0x03, pins, pins) // output mode
                         && setPanelBits(ioe, 0x05, pins, powerBit);
    // The factory demo waits 80 ms and reads L3B_EN back before display init.
    delay(80);
    samplePanelPins(ioe);
    if (configured && panelPowerLevel == 1 && panelResetLevel == 0) break;
    if (attempt == 4) {
      setPanelBits(ioe, 0x05, pins, pins); // leave reset released on failure
      panelStartup = "power/reset-low-unconfirmed";
      return;
    }
  }
  if (!setPanelBits(ioe, 0x05, pins, pins)) {
    panelStartup = "reset-write-failed";
    return;
  }
  // CO5300 datasheet section 6.6, RESET release to Sleep Out.
  delay(125);
  samplePanelPins(ioe);
  if (panelPowerLevel != 1 || panelResetLevel != 1) {
    panelStartup = "reset-release-unconfirmed";
    return;
  }

  // Reset loses all controller settings. Replay the StopWatch preset on the
  // physical QSPI bus; M5.Display itself points at the PSRAM framebuffer.
  lgfx::Panel_CO5300 controller;
  auto* display = M5.Display.getPanel();
  controller.config(display->config());
  controller.setBus(display->getBus());
  static constexpr uint8_t init[] = {
    0x11, 0x80, 150,    // Sleep Out
    0xc4, 1, 0x80,      // StopWatch panel setting
    0x35, 1, 0x80,      // TE output on
    0x44, 2, 0x01, 0xd2, // TE scan line 466
    0x53, 1, 0x20,      // brightness control on
    0x20, 0,            // normal polarity
    0x36, 1, 0,         // rotation 0
    0x3a, 1, 0x55,      // RGB565
    0x51, 1, 0xa0,      // brightness
    0x29, 0,            // Display On
    0xff, 0xff
  };
  controller.command_list(init);
  panelStartup = "reinitialized";
}

void wakeStopWatchPanel() {
  auto& ioe = static_cast<m5::M5IOE1_Class&>(M5.getIOExpander(0));
  panelRevision = readRegister(ioe, 0x02);
  pmicPower = readRegister(M5.Power.M5pm1, 0x06);
  // G38 is the CO5300's TE (scan timing) output, configured by M5GFX.
  attachInterrupt(38, onScanEdge, RISING);
  scanEdge = false;
  delay(80);
  scanBeforeWake = scanEdge;
  if (scanBeforeWake) panelStartup = "already-scanning";
  else recoverStopWatchPanel(ioe);
  scanEdge = false;
  delay(50);
  scanAfterWake = scanEdge;
  detachInterrupt(38);
  samplePanelPins(ioe);
  panelMode = readRegister(ioe, 0x03);
  panelOutput = readRegister(ioe, 0x05);
}

Rx8130 rtcChip;
RtcClock rtc(rtcChip);
NvsSettings settings;
BleHidTransport hid;
PresenterApp app(hid,rtc,settings);
M5Canvas canvas(&M5.Display);
Scene visible;
Screen drawnScreen = Screen::Main;
bool prepared = false, lit = false, motorOn = false;
int battery = -1;
Millis nextBattery = 0, nextScene = 0;
Millis monotonic() { return esp_timer_get_time()/1000; }
void memoryLog() {
  Serial.printf("[memory] heap=%lu min=%lu psram=%lu\n",
                (unsigned long)ESP.getFreeHeap(),(unsigned long)ESP.getMinFreeHeap(),
                (unsigned long)ESP.getFreePsram());
}
void diagnostics() {
  static LinkView last;
  static bool clockValid = false, active = false;
  if (app.link.generation != last.generation || app.link.state != last.state || app.link.error != last.error) {
    Serial.printf("[ble] state=%u epoch=%lu error=%u bonded=%u\n",unsigned(app.link.state),
                  (unsigned long)app.link.generation,unsigned(app.link.error),app.link.registered);
    last = app.link;
    memoryLog();
  }
  if (clockValid != app.wall.has_value() || active != app.timing.active()) {
    clockValid = app.wall.has_value();
    active = app.timing.active();
    Serial.printf("[time] rtc=%d timing=%d\n",clockValid,active);
  }
}
}
void deviceSetup() {
  Serial.begin(115200);
  Serial.println("[boot] C152 presenter");
  m5gfx::detect_config_t dc;
  dc.fixed_board = m5gfx::board_t::board_M5StopWatch;
  M5.Display.setDetectConfig(dc);
  auto cfg = M5.config();
  cfg.internal_mic = cfg.internal_spk = cfg.internal_imu = false;
  M5.begin(cfg);
  M5.Power.setVibration(0);
  bool power = enablePowerButtonClicks(M5.Power.M5pm1);
  bool hold = retainRtcPower(M5.Power.M5pm1);
  Serial.printf("[power] single-click=%u rtc-hold=%u\n",power,hold);
  if (M5.getDisplayCount() == 0 || !ESP.getPsramSize()) {
    Serial.println("[boot] missing display or PSRAM; HID disabled");
    return;
  }
  M5.Display.setRotation(0);
  float pixels[] = {1,0,0,0,1,0};
  M5.Display.getPanel()->setCalibrateAffine(pixels);
  wakeStopWatchPanel();
  Serial.printf("[panel] %s TE=%d/%d pins=%d/%d rev=%d mode=%d out=%d pmic=%d\n",panelStartup,
                scanBeforeWake,scanAfterWake,panelPowerLevel,panelResetLevel,panelRevision,panelMode,panelOutput,pmicPower);
  M5.Display.setBrightness(160);
  canvas.setPsram(true);
  canvas.setColorDepth(16);
  if (!canvas.createSprite(466,466)) {
    Serial.println("[boot] canvas allocation failed; HID disabled");
    M5.Display.setFont(&fonts::lgfxJapanGothic_24);
    M5.Display.setTextDatum(middle_center);
    M5.Display.drawString("画面メモリ不足",233,233);
    return;
  }
  if (!M5.Rtc.isEnabled() && M5.Rtc.begin(&M5.In_I2C,M5.getBoard()) && cfg.disable_rtc_irq)
    M5.Rtc.disableIRQ();
  M5.BtnA.setDebounceThresh(0);
  M5.BtnB.setDebounceThresh(0);
  app.begin(monotonic());
  Serial.printf("[boot] rtc=%d BLE init=%d\n",app.wall.has_value(),hid.begin());
  prepared = true;
  memoryLog();
}
void deviceLoop() {
  if (!prepared) { vTaskDelay(1); return; }
  auto now = monotonic();
  hid.poll(now);
  app.pollLink(now);
  M5.update();
  now = monotonic();
  if (M5.Power.M5pm1.wasPekDoubleClicked()) {
    app.preparePowerOff(now);
    if (motorOn) { M5.Power.setVibration(0); motorOn = false; }
    return;
  }
  bool toggle = M5.BtnPWR.wasClicked();
  if (toggle) app.power(now);
  const auto& touch = M5.Touch.getDetail();
  auto hit = [&](int x,int y) {
    return drawnScreen == app.screen && !toggle ? visible.hit(x,y) : Control::None;
  };
  if (touch.wasPressed()) app.beginTouch(hit(touch.base_x,touch.base_y),now);
  if (touch.wasReleased()) {
    const auto action = hit(touch.x,touch.y);
    app.endTouch(action,now);
    if (action == Control::Save) Serial.printf("[rtc] save=%s\n",app.screen == Screen::Main ? "ok" : "failed");
  }
  app.buttons(M5.BtnA.isPressed(),M5.BtnB.isPressed(),now);
  app.tick(now);
  const bool on = app.haptics.motor(monotonic());
  if (on != motorOn) { motorOn = on; M5.Power.setVibration(on ? 160 : 0); }
  const auto brightness = app.brightness(now);
  if (M5.Display.getBrightness() != brightness) M5.Display.setBrightness(brightness);
  if (!app.sending()) {
    if (now >= nextBattery) {
      battery = M5.Power.getBatteryLevel();
      hid.battery(battery);
      nextBattery = now+10000;
    }
    diagnostics();
    if (!app.off && (!lit || touch.wasReleased() || now >= nextScene)) {
      auto scene = makeScene(app,now,battery);
      if (!lit || !(scene == visible)) {
        const auto start = monotonic();
        drawScene(canvas,scene);
        canvas.pushSprite(0,0);
        visible = std::move(scene);
        drawnScreen = app.screen;
        static Millis slowest = 0;
        const auto duration = monotonic()-start;
        if (duration > slowest) { slowest = duration; Serial.printf("[panel] max frame=%lu ms\n",(unsigned long)duration); }
      }
      nextScene = now+100;
      lit = true;
    }
  }
  if (app.off) lit = false;
  vTaskDelay(1);
}
