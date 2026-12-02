"""WebpTC — Testbilder für den Test-Host erzeugen (braucht Pillow).

    python tests/make_testdata.py

Die Bilder haben farbige Eckmarken (oben links rot, oben rechts grün, unten
links blau, unten rechts gelb), damit sich in Screenshots prüfen lässt, ob das
ganze Bild sichtbar ist.

Neben WebP (Alpha, verlustbehaftet, Animation, Fehlerfälle) entstehen PNG mit
Transparenz, JPEG 2000, ein JPG mit EXIF-Ausrichtung 6 (muss hochkant
erscheinen: Rot oben rechts, Grün unten rechts), ein Panorama über 16384 Pixel
(wird verkleinert angezeigt), ein GIF mit Teilbildern, Versatz und
Entsorgung sowie abgeschnittene Dateien `kaputt.*` (erstes Drittel).
"""
import os
import sys

from PIL import Image, ImageDraw

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "testdata")
CORNERS = {"tl": (230, 30, 30), "tr": (30, 200, 60), "bl": (40, 70, 230), "br": (240, 220, 20)}


def marked(w, h, mark, mode="RGB", bg=None):
    img = Image.new(mode, (w, h), bg)
    d = ImageDraw.Draw(img)
    if bg is None:
        # Verlauf als Hintergrund
        for y in range(0, h, 4):
            c = (60 + 120 * y // h, 90, 160 - 100 * y // h)
            d.rectangle([0, y, w, y + 3], fill=c + ((255,) if mode == "RGBA" else ()))
    step = max(w, h) // 10
    for x in range(0, w, step):
        d.line([x, 0, x, h], fill=(255, 255, 255), width=max(1, w // 800))
    for y in range(0, h, step):
        d.line([0, y, w, y], fill=(255, 255, 255), width=max(1, w // 800))
    alpha = (255,) if mode == "RGBA" else ()
    d.rectangle([0, 0, mark - 1, mark - 1], fill=CORNERS["tl"] + alpha)
    d.rectangle([w - mark, 0, w - 1, mark - 1], fill=CORNERS["tr"] + alpha)
    d.rectangle([0, h - mark, mark - 1, h - 1], fill=CORNERS["bl"] + alpha)
    d.rectangle([w - mark, h - mark, w - 1, h - 1], fill=CORNERS["br"] + alpha)
    return img


def main():
    os.makedirs(OUT, exist_ok=True)
    marked(4000, 2500, 160).save(os.path.join(OUT, "quer_4000x2500.webp"), quality=85)
    marked(1500, 4000, 120).save(os.path.join(OUT, "hoch_1500x4000.webp"), quality=85)
    marked(64, 48, 8).save(os.path.join(OUT, "klein_64x48.webp"), lossless=True)

    # Durchsichtig: Hintergrund transparent, halbdurchsichtiger Kreis
    a = Image.new("RGBA", (800, 600), (0, 0, 0, 0))
    d = ImageDraw.Draw(a)
    d.ellipse([100, 50, 700, 550], fill=(255, 120, 0, 140))
    d.rectangle([300, 200, 500, 400], fill=(0, 90, 200, 255))
    a.save(os.path.join(OUT, "alpha_800x600.webp"), lossless=True)

    # Animation: 6 Frames, 200 ms, endlos
    frames = []
    for i in range(6):
        f = Image.new("RGB", (400, 300), (30 + 40 * i, 60, 200 - 30 * i))
        ImageDraw.Draw(f).rectangle([20 + 55 * i, 120, 70 + 55 * i, 170], fill=(255, 255, 255))
        frames.append(f)
    frames[0].save(os.path.join(OUT, "anim_6frames.webp"), save_all=True, append_images=frames[1:],
                   duration=200, loop=0, lossless=True)

    # Beschädigt: gültiger Kopf, abgeschnitten
    with open(os.path.join(OUT, "quer_4000x2500.webp"), "rb") as f:
        data = f.read()
    with open(os.path.join(OUT, "kaputt.webp"), "wb") as f:
        f.write(data[: len(data) // 3])

    # Keine WebP-Datei, nur so benannt (PNG): wird am Inhalt erkannt
    marked(100, 80, 10).save(os.path.join(OUT, "eigentlich_png.webp"), format="PNG")

    # Weitere Formate
    a.save(os.path.join(OUT, "alpha_800x600.png"))
    marked(4000, 2500, 160).save(os.path.join(OUT, "quer_4000x2500.jp2"), quality_mode="dB",
                                 quality_layers=[40], irreversible=True)
    # Foto hochkant: gespeichert quer, EXIF-Ausrichtung 6 (90° im Uhrzeigersinn).
    # Richtig gedreht liegt Rot oben rechts, Grün unten rechts.
    exif = Image.Exif()
    exif[0x0112] = 6
    marked(1600, 1000, 80).save(os.path.join(OUT, "foto_exif6.jpg"), quality=90, exif=exif)
    # Panorama breiter als die Grafikkarte erlaubt (16384): wird verkleinert gezeigt
    marked(24000, 3000, 400).save(os.path.join(OUT, "panorama_24000x3000.jpg"), quality=80)

    # Animiertes GIF mit Teilbildern, Versatz und Entsorgung 2/3, durchsichtig
    gw, gh = 320, 240
    gframes = []
    gbg = Image.new("RGBA", (gw, gh), (0, 0, 0, 0))
    ImageDraw.Draw(gbg).rectangle([20, 20, 299, 219], fill=(30, 90, 200, 255))
    gframes.append(gbg)
    for i in range(1, 12):
        f = gframes[0].copy() if i % 3 else Image.new("RGBA", (gw, gh), (0, 0, 0, 0))
        ImageDraw.Draw(f).ellipse([20 + i * 20, 70, 100 + i * 20, 150], fill=(220, 40 + i * 15, 40, 255))
        gframes.append(f)
    gframes[0].save(os.path.join(OUT, "anim_teilbilder.gif"), save_all=True, append_images=gframes[1:],
                    duration=120, disposal=[1, 2, 3] * 4, loop=0, optimize=False)

    # Beschädigt: abgeschnitten
    for name in ("alpha_800x600.png", "quer_4000x2500.jp2", "foto_exif6.jpg", "anim_teilbilder.gif"):
        with open(os.path.join(OUT, name), "rb") as f:
            data = f.read()
        stem, ext = os.path.splitext(name)
        with open(os.path.join(OUT, "kaputt" + ext), "wb") as f:
            f.write(data[: len(data) // 3])

    for name in sorted(os.listdir(OUT)):
        p = os.path.join(OUT, name)
        if os.path.isfile(p):
            print(f"{name:28} {os.path.getsize(p):>9}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
