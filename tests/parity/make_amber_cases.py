"""Cases of `mdbridge amber cp-lib` and `mdbridge amber tip4p2005`: MDATK's helpers run on synthetic files.

    python3 -I -B tests/parity/make_amber_cases.py MDATK_CHECKOUT OUT_DIR

MDATK v0.0.4.1's amber-build writes two helper scripts that read AmberTools' files under $AMBERHOME:
`cp-lib.py` (mdatk/workflows/scripts/cp_retype.py: RNA.lib retyped to the CP phosphate oxygen types,
frcmod.cp from parm10.dat, lj_1264_pol_cp.dat) and `tip4p2005.py` (scripts/tip4p2005.py: the TIP4P/2005
box and frcmod from tip4pewbox.off). MDBridge runs them as `mdbridge amber cp-lib AMBERHOME OUTPUT_DIR` and
`mdbridge amber tip4p2005 AMBERHOME|tip4pewbox.off OUTPUT_DIR` (src/io/amber_*.cpp,
src/app/commands/amber_commands.cpp; docs/specs/m8-plan.md, W0-D), with the helpers' output byte for byte.

CI has no AmberTools, and no AmberTools file is copied into MDBridge: this script writes synthetic files
in the layouts AmberTools 26 has (OFF libraries as tleap writes them; parm10.dat's blank-line blocks:
title, MASS, hydrophilic types + BOND, ANGLE, DIHE, IMPROPER, hydrogen bonds, equivalences, MOD4 RE, END;
lj_1264_pol.dat's "TYPE value comment" lines) with made-up numbers (a seeded random.Random; atom names and
types are the standard nucleotide names and Amber types, facts). Then it runs MDATK's own `main` of both
helpers (the modules loaded from MDATK_CHECKOUT by file, standard library only) on them and records the exit
status, standard error and every file written. Also `cp_retype.pol_table` on its own (audit part 1,
test_workflows.py::test_amber_1264_with_cp_library_and_two_pass_ranges).

Where MDBridge improves on the helpers (docs/DIFFERENCES.md AM-04, AM-05), the expected data is MDATK's
functions with the improvement patched in here (IMPROVEMENTS below), and MDATK's own result is kept under
"mdatk":

* cp-lib: a parm10.dat with fewer than the five blocks is named ("list index out of range" before);
* tip4p2005: a box without its atoms or positions table, an empty atoms line, a position line without three
  numbers and a water whose M site cannot be placed are named (a traceback or "not enough values to unpack"
  before), and the new charges are written also where an atoms line ends in white space (the TIP4P-Ew
  charges were kept there without a word).

Written to OUT_DIR:

    fixtures/<name>/dat/leap/...   the synthetic AMBERHOME trees (and fixtures/<name>.off)
    outputs/<sha256>               every expected output file, once
    amber_cases.json               {"pol_table": [{"input", "output"}], "cases": [{"name", "command",
                                   "args", "setup", "status", "stderr", "files": {path: sha256}, "mdatk"?}]}

In "args", "setup", "stderr" and the file paths, {FIXTURES} is OUT_DIR/fixtures and {TMP} a new empty
directory per case (the test's own). Deterministic; standard library only.
"""

from __future__ import annotations

import contextlib
import hashlib
import importlib.util
import io
import json
import math
import os
import random
import re
import shutil
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


# ================================================================================================
# synthetic AmberTools files

RNG = random.Random(20261130)


def rnd(lo, hi):
    return lo + (hi - lo) * RNG.random()


BACKBONE = [("P", "P", 15), ("OP1", "O2", 8), ("OP2", "O2", 8), ("O5'", "OS", 8), ("C5'", "CI", 6),
            ("H5'", "H1", 1), ("H5''", "H1", 1), ("C4'", "CT", 6), ("H4'", "H1", 1), ("O4'", "OS", 8),
            ("C1'", "CT", 6), ("H1'", "H2", 1)]
BASES = {
    "A": [("N9", "N*", 7), ("C8", "CK", 6), ("H8", "H5", 1), ("N7", "NB", 7), ("C5", "CB", 6), ("C6", "CA", 6),
          ("N6", "N2", 7), ("H61", "H", 1), ("H62", "H", 1), ("N1", "NC", 7), ("C2", "CQ", 6), ("H2", "H5", 1),
          ("N3", "NC", 7), ("C4", "CB", 6)],
    "C": [("N1", "N*", 7), ("C6", "CM", 6), ("H6", "H4", 1), ("C5", "CM", 6), ("H5", "HA", 1), ("C4", "CA", 6),
          ("N4", "N2", 7), ("H41", "H", 1), ("H42", "H", 1), ("N3", "NC", 7), ("C2", "C", 6), ("O2", "O", 8)],
    "G": [("N9", "N*", 7), ("C8", "CK", 6), ("H8", "H5", 1), ("N7", "NB", 7), ("C5", "CB", 6), ("C6", "C", 6),
          ("O6", "O", 8), ("N1", "NA", 7), ("H1", "H", 1), ("C2", "CA", 6), ("N2", "N2", 7), ("H21", "H", 1),
          ("H22", "H", 1), ("N3", "NC", 7), ("C4", "CB", 6)],
    "U": [("N1", "N*", 7), ("C6", "CM", 6), ("H6", "H4", 1), ("C5", "CM", 6), ("H5", "HA", 1), ("C4", "C", 6),
          ("O4", "O", 8), ("N3", "NA", 7), ("H3", "H", 1), ("C2", "C", 6), ("O2", "O", 8)],
}
SUGAR = [("C3'", "CT", 6), ("H3'", "H1", 1), ("C2'", "CT", 6), ("H2'", "H1", 1), ("O2'", "OH", 8),
         ("HO2'", "HO", 1), ("O3'", "OS", 8)]


def nucleotide(unit, types=None):
    """Atoms (name, type, element) of a nucleotide unit: A, A5 (5'-OH), A3 (3'-OH), AN (both)."""
    base, end = unit[0], unit[1:]
    atoms = list(BACKBONE)
    if end in ("5", "N"):
        atoms = [("HO5'", "HO", 1), ("O5'", "OH", 8)] + atoms[4:]
    atoms += BASES[base] + SUGAR
    if end in ("3", "N"):
        atoms = [(n, "OH" if n == "O3'" else t, e) for n, t, e in atoms] + [("HO3'", "HO", 1)]
    if types:
        atoms = [(n, types.get(t, t), e) for n, t, e in atoms]
    return atoms


def off_unit(unit, atoms, residue, restype="n"):
    """The tables of one unit of an OFF library, in the order and layout tleap writes them."""
    e = f"!entry.{unit}.unit"
    n = len(atoms)
    out = [f"{e}.atoms table  str name  str type  int typex  int resx  int flags  int seq  int elmnt  dbl chg"]
    out += [f' "{a}" "{t}" 0 1 131072 {k} {el} {rnd(-0.9, 0.9):.6f}' for k, (a, t, el) in enumerate(atoms, 1)]
    out += [f"{e}.atomspertinfo table  str pname  str ptype  int ptypex  int pelmnt  dbl pchg"]
    out += [f' "{a}" "{t}" 0 -1 0.0' for a, t, _el in atoms]
    out += [f"{e}.boundbox array dbl", " -1.000000", " 0.0", " 0.0", " 0.0", " 0.0",
            f"{e}.childsequence single int", " 2", f"{e}.connect array int", " 1", f" {n}",
            f"{e}.connectivity table  int atom1x  int atom2x  int flags"]
    out += [f" {k} {k + 1} 1" for k in range(1, n)]
    out += [f"{e}.hierarchy table  str abovetype  int abovex  str belowtype  int belowx", ' "U" 0 "R" 1']
    out += [f' "R" 1 "A" {k}' for k in range(1, n + 1)]
    out += [f"{e}.name single str", f' "{unit}"', f"{e}.positions table  dbl x  dbl y  dbl z"]
    out += [f" {rnd(-8, 8):.6f} {rnd(-8, 8):.6f} {rnd(-8, 8):.6f}" for _ in atoms]
    out += [f"{e}.residueconnect table  int c1x  int c2x  int c3x  int c4x  int c5x  int c6x", f" 1 {n} 0 0 0 0",
            f"{e}.residues table  str name  int seq  int childseq  int startatomx  str restype  int imagingx",
            f' "{residue}" 1 {n + 1} 1 "{restype}" 0',
            f"{e}.residuesPdbSequenceNumber array int", " 0",
            f"{e}.solventcap array dbl", " -1.000000", " 0.0", " 0.0", " 0.0", " 0.0",
            f"{e}.velocities table  dbl x  dbl y  dbl z"]
    out += [" 0.0 0.0 0.0"] * n
    return out


def rna_lib(units=("A", "A3", "A5", "AN", "C", "G", "G5", "U3"), types=None):
    """An RNA.lib: nucleotide units and the hydroxyl cap OHE (whose O is an OH, untouched)."""
    lines = ["!!index array str"] + [f' "{u}"' for u in units] + [' "OHE"']
    for u in units:
        lines += off_unit(u, nucleotide(u, types), u)
    lines += off_unit("OHE", [("HO5'", "HO", 1), ("O5'", "OH", 8)], "OHE", restype="?")
    return "\n".join(lines) + "\n"


MASSES = [("C", "12.01", "sp2 C carbonyl group"), ("CA", "12.01", "sp2 C pure aromatic"),
          ("CB", "12.01", "sp2 aromatic C, 5&6 membered ring junction"), ("CI", "12.01", "parmbsc0"),
          ("CK", "12.01", "sp2 C 5 memb.ring in purines"), ("CM", "12.01", "sp2 C  pyrimidines in pos. 5 & 6"),
          ("CQ", "12.01", "sp2 C in 5 mem.ring of purines between 2 N"), ("CT", "12.01", "sp3 aliphatic C"),
          ("H", "1.008", "H bonded to nitrogen atoms"), ("HA", "1.008", "H arom. bond. to C without elctrwd."),
          ("HO", "1.008", "hydroxyl group"), ("H1", "1.008", "H aliph. bond. to C with 1 electrwd. group"),
          ("H2", "1.008", "H aliph. bond. to C with 2 electrwd. groups"), ("H4", "1.008", "H arom. bond. to C"),
          ("H5", "1.008", "H arom.at C with 2 elctrwd. gr,+HCOO group"), ("N", "14.01", "sp2 nitrogen in amide"),
          ("NA", "14.01", "sp2 N in 5 memb.ring w.H atom"), ("NB", "14.01", "sp2 N in 5 memb.ring w/LP"),
          ("NC", "14.01", "sp2 N in 6 memb.ring w/LP"), ("N*", "14.01", "sp2 N"),
          ("N2", "14.01", "sp2 N in amino groups"), ("O", "16.00", "carbonyl group oxygen"),
          ("O2", "16.00", "carboxyl and phosphate group oxygen"), ("OH", "16.00", "oxygen in hydroxyl group"),
          ("OS", "16.00", "ether and ester oxygen (5 Å)"), ("P", "30.97", "phosphate"),
          ("EP", "0.00", "extra point")]


def bond(a, b, comment=""):
    return f"{a:<2}-{b:<2}  {rnd(200, 700):5.1f}    {rnd(0.9, 1.7):5.3f}       {comment}".rstrip()


def angle(a, b, c, comment=""):
    return f"{a:<2}-{b:<2}-{c:<2}  {rnd(40, 160):6.1f}      {rnd(95, 130):6.2f}    {comment}".rstrip()


def dihe(a, b, c, d, n, terms, comment=""):
    out = []
    for k, pn in enumerate(terms):
        div = n if a == "X" else 1
        last = k == len(terms) - 1
        out.append(f"{a:<2}-{b:<2}-{c:<2}-{d:<2}  {div:2d}    {rnd(0, 2.5):7.5f}     {rnd(0, 360):9.5f}"
                   f"       {(pn if last else -pn):5.1f}         {comment}".rstrip())
    return out


def improper(a, b, c, d, comment=""):
    return f"{a:<2}-{b:<2}-{c:<2}-{d:<2}         {rnd(0.5, 11):4.1f}         180.          2.           {comment}" \
        .rstrip()


def parm10(blocks=None, title="PARM99 + frcmod.ff99SB + frcmod.parmbsc0 + OL3 for RNA (synthetic test file)",
           bond_extra=""):
    """A parm10.dat in AmberTools' layout, made-up numbers; ``blocks`` keeps only the first N blocks."""
    mass = [f"{t:<2} {m:<6}        {rnd(0, 2):5.3f}               {c}" for t, m, c in MASSES]
    bonds = ["C   H   HO  N   NA  NB  NC  N2  NT  N2  N3  N*  O   OH  OS  P   O2"]
    bonds += [bond("C", "CA"), bond("C", "O2", "JCC,7,(1986),230; GLU,ASP" + bond_extra), bond("C", "OS"),
              bond("CA", "CB"), bond("CI", "CT", "parmbsc0"), bond("CT", "OS", "NUCLEIC ACIDS"), bond("O2", "P"),
              bond("OS", "P"), bond("HO", "OS", "NUCLEOTIDE ENDS"), bond("EP", "OS", "or 0.35"),
              bond("OS", "CI", "parmbsc0"), bond("OS", "OS", "peroxide"), bond("CT", "N*"), bond("HO", "OH")]
    angles = [angle("CA", "C", "OS"), angle("CT", "C", "O2"), angle("O2", "C", "O2", "AA GLU (SCH JPC 79,2379)"),
              angle("H1", "CT", "OS"), angle("CT", "CT", "OS"), angle("OS", "CT", "OS"), angle("OS", "CT", "N*"),
              angle("CT", "OS", "CT"), angle("CT", "OS", "P"), angle("P", "OS", "P"), angle("O2", "P", "O2"),
              angle("O2", "P", "OS"), angle("OS", "P", "O2", "the reverse of O2-P-OS"), angle("OS", "P", "OS"),
              angle("OH", "P", "OS"), angle("CT", "OS", "EP"), angle("CT", "CT", "N*"), angle("OS", "CI", "CT"),
              angle("CI", "OS", "P")]
    dihes = (dihe("X", "C", "OS", "X", 2, [2.0], "Junmei et al, 1999") + dihe("X", "CT", "OS", "X", 3, [3.0])
             + dihe("X", "OS", "P", "X", 3, [3.0]) + dihe("X", "CT", "CT", "X", 9, [3.0])
             + dihe("OS", "P", "OS", "CI", 1, [1.0, 2.0, 3.0], "alfa")
             + dihe("CT", "CT", "CI", "OS", 1, [1.0, 2.0, 3.0], "gamma")
             + dihe("OS", "CT", "N*", "CK", 1, [1.0, 2.0, 3.0, 4.0], "ol3 chi ade")
             + dihe("OH", "P", "OS", "CT", 1, [3.0, 2.0])
             + dihe("OS", "P", "OS", "CT", 1, [3.0, 2.0], "gg> ene.631g*/mp2")
             + dihe("CT", "OS", "CT", "OS", 1, [3.0, 2.0, 1.0])
             + dihe("OS", "CT", "CT", "OS", 1, [3.0, 2.0])
             + dihe("H1", "CT", "CT", "OS", 1, [3.0, 1.0])
             + dihe("CT", "CT", "OS", "P", 1, [3.0])
             + dihe("OS", "P", "OS", "CT", 1, [1.0], "the same key again, not next to its group")
             + dihe("CT", "CT", "N*", "CK", 1, [2.0]))
    impropers = [improper("X", "O2", "C", "O2", "JCC,7,(1986),230"), improper("X", "X", "C", "O"),
                 improper("CA", "CA", "C", "OS"), improper("OS", "H1", "CT", "H1"), improper("X", "X", "N*", "CT")]
    rest = [["HW  OW  0000.     0000.                                4.    flag for fast water"],
            ["N   NA  N2  N*  NC  NB  NT  NY", "C*  CA  CB  CC  CD  CK  CM  CN  CQ  CR  CV  CW  CY  CZ  CP  CS"],
            ["MOD4      RE"] + [f"  {t:<2}          {rnd(0.6, 2.1):.4f}  {rnd(0.01, 0.2):.4f}" for t, _m, _c in MASSES],
            ["END"]]
    out = [mass, bonds, angles, dihes, impropers] + rest
    if blocks is not None:
        out = out[:blocks]
    return title + "\n" + "\n\n".join("\n".join(b) for b in out) + "\n" + ("\n" if blocks is not None else "")


def pol_file(names=None):
    rows = [("H", 0.387), ("HC", 0.387), ("HO", 0.0), ("C", 0.36), ("CT", 0.878), ("N", 0.53), ("O", 0.569),
            ("O2", 0.569), ("OH", 0.637), ("OP", 0.569), ("OS", 0.637), ("P", 1.538), ("MG", 0.12)]
    if names is not None:
        rows = [r for r in rows if r[0] in names]
    lines = [f"{t:<6}{v:.3f}    Referenced or adopted from Miller JACS,112,8533(1990)" for t, v in rows]
    return "\n".join(lines + ["M0    0.000    Treat as zero"]) + "\n"


# TIP4P-Ew geometry (Horn et al., J. Chem. Phys. 120, 9665 (2004)): the box the helper starts from
EW_ROH, EW_HOH, EW_DOM = 0.9572, 104.52, 0.125


def water(o):
    """O, H1, H2, EPW of a randomly oriented TIP4P-Ew water at ``o``."""
    q = [RNG.gauss(0, 1) for _ in range(4)]
    n = math.sqrt(sum(c * c for c in q))
    w, x, y, z = (c / n for c in q)
    rot = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
           [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
           [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    t = math.radians(EW_HOH)
    local = [(0.0, 0.0, 0.0), (EW_ROH, 0.0, 0.0), (EW_ROH * math.cos(t), EW_ROH * math.sin(t), 0.0),
             (EW_DOM * math.cos(t / 2), EW_DOM * math.sin(t / 2), 0.0)]
    return [[o[i] + sum(rot[i][j] * p[j] for j in range(3)) for i in range(3)] for p in local]


def box_off(n_side=4, minimal=False, unit="TIP4PEWBOX", index=None, mutate=None):
    """A tip4pewbox.off: n_side**3 waters on a grid with random orientations, the tables of AmberTools' box
    (``minimal``: index, atoms and positions only). ``mutate(sections)`` edits the {field: lines} first."""
    waters = []
    for i in range(n_side):
        for j in range(n_side):
            for k in range(n_side):
                waters.append(water([3.1 * i + rnd(-0.3, 0.3) - 6, 3.1 * j + rnd(-0.3, 0.3) - 6,
                                     3.1 * k + rnd(-0.3, 0.3) - 6]))
    names = [("O", "OW", 8, "0.0"), ("H1", "HW", 1, "0.520000"), ("H2", "HW", 1, "0.520000"),
             ("EPW", "EP", 0, "-1.040000")]
    sec = {"atoms": [f' "{n}" "{t}" 0 {w} 131072 {k} {el} {c}' for w in range(1, len(waters) + 1)
                     for k, (n, t, el, c) in enumerate(names, 1)],
           "atomspertinfo": [f' "{n}" "{t}" 0 -1 0.0' for _ in waters for n, t, _e, _c in names],
           "boundbox": [" 1.000000", " 90.000000", f" {3.1 * n_side:.6f}", f" {3.1 * n_side:.6f}",
                        f" {3.1 * n_side:.6f}"],
           "childsequence": [f" {len(waters) + 1}"],
           "connect": [" 0", " 0"],
           "connectivity": [line for w in range(len(waters)) for line in
                            (f" {4 * w + 2} {4 * w + 1} 1", f" {4 * w + 3} {4 * w + 2} 1", f" {4 * w + 3} {4 * w + 1} 1",
                             f" {4 * w + 4} {4 * w + 1} 1")],
           "hierarchy": [line for w in range(1, len(waters) + 1) for line in
                         [f' "U" 0 "R" {w}'] + [f' "R" {w} "A" {4 * (w - 1) + k}' for k in range(1, 5)]],
           "name": [' ""'],
           "positions": [f" {x:.6f} {y:.6f} {z:.6f}" for wat in waters for x, y, z in wat],
           "residueconnect": [f" {4 * w + 1} {4 * w + 1} 0 0 0 0" for w in range(len(waters))],
           "residues": [f' "WAT" {w} 5 {4 * (w - 1) + 1} "w" 0' for w in range(1, len(waters) + 1)],
           "residuesPdbSequenceNumber": [f" {w}" for w in range(1, len(waters) + 1)],
           "solventcap": [" -1.000000", " 0.0", " 0.0", " 0.0", " 0.0"],
           "velocities": [" 0.0 0.0 0.0"] * (4 * len(waters))}
    heads = {"atoms": "table  str name  str type  int typex  int resx  int flags  int seq  int elmnt  dbl chg",
             "atomspertinfo": "table  str pname  str ptype  int ptypex  int pelmnt  dbl pchg",
             "boundbox": "array dbl", "childsequence": "single int", "connect": "array int",
             "connectivity": "table  int atom1x  int atom2x  int flags",
             "hierarchy": "table  str abovetype  int abovex  str belowtype  int belowx", "name": "single str",
             "positions": "table  dbl x  dbl y  dbl z",
             "residueconnect": "table  int c1x  int c2x  int c3x  int c4x  int c5x  int c6x",
             "residues": "table  str name  int seq  int childseq  int startatomx  str restype  int imagingx",
             "residuesPdbSequenceNumber": "array int", "solventcap": "array dbl",
             "velocities": "table  dbl x  dbl y  dbl z"}
    if minimal:
        sec = {k: sec[k] for k in ("atoms", "positions")}
    if mutate:
        mutate(sec)
    lines = ["!!index array str"] + [f' "{u}"' for u in (index or [unit])]
    for field, body in sec.items():
        lines.append(f"!entry.{unit}.unit.{field} {heads[field]}")
        lines += body
    return "\n".join(lines) + "\n"


def crlf(text):
    return text.replace("\n", "\r\n")


def write_fixtures(out):
    """{name: {relative path: bytes}}: the AMBERHOME trees (a directory entry: a file "keep" inside)."""
    lib, parm, pol = rna_lib(), parm10(bond_extra="\x1cdivided by a file separator"), pol_file()
    box = box_off()
    small = lambda **kw: box_off(n_side=1, **kw)  # noqa: E731 (one water: the error fixtures)
    L, P, R, B = "dat/leap/lib/RNA.lib", "dat/leap/parm/parm10.dat", "dat/leap/parm/lj_1264_pol.dat", \
        "dat/leap/lib/tip4pewbox.off"

    def edit(field, fn):
        def run(sec):
            sec[field] = fn(sec[field])
        return run

    def pop(field):
        return lambda sec: sec.pop(field)

    small_lib = rna_lib(units=("A", "U3"))  # the other fixtures' smaller library
    homes = {
        "full": {L: lib, P: parm, R: pol, B: box},
        "nopol": {L: small_lib, P: parm},
        "crlf": {L: crlf(lib), P: crlf(parm), R: crlf(pol), B: crlf(box)},
        # a form feed and a lone CR split lines too (Python's str.splitlines)
        "breaks": {L: lib.replace(' "C8" "CK"', '\x0c "C8" "CK"', 1),
                   P: parm.replace("\n", "\r", 3), R: pol},
        "polnone": {L: small_lib, P: parm, R: pol_file(names=("H", "C", "N"))},
        "poldir": {L: small_lib, P: parm, R + "/keep": ""},
        "shortparm": {L: small_lib, P: parm10(blocks=3)},
        "fourblocks": {L: small_lib, P: parm10(blocks=4)},
        "nophos": {L: rna_lib(units=("A", "U3"), types={"O2": "O", "OS": "OH"}), P: parm},
        "onlyop": {L: rna_lib(units=("A", "U3"), types={"OS": "OH"}), P: parm},
        "badutf8": {L: small_lib.replace('"OHE"', '"OH\udcff"', 1), P: parm},
        "nolib": {P: parm},
        "noparm": {L: small_lib},
        "libdir": {L + "/keep": "", P: parm},
        # tip4p2005: improvements (AM-05) and MDATK's own refusals
        "boxmany": {B: box_off(n_side=6, minimal=True)},
        "boxprefix": {B: "made by hand, before the index\n\n" + small()},
        "boxtrailing": {B: small(mutate=edit("atoms", lambda ls: [ln + "  " for ln in ls]))},
        "boxtwounits": {B: small(index=["TIP4PEWBOX", "OTHER"])},
        "boxwrongunit": {B: small(index=["TIP3PBOX"])},
        "boxorder": {B: small(mutate=edit("atoms", lambda ls: [ls[1], ls[0]] + ls[2:]))},
        "boxcount": {B: small(mutate=edit("positions", lambda ls: ls[:-1]))},
        "boxnoatoms": {B: small(mutate=pop("atoms"))},
        "boxnopositions": {B: small(mutate=pop("positions"))},
        "boxblankatom": {B: small(mutate=edit("atoms", lambda ls: ls[:2] + ["   "] + ls[2:]))},
        "boxshortpos": {B: small(mutate=edit("positions", lambda ls: ls[:1] + [" 1.0 2.0"] + ls[2:]))},
        "boxbadfloat": {B: small(mutate=edit("positions", lambda ls: ls[:2] + [" 1.0 x 2.0"] + ls[3:]))},
        "boxdegenerate": {B: small(mutate=edit("positions", lambda ls: [ls[0], ls[0]] + ls[2:]))},
        "boxnan": {B: small(mutate=edit("positions", lambda ls: [" nan 0.0 1.0"] + ls[1:]))},
        "boxprecise": {B: small(mutate=edit("positions", lambda ls: [" 0.0000005 -0.0000005 1.23456789"] + ls[1:]))},
    }
    root = os.path.join(out, "fixtures")
    for name, files in homes.items():
        for rel, text in files.items():
            path = os.path.join(root, name, *rel.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            data = text.encode("utf-8", "surrogateescape")  # "\udcff": the byte 0xff
            with open(path, "wb") as fh:
                fh.write(data)
    return root


# ================================================================================================
# the cases

CP_CASES = [  # name, args, setup (files made empty in {TMP} first; "dir/" a directory)
    ("full", ["{FIXTURES}/full", "{TMP}/out"], []),
    ("nopol", ["{FIXTURES}/nopol", "{TMP}/out"], []),
    ("crlf", ["{FIXTURES}/crlf", "{TMP}/out"], []),
    ("breaks", ["{FIXTURES}/breaks", "{TMP}/out"], []),
    ("polnone", ["{FIXTURES}/polnone", "{TMP}/out"], []),
    ("poldir", ["{FIXTURES}/poldir", "{TMP}/out"], []),
    ("shortparm", ["{FIXTURES}/shortparm", "{TMP}/out"], []),
    ("fourblocks", ["{FIXTURES}/fourblocks", "{TMP}/out"], []),
    ("nophos", ["{FIXTURES}/nophos", "{TMP}/out"], []),
    ("onlyop", ["{FIXTURES}/onlyop", "{TMP}/out"], []),
    ("badutf8", ["{FIXTURES}/badutf8", "{TMP}/out"], []),
    ("nolib", ["{FIXTURES}/nolib/", "{TMP}/out"], []),
    ("noparm", ["{FIXTURES}/noparm", "{TMP}/out"], []),
    ("libdir", ["{FIXTURES}/libdir", "{TMP}/out"], []),
    ("nohome", ["{FIXTURES}/does-not-exist", "{TMP}/out"], []),
    ("out-is-file", ["{FIXTURES}/full", "{TMP}/blocker"], ["blocker"]),
    ("out-under-file", ["{FIXTURES}/full", "{TMP}/blocker/out"], ["blocker"]),
    ("out-nested", ["{FIXTURES}/full", "{TMP}/a/b/c/"], []),
    ("out-exists", ["{FIXTURES}/nopol", "{TMP}/out"], ["out/", "out/RNA_CP.lib"]),
    ("out-file-is-dir", ["{FIXTURES}/full", "{TMP}/out"], ["out/", "out/RNA_CP.lib/"]),
]
TIP_CASES = [
    ("home", ["{FIXTURES}/full", "{TMP}/out"], []),
    ("file", ["{FIXTURES}/full/dat/leap/lib/tip4pewbox.off", "{TMP}/out"], []),
    ("crlf", ["{FIXTURES}/crlf", "{TMP}/out"], []),
    ("many", ["{FIXTURES}/boxmany", "{TMP}/out"], []),
    ("prefix", ["{FIXTURES}/boxprefix", "{TMP}/out"], []),
    ("trailing", ["{FIXTURES}/boxtrailing", "{TMP}/out"], []),
    ("twounits", ["{FIXTURES}/boxtwounits", "{TMP}/out"], []),
    ("wrongunit", ["{FIXTURES}/boxwrongunit", "{TMP}/out"], []),
    ("order", ["{FIXTURES}/boxorder", "{TMP}/out"], []),
    ("count", ["{FIXTURES}/boxcount", "{TMP}/out"], []),
    ("noatoms", ["{FIXTURES}/boxnoatoms", "{TMP}/out"], []),
    ("nopositions", ["{FIXTURES}/boxnopositions", "{TMP}/out"], []),
    ("blankatom", ["{FIXTURES}/boxblankatom", "{TMP}/out"], []),
    ("shortpos", ["{FIXTURES}/boxshortpos", "{TMP}/out"], []),
    ("badfloat", ["{FIXTURES}/boxbadfloat", "{TMP}/out"], []),
    ("degenerate", ["{FIXTURES}/boxdegenerate", "{TMP}/out"], []),
    ("nan", ["{FIXTURES}/boxnan", "{TMP}/out"], []),
    ("precise", ["{FIXTURES}/boxprecise", "{TMP}/out"], []),
    ("nobox", ["{FIXTURES}/nopol", "{TMP}/out"], []),
    ("nofile", ["{FIXTURES}/nothing.off", "{TMP}/out"], []),
    ("out-is-file", ["{FIXTURES}/full", "{TMP}/blocker"], ["blocker"]),
]
POL_INPUTS = [
    "O2    0.569    x\nOS    0.637    y\n",  # MDATK's test_amber_1264_with_cp_library_and_two_pass_ranges
    "", "\n", "\n\n\n", "O2 0.5", "OS\t0.6\tcomment\nO2 0.5 a\nO2 0.7 later\n", "O2\nOS 1.0\n",
    "H 0.3\nC 0.4\n", "OP 0.569\nO2 0.569\n", "O2 0.5\r\nOS 0.6\r\n", "  O2   0.123456789  \n", "OS 1 2 3\n",
]

# MDBridge's messages where the helpers crash or say something unclear (AM-04, AM-05)
CP_LAYOUT = ("parm10.dat: {n} of the blocks MASS, BOND, ANGLE, DIHE and IMPROPER (separated by blank lines) "
             "found; not an Amber parm*.dat file")
TIP_NO_TABLE = "TIP4PEWBOX has no {field} table"
TIP_BLANK = "TIP4PEWBOX atoms table: line {line} is empty"
TIP_COUNT = "TIP4PEWBOX positions table: line {line} has {n} numbers, expected x y z"
TIP_DEGENERATE = ("TIP4PEWBOX water {water}: an O-H vector or the H-O-H bisector has zero length, so the M site "
                  "cannot be placed")


def improve_cp(module):
    """cp_retype with AM-04: _parm_sections names a file with too few blocks."""
    original = module._parm_sections

    def parm_sections(text):
        blocks = [[]]
        for line in text.splitlines()[1:]:
            if line.strip():
                blocks[-1].append(line)
            elif blocks[-1]:
                blocks.append([])
        if len(blocks) < 5:
            raise ValueError(CP_LAYOUT.format(n=len([b for b in blocks if b])))
        return original(text)

    module._parm_sections = parm_sections
    return module


class _Re:
    """The re module for tip4p2005.off_text with AM-05's charge pattern: the last word before trailing white
    space (MDATK's r"\\S+$" matched nothing there and kept the TIP4P-Ew charge)."""

    def sub(self, pattern, repl, text):
        if pattern == r"\S+$":
            pattern = r"\S+(?=\s*$)"
        return re.sub(pattern, repl, text)


def improve_tip(module):
    """tip4p2005 with AM-05: the tables checked first, in MDBridge's order, with its messages."""
    original = module.off_text

    def off_text(text):
        secs = module._sections(text)
        if (not secs or secs[0][0].strip() != "!!index array str" or len(secs[0][1]) != 1
                or secs[0][1][0].strip() != '"TIP4PEWBOX"'):
            return original(text)  # MDATK's message
        body = {head.split()[0].rsplit(".", 1)[-1]: lines for head, lines in secs[1:]}
        if "atoms" not in body:
            raise ValueError(TIP_NO_TABLE.format(field="atoms"))
        for k, ln in enumerate(body["atoms"], 1):
            if not ln.split():
                raise ValueError(TIP_BLANK.format(line=k))
        names = [ln.split()[0].strip('"') for ln in body["atoms"]]
        if not names or len(names) % 4 or any(names[i:i + 4] != ["O", "H1", "H2", "EPW"]
                                              for i in range(0, len(names), 4)):
            return original(text)  # MDATK's message
        if "positions" not in body:
            raise ValueError(TIP_NO_TABLE.format(field="positions"))
        pos = []
        for k, ln in enumerate(body["positions"], 1):
            values = [float(v) for v in ln.split()]
            if len(values) != 3:
                raise ValueError(TIP_COUNT.format(line=k, n=len(values)))
            pos.append(values)
        if len(pos) != len(names):
            return original(text)  # MDATK's message
        for i in range(0, len(pos), 4):
            u1 = [a - b for a, b in zip(pos[i + 1], pos[i])]
            u2 = [a - b for a, b in zip(pos[i + 2], pos[i])]
            n1, n2 = math.sqrt(sum(a * a for a in u1)), math.sqrt(sum(a * a for a in u2))
            if n1 == 0 or n2 == 0 or math.sqrt(sum((a / n1 + b / n2) ** 2 for a, b in zip(u1, u2))) == 0:
                raise ValueError(TIP_DEGENERATE.format(water=i // 4 + 1))
        return original(text)

    module.off_text = off_text
    module.re = _Re()
    return module


def run_main(module, args):
    """(status, stderr, exception text or None) of module.main(args)."""
    err = io.StringIO()
    try:
        with contextlib.redirect_stderr(err):
            status = module.main(list(args))
        return status, err.getvalue(), None
    except Exception as exc:  # a crash: the traceback's last line
        return 1, err.getvalue(), f"{type(exc).__name__}: {exc}"


def run_case(load_module, improve, fixtures, outputs, name, args, setup):
    """The case as MDBridge must run it (MDATK improved) and, when it differs, MDATK's own result."""
    results = []
    for improved in (True, False):
        tmp = tempfile.mkdtemp(prefix="mdbridge-amber-")
        try:
            for rel in setup:
                path = os.path.join(tmp, *rel.rstrip("/").split("/"))
                if rel.endswith("/"):
                    os.makedirs(path, exist_ok=True)
                else:
                    os.makedirs(os.path.dirname(path), exist_ok=True)
                    open(path, "w").close()
            sub = lambda s: s.replace("{FIXTURES}", fixtures).replace("{TMP}", tmp)  # noqa: E731
            back = lambda s: s.replace(tmp, "{TMP}").replace(fixtures, "{FIXTURES}")  # noqa: E731
            module = load_module()
            if improved:
                improve(module)
            status, err, exc = run_main(module, [sub(a) for a in args])
            files = {}
            for top, dirs, names in os.walk(tmp):
                dirs.sort()
                for n in sorted(names):
                    path = os.path.join(top, n)
                    with open(path, "rb") as fh:
                        data = fh.read()
                    rel = os.path.relpath(path, tmp).replace(os.sep, "/")
                    digest = hashlib.sha256(data).hexdigest()
                    files[rel] = digest
                    if improved:
                        with open(os.path.join(outputs, digest), "wb") as fh:
                            fh.write(data)
            result = {"status": status, "stderr": back(err), "files": files}
            if exc is not None:
                result["exception"] = back(exc)
            results.append(result)
        finally:
            shutil.rmtree(tmp)
    case = {"name": name, "args": args, "setup": setup, **results[0]}
    if "exception" in case:
        raise SystemExit(f"{name}: the improved helper still crashes: {case['exception']}")
    if results[1] != results[0]:
        case["mdatk"] = results[1]
    return case


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 2:
        raise SystemExit(__doc__.split("\n\n")[1])
    if not sys.flags.utf8_mode:  # the helpers open files with the locale's encoding: UTF-8, as on Linux
        os.execv(sys.executable, [sys.executable, "-X", "utf8", *sys.orig_argv[1:]])
    mdatk, out = (os.path.abspath(a) for a in argv)
    scripts = os.path.join(mdatk, "mdatk", "workflows", "scripts")
    counter = iter(range(1 << 30))

    def loader(module_name):
        return lambda: load(os.path.join(scripts, module_name + ".py"), f"_amber_{module_name}_{next(counter)}")

    if os.path.isdir(out):
        shutil.rmtree(out)
    os.makedirs(os.path.join(out, "outputs"))
    fixtures = write_fixtures(out)
    cases = []
    for command, module_name, improve, table in (("cp-lib", "cp_retype", improve_cp, CP_CASES),
                                                 ("tip4p2005", "tip4p2005", improve_tip, TIP_CASES)):
        for name, args, setup in table:
            case = run_case(loader(module_name), improve, fixtures, os.path.join(out, "outputs"),
                            f"{command}:{name}", args, setup)
            cases.append({"command": command, **case})
    cp = loader("cp_retype")()
    pol = [{"input": text, "output": cp.pol_table(text)} for text in POL_INPUTS]
    with open(os.path.join(out, "amber_cases.json"), "w", encoding="utf-8", newline="\n") as fh:
        json.dump({"pol_table": pol, "cases": cases}, fh, indent=1, ensure_ascii=True)
        fh.write("\n")
    changed = sum(1 for c in cases if "mdatk" in c)
    print(f"{len(cases)} cases ({changed} improved), {len(pol)} pol_table cases, "
          f"{len(os.listdir(os.path.join(out, 'outputs')))} output files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
