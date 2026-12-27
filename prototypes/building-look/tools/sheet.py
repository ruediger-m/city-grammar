"""PROTOTYPE. Puts screenshots next to each other: sheet.py folder out.jpg A,B,C name,name [cropped height share]"""
import sys
from PIL import Image, ImageDraw, ImageFont
folder, out, looks, names = sys.argv[1], sys.argv[2], sys.argv[3].split(','), sys.argv[4].split(',')
share = float(sys.argv[5]) if len(sys.argv) > 5 else 1
W = 2400 // len(looks); font = ImageFont.load_default(34); cells = []
for n in names:
    row = []
    for l in looks:
        im = Image.open(f'{folder}/{n}_{l}.png').convert('RGB'); h = int(im.height * share); y = int((im.height - h) * .42)
        im = im.crop((0, y, im.width, y + h)).resize((W, W * h // im.width), 3); d = ImageDraw.Draw(im)
        d.rectangle((0, 0, 24 + d.textlength(l.split('_')[0], font=font), 46), fill='white'); d.text((12, 4), l.split('_')[0], fill='black', font=font); row.append(im)
    cells.append(row)
g = 6; H = sum(r[0].height + g for r in cells) - g; s = Image.new('RGB', (W * len(looks) + g * (len(looks) - 1), H), 'white'); y = 0
for r in cells:
    for x, im in enumerate(r): s.paste(im, (x * (W + g), y))
    y += r[0].height + g
s.save(out, quality=88); print(out, s.size)
