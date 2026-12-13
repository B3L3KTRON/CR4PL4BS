import sys
from PIL import Image, ImageDraw, ImageFont
font_path, out = sys.argv[1], sys.argv[2]
S = 4096; k = S / 1024
img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
# macOS icon grid: 824 px tile on a 1024 canvas, continuous-corner radius ~185
m = int(100 * k); r = int(185 * k)
d.rounded_rectangle([m, m, S - m, S - m], radius=r, fill=(0, 0, 0, 255), outline=(52, 52, 52, 255), width=int(4 * k))
white = (242, 242, 242, 255)
# two outlined lines, every character the same size
def mkfont(px):
    ft = ImageFont.truetype(font_path, px)
    try: ft.set_variation_by_axes([800, 75])   # axes order: weight 800 (extra bold), width 75 (condensed)
    except Exception as e: print("no variation:", e)
    return ft
th = int(13 * k); arm = int(58 * k); pad = int(52 * k)
tile = S - 2 * m; inner = tile - 2 * int(78 * k)        # safe area inside the tile
size = int(300 * k)
while True:
    f = mkfont(size); spacing = int(0.06 * size)
    w = max(sum(d.textlength(c, font=f) for c in t) + spacing * 3 for t in ("CR4P", "L4BS"))
    if w + 2 * (pad + arm) <= inner or size < 50: break
    size -= int(4 * k)
lines = ["CR4P", "L4BS"]
def width(t):
    return sum(d.textlength(c, font=f) for c in t) + spacing * (len(t) - 1)
asc, desc = f.getmetrics()
cap = f.getbbox("CR4PL4BS")[3] - f.getbbox("CR4PL4BS")[1]
lineGap = int(40 * k)
blockH = cap * 2 + lineGap
top = (S - blockH) // 2
tw = max(width(t) for t in lines)
x0 = (S - tw) / 2
for li, t in enumerate(lines):
    x = x0 + (tw - width(t)) / 2
    y = top + li * (cap + lineGap) - f.getbbox("C")[1]
    for c in t:
        d.text((x, y), c, font=f, fill=(0, 0, 0, 255), stroke_width=int(6 * k), stroke_fill=white)
        x += d.textlength(c, font=f) + spacing
# thin brackets around the block
bt, bb = top - int(44 * k), top + blockH + int(44 * k)
bl, br = int(x0 - pad - arm), int(x0 + tw + pad + arm)
for (x, left) in ((bl, True), (br, False)):
    xs = x if left else x - th
    d.rectangle([xs, bt, xs + th, bb], fill=white)
    ax0, ax1 = (x, x + arm) if left else (x - arm, x)
    d.rectangle([ax0, bt, ax1, bt + th], fill=white)
    d.rectangle([ax0, bb - th, ax1, bb], fill=white)
img = img.resize((1024, 1024), Image.LANCZOS)
img.save(out)
for s in (512, 128, 32):
    img.resize((s, s), Image.LANCZOS).save(out.replace(".png", f"_{s}.png"))
print("ok")
