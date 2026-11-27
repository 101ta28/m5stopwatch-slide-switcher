#include "Render.h"
#include <lgfx/v1/LGFXBase.hpp>
#include <algorithm>
#include <cmath>

namespace presenter {
namespace {
#include "fonts/PresenterGlyphs.h"

struct Face {
  lgfx::PointerWrapper data;
  lgfx::VLWfont font;
  bool ready;

  template<size_t N> explicit Face(const uint8_t (&bytes)[N])
      : data(bytes, N), ready(font.loadFont(&data)) {}
};

// Keep the VLW metrics across frames and load only the sizes used on screen.
template<const auto& pixels>
const Face& face() {
  static Face instance(pixels);
  return instance;
}

int selectFont(lgfx::LGFXBase& canvas, int size) {
  const Face* selected;
  int base = size;
  switch (size) {
    case 16: case 20: selected = &face<pixels20>(); base = 20; break;
    case 38: selected = &face<pixels38>(); break;
    case 46: selected = &face<pixels46>(); break;
    case 52: selected = &face<pixels52>(); break;
    case 76: selected = &face<pixels76>(); break;
    default: selected = &face<pixels24>(); base = 24; break;
  }
  if (selected->ready) {
    canvas.setFont(&selected->font);
    return base;
  }
  canvas.setFont(&lgfx::fonts::lgfxJapanGothic_24);
  return 24;
}
}

void drawMemoryError(lgfx::LGFXBase& display) {
  selectFont(display, 24);
  display.setTextDatum(lgfx::middle_center);
  display.setTextSize(1);
  display.setTextColor(0xf5f6f6u, 0x000000u);
  display.drawString("画面メモリ不足", 233, 233);
}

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
    const int base = selectFont(canvas, row.size);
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
