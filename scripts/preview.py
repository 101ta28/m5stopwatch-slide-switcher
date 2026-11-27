#!/usr/bin/env python3
"""Render C152 screens with the firmware's view model, drawing code and font."""
from pathlib import Path
import os
import re
import subprocess
import sys
import struct
import zlib

root = Path(__file__).resolve().parents[1]
build = root / "build"
gfx = Path(os.environ.get("M5GFX_SRC", root / ".arduino/user/libraries/M5GFX/src")).resolve()
if not (gfx / "lgfx/v1/LGFXBase.cpp").exists():
    raise SystemExit("M5GFX が見つかりません。M5GFX_SRC にライブラリの src を指定してください。")
v1 = gfx / "lgfx/v1"
ui = root / "StopWatchPresenter/src"
sdl_root = os.environ.get("SDL2_ROOT")
use_sdl = bool(sdl_root) or not sys.platform.startswith("linux")
cflags = ["-DLGFX_SDL"] if use_sdl else ["-DLGFX_LINUX_FB"]
libs = ["-lSDL2"] if use_sdl else []
if sdl_root:
    cflags += ["-I", str(Path(sdl_root) / "include")]
    libs = ["-L", str(Path(sdl_root) / "lib"), *libs]
linker = "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections"
cache = build / ("preview-objects-" + sys.platform + "-sdl" if use_sdl else "preview-objects")
cache.mkdir(parents=True, exist_ok=True)
sources = [root / "tests/render.cpp", *(ui / (name + ".cpp") for name in ("Render", "PresenterUi", "PresenterApp", "Timing", "Link", "Input")),
           *(v1 / f"{name}.cpp" for name in
             ("LGFXBase", "lgfx_fonts", "lgfx_v1", "lgfx_v1_panel", "lgfx_v1_platforms")),
           gfx / "lgfx/Fonts/IPA/lgfx_font_japan.c"]
if use_sdl:
    # PE and Mach-O linkers also resolve references from graphics/font tables
    # that the ELF linker discards when linking the framebuffer preview.
    sources += sorted((gfx / "lgfx/utility").glob("lgfx_*.c"))
    sources += sorted((gfx / "lgfx/Fonts/efont").glob("lgfx_efont_*.c"))
objects = []
cc = os.environ.get("CC", "gcc" if os.name == "nt" else "cc")
cxx = os.environ.get("CXX", "g++" if os.name == "nt" else "c++")
for src in sources:
    obj = cache / (src.parent.name + "-" + src.stem + ".o")
    # Make-style dependencies include the actual font assets and M5GFX inlines.
    dep = obj.with_suffix(".d")
    deps = []
    if dep.exists():
        rule = dep.read_text(encoding="utf-8", errors="replace").replace("\\\n", " ").partition(":")[2]
        deps = [p.replace("\\ ", " ") for p in re.findall(r"(?:\\ |[^\s])+", rule)]
    if not obj.exists() or not deps or any(not Path(p).exists() or Path(p).stat().st_mtime > obj.stat().st_mtime for p in deps):
        flags = [] if src.suffix == ".c" else ["-std=c++17"]
        subprocess.run([cc if src.suffix == ".c" else cxx, *flags, "-O2", "-ffunction-sections", "-fdata-sections",
                        *cflags, "-I", str(gfx), "-I", str(ui), "-MT", "object", "-MMD", "-MF", str(dep),
                        "-c", str(src), "-o", str(obj)], check=True)
    objects.append(obj)
exe = cache / ("render.exe" if os.name == "nt" else "render")
if not exe.exists() or any(p.stat().st_mtime > exe.stat().st_mtime for p in objects):
    subprocess.run([cxx, linker, *objects, *libs, "-o", exe], check=True)
screens = ["unpaired", "clock", "countdown", "overtime", "locked", "long-time",
           "settings", "pairing", "timer", "duration", "deadline", "clock-edit", "forget", "error",
           "warning", "unpaired-timer"]
subprocess.run([exe], cwd=build, check=True)


def chunk(label, data):
    return struct.pack(">I", len(data)) + label + data + struct.pack(">I", zlib.crc32(label + data))


# Assemble the actual 466 px RGB sprites, masking the square framebuffer corners.
cols = 4
width, height = cols * 466, ((len(screens) + cols - 1) // cols) * 466
rows = [bytearray(b"\x22\x26\x28" * width) for _ in range(height)]
for i, stem in enumerate(screens):
    data = (build / (stem + ".ppm")).read_bytes().split(b"\n", 3)[3]
    assert len(data) == 466*466*3
    for y in range(466):
        dx = int(max(0, 233**2 - (y-233)**2)**0.5)
        left, right = 233-dx, min(466, 234+dx)
        x = (i%cols)*466
        rows[(i//cols)*466+y][3*(x+left):3*(x+right)] = data[3*(466*y+left):3*(466*y+right)]
header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
(build / "ui-preview.png").write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
    chunk(b"IDAT", zlib.compress(b"".join(b"\0"+r for r in rows))) + chunk(b"IEND", b""))
print(f"{len(screens)} screens: {build / 'ui-preview.png'}")
