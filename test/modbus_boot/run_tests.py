"""Compile the controller's Modbus handlers and run the boot-rollback checks.

Usage: python3 test/modbus_boot/run_tests.py

The checks exit non-zero while an unauthenticated Modbus peer can still
select the factory image or restart the running application.
"""
import os
import subprocess
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[2]
stub = root / "test/modbus_boot/stubs"
build = root / "build/modbus_boot_tests"
alias = build / "aliases"
build.mkdir(parents=True, exist_ok=True)
alias.mkdir(parents=True, exist_ok=True)

# Linux is case-sensitive; several project headers are included in lowercase.
for base in (root / "main", root / "temco_bacnet/include", root / "temco_bacnet/private", root / "temco_IO_control/include"):
    if not base.exists():
        continue
    for dirpath, _dirs, files in os.walk(base):
        for name in files:
            if not name.lower().endswith((".h", ".hpp")):
                continue
            if name == name.lower():
                continue
            dest = alias / name.lower()
            if not dest.exists():
                dest.symlink_to(Path(dirpath) / name)

includes = [
    "-I", str(alias),
    "-I", str(stub),
    "-I", str(root / "main"),
    "-I", str(root / "temco_bacnet/include"),
    "-I", str(root / "temco_bacnet/private"),
    "-I", str(root / "temco_IO_control/include"),
]
flags = [
    "-std=c11", "-w", "-g", "-O0",
    "-DHOST_TEST", "-DESP_PLATFORM", "-DCONFIG_EXAMPLE_IPV4", "-DCONFIG_EXAMPLE_PORT=502",
    "-include", str(stub / "freertos/FreeRTOS.h"),
]
sources = [
    root / "main/tcp_server.c",
    root / "main/modbus.c",
    root / "test/modbus_boot/boot_model.c",
    root / "test/modbus_boot/esp_rom_crc.c",
    root / "test/modbus_boot/test_unauth_factory_boot.c",
]
objects = []
for src in sources:
    obj = build / (src.stem + ".o")
    cmd = ["gcc", *flags, *includes, "-c", str(src), "-o", str(obj)]
    subprocess.run(cmd, check=True)
    objects.append(obj)

exe = build / "test_unauth_factory_boot"
link = ["gcc", "-g", *[str(o) for o in objects], "-o", str(exe)]
proc = subprocess.run(link, capture_output=True, text=True)
if proc.returncode != 0:
    missing = []
    for line in (proc.stderr + proc.stdout).splitlines():
        if "undefined reference to" in line:
            name = line.split("undefined reference to", 1)[1].strip().strip("`'")
            if name not in missing:
                missing.append(name)
    if not missing or "multiple definition" in proc.stderr:
        sys.stderr.write(proc.stderr)
        sys.exit(proc.returncode)
    stub_c = build / "link_stubs.c"
    lines = ["/* Symbols referenced by unused handlers. Not called on the boot path. */"]
    for name in missing:
        lines.append(f"int {name}() {{ return 0; }}")
    stub_c.write_text("\n".join(lines) + "\n")
    stub_o = build / "link_stubs.o"
    subprocess.run(["gcc", "-std=c11", "-c", str(stub_c), "-o", str(stub_o)], check=True)
    subprocess.run(link + [str(stub_o)], check=True)

raise SystemExit(subprocess.run([str(exe)]).returncode)
