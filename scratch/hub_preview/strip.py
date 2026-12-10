"""Stack the five HUB2 page shots into one delivery strip."""
import os
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
SHOTS = os.path.join(HERE, "shots")
W = 1180
CROP_H = 860            # each page shot is 1500x1400; keep the filled part
LABELS = [("dash", "1  DASHBOARD"), ("live", "2  LIVE DATA"),
          ("alarm", "3  ALARMS"), ("hist", "4  HISTORY"), ("cfg", "5  CONFIG")]

pages = []
for key, label in LABELS:
    im = Image.open(os.path.join(SHOTS, "ui-%s.png" % key)).convert("RGB")
    im = im.crop((0, 0, im.width, CROP_H))
    h = int(im.height * W / im.width)
    pages.append((label, im.resize((W, h), Image.LANCZOS)))

bar, pad = 40, 18
total_h = sum(p[1].height + bar + pad for p in pages) + pad
out = Image.new("RGB", (W + 2 * pad, total_h), (7, 12, 16))
d = ImageDraw.Draw(out)
y = pad
for label, im in pages:
    d.rectangle([pad, y, W + pad, y + bar], fill=(12, 22, 28))
    d.text((pad + 14, y + 12), label, fill=(34, 211, 238))
    y += bar
    out.paste(im, (pad, y))
    y += im.height + pad

path = os.path.join(HERE, "hub2-webui-strip.png")
out.save(path, optimize=True)
print(path, out.size, os.path.getsize(path), "bytes")
