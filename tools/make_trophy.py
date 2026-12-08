# makes romfs/img/ic_rank.png, the gold trophy for top games. same chunky look as the other dock icons:
# cream outline, gold fill, brown "3d" edge underneath. run from the project root: python tools/make_trophy.py
from PIL import Image, ImageChops, ImageDraw, ImageFilter

S = 4            # draw big then shrink = free antialiasing
N = 144 * S

def shape():
    m = Image.new("L", (N, N), 0)
    d = ImageDraw.Draw(m)
    s = lambda *v: [x * S for x in v]
    # handles first so the cup covers their inner half
    for cx in (40, 104):
        d.ellipse(s(cx - 15, 36, cx + 15, 66), fill=255)
        d.ellipse(s(cx - 7, 44, cx + 7, 58), fill=0)
    d.rounded_rectangle(s(40, 26, 104, 58), radius=6 * S, fill=255)       # cup top
    d.ellipse(s(40, 30, 104, 90), fill=255)                              # cup belly
    d.rectangle(s(64, 80, 80, 98), fill=255)                             # stem
    d.rounded_rectangle(s(46, 94, 98, 112), radius=6 * S, fill=255)      # base
    return m

def grow(m, px):
    # blur + threshold = cheap round dilation
    return m.filter(ImageFilter.GaussianBlur(px * S * .55)).point(lambda v: 255 if v > 18 else 0)

def solid(col, mask):
    im = Image.new("RGBA", (N, N), col + (255,))
    im.putalpha(mask)
    return im

def shift(m, dy):
    out = Image.new("L", m.size, 0)
    out.paste(m, (0, dy))
    return out

cup = shape()
outline = grow(cup, 4)
edge = outline
for k in range(1, 11):
    edge = ImageChops.lighter(edge, shift(outline, k * S))

shadow = shift(edge, 4 * S).filter(ImageFilter.GaussianBlur(5 * S)).point(lambda v: int(v * .28))
out = Image.new("RGBA", (N, N), (0, 0, 0, 0))
out.alpha_composite(solid((158, 82, 12), shadow))
out.alpha_composite(solid((161, 81, 9), edge))
out.alpha_composite(solid((255, 251, 232), outline))

grad = Image.new("RGBA", (N, N))
gd = ImageDraw.Draw(grad)
top, mid, bot = (254, 234, 158), (251, 191, 36), (245, 166, 35)
for y in range(N):
    t = (y / S - 26) / 86
    a, b, k = (top, mid, t / .35) if t < .35 else (mid, bot, (t - .35) / .65)
    k = max(0, min(1, k))
    gd.line([(0, y), (N, y)], fill=tuple(int(a[i] + (b[i] - a[i]) * k) for i in range(3)) + (255,))
grad.putalpha(cup)
out.alpha_composite(grad)

# shiny bits: a highlight on the cup and a lil star in the middle
hl = Image.new("L", (N, N), 0)
ImageDraw.Draw(hl).rounded_rectangle([50 * S, 32 * S, 60 * S, 58 * S], radius=5 * S, fill=200)
out.alpha_composite(solid((255, 251, 232), ImageChops.multiply(hl, cup)))
st = Image.new("L", (N, N), 0)
import math
pts = []
for i in range(10):
    r = (11 if i % 2 == 0 else 4.6) * S
    a = -math.pi / 2 + i * math.pi / 5
    pts.append((72 * S + r * math.cos(a), 52 * S + r * math.sin(a)))
ImageDraw.Draw(st).polygon(pts, fill=255)
out.alpha_composite(solid((255, 247, 214), st))

out.resize((144, 144), Image.LANCZOS).save("romfs/img/ic_rank.png")
print("ok")
