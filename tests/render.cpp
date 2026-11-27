#include "Fakes.h"
#include "Render.h"
#include <lgfx/v1/LGFX_Sprite.hpp>
#include <fstream>
#include <iostream>
#include <set>

using namespace test;
namespace {
lgfx::LGFX_Sprite canvas;
void checkTextShades(const std::string& text,int x,int y,int width,int height) {
  std::set<uint16_t> shades;
  const auto* raw = static_cast<const uint16_t*>(canvas.getBuffer());
  for (int dy=0;dy<height;++dy) for (int dx=0;dx<width;++dx)
    shades.insert(raw[(y+dy)*466+x+dx]);
  if (shades.size() < 8) throw std::runtime_error("missing antialiasing: "+text);
}
void save(const char* name,const Rig& r,Millis now) {
  const auto scene = makeScene(r.app,now,82);
  std::vector<bool> used(466*466);
  for (const auto& row : scene.rows) {
    if (row.text.empty()) continue;
    Scene isolated;
    isolated.rows.push_back(row);
    drawScene(canvas,isolated);
    if (row.text == "現在時刻" || row.text == "15:20" || row.text == "+00:21" ||
        row.text == "01:24" || row.text == "10 分" || row.text == "設定" || row.text == "計時") {
      // Sample inside the button, so its outline cannot contribute any shades.
      checkTextShades(row.text,row.x-45,row.y-row.h/2+4,90,row.h-8);
    }
    const uint16_t* raw = static_cast<const uint16_t*>(canvas.getBuffer());
    int count = 0;
    for (int y=0;y<466;++y) for (int x=0;x<466;++x) {
      int pos=y*466+x;
      if (!raw[pos]) continue;
      const int radius = scene.ring >= 0 ? 220 : 230;
      if (used[pos] || (x-233)*(x-233)+(y-233)*(y-233) > radius*radius)
        throw std::runtime_error(std::string(name)+" overlap or edge: "+row.text);
      used[pos] = true;
      ++count;
    }
    if (!count) throw std::runtime_error("missing row: "+row.text);
  }
  drawScene(canvas,scene);
  std::vector<uint8_t> rgb(466*466*3);
  canvas.readRectRGB(0,0,466,466,rgb.data());
  std::ofstream file(std::string(name)+".ppm",std::ios::binary);
  file << "P6\n466 466\n255\n";
  file.write(reinterpret_cast<const char*>(rgb.data()),rgb.size());
  if (!file) throw std::runtime_error(name);
}
}
int main() {
  canvas.setColorDepth(16);
  if (!canvas.createSprite(466,466)) return 1;
  canvas.fillScreen(0);
  drawMemoryError(canvas);
  checkTextShades("画面メモリ不足",143,213,180,40);
  Rig r;
  r.step(0);
  save("unpaired",r,0);
  r.connect(); r.rtc.wall=toSeconds({2026,11,27,15,20}); r.step(1000); r.press(1200);
  save("clock",r,85285);
  r.app.timing.startDuration(10,r.rtc.wall,90000);
  save("countdown",r,118000);
  save("warning",r,580000);
  save("overtime",r,711000);
  r.app.timing.stop(); r.app.locked=true;
  r.hid.route.invalidate(); r.step(720000);
  save("locked",r,720000);
  save("long-time",r,(Millis(1)<<43));
  r.tap(Control::Settings,730000); save("settings",r,730000);
  r.tap(Control::Forget,730001); save("forget",r,730001);
  r.tap(Control::ConfirmForget,730002); r.tap(Control::Pair,730003); save("pairing",r,730003);
  r.tap(Control::CancelPair,730004);
  r.tap(Control::Timer,730005); save("timer",r,730005);
  r.tap(Control::Duration,730006); save("duration",r,730006); r.tap(Control::Back,730007);
  r.tap(Control::Timer,730008); r.tap(Control::Deadline,730009); save("deadline",r,730009);
  r.tap(Control::Back,730010); r.tap(Control::Settings,730011); r.tap(Control::ClockEdit,730012);
  save("clock-edit",r,730012);
  r.app.screen=Screen::Error; r.app.link.error=LinkError::Timeout; save("error",r,730013);
  // The unpaired button must also fit inside an active timer's ring.
  r.app.screen=Screen::Main; r.app.link.error=LinkError::None;
  r.step(740000);
  if (r.app.link.state != Link::Unpaired) throw std::runtime_error("expected unpaired timer fixture");
  r.app.timing.startDuration(1,{},750000); save("unpaired-timer",r,750000);
  std::cout << "Geometry and render checks passed\n";
}
