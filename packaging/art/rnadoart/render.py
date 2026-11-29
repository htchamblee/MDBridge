"""A tiny vector scene: the same list of shapes is written as SVG and rasterised with Pillow.

Shapes are in design units (a W x H canvas, y down).  Raster images are drawn supersampled and
reduced by an exact box filter on premultiplied colour, so the result depends only on Pillow's
polygon filling (deterministic) and NumPy arithmetic.
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import List, Sequence, Tuple

import numpy as np
from PIL import Image, ImageDraw

Point = Tuple[float, float]
Colour = Tuple[int, int, int]


def hex_rgb(text: str) -> Colour:
    text = text.lstrip("#")
    return (int(text[0:2], 16), int(text[2:4], 16), int(text[4:6], 16))


def rgb_hex(c: Colour) -> str:
    return "#%02x%02x%02x" % tuple(c)


def mix(a: Colour, b: Colour, t: float) -> Colour:
    """a towards b by t (0 = a, 1 = b)."""
    return tuple(int(round(x + (y - x) * t)) for x, y in zip(a, b))  # type: ignore[return-value]


@dataclass
class Fill:
    contours: List[List[Point]]  # even-odd
    colour: Colour


@dataclass
class Stroke:
    points: List[Point]
    width: float
    colour: Colour
    closed: bool = False


@dataclass
class Disc:
    centre: Point
    radius: float
    colour: Colour


@dataclass
class RoundRect:
    box: Tuple[float, float, float, float]
    radius: float
    colour: Colour


@dataclass
class Scene:
    width: float
    height: float
    shapes: list = field(default_factory=list)

    def fill(self, contours, colour) -> None:
        if contours and isinstance(contours[0][0], (int, float, np.floating)):
            contours = [contours]
        self.shapes.append(Fill([[(float(x), float(y)) for x, y in c] for c in contours],
                                tuple(colour)))

    def stroke(self, points, width, colour, closed=False) -> None:
        self.shapes.append(Stroke([(float(x), float(y)) for x, y in points], float(width),
                                  tuple(colour), closed))

    def disc(self, centre, radius, colour) -> None:
        self.shapes.append(Disc((float(centre[0]), float(centre[1])), float(radius), tuple(colour)))

    def round_rect(self, box, radius, colour) -> None:
        self.shapes.append(RoundRect(tuple(float(v) for v in box), float(radius), tuple(colour)))

    def extend(self, other: "Scene", dx: float = 0.0, dy: float = 0.0, scale: float = 1.0) -> None:
        def tp(p):
            return (p[0] * scale + dx, p[1] * scale + dy)

        for s in other.shapes:
            if isinstance(s, Fill):
                self.shapes.append(Fill([[tp(p) for p in c] for c in s.contours], s.colour))
            elif isinstance(s, Stroke):
                self.shapes.append(Stroke([tp(p) for p in s.points], s.width * scale, s.colour,
                                          s.closed))
            elif isinstance(s, Disc):
                self.shapes.append(Disc(tp(s.centre), s.radius * scale, s.colour))
            elif isinstance(s, RoundRect):
                x0, y0, x1, y1 = s.box
                a, b = tp((x0, y0)), tp((x1, y1))
                self.shapes.append(RoundRect((a[0], a[1], b[0], b[1]), s.radius * scale, s.colour))


# ---------------------------------------------------------------------------------------- raster

def round_rect_contour(box, radius, steps=48) -> List[Point]:
    x0, y0, x1, y1 = box
    r = min(radius, (x1 - x0) / 2, (y1 - y0) / 2)
    pts: List[Point] = []
    for cx, cy, a0 in ((x1 - r, y0 + r, -90), (x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90),
                       (x0 + r, y0 + r, 180)):
        for k in range(steps + 1):
            a = math.radians(a0 + 90 * k / steps)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def _stroke(draw: ImageDraw.ImageDraw, pts: List[Point], w: float, col) -> None:
    """A polyline with round caps and joins: a quad per segment and a disc per vertex."""
    r = w / 2
    if r <= 0:
        return
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        dx, dy = x1 - x0, y1 - y0
        n = math.hypot(dx, dy)
        if n == 0:
            continue
        nx, ny = -dy / n * r, dx / n * r
        draw.polygon([(x0 + nx, y0 + ny), (x1 + nx, y1 + ny), (x1 - nx, y1 - ny),
                      (x0 - nx, y0 - ny)], fill=col)
    for (x, y) in pts:
        draw.ellipse([x - r, y - r, x + r, y + r], fill=col)


def rasterise(scene: Scene, width_px: int, height_px: int = 0, supersample: int = 8,
              background: Colour = None) -> Image.Image:
    """The scene at width_px x height_px (RGBA; transparent where nothing is drawn)."""
    height_px = height_px or int(round(width_px * scene.height / scene.width))
    W, H = width_px * supersample, height_px * supersample
    k = W / scene.width
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0) if background is None else background + (255,))
    draw = ImageDraw.Draw(img)

    def sp(p):
        return (p[0] * k, p[1] * k)

    for s in scene.shapes:
        if isinstance(s, Fill):
            col = s.colour + (255,)
            if len(s.contours) == 1:
                draw.polygon([sp(p) for p in s.contours[0]], fill=col)
            else:
                acc = np.zeros((H, W), dtype=bool)
                for c in s.contours:
                    m = Image.new("1", (W, H), 0)
                    ImageDraw.Draw(m).polygon([sp(p) for p in c], fill=1)
                    acc ^= np.asarray(m, dtype=bool)
                mask = Image.fromarray((acc * 255).astype(np.uint8), "L")
                img.paste(col, (0, 0), mask)
                draw = ImageDraw.Draw(img)
        elif isinstance(s, Stroke):
            pts: List[Point] = []
            for p in s.points:
                q = sp(p)
                if not pts or (q[0] - pts[-1][0]) ** 2 + (q[1] - pts[-1][1]) ** 2 > 1e-6:
                    pts.append(q)
            if s.closed:
                pts = pts + [pts[0]]
            _stroke(draw, pts, s.width * k, s.colour + (255,))
        elif isinstance(s, Disc):
            x, y = sp(s.centre)
            r = s.radius * k
            draw.ellipse([x - r, y - r, x + r, y + r], fill=s.colour + (255,))
        elif isinstance(s, RoundRect):
            draw.polygon([sp(p) for p in round_rect_contour(s.box, s.radius)],
                         fill=s.colour + (255,))
    return reduce_box(img, supersample)


def reduce_box(img: Image.Image, factor: int) -> Image.Image:
    if factor == 1:
        return img
    a = np.asarray(img, dtype=np.float64) / 255.0
    H, W = a.shape[0] // factor, a.shape[1] // factor
    rgb, alpha = a[..., :3] * a[..., 3:4], a[..., 3:4]
    rgb = rgb.reshape(H, factor, W, factor, 3).mean(axis=(1, 3))
    alpha = alpha.reshape(H, factor, W, factor, 1).mean(axis=(1, 3))
    out_rgb = np.where(alpha > 0, rgb / np.maximum(alpha, 1e-12), 0.0)
    out = np.concatenate([out_rgb, alpha], axis=2)
    return Image.fromarray(np.clip(np.rint(out * 255.0), 0, 255).astype(np.uint8), "RGBA")


# ------------------------------------------------------------------------------------------- SVG

def _f(v: float) -> str:
    s = "%.2f" % v
    s = s.rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


def _pts(points: Sequence[Point]) -> str:
    return " ".join(_f(x) + "," + _f(y) for x, y in points)


def to_svg(scene: Scene, title: str = "") -> str:
    out = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %s %s" width="%s" height="%s">'
           % (_f(scene.width), _f(scene.height), _f(scene.width), _f(scene.height))]
    if title:
        out.append("<title>%s</title>" % title)
    for s in scene.shapes:
        if isinstance(s, Fill):
            d = " ".join("M" + _pts(c) + "Z" for c in s.contours)
            rule = ' fill-rule="evenodd"' if len(s.contours) > 1 else ""
            out.append('<path d="%s" fill="%s"%s/>' % (d, rgb_hex(s.colour), rule))
        elif isinstance(s, Stroke):
            tag = "polygon" if s.closed else "polyline"
            out.append('<%s points="%s" fill="none" stroke="%s" stroke-width="%s" '
                       'stroke-linecap="round" stroke-linejoin="round"/>'
                       % (tag, _pts(s.points), rgb_hex(s.colour), _f(s.width)))
        elif isinstance(s, Disc):
            out.append('<circle cx="%s" cy="%s" r="%s" fill="%s"/>'
                       % (_f(s.centre[0]), _f(s.centre[1]), _f(s.radius), rgb_hex(s.colour)))
        elif isinstance(s, RoundRect):
            x0, y0, x1, y1 = s.box
            out.append('<rect x="%s" y="%s" width="%s" height="%s" rx="%s" fill="%s"/>'
                       % (_f(x0), _f(y0), _f(x1 - x0), _f(y1 - y0), _f(s.radius),
                          rgb_hex(s.colour)))
    out.append("</svg>")
    return "\n".join(out) + "\n"
