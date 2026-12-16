#!/usr/bin/env python3
"""sheet.py — paste gallery PNGs into contact sheets for quick review.
   python tools/sheet.py OUTDIR SHEETDIR name1 name2 ... (or 'all')"""
import sys, glob, os
from PIL import Image, ImageDraw

src, dst, names = sys.argv[1], sys.argv[2], sys.argv[3:]
os.makedirs(dst, exist_ok=True)
files = sorted(glob.glob(src + "/*.png")) if names == ["all"] else [f"{src}/{n}.png" for n in names]
files = [f for f in files if not f.endswith("-dark.png") or names != ["all"]]
W = 1600
row, x, y, rh, n, sheet = [], 0, 0, 0, 0, None
def flush():
    global sheet, n
    if sheet: sheet.crop((0, 0, W, y + rh)).save(f"{dst}/sheet{n}.png", optimize=True); n += 1
sheet = Image.new("RGB", (W, 2400), "white"); d = ImageDraw.Draw(sheet)
for f in files:
    im = Image.open(f).convert("RGB")
    if x + im.width > W: x, y, rh = 0, y + rh + 18, 0
    if y + im.height + 18 > 2400:
        flush(); sheet = Image.new("RGB", (W, 2400), "white"); d = ImageDraw.Draw(sheet); x = y = rh = 0
    sheet.paste(im, (x, y + 16)); d.text((x + 2, y + 2), os.path.basename(f)[:-4], fill="red")
    x += im.width + 8; rh = max(rh, im.height + 16)
flush()
print(n, "sheets")
