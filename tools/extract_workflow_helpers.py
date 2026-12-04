"""Extract the texts of MDATK 0.0.4.1's six small embedded helper scripts into src/workflow/helpers/.

    python3 -I -B tools/extract_workflow_helpers.py MDATK_CHECKOUT

MDATK writes a helper script into a generated workflow with `embed` (mdatk/workflows/scripts/
__init__.py): the module's source (`inspect.getsource`) without its docstring, its `from __future__`
line and the blank lines before the code, between a header (shebang, a new docstring, extra import
lines) and a tail (the settings as Python constants and the `sys.exit(<call>)` line). MDBridge
writes the same helpers byte for byte (owner decision D4 of docs/specs/m7-plan.md, section 4.6), so
this tool stores that middle part, the body, once per helper:

    src/workflow/helpers/<name>.py    the body: the module's lines as embed keeps them, joined with
                                      "\\n", and one final "\\n"
    src/workflow/helpers/helpers.sha256   SHA-256 of each body (sha256sum format)

<name> is the tag of the file the step writes (`<project>_<step>_<name>_<stamp>.py`): helix
(helix_dist.py, amber-restraints), prep (prep_pdb.py), cp-lib (cp_retype.py), tip4p2005
(tip4p2005.py; amber-build), convert (amber2gmx.py), posre (gmx_posre.py; gromacs).

Checks (a failure writes nothing):

* for each helper and several settings, calls, docstrings and import lines, MDATK's own `embed`
  output equals the script rebuilt from the stored body with embed's layout (`assemble` below,
  the layout the C++ side reproduces);
* the published numbers in the helpers equal data/sources/nbfix: the CP Lennard-Jones values and
  masses (cp_types.tsv) in cp_retype.py, the TIP4P/2005 constants (tip4p2005.tsv) in tip4p2005.py.

Then the WG items of docs/specs/m7-plan.md section 5 that change a helper are applied to its body
(PATCHES below; D4: "each changed only by a WG item"), each naming the MDATK version whose text it
takes: WG-21, posre's `is_nucleic` takes the L-DNA names (MDATK 0.1.0's lines, unchanged in 0.1.2);
WG-23 (milestone 8), helix's `base_letter` reads DNA and L-DNA names and `same_base` matches T with U
(MDATK 0.0.16's lines, unchanged in 0.1.2); WG-26 (milestone 8, MDBridge's own), posre's .itp says
MDBridge and the nucleotides of data/sources/ccd beyond A C G U T are restrained; WG-27 (milestone 8,
MDBridge's own), convert says how to install ParmEd when it cannot import it.

Milestone 8 (W1-A): the built-in steps no longer write helix, prep, cp-lib and tip4p2005 (their scripts
run `mdbridge workflow restraints`, `pdb prep`, `amber cp-lib`, `amber tip4p2005`); their texts stay
extracted and compiled in for `mdb.helper` of the Lua API v1 (owner decision D6).
A patch whose MDATK text is not found exactly once stops the tool. helpers.sha256 holds the sums of
the bodies as written, patches applied.

The two large embedded copies (pdbtools.py, dictionaries.py) are not extracted: owner decision D3
replaces them with calls to `mdbridge pdb clean` / `dict finish`. Standard library only.
"""

from __future__ import annotations

import ast
import csv
import hashlib
import importlib.util
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "src", "workflow", "helpers")
SOURCES = os.path.join(ROOT, "data", "sources", "nbfix")

# written name -> MDATK module (mdatk/workflows/scripts/<module>.py), settings and call of a sample embed
HELPERS = {
    "helix": ("helix_dist", {"PAIRS": [(1, 12, "GC"), (2, 11, "AU")], "BONDS": [("O6", "N4"), ("N1", "N3")],
                             "WINDOW": (2.3, 2.6, 3.1, 3.6, 0.0, 32.0), "OFFSET": 0},
              "main(sys.argv[1:], PAIRS, BONDS, WINDOW, OFFSET)"),
    "prep": ("prep_pdb", {}, "main(sys.argv[1:], strip_h=True, strip_5p=True, gap_ter=True, strip_water=True)"),
    "cp-lib": ("cp_retype", {}, "main(sys.argv[1:])"),
    "tip4p2005": ("tip4p2005", {}, "main(sys.argv[1:])"),
    "convert": ("amber2gmx", {"ALLOW_NBFIX_LOSS": False}, "main(sys.argv[1:], ALLOW_NBFIX_LOSS)"),
    "posre": ("gmx_posre", {"ITP_PATTERN": "demo_04_posre-{mol}_20261127-1200.itp", "FORCE": 1000.0},
              "main(sys.argv[1:], ITP_PATTERN, FORCE)"),
}
CCD = os.path.join(ROOT, "data", "sources", "ccd")


def other_nucleotides() -> list[str]:
    """WG-26: the nucleotides of the CCD extracts in data/sources/ccd that MDBridge knows besides A C G U T: the
    modified ribonucleotides (protonated_cytidine_components.tsv: CH, released and RNA-linking), the
    L-ribonucleotides (ribonucleotide_components.tsv: 0A 0C 0G 0U) and the L-deoxyribonucleotides
    (l_deoxyribonucleotide_atoms.tsv: 0DA 0DC 0DG 0DT), sorted."""
    def rows(name):
        with open(os.path.join(CCD, name), encoding="utf-8", newline="") as fh:
            return list(csv.DictReader(fh, delimiter="\t"))

    names = {r["comp_id"] for r in rows("protonated_cytidine_components.tsv")
             if r["release_status"] == "REL" and r["type"] == "RNA LINKING"}
    names |= {r["comp_id"] for r in rows("ribonucleotide_components.tsv")} - {"A", "C", "G", "U"}
    names |= {r["comp_id"] for r in rows("l_deoxyribonucleotide_atoms.tsv")}
    return sorted(names)


# WG-26 (milestone 8; MDBridge's own, MDATK 0.1.2 unchanged): the .itp names MDBridge (owner decision D11 of
# milestone 8) and the nucleotides above are restrained as nucleic acid
POSRE_WG26 = [("WG-26 (MDBridge: the .itp's program)",
               "        body = [\"; position restraints on nucleic-acid heavy atoms (written by MDATK)\",\n",
               "        body = [\"; position restraints on nucleic-acid heavy atoms (written by MDBridge)\",\n"),
              ("WG-26 (MDBridge: the nucleotides of data/sources/ccd)",
               "\n\ndef is_nucleic(resname):\n",
               "\n\n# WG-26: nucleotides MDBridge knows besides A C G U T (data/sources/ccd: modified, L-RNA, L-DNA)\n"
               "OTHER_NUCLEOTIDES = (" + ", ".join(f'"{n}"' for n in other_nucleotides()) + ")\n"
               "\n\ndef is_nucleic(resname):\n"),
              ("WG-26 (MDBridge: is_nucleic)",
               '    return core in ("A", "C", "G", "U", "T")\n',
               '    return core in ("A", "C", "G", "U", "T") or core in OTHER_NUCLEOTIDES\n')]

# helper -> [(item, MDATK 0.0.4.1's lines, the lines MDBridge writes)]; improvements_workflow.py
# (POSRE_OLD / POSRE_NEW, POSRE_WG26, CONVERT_WG27) applies them to MDATK's output on the test side with the
# same texts
PATCHES = {
    "posre": [("WG-21 (MDATK 0.1.0 gmx_posre.is_nucleic)",
               """    if len(core) > 1 and core[0] in "RDL":
        core = core[1:]
""",
               """    if len(core) > 2 and core.startswith("LD"):  # L-DNA: LDA LDC LDG LDT (the units of MDATK's L-DNA library)
        core = core[2:]
    elif len(core) > 1 and core[0] in "RDL":
        core = core[1:]
""")] + POSRE_WG26,
    # WG-27 (milestone 8; MDBridge's own, MDATK 0.1.2 unchanged): ParmEd missing is the docstring's advice,
    # not a traceback
    "convert": [("WG-27 (MDBridge: ParmEd missing)",
                 "    import parmed as pmd\n",
                 "    try:\n"
                 "        import parmed as pmd\n"
                 "    except ImportError as exc:  # WG-27: the install advice instead of a traceback\n"
                 "        print(f\"ERROR: the conversion needs ParmEd, which {sys.executable or 'python3'} cannot \"\n"
                 "              f\"import ({exc}): install it (pip install parmed) or run this script in the \"\n"
                 "              \"AmberTools environment\", file=sys.stderr)\n"
                 "        return 1\n")],
    # the same texts as improvements_workflow.HELIX_PATCHES (the test side) and src/workflow/restraints.cpp
    "helix": [("WG-23 (MDATK 0.0.16 helix_dist.base_letter, same_base)",
               '''def base_letter(label):
    """Nucleotide letter of an Amber residue label (G, G5, G3, RG, LG, GN ... -> G)."""
    core = label.strip().upper().rstrip("0123456789")
    if core.endswith("N") and len(core) > 1:
        core = core[:-1]
    if len(core) > 1 and core[0] in "RLD":
        core = core[1:]
    return core
''',
               '''def base_letter(label):
    """Nucleotide letter of an Amber residue label: RNA G, G5, G3, RG, LG, GN ..., DNA DG, DG5, DGN and L-DNA
    LDG, LDG5, LDGN ... -> G (DNA T stays T: :func:`same_base` matches it with U)."""
    core = label.strip().upper().rstrip("0123456789")
    if core.endswith("N") and len(core) > 1:
        core = core[:-1]
    while len(core) > 1 and core[0] in "RLD":
        core = core[1:]
    return core


def same_base(a, b):
    """Whether two base letters name the same base, T and U alike (the secondary structure reads T as U)."""
    return a.replace("T", "U") == b.replace("T", "U")
'''),
              ("WG-23 (MDATK 0.0.16 helix_dist.restraint_text)",
               "            if 1 <= res <= len(labels) and base_letter(labels[res - 1]) != letter:\n",
               "            if 1 <= res <= len(labels) and not same_base(base_letter(labels[res - 1]), letter):\n")],
}
DOCS = ["Prepare an RNA PDB for tleap - written by MDATK 0.0.4.1.\n\nUsage: python3 THIS_SCRIPT IN OUT",
        "  one line with spaces around  \n", "Two\nlines"]
IMPORTS = [(), ("import os", "")]


def body_of(source: str) -> list[str]:
    """The lines embed keeps of a module's source (mdatk/workflows/scripts/__init__.py:15-29)."""
    lines = source.splitlines()
    k = 0
    if lines and lines[0].startswith('"""'):
        k = 1
        if not (lines[0].count('"""') >= 2 and len(lines[0]) > 3):
            while k < len(lines) and '"""' not in lines[k]:
                k += 1
            k += 1
    rest = [ln for ln in lines[k:] if not ln.startswith("from __future__")]
    while rest and not rest[0].strip():
        rest.pop(0)
    return rest


def assemble(body: str, constants: dict, call: str, doc: str, imports=()) -> str:
    """A helper script from a stored body, in embed's layout (constants as Python repr)."""
    out = ["#!/usr/bin/env python3", f'"""{doc.strip()}', '"""', ""]
    out += list(imports)
    out += body[:-1].split("\n")  # the stored text ends with one "\n"
    out += ["", "", "# --- settings written by MDATK ---"]
    out += [f"{key} = {value!r}" for key, value in constants.items()]
    out += ["", "", 'if __name__ == "__main__":', f"    sys.exit({call})", ""]
    return "\n".join(out)


def patched(name: str, body: str, problems: list) -> str:
    """The body with the WG patches of PATCHES[name] applied."""
    for item, old, new in PATCHES.get(name, ()):
        if body.count(old) != 1:
            problems.append(f"{name}: {item}: MDATK's text to replace is not found exactly once")
            continue
        body = body.replace(old, new)
    return body


def load(path: str, name: str):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


def constants_of(source: str, names) -> dict:
    tree = ast.parse(source)
    out = {}
    for node in tree.body:
        if isinstance(node, ast.Assign) and isinstance(node.targets[0], ast.Name) and node.targets[0].id in names:
            out[node.targets[0].id] = ast.literal_eval(node.value)
    return out


def tsv(name):
    with open(os.path.join(SOURCES, name), encoding="utf-8", newline="") as fh:
        return list(csv.DictReader(fh, delimiter="\t"))


def check_numbers(sources: dict) -> list[str]:
    """Differences between the helpers' published constants and data/sources/nbfix."""
    problems = []
    cp = constants_of(sources["cp-lib"], ("CP_NONBOND", "CP_MASS", "SUBST"))
    for row in tsv("cp_types.tsv"):
        t = row["type"]
        want = (float(row["rmin_half_angstrom"]), float(row["epsilon_kcal_per_mol"]))
        if cp["CP_NONBOND"].get(t) != want:
            problems.append(f"cp_retype.py CP_NONBOND[{t}] = {cp['CP_NONBOND'].get(t)}, source {want}")
        mass = cp["CP_MASS"].get(t, "").split()
        if mass != [row["mass"], row["polarizability"]]:
            problems.append(f"cp_retype.py CP_MASS[{t}] = {cp['CP_MASS'].get(t)!r}, source {row['mass']} "
                            f"{row['polarizability']}")
        if cp["SUBST"].get(row["replaces"]) != t:
            problems.append(f"cp_retype.py SUBST does not map {row['replaces']} to {t}")
    names = {"epsilon_over_k": "EPS_K", "sigma": "SIGMA", "q_h": "Q_H", "d_om": "D_OM", "r_oh": "R_OH",
             "hoh_angle": "HOH", "gas_constant": "R_KCAL"}
    w = constants_of(sources["tip4p2005"], tuple(names.values()))
    for row in tsv("tip4p2005.tsv"):
        ours = w.get(names[row["parameter"]])
        if ours != float(row["value"]):
            problems.append(f"tip4p2005.py {names[row['parameter']]} = {ours}, source {row['value']}")
    return problems


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 1:
        raise SystemExit(__doc__.split("\n\n")[1])
    scripts = os.path.join(os.path.abspath(argv[0]), "mdatk", "workflows", "scripts")
    embed = load(os.path.join(scripts, "__init__.py"), "_mdatk_scripts").embed
    bodies, sources, problems = {}, {}, []
    for name, (module_name, constants, call) in HELPERS.items():
        path = os.path.join(scripts, module_name + ".py")
        module = load(path, f"_mdatk_scripts_{module_name}")
        with open(path, encoding="utf-8") as fh:
            sources[name] = fh.read()
        body = "\n".join(body_of(sources[name])) + "\n"
        bodies[name] = body
        cases = 0
        for doc in DOCS:
            for imports in IMPORTS:
                for consts in (constants, {}):
                    theirs = embed(module, consts, call, doc, imports)
                    if assemble(body, consts, call, doc, imports) != theirs:
                        problems.append(f"{name}: the rebuilt script differs from MDATK's embed output")
                    cases += 1
        print(f"{name:<10} {module_name}.py: {body.count(chr(10))} lines, {cases} embed cases equal")
        bodies[name] = patched(name, body, problems)
        for item, _old, _new in PATCHES.get(name, ()):
            print(f"{'':<10} patched: {item}")
    problems += check_numbers(sources)
    for p in problems:
        print("DIFFERENCE: " + p)
    if problems:
        print("nothing written")
        return 1
    os.makedirs(OUT, exist_ok=True)
    sums = []
    for name, body in bodies.items():
        data = body.encode("utf-8")
        with open(os.path.join(OUT, name + ".py"), "wb") as fh:
            fh.write(data)
        sums.append(f"{hashlib.sha256(data).hexdigest()}  {name}.py\n")
    with open(os.path.join(OUT, "helpers.sha256"), "w", encoding="utf-8", newline="\n") as fh:
        fh.writelines(sums)
    print(f"wrote {len(bodies)} helper bodies and helpers.sha256 to {os.path.relpath(OUT, ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
