#!/usr/bin/env python3
"""Check the actual flash image against the sketch's partition table.

M5Stack Arduino 3.3.7 uploads OTA data at 0xe000 and the app at 0x10000,
even when a custom CSV relocates those partitions. Catch that before upload.
"""
import csv
import hashlib
import json
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build" / "arduino"
FIRMWARE = ROOT / "build" / "firmware"
STEM = "StopWatchPresenter.ino"


def require(condition, message):
    if not condition:
        raise SystemExit(f"Firmware check failed: {message}")


def main():
    expected = {}
    types = {"ota": (1, 0), "ota_0": (0, 16), "ota_1": (0, 17),
             "nvs": (1, 2), "spiffs": (1, 0x82), "coredump": (1, 3)}
    expected_types = {}
    sketch = ROOT / "StopWatchPresenter"
    source = sketch / "partitions.csv"
    for row in csv.reader(source.read_text(encoding="utf-8").splitlines()):
        if not row or row[0].lstrip().startswith("#"):
            continue
        name, kind, subtype, offset, size, flags = (cell.strip() for cell in row)
        require(name not in expected and not flags, f"invalid CSV row {name}")
        expected_types[name] = types[subtype]
        require(kind == ("data" if types[subtype][0] else "app"), f"wrong CSV type {name}")
        expected[name] = (int(offset, 0), int(size, 0))
    raw_table = (FIRMWARE / f"{STEM}.partitions.bin").read_bytes()
    actual = {}
    verified_digest = False
    for position in range(0, len(raw_table), 32):
        magic, kind, subtype, offset, size, label, flags = struct.unpack_from(
            "<HBBII16sI", raw_table, position
        )
        if magic == 0xebeb:
            digest = hashlib.md5(raw_table[:position]).digest()
            require(digest == raw_table[position+16:position+32], "partition MD5 mismatch")
            verified_digest = True
            require(all(b == 255 for b in raw_table[position+32:]), "unexpected table suffix")
            break
        require(magic == 0x50aa, "invalid partition entry")
        name = label.split(b"\0", 1)[0].decode("ascii")
        require(name not in actual, f"duplicate partition {name}")
        require(expected_types.get(name) == (kind, subtype) and flags == 0, f"incorrect type or flags for {name}")
        actual[name] = (offset, size)
        require(offset % 4096 == 0 and size % 4096 == 0, f"unaligned {name}")
        if kind == 0:
            require(offset % 65536 == 0, f"unaligned application {name}")
        if name == "nvs":
            require((kind, subtype) == (1, 2), "nvs has the wrong partition type")
    require(verified_digest and actual == expected, "generated partition table differs from source CSV")
    require(actual["app0"][0] == 0x10000, "app0 differs from Arduino's upload address")
    require(actual["otadata"][0] == 0xE000, "OTA data differs from Arduino's upload address")
    require(actual["nvs"] == (0xc10000, 0x15000), "expected existing 84 KiB NVS")
    previous_end = 0x9000  # End of the partition-table sector.
    for name, (offset, size) in sorted(actual.items(), key=lambda item: item[1][0]):
        require(offset >= previous_end, f"overlapping partition {name}")
        previous_end = offset + size
    require(previous_end == 16 * 1024 * 1024, "partition layout must end at 16 MiB")

    image = (FIRMWARE / f"{STEM}.merged.bin").read_bytes()
    require(len(image) == 16 * 1024 * 1024, "merged image must be 16 MiB")
    files = [
        (0, FIRMWARE / f"{STEM}.bootloader.bin"),
        (0x8000, FIRMWARE / f"{STEM}.partitions.bin"),
        (actual["app0"][0], FIRMWARE / f"{STEM}.bin"),
    ]
    options = json.loads((BUILD / "build.options.json").read_bytes())
    require(options["fqbn"].split(":")[:3] == ["m5stack", "esp32", "m5stack_stopwatch"], "wrong target")
    for symbol in ("esp_partition_erase_range", "nvs_open"):
        require("--wrap="+symbol in options["customBuildProperties"], "missing NVS protection")
    commands = json.loads((BUILD / "compile_commands.json").read_bytes())
    app_unit = next(unit for unit in commands if Path(unit["file"]).name == "Device.cpp")
    args = json.dumps(app_unit, ensure_ascii=False).replace("\\\\", "/")
    require("qio_opi" in args and "BOARD_HAS_PSRAM" in args, "expected OPI PSRAM build")
    flash_args = (BUILD / "flash_args").read_text().splitlines()
    require("--flash-size 16MB" in flash_args[0], "wrong flash size")
    require([line.split() for line in flash_args[1:] if line.strip()] == [
        ["0x0", f"{STEM}.bootloader.bin"], ["0x8000", f"{STEM}.partitions.bin"],
        ["0xe000", "boot_app0.bin"], ["0x10000", f"{STEM}.bin"]], "unexpected flash arguments")
    # The actual upload recipe takes OTA data directly from runtime.platform.path.
    platform = ROOT / ".arduino/data/packages/m5stack/hardware/esp32/3.3.7"
    ota = platform / "tools/partitions/boot_app0.bin"
    require(ota.is_file(), "boot_app0.bin not found in the pinned upload platform")
    require(ota.stat().st_size == actual["otadata"][1], "wrong size of boot_app0.bin")
    files.append((actual["otadata"][0], ota))
    expected_image = bytearray(b"\xff") * len(image)
    for offset, path in files:
        data = path.read_bytes()
        require(bool(data), f"empty image {path.name}")
        require(image[offset:offset + len(data)] == data, f"wrong placement of {path.name}")
        expected_image[offset:offset + len(data)] = data
        if path.parent == FIRMWARE:
            require((BUILD / path.name).read_bytes() == data, f"export differs from build: {path.name}")
    require((FIRMWARE / f"{STEM}.bin").stat().st_size <= min(3145728, actual["app0"][1]),
            "app exceeds C152 Arduino limit or app partition")
    offset, size = actual["nvs"]
    require(all(byte == 0xFF for byte in image[offset:offset + size]), "initial NVS image is not blank")
    require(image == expected_image, "unexpected data outside the four upload regions")
    print("Firmware check passed: app/OTA upload offsets, partition table, merged image, 84 KiB NVS")


if __name__ == "__main__":
    main()
