"""Derive the structure builder's Watson-Crick A-RNA repeat unit from high-resolution RNA duplex crystal structures.

    python3 -I -B tools/derive_arna_unit.py [--json FILE]

A port of MDATK 0.1.3's tools/derive_arna_unit.py (MDATK-BUG-115; MDATK is the same owner's code) that reads the
committed extracts of data/sources/pdb (tools/extract_pdb_arna.py: the 13 entries, CC0) and the Arnott A-RNA
monomer of data/sources/helix instead of downloading, and writes src/chem/arna_unit_tables.inc (docs/DIFFERENCES.md
CH-26). MDATK's method, unchanged:

1. Every Watson-Crick paired, stacked step (i, i+1 on one strand; their partners consecutive on the other strand,
   symmetry mates included; no chain-terminal, modified or alternate-conformation nucleotides) of the entries gives
   a unit of four nucleotides (the two pairs of the step).
2. The unit is a mean nucleotide M (backbone atoms; bases per type) on a screw (twist, rise) and the dyad: every
   unit is superposed on its model unit and its four nucleotides are mapped back into the monomer frame; M is their
   mean (iterated), and twist and rise minimise the sum of the squared deviations.
3. The bases are the Arnott bases (exactly: the builder moves the Arnott base table rigidly, so the base geometry
   and the glycosidic frame used by mutate stay as they are), placed by one rigid move (C1' and all base atoms of
   the four mean bases, least squares).
4. The unit is regularised (least squares, the screw fixed): the sugar-phosphate atoms and the rigid base move,
   every atom near its mean position, at the mean bond lengths and angles of the same experimental nucleotides
   (the O3'-P link to the next nucleotide on the screw closed at the experimental mean geometry) and at the mean
   C2'(i)-C6/C8(i+1), C1'-C1' and Watson-Crick H-bond distances of the steps and pairs.

MDBridge's addition (CH-26, the G·U wobble): MDATK 0.1.3 turns both bases of a G·U pair in their plane about C1'
(G -11.8, U 8.7 degrees), which turns each base against its own sugar: U's C6 comes 2.87 A from its own O5' (H6
1.84 A), and G's minor-groove edge (C2, N2, N3) within 2.95-2.97 A of a stacked base of the other strand. In the
crystal G·U pairs the bases keep their sugars (U C6-O5' 3.14-3.31 A); the nucleotides move. With in-plane turns
alone no choice of the two turns clears every contact (the best leaves 0.06 A); with turns about the glycosidic
bonds too, O6-N3 falls to 2.64 A (-2.2 SD). So each wobble nucleotide is also turned as a whole about the line from
its P to the next nucleotide's P, which keeps both of its O3'-P links (only the O3'-P-O5' / O3'-P-OP angles change).
The six turns are fitted to the 6 G·U wobble pairs of the same crystal structures (G O6-U N3, G N1-U O2, C1'-C1',
the glycosidic angles) with every atom of the wobble residues, hydrogens included, kept outside the builder's
contact limits (src/chem/helix_fit.cpp kContactReport, the classes of MDATK 0.1.3's CONTACT_REPORT; 1-4 pairs: heavy
atoms 2.4 A) by WOBBLE_MARGIN, intra- and inter-residue, in every neighbourhood of a G·U or U·G pair (the six pair
types on either side, both helix ends, 5'-OH and 5'-phosphate), and the moved links' O3'-P-O5' in LINK_WINDOW.

The output is rounded as MDATK prints it (the unit) or to 1e-4 (statistics), so that the last bits of a BLAS do not
reach the file; --json writes MDATK's tools/arna_unit.json form of the derivation (entries, residues, means, SDs),
which equals MDATK 0.1.3's file. Needs numpy and scipy (the parity venv).
"""

from __future__ import annotations

import argparse
import csv
import importlib.util
import itertools
import json
import math
import os
import platform
import sys

# numpy's and OpenBLAS' kernels pinned before numpy is imported, as the chem generators do (tests/parity/
# chem_common.py pin_kernels): the SVDs, least squares and Nelder-Mead give the same bits on most machines
# (--native-kernels: numpy's own choice, with which --json equals MDATK 0.1.3's file to the last bit; pinned, the
# full-precision numbers there differ in their last bits, the unit's rounded constants not)
if "--native-kernels" not in sys.argv:
    os.environ["OPENBLAS_CORETYPE"] = "Nehalem"
    for _var in ("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS", "MKL_NUM_THREADS"):
        os.environ[_var] = "1"
    if platform.machine().lower() in ("x86_64", "amd64"):
        os.environ["NPY_ENABLE_CPU_FEATURES"] = "X86_V2"

import numpy as np  # noqa: E402
from scipy.optimize import least_squares, minimize  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PDB = os.path.join(ROOT, "data", "sources", "pdb")
INC = os.path.join(ROOT, "src", "chem", "arna_unit_tables.inc")

# RNA-only crystal structures at 0.95-1.2 Å with Watson-Crick duplex regions (MDATK 0.1.3: RCSB search, November
# 2026: no protein, no DNA; the sarcin-ricin loop entries, twinned 466D and 4RBQ, an earlier deposition of the
# 5DA6 crystal, left out)
ENTRIES = ("1QCU", "2V7R", "2VUQ", "3GVN", "3NJ6", "434D", "5AY3", "5DA6", "6XUR", "7QUA", "8PFQ", "9EN6", "9YDI")
RNA = ("A", "C", "G", "U")
PUR = ("A", "G")
BACKBONE = ("P", "OP1", "OP2", "O5'", "C5'", "C4'", "O4'", "C3'", "O3'", "C2'", "O2'", "C1'")
GLYCO_N = {"A": "N9", "G": "N9", "C": "N1", "U": "N1"}
GLYCOSIDIC = {"A": ("N9", "C4", "C8"), "G": ("N9", "C4", "C8"), "C": ("N1", "C2", "C6"), "U": ("N1", "C2", "C6")}
FREE = ("P", "OP1", "OP2", "O5'", "C5'", "C4'", "O4'", "C3'", "O3'", "C2'", "O2'")  # regularised atoms
# covalent geometry of the backbone ('N': the glycosidic N; '+': of the next nucleotide, '-': of the previous)
BONDS = (("P", "OP1"), ("P", "OP2"), ("P", "O5'"), ("O5'", "C5'"), ("C5'", "C4'"), ("C4'", "O4'"), ("C4'", "C3'"),
         ("C3'", "O3'"), ("C3'", "C2'"), ("C2'", "O2'"), ("C2'", "C1'"), ("O4'", "C1'"), ("O3'", "+P"))
ANGLES = (("OP1", "P", "OP2"), ("OP1", "P", "O5'"), ("OP2", "P", "O5'"), ("-O3'", "P", "O5'"), ("-O3'", "P", "OP1"),
          ("-O3'", "P", "OP2"), ("P", "O5'", "C5'"), ("O5'", "C5'", "C4'"), ("C5'", "C4'", "O4'"),
          ("C5'", "C4'", "C3'"), ("O4'", "C4'", "C3'"), ("C4'", "C3'", "O3'"), ("C4'", "C3'", "C2'"),
          ("O3'", "C3'", "C2'"), ("C3'", "O3'", "+P"), ("C3'", "C2'", "O2'"), ("C3'", "C2'", "C1'"),
          ("O2'", "C2'", "C1'"), ("C4'", "O4'", "C1'"), ("O4'", "C1'", "C2'"), ("O4'", "C1'", "N"),
          ("C2'", "C1'", "N"))
SIGMA_BOND, SIGMA_ANGLE, SIGMA_POS, SIGMA_INTER = 0.005, 0.5, 0.15, 0.02  # Å, degrees, Å, Å of the regularisation
TORSIONS = {"alpha": ("-O3'", "P", "O5'", "C5'"), "beta": ("P", "O5'", "C5'", "C4'"),
            "gamma": ("O5'", "C5'", "C4'", "C3'"), "delta": ("C5'", "C4'", "C3'", "O3'"),
            "epsilon": ("C4'", "C3'", "O3'", "+P"), "zeta": ("C3'", "O3'", "+P", "+O5'")}


def _chem_tables():
    spec = importlib.util.spec_from_file_location("gen_chem_tables", os.path.join(ROOT, "tools", "gen_chem_tables.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


# --- MDATK's builder and spatial helpers (mdatk/builder.py, mdatk/spatial.py of 0.1.3) ---------------------

def cartesian(r: float, phi: float, z: float) -> np.ndarray:
    p = math.radians(phi)
    return np.array([r * math.cos(p), r * math.sin(p), z])


def unit_vector(v: np.ndarray) -> np.ndarray:
    return v / np.linalg.norm(v)


def place(a, b, c, bond: float, angle: float, torsion: float) -> np.ndarray:
    """Atom d bonded to c with angle b-c-d and torsion a-b-c-d (degrees)."""
    bc = unit_vector(c - b)
    n = unit_vector(np.cross(b - a, bc))
    m = np.cross(n, bc)
    th, ph = math.radians(angle), math.radians(torsion)
    d2 = np.array([-bond * math.cos(th), bond * math.sin(th) * math.cos(ph), bond * math.sin(th) * math.sin(ph)])
    return c + d2[0] * bc + d2[1] * m + d2[2] * n


def turn_matrix(axis: np.ndarray, degrees: float) -> np.ndarray:
    k = unit_vector(axis)
    kx = np.array([[0, -k[2], k[1]], [k[2], 0, -k[0]], [-k[1], k[0], 0]])
    t = math.radians(degrees)
    return np.eye(3) + math.sin(t) * kx + (1 - math.cos(t)) * (kx @ kx)


def screw(xyz: np.ndarray, level: float, twist: float, rise: float) -> np.ndarray:
    """Residue ``level`` of the helix: turned by -twist * level degrees about z, moved by -rise * level."""
    t = math.radians(-twist * level)
    rot = np.array([[math.cos(t), -math.sin(t), 0.0], [math.sin(t), math.cos(t), 0.0], [0.0, 0.0, 1.0]])
    return np.asarray(xyz) @ rot.T + np.array([0.0, 0.0, -rise * level])


def dyad(xyz: np.ndarray) -> np.ndarray:
    return np.asarray(xyz) * np.array([1.0, -1.0, -1.0])


def kabsch(mobile, reference, weights=None):
    """(R, mobile centre, reference centre): (x - mc) @ R.T + rc maps mobile onto reference (mdatk.spatial)."""
    mobile = np.asarray(mobile, dtype=np.float64)
    reference = np.asarray(reference, dtype=np.float64)
    if weights is None:
        w = np.full(len(mobile), 1.0 / max(1, len(mobile)))
    else:
        w = np.asarray(weights, dtype=np.float64)
        w = w / w.sum()
    mc = w @ mobile
    rc = w @ reference
    if len(mobile) < 3:
        return np.eye(3), mc, rc
    h = ((mobile - mc) * w[:, None]).T @ (reference - rc)
    u, _, vt = np.linalg.svd(h)
    d = np.sign(np.linalg.det(vt.T @ u.T))
    if d == 0:
        d = 1.0
    r = vt.T @ np.diag([1.0, 1.0, d]) @ u.T
    return r, mc, rc


def chiral_volume(centre, a, b, c) -> float:
    va, vb, vc = ([float(p[i]) - float(centre[i]) for i in range(3)] for p in (a, b, c))
    cross = (vb[1] * vc[2] - vb[2] * vc[1], vb[2] * vc[0] - vb[0] * vc[2], vb[0] * vc[1] - vb[1] * vc[0])
    return va[0] * cross[0] + va[1] * cross[1] + va[2] * cross[2]


# The builder's hydrogen rules (MDATK's _H_RULES; guanine's amino hydrogens as the CCD names them, CHD-01: H21
# parallel to N1 -> C2, H22 parallel to N3 -> C2, the Watson-Crick edge) and bond lengths
H_RULES = {
    "sugar": (("H5'", "C5'", "ch2", ("O5'", "C4'")), ("H5''", "C5'", "ch2", ("O5'", "C4'")),
              ("H4'", "C4'", "ch", ("C5'", "O4'", "C3'")), ("H3'", "C3'", "ch", ("C4'", "O3'", "C2'")),
              ("H2'", "C2'", "ch", ("C3'", "O2'", "C1'")), ("HO2'", "O2'", "oh", ("C2'", "C3'")),
              ("H1'", "C1'", "ch", ("O4'", "C2'", "N"))),
    "A": (("H8", "C8", "sp2", ("N7", "N9")), ("H61", "N6", "nh2", ("C6", "C5")),
          ("H62", "N6", "nh2", ("C6", "N1")), ("H2", "C2", "sp2", ("N1", "N3"))),
    "G": (("H8", "C8", "sp2", ("N7", "N9")), ("H1", "N1", "nh", ("C2", "C6")),
          ("H21", "N2", "nh2", ("C2", "N1")), ("H22", "N2", "nh2", ("C2", "N3"))),
    "C": (("H41", "N4", "nh2", ("C4", "C5")), ("H42", "N4", "nh2", ("C4", "N3")),
          ("H5", "C5", "sp2", ("C4", "C6")), ("H6", "C6", "sp2", ("C5", "N1"))),
    "U": (("H3", "N3", "nh", ("C2", "C4")), ("H5", "C5", "sp2", ("C4", "C6")),
          ("H6", "C6", "sp2", ("C5", "N1"))),
}
BOND_H = {"ch": 1.09, "ch2": 1.09, "sp2": 1.08, "nh": 1.01, "nh2": 1.01, "oh": 0.96}
HO2_TORSION = 180.0


def hydrogens(heavy, base):
    """Hydrogens of a D-nucleotide from ideal geometry (mdatk.builder._hydrogens)."""
    out = {}
    glyco = GLYCOSIDIC[base][0]
    rules = H_RULES["sugar"] + H_RULES[base]
    for name, parent, rule, refs in rules:
        c = heavy[parent]
        refs = [glyco if r == "N" else r for r in refs]
        d = BOND_H[rule]
        if rule in ("ch", "sp2", "nh"):
            out[name] = c - d * unit_vector(sum(unit_vector(heavy[r] - c) for r in refs))
        elif rule == "nh2":
            out[name] = c + d * unit_vector(heavy[refs[0]] - heavy[refs[1]])
        elif rule == "oh":
            out[name] = place(heavy[refs[1]], heavy[refs[0]], c, d, 109.5, HO2_TORSION)
        elif rule == "ch2" and name not in out:
            twin = next(h for h, p, r, _x in rules if r == "ch2" and p == parent and h != name)
            u1, u2 = unit_vector(heavy[refs[0]] - c), unit_vector(heavy[refs[1]] - c)
            bis, perp = -unit_vector(u1 + u2), unit_vector(np.cross(u1, u2))
            half = math.radians(109.5 / 2)
            h1 = c + d * (math.cos(half) * bis + math.sin(half) * perp)
            h2 = c + d * (math.cos(half) * bis - math.sin(half) * perp)
            if chiral_volume(c, heavy[refs[0]], heavy[refs[1]], h1) < 0:
                h1, h2 = h2, h1
            out[name], out[twin] = h1, h2
    return out


# --- reading (the extracts of tools/extract_pdb_arna.py) ------------------------------------------------------

def read_tsv(name):
    with open(os.path.join(PDB, name), encoding="utf-8", newline="") as fh:
        return list(csv.DictReader(fh, delimiter="\t", quoting=csv.QUOTE_NONE))


def read(entry: str):
    """Cartesian symmetry operators (REMARK 290 SMTRY) with the lattice shifts -1, 0, 1 and the nucleotides
    (model 1, conformer A) of an entry, as MDATK's reader gives them."""
    res, order = {}, []
    for r in read_tsv(f"{entry.lower()}_arna_atoms.tsv"):
        alt = r["label_alt_id"]
        key = (r["auth_asym_id"], int(r["auth_seq_id"]), r["pdbx_PDB_ins_code"].replace("?", ""))
        if key not in res:
            res[key] = {"comp": r["auth_comp_id"], "atoms": {}, "alt": False}
            order.append(key)
        if alt not in (".", "?"):
            res[key]["alt"] = True
            if alt != "A":
                continue
        res[key]["atoms"][r["auth_atom_id"]] = np.array([float(r[k]) for k in ("Cartn_x", "Cartn_y", "Cartn_z")])
    cell = {r["key"].split(".")[1]: float(r["value"]) for r in read_tsv(f"{entry.lower()}_entry.tsv")
            if r["key"].startswith("_cell.")}
    a, b_, c_ = cell["length_a"], cell["length_b"], cell["length_c"]
    al, be, ga = (math.radians(cell[k]) for k in ("angle_alpha", "angle_beta", "angle_gamma"))
    v = math.sqrt(1 - math.cos(al) ** 2 - math.cos(be) ** 2 - math.cos(ga) ** 2
                  + 2 * math.cos(al) * math.cos(be) * math.cos(ga))
    frac = np.array([[a, b_ * math.cos(ga), c_ * math.cos(be)],
                     [0, b_ * math.sin(ga), c_ * (math.cos(al) - math.cos(be) * math.cos(ga)) / math.sin(ga)],
                     [0, 0, c_ * v / math.sin(ga)]])
    smt = [[float(r[k]) for k in ("r1", "r2", "r3", "t")] for r in read_tsv("arna_symmetry.tsv") if r["entry"] == entry]
    ops = []
    for n in range(0, len(smt), 3):
        rt = np.array(smt[n:n + 3])
        for t in itertools.product((-1, 0, 1), repeat=3):
            if np.allclose(rt[:, :3], np.eye(3)) and np.allclose(rt[:, 3], 0) and t == (0, 0, 0):
                continue
            ops.append((n // 3, t, rt[:, :3], rt[:, 3] + frac @ np.array(t, float)))
    return ops, res, order


def wc_pair(p, y) -> bool:
    """Watson-Crick pair of a purine (base, atoms) and a pyrimidine."""
    (bp, ap), (by, ay) = p, y
    if bp + by not in ("GC", "AU"):
        return False

    def d(u, w):
        return float(np.linalg.norm(ap[u] - ay[w]))
    try:
        if not 2.55 < d("N1", "N3") < 3.15 or not 9.8 < d("C1'", "C1'") < 11.3:
            return False
        if bp == "G":
            return 2.5 < d("O6", "N4") < 3.25 and 2.5 < d("N2", "O2") < 3.25
        return 2.5 < d("N6", "O4") < 3.3
    except KeyError:
        return False


def wobble_pair(g, u) -> bool:
    """G·U wobble pair of a G (base, atoms) and a U: G O6-U N3 and G N1-U O2 within 3.3 Å (CH-26)."""
    (bg, ag), (bu, au) = g, u
    if bg + bu != "GU":
        return False
    try:
        return (float(np.linalg.norm(ag["O6"] - au["N3"])) < 3.3 and float(np.linalg.norm(ag["N1"] - au["O2"])) < 3.3
                and 9.8 < float(np.linalg.norm(ag["C1'"] - au["C1'"])) < 11.3)
    except KeyError:
        return False


def units(entry: str, base_names):
    """The Watson-Crick paired stacked steps of an entry: (labels, [(base, atoms)] of i, i+1, partner of i+1,
    partner of i), the partners possibly a symmetry mate; and its G·U wobble pairs [(labels, (G, U))]."""
    ops, res, order = read(entry)
    need = set(BACKBONE) - {"P", "OP1", "OP2"}
    nts = [k for k in order if res[k]["comp"] in RNA and need | set(base_names[res[k]["comp"]]) <= set(res[k]["atoms"])]

    def complete(k):
        return set(BACKBONE) <= set(res[k]["atoms"])

    def linked(k1, k2):
        a1, a2 = res[k1]["atoms"], res[k2]["atoms"]
        return k1[0] == k2[0] and "P" in a2 and np.linalg.norm(a1["O3'"] - a2["P"]) < 1.8

    def lab(k, img):
        return f"{k[0]}:{k[1]}{k[2]}" + ("" if img is None else f"@{img[0]}{img[1]}")

    nxt = {k1: k2 for k1, k2 in zip(nts, nts[1:]) if linked(k1, k2)}
    prv = {v: k for k, v in nxt.items()}
    images = [(None, np.eye(3), np.zeros(3))] + [((o, t), r, s) for o, t, r, s in ops]
    pair, wobbles = {}, []
    for k in nts:
        bk, ak = res[k]["comp"], res[k]["atoms"]
        for img, rot, shift in images:
            for k2 in nts:
                if img is None and k2 == k:
                    continue
                c1 = res[k2]["atoms"]["C1'"] @ rot.T + shift
                if np.linalg.norm(c1 - ak["C1'"]) > 11.5:
                    continue
                a2 = {n: x @ rot.T + shift for n, x in res[k2]["atoms"].items()}
                b2 = res[k2]["comp"]
                ok = wc_pair((bk, ak), (b2, a2)) if bk in PUR else wc_pair((b2, a2), (bk, ak))
                if ok:
                    pair[k] = (img, k2, a2)
                if bk == "G" and wobble_pair((bk, ak), (b2, a2)) and not (res[k]["alt"] or res[k2]["alt"]):
                    wobbles.append(((lab(k, None), lab(k2, img)), ((bk, ak), (b2, a2))))
    out = []
    for k1, k2 in nxt.items():
        if k1 not in pair or k2 not in pair or k1 not in prv or k2 not in nxt:
            continue
        (img1, p1, a1), (img2, p2, a2) = pair[k1], pair[k2]
        if img1 != img2 or prv.get(p1) != p2 or p1 not in prv or p2 not in prv or p1 not in nxt:
            continue
        if any(res[k]["alt"] or not complete(k) for k in (k1, k2, p1, p2)):
            continue
        out.append(((lab(k1, None), lab(k2, None), lab(p2, img2), lab(p1, img1)),
                    [(res[k1]["comp"], res[k1]["atoms"]), (res[k2]["comp"], res[k2]["atoms"]),
                     (res[p2]["comp"], a2), (res[p1]["comp"], a1)]))
    return out, wobbles


# --- geometry ------------------------------------------------------------------------------------------------

# the model operator of the four nucleotides of a unit: level, partner strand
UNIT_OPS = ((0, False), (1, False), (1, True), (0, True))


def apply(x, level, partner, twist, rise):
    return screw(dyad(x) if partner else x, level, twist, rise)


def unapply(x, level, partner, twist, rise):
    y = screw(x, -level, twist, rise)
    return dyad(y) if partner else y


class Derivation:
    """MDATK 0.1.3's derivation on the Arnott tables of data/sources/helix."""

    def __init__(self):
        backbone, bases = _chem_tables().arnott()
        self.a_back = {n: cartesian(r, p, z) for n, r, p, z in backbone}
        self.a_bases = {b: {n: cartesian(r, p, z) for n, r, p, z in bases[b]} for b in RNA}
        self.base_names = {b: tuple(n for n, *_ in bases[b]) for b in RNA}
        if tuple(n for n, *_ in backbone) != BACKBONE:
            raise SystemExit("the Arnott backbone's atoms are not " + " ".join(BACKBONE))

    def nucleotide_names(self, base):
        return BACKBONE + self.base_names[base]

    def model_coords(self, mean, mbase, base):
        return np.array([mean[n] for n in BACKBONE] + [mbase[base][n] for n in self.base_names[base]])

    def fit_mean(self, data, twist, rise, mean, mbase, rounds=60):
        """Iterated mean nucleotide for a screw; returns (mean, base means, rms, samples)."""
        for _ in range(rounds):
            samples = {n: [] for n in BACKBONE}
            bsamples = {b: {n: [] for n in self.base_names[b]} for b in RNA}
            sq, count = 0.0, 0
            for _labels, nts in data:
                model = np.vstack([apply(self.model_coords(mean, mbase, b), lv, pt, twist, rise)
                                   for (b, _a), (lv, pt) in zip(nts, UNIT_OPS)])
                exp = np.vstack([np.array([a[n] for n in self.nucleotide_names(b)]) for b, a in nts])
                rot, mc, rc = kabsch(exp, model)  # experiment onto the model unit
                moved = (exp - mc) @ rot.T + rc
                sq += float(((moved - model) ** 2).sum())
                count += len(model)
                k = 0
                for (b, _a), (lv, pt) in zip(nts, UNIT_OPS):
                    names = self.nucleotide_names(b)
                    local = unapply(moved[k:k + len(names)], lv, pt, twist, rise)
                    for n, x in zip(names, local):
                        (samples[n] if n in samples else bsamples[b][n]).append(x)
                    k += len(names)
            new = {n: np.mean(v, axis=0) for n, v in samples.items()}
            newb = {b: {n: np.mean(v, axis=0) for n, v in d.items()} for b, d in bsamples.items()}
            shift = max(np.linalg.norm(new[n] - mean[n]) for n in BACKBONE)
            mean, mbase = new, newb
            if shift < 1e-6:
                break
        return mean, mbase, math.sqrt(sq / count), samples, bsamples

    def geometry_targets(self, data):
        """Means and SDs of the backbone bonds, angles and torsions of the unit's strand-1 step (i -> i+1) and of
        the partner strand step, measured on the experimental nucleotides."""
        vals = {k: [] for k in BONDS + ANGLES}
        tors = {k: [] for k in TORSIONS}
        for _labels, nts in data:
            for cur_i, nxt_i in ((0, 1), (2, 3)):
                (bc, cur), (bn, nxt) = nts[cur_i], nts[nxt_i]
                for k in BONDS:
                    if k[1].startswith("+"):
                        vals[k].append(float(np.linalg.norm(cur[k[0]] - nxt[k[1][1:]])))
                    else:
                        vals[k].append(float(np.linalg.norm(cur[k[0]] - cur[k[1]])))
                for k in ANGLES:
                    if any(n.startswith("-") for n in k):  # the angles at P: of the next nucleotide, O3' of this
                        vals[k].append(angle(*(resolve(n, nxt, cur, None, nxt[GLYCO_N[bn]]) for n in k)))
                    else:
                        vals[k].append(angle(*(resolve(n, cur, None, nxt, cur[GLYCO_N[bc]]) for n in k)))
                for k, names in TORSIONS.items():
                    if names[0].startswith("-"):  # alpha of the next nucleotide
                        tors[k].append(dihedral(*(resolve(n, nxt, cur, None, None) for n in names)))
                    else:
                        tors[k].append(dihedral(*(resolve(n, cur, None, nxt, None) for n in names)))
        return ({k: (float(np.mean(v)), float(np.std(v, ddof=1))) for k, v in vals.items()},
                {k: circular(v) for k, v in tors.items()})

    def regularise(self, mean, mbase, rot0, shift0, twist, rise, targets, steps, pairs):
        """The unit near the mean (every atom: ``SIGMA_POS``) at the experimental mean geometry: the backbone atoms
        ``FREE`` and one rigid move of the Arnott bases with C1' (refining ``rot0``, ``shift0``), restrained to the
        mean bond lengths and angles ``targets`` (O3'-P to the next nucleotide on the screw included) and to the
        mean distances between nucleotides of the steps and pairs (C2'(i)-C6/C8(i+1), the Watson-Crick H-bonds,
        C1'-C1', ``SIGMA_INTER``).  Returns (backbone, rotation, shift)."""
        a_back, a_bases, names = self.a_back, self.a_bases, self.base_names
        x0 = np.concatenate([mean[n] for n in FREE] + [np.zeros(6)])
        nf = 3 * len(FREE)
        pos_ref = np.array([mean[n] for n in FREE] + [mean["C1'"]] + [mbase[b][n] for b in RNA for n in names[b]])
        hbonds = {"GC": (("G O6-C N4", "O6", "N4"), ("G N1-C N3", "N1", "N3"), ("G N2-C O2", "N2", "O2")),
                  "AU": (("A N6-U O4", "N6", "O4"), ("A N1-U N3", "N1", "N3"))}

        def move(x):
            rot = rotation(x[nf:nf + 3]) @ rot0
            return rot, np.asarray(shift0) + x[nf + 3:nf + 6]

        def coords(x):
            rot, shift = move(x)
            cur = {n: x[3 * k:3 * k + 3] for k, n in enumerate(FREE)}
            cur["C1'"] = a_back["C1'"] @ rot.T + shift
            bases = {b: {n: a_bases[b][n] @ rot.T + shift for n in names[b]} for b in RNA}
            nxt = {n: screw(cur[n], 1, twist, rise) for n in ("P", "O5'")}
            prev = {n: screw(cur[n], -1, twist, rise) for n in ("O3'",)}
            return cur, prev, nxt, bases

        def residuals(x):
            cur, prev, nxt, bases = coords(x)
            glyco = bases["A"]["N9"]
            res = []
            for k in BONDS:
                a, b = resolve(k[0], cur, prev, nxt, glyco), resolve(k[1], cur, prev, nxt, glyco)
                res.append((np.linalg.norm(a - b) - targets[k][0]) / SIGMA_BOND)
            for k in ANGLES:
                res.append((angle(*(resolve(n, cur, prev, nxt, glyco) for n in k)) - targets[k][0]) / SIGMA_ANGLE)
            for b, cx in (("A", "C8"), ("G", "C8"), ("C", "C6"), ("U", "C6")):
                d = np.linalg.norm(cur["C2'"] - screw(bases[b][cx], 1, twist, rise))
                res.append((d - steps[f"C2'-{cx}"]["mean"]) / SIGMA_INTER)
            res.append((np.linalg.norm(cur["C1'"] - dyad(cur["C1'"])) - pairs["C1'-C1'"]["mean"]) / SIGMA_INTER)
            for (p, y), bonds in (("GC", hbonds["GC"]), ("AU", hbonds["AU"])):
                for key, u, v in bonds:  # the purine at strand 1, the pyrimidine its dyad image, and the reverse
                    for first, second, a1, a2 in ((p, y, u, v), (y, p, v, u)):
                        d = np.linalg.norm(bases[first][a1] - dyad(bases[second][a2]))
                        res.append((d - pairs[key]["mean"]) / SIGMA_INTER)
            pos = np.array([cur[n] for n in FREE] + [cur["C1'"]] + [bases[b][n] for b in RNA for n in names[b]])
            res += list(((pos - pos_ref) / SIGMA_POS).ravel())
            return np.array(res)

        sol = least_squares(residuals, x0, xtol=1e-12, ftol=1e-12, gtol=1e-12)
        cur, _prev, _nxt, _bases = coords(sol.x)
        rot, shift = move(sol.x)
        return {n: cur[n] for n in FREE}, rot, shift

    def step_measures(self, p, q):
        """C2'(i)-C6/C8(i+1) and H2'(i)-H6/H8(i+1) (the builder's hydrogens on the heavy atoms), the sugar pucker
        (phase, amplitude) and chi of i."""
        (b1, x), (b2, y) = p, q
        cx, hx = ("C8", "H8") if b2 in PUR else ("C6", "H6")
        h1, h2 = hydrogens(dict(x), b1), hydrogens(dict(y), b2)
        phase, amp = pucker(x)
        n, c = ("N9", "C4") if b1 in PUR else ("N1", "C2")
        return {f"C2'-{cx}": float(np.linalg.norm(x["C2'"] - y[cx])),
                f"H2'-{hx}": float(np.linalg.norm(h1["H2'"] - h2[hx])),
                "pucker phase": phase, "pucker amplitude": amp, "chi": dihedral(x["O4'"], x["C1'"], x[n], x[c])}

    def experiment_measures(self, data):
        """Over the units: every strand step once (i -> i+1 of each unit; the units hold both strands), every pair
        once."""
        steps, pairs, seen = [], [], set()
        for labels, nts in data:
            steps.append(self.step_measures(nts[0], nts[1]))
            for a, b in ((0, 3), (1, 2)):
                key = frozenset((labels[a], labels[b]))
                if key not in seen:
                    seen.add(key)
                    pairs.append(pair_measures(nts[a], nts[b]))
        return summary(steps), summary(pairs)

    def model_measures(self, heavy, bases, twist, rise):
        """The same measures on the derived unit (strand 1 level 0 -> 1; the pair of level 0 with its dyad image)."""
        def nt(b, level=0, partner=False):
            a = dict(heavy)
            a.update(bases[b])
            return b, {n: apply(x, level, partner, twist, rise) for n, x in a.items()}

        steps = [self.step_measures(nt(b1), nt(b2, 1)) for b1 in RNA for b2 in RNA]
        pairs = [pair_measures(nt(b1), nt(b2, 0, True)) for b1, b2 in ("GC", "CG", "AU", "UA")]
        return summary(steps), summary(pairs)


def angle(a, b, c):
    u, v = a - b, c - b
    return math.degrees(math.acos(np.clip(u @ v / np.linalg.norm(u) / np.linalg.norm(v), -1, 1)))


def dihedral(p0, p1, p2, p3):
    b0, b1, b2 = p0 - p1, p2 - p1, p3 - p2
    b1 = b1 / np.linalg.norm(b1)
    v, w = b0 - (b0 @ b1) * b1, b2 - (b2 @ b1) * b1
    return math.degrees(math.atan2(np.cross(b1, v) @ w, v @ w))


def pucker(a):
    nu = [dihedral(a["C4'"], a["O4'"], a["C1'"], a["C2'"]), dihedral(a["O4'"], a["C1'"], a["C2'"], a["C3'"]),
          dihedral(a["C1'"], a["C2'"], a["C3'"], a["C4'"]), dihedral(a["C2'"], a["C3'"], a["C4'"], a["O4'"]),
          dihedral(a["C3'"], a["C4'"], a["O4'"], a["C1'"])]
    s36, s72 = math.sin(math.radians(36)), math.sin(math.radians(72))
    p = math.degrees(math.atan(((nu[4] + nu[1]) - (nu[3] + nu[0])) / (2 * nu[2] * (s36 + s72))))
    p = (p + (180 if nu[2] < 0 else 0)) % 360
    return p, nu[2] / math.cos(math.radians(p))


def resolve(name, cur, prev, nxt, glyco):
    if name == "N":
        return glyco
    if name.startswith("+"):
        return nxt[name[1:]]
    if name.startswith("-"):
        return prev[name[1:]]
    return cur[name]


def circular(values):
    """Circular mean and SD (degrees) of torsions."""
    z = np.exp(1j * np.radians(values))
    m = z.mean()
    return float(np.degrees(np.angle(m))), float(np.degrees(math.sqrt(-2 * math.log(abs(m)))))


def rotation(v):
    """Rotation matrix of a rotation vector (radians)."""
    t = float(np.linalg.norm(v))
    return np.eye(3) if t < 1e-15 else turn_matrix(v, math.degrees(t))


def normal(a, b):
    n, p1, p2 = GLYCOSIDIC[b]
    return unit_vector(np.cross(a[p1] - a[n], a[p2] - a[n]))


def pair_measures(p, q):
    """C1'-C1', Watson-Crick H-bond donor-acceptor distances, propeller (degrees: the torsion of the base normals
    about C1'-C1') of a pair ((base, atoms), (base, atoms))."""
    (b1, x), (b2, y) = p, q
    out = {"C1'-C1'": float(np.linalg.norm(x["C1'"] - y["C1'"]))}
    if b1 + b2 in ("GC", "CG"):
        g, c = (x, y) if b1 == "G" else (y, x)
        out.update({"G O6-C N4": np.linalg.norm(g["O6"] - c["N4"]), "G N1-C N3": np.linalg.norm(g["N1"] - c["N3"]),
                    "G N2-C O2": np.linalg.norm(g["N2"] - c["O2"])})
    else:
        r, u = (x, y) if b1 == "A" else (y, x)
        out.update({"A N6-U O4": np.linalg.norm(r["N6"] - u["O4"]), "A N1-U N3": np.linalg.norm(r["N1"] - u["N3"])})
    ax = unit_vector(y["C1'"] - x["C1'"])
    n1, n2 = normal(x, b1), -normal(y, b2)
    u1, u2 = n1 - (n1 @ ax) * ax, n2 - (n2 @ ax) * ax
    out["propeller"] = math.degrees(math.atan2(np.cross(u1, u2) @ ax, u1 @ u2))
    return {k: float(v) for k, v in out.items()}


def summary(rows):
    keys = sorted({k for r in rows for k in r})
    out = {}
    for k in keys:
        v = np.array([r[k] for r in rows if k in r])
        out[k] = {"mean": float(v.mean()), "sd": float(v.std(ddof=1)) if len(v) > 1 else 0.0, "min": float(v.min()),
                  "max": float(v.max()), "n": int(len(v))}
    return out


def rotvec_deg(rot):
    """Axis (unit) and angle (degrees) of a rotation matrix."""
    ang = math.degrees(math.acos(np.clip((np.trace(rot) - 1) / 2, -1, 1)))
    ax = np.array([rot[2, 1] - rot[1, 2], rot[0, 2] - rot[2, 0], rot[1, 0] - rot[0, 1]])
    return ax / np.linalg.norm(ax), ang


def cylindrical(x):
    r = math.hypot(x[0], x[1])
    return r, math.degrees(math.atan2(x[1], x[0])), x[2]


# --- the unit ------------------------------------------------------------------------------------------------

def derive():
    """MDATK 0.1.3's derivation; returns (constants, the JSON of tools/arna_unit.json, wobble pairs)."""
    der = Derivation()
    data, used, wobbles = [], {}, []
    for e in ENTRIES:
        u, wob = units(e, der.base_names)
        used[e] = [labels for labels, _n in u]
        data += u
        wobbles += [(e, labels, pair) for labels, pair in wob]
    print(f"{len(data)} units (paired stacked steps) from {len(ENTRIES)} entries", file=sys.stderr)
    a_back, a_bases = der.a_back, der.a_bases
    state = {"mean": dict(a_back), "mbase": {b: dict(v) for b, v in a_bases.items()}}

    def loss(p):
        mean, mbase, rms, _s, _b = der.fit_mean(data, p[0], p[1], state["mean"], state["mbase"])
        state["mean"], state["mbase"] = mean, mbase
        return rms

    opt = minimize(loss, np.array([32.7, 2.81]), method="Nelder-Mead", options={"xatol": 1e-4, "fatol": 1e-7})
    twist, rise = (float(v) for v in opt.x)
    mean, mbase, rms, samples, _bsamples = der.fit_mean(data, twist, rise, state["mean"], state["mbase"], rounds=200)
    print(f"screw twist {twist:.4f} rise {rise:.4f}, rms {rms:.4f} Å", file=sys.stderr)
    names = der.base_names
    mob = np.array([a_back["C1'"]] + [a_bases[b][n] for b in RNA for n in names[b]])
    ref = np.array([mean["C1'"]] + [mbase[b][n] for b in RNA for n in names[b]])
    rot0, mc, rc = kabsch(mob, ref)
    targets, torsions = der.geometry_targets(data)
    exp_steps, exp_pairs = der.experiment_measures(data)
    twist_r, rise_r = round(twist, 2), round(rise, 3)
    reg, rot, shift = der.regularise(mean, mbase, rot0, rc - mc @ rot0.T, twist_r, rise_r, targets, exp_steps,
                                     exp_pairs)
    axis, deg = rotvec_deg(rot)
    axis, deg = tuple(round(float(v), 6) for v in axis), round(deg, 4)
    rot = turn_matrix(np.array(axis), deg)
    shift = tuple(round(float(v), 4) for v in shift)
    base_rms = float(np.sqrt((((mob @ rot.T + np.array(shift)) - ref) ** 2).sum(1).mean()))
    table = tuple((n,) + tuple(round(v, d) for v, d in zip(cylindrical(reg[n]), (3, 2, 3))) for n in FREE)
    model_heavy = {n: cartesian(*row[1:]) for n, row in zip(FREE, table)}
    model_heavy["C1'"] = a_back["C1'"] @ rot.T + np.array(shift)
    model_bases = {b: {n: a_bases[b][n] @ rot.T + np.array(shift) for n in names[b]} for b in RNA}
    mod_steps, mod_pairs = der.model_measures(model_heavy, model_bases, twist_r, rise_r)
    for what, e, m in (("step", exp_steps, mod_steps), ("pair", exp_pairs, mod_pairs)):
        for k in e:
            print(f"{what} {k}: experiment {e[k]['mean']:.3f} +- {e[k]['sd']:.3f} (n={e[k]['n']}), "
                  f"unit {m[k]['mean']:.3f} [{m[k]['min']:.3f}, {m[k]['max']:.3f}]", file=sys.stderr)
    constants = {"TWIST": twist_r, "RISE": rise_r, "_WC_BASE_TURN": [list(axis), deg], "_WC_BASE_SHIFT": list(shift),
                 "_WC_BACKBONE": [list(r) for r in table]}
    out = {"entries": list(ENTRIES), "units": {e: [list(x) for x in v] for e, v in used.items()},
           "n_units": len(data), "screw": {"twist": twist, "rise": rise, "unit_rms": rms},
           "base_move_rms": base_rms,
           "targets": {"-".join(k): v for k, v in targets.items()},
           "torsions": torsions,
           "mean_spread": {n: float(np.sqrt(((np.array(samples[n]) - mean[n]) ** 2).sum(1).mean())) for n in BACKBONE},
           "regularised_shift": {n: float(np.linalg.norm(reg[n] - mean[n])) for n in FREE},
           "experiment_steps": exp_steps, "experiment_pairs": exp_pairs,
           "unit_steps": mod_steps, "unit_pairs": mod_pairs,
           "constants": constants}
    return der, constants, out, wobbles


# --- the G·U wobble (CH-26) ---------------------------------------------------------------------------------

# The builder's contact report (src/chem/helix_fit.cpp kContactReport, atomClass, limitMatrix, polarH; the classes of
# MDATK 0.1.3's CONTACT_REPORT): heavy atoms 3.0 Å, a donor-acceptor N/O pair 2.6, H-H 2.0, an H-bonding H to an
# acceptor 1.6, other H-heavy 1.9; atoms three bonds apart: heavy atoms 2.4; one or two bonds apart: none
CONTACT_REPORT = {"heavy": 3.0, "hbond": 2.6, "hh": 2.0, "polar": 1.6, "hx": 1.9}
CLASH_NB = 2.4
POLAR_H = ("H1", "H3", "H21", "H22", "H41", "H42", "H61", "H62", "HO2'", "HO5'", "HO3'")
ACCEPTOR_N = {"A": ("N1", "N3", "N7"), "G": ("N3", "N7"), "C": ("N3",), "U": ()}
DONOR_N = {"A": ("N6",), "G": ("N1", "N2"), "C": ("N4",), "U": ("N3",)}
WOBBLE_MARGIN = 0.05  # Å the turned bases keep outside the contact report, every pair of atoms
P_OP3 = 1.48  # Å, P-OP3 of a 5'-phosphate (mdatk.builder.P_OP3)
WOBBLE_START = {"G": (-11.8, 0.0, 0.0), "U": (8.7, 0.0, 0.0)}  # MDATK 0.1.3's WOBBLE_TURN, nothing else moved
WOBBLE_CHI_SD = 10.0  # degrees: a turn about the glycosidic bond weighs as a measure one SD off per this much
WOBBLE_FIT = ("G O6-U N3", "G N1-U O2", "C1'-C1'", "lambda G", "lambda U")  # the crystal measures fitted
LINK_WINDOW = (100.0, 107.0)  # degrees: O3'-P-O5' of the links next to a wobble residue (CH-25 warns outside 99-108)
PAIR_TYPES = ("AU", "UA", "GC", "CG", "GU", "UG")


def atom_class(base, name):
    """helix_fit.cpp atomClass: 0 C / P, 1 donor N, 2 acceptor (O, acceptor N), 4 H-bonding H, 5 other H."""
    if name[0] == "H":
        return 4 if name in POLAR_H else 5
    if name == "O2'":
        return 3
    if name[0] == "O" or name in ACCEPTOR_N[base]:
        return 2
    return 1 if name in DONOR_N[base] else 0


def contact_limit(a, b):
    """helix_fit.cpp limitMatrix(kContactReport) of two atom classes."""
    hyd = (a in (4, 5), b in (4, 5))
    if all(hyd):
        return CONTACT_REPORT["hh"]
    if any(hyd):
        h, x = (a, b) if hyd[0] else (b, a)
        return CONTACT_REPORT["polar"] if h == 4 and x in (2, 3) else CONTACT_REPORT["hx"]
    polar_pair = 1 <= a <= 3 and 1 <= b <= 3 and not (a == 1 and b == 1) and not (a == 2 and b == 2)
    return CONTACT_REPORT["hbond"] if polar_pair else CONTACT_REPORT["heavy"]


class Helix:
    """A Watson-Crick helix of the unit as the builder builds it (helix.cpp strandResidue, MDATK's _strand_residue),
    hydrogens included, with the contact pairs of its G·U wobble residues (helix_fit.cpp closeContacts)."""

    def __init__(self, unit, seq, other, phosphate5=False):
        self.unit, self.seq, self.other, self.phosphate5 = unit, seq, other, phosphate5
        n = len(seq)
        self.residues = []  # (base, level, partner, five, three, wobble)
        for strand, bases in ((False, seq), (True, other)):
            for j, b in enumerate(bases):
                level = n - 1 - j if strand else j
                pair = (seq[level], other[n - 1 - level])
                self.residues.append((b, level, strand, j == 0, j == n - 1, pair in (("G", "U"), ("U", "G"))))
        self.names, self.owner = [], []
        for r, res in enumerate(self.residues):
            for name, _x in self.residue_atoms(res, {"G": (0.0, 0.0, 0.0), "U": (0.0, 0.0, 0.0)}):
                self.names.append(name)
                self.owner.append(r)
        self.owner = np.array(self.owner)
        x = self.coords(WOBBLE_START)  # the bonds: of a wobble-turned helix (the untouched bases' imino H face)
        bonded = np.zeros((len(x), len(x)), bool)
        for r in range(len(self.residues)):
            idx = np.nonzero(self.owner == r)[0]
            hyd = np.array([self.names[i][0] == "H" for i in idx])
            d = np.linalg.norm(x[idx][:, None] - x[idx][None], axis=-1)
            cut = np.where(hyd[:, None] | hyd[None], 1.25, 1.75)
            bonded[np.ix_(idx, idx)] = (d < cut) & ~(hyd[:, None] & hyd[None]) & ~np.eye(len(idx), dtype=bool)
        for strand in (range(n), range(n, 2 * n)):
            for r1, r2 in zip(list(strand), list(strand)[1:]):
                i = next(k for k in np.nonzero(self.owner == r1)[0] if self.names[k] == "O3'")
                j = [k for k in np.nonzero(self.owner == r2)[0] if self.names[k] == "P"]
                if j:
                    bonded[i, j[0]] = bonded[j[0], i] = True
        a = bonded.astype(np.int64)
        two = (a @ a > 0) | bonded
        three = (two.astype(np.int64) @ a > 0)
        cls = [atom_class(self.residues[o][0], nm) for o, nm in zip(self.owner, self.names)]
        lim = np.array([[contact_limit(p, q) for q in cls] for p in cls])
        heavy = np.array([c not in (4, 5) for c in cls])
        lim = np.where(three & ~two, np.where(heavy[:, None] & heavy[None], CLASH_NB, -np.inf), lim)
        lim[two | np.eye(len(x), dtype=bool)] = -np.inf
        moved = np.isin(self.owner, [r for r, res in enumerate(self.residues) if res[5]])
        self.rows = np.nonzero(moved)[0]
        self.limits = lim[self.rows]

    def residue_atoms(self, res, moves):
        base, level, partner, five, three, wobble = res
        u = self.unit
        t = u.template(base)
        if wobble:
            wobble_move(t, base, u.base_names[base], moves[base], u.twist, u.rise)
        first, last = [], []
        if five:
            if self.phosphate5:
                prev_o3 = screw(t["O3'"], -1, u.twist, u.rise)
                first.append(("OP3", t["P"] + P_OP3 * unit_vector(prev_o3 - t["P"])))
            else:
                last.append(("HO5'", place(t["C4'"], t["C5'"], t["O5'"], BOND_H["oh"], 109.5, 180.0)))
                for name in ("P", "OP1", "OP2"):
                    del t[name]
        if three:
            last.append(("HO3'", place(t["C4'"], t["C3'"], t["O3'"], BOND_H["oh"], 109.5, 180.0)))
        names = [n for n in BACKBONE + u.base_names[base] if n in t]
        names += [h for h, *_ in H_RULES["sugar"] + H_RULES[base]]
        atoms = first + [(n, t[n]) for n in names] + last
        return [(n, screw(dyad(x) if partner else x, level, u.twist, u.rise)) for n, x in atoms]

    def coords(self, moves):
        if not hasattr(self, "_fixed"):  # the residues that are not turned, once
            self._fixed = [None if res[5] else np.array([x for _n, x in self.residue_atoms(res, moves)])
                           for res in self.residues]
        return np.vstack([np.array([x for _n, x in self.residue_atoms(res, moves)]) if fixed is None else fixed
                          for res, fixed in zip(self.residues, self._fixed)])

    def margin(self, moves):
        """The least distance minus its limit of the wobble residues' atoms to every atom (Å)."""
        x = self.coords(moves)
        d = np.linalg.norm(x[self.rows][:, None] - x[None], axis=-1)
        return float((d - self.limits).min())

    def atoms(self, moves):
        x, atoms = self.coords(moves), [{} for _ in self.residues]
        for i, (o, nm) in enumerate(zip(self.owner, self.names)):
            atoms[o][nm] = x[i]
        return atoms

    def link_angles(self, moves):
        """O3'-P-O5' of every link (degrees)."""
        atoms, n, out = self.atoms(moves), len(self.seq), []
        for strand in (range(n), range(n, 2 * n)):
            for a, b in zip(list(strand), list(strand)[1:]):
                out.append(angle(atoms[a]["O3'"], atoms[b]["P"], atoms[b]["O5'"]))
        return out

    def wobble_pairs(self, moves):
        """(G atoms, U atoms) of every G·U pair."""
        atoms, n, out = self.atoms(moves), len(self.seq), []
        for k in range(n):
            r1, r2 = k, n + (n - 1 - k)
            if self.residues[r1][5]:
                g, u_ = (r1, r2) if self.residues[r1][0] == "G" else (r2, r1)
                out.append((atoms[g], atoms[u_]))
        return out


def wobble_move(t, base, names, move, twist, rise):
    """CH-26: a wobble base turned in its plane about C1' and about its glycosidic bond, then its nucleotide
    turned about the line from its P to the next nucleotide's (helix.cpp strandResidue; in place)."""
    turn, chi, backrub = move
    turn_base(t, base, names, turn, False)
    turn_base(t, base, names, chi, True)
    if backrub:
        p0 = t["P"]
        r = turn_matrix(screw(p0, 1, twist, rise) - p0, backrub)
        for name in list(t):
            t[name] = (t[name] - p0) @ r.T + p0


def turn_base(t, base, names, degrees, about_bond):
    """mdatk.builder._turn_base (in its plane about C1'), or about the glycosidic bond C1' -> N (CH-26): the base
    atoms `names` and the base hydrogens of `t` turned in place."""
    if not degrees:
        return
    n, a, b = GLYCOSIDIC[base]
    c1 = t["C1'"]
    axis = t[n] - c1 if about_bond else unit_vector(np.cross(t[a] - t[n], t[b] - t[n]))
    r = turn_matrix(axis, degrees)
    for name in tuple(names) + tuple(h for h, *_ in H_RULES[base]):
        if name in t:
            t[name] = (t[name] - c1) @ r.T + c1


class Unit:
    """The Watson-Crick unit of the constants (as helix.cpp fullTemplate builds it)."""

    def __init__(self, der, constants):
        self.twist, self.rise = constants["TWIST"], constants["RISE"]
        axis, deg = constants["_WC_BASE_TURN"]
        rot, shift = turn_matrix(np.array(axis), deg), np.array(constants["_WC_BASE_SHIFT"])
        self.backbone = {row[0]: cartesian(*row[1:]) for row in constants["_WC_BACKBONE"]}
        self.c1 = der.a_back["C1'"] @ rot.T + shift
        self.bases = {b: {n: der.a_bases[b][n] @ rot.T + shift for n in der.base_names[b]} for b in RNA}
        self.base_names = der.base_names

    def heavy(self, base):
        out = {n: self.backbone[n] if n in self.backbone else self.c1 for n in BACKBONE}
        out.update(self.bases[base])
        return out

    def template(self, base):
        """Heavy atoms and hydrogens (cached; a copy)."""
        if not hasattr(self, "_templates"):
            self._templates = {}
        if base not in self._templates:
            t = self.heavy(base)
            t.update(hydrogens(t, base))
            self._templates[base] = t
        return dict(self._templates[base])


def wobble_contexts():
    """(strand 1, strand 2 5'->3', phosphate5) of every neighbourhood of a G·U or U·G pair: the pair inside a
    G·C-capped five-level duplex with each pair type on either side; at the first and at the last level with each
    pair type beside it, 5'-OH and 5'-phosphate."""
    out = []
    for w in ("GU", "UG"):
        for a, b in itertools.product(PAIR_TYPES, PAIR_TYPES):
            out.append((["GC", a, w, b, "GC"], False))
        for a in PAIR_TYPES:
            for p5 in (False, True):
                out.append(([w, a, "GC"], p5))
                out.append((["GC", a, w], p5))
    return [("".join(p[0] for p in lv), "".join(p[1] for p in reversed(lv)), p5) for lv, p5 in out]


def lam(x, other, base):
    """The angle (degrees) between the glycosidic bond and the C1'-C1' line of a pair."""
    return angle(x[GLYCO_N[base]], x["C1'"], other["C1'"])


def wobble_measures(g, u):
    return {"G O6-U N3": float(np.linalg.norm(g["O6"] - u["N3"])), "G N1-U O2": float(np.linalg.norm(g["N1"] - u["O2"])),
            "C1'-C1'": float(np.linalg.norm(g["C1'"] - u["C1'"])), "lambda G": lam(g, u, "G"),
            "lambda U": lam(u, g, "U")}


def fit_wobble(unit, crystal):
    """CH-26: the moves of G and U (in-plane turn, turn about the glycosidic bond, turn of the nucleotide about its
    P-P line) that bring the wobble pair's G O6-U N3, G N1-U O2, C1'-C1' and glycosidic angles closest to the
    crystal G·U pairs' means (in their standard deviations; a turn about a glycosidic bond weighs one SD per
    WOBBLE_CHI_SD), every atom of the wobble residues WOBBLE_MARGIN outside the contact report in every
    neighbourhood and the O3'-P-O5' angles of the moved links in LINK_WINDOW (SLSQP from MDATK 0.1.3's turns).
    Returns ({base: (turn, chi, backrub)} rounded to 0.1 degree, the least margin, the pair's measures)."""
    helices = [Helix(unit, s1, s2, p5) for s1, s2, p5 in wobble_contexts()]
    probe = next(h for h in helices if (h.seq, h.other) == ("GCGCG", "CGUGC"))

    def moves(p):
        return {"G": tuple(float(v) for v in p[0::2]), "U": tuple(float(v) for v in p[1::2])}

    def measures(p):
        g, u = probe.wobble_pairs(moves(p))[0]
        return wobble_measures(g, u)

    def objective(p):
        m = measures(p)
        z = sum(((m[k] - crystal[k]["mean"]) / crystal[k]["sd"]) ** 2 for k in WOBBLE_FIT)
        return z + (p[2] / WOBBLE_CHI_SD) ** 2 + (p[3] / WOBBLE_CHI_SD) ** 2

    def constraints(p):
        links = probe.link_angles(moves(p))
        return np.array([h.margin(moves(p)) for h in helices] + [min(links) - LINK_WINDOW[0], LINK_WINDOW[1] - max(links)])

    def least(p):
        return float(min(h.margin(moves(p)) for h in helices))

    x0 = np.array([v for pair in zip(WOBBLE_START["G"], WOBBLE_START["U"]) for v in pair])
    sol = minimize(objective, x0, method="SLSQP",
                   constraints=[{"type": "ineq", "fun": lambda p: constraints(p) - np.r_[[WOBBLE_MARGIN] * len(helices),
                                                                                           0.0, 0.0]}],
                   options={"eps": 0.01, "maxiter": 200, "ftol": 1e-9})
    p = np.round(sol.x, 1)
    # the rounded moves: a coordinate that left a contact closer than WOBBLE_MARGIN - 0.01 is moved by 0.1 degree
    # towards the best feasible neighbour
    while least(p) < WOBBLE_MARGIN - 0.01:
        options = [p + d * e for e in np.eye(len(p)) for d in (-0.1, 0.1)]
        p = np.round(max(options, key=least), 1)
    links = probe.link_angles(moves(p))
    if min(links) < LINK_WINDOW[0] - 0.5 or max(links) > LINK_WINDOW[1] + 0.5:
        raise SystemExit(f"the G·U wobble strains its links: O3'-P-O5' {min(links):.1f}-{max(links):.1f} degrees")
    return moves(p), least(p), measures(p)


def crystal_wobble(wobbles):
    """The wobble statistics of the crystal G·U pairs."""
    rows = [wobble_measures(g, u) for _e, _labels, ((_bg, g), (_bu, u)) in wobbles]
    return summary(rows)


def number(v: float, digits: int) -> str:
    """A rounded number as C++ writes it back exactly (no trailing zeros, no -0)."""
    text = f"{round(v, digits) + 0.0:.{digits}f}".rstrip("0")
    return text + "0" if text.endswith(".") else text


def write_inc(path, constants, moves, least, wobble_unit, steps, pairs, wobble, n_units, n_wobbles):
    lines = [
        "// Generated by tools/derive_arna_unit.py from data/sources/pdb/*_arna_atoms.tsv, *_entry.tsv,",
        "// arna_symmetry.tsv (13 RNA duplex crystal structures, CC0; tools/extract_pdb_arna.py) and",
        "// data/sources/helix/arnott_arna.tsv (the Arnott bases). Do not edit. docs/DIFFERENCES.md CH-26.",
        "// Included inside a namespace that defines CylindricalAtom, WcUnit, WobbleMove and CrystalStatistic",
        "// (mdbridge/chem/reference_tables.hpp).",
        "",
        f"// The Watson-Crick A-RNA unit of MDATK 0.1.3 (MDATK-BUG-115): the mean nucleotide of {n_units} Watson-Crick",
        "// paired, stacked steps on the screw that fits them best, regularised; the Arnott C1' and bases moved by",
        "// R(axis, degrees) x + shift",
        "inline constexpr WcUnit kWcUnit = {",
        f"    {number(constants['TWIST'], 2)}, {number(constants['RISE'], 3)},",
        "    {" + ", ".join(number(v, 6) for v in constants["_WC_BASE_TURN"][0]) + "}, "
        + number(constants["_WC_BASE_TURN"][1], 4) + ",",
        "    {" + ", ".join(number(v, 4) for v in constants["_WC_BASE_SHIFT"]) + "},",
        "};",
        "inline constexpr CylindricalAtom kWcBackbone[] = {",
    ]
    for name, r, phi, z in constants["_WC_BACKBONE"]:
        lines.append(f'    {{"{name}", {number(r, 3)}, {number(phi, 2)}, {number(z, 3)}}},')
    lines += ["};", "",
              "// The G·U wobble (CH-26): turns (degrees) in the base plane about C1', about the glycosidic bond, then of",
              "// the nucleotide about the line from its P to the next P, fitted to the crystal G·U pairs (G O6-U N3,",
              f"// G N1-U O2, C1'-C1', lambda G, lambda U) with every atom {WOBBLE_MARGIN} A outside the contact report",
              f"// in every neighbourhood (least margin {least:.3f} A). The pair:",
              "// " + ", ".join(f"{k} {v:.3f}" for k, v in wobble_unit.items()),
              "inline constexpr WobbleMove kWobbleMoves[] = {"]
    for b in ("G", "U"):
        lines.append(f"    {{'{b}', " + ", ".join(number(v, 1) for v in moves[b]) + "},")
    lines += ["};", "",
              f"// The crystal statistics: steps and pairs of the {n_units} steps, the {n_wobbles} G·U wobble pairs",
              "// (group, name, mean, SD, min, max, count; Angstrom, degrees)",
              "inline constexpr CrystalStatistic kArnaCrystalStatistics[] = {"]
    for group, table in (("step", steps), ("pair", pairs), ("wobble", wobble)):
        for name in sorted(table):
            v = table[name]
            lines.append(f'    {{"{group}", "{name}", {number(v["mean"], 4)}, {number(v["sd"], 4)}, '
                         f'{number(v["min"], 4)}, {number(v["max"], 4)}, {v["n"]}}},')
    lines += ["};", ""]
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write("\n".join(lines))


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--json", default=None, help="also write the derivation (MDATK's tools/arna_unit.json form) here")
    ap.add_argument("--out", default=INC, help="the C++ tables (default src/chem/arna_unit_tables.inc)")
    ap.add_argument("--native-kernels", action="store_true", help="numpy's own BLAS kernels (not pinned)")
    args = ap.parse_args(argv)
    der, constants, out, wobbles = derive()
    if args.json:
        with open(args.json, "w") as fh:
            json.dump(out, fh, indent=1)
            fh.write("\n")
    unit = Unit(der, constants)
    crystal = crystal_wobble(wobbles)
    moves, least, wobble_unit = fit_wobble(unit, crystal)
    print("G·U wobble: " + ", ".join(f"{b} turn {m[0]:g}, chi {m[1]:g}, backrub {m[2]:g}" for b, m in moves.items())
          + f"; least margin {least:.3f} Å; " + ", ".join(f"{k} {v:.3f}" for k, v in wobble_unit.items()),
          file=sys.stderr)
    write_inc(args.out, constants, moves, least, wobble_unit, out["experiment_steps"], out["experiment_pairs"], crystal,
              out["n_units"], len(wobbles))
    return 0


if __name__ == "__main__":
    sys.exit(main())
