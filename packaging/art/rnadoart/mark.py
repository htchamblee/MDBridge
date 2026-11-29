"""RNAdo's mark: the A-form model seen down its helix axis, in perspective (the 'vortex').

The camera looks along the model's helix axis from strand 1's 5' end; perspective makes the
nearer pairs larger, so the two backbones spiral inwards like a tornado seen from above.  The
backbones are ribbons through the C1' atoms; each drawn base is its real ring atoms projected
(purines: the six- and the five-membered ring; pyrimidines: the six-membered ring), joined to its
backbone by the glycosidic bond (C1'-N9 / C1'-N1).  Everything is drawn back to front; a nearer
shape is set off from what lies behind it by a thin gap in the tile's colour, and the far shapes
fade into the tile.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import List, Optional, Sequence, Tuple

import numpy as np

from . import model as M
from . import palette as P
from .render import Scene, mix

SIZE = 1024.0  # design units of the square canvas
TILE_BOX = (32.0, 32.0, SIZE - 32.0, SIZE - 32.0)
TILE_RADIUS = 224.0
FULL_BLEED = (0.0, 0.0, SIZE, SIZE)


@dataclass
class Item:
    depth: float
    shapes: List[tuple] = field(default_factory=list)  # (Scene method, args)

    def add(self, kind, *args):
        self.shapes.append((kind, args))


class Fit:
    """Maps camera coordinates (x, y up) to the canvas (y down) so that points fill a box."""

    def __init__(self, xy: np.ndarray, box: Sequence[float]):
        x0, y0, x1, y1 = box
        lo, hi = xy.min(axis=0), xy.max(axis=0)
        self.k = min((x1 - x0) / (hi[0] - lo[0]), (y1 - y0) / (hi[1] - lo[1]))
        cx, cy = (lo + hi) / 2
        self.ox = (x0 + x1) / 2 - cx * self.k
        self.oy = (y0 + y1) / 2 + cy * self.k

    def __call__(self, p) -> Tuple[float, float]:
        return (self.ox + p[0] * self.k, self.oy - p[1] * self.k)


@dataclass
class Style:
    """What is drawn and how (lengths in design units; widths are those of the nearest shapes)."""
    first: int = 2                     # first pair of the model drawn
    count: int = 10                    # pairs whose backbone is drawn
    bases: Tuple[int, ...] = ()        # pairs (model indices) whose bases are drawn
    distance: float = 40.0             # camera distance from the drawn turn's centre, in angstrom
    box: Tuple[float, float, float, float] = (170, 170, 854, 854)  # the drawing fills this box
    ribbon: float = 32.0               # backbone width
    ring: float = 12.0                 # ring bond width
    glyco: float = 12.0                # glycosidic bond width
    gap: float = 11.0                  # gap around nearer shapes
    fade: float = 0.5                  # the farthest shapes mixed this much with the tile
    fade_steps: int = 0                # 0: continuous fade, else that many levels
    tile_box: Tuple[float, float, float, float] = TILE_BOX
    tile_radius: float = TILE_RADIUS
    tile: tuple = P.TILE
    colours: Tuple[tuple, tuple] = (P.CORAL, P.BLUE)
    base_colours: Tuple[tuple, tuple] = (P.CORAL_BASE, P.BLUE_BASE)
    rejoin: int = 4                    # ribbon pieces a nearer piece redraws after its gap


def _camera(chains, st: Style) -> Tuple[M.Camera, list, list]:
    prs = M.pairs(chains)[st.first:st.first + st.count]
    strands = ([a for a, _ in prs], [b for _, b in prs][::-1])
    xyz = np.array([v for s in strands for r in s for v in r.atoms.values()])
    centre = xyz.mean(axis=0)
    centre[:2] = 0.0  # on the helix axis (the model's z axis), which the camera looks along
    # the camera's z is the model's z: the viewer is on the side of strand 1's 5' end
    cam = M.Camera(np.eye(3), centre, st.distance)
    return cam, prs, strands


def vortex_scene(chains, st: Style) -> Scene:
    cam, prs, strands = _camera(chains, st)
    base_ids = {id(r) for i, pr in enumerate(prs) if st.first + i in st.bases for r in pr}

    def trace_of(strand):
        return M.catmull_rom(np.array([r.atoms["C1'"] for r in strand]), 24)

    traces = [trace_of(s) for s in strands]
    drawn = [cam.project(t)[:, :2] for t in traces]
    drawn += [cam.project(np.array([r.atoms[a] for a in r.outline() + ("C1'",)]))[:, :2]
              for s in strands for r in s if id(r) in base_ids]
    fit = Fit(np.vstack(drawn), st.box)
    depths = cam.project(np.array([v for s in strands for r in s for v in r.atoms.values()]))[:, 2]
    dmin, dmax = float(depths.min()), float(depths.max())

    def fade_of(depth: float) -> float:
        t = min(1.0, max(0.0, (dmax - depth) / (dmax - dmin)))
        if st.fade_steps:
            t = round(t * st.fade_steps) / st.fade_steps
        return t * st.fade

    def scale_of(depth: float) -> float:
        """Perspective scale relative to the nearest atoms (widths shrink with distance)."""
        d = cam.distance
        return (d - dmax) / (d - depth)

    items: List[Item] = []
    for k, (strand, curve) in enumerate(zip(strands, traces)):
        colour, base_colour = st.colours[k], st.base_colours[k]
        p3 = cam.project(curve)
        pts = [fit(p) for p in p3]
        # the ribbon in short pieces, each at its own depth.  A nearer piece's gap would notch the
        # farther pieces it joins, so the nearer piece redraws them after its gap.
        step = 6
        pieces = []
        for i in range(0, len(curve) - 1, step):
            j = min(len(curve) - 1, i + step)
            d = float(p3[i:j + 1, 2].mean())
            pieces.append((pts[i:j + 1], d, st.ribbon * scale_of(d),
                           mix(colour, st.tile, fade_of(d))))
        for n, (seg, d, w, col) in enumerate(pieces):
            it = Item(d)
            it.add("stroke", seg, w + 2 * st.gap, st.tile)
            near = [m for m in range(n - st.rejoin, n + st.rejoin + 1)
                    if m != n and 0 <= m < len(pieces) and pieces[m][1] <= d]
            for m in sorted(near, key=lambda m: pieces[m][1]):
                nseg, _, nw, ncol = pieces[m]
                it.add("stroke", nseg, nw, ncol)
            it.add("stroke", seg, w, col)
            items.append(it)
        for r in strand:
            if id(r) not in base_ids:
                continue
            d = float(cam.project(np.array([r.atoms[a] for a in r.outline()]))[:, 2].mean())
            f, sc = fade_of(d), scale_of(d)
            it = Item(d)
            gly = [fit(cam.project(r.atoms[a])) for a in (r.glyco, "C1'")]
            outline = [fit(cam.project(r.atoms[a])) for a in r.outline()]
            # the gap: around the ring system and the base half of the glycosidic bond
            half = [gly[0], ((gly[0][0] + gly[1][0]) / 2, (gly[0][1] + gly[1][1]) / 2)]
            if st.glyco:
                it.add("stroke", half, st.glyco * sc + 2 * st.gap, st.tile)
            it.add("stroke", outline, st.ring * sc + 2 * st.gap, st.tile, True)
            it.add("fill", outline, st.tile)
            if st.glyco:
                it.add("stroke", gly, st.glyco * sc, mix(colour, st.tile, f))
            for ring in r.rings():
                poly = [fit(cam.project(r.atoms[a])) for a in ring]
                it.add("stroke", poly, st.ring * sc, mix(base_colour, st.tile, f), True)
            items.append(it)

    scene = Scene(SIZE, SIZE)
    scene.round_rect(st.tile_box, st.tile_radius, st.tile)
    for it in sorted(items, key=lambda i: i.depth):
        for kind, args in it.shapes:
            getattr(scene, kind)(*args)
    return scene


# --------------------------------------------------------------------------------- size tiers

# The drawings per size.  128 px and up: one turn (pairs 2-11) with every other pair's bases.
LARGE = Style(bases=(2, 4, 6, 8, 10))
# 48 and 64 px: the same spiral, only the nearest pair, bolder lines (the far pairs' rings would
# be under a pixel wide).
MEDIUM = Style(bases=(2,), ribbon=92, ring=46, glyco=44, gap=32, fade=0.42,
               box=(118, 118, 906, 906))
# 24 and 32 px: as MEDIUM, bolder still, on a full-bleed tile, with two fade levels.
SMALL = Style(bases=(2,), ribbon=112, ring=60, glyco=54, gap=38, fade=0.4, fade_steps=1,
              box=(70, 70, 954, 954), tile_box=FULL_BLEED, tile_radius=200)
# 16 px: a closer camera on a shorter piece (pairs 2-10), so the nearest pair is larger, and the
# pyrimidine's ring keeps a hole of a pixel; no glycosidic bonds.
TINY = Style(bases=(2,), count=9, distance=28, ribbon=120, ring=80, glyco=0, gap=44, fade=0.4,
             fade_steps=1, box=(70, 70, 954, 954), tile_box=FULL_BLEED, tile_radius=200)


def style_for(px: int) -> Style:
    if px >= 128:
        return LARGE
    if px >= 48:
        return MEDIUM
    return SMALL if px >= 24 else TINY


def icon_scene(chains, px: int = 1024) -> Scene:
    return vortex_scene(chains, style_for(px))
