import math
import random
import struct
from pathlib import Path

from PIL import Image, ImageColor, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
DATA = ROOT / "data"


def gradient(image, top, bottom, colors):
    draw = ImageDraw.Draw(image)
    stops = [ImageColor.getrgb(c) for c in colors]
    for y in range(top, bottom):
        position = (y - top) * (len(stops) - 1) / (bottom - top)
        i = int(position)
        color = tuple(round(a + (b - a) * (position - i)) for a, b in zip(stops[i], stops[i + 1]))
        draw.line((0, y, image.width, y), color)


def background():
    image = Image.new("RGB", (640, 480))
    gradient(image, 0, 330, ["#090b3b", "#342067", "#834276", "#ef8247"])
    gradient(image, 330, 480, ["#4f387e", "#201d59", "#090d34"])
    glow = Image.new("L", image.size)
    draw = ImageDraw.Draw(glow)
    for radius in range(260, 0, -1):
        draw.circle((317, 308), radius, round(140 * (1 - radius / 260)))
    image.paste("#ffe081", (0, 0, 640, 330), glow.crop((0, 0, 640, 330)))
    draw = ImageDraw.Draw(image, "RGBA")
    stars = random.Random(4000)
    for i in range(67):
        x, y = stars.randrange(640), stars.randrange(255)
        draw.rectangle((x, y, x + i % 2, y + i % 2), "#ffffff80")
    for i in range(-22, 23):
        draw.line((320 + i * 15, 330, 320 + i * 105, 480), "#ac9dff65")
    draw.rectangle((0, 329, 639, 330), "#ffda86")
    image.convert("RGBA").save(DATA / "startup_sky.png", optimize=True)


def badge():
    with Image.open(ROOT / "branding" / "wiiather-badge.png") as source:
        logo = source.resize((384, 216), Image.Resampling.LANCZOS)
    image = Image.new("RGBA", (448, 288), "#000735")
    shadow = Image.new("L", image.size)
    shadow.paste(logo.getchannel("A"), (32, 46))
    image.putalpha(shadow.filter(ImageFilter.GaussianBlur(7)).point(lambda a: a // 2))
    image.alpha_composite(logo, (32, 36))
    image.save(DATA / "startup_badge.png", optimize=True)


def chime():
    rate = 24000
    samples = [0.0] * (rate * 2)
    notes = [(0.09, 146.83), (0.13, 220), (0.17, 277.18), (0.24, 369.99), (0.57, 440), (0.84, 554.37)]
    for start, frequency in notes:
        for harmonic, peak in enumerate((0.065, 0.012, 0.004), 1):
            duration = 1.03 / math.sqrt(harmonic)
            for i in range(round(duration * rate)):
                t = i / rate
                if t < 0.021:
                    gain = peak * t / 0.021
                else:
                    gain = peak * (0.00001 / peak) ** ((t - 0.021) / (duration - 0.021))
                samples[round(start * rate) + i] += gain * math.sin(math.tau * frequency * harmonic * t)
    pcm = struct.pack(f">{len(samples)}h", *(round(s * 32767) for s in samples))
    (DATA / "startup_chime.pcm").write_bytes(pcm)


if __name__ == "__main__":
    background()
    badge()
    chime()
