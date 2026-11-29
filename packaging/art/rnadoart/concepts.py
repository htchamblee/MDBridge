"""The marks: each draws the real A-form model into a 1024 x 1024 scene."""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import List, Optional, Sequence, Tuple

import numpy as np

from . import model as M
from . import palette as P
from .render import Scene, mix

SIZE = 1024.0
TILE_BOX = (32.0, 32.0, SIZE - 32.0, SIZE - 32.0)
TILE_RADIUS = 224.0


@dataclass
class Item:
    depth: float
    shapes: List[tuple] = field(default_factory=list)  # (Scene method, args)

    def add(self, kind, *args):
        self.shapes.append((kind, args))


def emit(scene: Scene, items: List[Item]) -> None:
    for it in sorted(items, key=lambda i: i.depth):
        for kind, args in it.shapes:
            getattr(scene, kind)(*args)


class Fit:
    """Maps camera (x, y up) to canvas (y down) so that given points fill a box."""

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
    """How a piece of the duplex is drawn (design units of the 1024 canvas)."""
    first: int = 0                     # first pair drawn
    count: int = 11                    # pairs drawn (11 = one turn)
    every: int = 1                     # bases of every n-th pair (1 = all)
    box: Tuple[float, float, float, float] = (150, 150, 874, 874)
    trace_atom: str = "C1'"            # the backbone ribbon runs through these atoms
    extend: float = 0.0                # ribbon extended past the end residues (fraction of a step)
    ribbon: float = 30.0
    ribbon_taper: float = 0.0          # ribbon width lost from near to far (fraction)
    gap: float = 10.0                  # background-coloured gap around nearer shapes
    glyco: float = 16.0                # the glycosidic bond (C1'-N)
    ring_gap: float = 8.0              # between the fused purine rings
    ring_style: str = "fill"           # fill: inset solid rings; round: solid, rounded corners;
                                       # outline: hollow rings (bonds as strokes)
    ring_stroke: float = 12.0          # corner rounding (round) or bond width (outline)
    fade: float = 0.55                 # far shapes mixed this much with the background
    fade_steps: int = 0                # 0: continuous, else quantised levels
    background: tuple = P.TILE
    colours: Tuple[tuple, tuple] = (P.CORAL, P.BLUE)
    base_colours: Tuple[tuple, tuple] = (P.CORAL_BASE, P.BLUE_BASE)
    bases: bool = True
    ribbons: bool = True
    far_gap: float = 0.0               # gaps at the far end narrowed by this fraction
    rejoin: int = 4                    # ribbon pieces a nearer piece redraws after its gap
    tile_box: Tuple[float, float, float, float] = TILE_BOX
    tile_radius: float = TILE_RADIUS
    tile: bool = True
    only: Optional[Tuple[int, ...]] = None  # bases of these pairs only (model pair indices)


def duplex_items(chains, rotation: np.ndarray, st: Style, distance: float = 0.0,
                 centre: Optional[np.ndarray] = None, fit: Optional[Fit] = None) -> Tuple[List[Item], Fit, M.Camera]:
    prs = M.pairs(chains)[st.first:st.first + st.count]
    strands = ([a for a, _ in prs], [b for _, b in prs][::-1])
    xyz = np.array([v for s in strands for r in s for v in r.atoms.values()])
    if centre is None:
        centre = xyz.mean(axis=0)
        centre[:2] = 0.0  # on the helix axis (the model's z axis)
    cam = M.Camera(rotation, centre, distance)
    proj = cam.project(xyz)
    dmin, dmax = float(proj[:, 2].min()), float(proj[:, 2].max())
    chosen = [i for i in range(len(prs)) if i % st.every == 0]
    if st.only is not None:
        chosen = [i - st.first for i in st.only if 0 <= i - st.first < len(prs)]
    pair_ids = {id(prs[i][0]) for i in chosen} | {id(prs[i][1]) for i in chosen}

    def trace_of(strand):
        trace = np.array([r.atoms[st.trace_atom] for r in strand])
        if st.extend:
            trace = np.vstack([trace[0] + (trace[0] - trace[1]) * st.extend, trace,
                               trace[-1] + (trace[-1] - trace[-2]) * st.extend])
        return M.catmull_rom(trace, 24)

    drawn = [cam.project(trace_of(s))[:, :2] for s in strands] if st.ribbons else []
    if st.bases:
        extra = ("C1'",) if st.glyco > 0 else ()
        drawn += [cam.project(np.array([r.atoms[a] for a in r.outline() + extra]))[:, :2]
                  for s in strands for r in s if id(r) in pair_ids]
    if fit is None:
        fit = Fit(np.vstack(drawn), st.box)

    def fade_of(depth: float) -> float:
        t = (dmax - depth) / (dmax - dmin) if dmax > dmin else 0.0
        t = min(1.0, max(0.0, t))
        if st.fade_steps:
            t = round(t * st.fade_steps) / st.fade_steps
        return t * st.fade

    def gap_of(depth: float) -> float:
        """Gaps narrow towards the back (far shapes are fainter and need less separation)."""
        if not st.fade:
            return st.gap
        return st.gap * (1.0 - st.far_gap * fade_of(depth) / st.fade)

    def scale_of(depth: float) -> float:
        if not distance:
            return 1.0
        return distance / (distance - depth) / (distance / (distance - dmax))

    items: List[Item] = []
    for k, strand in enumerate(strands):
        colour, base_col = st.colours[k], st.base_colours[k]
        curve = trace_of(strand) if st.ribbons else np.zeros((1, 3))
        p3 = cam.project(curve)
        pts = [fit(p) for p in p3]
        # the ribbon in short pieces, each at its own depth.  A nearer piece's gap would notch the
        # farther neighbour it joins, so the nearer piece redraws that neighbour's end after its gap.
        step = 6
        pieces = []
        for i in range(0, len(curve) - 1, step):
            j = min(len(curve) - 1, i + step)
            d = float(p3[i:j + 1, 2].mean())
            w = st.ribbon * scale_of(d) * (1 - st.ribbon_taper * fade_of(d) / max(st.fade, 1e-9))
            pieces.append((pts[i:j + 1], d, w, mix(colour, st.background, fade_of(d))))
        for n, (seg, d, w, col) in enumerate(pieces):
            it = Item(d)
            it.add("stroke", seg, w + 2 * gap_of(d), st.background)
            near = [m for m in range(n - st.rejoin, n + st.rejoin + 1)
                    if m != n and 0 <= m < len(pieces) and pieces[m][1] <= d]
            for m in sorted(near, key=lambda m: pieces[m][1]):
                nseg, _, nw, ncol = pieces[m]
                it.add("stroke", nseg, nw, ncol)
            it.add("stroke", seg, w, col)
            items.append(it)
        if not st.bases:
            continue
        for r in strand:
            if id(r) not in pair_ids:
                continue
            ring_xyz = np.array([r.atoms[a] for a in r.outline()])
            d = float(cam.project(ring_xyz)[:, 2].mean())
            f = fade_of(d)
            sc = scale_of(d)
            it = Item(d)
            gly = [fit(cam.project(r.atoms[a])) for a in (r.glyco, "C1'")]
            outline = [fit(cam.project(r.atoms[a])) for a in r.outline()]
            half = [gly[0], ((gly[0][0] + gly[1][0]) / 2, (gly[0][1] + gly[1][1]) / 2)]
            it.add("stroke", half, st.glyco * sc + 2 * gap_of(d), st.background)
            bcol = mix(base_col, st.background, f)
            rs = st.ring_stroke * sc
            pad = rs if st.ring_style != "fill" else 0.0
            it.add("stroke", outline, 2 * gap_of(d) + pad, st.background, True)
            it.add("fill", outline, st.background)
            it.add("stroke", gly, st.glyco * sc, mix(colour, st.background, f))
            if st.ring_style == "fill":
                for ring in r.rings():
                    poly = np.array([fit(cam.project(r.atoms[a])) for a in ring])
                    it.add("fill", [tuple(p) for p in M.inset(poly, st.ring_gap * sc / 2)], bcol)
            elif st.ring_style == "round":
                it.add("fill", outline, bcol)
                it.add("stroke", outline, rs, bcol, True)
                if r.purine:
                    c4, c5 = (fit(cam.project(r.atoms[a])) for a in ("C4", "C5"))
                    v = np.subtract(c5, c4)
                    n = np.linalg.norm(v)
                    if n > 1e-6:
                        v = v / n * (rs * 0.6)
                        it.add("stroke", [tuple(np.subtract(c4, v)), tuple(np.add(c5, v))],
                               st.ring_gap * sc, st.background)
            elif st.ring_style == "bar":  # small sizes: the base as one bar along its long axis
                ring_pts = np.array(outline)
                g = np.array(gly[0])
                far = ring_pts[np.argmax(np.linalg.norm(ring_pts - g, axis=1))]
                it.add("stroke", [tuple(g), tuple(far)], rs, bcol)
            else:  # outline
                for ring in r.rings():
                    poly = [fit(cam.project(r.atoms[a])) for a in ring]
                    it.add("stroke", poly, rs, bcol, True)
            items.append(it)
    return items, fit, cam


def tile(scene: Scene, colour=P.TILE, box=TILE_BOX, radius=TILE_RADIUS) -> None:
    if colour is not None:
        scene.round_rect(box, radius, colour)


# ------------------------------------------------------------------------- A: the helix, side on

def helix_scene(chains, tilt=30.0, azimuth=0.0, roll=0.0, style: Style = None) -> Scene:
    st = style or Style()
    rot = M.rot_z(roll) @ M.rot_x(tilt) @ M.AXIS_UP @ M.rot_z(azimuth)
    items, _, _ = duplex_items(chains, rot, st)
    scene = Scene(SIZE, SIZE)
    if st.tile:
        tile(scene, st.background, st.tile_box, st.tile_radius)
    emit(scene, items)
    return scene


# --------------------------------------------------------------- B: the vortex, down the axis

def vortex_scene(chains, tilt=15.0, azimuth=0.0, distance=60.0, style: Style = None,
                 from_top: bool = True) -> Scene:
    st = style or Style()
    flip = np.eye(3) if from_top else M.rot_x(180)
    rot = M.rot_x(-tilt) @ M.rot_z(azimuth) @ flip
    items, _, _ = duplex_items(chains, rot, st, distance)
    scene = Scene(SIZE, SIZE)
    if st.tile:
        tile(scene, st.background, st.tile_box, st.tile_radius)
    emit(scene, items)
    return scene


# ------------------------------------------------------------ C: one base pair, face on (monogram)

def pair_frame(chains, index: int) -> np.ndarray:
    """Rotation whose camera z is the normal of pair `index` (mean of the two base planes) and whose
    camera x runs from strand 1's C1' to strand 2's C1'."""
    a, b = M.pairs(chains)[index]
    normals = []
    for r in (a, b):
        pts = np.array([r.atoms[x] for x in r.outline()])
        c = pts - pts.mean(axis=0)
        n = np.linalg.svd(c)[2][2]
        normals.append(n)
    if normals[0] @ normals[1] < 0:
        normals[1] = -normals[1]
    n = normals[0] + normals[1]
    n /= np.linalg.norm(n)
    if n @ np.array([0, 0, 1.0]) < 0:  # look down the helix axis (from strand 1's 5' end)
        n = -n
    x = b.atoms["C1'"] - a.atoms["C1'"]
    x -= (x @ n) * n
    x /= np.linalg.norm(x)
    y = np.cross(n, x)
    return np.array([x, y, n])


def pair_scene(chains, index=5, before=1, after=1, style: Style = None, spin: float = 0.0,
               distance: float = 0.0) -> Scene:
    st = style or Style()
    rot = M.rot_z(spin) @ pair_frame(chains, index)
    st.first = index - before
    st.count = before + after + 1
    centre = np.mean([r.atoms["C1'"] for r in M.pairs(chains)[index]], axis=0)
    items, _, _ = duplex_items(chains, rot, st, distance, centre=centre)
    scene = Scene(SIZE, SIZE)
    if st.tile:
        tile(scene, st.background, st.tile_box, st.tile_radius)
    emit(scene, items)
    return scene


def wheel_scene(chains, index=10, style: Style = None, ring_atom: str = "P", ring_width: float = 40,
                ring_colour=None, down: bool = True, ring_split: bool = False) -> Scene:
    """The helix seen along its axis: the backbone cylinder (radius of the ring atoms) as a ring
    and one base pair at its real, off-axis place."""
    st = style or Style()
    a, b = M.pairs(chains)[index]
    mid = (a.atoms["C1'"] + b.atoms["C1'"]) / 2
    # camera: z = helix axis; x along C1'(a) -> C1'(b); the pair below the centre when `down`
    x = b.atoms["C1'"] - a.atoms["C1'"]
    x[2] = 0
    x /= np.linalg.norm(x)
    z = np.array([0, 0, 1.0])
    y = np.cross(z, x)
    if (np.array([mid[0], mid[1], 0]) @ y > 0) == down:
        x, y = -x, -y
    rot = np.array([x, y, z])
    centre = np.array([0, 0, mid[2]])
    radius = float(np.mean([np.hypot(*r.atoms[ring_atom][:2]) for s in M.pairs(chains)
                            for r in s if ring_atom in r.atoms]))
    st.first, st.count, st.only = index, 1, (index,)
    st.fade = 0.0
    st.bases = True
    st.ribbons = False
    # fit the ring (and so the pair inside it) into the box
    ang = np.linspace(0, 2 * np.pi, 361)
    ring = np.stack([radius * np.cos(ang), radius * np.sin(ang)], axis=1)
    fit = Fit(ring, st.box)
    items, _, _ = duplex_items(chains, rot, st, centre=centre, fit=fit)
    scene = Scene(SIZE, SIZE)
    if st.tile:
        tile(scene, st.background, st.tile_box, st.tile_radius)
    pts = [fit(p) for p in ring]
    rc = ring_colour or mix(P.PAPER, st.background, 0.15)
    scene.stroke(pts, ring_width, rc, True)
    emit(scene, items)
    return scene


HBONDS = {("G", "C"): (("O6", "N4"), ("N1", "N3"), ("N2", "O2")),
          ("C", "G"): (("N4", "O6"), ("N3", "N1"), ("O2", "N2")),
          ("A", "U"): (("N6", "O4"), ("N1", "N3")),
          ("U", "A"): (("O4", "N6"), ("N3", "N1"))}


def monogram_scene(chains, index=0, spin=0.0, style: Style = None, hbond_width=18.0,
                   hbond_colour=None, hbond_fraction=0.42) -> Scene:
    """One Watson-Crick pair seen face on (normal to its base planes), its hydrogen bonds dashed."""
    st = style or Style()
    rot = M.rot_z(spin) @ pair_frame(chains, index)
    a, b = M.pairs(chains)[index]
    st.first, st.count, st.only = index, 1, (index,)
    st.fade, st.ribbons = 0.0, False
    centre = np.mean([v for r in (a, b) for k, v in r.atoms.items() if k in r.outline()], axis=0)
    items, fit, cam = duplex_items(chains, rot, st, centre=centre)
    scene = Scene(SIZE, SIZE)
    if st.tile:
        tile(scene, st.background, st.tile_box, st.tile_radius)
    emit(scene, items)
    hc = hbond_colour or mix(P.PAPER, st.background, 0.35)
    for x, y in HBONDS.get((a.name[-1], b.name[-1]), ()):
        p, q = np.array(fit(cam.project(a.atoms[x]))), np.array(fit(cam.project(b.atoms[y])))
        m, v = (p + q) / 2, (q - p) * hbond_fraction / 2
        scene.stroke([tuple(m - v), tuple(m + v)], hbond_width, hc)
    return scene
