"""Compile station setup and the Modbus read/write path, then run them.

The product sources are compiled unchanged. ESP-IDF and FreeRTOS calls that
the station setup makes before it copies credentials are satisfied by host
stand-ins. Usage:

    python3 test/wifi_station_credentials/run_tests.py
"""
import os
import re
import subprocess
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[2]
stubs = root / "test" / "wifi_station_credentials" / "stubs"
build = root / "build" / "wifi_station_credentials"
build.mkdir(parents=True, exist_ok=True)

includes = [
    "-I", str(stubs),
    "-I", str(root / "main"),
    "-I", str(root / "temco_bacnet" / "include"),
    "-I", str(root / "temco_bacnet" / "private"),
    "-I", str(root / "temco_IO_control" / "include"),
]
cflags = [
    "cc", "-std=c11", "-g", "-O0", "-ffunction-sections", "-fdata-sections",
    "-Wno-unused", "-Wno-pointer-sign", "-Wno-incompatible-pointer-types",
    "-Wno-int-conversion", "-Wno-pragma-pack", "-Wno-comment", "-Wno-macro-redefined",
    "-Dfar=", "-Dxdata=", "-Didata=", "-Dbdata=",
] + includes

sources = {
    "wifi": root / "main" / "wifi.c",
    "modbus": root / "main" / "modbus.c",
    "test": root / "test" / "wifi_station_credentials" / "test_station_credentials.c",
}
objects = []
for name, path in sources.items():
    obj = build / f"{name}.o"
    subprocess.run(cflags + ["-c", str(path), "-o", str(obj)], check=True)
    objects.append(obj)

libc = {
    "malloc", "free", "memcpy", "memset", "memcmp", "memmove",
    "printf", "fprintf", "puts", "abort", "strlen", "strcmp",
    "stdin", "stdout", "stderr",
}
defined = set()
undefined = set()
functions = set()
nm_line = re.compile(r"^(?:[0-9a-fA-F]+\s+)?([A-Za-z])\s+(\S+)$")
ident = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
for obj in objects:
    for line in subprocess.check_output(["nm", "-g", str(obj)], text=True, errors="replace").splitlines():
        match = nm_line.match(line.strip())
        if not match:
            continue
        kind, name = match.group(1), match.group(2)
        if kind == "U":
            undefined.add(name)
        elif kind not in {"U", "w", "v"}:
            defined.add(name)
    reloc = subprocess.check_output(["objdump", "-r", str(obj)], text=True, errors="replace")
    for line in reloc.splitlines():
        if "R_X86_64_PLT32" not in line:
            continue
        name = line.split()[-1].split("-")[0]
        functions.add(name)

missing = [name for name in sorted((undefined - defined) - libc) if ident.match(name)]
filler = build / "unresolved.c"
lines = ["#include <stdio.h>", "#include <stdlib.h>"]
for name in missing:
    if name in functions:
        lines.append(
            f'void {name}(void) {{ fprintf(stderr, "unexpected call {name}\\n"); abort(); }}'
        )
    else:
        lines.append(f"char {name}[256];")
filler.write_text("\n".join(lines) + "\n")
filler_obj = build / "unresolved.o"
subprocess.run(
    ["cc", "-std=c11", "-g", "-O0", "-ffunction-sections", "-fdata-sections", "-c", str(filler), "-o", str(filler_obj)],
    check=True,
)

exe = build / "station_cred_test"
link = subprocess.run(
    ["cc", "-Wl,--gc-sections", "-o", str(exe)] + [str(o) for o in objects] + [str(filler_obj)],
    capture_output=True, text=True,
)
if link.returncode != 0:
    sys.stderr.write(link.stderr)
    sys.exit(link.returncode)
raise SystemExit(subprocess.run([str(exe)]).returncode)
