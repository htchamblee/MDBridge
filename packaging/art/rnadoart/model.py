"""The A-form RNA model: read MDBridge's ideal duplex (PDB), project it, trace backbones and rings."""

from __future__ import annotations

import math
from dataclasses import dataclass
from typing import Dict, List, Tuple

import numpy as np

PURINES = ("A", "G")
# ring atoms in ring order
PURINE_6 = ("N1", "C2", "N3", "C4", "C5", "C6")
PURINE_5 = ("C4", "C5", "N7", "C8", "N9")
PYRIMIDINE_6 = ("N1", "C2", "N3", "C4", "C5", "C6")


@dataclass
class Residue:
    chain: str
    number: int
    name: str
    atoms: Dict[str, np.ndarray]

    @property
    def purine(self) -> bool:
        return self.name.strip()[-1:] in PURINES

    @property
    def glyco(self) -> str:
        return "N9" if self.purine else "N1"

    def rings(self) -> List[Tuple[str, ...]]:
        return [PURINE_6, PURINE_5] if self.purine else [PYRIMIDINE_6]

    def outline(self) -> Tuple[str, ...]:
        """The base's ring system as one polygon (purine: the fused 9-atom perimeter)."""
        if self.purine:
            return ("N1", "C2", "N3", "C4", "N9", "C8", "N7", "C5", "C6")
        return PYRIMIDINE_6


def read_pdb(path: str) -> Dict[str, List[Residue]]:
    chains: Dict[str, List[Residue]] = {}
    with open(path, encoding="ascii") as fh:
        for line in fh:
            if not line.startswith(("ATOM", "HETATM")):
                continue
            chain, num, name = line[21], int(line[22:26]), line[17:20].strip()
            atom = line[12:16].strip()
            xyz = np.array([float(line[30:38]), float(line[38:46]), float(line[46:54])])
            res = chains.setdefault(chain, [])
            if not res or res[-1].number != num:
                res.append(Residue(chain, num, name, {}))
            res[-1].atoms[atom] = xyz
    return chains


def pairs(chains) -> List[Tuple[Residue, Residue]]:
    """Watson-Crick pairs of an antiparallel duplex: strand 1 residue i with strand 2 residue n-1-i."""
    a, b = list(chains.values())[:2]
    return [(a[i], b[len(b) - 1 - i]) for i in range(len(a))]


# ------------------------------------------------------------------------------------- rotations

def rot_x(deg: float) -> np.ndarray:
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def rot_y(deg: float) -> np.ndarray:
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def rot_z(deg: float) -> np.ndarray:
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


# the model's helix axis is z; this proper rotation puts it on the camera's y (up), x stays x
AXIS_UP = np.array([[1.0, 0, 0], [0, 0, 1.0], [0, -1.0, 0]])


@dataclass
class Camera:
    """World -> camera: x right, y up, z towards the viewer; optional perspective from distance d."""
    rotation: np.ndarray
    centre: np.ndarray
    distance: float = 0.0  # 0: orthographic

    def cam(self, p: np.ndarray) -> np.ndarray:
        return (np.asarray(p) - self.centre) @ self.rotation.T

    def project(self, p) -> Tuple[float, float, float]:
        """(x, y, depth) with y up and depth larger = nearer; perspective scales x, y."""
        c = self.cam(p)
        if c.ndim == 1:
            if self.distance:
                f = self.distance / (self.distance - c[2])
                return (c[0] * f, c[1] * f, c[2])
            return (c[0], c[1], c[2])
        if self.distance:
            f = self.distance / (self.distance - c[:, 2])
            return np.stack([c[:, 0] * f, c[:, 1] * f, c[:, 2]], axis=1)
        return c


# --------------------------------------------------------------------------------------- splines

def catmull_rom(points: np.ndarray, per_segment: int = 16, alpha: float = 0.5) -> np.ndarray:
    """Centripetal Catmull-Rom spline through the points (ends extended linearly)."""
    P = np.asarray(points, dtype=float)
    P = np.vstack([2 * P[0] - P[1], P, 2 * P[-1] - P[-2]])
    out = []
    for i in range(1, len(P) - 2):
        p0, p1, p2, p3 = P[i - 1], P[i], P[i + 1], P[i + 2]
        t0 = 0.0
        t1 = t0 + np.linalg.norm(p1 - p0) ** alpha
        t2 = t1 + np.linalg.norm(p2 - p1) ** alpha
        t3 = t2 + np.linalg.norm(p3 - p2) ** alpha
        for k in range(per_segment):
            t = t1 + (t2 - t1) * k / per_segment
            a1 = (t1 - t) / (t1 - t0) * p0 + (t - t0) / (t1 - t0) * p1
            a2 = (t2 - t) / (t2 - t1) * p1 + (t - t1) / (t2 - t1) * p2
            a3 = (t3 - t) / (t3 - t2) * p2 + (t - t2) / (t3 - t2) * p3
            b1 = (t2 - t) / (t2 - t0) * a1 + (t - t0) / (t2 - t0) * a2
            b2 = (t3 - t) / (t3 - t1) * a2 + (t - t1) / (t3 - t1) * a3
            out.append((t2 - t) / (t2 - t1) * b1 + (t - t1) / (t2 - t1) * b2)
    out.append(P[-2])
    return np.array(out)


def inset(poly: np.ndarray, amount: float) -> np.ndarray:
    """A convex-ish polygon moved inwards by `amount` (edges offset, adjacent edges intersected)."""
    P = np.asarray(poly, dtype=float)
    n = len(P)
    area = 0.5 * sum(P[i, 0] * P[(i + 1) % n, 1] - P[(i + 1) % n, 0] * P[i, 1] for i in range(n))
    sign = 1.0 if area > 0 else -1.0
    lines = []
    for i in range(n):
        a, b = P[i], P[(i + 1) % n]
        d = b - a
        nrm = np.array([-d[1], d[0]]) / np.linalg.norm(d) * sign  # inward for ccw (y up)
        lines.append((a + nrm * amount, d))
    out = []
    for i in range(n):
        (p1, d1), (p2, d2) = lines[i - 1], lines[i]
        m = np.array([d1, -d2]).T
        if abs(np.linalg.det(m)) < 1e-9:
            out.append(p2)
            continue
        t = np.linalg.solve(m, p2 - p1)
        q = p1 + d1 * t[0]
        move = q - P[i]
        lim = 2.5 * amount  # sharp or nearly flat corners: limit the miter
        if np.linalg.norm(move) > lim:
            q = P[i] + move / np.linalg.norm(move) * lim
        out.append(q)
    return np.array(out)
