"""PROTOTYPE. A labelled grid of screenshots: grid.py folder out.jpg width share rows, a row is file=Label|file=Label"""
import sys
from PIL import Image, ImageDraw, ImageFont
def write(d, label):  # Pillow's own font has no umlauts, so the dots are drawn
    plain = label.replace('ü', 'u'); d.text((12, 5), plain, fill='black', font=font)
    for i, c in enumerate(label):
        if c == 'ü':
            x = 12 + d.textlength(plain[:i], font=font) + d.textlength('u', font=font) / 2
            for o in (-4, 4): d.ellipse((x + o - 2, 9, x + o + 2, 13), fill='black')
folder, out, W, share, rows = sys.argv[1], sys.argv[2], int(sys.argv[3]), float(sys.argv[4]), sys.argv[5:]
font = ImageFont.load_default(30); g = 6; done = []
for r in rows:
    line = r.split('|'); w = (W - g * (len(line) - 1)) // len(line); row = []
    for c in line:
        name, label = c.split('='); im = Image.open(f'{folder}/{name}.png').convert('RGB'); h = int(im.height * share); y = int((im.height - h) * .45)
        im = im.crop((0, y, im.width, y + h)).resize((w, w * h // im.width), 3); d = ImageDraw.Draw(im)
        d.rectangle((0, 0, 24 + d.textlength(label, font=font), 44), fill='white'); write(d, label); row.append(im)
    done.append(row)
s = Image.new('RGB', (W, sum(r[0].height + g for r in done) - g), 'white'); y = 0
for r in done:
    x = 0
    for im in r: s.paste(im, (x, y)); x += im.width + g
    y += r[0].height + g
s.save(out, quality=88); print(out, s.size)
