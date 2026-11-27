"""Check verified exports and reject altered copies, without a serial device."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
FIRMWARE = ROOT / "build/firmware"
STEM = "StopWatchPresenter.ino"
# Run the same main() used before upload. Only the export directory changes.
CHECK = """import runpy, sys
from pathlib import Path
main = runpy.run_path('scripts/verify-firmware.py')['main']
main.__globals__['FIRMWARE'] = Path(sys.argv[1])
main()
"""


def check(directory, expected=None):
    result = subprocess.run([sys.executable, "-c", CHECK, str(directory)], cwd=ROOT,
                            capture_output=True, text=True)
    if expected is None:
        assert result.returncode == 0, result.stderr
    elif result.returncode == 0 or expected not in result.stderr:
        raise RuntimeError(f"expected rejection for {expected}: {result.stderr}")


def main():
    with tempfile.TemporaryDirectory() as temporary:
        target = Path(temporary)
        for source in FIRMWARE.glob("*.bin"):
            shutil.copyfile(source, target / source.name)
        check(target)
        for suffix, offset, reason in [
            (".partitions.bin", 6*32+16, "partition MD5 mismatch"),
            (".merged.bin", 0xE000, "wrong placement"),
            (".bin", 256, "wrong placement"),
            (".merged.bin", 0xC10000, "NVS image is not blank"),
        ]:
            path = target / (STEM + suffix)
            with path.open("r+b") as output:
                output.seek(offset)
                byte = output.read(1)[0]
                output.seek(offset)
                output.write(bytes([byte ^ 1]))
            check(target, reason)
            shutil.copyfile(FIRMWARE / path.name, path)
            print(f"rejected altered {suffix} at {offset:#x}")
    print("Firmware export and four rejection cases passed")


if __name__ == "__main__":
    main()
