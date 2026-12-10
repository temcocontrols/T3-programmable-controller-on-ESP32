from PIL import Image, ImageDraw, ImageFont
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
FULL = len(sys.argv) > 1 and sys.argv[1] == "full"
W, H = (1600, 1000) if FULL else (768, 480)          # per panel
PAD, GAP, LAB = (22, 24, 38) if FULL else (14, 16, 26)

rows = [("dash", "DASHBOARD"), ("live", "LIVE DATA"), ("alarms", "ALARMS")]

def font(sz, bold=False):
    p = r"C:\Windows\Fonts\consolab.ttf" if bold else r"C:\Windows\Fonts\consola.ttf"
    return ImageFont.truetype(p, sz)

f_lab, f_head, f_sub = (font(24, True), font(34, True), font(19)) if FULL else (font(15, True), font(22, True), font(13))

total_w = PAD * 3 + W * 2 + GAP
total_h = (110 if FULL else 74) + len(rows) * (LAB + H + PAD) + 8
img = Image.new("RGB", (total_w, total_h), (7, 12, 16))
d = ImageDraw.Draw(img)

hy = 22 if FULL else 16
d.text((PAD, hy), "TEMCO HUB  -  CM4 vendor UI  vs  HUB implementation", font=f_head, fill=(216, 230, 238))
d.text((PAD, hy + (46 if FULL else 28)), "left: CM4 image on 192.168.0.3:18080 (AQue Byte)   right: HUB new hub app page from the build - device still boots its old slot",
       font=f_sub, fill=(110, 150, 168))

y = 110 if FULL else 74
for key, title in rows:
    c = Image.open(os.path.join(HERE, f"cm4-{key}.png")).convert("RGB").resize((W, H))
    h = Image.open(os.path.join(HERE, f"hub-{key}.png")).convert("RGB").resize((W, H))
    lx = PAD
    rx = PAD * 2 + W + GAP
    d.text((lx, y), "CM4  /  192.168.0.3  /  " + title, font=f_lab, fill=(56, 224, 138))
    d.text((rx, y), "HUB  /  192.168.0.191  /  " + title, font=f_lab, fill=(34, 211, 238))
    img.paste(c, (lx, y + LAB))
    img.paste(h, (rx, y + LAB))
    d.rectangle([lx - 1, y + LAB - 1, lx + W, y + LAB + H], outline=(18, 48, 57))
    d.rectangle([rx - 1, y + LAB - 1, rx + W, y + LAB + H], outline=(18, 48, 57))
    y += LAB + H + PAD

out = os.path.join(HERE, "hub-vs-cm4-side-by-side-full.png" if FULL else "hub-vs-cm4-side-by-side.png")
img.save(out, "PNG")
print(out, img.size, os.path.getsize(out))
