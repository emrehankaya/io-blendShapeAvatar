"""Tiles the PNGs in a folder into one labelled image:  contact_sheet.py <folder> <out.png> [columns]"""
import sys
from pathlib import Path
from PIL import Image, ImageDraw

folder, out = Path(sys.argv[1]), Path(sys.argv[2])
cols = int(sys.argv[3]) if len(sys.argv) > 3 else 4
files = sorted(p for p in folder.glob("*.png"))
tile = 380
rows = (len(files) + cols - 1) // cols
sheet = Image.new("RGB", (cols * tile, rows * tile), (40, 40, 40))
for i, f in enumerate(files):
    im = Image.open(f).convert("RGB").resize((tile, tile))
    ImageDraw.Draw(im).text((8, 6), f.stem, fill=(255, 255, 255))
    sheet.paste(im, ((i % cols) * tile, (i // cols) * tile))
sheet.save(out)
print(out)
