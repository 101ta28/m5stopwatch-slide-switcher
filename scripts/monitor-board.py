"""Read C152 USB serial diagnostics at 115200 baud."""
import argparse
from board import cli_path, run

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("port")
args = parser.parse_args()
run(cli_path(), "monitor", "--port", args.port, "--config", "baudrate=115200")
