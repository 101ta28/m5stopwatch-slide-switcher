#pragma once
#include "PresenterApp.h"
#include <vector>

namespace presenter {
enum class Style { Muted, Text, Time, Alert, Button, Primary, Disabled };
struct Row {
  std::string text;
  int x,y,w,h,size;
  Style style;
  Control control;
  bool operator==(const Row& other) const;
};
struct Scene {
  int ring = -1; // degrees, clockwise from twelve
  bool alert = false;
  std::vector<Row> rows;
  Control hit(int x,int y) const;
  bool operator==(const Scene& other) const;
};
Scene makeScene(const PresenterApp& app, Millis now, int battery);
}
