"""The files: icon PNGs, ICO and SVG, the wordmark lockups, and a review sheet (not committed)."""

from __future__ import annotations

import io
import os
from typing import Dict, List, Optional

from PIL import Image, ImageDraw, ImageFont

from . import glyphs as G
from . import mark
from . import palette as P
from .render import Scene, rasterise, to_svg

PNG_SIZES = (16, 24, 32, 48, 64, 128, 256, 512)
ICO_SIZES = (16, 24, 32, 48, 64, 128, 256)


def icon(chains, px: int) -> Image.Image:
    """The icon at px x px, drawn for that size (supersampled 16x up to 64 px, 8x up to 128 px)."""
    ss = 16 if px <= 64 else (8 if px <= 128 else 4)
    return rasterise(mark.icon_scene(chains, px), px, supersample=ss)


def wordmark_scene(glyphs: dict, colour, cap: float) -> Scene:
    """'RNAdo' from the recorded outlines: cap height `cap`, baseline at y = 1.25 cap."""
    letters, advance = G.layout(glyphs, "RNAdo")
    k = cap / glyphs["cap_height"]
    base = 1.25 * cap
    scene = Scene(advance * k, 1.55 * cap)
    for _, contours in letters:
        scene.fill([[(x * k, base - y * k) for x, y in c] for c in contours], colour)
    return scene


def lockup_scene(chains, glyphs: dict, text_colour) -> Scene:
    """The icon (its large drawing, 256 units high) and the wordmark, the cap height centred on the
    icon and set at 0.42 of its height."""
    h = 256.0
    cap = 0.42 * h
    gap = 0.22 * h
    word = wordmark_scene(glyphs, text_colour, cap)
    scene = Scene(h + gap + word.width, h)
    scene.extend(mark.icon_scene(chains, 1024), scale=h / mark.SIZE)
    scene.extend(word, dx=h + gap, dy=h / 2 - 1.25 * cap + cap / 2)
    return scene


def _png_bytes(img: Image.Image) -> bytes:
    buf = io.BytesIO()
    img.save(buf, format="PNG", optimize=True)
    return buf.getvalue()


def _ico_bytes(frames: Dict[int, Image.Image]) -> bytes:
    buf = io.BytesIO()
    big = frames[max(frames)]
    big.save(buf, format="ICO", sizes=[(s, s) for s in sorted(frames)],
             append_images=[frames[s] for s in sorted(frames) if frames[s] is not big])
    return buf.getvalue()


LOCKUP_WIDTH = 1040  # px: RNAdo's About box shows it 520 px wide, so it is sharp at 200 %


def files(chains, glyphs: dict) -> Dict[str, bytes]:
    """Every file of data/icons/rnado*, by name."""
    out: Dict[str, bytes] = {}
    frames = {px: icon(chains, px) for px in PNG_SIZES}
    for px in PNG_SIZES:
        out[f"rnado-{px}.png"] = _png_bytes(frames[px])
    out["rnado.ico"] = _ico_bytes({px: frames[px] for px in ICO_SIZES})
    out["rnado.svg"] = to_svg(mark.icon_scene(chains, 1024), "RNAdo").encode("utf-8")
    for name, colour in (("rnado-wordmark", P.INK), ("rnado-wordmark-dark", P.PAPER)):
        scene = lockup_scene(chains, glyphs, colour)
        out[name + ".svg"] = to_svg(scene, "RNAdo").encode("utf-8")
        out[name + ".png"] = _png_bytes(rasterise(scene, LOCKUP_WIDTH, supersample=4))
    return out


# ------------------------------------------------------------------------------- review sheet

def _font(size: int):
    for p in ("/usr/share/fonts/opentype/inter/Inter-SemiBold.otf",
              "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"):
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def review_sheet(icon_dir: str) -> Image.Image:
    """Every committed size at 1:1 and magnified, and the lockups, on light and dark pages."""
    title, small = _font(36), _font(17)
    W = 1900
    sheet = Image.new("RGBA", (W, 1620), (233, 237, 242, 255))
    d = ImageDraw.Draw(sheet)
    d.text((30, 22), "RNAdo: the icon and wordmark (data/icons/rnado*)", font=title, fill=P.INK)
    imgs = {px: Image.open(os.path.join(icon_dir, f"rnado-{px}.png")).convert("RGBA")
            for px in PNG_SIZES}
    for row, (bg, fg) in enumerate(((P.PAGE_LIGHT, P.MUTED_LIGHT), (P.PAGE_DARK, P.MUTED_DARK))):
        y0 = 80 + row * 560
        panel = Image.new("RGBA", (W - 60, 540), bg + (255,))
        pd = ImageDraw.Draw(panel)
        x = 20
        for px in (512, 256, 128, 64, 48, 32, 24, 16):
            panel.alpha_composite(imgs[px], (x, 40))
            pd.text((x, 12), f"{px}", font=small, fill=fg)
            x += px + 24
        x = 20 + 512 + 24
        y = 40 + 256 + 40
        pd.text((x, y - 26), "magnified: 16 x8, 24 x6, 32 x4, 48 x3", font=small, fill=fg)
        for px, z in ((16, 8), (24, 6), (32, 4), (48, 3)):
            panel.alpha_composite(imgs[px].resize((px * z, px * z), Image.NEAREST), (x, y))
            x += px * z + 24
        sheet.alpha_composite(panel, (30, y0))
    for i, (name, bg, fg) in enumerate((("rnado-wordmark.png", P.PAGE_LIGHT, P.MUTED_LIGHT),
                                        ("rnado-wordmark-dark.png", P.PAGE_DARK, P.MUTED_DARK))):
        box = Image.new("RGBA", ((W - 90) // 2, 380), bg + (255,))
        lk = Image.open(os.path.join(icon_dir, name)).convert("RGBA")
        lk = lk.resize((lk.width * 3 // 4, lk.height * 3 // 4), Image.LANCZOS)
        box.alpha_composite(lk, ((box.width - lk.width) // 2, (box.height - lk.height) // 2 + 10))
        ImageDraw.Draw(box).text((14, 10), name + " (75 %)", font=small, fill=fg)
        sheet.alpha_composite(box, (30 + i * (box.width + 30), 1210))
    return sheet


def write(chains, glyphs: dict, out_dir: str, check: bool = False) -> List[str]:
    """Write (or with check=True, compare) the files; returns the names that differ."""
    os.makedirs(out_dir, exist_ok=True)
    differ = []
    for name, data in sorted(files(chains, glyphs).items()):
        path = os.path.join(out_dir, name)
        old: Optional[bytes] = None
        if os.path.exists(path):
            with open(path, "rb") as fh:
                old = fh.read()
        if old != data:
            differ.append(name)
            if not check:
                with open(path, "wb") as fh:
                    fh.write(data)
    return differ
