"""MDBridge's deliberate differences in MDATK v0.0.4.1's PDB preparation of the Amber build
(mdatk/workflows/scripts/prep_pdb.py, the prep.py of amber-build scripts; `mdbridge pdb prep`,
src/chem/prep.cpp; docs/DIFFERENCES.md WG-25), as test-side patches of its source, so that
make_prep_cases.py records MDBridge's behaviour from MDATK's own function.

load(checkout) returns 0.0.4.1's module with PATCHES applied, in order; each patch's MDATK text
must occur exactly once when its turn comes, or loading stops. Where a later MDATK fixed the point,
its lines are taken (MDATK 0.1.2's prep_pdb.py, unchanged since the version named):

  a  (MDATK 0.0.13) nucleotide_keys: only a residue with sugar atoms (a primed or '*' name) loses its
     5'-phosphate; a PO2 bridge or a phosphate ion keeps its atoms, also at a chain start. MDBridge
     takes the key from the padded line as prepare() does (0.0.13 slices the unpadded line, which
     differs for a line that ends before column 27)
  b  (MDATK 0.0.12) drop_virtual: Rosetta's VRT / XXX residues removed before the chain logic, their
     atoms counted in the summary (", N atoms of Rosetta virtual residues")
  c  (MDATK 0.0.12) an empty slot of a model check is named: "X is an empty slot of a model check
     (empty slot 2 of 3: only 1 models passed): no model to build"
  d  (MDBridge) the water names: prep's own, the PDB tools' (pdbtools._WATER: T3P, SPC, OPC ...) and
     the independent table's (tools/gen_data_tables.py water_residues: TP3, SPCE, OP3 ...)
  e  (MDBridge) without an element column, an atom whose (residue, name) the independent residue
     table gives an element (gen_data_tables.residue_atom_elements: the HG mercury ion, HF hafnium)
     is a hydrogen only if that element is H / D
  f  (MDBridge, owner decision D5) alternate locations: the first location ("", "A" or "1", as
     chem::fit_to_map and mutate keep it) stays, with its column 17 blanked; atoms of the others are
     removed before the chain logic and counted (", N alternate-location atoms")
  g  (MDBridge) "no atoms found" only when the first model has no ATOM / HETATM record; when every
     record was removed: "no atoms left in X: all N atom records were removed (...)"
  h  (MDBridge) an output that cannot be written: "ERROR: [Errno 2] No such file or directory: ..."
     and status 1 (0.0.4.1: a traceback)

The stats dict gains "records" (g) and "altlocs" (f) always, "virtual" (b) with drop_virtual, as
0.0.12 has it. Standard library only.
"""

from __future__ import annotations

import os
import types

MODULE = os.path.join("mdatk", "workflows", "scripts", "prep_pdb.py")

PATCHES = [
    # --- a (0.0.13)
    ("a", '\n\ndef is_hydrogen(line):\n',
     '\n\ndef nucleotide_keys(lines):\n'
     '    """(chain, residue number + insertion code) of the residues with sugar atoms (a primed name)."""\n'
     '    keys = set()\n'
     '    for line in lines:\n'
     '        if line.startswith("ENDMDL"):\n'
     '            break\n'
     '        if line[:6] in ("ATOM  ", "HETATM") and ("\'" in line[12:16] or "*" in line[12:16]):\n'
     '            line = line.rstrip("\\n").ljust(54)  # MDBridge: prepare()\'s key\n'
     '            keys.add((line[21], line[22:27]))\n'
     '    return keys\n'
     '\n\ndef is_hydrogen(line):\n'),
    ("a", '    prev_key = None\n',
     '    lines = list(lines)\n'
     '    nucleotides = nucleotide_keys(lines)  # only these lose a 5\'-phosphate\n'
     '    prev_key = None\n'),
    ("a", 'if strip_5p and first_residue and name.upper() in PHOSPHATE:',
     'if strip_5p and first_residue and name.upper() in PHOSPHATE and key in nucleotides:'),
    # --- b (0.0.12)
    ("b", 'RESNAMES = {',
     '# Rosetta\'s virtual residues (VRT: the root of a density-scored fold tree, atoms ORIG / X / Y; XXX): tleap has\n'
     '# no unit for them, cannot type their atoms and fails to save the topology\n'
     'VIRTUAL = {"VRT", "XXX"}\n'
     'RESNAMES = {'),
    ("b", 'strip_water=True, rename=True):\n    out = []',
     'strip_water=True, rename=True,\n            drop_virtual=False):\n    out = []'),
    ("b", '    for raw in lines:\n',
     '    if drop_virtual:\n'
     '        stats["virtual"] = 0\n'
     '    for raw in lines:\n'),
    ("b", '            stats["waters"] += 1\n            continue\n',
     '            stats["waters"] += 1\n            continue\n'
     '        if drop_virtual and resname.upper() in VIRTUAL:  # dropped before the chain logic: no TER of its own\n'
     '            stats["virtual"] += 1\n'
     '            continue\n'),
    ("b", 'strip_water=True, rename=True):\n    if len(argv)',
     'strip_water=True, rename=True, drop_virtual=False):\n    if len(argv)'),
    ("b", 'gap_ter, strip_water, rename)\n', 'gap_ter, strip_water, rename, drop_virtual)\n'),
    ("b", 'water atoms", file=sys.stderr)',
     'water atoms"\n'
     '          + (f", {stats[\'virtual\']} atoms of Rosetta virtual residues" if stats.get("virtual") else ""),\n'
     '          file=sys.stderr)'),
    # --- c (0.0.12)
    ("c", '            lines, stats = prepare(fh, ', '            raw = fh.readlines()\n            lines, stats = prepare(raw, '),
    ("c", '        print(f"ERROR: no atoms found in {argv[0]}", file=sys.stderr)\n',
     '        # a model check that passes on up to N models writes the slots it cannot fill without atoms\n'
     '        slot = next((ln[11:].strip() for ln in raw if ln.startswith("REMARK 951") and "empty slot" in ln), "")\n'
     '        what = (f"{argv[0]} is an empty slot of a model check ({slot}): no model to build" if slot\n'
     '                else f"no atoms found in {argv[0]}")\n'
     '        print(f"ERROR: {what}", file=sys.stderr)\n'),
    # --- d (MDBridge)
    ("d", 'WATERS = {"HOH", "WAT", "H2O", "TIP", "TIP3", "SOL", "DOD"}\n',
     'WATERS = {"HOH", "WAT", "H2O", "TIP", "TIP3", "SOL", "DOD"} | MDBRIDGE_WATERS\n'),
    # --- e (MDBridge)
    ("e", 'def is_hydrogen(line):\n', 'def is_hydrogen(line, resname=""):\n'),
    ("e", '    name = line[12:16].strip().lstrip("0123456789")\n',
     '    element = MDBRIDGE_RESIDUE_ELEMENTS.get((resname.upper(), line[12:16].strip().upper()))\n'
     '    if element is not None:  # the residue decides (an HG mercury ion)\n'
     '        return element.upper() in ("H", "D")\n'
     '    name = line[12:16].strip().lstrip("0123456789")\n'),
    ("e", 'if strip_h and is_hydrogen(line):', 'if strip_h and is_hydrogen(line, resname):'),
    # --- f (MDBridge)
    ("f", '"chains": 0}', '"chains": 0, "altlocs": 0}'),
    ("f", '        chain = line[21]\n',
     '        if line[16:17].strip() not in ("", "A", "1"):  # the first alternate location stays\n'
     '            stats["altlocs"] += 1\n'
     '            continue\n'
     '        chain = line[21]\n'),
    ("f", '        out.append(line.rstrip())\n',
     '        if line[16:17].strip():\n'
     '            line = line[:16] + " " + line[17:]\n'
     '        out.append(line.rstrip())\n'),
    ("f", ',\n          file=sys.stderr)\n    return 0\n',
     '\n          + (f", {stats[\'altlocs\']} alternate-location atoms" if stats["altlocs"] else ""),\n'
     '          file=sys.stderr)\n    return 0\n'),
    # --- g (MDBridge)
    ("g", '{"atoms": 0, ', '{"records": 0, "atoms": 0, '),
    ("g", '        line = line.ljust(54)\n', '        line = line.ljust(54)\n        stats["records"] += 1\n'),
    ("g", '                else f"no atoms found in {argv[0]}")\n',
     '                else f"no atoms found in {argv[0]}" if not stats["records"]\n'
     '                else f"no atoms left in {argv[0]}: all {stats[\'records\']} atom records were removed ("\n'
     '                     f"{stats[\'hydrogens\']} hydrogens, {stats[\'phosphates\']} 5\'-phosphate atoms, "\n'
     '                     f"{stats[\'waters\']} water atoms"\n'
     '                     + (f", {stats[\'virtual\']} atoms of Rosetta virtual residues" if stats.get("virtual") else "")\n'
     '                     + (f", {stats[\'altlocs\']} alternate-location atoms" if stats["altlocs"] else "") + ")")\n'),
    # --- h (MDBridge)
    ("h", '    with open(argv[1], "w") as fh:\n        fh.write("\\n".join(lines) + "\\n")\n',
     '    try:\n'
     '        with open(argv[1], "w") as fh:\n'
     '            fh.write("\\n".join(lines) + "\\n")\n'
     '    except OSError as exc:\n'
     '        print(f"ERROR: {exc}", file=sys.stderr)\n'
     '        return 1\n'),
]


def patched_source(source: str) -> str:
    for item, old, new in PATCHES:
        if source.count(old) != 1:
            raise SystemExit(f"improvements_prep: patch {item}: MDATK's text {old!r} is not found exactly once")
        source = source.replace(old, new)
    return source


def original(checkout: str) -> types.ModuleType:
    """MDATK 0.0.4.1's prep_pdb, loaded from its file (standard library only)."""
    return _module(open(os.path.join(checkout, MODULE), encoding="utf-8").read(), "prep_pdb_0041", {})


def load(checkout: str, waters, residue_elements) -> types.ModuleType:
    """prep_pdb with PATCHES; waters: the extra names of d, residue_elements: {(RES, ATOM): element} of e."""
    source = open(os.path.join(checkout, MODULE), encoding="utf-8").read()
    return _module(patched_source(source), "prep_pdb_mdbridge",
                   {"MDBRIDGE_WATERS": frozenset(waters), "MDBRIDGE_RESIDUE_ELEMENTS": dict(residue_elements)})


def _module(source: str, name: str, extra: dict) -> types.ModuleType:
    module = types.ModuleType(name)
    module.__dict__.update(extra)
    exec(compile(source, f"<{name}>", "exec"), module.__dict__)
    return module
