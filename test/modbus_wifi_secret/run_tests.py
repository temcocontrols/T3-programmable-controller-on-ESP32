"""Compile the firmware Modbus handlers and run the passphrase checks.

The checks fail while an unauthenticated client can read or replace the
station Wi-Fi passphrase. They pass once that stops.

Usage: python3 test/modbus_wifi_secret/run_tests.py
"""
import os
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[2]
stubs = root / "test/modbus_wifi_secret/stubs"
build = root / "build/modbus_wifi_secret"
build.mkdir(parents=True, exist_ok=True)
includes = [
    "-I", str(stubs),
    "-I", str(root / "main"),
    "-I", str(root / "temco_bacnet/include"),
    "-I", str(root / "temco_IO_control/include"),
]
common = ["gcc", "-std=c11", "-DESP_PLATFORM", "-ffunction-sections", "-fdata-sections",
          "-include", "stdlib.h", "-Wno-all"]
subprocess.run(common + ["-c", *includes, str(root / "main/modbus.c"),
                         "-o", str(build / "modbus.o")], check=True)
subprocess.run(common + ["-c", *includes, str(root / "main/tcp_server.c"),
                         "-o", str(build / "tcp_server.o")], check=True)
subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Wno-unused-parameter", "-c",
                *includes, str(root / "test/modbus_wifi_secret/test_modbus_wifi_secret.c"),
                "-o", str(build / "test.o")], check=True)
subprocess.run(["gcc", "-std=c11", "-Wno-all", "-c",
                str(root / "test/modbus_wifi_secret/host_symbols.c"),
                "-o", str(build / "host_symbols.o")], check=True)
exe = build / "test_modbus_wifi_secret"
subprocess.run(["gcc", "-Wl,--gc-sections", "-Wl,--wrap=send", "-o", str(exe),
                str(build / "test.o"), str(build / "modbus.o"),
                str(build / "tcp_server.o"), str(build / "host_symbols.o")], check=True)
result = subprocess.run([str(exe)])
sys.exit(result.returncode)
