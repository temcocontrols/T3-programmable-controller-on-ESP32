#!/usr/bin/env python3
"""Both-paths check for feature 1 (PLC point model).

Reads one Modbus register block from a device twice: once while the hub HTTP
surface is idle, and once while history requests run against it. The two reads
must return the same values, with no timeout and no Modbus exception.

Usage:
    python check_plc_point_model.py --ip 192.168.0.194 --unit 1
    python check_plc_point_model.py --ip 192.168.0.194 --unit 1 \
        --api http://192.168.0.194 --point AI1 --seconds 20

Exit code 0 means the check passed.
"""

import argparse
import socket
import struct
import sys
import threading
import time
import urllib.request

stop = threading.Event()
errors = []
hits = [0]


def read_block(ip, unit, start, count, timeout=4.0):
    pdu = struct.pack(">BHH", 3, start, count)
    mbap = struct.pack(">HHHB", 1, 0, len(pdu) + 1, unit)
    sock = socket.socket()
    sock.settimeout(timeout)
    try:
        sock.connect((ip, 502))
        sock.sendall(mbap + pdu)
        data = sock.recv(2048)
    finally:
        sock.close()
    if len(data) < 9:
        raise RuntimeError("short response: %s" % data.hex())
    if data[7] & 0x80:
        raise RuntimeError("modbus exception %d" % data[8])
    n = data[8] // 2
    return list(struct.unpack(">" + "H" * n, data[9:9 + 2 * n]))


def history_worker(api, point, seconds):
    now = int(time.time())
    url = "%s/api/v1/query_range?point=%s&from=%d&to=%d" % (
        api.rstrip("/"), point, now - seconds, now)
    while not stop.is_set():
        try:
            with urllib.request.urlopen(url, timeout=10) as resp:
                resp.read()
                hits[0] += 1
        except Exception as exc:  # noqa: BLE001 - reported, not raised
            errors.append(str(exc))
        time.sleep(0.2)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ip", required=True)
    ap.add_argument("--unit", type=int, default=1)
    ap.add_argument("--start", type=int, default=0)
    ap.add_argument("--count", type=int, default=16)
    ap.add_argument("--api", default=None, help="hub base url, for example http://192.168.0.194")
    ap.add_argument("--point", default="AI1")
    ap.add_argument("--seconds", type=int, default=15)
    args = ap.parse_args()

    idle = read_block(args.ip, args.unit, args.start, args.count)
    print("idle  :", idle)

    threads = []
    if args.api:
        for _ in range(3):
            th = threading.Thread(
                target=history_worker, args=(args.api, args.point, args.seconds), daemon=True)
            th.start()
            threads.append(th)

    busy_reads = []
    deadline = time.time() + args.seconds
    while time.time() < deadline:
        busy_reads.append(read_block(args.ip, args.unit, args.start, args.count))
        time.sleep(0.5)
    stop.set()

    mismatched = [r for r in busy_reads if r != idle]
    print("busy  :", len(busy_reads), "reads,", len(mismatched), "mismatched")
    if args.api:
        print("api   :", hits[0], "history requests,", len(errors), "errors")
        if errors:
            print("first error:", errors[0])

    ok = not mismatched and not errors
    print("result:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
