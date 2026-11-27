"""Install the pinned SDK and build, verify or upload the C152 firmware."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
IMAGE = BUILD / "firmware"
INDEX = "https://static-cdn.m5stack.com/resource/arduino/package_m5stack_index.json"
FQBN = "m5stack:esp32:m5stack_stopwatch"
SKETCH = "StopWatchPresenter"
PINS = [("m5stack:esp32", "3.3.7"), ("M5GFX", "0.3.0"), ("M5Unified", "0.2.28")]


def run(*args):
    subprocess.run(args, cwd=ROOT, check=True)


def cli_path():
    for key in ("data", "user", "downloads"):
        os.environ["ARDUINO_DIRECTORIES_" + key.upper()] = str(ROOT / ".arduino" / key)
    cli = shutil.which(os.environ.get("ARDUINO_CLI", "arduino-cli"))
    if not cli:
        raise SystemExit("arduino-cli を PATH または ARDUINO_CLI に指定してください。")
    return cli


def inventory(cli):
    versions = []
    for args in (["version"], ["core", "list"], ["lib", "list"]):
        versions.append(subprocess.check_output([cli, *args]).decode("utf-8"))
    return "\n".join(versions) + f"\nFQBN={FQBN}\nbackend=NimBLE (ESP-IDF)\n"


def missing_versions(report):
    installed = {tuple(line.split()[:2]) for line in report.splitlines()}
    return [f"{name}@{version}" for name, version in PINS if (name, version) not in installed]


def build(cli, clean):
    BUILD.mkdir(exist_ok=True)
    report = inventory(cli)
    (BUILD / "versions.txt").write_text(report, encoding="utf-8")
    missing = missing_versions(report)
    if missing:
        raise SystemExit(f"{', '.join(missing)} が必要です。setup を実行してください。")
    flags = ["--clean"] if clean else []
    command = [cli, "compile", *flags, "--fqbn", FQBN, "--warnings", "all",
               "--build-property", "compiler.c.elf.extra_flags=-Wl,--wrap=esp_partition_erase_range,--wrap=nvs_open",
               "--build-path", BUILD / "arduino", "--output-dir", IMAGE, SKETCH]
    with (BUILD / "board-build.log").open("wb") as log, subprocess.Popen(
        command, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT
    ) as process:
        for line in process.stdout:
            log.write(line)
            sys.stdout.buffer.write(line)
            sys.stdout.buffer.flush()
        if process.wait():
            raise SystemExit(process.returncode)
    run(sys.executable, "scripts/verify-firmware.py")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("setup")
    commands.add_parser("build").add_argument("--clean", action="store_true")
    commands.add_parser("ports")
    commands.add_parser("upload").add_argument("port")
    args = parser.parse_args()
    cli = cli_path()
    if args.command == "setup":
        if (ROOT / ".arduino/data/package_index.json").exists() and not missing_versions(inventory(cli)):
            print("指定版のボードとライブラリは導入済みです。")
            return
        run(cli, "core", "update-index", "--additional-urls", INDEX)
        run(cli, "core", "install", "m5stack:esp32@3.3.7", "--additional-urls", INDEX)
        run(cli, "lib", "install", "--no-deps", "M5GFX@0.3.0", "M5Unified@0.2.28")
    elif args.command == "build":
        build(cli, args.clean)
    elif args.command == "ports":
        run(cli, "board", "list")
    else:
        missing = missing_versions(inventory(cli))
        if missing:
            raise SystemExit(f"書き込み環境の版を確認してください: {', '.join(missing)}")
        run(sys.executable, "scripts/verify-firmware.py")
        run(cli, "upload", "--fqbn", FQBN, "--board-options", "EraseFlash=none",
            "--protocol", "serial", "--port", args.port,
            "--input-dir", IMAGE, SKETCH)


if __name__ == "__main__":
    main()
