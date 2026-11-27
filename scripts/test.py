"""Build the portable firmware units and exercise UT-01 through UT-30."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pages-only", action="store_true")
    args = parser.parse_args()
    os.chdir(ROOT)
    compiler = os.environ.get("CXX", "g++" if os.name == "nt" else "c++")
    if os.name == "nt" and not shutil.which(compiler) and "CXX" not in os.environ and shutil.which("wsl"):
        return subprocess.call(["wsl", "--cd", str(ROOT), "--", "python3", "scripts/test.py", *sys.argv[1:]])
    build = ROOT / "build"
    build.mkdir(exist_ok=True)
    binary = build / ("presenter-tests.exe" if os.name == "nt" else "presenter-tests")
    src = ROOT / "StopWatchPresenter/src"
    flags = ["-std=c++17", "-Wall", "-Wextra", "-Wpedantic", "-Werror", "-g", "-O1"]
    if os.name != "nt":
        flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
    units = ["Timing", "Input", "Link", "PresenterApp", "PresenterUi"]
    subprocess.run([compiler, *flags, "-I", src, "tests/test.cpp",
                    *(src / (unit + ".cpp") for unit in units), "-o", binary], check=True)
    return subprocess.call([binary, "20" if args.pages_only else "30"])


if __name__ == "__main__":
    sys.exit(main())
