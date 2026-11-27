#include "Render.h"
#include <lgfx/v1/LGFXBase.hpp>
#include <algorithm>
#include <cmath>

namespace presenter {
void drawScene(lgfx::LGFXBase& canvas, const Scene& scene) {
  constexpr uint32_t black=0, white=0xf5f6f6, aqua=0x85dfd1, amber=0xffbc69, muted=0xb0bdbf;
  canvas.fillScreen(black);
  if (scene.ring >= 0) {
    canvas.fillArc(233,233,226,221,0,360,0x263635u);
    if (scene.ring) canvas.fillArc(233,233,226,221,-90,-90+scene.ring,scene.alert ? amber : aqua);
  }
  canvas.setTextDatum(lgfx::middle_center);
  for (const auto& row : scene.rows) {
    uint32_t fg = white, bg = black;
    if (row.style == Style::Muted) fg = muted;
    if (row.style == Style::Alert) fg = amber;
    if (row.style == Style::Time) fg = aqua;
    if (row.style == Style::Primary) { bg = aqua; fg = 0x062b25; }
    if (row.style == Style::Button || row.style == Style::Disabled) bg = 0x243033;
    if (row.style == Style::Disabled) fg = 0x9ba5a6;
    if (bg) canvas.fillRoundRect(row.x-row.w/2,row.y-row.h/2,row.w,row.h,10,bg);
    int base = 24;
    if (row.size >= 36 && row.text.find_first_not_of("0123456789:+-") == std::string::npos) {
      canvas.setFont(&lgfx::fonts::FreeSansBold24pt7b);
      base = 48;
    } else if (row.size == 16) {
      canvas.setFont(&lgfx::fonts::lgfxJapanGothic_16); base = 16;
    } else if (row.size == 20) {
      canvas.setFont(&lgfx::fonts::lgfxJapanGothic_20); base = 20;
    } else {
      canvas.setFont(&lgfx::fonts::lgfxJapanGothic_24);
    }
    canvas.setTextSize(1);
    const int dy = std::abs(row.y-233) + row.size/2 + 2;
    const int chord = std::sqrt(std::max(0,220*220-dy*dy));
    const int width = std::min(row.w-(bg ? 12 : 0),2*(chord-std::abs(row.x-233)));
    const int native = std::max(1,int(canvas.textWidth(row.text.c_str())));
    canvas.setTextSize(std::min(float(row.size)/base,std::max(width,1)/float(native)));
    canvas.setTextColor(fg,bg);
    canvas.drawString(row.text.c_str(),row.x,row.y);
  }
}
}
