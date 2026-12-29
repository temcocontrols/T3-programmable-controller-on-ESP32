"""Compile the BACnet private-transfer handler and run the read-bounds tests.

The binary is built with AddressSanitizer. The oversized reads must not
write past the response buffer. These tests fail until that copy is bounded.

Usage: python3 test/bacnet_ptransfer/run_tests.py
"""
import os
import subprocess
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[2]
build = root / "build" / "bacnet_ptransfer_tests"
build.mkdir(parents=True, exist_ok=True)
stubs = build / "case_stubs"
stubs.mkdir(parents=True, exist_ok=True)
private = root / "temco_bacnet" / "private"
(stubs / "bac_point.h").unlink(missing_ok=True)
(stubs / "monitor.h").unlink(missing_ok=True)
(stubs / "bac_point.h").symlink_to(private / "bac_point.H")
(stubs / "monitor.h").symlink_to(private / "MONITOR.H")

sources = [
    root / "test/bacnet_ptransfer/test_private_transfer_read.c",
    root / "test/bacnet_ptransfer/host_objects.c",
    root / "test/bacnet_ptransfer/host_stubs.c",
    root / "temco_bacnet/private/ptransfer.c",
    root / "temco_bacnet/src/bacdcode.c",
    root / "temco_bacnet/src/bacint.c",
    root / "temco_bacnet/src/bacreal.c",
    root / "temco_bacnet/src/datetime.c",
    root / "temco_bacnet/src/bacstr.c",
    root / "temco_bacnet/src/bacapp.c",
    root / "temco_bacnet/src/apdu.c",
    root / "temco_bacnet/src/npdu.c",
    root / "temco_bacnet/src/h_npdu.c",
]
executable = build / "test_private_transfer_read"
cmd = [
    os.environ.get("CC", "gcc"),
    "-std=c11",
    "-g",
    "-O0",
    "-fsanitize=address",
    "-fno-omit-frame-pointer",
    "-fno-common",
    "-Wno-all",
    "-I", str(root / "test/bacnet_ptransfer/stubs"),
    "-I", str(stubs),
    "-I", str(root / "temco_bacnet/include"),
    "-I", str(root / "temco_bacnet/private"),
    "-o", str(executable),
] + [str(path) for path in sources]
print(" ".join(cmd), flush=True)
subprocess.run(cmd, check=True, cwd=root)
env = os.environ.copy()
env["ASAN_OPTIONS"] = "halt_on_error=1:detect_leaks=0:abort_on_error=1"
cases = sys.argv[1:] or ["user", "program", "shared", "modbus", "fitting"]
status = 0
for case in cases:
    print(f"--- {case}", flush=True)
    result = subprocess.run([str(executable), case], cwd=root, env=env)
    if result.returncode != 0:
        status = result.returncode
raise SystemExit(status)
