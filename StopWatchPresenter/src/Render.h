#pragma once
#include "PresenterUi.h"
namespace lgfx { inline namespace v1 { class LGFXBase; } }
namespace presenter {
void drawScene(lgfx::LGFXBase& canvas, const Scene& scene);
void drawMemoryError(lgfx::LGFXBase& display);
}
