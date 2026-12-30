"""Pedal artwork: Parametric Amp's face plate, resized, with its model row emptied for the bypass switch, in brushed metal with a red accent.

Usage: python3 art/make_artwork.py <mod-ui>/html/fonts/comforta
Needs Pillow and numpy.
"""
import pathlib
import sys
import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont
HERE = pathlib.Path(__file__).resolve().parent
src, dst, font = str(HERE / "original"), str(HERE.parent / "resources/modgui"), sys.argv[1]
HUE = 358 / 360         # red; the original accents are blue
GREY_HUE, GREY_S = 205 / 360, .10  # colder than Parametric Amp
LIFT, BRUSH = 1.45, .075  # plate brightness, and how strongly it is brushed
# All in background pixels, two to a CSS pixel.
CUTS = ((64, 150, 16), (376, 745, 50), (971, 1057, 16))  # columns taken out of the original plate, and how far each join fades
GROW = ((424, 236), (450, 20))  # rows added, each above an original row
KNOBS = ((150, 311), (430, 311), (150, 559), (430, 559))  # centres on the finished plate

def rehue(im):
    """Accents take HUE, and greys a faint tint of GREY_HUE."""
    a = np.asarray(im.convert("RGBA")).astype(float) / 255; rgb = a[..., :3]
    v = rgb.max(-1); s = np.where(v > 0, (v - rgb.min(-1)) / np.maximum(v, 1e-6), 0)
    # Greys get one even tint, and their brightness from all three channels: the source image's
    # compression noise is in its colour, and would show up as blocks.
    accent = np.clip((s - .2) / .2, 0, 1) * np.clip((v - .08) / .08, 0, 1)
    v = v * accent + np.minimum(rgb @ (.299, .587, .114) * 1.07, 1) * (1 - accent); s = s * accent + GREY_S * (1 - accent)
    v, s = np.clip(v, 0, 1), np.clip(s, 0, 1)
    colour = lambda hue: np.array([np.clip(abs((hue * 6 + n) % 6 - 3) - 1, 0, 1) for n in (0, 4, 2)])
    base = colour(HUE) * accent[..., None] + colour(GREY_HUE) * (1 - accent[..., None])
    out = np.dstack([v[..., None] * (1 - s[..., None] * (1 - base)), a[..., 3]])
    return Image.fromarray((out * 255).round().astype("uint8"), "RGBA")

def brush(im):
    """Brushed metal: brighter, with fine streaks along the plate. Black stays black, so the notches and wells keep their depth."""
    a = np.asarray(im).astype(float); rows, cols = a.shape[:2]
    noise = np.random.default_rng(3).normal(size=(rows, cols + 400)); run = np.cumsum(noise, 1)
    streak = sum((run[:, n:] - run[:, :-n])[:, :cols] / n ** .5 * w for n, w in ((40, .4), (160, .6)))
    light = a[..., :3].mean(-1); metal = np.clip((light - 12) / 10, 0, 1) * np.clip((130 - light) / 60, 0, 1)
    a[..., :3] *= (1 + metal * (LIFT * (1 + BRUSH * streak) - 1))[..., None]
    return Image.fromarray(np.clip(a, 0, 255).round().astype("uint8"), "RGBA")

B = Image.open(src + "/background.png").convert("RGBA"); W = B.size[0]
rgb = np.asarray(B.convert("RGB")).astype(float)
def blur(a, r):
    return np.asarray(Image.fromarray(np.clip(a, 0, 255).round().astype("uint8"), "RGB").filter(ImageFilter.GaussianBlur(r))).astype(float)
def shade(y0, y1, x0, x1):
    line = Image.fromarray(rgb[y0:y1, x0 - 30:x1 + 30].mean(0, keepdims=True).round().astype("uint8"), "RGB").resize((x1 - x0 + 60, 40))
    return np.asarray(line.filter(ImageFilter.GaussianBlur(12))).astype(float)[20, 30:-30]
def grain(y0, y1, x0, x1):
    return rgb[y0:y1, x0:x1] - blur(rgb[y0:y1, x0:x1], 5)
def patch(face, box, fill, mask):
    face.paste(Image.fromarray(np.clip(fill, 0, 255).round().astype("uint8"), "RGB"), box, mask)

# Title: remove the old lettering, engrave the new one. Only the letters' own pixels are replaced:
# the shading is carried across from above and below, and the grain comes from the plate beside it, unscaled.
face = B.copy()
TX0, TX1, TOP, BOT = 160, 965, 74, 136
u = np.linspace(0, 1, BOT - TOP)[:, None, None]
smooth = shade(TOP - 14, TOP, TX0, TX1) * (1 - u) + shade(BOT, BOT + 14, TX0, TX1) * u
above, below = grain(51, TOP, TX0, TX1), grain(BOT, 156, TX0, TX1)
fill = np.vstack([above[::-1], np.roll(below, 211, 1), np.roll(above, 397, 1)])[:BOT - TOP]
letters = Image.fromarray(((np.abs(rgb[TOP:BOT, TX0:TX1] - smooth).max(-1) > 9) * 255).astype("uint8"))
letters = letters.filter(ImageFilter.MedianFilter(3)).filter(ImageFilter.MaxFilter(9)).filter(ImageFilter.GaussianBlur(1.2))
patch(face, (TX0, TOP), smooth + fill, letters)

# Model row: cover its icon and its window the same way, keeping the plate's corners and lower edge.
for x0, x1, top, bot, below in ((30, 132, 452, 508, (508, 514)), (140, 992, 448, 523, (522, 524))):
    u = np.linspace(0, 1, bot - top)[:, None, None]
    smooth = shade(top - 6, top, x0, x1) * (1 - u) + shade(*below, x0, x1) * u
    above = grain(378, 428, 250, 250 + x1 - x0) if x1 < 200 else grain(378, 428, x0, x1)
    fill = np.vstack([above[::-1], np.roll(above, 397, 1)])[:bot - top]
    hide = Image.new("L", (x1 - x0, bot - top), 0); ImageDraw.Draw(hide).rectangle((4, 3, x1 - x0 - 5, bot - top - (4 if x1 < 200 else 1)), fill=255)
    patch(face, (x0, top), smooth + fill, hide.filter(ImageFilter.GaussianBlur(1.5)))

# Wells: lift one off, less the plate it sits on, and fill in the plate where the two were.
R, CY = 92, 311; yy, xx = np.mgrid[0:2 * R, 0:2 * R]; r = np.hypot(xx - R + .5, yy - R + .5)
soft = Image.fromarray((np.clip((R - r) / 14, 0, 1) * 255).astype("uint8"))
u = np.linspace(0, 1, 2 * R)[:, None, None]; grey = lambda a: a.mean((0, 1))
well = rgb[CY - R:CY + R, 978 - R:978 + R]
light = blur(well, .3) - (grey(well[:4, 40:-40]) * (1 - u) + grey(well[-4:, 40:-40]) * u)
hole = Image.new("L", (2 * R, 2 * R), 0); ImageDraw.Draw(hole).rectangle((0, 5, 2 * R, 2 * R - 6), fill=255); hole = hole.filter(ImageFilter.GaussianBlur(2))
for cx in (147, 978):
    x0, x1 = cx - R, cx + R
    smooth = shade(CY - R - 8, CY - R, x0, x1) * (1 - u) + shade(CY + R, CY + R + 8, x0, x1) * u
    patch(face, (x0, CY - R), smooth + grain(CY - R, CY + R, 470, 470 + 2 * R), hole)

# Resize the plate where it is plain, fading across each cut.
a = np.asarray(face).astype(float)
for x0, x1, fade in reversed(CUTS):
    k = np.linspace(0, 1, 2 * fade)[None, :, None]
    a = np.hstack([a[:, :x0 - fade], a[:, x0 - fade:x0 + fade] * (1 - k) + a[:, x1 - fade:x1 + fade] * k, a[:, x1 + fade:]])
speck = grain(190, 400, 280, 840); speck = np.vstack([speck, speck[::-1]]); speck = np.hstack([speck, speck[:, ::-1]])
def even(rows):
    """One row's shade: the rims at either end as they are, the plate between them without its grain."""
    line = rows.mean(0); k = np.hanning(63)[1:-1]; k /= k.sum()
    for c in range(3): line[24:-24, c] = np.convolve(np.pad(line[24:-24, c], 30, "edge"), k, "valid")
    return line
for y, n in reversed(GROW):
    k = np.linspace(0, 1, n)[:, None, None]; rows = even(a[y - 6:y]) * (1 - k) + even(a[y:y + 6]) * k
    rows[:, 24:-24, :3] += speck[:n, :a.shape[1] - 48]
    a = np.vstack([a[:y], rows, a[y:]])
H, W = a.shape[:2]; plate = np.clip(a, 0, 255); metal = blur(plate[..., :3], 6)
for cx, cy in KNOBS:
    box = np.s_[cy - R:cy + R, cx - R:cx + R]; k = np.asarray(soft)[..., None] / 255
    plate[box][..., :3] = plate[box][..., :3] * (1 - k) + np.where((r < 57)[..., None], well, metal[box] + light) * k
face = Image.fromarray(np.clip(plate, 0, 255).round().astype("uint8"), "RGBA")
# Title: the superscript is cut from a heavier weight, or it would look thinner than the letters beside it.
SIZE = 38
light, regular = ImageFont.truetype(font + "/Comfortaa-Light.ttf", SIZE), ImageFont.truetype(font + "/Comfortaa-Regular.ttf", round(SIZE * .62))
gap = light.getlength(" "); base = 103 - light.getbbox("I", anchor="ls")[1] / 2
drop = regular.getbbox("2", anchor="ls")[1] - light.getbbox("I", anchor="ls")[1]
runs = [("I", light, 0, gap * .7), ("2", regular, -drop, gap * .7), ("S", light, 0, gap * 4)] + [(c, light, 0, gap) for c in "FAULTLINE"]
x = (W - sum(f.getlength(c) + after for c, f, _, after in runs) + gap) / 2; d = ImageDraw.Draw(face)
for c, f, dy, after in runs:
    d.text((x, base + dy), c, font=f, fill=(5, 5, 6), anchor="ls"); d.text((x + 1, base + dy + 2), c, font=f, fill=(205, 207, 212), anchor="ls")
    x += f.getlength(c) + after
# Chassis: the black of the notches, with their grain. It gives the plate smooth corners.
notch = B.crop((325, 8, 795, 34)); tile = Image.new("RGBA", (W, H))
for j, y in enumerate(range(0, H, 26)):
    for i, x in enumerate(range(0, W, 470)):
        n = notch.transpose(Image.FLIP_LEFT_RIGHT) if i % 2 else notch
        tile.paste(n.transpose(Image.FLIP_TOP_BOTTOM) if j % 2 else n, (x, y))
S = 4; m = Image.new("L", (W * S, H * S), 0); ImageDraw.Draw(m).rounded_rectangle((0, 0, W * S - 1, H * S - 1), 78 * S, fill=255)
out = Image.alpha_composite(tile, face); out.putalpha(m.resize((W, H), Image.LANCZOS))
rehue(brush(out)).save(dst + "/background.png")
rehue(Image.open(src + "/knob.png")).save(dst + "/knob.png")

# Switch. Its bevel, rim and ball gap are measured from the original bypass switch.
BEVEL, RIM, GAP = 5, 2.8, 2.1
def switch(size, pad, canvas, colour):
    """size: the pill with its rim; pad: its left and top; all in CSS pixels. colour None means off."""
    k, q = 2, 4; s = k * q; w, h = canvas[0] * s, canvas[1] * s
    x0, y0, x1, y1 = pad[0] * s, pad[1] * s, (pad[0] + size[0]) * s, (pad[1] + size[1]) * s
    def pill(inset):
        m = Image.new("L", (w, h), 0); i = inset * s
        ImageDraw.Draw(m).rounded_rectangle((x0 + i, y0 + i, x1 - i - 1, y1 - i - 1), (y1 - y0) / 2 - i, fill=255); return m
    def soft(m, d, r):
        return np.asarray(ImageChops.offset(m, int(d * s), int(d * s)).filter(ImageFilter.GaussianBlur(r * s))) / 255.
    body, inner = pill(0), pill(RIM); B1, I1 = np.asarray(body) / 255., np.asarray(inner) / 255.
    r = size[1] / 2 - RIM - GAP; cy = pad[1] + size[1] / 2; cx = pad[0] + (size[0] - size[1] / 2 if colour else size[1] / 2)
    ball = Image.new("L", (w, h), 0); ImageDraw.Draw(ball).ellipse(((cx - r) * s, (cy - r) * s, (cx + r) * s - 1, (cy + r) * s - 1), fill=255); O1 = np.asarray(ball) / 255.
    rgb, alpha = np.zeros((h, w, 3)), np.zeros((h, w))
    def lay(c, a):
        nonlocal rgb, alpha
        out = a + alpha * (1 - a); c = np.broadcast_to(np.asarray(c, float), rgb.shape)
        rgb = (c * a[..., None] + rgb * (alpha * (1 - a))[..., None]) / np.maximum(out, 1e-6)[..., None]; alpha = out
    lay((255,) * 3, np.clip(soft(body, -BEVEL / 2, 1.2) - B1, 0, 1) * .12)
    lay((0,) * 3, np.clip(soft(body, BEVEL / 2, 1.2) - B1, 0, 1) * .22)
    lay((26, 28, 30), np.clip(B1 - I1, 0, 1))
    if colour:
        lay(colour, I1)
    else:
        lay((0,) * 3, I1 * (1 - soft(inner, BEVEL / 2, 1.2)) * .25)
        lay((255,) * 3, I1 * (1 - soft(inner, -BEVEL / 2, 1.2)) * .12)
    lay((0,) * 3, np.clip(soft(ball, 1.2, .8), 0, 1) * I1 * .7)
    yy, xx = np.mgrid[0:h, 0:w]; t = np.clip((((xx / s - cx) + (yy / s - cy)) / (2 * r) + .75) / 1.2, 0, 1); t = 1 - (1 - t) ** 2
    lay(np.array((108, 112, 115.)) * (1 - t)[..., None] + np.array((25, 27, 29.)) * t[..., None], O1)
    im = Image.fromarray(np.dstack([rgb, alpha * 255]).round().astype("uint8"), "RGBA")
    return rehue(im.convert("RGBa").resize((canvas[0] * k, canvas[1] * k), Image.LANCZOS).convert("RGBA"))
for n, colour in (("bypass_on", (77, 135, 229)), ("bypass_off", None)):
    switch((72.8, 37), (5, 7), (82, 47), colour).save(f"{dst}/{n}.png")
