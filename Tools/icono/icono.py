"""Icono y gráficos del instalador de Singer Loop:  python Tools/icono/icono.py
Un bucle de tres tramos (A azul, B verde, C naranja) alrededor de un micrófono, sobre el fondo de la familia."""
import math
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont

AQUI = Path(__file__).resolve().parent
RAIZ = AQUI.parents[1]
INST = RAIZ / "installers" / "windows"
BG, PANEL, EDGE, TXT, DIM = (12, 14, 18), (28, 32, 41), (43, 49, 61), (230, 234, 241), (139, 148, 166)
A, B, C = (63, 200, 255), (123, 224, 138), (255, 154, 60)


def fondo(w, h, arriba, abajo):
    im = Image.new("RGB", (1, h))
    for y in range(h):
        t = y / max(1, h - 1)
        im.putpixel((0, y), tuple(round(a + (b - a) * t) for a, b in zip(arriba, abajo)))
    return im.resize((w, h)).convert("RGBA")


def simbolo(n, grosor=0.085):
    im = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    c, r, g = n / 2, n * 0.345, n * grosor
    def punto(ang, rad):
        return c + rad * math.cos(math.radians(ang)), c + rad * math.sin(math.radians(ang))
    for i, col in enumerate((A, B, C)):
        ini, fin = -90 + i * 120 + 13, -90 + (i + 1) * 120 - 21
        d.arc([c - r - g / 2, c - r - g / 2, c + r + g / 2, c + r + g / 2], ini, fin, fill=col + (255,), width=round(g))
        x, y = punto(ini, r)
        d.ellipse([x - g / 2, y - g / 2, x + g / 2, y + g / 2], fill=col + (255,))
        d.polygon([punto(fin - 1, r - g * 1.15), punto(fin - 1, r + g * 1.15), punto(fin + 17, r)], fill=col + (255,))
    w, t, b = n * 0.066, n * 0.335, n * 0.53                      # micrófono
    blanco, s = TXT + (255,), max(1, round(n * 0.028))
    d.rounded_rectangle([c - w, t, c + w, b], radius=w, fill=blanco)
    k = n * 0.112
    d.arc([c - k, b - k * 1.35, c + k, b + k * 0.65], 0, 180, fill=blanco, width=s)
    d.line([c, b + k * 0.6, c, b + k * 1.15], fill=blanco, width=s)
    d.line([c - k * 0.6, b + k * 1.15, c + k * 0.6, b + k * 1.15], fill=blanco, width=s)
    return im


def icono(n):
    g = 1024
    im = fondo(g, g, PANEL, BG)
    s = simbolo(g, 0.105 if n <= 32 else 0.085)
    im.alpha_composite(Image.blend(Image.new("RGBA", (g, g)), s.filter(ImageFilter.GaussianBlur(g * 0.02)), 0.5))
    im.alpha_composite(s)
    ImageDraw.Draw(im).rounded_rectangle([4, 4, g - 5, g - 5], radius=g * 0.18, outline=EDGE + (255,), width=12)
    m = Image.new("L", (g, g), 0)
    ImageDraw.Draw(m).rounded_rectangle([0, 0, g - 1, g - 1], radius=g * 0.18, fill=255)
    im.putalpha(m)
    return im.resize((n, n), Image.LANCZOS)


def lateral(e):
    w, h = 164 * 4, 314 * 4
    im = fondo(w, h, PANEL, BG)
    s = simbolo(round(w * 0.95))
    im.alpha_composite(s, (round(w * 0.025), round(h * 0.13)))
    d = ImageDraw.Draw(im)
    f = ImageFont.truetype(r"C:\Windows\Fonts\segoeuib.ttf", 92)
    a = d.textlength("Singer ", font=f); t = a + d.textlength("Loop", font=f)
    d.text(((w - t) / 2, h * 0.60), "Singer ", font=f, fill=TXT)
    d.text(((w - t) / 2 + a, h * 0.60), "Loop", font=f, fill=A)
    f2 = ImageFont.truetype(r"C:\Windows\Fonts\segoeuib.ttf", 36)
    b = "B L A C K P A N D A"
    d.text(((w - d.textlength(b, font=f2)) / 2, h * 0.70), b, font=f2, fill=DIM)
    for i, col in enumerate((A, B, C)):
        d.rectangle([i * w / 3, h - 14, (i + 1) * w / 3, h], fill=col)
    return im.resize((round(164 * e), round(314 * e)), Image.LANCZOS).convert("RGB")


grande = icono(1024)
grande.save(RAIZ / "Assets" / "icono_1024.png")
grande.resize((256, 256), Image.LANCZOS).save(RAIZ / "Assets" / "icono_256.png")
tam = [16, 20, 24, 32, 40, 48, 64, 128, 256]
caps = [icono(n) for n in tam]
caps[-1].save(INST / "singerloop.ico", sizes=[(n, n) for n in tam], append_images=caps[:-1])
for p in (100, 125, 150, 175, 200):
    lateral(p / 100).save(INST / f"lateral_{p}.bmp")
    m = Image.new("RGBA", (round(.55 * p),) * 2, BG + (255,)); m.alpha_composite(icono(m.width)); m.convert("RGB").save(INST / f"mini_{p}.bmp")
