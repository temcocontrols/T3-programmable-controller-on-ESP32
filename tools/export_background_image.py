#!/usr/bin/env python3
"""Turn ui_img_background.c (RGB565) into DefaultImages/background.json and
add bg_image to every DefaultScreens file."""
import base64
import json
import re
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "main" / "TemcoScreen" / "ui_img_background.c"
IMG_DIR = ROOT / "components" / "temco_dynamic_display" / "DefaultImages"
SCR_DIR = ROOT / "components" / "temco_dynamic_display" / "DefaultScreens"
W, H = 480, 320


def png_chunk(tag: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + tag + data + struct.pack(
        ">I", zlib.crc32(tag + data) & 0xFFFFFFFF
    )


def write_png(path: Path, width: int, height: int, rgb: bytes) -> int:
    raw_lines = b""
    stride = width * 3
    for y in range(height):
        raw_lines += b"\x00" + rgb[y * stride : (y + 1) * stride]
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    png = (
        b"\x89PNG\r\n\x1a\n"
        + png_chunk(b"IHDR", ihdr)
        + png_chunk(b"IDAT", zlib.compress(raw_lines, 9))
        + png_chunk(b"IEND", b"")
    )
    path.write_bytes(png)
    return len(png)


def main() -> None:
    text = SRC.read_text(encoding="utf-8", errors="ignore")
    m = re.search(r"ui_img_background_map\[\]\s*=\s*\{(.*?)\}", text, re.S)
    if not m:
        raise SystemExit("array not found")
    hexes = re.findall(r"0x([0-9a-fA-F]{1,2})", m.group(1))
    raw = bytes(int(h, 16) for h in hexes)
    need = W * H * 2
    print("raw bytes", len(raw), "need", need)
    raw = raw[:need]
    rgb = bytearray(W * H * 3)
    for i in range(W * H):
        p = raw[i * 2] | (raw[i * 2 + 1] << 8)
        r = ((p >> 11) & 0x1F) * 255 // 31
        g = ((p >> 5) & 0x3F) * 255 // 63
        b = (p & 0x1F) * 255 // 31
        rgb[i * 3 : i * 3 + 3] = bytes((r, g, b))

    IMG_DIR.mkdir(parents=True, exist_ok=True)
    png_path = IMG_DIR / "background.png"
    png_len = write_png(png_path, W, H, bytes(rgb))
    print("png bytes", png_len)
    b64 = base64.b64encode(png_path.read_bytes()).decode("ascii")
    png_path.unlink(missing_ok=True)
    obj = {
        "name": "background",
        "width": W,
        "height": H,
        "color_format": "NATIVE",
        "png_base64": b64,
        "data_base64": b64,
        "image": "data:image/png;base64," + b64,
    }
    json_path = IMG_DIR / "background.json"
    json_path.write_text(json.dumps(obj, indent=2), encoding="utf-8")
    print("json bytes", json_path.stat().st_size)

    needle = '  "bg_color": "#000000",\n'
    insert = needle + '  "bg_image": "background",\n'
    for p in sorted(SCR_DIR.glob("*.json")):
        t = p.read_text(encoding="utf-8")
        if '"bg_image"' in t:
            print("skip", p.name)
            continue
        if needle not in t:
            print("NO PATCH", p.name)
            continue
        p.write_text(t.replace(needle, insert, 1), encoding="utf-8")
        print("patched", p.name)


if __name__ == "__main__":
    main()
