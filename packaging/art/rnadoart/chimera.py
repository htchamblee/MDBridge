"""MDBridge's icon: a D/L chimeric RNA duplex seen side on, D-RNA on the left, L-RNA on the right.

The left half is pairs 2-8 of MDBridge's own A-form model (packaging/art/rnado-model.pdb); the
right half is its exact mirror image in the plane perpendicular to the helix axis midway between
pairs 8 and 9.  The mirror image of D-RNA is L-RNA, so the right half is a left-handed L-RNA duplex
with the same geometry; the two halves meet at the mirror plane, where the handedness changes.
The camera is orthographic and looks across the helix axis, which runs left to right.  The
backbones are ribbons through the C4' atoms; each drawn base pair is a rung from C4' to C4', half
in each strand's base colour.  As in RNAdo's mark, a nearer shape is set off by a thin gap in the
tile's colour and the far shapes fade into the tile.
"""

from __future__ import annotations

from typing import List

import numpy as np

from . import model as M
from . import palette as P
from .mark import FULL_BLEED, SIZE, TILE_BOX, TILE_RADIUS, Fit
from .render import Scene, mix

FIRST = 2   # first pair of the model drawn
HALF = 7    # pairs on each side of the mirror plane


def _mirror(z0: float):
    def f(p):
        return np.asarray(p) * np.array([1.0, 1.0, -1.0]) + np.array([0.0, 0.0, 2.0 * z0])
    return f


def icon_scene(chains, px: int = 1024) -> Scene:
    """The icon, drawn for px x px: from 32 px down bolder lines, every other rung, a full-bleed tile."""
    bold = px <= 32
    seg = M.pairs(chains)[FIRST:FIRST + HALF + 1]
    s1 = [a for a, _ in seg]
    s2 = [b for _, b in seg]

    def axial(pr):
        return float(np.mean([pr[0].atoms["C4'"][2], pr[1].atoms["C4'"][2]]))

    z0 = (axial(seg[-2]) + axial(seg[-1])) / 2  # the mirror plane
    sgn = 1.0 if axial(seg[-1]) > axial(seg[-2]) else -1.0
    mirror = _mirror(z0)

    def trace(strand):
        t = M.catmull_rom(np.array([r.atoms["C4'"] for r in strand]), 24)
        return t[(t[:, 2] - z0) * sgn <= 0]  # the D half ends at the mirror plane

    centre = np.array([0.0, 0.0, z0])  # on the helix axis (the model's z axis)
    # helix axis -> screen x (the D half on the left), model x -> screen y
    cam = M.Camera(np.array([[0.0, 0.0, sgn], [1.0, 0.0, 0.0], [0.0, 1.0, 0.0]]), centre, 0.0)

    curves = []
    for strand, colour in ((s1, P.CORAL), (s2, P.BLUE)):
        t = trace(strand)
        curves.append((cam.project(t), colour))
        curves.append((cam.project(np.array([mirror(p) for p in t[::-1]])), colour))
    box = (40, 250, 984, 774) if bold else (100, 300, 924, 724)
    fit = Fit(np.vstack([p[:, :2] for p, _ in curves]), box)
    depths = np.concatenate([p[:, 2] for p, _ in curves])
    dmin, dmax = float(depths.min()), float(depths.max())

    def fade(d: float) -> float:
        return 0.55 * (dmax - d) / (dmax - dmin)

    ribbon = (84.0 if bold else 44.0) * (box[2] - box[0]) / 824.0
    gap = ribbon * 0.35
    items: List[tuple] = []  # (depth, points, width, colour, nearer neighbours to redraw)
    for p3, colour in curves:
        pieces = []
        for i in range(0, len(p3) - 1, 5):
            j = min(len(p3) - 1, i + 5)
            pieces.append(([fit(p) for p in p3[i:j + 1]], float(p3[i:j + 1, 2].mean())))
        for n, (piece, d) in enumerate(pieces):
            near = [pieces[m] for m in range(n - 4, n + 5)
                    if m != n and 0 <= m < len(pieces) and pieces[m][1] <= d]
            items.append((d, piece, ribbon, colour, near))
    for k, (a, b) in enumerate(seg[:-1]):
        if bold and k % 2:
            continue
        for f in (lambda p: p, mirror):
            pa, pb = cam.project(f(a.atoms["C4'"])), cam.project(f(b.atoms["C4'"]))
            d = float((pa[2] + pb[2]) / 2)
            mid = ((pa[0] + pb[0]) / 2, (pa[1] + pb[1]) / 2)
            items.append((d, [fit(pa), fit(mid)], ribbon * 0.5, P.CORAL_BASE, []))
            items.append((d, [fit(mid), fit(pb)], ribbon * 0.5, P.BLUE_BASE, []))

    scene = Scene(SIZE, SIZE)
    if bold:
        scene.round_rect(FULL_BLEED, 200.0, P.TILE)
    else:
        scene.round_rect(TILE_BOX, TILE_RADIUS, P.TILE)
    for d, pts, w, colour, near in sorted(items, key=lambda it: it[0]):
        scene.stroke(pts, w + 2 * gap, P.TILE)
        for npts, nd in sorted(near, key=lambda it: it[1]):
            scene.stroke(npts, w, mix(colour, P.TILE, fade(nd)))
        scene.stroke(pts, w, mix(colour, P.TILE, fade(d)))
    return scene
