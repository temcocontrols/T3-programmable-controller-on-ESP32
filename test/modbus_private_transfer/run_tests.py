#!/usr/bin/env python3
"""Compile the Modbus private-transfer path and run its bounds tests.

Usage: python3 test/modbus_private_transfer/run_tests.py
"""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
BUILD = ROOT / "build" / "modbus_private_transfer"


def extract_function(text, signature, end_markers):
    start = text.find(signature)
    if start < 0:
        raise SystemExit("missing " + signature)
    # Keep the signature line's preceding newline context by starting at the signature.
    brace = text.find("{", start)
    if brace < 0:
        raise SystemExit("missing body for " + signature)
    depth = 0
    i = brace
    while i < len(text):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[start:i + 1] + "\n"
        i += 1
    raise SystemExit("unclosed " + signature)


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    stubs = HERE / "stubs"
    for name, target in (
        ("monitor.h", ROOT / "temco_bacnet/private/MONITOR.H"),
        ("bac_point.h", ROOT / "temco_bacnet/private/bac_point.H"),
    ):
        link = BUILD / name
        if link.exists() or link.is_symlink():
            link.unlink()
        link.symlink_to(target)
    define_link = BUILD / "firmware_define.h"
    if define_link.exists() or define_link.is_symlink():
        define_link.unlink()
    define_link.symlink_to(ROOT / "main/define.h")

    modbus = (ROOT / "main/modbus.c").read_text(errors="replace")
    crc_start = modbus.find("U8_T const auchCRCHi[256]")
    crc_end = modbus.find("static void setup_reg_data()")
    check = extract_function(modbus, "bool checkdata(", None)
    if crc_start < 0 or crc_end < 0:
        raise SystemExit("could not slice CRC from main/modbus.c")
    (BUILD / "generated_crc_checkdata.c").write_text(
        modbus[crc_start:crc_end] + "\n" + check
    )

    uart0 = extract_function(modbus, "void uart0_rx_task(", None)
    uart2 = extract_function(modbus, "void uart2_rx_task(", None)
    (BUILD / "generated_uart_tasks.c").write_text(uart0 + "\n" + uart2 + "\n")

    user = (ROOT / "temco_bacnet/private/user_data.c").read_text(errors="replace")
    (BUILD / "generated_put_io_buf.c").write_text(
        extract_function(user, "Str_points_ptr put_io_buf(", None)
    )

    includes = [
        "-I", str(BUILD),
        "-I", str(stubs),
        "-I", str(ROOT / "temco_bacnet/include"),
        "-I", str(ROOT / "temco_bacnet/private"),
        "-I", str(ROOT / "main"),
    ]
    flags = [
        "gcc", "-std=c11", "-g", "-O0", "-fno-omit-frame-pointer",
        "-ffunction-sections", "-fdata-sections",
        "-fsanitize=address", "-fno-sanitize-recover=address",
        "-Wno-all", "-Wno-error",
    ]
    objects = []
    units = [
        (ROOT / "temco_bacnet/private/ptransfer.c", BUILD / "ptransfer.o"),
        (HERE / "firmware_globals.c", BUILD / "firmware_globals.o"),
        (HERE / "link_stubs.c", BUILD / "link_stubs.o"),
        (HERE / "serial_harness.c", BUILD / "serial_harness.o"),
        (HERE / "test_oob.c", BUILD / "test_oob.o"),
    ]
    for src, obj in units:
        objects.append(obj)
        cmd = flags + ["-c", str(src)] + includes + ["-o", str(obj)]
        print("compile", src.name)
        subprocess.run(cmd, check=True, cwd=ROOT)

    exe = BUILD / "test_oob"
    link = flags + [str(o) for o in objects] + [
        "-o", str(exe), "-Wl,--gc-sections",
    ]
    print("link", exe.name)
    subprocess.run(link, check=True, cwd=ROOT)
    env = os.environ.copy()
    env["ASAN_OPTIONS"] = "detect_leaks=0:halt_on_error=1:abort_on_error=1"
    print("run", exe.name)
    result = subprocess.run([str(exe)], cwd=ROOT, env=env)
    return result.returncode


if __name__ == "__main__":
    sys.exit(main())
