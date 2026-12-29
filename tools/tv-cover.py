#!/usr/bin/env python3
"""Capa, icone, banner e fundo do 360TV para o Aurora (arte propria). Uso: tv-cover.py <saida>"""
import math, os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
out = sys.argv[1]
os.makedirs(out, exist_ok=True)
GREEN, LIME, WHITE, MUTED = (91, 220, 18), (166, 255, 61), (255, 255, 255), (178, 190, 181)

def font(size, w=700):
    return ImageFont.truetype(os.path.join(root, "client/assets/inter-%d.ttf" % w), int(size))

def glow(W, H, lights, base=(3, 7, 5), ribbons=()):
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    u, v = x / W, y / H
    a = np.zeros((H, W, 3), np.float32) + np.array(base, np.float32)
    for cx, cy, sx, sy, p in lights:
        a += np.exp(-((u - cx) / sx) ** 2 - ((v - cy) / sy) ** 2)[..., None] * np.array((45, 190, 18), np.float32) * p
    for s, e, amp, ph in ribbons:
        d = v - (s + (e - s) * u + amp * np.sin(u * math.pi * 1.3 + ph))
        a += (np.exp(-np.abs(d) / .0022) * .6)[..., None] * np.array((110, 240, 60), np.float32)
        a += (np.where(d > 0, np.exp(-d / .08), 0) * .22)[..., None] * np.array((40, 170, 15), np.float32)
    a += np.random.default_rng(360).uniform(-1.5, 1.5, (H, W, 1))
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).convert("RGBA")

def logo(im, cx, cy, size, centered=True):
    d = ImageDraw.Draw(im)
    f = font(size)
    a, b = d.textlength("360", font=f), d.textlength("TV", font=f)
    x = cx - (a + b) / 2 if centered else cx
    d.text((x, cy), "360", font=f, fill=GREEN, anchor="lm")
    d.text((x + a, cy), "TV", font=f, fill=WHITE, anchor="lm")

def tv(im, cx, cy, w):
    """TV de antena acesa, com o play na tela."""
    W, H = im.size
    h = w * .72
    x0, y0, x1, y1 = cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2
    def layer():
        l = Image.new("RGBA", (W, H))
        return l, ImageDraw.Draw(l)
    def body(d, c, t):
        for s in (-1, 1):
            tip = (cx + s * w * .27, y0 - h * .36)
            d.line([(cx, y0), tip], fill=c, width=int(t * .75))
            r = w * .028
            d.ellipse([tip[0] - r, tip[1] - r, tip[0] + r, tip[1] + r], fill=c)
            fx = cx + s * w * .27
            d.line([(fx, y1), (fx + s * w * .06, y1 + h * .13)], fill=c, width=int(t))
        d.rounded_rectangle([x0, y0, x1, y1], radius=w * .10, outline=c, width=int(t))
    g, d = layer()
    body(d, GREEN + (255,), w * .05)
    im.alpha_composite(g.filter(ImageFilter.GaussianBlur(w * .055)))
    im.alpha_composite(g.filter(ImageFilter.GaussianBlur(w * .018)))
    l, d = layer()
    body(d, LIME + (255,), w * .034)
    im.alpha_composite(l)
    m = w * .075
    sw, sh = int(w - 2 * m), int(h - 2 * m)
    s = glow(sw, sh, [(.5, .45, .62, .62, .95)], (6, 26, 6))
    mask = Image.new("L", (sw, sh))
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, sw - 1, sh - 1], radius=w * .055, fill=255)
    im.paste(s, (int(x0 + m), int(y0 + m)), mask)
    p = w * .115
    l, d = layer()
    d.polygon([(cx - p * .8, cy - p), (cx + p * 1.05, cy), (cx - p * .8, cy + p)], fill=WHITE + (255,))
    im.alpha_composite(l.filter(ImageFilter.GaussianBlur(w * .02)))
    im.alpha_composite(l)

def save(im, name, size=None):
    im = im.convert("RGB")
    (im.resize(size, Image.LANCZOS) if size else im).save(os.path.join(out, name), optimize=True)

# Capa aberta, desenhada 3x maior: verso 427, lombada 46, frente 427.
K = 3
B, S, F, H = 427 * K, 46 * K, 427 * K, 600 * K
front = glow(F, H, [(.5, .42, .62, .34, .55), (-.05, 1., .5, .2, .7), (1.05, 1.02, .5, .22, .8), (.5, -.05, .7, .1, .6)],
             ribbons=[(.34, -.04, .05, .4), (.46, .05, .06, .2)])
tv(front, F / 2, H * .37, F * .60)
logo(front, F / 2, H * .715, F * .262)
d = ImageDraw.Draw(front)
d.text((F / 2, H * .815), "TV AO VIVO  •  FILMES  •  SÉRIES", font=font(F * .043, 600), fill=WHITE, anchor="mm")
t, f = "PARA XBOX 360", font(F * .034, 600)
w = d.textlength(t, font=f)
r = [F / 2 - w / 2 - F * .045, H * .893, F / 2 + w / 2 + F * .045, H * .938]
d.rounded_rectangle(r, radius=(r[3] - r[1]) / 2, outline=GREEN, width=K * 2)
d.text((F / 2, (r[1] + r[3]) / 2), t, font=f, fill=LIME, anchor="mm")

back = glow(B, H, [(-.05, 0., .6, .25, .5), (1., 1.02, .7, .25, .5)], ribbons=[(.05, -.16, .03, .4), (1.14, .90, .03, 1.)])
logo(back, B * .10, H * .12, B * .13, False)
d = ImageDraw.Draw(back)
d.multiline_text((B * .10, H * .20), "Sua lista M3U na TV da sala,\ndireto no console.", font=font(B * .050, 600), fill=WHITE, spacing=B * .018)
for i, (a, b) in enumerate([("TV ao vivo", "Canais por categoria e troca rápida"), ("Sem PC ligado", "O Xbox abre os canais sozinho"),
                            ("Favoritos", "Seus canais logo na entrada"), ("Sua lista", "Você escolhe os canais no lista.m3u")]):
    y = H * (.37 + i * .115)
    d.rounded_rectangle([B * .10, y, B * .112, y + H * .075], radius=K * 2, fill=GREEN)
    d.text((B * .15, y), a, font=font(B * .048), fill=WHITE)
    d.text((B * .15, y + H * .042), b, font=font(B * .037, 400), fill=MUTED)
d.text((B * .10, H * .93), "Projeto caseiro, sem vínculo com a Microsoft.", font=font(B * .030, 400), fill=MUTED, anchor="lm")

spine = glow(H, S, [(0., .5, .25, 2, .8), (1, .5, .25, 2, .8)], (5, 14, 7))
logo(spine, H / 2, S / 2, S * .62)
spine = spine.rotate(-90, expand=True)
full = Image.new("RGB", (B + S + F, H))
for im, x in ((back, 0), (spine, B), (front, B + S)): full.paste(im.convert("RGB"), (x, 0))
save(full, "capa-900x600.png", (900, 600))
save(front, "frente.png", (854, 1200))

q = 512
ic = glow(q, q, [(.5, .5, .6, .6, .6)], (5, 16, 7))
tv(ic, q / 2, q * .56, q * .74)
save(ic, "icone-64x64.png", (64, 64))

W, h = 420 * K, 96 * K
bn = glow(W, h, [(0, .5, .3, 1, .7), (1, .5, .3, 1, .6)])
tv(bn, h * .62, h * .57, h * .72)
logo(bn, h * 1.22, h * .40, h * .47, False)
ImageDraw.Draw(bn).text((h * 1.24, h * .76), "TV ao vivo, filmes e séries", font=font(h * .17, 600), fill=WHITE, anchor="lm")
save(bn, "banner-420x96.png", (420, 96))

bg = Image.open(os.path.join(root, "client/build-tv/run/tv-fundo.png")).convert("RGBA").resize((2560, 1440), Image.LANCZOS)
tv(bg, 1950, 690, 760)
save(bg, "fundo-1280x720.png", (1280, 720))
