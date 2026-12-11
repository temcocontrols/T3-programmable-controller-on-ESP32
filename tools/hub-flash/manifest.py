"""One artifact manifest per build (BF79).

Writes build/manifest-<git-sha>-<yyyyMMdd-HHmm>.json next to the build's
flasher_args.json, with every artifact, its address, size and sha256, plus the
git state and the partition table in use. The point is that a board in the field
can be told apart from a build on the disk by one file, without a debugger.

Usage:
    py -3 tools/hub-flash/manifest.py [build_dir]
"""

import hashlib
import json
import os
import subprocess
import sys
import time

ADDR = {
    "bootloader.bin": "0x0",
    "partition-table.bin": "0x8000",
    "ota_data_initial.bin": "0x19000",
}


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def git(repo, *args):
    try:
        return subprocess.check_output(
            ["git", "-C", repo, *args], text=True, stderr=subprocess.DEVNULL
        ).strip()
    except Exception:
        return ""


def main():
    repo = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    build_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(repo, "build")
    build_dir = os.path.abspath(build_dir)

    flasher = os.path.join(build_dir, "flasher_args.json")
    entries = []
    if os.path.exists(flasher):
        with open(flasher) as f:
            fa = json.load(f)
        for addr, name in fa.get("flash_files", {}).items():
            entries.append((addr, name))
    else:
        for name, addr in ADDR.items():
            entries.append((addr, name))
        # The app offset comes from the partition build, not from a guess.
        pt = os.path.join(build_dir, "partition_table", "partition-table.bin")
        if os.path.exists(pt):
            entries.append(("from_table", "temco_app.bin"))

    sha = git(repo, "rev-parse", "--short", "HEAD")
    branch = git(repo, "rev-parse", "--abbrev-ref", "HEAD")
    dirty = bool(git(repo, "status", "--porcelain", "--untracked-files=no"))

    files = []
    total = 0
    for addr, name in entries:
        path = os.path.join(build_dir, name)
        if not os.path.exists(path):
            continue
        size = os.path.getsize(path)
        total += size
        files.append(
            {
                "name": name,
                "offset": addr,
                "bytes": size,
                "sha256": sha256(path),
            }
        )

    out = {
        "board": "T3 HUB2, ESP32-S3-WROOM-2, 32 MB",
        "git": {"sha": sha, "branch": branch, "dirty": dirty},
        "built_at": time.strftime("%Y-%m-%d %H:%M:%S"),
        "build_dir": build_dir,
        "partition_table": os.path.basename(
            (json.load(open(flasher)).get("extra_esptool_args", {}) or {}).get("partition_table", "")
        )
        or "see sdkconfig CONFIG_PARTITION_TABLE_CUSTOM_FILENAME",
        "files": files,
        "total_bytes": total,
    }

    name = "manifest-%s-%s.json" % (sha or "nogit", time.strftime("%Y%m%d-%H%M"))
    path = os.path.join(build_dir, name)
    with open(path, "w") as f:
        json.dump(out, f, indent=2)
    print(path)
    for fl in files:
        print("  %-10s %-24s %9d B  %s" % (fl["offset"], fl["name"], fl["bytes"], fl["sha256"][:16]))
    print("  total %d B" % total)


if __name__ == "__main__":
    main()
