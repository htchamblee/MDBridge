"""Phase 1: the three concepts, their small-size variants, the wordmark lockups and preview sheets."""

from __future__ import annotations

import os
from typing import Optional

from PIL import Image, ImageDraw, ImageFont

from . import concepts as C
from . import glyphs as G
from . import palette as P
from .render import Scene, rasterise

FULL_BLEED = (0.0, 0.0, 1024.0, 1024.0)
SMALL = 32  # this size and below use the simplified variant


# ------------------------------------------------------------------------------------ the marks

def mark_helix(chains, px: int) -> Scene:
    if px > SMALL:
        st = C.Style(first=3, count=16, ribbon=34, glyco=11, gap=10, ring_style="outline",
                     ring_stroke=11, fade=0.6, far_gap=0.6, box=(150, 100, 874, 924))
        return C.helix_scene(chains, tilt=24, azimuth=60, style=st)
    # 32 px: the ribbons and every third pair as a bar; 16 px: the ribbons alone
    st = C.Style(first=3, count=11, every=3, ribbon=120, glyco=0, gap=40, ring_style="bar",
                 ring_stroke=90, fade=0.45, fade_steps=1, box=(200, 60, 824, 964),
                 tile_box=FULL_BLEED, tile_radius=200, bases=px > 16)
    return C.helix_scene(chains, tilt=14, azimuth=60, style=st)


def mark_vortex(chains, px: int) -> Scene:
    if px > SMALL:
        st = C.Style(first=2, count=10, every=2, ribbon=32, glyco=12, gap=11, ring_style="outline",
                     ring_stroke=12, fade=0.5, box=(170, 170, 854, 854))
        return C.vortex_scene(chains, tilt=0, distance=40, style=st)
    # 32 px: the ribbons and the nearest pair; 16 px: the ribbons alone
    st = C.Style(first=2, count=10, only=(2,), ribbon=120, glyco=0, gap=40, ring_style="round",
                 ring_stroke=50, fade=0.4, fade_steps=1, box=(90, 90, 934, 934),
                 tile_box=FULL_BLEED, tile_radius=200, bases=px > 16)
    return C.vortex_scene(chains, tilt=0, distance=40, style=st)


def mark_pair(chains, px: int) -> Scene:
    if px > SMALL:
        st = C.Style(glyco=30, gap=16, ring_style="outline", ring_stroke=28,
                     box=(170, 210, 854, 814))
        return C.monogram_scene(chains, index=0, spin=-30, style=st)
    st = C.Style(glyco=80, gap=30, ring_style="outline", ring_stroke=72, box=(70, 150, 954, 874),
                 tile_box=FULL_BLEED, tile_radius=200)
    return C.monogram_scene(chains, index=0, spin=-30, style=st, hbond_width=0)


CONCEPTS = {
    "A": ("Helix", mark_helix,
          "The A-form duplex from the side, a little from above: one and a half turns, each pair drawn as its",
          "real rings, backbones in soft coral and blue, the far side fading. The classic silhouette."),
    "B": ("Vortex", mark_vortex,
          "One turn seen down the helix axis in perspective: the backbones spiral in like a",
          "tornado seen from above, every other pair as its rings. The most 'RNA + tornado' of the three."),
    "C": ("Base pair", mark_pair,
          "One G-C Watson-Crick pair seen face on: the purine's two rings and the pyrimidine's ring,",
          "its three hydrogen bonds dashed. A compact monogram, the most legible at small sizes."),
}


def icon(chains, key: str, px: int) -> Image.Image:
    scene = CONCEPTS[key][1](chains, px)
    ss = 16 if px <= 32 else (8 if px <= 128 else 4)
    return rasterise(scene, px, supersample=ss)


# ---------------------------------------------------------------------------------- the wordmark

def wordmark_scene(glyphs: dict, colour, cap: float = 100.0) -> Scene:
    """'RNAdo' set from the recorded outlines, cap height `cap`, baseline at y = 1.25 cap."""
    letters, advance = G.layout(glyphs, "RNAdo")
    k = cap / glyphs["cap_height"]
    base = 1.25 * cap
    width = advance * k
    scene = Scene(width, 1.55 * cap)
    for _, contours in letters:
        scene.fill([[(x * k, base - y * k) for x, y in c] for c in contours], colour)
    return scene


def lockup(chains, glyphs: dict, key: str, dark: bool, height: int = 160) -> Image.Image:
    """Icon and wordmark side by side (PNG, transparent background)."""
    mark = icon(chains, key, height)
    cap = height * 0.42
    word = wordmark_scene(glyphs, P.PAPER if dark else P.INK, cap)
    wimg = rasterise(word, int(round(word.width)) + 1, int(round(word.height)) + 1, 8)
    gap = int(height * 0.22)
    out = Image.new("RGBA", (height + gap + wimg.width, height), (0, 0, 0, 0))
    out.alpha_composite(mark, (0, 0))
    # optical centre: the cap height centred on the icon
    y = int(round(height / 2 - 1.25 * cap + cap / 2))
    out.alpha_composite(wimg, (height + gap, y))
    return out


# ------------------------------------------------------------------------------------- sheets

def _font(path: Optional[str], size: int):
    for p in ([path] if path else []) + [
            "/usr/share/fonts/opentype/inter/Inter-SemiBold.otf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"]:
        if p and os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def _zoom(img: Image.Image, f: int) -> Image.Image:
    return img.resize((img.width * f, img.height * f), Image.NEAREST)


def _panel(chains, key: str, bg, fg, label_font) -> Image.Image:
    """512 / 64 / 32 / 16 at 1:1 and the small ones magnified, on one background."""
    W, H = 1060, 600
    panel = Image.new("RGBA", (W, H), bg + (255,))
    d = ImageDraw.Draw(panel)
    big = icon(chains, key, 512)
    panel.alpha_composite(big, (24, 44))
    d.text((24, 12), "512 px", font=label_font, fill=fg)
    x = 570
    for px in (64, 32, 16):
        im = icon(chains, key, px)
        panel.alpha_composite(im, (x, 44 + (64 - px) // 2))
        d.text((x, 12), f"{px}", font=label_font, fill=fg)
        x += px + 40
    # magnified pixels of 32 and 16 (nearest neighbour)
    d.text((570, 140), "32 and 16 px, pixels magnified x6", font=label_font, fill=fg)
    z32 = _zoom(icon(chains, key, 32), 6)
    z16 = _zoom(icon(chains, key, 16), 6)
    panel.alpha_composite(z32, (570, 176))
    panel.alpha_composite(z16, (570 + 192 + 30, 176))
    return panel


def concept_sheet(chains, glyphs, key: str, label_path=None) -> Image.Image:
    name, _, l1, l2 = CONCEPTS[key]
    title, body, small = _font(label_path, 40), _font(label_path, 22), _font(label_path, 18)
    W = 1060 * 2 + 3 * 30
    sheet = Image.new("RGBA", (W, 1080), (233, 237, 242, 255))
    d = ImageDraw.Draw(sheet)
    d.text((30, 24), f"RNAdo concept {key}: {name}", font=title, fill=P.INK)
    d.text((30, 80), l1, font=body, fill=P.MUTED_LIGHT)
    d.text((30, 110), l2, font=body, fill=P.MUTED_LIGHT)
    sheet.alpha_composite(_panel(chains, key, P.PAGE_LIGHT, P.MUTED_LIGHT, small), (30, 160))
    sheet.alpha_composite(_panel(chains, key, P.PAGE_DARK, P.MUTED_DARK, small), (1120, 160))
    # lockups
    for i, (bg, dark) in enumerate(((P.PAGE_LIGHT, False), (P.PAGE_DARK, True))):
        box = Image.new("RGBA", (1060, 270), bg + (255,))
        lk = lockup(chains, glyphs, key, dark, 160)
        box.alpha_composite(lk, ((1060 - lk.width) // 2, 55))
        ImageDraw.Draw(box).text((16, 10), "wordmark lockup", font=small,
                                 fill=P.MUTED_DARK if dark else P.MUTED_LIGHT)
        sheet.alpha_composite(box, (30 + i * 1090, 790))
    return sheet


def comparison_sheet(chains, glyphs, label_path=None) -> Image.Image:
    title, body, small = _font(label_path, 40), _font(label_path, 24), _font(label_path, 18)
    colw = 620
    W = 30 + 3 * (colw + 30)
    sheet = Image.new("RGBA", (W, 1290), (233, 237, 242, 255))
    d = ImageDraw.Draw(sheet)
    d.text((30, 24), "RNAdo: three concepts", font=title, fill=P.INK)
    for i, key in enumerate("ABC"):
        x0 = 30 + i * (colw + 30)
        d.text((x0, 90), f"{key}  {CONCEPTS[key][0]}", font=body, fill=P.INK)
        for j, (bg, fg, dark) in enumerate(((P.PAGE_LIGHT, P.MUTED_LIGHT, False),
                                            (P.PAGE_DARK, P.MUTED_DARK, True))):
            panel = Image.new("RGBA", (colw, 520), bg + (255,))
            panel.alpha_composite(icon(chains, key, 256), (20, 20))
            x = 300
            for px in (64, 32, 16):
                panel.alpha_composite(icon(chains, key, px), (x, 20 + (64 - px) // 2))
                x += px + 30
            panel.alpha_composite(_zoom(icon(chains, key, 16), 6), (300, 130))
            pd = ImageDraw.Draw(panel)
            pd.text((300, 96), "64, 32, 16 px; 16 px magnified x6", font=small, fill=fg)
            pd.text((20, 284), "256 px", font=small, fill=fg)
            lk = lockup(chains, glyphs, key, dark, 120)
            panel.alpha_composite(lk, ((colw - lk.width) // 2, 360))
            sheet.alpha_composite(panel, (x0, 140 + j * 560))
    return sheet


def write_concepts(chains, glyphs, out: str, label_path=None) -> None:
    os.makedirs(out, exist_ok=True)
    for key in "ABC":
        path = os.path.join(out, f"rnado-concept-{key}-{CONCEPTS[key][0].lower().replace(' ', '-')}.png")
        concept_sheet(chains, glyphs, key, label_path).convert("RGB").save(path, optimize=True)
        print(f"wrote {path}")
    path = os.path.join(out, "rnado-concepts-comparison.png")
    comparison_sheet(chains, glyphs, label_path).convert("RGB").save(path, optimize=True)
    print(f"wrote {path}")
