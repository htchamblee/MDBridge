"""What MDATK's PDB preparation of the Amber build (mdatk/workflows/scripts/prep_pdb.py: prepare()
and main(), the prep.py of amber-build scripts) makes of PDB files, for MDBridge's chem::prepareForTleap
and `mdbridge pdb prep` (tests/chem/test_prep.cpp, tests/cli/test_pdb_prep.cpp; docs/specs/m8-plan.md
W0-C, DIFFERENCES WG-25).

    python3 -I -B make_prep_cases.py MDATK_CHECKOUT FIXTURES OUT_DIR

FIXTURES is tests/data/workflow/fixtures (make_workflow_cases.py: the inputs of MDATK's amber-build
cases). The expected data is MDATK v0.0.4.1's prep_pdb with WG-25's patches (improvements_prep.py:
0.0.12, 0.0.13 and MDBridge's own points a ... h), run on the files as main() reads them (UTF-8 with
errors="replace", universal newlines). Inputs:

  * MDATK's own cases (items []): the amber-build fixtures, MDATK's builder helices with hydrogens
    and 5'-phosphates (D and L, kernels pinned, MDBridge's chem improvements applied as
    make_workflow_cases.py does), and the PDB of MDATK's tests/test_workflows.py::test_prep_pdb_script.
    Their outputs and summaries must be 0.0.4.1's: the generator stops if a patch changes them;
  * a fixture per WG-25 point (items name it), and edge cases of the line-based reading (line ends,
    undecodable bytes, Unicode in the columns, models, short lines, numbering) with fixed-seed random
    PDB texts (items []: 0.0.4.1's results, unless a WG-25 point applies, which is then recorded).

Writes OUT_DIR/prep_cases.json:

  inputs    [{"name", "items", "text"} or {..., "hex"} for bytes that are not UTF-8]
  outputs   every distinct output text once (prepare()'s lines joined as main() writes them)
  prepare   [{"input", "options" (the six options), "output" (index), "stats", "mdatk"?}]: "mdatk"
            holds 0.0.4.1's {"output", "stats"} where they differ (stats of its five keys)
  main      [{"name", "input" (index or null), "args", "options", "flags", "exit", "stderr", "output"
            (index of the text written, or null), "mdatk"?}]: main(args, **options) run in an empty directory
            holding the input as in.pdb (layouts: a missing input, a directory as input or output, an
            output in a missing directory); "flags" are `mdbridge pdb prep`'s for the options; "mdatk"
            is 0.0.4.1's {"exit", "stderr", "output"} or {"crash": "Type: message"} where it differs
"""

from __future__ import annotations

import contextlib
import io
import json
import locale
import os
import random
import sys
import tempfile
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
sys.dont_write_bytecode = True

import chem_common  # noqa: E402

chem_common.pin_kernels()

import improvements_prep  # noqa: E402
import independent_tables  # noqa: E402

OPTION_NAMES = ("strip_h", "strip_5p", "gap_ter", "strip_water", "rename", "drop_virtual")
DEFAULTS = dict(strip_h=True, strip_5p=True, gap_ter=True, strip_water=True, rename=True, drop_virtual=True)
FLAGS = {"strip_h": "--keep-h", "strip_5p": "--keep-5p", "gap_ter": "--no-gap-ter", "strip_water": "--keep-water",
         "rename": "--no-rename", "drop_virtual": "--keep-virtual"}


# --- PDB lines --------------------------------------------------------------------------------------

def atom(serial, name, resname, chain, resseq, x=0.0, element=None, record="ATOM", alt=" ", icode=" ",
         occupancy=1.0):
    """A PDB ATOM / HETATM line (MDATK's test layout); element None: from the name, "": blank columns."""
    if element is None:
        element = name.lstrip("0123456789")[:1]
    field = f" {name:<3s}" if len(name) < 4 else f"{name:<4s}"
    return (f"{record:<6s}{serial:5d} {field}{alt}{resname:>3s} {chain}{resseq:4d}{icode}   "
            f"{x:8.3f}{0.0:8.3f}{0.0:8.3f}{occupancy:6.2f}{0.0:6.2f}          {element:>2s}")


def nucleotide(serial, resname, chain, resseq, phosphate=True, hydrogens=False, **kw):
    names = (["P", "OP1", "OP2"] if phosphate else []) + ["O5'", "C5'", "C4'", "O4'", "C3'", "O3'", "C2'", "O2'",
                                                         "C1'", "N1"]
    if hydrogens:
        names += ["H5'", "H1'", "HO2'"]
    return [atom(serial + k, n, resname, chain, resseq, float(k), **kw) for k, n in enumerate(names)]


def numbered(residues):
    """A P and a C1' line per (resseq, icode, chain)."""
    out = []
    for resseq, icode, chain in residues:
        out += [atom(len(out) + 1, n, "G", chain, resseq, icode=icode) for n in ("P", "C1'")]
    return out


def text(lines):
    return "\n".join(lines) + "\n"


# MDATK v0.0.4.1 tests/test_workflows.py::test_prep_pdb_script
MDATK_TEST_PDB = """\
ATOM      1  P     G A   1       0.000   0.000   0.000  1.00  0.00           P
ATOM      2  OP1   G A   1       1.000   0.000   0.000  1.00  0.00           O
ATOM      3  O5'   G A   1       2.000   0.000   0.000  1.00  0.00           O
ATOM      4  H5'   G A   1       3.000   0.000   0.000  1.00  0.00           H
ATOM      5  P     C A   2       4.000   0.000   0.000  1.00  0.00           P
ATOM      6  O5'   C A   2       5.000   0.000   0.000  1.00  0.00           O
ATOM      7  P    rG B   3       6.000   0.000   0.000  1.00  0.00           P
ATOM      8  C1'  rG B   3       7.000   0.000   0.000  1.00  0.00           C
HETATM    9  O   HOH B   4       8.000   0.000   0.000  1.00  0.00           O
ATOM     10  C1'   U B   9       9.000   0.000   0.000  1.00  0.00           C
END
"""

# MDATK 0.1.2 tests/test_modelcheck.py::test_prep_pdb_drops_virtual_residues (0.0.12's VRT)
VRT_TEST_PDB = text([
    "ATOM      1  P     G A   1       0.000   0.000   0.000  1.00  0.00           P",
    "ATOM      2  C1'   G A   1       1.000   0.000   0.000  1.00  0.00           C",
    "ATOM      3  C1'   C A   2       2.000   0.000   0.000  1.00  0.00           C",
    "HETATM    4 ORIG VRT A   3       0.000   0.000   0.000  1.00  0.00           X",
    "HETATM    5  X   VRT A   3       1.000   0.000   0.000  1.00  0.00           X", "END"])


def wg25_inputs():
    """(name, items, text or bytes): a fixture per WG-25 point."""
    out = []
    # a (0.0.13): a PO2 bridge as the first residue of its TER segment, between two strands
    strand1 = nucleotide(1, "G", "A", 1) + nucleotide(14, "C", "A", 2, phosphate=False)
    po2 = [atom(27 + k, n, "PO2", "A", 3, float(k), record="HETATM") for k, n in enumerate(("P", "OP1", "OP2"))]
    strand2 = nucleotide(30, "LG", "A", 4, phosphate=False) + nucleotide(40, "LC", "A", 5)
    out.append(("phosphate_bridge", ["a"], text(strand1 + ["TER"] + po2 + ["TER"] + strand2 + ["END"])))
    # a: a phosphate ion at a chain start (its own chain), then a strand whose first nucleotide has P
    po4 = [atom(1 + k, n, "PO4", "P", 1, float(k), record="HETATM") for k, n in enumerate(("P", "O1P", "O2P", "O3P"))]
    out.append(("phosphate_ion", ["a"], text(po4 + nucleotide(5, "G", "A", 1) + nucleotide(18, "U", "A", 2) + ["END"])))
    # a: a lone 5'-phosphate residue numbered before its strand, in the same chain (no TER)
    lone = [atom(1 + k, n, "PO3", "A", 0, float(k), record="HETATM") for k, n in enumerate(("P", "OP1", "OP2", "OP3"))]
    out.append(("phosphate_residue_first", ["a"], text(lone + nucleotide(5, "A", "A", 1) + ["END"])))
    # a: an old-style '*' sugar keeps the rule: a nucleotide
    star = [ln.replace("'", "*") for ln in nucleotide(1, "A", "A", 1)]
    out.append(("star_sugar", [], text(star + ["END"])))
    # b (0.0.12): Rosetta's VRT (0.1.2's test), a VRT at a chain start, an XXX in the middle, lower case
    out.append(("vrt_mdatk_test", ["b"], VRT_TEST_PDB))
    vrt = [atom(1 + k, n, "VRT", "A", 1, float(k), element="X", record="HETATM") for k, n in enumerate(("ORIG", "X", "Y"))]
    xxx = [atom(40, "X", "XXX", "B", 1, element="X", record="HETATM"), atom(41, "Y", "xxx", "B", 2, element="X")]
    out.append(("vrt_chain_start", ["b"], text(vrt + nucleotide(4, "G", "A", 2) + ["TER"] + xxx
                                                 + nucleotide(42, "C", "B", 3) + ["END"])))
    # c (0.0.12): an empty slot of a model check, and an empty file
    out.append(("empty_slot", ["c"], "REMARK 951 empty slot 2 of 3: only 1 models passed\nEND\n"))
    out.append(("empty_slot_other_remark", ["c"], "REMARK 951 MODEL CHECK\nREMARK 951  empty slot 4 of 5: only 3 "
                                                   "models were given  \nEND\n"))
    out.append(("empty_file", [], ""))
    out.append(("no_atoms", [], "HEADER    RNA\nREMARK   1 nothing\nEND\n"))
    # d (MDBridge): waters by other names (columns 18-20)
    waters = []
    for k, name in enumerate(("HOH", "WAT", "SPC", "OPC", "T3P", "T4P", "TP3", "OP3", "FB3", "spc", "SOL")):
        waters.append(atom(30 + k, "O", name, "W", 10 + k, element="O", record="HETATM"))
        waters.append(atom(60 + k, "H1", name, "W", 10 + k, element="H", record="HETATM"))
    out.append(("waters", ["d"], text(nucleotide(1, "G", "A", 1) + ["TER"] + waters + ["END"])))
    # e (MDBridge): ions and other atoms without an element column
    ions = [atom(20, "HG", "HG", "C", 1, element="", record="HETATM"),
            atom(21, "HF", "HF", "C", 2, element="", record="HETATM"),
            atom(22, "HG", "HG", "C", 3, element="HG", record="HETATM"),
            atom(23, "MG", "MG", "C", 4, element="", record="HETATM"),
            atom(24, "HO", "HO", "C", 5, element="", record="HETATM"),
            atom(25, "H5'", "G", "C", 6, element=""), atom(26, "1H5'", "G", "C", 6, element=""),
            atom(27, "HG", "CYS", "C", 7, element=""), atom(28, "D1", "U", "C", 8, element="")]
    out.append(("ions_without_element", ["e"], text(nucleotide(1, "G", "A", 1) + ["TER"] + ions + ["END"])))
    # f (MDBridge): alternate locations
    alt = (nucleotide(1, "G", "A", 1)[:4]
           + [atom(5, "C5'", "G", "A", 1, 4.0, alt="A", occupancy=0.6),
              atom(6, "C5'", "G", "A", 1, 4.5, alt="B", occupancy=0.4),
              atom(7, "C4'", "G", "A", 1, 5.0, alt="A", occupancy=0.6),
              atom(8, "C4'", "G", "A", 1, 5.5, alt="B", occupancy=0.4)]
           + nucleotide(9, "C", "A", 2)[:3]
           + [atom(12, "O5'", "C", "A", 2, 3.0, alt="1"), atom(13, "O5'", "C", "A", 2, 3.5, alt="2"),
              atom(14, "C5'", "C", "A", 2, 4.0, alt="B")])
    out.append(("alternate_locations", ["f"], text(alt + ["END"])))
    # f: a whole residue in a second location only (removed, so no chain of its own)
    out.append(("alternate_residue", ["f"], text(nucleotide(1, "G", "A", 1) + ["TER"]
                                                   + nucleotide(20, "U", "B", 1, alt="B") + ["END"])))
    # g (MDBridge): atoms read, all removed
    out.append(("all_hydrogens", ["g"], text([atom(1, "H1", "G", "A", 1), atom(2, "H2", "G", "A", 1), "END"])))
    out.append(("all_waters", ["g"], text([atom(1, "O", "HOH", "A", 1, record="HETATM"),
                                           atom(2, "O", "HOH", "A", 2, record="HETATM"), "END"])))
    out.append(("all_removed_mixed", ["b", "f", "g"], text([atom(1, "ORIG", "VRT", "A", 1), atom(2, "H1", "G", "A", 2),
                                                           atom(3, "P", "G", "A", 3, alt="B"), "END"])))
    return out


def edge_inputs():
    """(name, items, text or bytes): the reading and the columns."""
    base = nucleotide(1, "RG", "A", 1) + nucleotide(14, "ADE", "A", 2, hydrogens=True) + nucleotide(30, "U3", "A", 3)
    out = [
        ("crlf", [], ("\r\n".join(base) + "\r\nEND\r\n").encode()),
        ("cr_only", [], ("\r".join(base) + "\rEND\r").encode()),
        ("no_final_newline", [], ("\n".join(base) + "\nEND").encode()),
        ("trailing_spaces", [], text([ln + "   " for ln in base] + ["END"])),
        ("bom", [], ("﻿" + text(base + ["END"])).encode()),
        ("undecodable", [], text(base[:5]).encode() + b"ATOM     99  C1' \xe2\x82G A   9   \xff\xfe  0.000\n"
                                                      + b"ATOM    100  C2' \xed\xa0\x80 A   9       0.000\n"
                                                      + b"ATOM    101  C3' \xf0\x9f\x98 G A   9       0.000\n"
                                                      + b"ATOM    102  C4' \xc3\xa4G A   9   \xc0\xaf\x80\nEND\n"),
        ("unicode_columns", [], text([atom(1, "C1'", "ſOL", "A", 1), atom(2, "C1'", "äG", "A", 2),
                                      atom(3, "Hß", "G", "A", 3, element=""), atom(4, "C1'", "G", "é", 4),
                                      atom(5, "ıH", "G", "A", 5, element="")]
                                     + ["ATOM      6  C1'   G A ١٢٣       0.000   0.000   0.000",
                                        "ATOM      7  C1'   G A   7       0.000", "END"])),
        ("models", [], text(["MODEL        1"] + nucleotide(1, "G", "A", 1) + ["ENDMDL", "MODEL        2"]
                            + nucleotide(1, "C", "A", 1) + ["ENDMDL", "END"])),
        ("short_lines", [], text(["ATOM", "ATOM  ", "ATOM      1  P", "HETATM    2  C1'  G A  1",
                                  "ATOM      3  O5'   G A   2", "TER", "HETATM    4  P     C B   3",
                                  "ATOM      5  C1'  C B   3 ", "TER   ", "ATOM", "END"])),
        ("numbering", [], text(numbered([(1, " ", "A"), (2, "A", "A"), (2, " ", "A"), (5, " ", "A"), (4, " ", "A"),
                                          (-3, " ", "A"), (-2, " ", "A"), (-2, " ", " "), (-1, " ", " ")])
                               + [f"ATOM     {k}  {n}   G A{num}        0.000   0.000   0.000"  # columns 23-26
                                  for num in (" 1_0", "abcd", "abcd", "  12", " +13", "1 3 ", "1__0", "-0  ")
                                  for k, n in ((12, "P  "), (13, "C1'"))]
                               + ["ATOM     17  C1'   G A    ", "END"])),
        ("ter_records", [], text(["TER"] + nucleotide(1, "G", "A", 1)[:4] + ["TER", "TER", "TERMINAL"]
                                 + nucleotide(5, "C", "A", 2)[:4] + ["TER   ", "END"])),
        ("records", [], text(["HEADER    RNA", "REMARK 951 empty slot 1 of 2: only 1 models passed",
                              "ANISOU    1  P     G A   1", "atom      1  P     G A   1", " ATOM     1  P     G A   1",
                              "HETATM    1  P     G A   1       0.000   0.000   0.000  1.00  0.00           P",
                              "ATOM      2  C1'   G A   1       0.000   0.000   0.000  1.00  0.00           c",
                              "ATOM      3  D1    G A   1       0.000   0.000   0.000  1.00  0.00           d",
                              "ATOM      4  HN1   G A   1       0.000   0.000   0.000  1.00  0.00         H  ",
                              "CONECT    1    2", "MASTER", "END"])),
    ]
    return out


def random_inputs(count=40, seed=20261130):
    """Fixed-seed random PDB texts over the columns prep_pdb reads: residues of 1-5 atoms with the
    record, name, element, alternate location, chain and numbering drawn at random, among TER / ENDMDL /
    other records. The "plain" half draws nothing a WG-25 point changes (every residue has a sugar atom,
    blank alternate locations, element columns, waters of prep's own names, no virtual residue), so that
    its results are 0.0.4.1's."""
    rng = random.Random(seed)
    out = []
    for k in range(count):
        plain = k % 2 == 0
        resnames = ["G", "C", "A", "U", "RA", "rG", "ADE", "URI", "G5", "C3", "HOH", "TIP", "wat", "MG", "LG", "C5"]
        if not plain:
            resnames += ["SPC", "OPC", "VRT", "XXX", "PO2", "HG", "T3P"]
        names = ["P", "OP1", "OP2", "O1P", "OP3", "O5'", "C1'", "C2*", "H5'", "1H5'", "HO2'", "D2", "O", "N1", "MG"]
        if not plain:
            names += ["HG", "ORIG", "X"]
        lines = []
        resseq = rng.randint(-5, 30)
        chain = rng.choice("AB ")
        serial = 1
        for _residue in range(rng.randint(1, 9)):
            if rng.random() < 0.15:
                lines.append(rng.choice(["TER", "TER   ", "END", "REMARK 951 empty slot 1 of 2: only 1 models passed",
                                         "ENDMDL", "MODEL        2", "", "REMARK"]))
            resseq += rng.choice([1, 1, 1, 1, 2, 5, -1, 0])
            if rng.random() < 0.2:
                chain = rng.choice("ABC ")
            resname = rng.choice(resnames)
            icode = rng.choice("      A")
            record = rng.choice(["ATOM", "ATOM", "HETATM"])
            atoms = [rng.choice(names) for _ in range(rng.randint(1, 5))]
            if plain:
                atoms.insert(rng.randint(0, len(atoms)), rng.choice(["C1'", "O5'", "C4*"]))
            for name in atoms:
                element = rng.choice([None, None, "H", "C", "D"] if plain else [None, None, "", "H", "HG", "D", "C"])
                alt = " " if plain else rng.choice("    AB1")
                lines.append(atom(serial, name, resname, chain, resseq, float(serial), element=element, record=record,
                                  alt=alt, icode=icode))
                serial += 1
        out.append((f"random_{'plain' if plain else 'any'}_{k:02d}", [], text(lines)))
    return out


# --- running MDATK's functions ------------------------------------------------------------------------

def encoded(data):
    return data if isinstance(data, bytes) else data.encode("utf-8")


def run_prepare(module, data, options, old):
    kwargs = {k: v for k, v in options.items() if not (old and k == "drop_virtual")}
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "in.pdb")
        with open(path, "wb") as fh:
            fh.write(encoded(data))
        with open(path, "r", encoding="utf-8", errors="replace") as fh:
            lines, stats = module.prepare(fh, **kwargs)
    return "\n".join(lines) + "\n", stats


def run_main(module, data, layout, options, old):
    kwargs = {k: v for k, v in options.items() if not (old and k == "drop_virtual")}
    args = {"normal": ["in.pdb", "out.pdb"], "missing_input": ["missing.pdb", "out.pdb"],
            "input_directory": ["dir.pdb", "out.pdb"], "output_missing_directory": ["in.pdb", "nodir/out.pdb"],
            "output_directory": ["in.pdb", "outdir"]}[layout]
    previous = os.getcwd()
    with tempfile.TemporaryDirectory() as tmp:
        os.chdir(tmp)
        try:
            if data is not None:
                with open("in.pdb", "wb") as fh:
                    fh.write(encoded(data))
            os.mkdir("dir.pdb")
            os.mkdir("outdir")
            err = io.StringIO()
            try:
                with contextlib.redirect_stderr(err):
                    code = module.main(list(args), **kwargs)
            except Exception as exc:  # 0.0.4.1: an output that cannot be written (h)
                return args, {"crash": f"{type(exc).__name__}: {exc}"}
            output = None
            if os.path.isfile(args[1]):
                with open(args[1], "rb") as fh:
                    output = fh.read().decode("utf-8")
            return args, {"exit": code, "stderr": err.getvalue(), "output": output}
        finally:
            os.chdir(previous)


def main():
    if len(sys.argv) != 4:
        sys.exit("usage: make_prep_cases.py MDATK_CHECKOUT FIXTURES OUT_DIR")
    checkout, fixtures, out_dir = (os.path.abspath(a) for a in sys.argv[1:])
    if locale.getpreferredencoding(False).lower().replace("-", "") != "utf8":
        sys.exit("make_prep_cases.py: needs a UTF-8 locale (main() writes with the default encoding)")
    sys.path.insert(0, checkout)
    import improvements_chem

    improvements_chem.apply_mdatk()
    from mdatk import builder, pdbtools

    gen = independent_tables.load_generator()
    waters = set(pdbtools._WATER) | set(gen.water_residues())
    elements = {(res, name): el for res, name, el, _origins in gen.residue_atom_elements()}
    old = improvements_prep.original(checkout)
    new = improvements_prep.load(checkout, waters, elements)

    inputs = []  # (name, items, data)
    for name in ("d_duplex", "l_duplex", "dl_duplex", "blank_chains"):
        with open(os.path.join(fixtures, name + ".pdb"), "rb") as fh:
            inputs.append((f"amber_build_{name}", [], fh.read()))
    inputs.append(("builder_d_h_5p", [], builder.build_helix("GGCAUC", chirality="D", scheme="amber",
                                                             hydrogens=True, phosphate5=True)))
    inputs.append(("builder_l_h_5p", [], builder.build_helix("GGCAUC", chirality="L", scheme="amber", chains=("C", "D"),
                                                             start=(7, 7), hydrogens=True, phosphate5=True)))
    inputs.append(("builder_single_pdb", [], builder.build_helix("GAUC", partner="none", hydrogens=True,
                                                                 phosphate5=True)))
    inputs.append(("mdatk_test_prep_pdb_script", [], MDATK_TEST_PDB))
    mdatk_cases = len(inputs)
    inputs += wg25_inputs() + edge_inputs() + random_inputs()

    grid = [dict(DEFAULTS)]
    for strip_5p in (True, False):
        for gap_ter in (True, False):
            for strip_water in (True, False):
                o = dict(DEFAULTS, strip_5p=strip_5p, gap_ter=gap_ter, strip_water=strip_water)
                if o not in grid:
                    grid.append(o)
    grid += [dict(DEFAULTS, drop_virtual=False), dict(DEFAULTS, strip_h=False), dict(DEFAULTS, rename=False),
             {k: False for k in OPTION_NAMES}]

    outputs, index = [], {}

    def output_id(t):
        if t not in index:
            index[t] = len(outputs)
            outputs.append(t)
        return index[t]

    base_keys = ("atoms", "hydrogens", "phosphates", "waters", "chains")
    prepare_cases = []
    for i, (name, items, data) in enumerate(inputs):
        changed = False
        for options in grid:
            t_new, s_new = run_prepare(new, data, options, False)
            t_old, s_old = run_prepare(old, data, options, True)
            case = {"input": i, "options": options, "output": output_id(t_new), "stats": dict(sorted(s_new.items()))}
            if t_old != t_new or any(s_old[k] != s_new[k] for k in base_keys):
                if i < mdatk_cases:
                    sys.exit(f"make_prep_cases.py: a WG-25 patch changes MDATK's own case {name} ({options})")
                case["mdatk"] = {"output": output_id(t_old), "stats": s_old}
                changed = True
            prepare_cases.append(case)
        if name.startswith("random_plain") and changed:
            sys.exit(f"make_prep_cases.py: the plain random input {name} changes with a WG-25 patch")
        if items and set(items) & set("abdef") and not changed:
            sys.exit(f"make_prep_cases.py: fixture {name} ({items}) does not change MDATK's result")

    main_cases = []

    def main_case(name, i, layout, options):
        data = inputs[i][2] if i is not None else None
        args, res_new = run_main(new, data, layout, options, False)
        _, res_old = run_main(old, data, layout, options, True)
        for res in (res_new, res_old):
            if res.get("output") is not None:
                res["output"] = output_id(res["output"])
        case = {"name": name, "input": i, "args": args, "options": options,
                "flags": [FLAGS[k] for k in OPTION_NAMES if not options[k]], **res_new}
        if res_old != res_new:
            case["mdatk"] = res_old
        main_cases.append(case)

    for i, (name, _items, _data) in enumerate(inputs):
        main_case(name, i, "normal", dict(DEFAULTS))
    by_name = {name: i for i, (name, _items, _data) in enumerate(inputs)}
    main_case("keep_all", by_name["waters"], "normal", {k: False for k in OPTION_NAMES})
    main_case("keep_virtual", by_name["vrt_chain_start"], "normal", dict(DEFAULTS, drop_virtual=False))
    main_case("mdatk_test_keep_5p", by_name["mdatk_test_prep_pdb_script"], "normal",
              dict(DEFAULTS, strip_5p=False, gap_ter=False))
    main_case("missing_input", None, "missing_input", dict(DEFAULTS))
    main_case("input_directory", None, "input_directory", dict(DEFAULTS))
    main_case("output_missing_directory", by_name["mdatk_test_prep_pdb_script"], "output_missing_directory",
              dict(DEFAULTS))
    main_case("output_directory", by_name["mdatk_test_prep_pdb_script"], "output_directory", dict(DEFAULTS))

    def input_record(name, items, data):
        rec = {"name": name, "items": items}
        raw = encoded(data)
        try:
            rec["text"] = raw.decode("utf-8")
        except UnicodeDecodeError:
            rec["hex"] = raw.hex()
        return rec

    doc = {"inputs": [input_record(*x) for x in inputs], "mdatk_cases": mdatk_cases, "outputs": outputs,
           "prepare": prepare_cases, "main": main_cases}
    os.makedirs(out_dir, exist_ok=True)
    with open(os.path.join(out_dir, "prep_cases.json"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write("{\n")
        keys = list(doc)
        for n, key in enumerate(keys):
            value = doc[key]
            if isinstance(value, list):
                fh.write(f'"{key}": [\n')
                fh.write(",\n".join(json.dumps(v, ensure_ascii=True) for v in value))
                fh.write("\n]")
            else:
                fh.write(f'"{key}": {json.dumps(value)}')
            fh.write(",\n" if n + 1 < len(keys) else "\n")
        fh.write("}\n")


if __name__ == "__main__":
    try:
        main()
    except SystemExit:
        raise
    except Exception:
        traceback.print_exc()
        sys.exit(1)
