#!/usr/bin/env python3
"""Gera o fundo e o atlas de icones do 360TV (arte propria). Uso: tv-assets.py <pasta de saida>"""
import math, os, sys
import numpy as np
from PIL import Image, ImageDraw

out = sys.argv[1]
os.makedirs(out, exist_ok=True)

# ---------------------------------------------------------------- fundo
W, H = 1280, 720
y, x = np.mgrid[0:H, 0:W].astype(np.float32)
u, v = x / W, y / H
img = np.zeros((H, W, 3), np.float32)
img += np.array([3, 7, 5], np.float32)
def light(cx, cy, sx, sy, color, power):
    d = ((u - cx) / sx) ** 2 + ((v - cy) / sy) ** 2
    img[:] += np.exp(-d)[..., None] * np.array(color, np.float32) * power
light(-.03, .55, .11, .38, (40, 190, 15), .8)
light(.62, -.08, .34, .16, (40, 180, 20), .55)
light(1.03, .95, .22, .28, (45, 190, 20), .6)
def ribbon(a, b, amp, phase, width, power):
    center = a + (b - a) * u + amp * np.sin(u * math.pi * 1.3 + phase)
    d = v - center
    edge = np.exp(-np.abs(d) / .0022)                      # fio claro
    body = np.where(d > 0, np.exp(-d / width), 0)          # luz que cai para um lado
    fade = np.clip(np.abs(u - .5) * 1.7, .12, 1)
    img[:] += (edge * .75 * fade)[..., None] * np.array([110, 240, 60], np.float32) * power
    img[:] += (body * .30 * fade)[..., None] * np.array([40, 170, 15], np.float32) * power
ribbon(.46, -.22, .10, .4, .10, .9)
ribbon(.62, -.10, .13, .2, .07, .6)
ribbon(1.22, .74, .07, 1.0, .09, .9)
ribbon(1.34, .82, .10, .6, .08, .6)
rng = np.random.default_rng(360)
img += rng.uniform(-.8, .8, (H, W, 1))                     # ruido leve: evita faixas no degrade
Image.fromarray(np.clip(img, 0, 255).astype(np.uint8), "RGB").save(os.path.join(out, "tv-fundo.png"), optimize=True)

# ---------------------------------------------------------------- icones (celula de 64 px, desenhada 8x maior)
S, C = 8, 64
def cell():
    im = Image.new("L", (C * S, C * S), 0)
    return im, ImageDraw.Draw(im)
def b(*p): return [k * S for k in p]
def line(d, pts, w=5, fill=255):
    d.line([(a * S, c * S) for a, c in pts], fill=fill, width=w * S, joint="curve")
    r = w * S / 2
    for a, c in (pts[0], pts[-1]): d.ellipse([a * S - r, c * S - r, a * S + r, c * S + r], fill=fill)
def poly(d, pts, fill=255): d.polygon([(a * S, c * S) for a, c in pts], fill=fill)

def tv(d):
    d.rounded_rectangle(b(8, 19, 56, 51), 5 * S, outline=255, width=5 * S)
    line(d, [(22, 7), (32, 18), (42, 7)], 4); line(d, [(21, 57), (43, 57)], 4)
def filme(d):
    d.rounded_rectangle(b(8, 28, 56, 56), 4 * S, fill=255)
    poly(d, [(7, 17), (53, 6), (55.5, 16), (9.5, 27)])
    for i in range(3):
        a = 15 + i * 14; k = 17 - (a - 7) * 11 / 46
        poly(d, [(a, k - 1), (a + 6, k - 2.4), (a + 9, k + 7.6), (a + 3, k + 9)], 0)
def serie(d):
    d.rounded_rectangle(b(7, 14, 57, 52), 5 * S, outline=255, width=5 * S); poly(d, [(26, 23), (43, 33), (26, 43)])
def radio(d):
    line(d, [(18, 22), (48, 8)], 4); d.rounded_rectangle(b(7, 22, 57, 54), 5 * S, fill=255)
    d.ellipse(b(13, 29, 31, 47), fill=0); d.ellipse(b(18, 34, 26, 42), fill=255)
    d.rounded_rectangle(b(37, 30, 51, 35), 2 * S, fill=0); d.rounded_rectangle(b(37, 41, 51, 46), 2 * S, fill=0)
def estrela(d):
    poly(d, [(32 + (26 if i % 2 == 0 else 11) * math.sin(i * math.pi / 5), 34 - (26 if i % 2 == 0 else 11) * math.cos(i * math.pi / 5)) for i in range(10)])
def relogio(d):
    d.ellipse(b(7, 7, 57, 57), outline=255, width=5 * S); line(d, [(32, 18), (32, 33), (42, 40)], 5)
def engrenagem(d):
    for i in range(8):
        a = i * math.pi / 4; c, s = math.cos(a), math.sin(a)
        poly(d, [(32 + c * r - s * t, 32 + s * r + c * t) for r, t in ((14, -6.5), (27, -4.5), (27, 4.5), (14, 6.5))])
    d.ellipse(b(12, 12, 52, 52), fill=255); d.ellipse(b(24, 24, 40, 40), fill=0)
def info(d):
    d.ellipse(b(7, 7, 57, 57), fill=255); d.ellipse(b(28, 16, 36, 24), fill=0); d.rounded_rectangle(b(28.5, 28, 35.5, 48), 3 * S, fill=0)
def globo(d):
    d.ellipse(b(7, 7, 57, 57), outline=255, width=4 * S); d.ellipse(b(21, 7, 43, 57), outline=255, width=4 * S)
    for k in (23, 41): line(d, [(11, k), (53, k)], 3)
    line(d, [(32, 9), (32, 55)], 3)
def musica(d):
    line(d, [(24, 46), (24, 15), (50, 9), (50, 40)], 5); poly(d, [(22, 13), (52, 6), (52, 17), (22, 24)])
    d.ellipse(b(9, 38, 27, 54), fill=255); d.ellipse(b(35, 32, 53, 48), fill=255)
def infantil(d):
    d.ellipse(b(8, 8, 56, 56), fill=255); d.ellipse(b(20, 22, 27, 30), fill=0); d.ellipse(b(37, 22, 44, 30), fill=0)
    d.chord(b(19, 24, 45, 48), 10, 170, fill=0)
def todos(d):
    for a in (9, 35):
        for c in (9, 35): d.rounded_rectangle(b(a, c, a + 20, c + 20), 4 * S, fill=255)
def busca(d):
    d.ellipse(b(8, 8, 44, 44), outline=255, width=6 * S); line(d, [(41, 41), (55, 55)], 7)
def bola(d):
    d.ellipse(b(7, 7, 57, 57), outline=255, width=4 * S)
    poly(d, [(32 + 10 * math.sin(i * 2 * math.pi / 5), 32 - 10 * math.cos(i * 2 * math.pi / 5)) for i in range(5)])
    for i in range(5):
        a = i * 2 * math.pi / 5; line(d, [(32 + 9 * math.sin(a), 32 - 9 * math.cos(a)), (32 + 23 * math.sin(a), 32 - 23 * math.cos(a))], 4)
def play(d): poly(d, [(18, 10), (54, 32), (18, 54)])
def seta(d): line(d, [(24, 14), (42, 32), (24, 50)], 6)

def certo(d):
    d.ellipse(b(6, 6, 58, 58), fill=255); line(d, [(19, 33), (28, 42), (45, 23)], 6, 0)
def lista(d):
    for k in (15, 32, 49): d.ellipse(b(7, k - 4, 15, k + 4), fill=255); line(d, [(24, k), (55, k)], 6)
def coracao(d):
    d.ellipse(b(6, 11, 34, 39), fill=255); d.ellipse(b(30, 11, 58, 39), fill=255); poly(d, [(9.5, 33), (54.5, 33), (32, 57)]); poly(d, [(20, 20), (44, 20), (44, 36), (20, 36)])
def raio(d): poly(d, [(37, 4), (12, 36), (29, 36), (24, 60), (52, 25), (34, 25)])
def alerta(d):
    poly(d, [(32, 6), (59, 55), (5, 55)]); d.rounded_rectangle(b(29, 22, 35, 41), 3 * S, fill=0); d.ellipse(b(28.5, 44, 35.5, 51), fill=0)
def fantasma(d):
    d.pieslice(b(11, 6, 53, 48), 180, 360, fill=255); d.rectangle(b(11, 27, 53, 50), fill=255)
    for k in (11, 25, 39): d.ellipse(b(k, 43, k + 14, 58), fill=255)
    d.ellipse(b(20, 22, 28, 32), fill=0); d.ellipse(b(36, 22, 44, 32), fill=0)
def planeta(d):
    d.ellipse(b(16, 16, 48, 48), fill=255); line(d, [(6, 45), (20, 41), (44, 25), (58, 17)], 9, 0); line(d, [(7, 45), (20, 41), (44, 25), (57, 17)], 4)

# A ordem e a mesma de enum Icon em client/src/tv/app.cpp
icons = [tv, filme, serie, radio, estrela, relogio, engrenagem, info, globo, musica, infantil, todos, busca, bola, play, seta,
         certo, lista, coracao, raio, alerta, fantasma, planeta]
atlas = Image.new("RGBA", (C * 8, C * 3), (255, 255, 255, 0))
for i, f in enumerate(icons):
    im, d = cell(); f(d)
    a = im.resize((C, C), Image.LANCZOS)
    atlas.paste(Image.merge("RGBA", [Image.new("L", (C, C), 255)] * 3 + [a]), (C * (i % 8), C * (i // 8)))
atlas.save(os.path.join(out, "tv-icones.png"), optimize=True)
print("ok", [(f, os.path.getsize(os.path.join(out, f))) for f in ("tv-fundo.png", "tv-icones.png")])
