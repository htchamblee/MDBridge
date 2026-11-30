#!/usr/bin/env python3
"""What MDATK's helix restraints (scripts/helix_dist.py, amber.restraint_pairs / restraint_window and the
`workflow restraints` command) write for RNA, DNA and L-DNA topologies, with MDBridge's WG-23 and WG-24,
for `mdbridge workflow restraints` and its pairs file (milestone 8 W0-B; tests/cli/test_restraints_command.cpp,
tests/workflow/test_restraints.cpp).

    python3 -I -B tests/parity/make_restraints_cases.py MDATK_CHECKOUT OUT_DIR

OUT_DIR is tests/data/restraints of a tests/data tree; the recorded workflow cases are read from the
tree's workflow/ (make_workflow_cases.py writes them first). It writes:

  topologies/*.parm7   synthetic Amber topologies (ATOM_NAME, RESIDUE_LABEL, RESIDUE_POINTER and
                       POINTERS, written by MDATK's io.parm7.write_parm7; the atom names of
                       mdatk.demo.nucleotide, DNA without O2' and with T's methyl): RNA with Amber's
                       end names and with R names, L-RNA, DNA, L-DNA with MDATK 0.0.x's names (LDG5 ...
                       LDC3) and with 0.1.x's (LDG ... at every position), an RNA·DNA hybrid, and DNA
                       with a missing or a doubled atom
  recorded/*.parm7     one topology per helper text of the recorded amber-restraints steps, built from
                       its PAIRS and OFFSET (each paired residue with its base, every other one A)
  cases.json           "command": `workflow restraints --top top.parm7 --sequence S --dotbracket D
                       [options] -o out.dist` run by MDATK's cli.main in a fresh directory, as MDBridge
                       runs it (improvements_workflow.apply_cli: WG-23 in helix_dist's functions, WG-24's
                       exit status) with MDATK v0.0.4.1's own result under "mdatk" where it differs
                       (exit, stderr, the file or null, and the JSON's pairs / restraints);
                       "pairs": for every command case with pairs, the pairs file of those pairs and
                       settings (pairs_file_text below) and what the helper text amber-restraints
                       writes for them (amber.helix_script with WG-23) writes when run with this
                       interpreter on the topology: `workflow restraints --pairs` must write the same;
                       "recorded": every helper text of tests/data/workflow (its id, the cases that
                       write it, its constants as a pairs file) and what it writes when run on its
                       recorded/ topology, with what `--pairs` must give (WG-24 refuses the window of
                       the r-order case).

The pairs file is MDBridge's own format (src/workflow/include/mdbridge/workflow/restraints.hpp; milestone 8
D7); pairs_file_text is its writer on the test side. MDATK's code only otherwise; the output is
reproducible.
"""

from __future__ import annotations

import ast
import contextlib
import glob
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

if len(sys.argv) != 3:
    sys.exit("usage: python3 -I -B tests/parity/make_restraints_cases.py MDATK_CHECKOUT OUT_DIR")
MDATK, OUT = (os.path.abspath(a) for a in sys.argv[1:3])
HERE = os.path.dirname(os.path.abspath(__file__))
WORKFLOW = os.path.join(os.path.dirname(OUT), "workflow")
sys.dont_write_bytecode = True
sys.path.insert(0, MDATK)
sys.path.insert(0, HERE)

import improvements_workflow  # noqa: E402
from mdatk import cli, demo  # noqa: E402
from mdatk.io.parm7 import write_parm7  # noqa: E402
from mdatk.workflows import amber, rna  # noqa: E402

# ---- the pairs file (restraints.hpp; written as restraints::pairsFileText writes it) -------------------

PAIRS_HEADER = "# Helix restraint pairs: mdbridge workflow restraints --top TOPOLOGY --pairs THIS_FILE -o OUTPUT.dist"


def pairs_file_text(pairs, s, source=""):
    out = [PAIRS_HEADER]
    if source:
        out.append("# Pairs come from: " + source.replace("\n", " ").replace("\r", " "))
    r = [float(s[k]) for k in ("r1", "r2", "r3", "r4")]
    rk = [float(s[k]) for k in ("rk2", "rk3")]
    out += ["format 1", "r " + " ".join(repr(x) for x in r), "rk " + " ".join(repr(x) for x in rk),
            f"offset {int(s.get('res_offset', 0))}"]
    out += [f"pair {i} {j} {t}" for i, j, t in pairs]
    return "\n".join(out) + "\n"


# ---- topologies ---------------------------------------------------------------------------------------------

def atom_names(label, base, kind):
    """The atoms of one residue: mdatk.demo's nucleotide (T from U with C7 and its hydrogens, DNA without
    the 2'-OH), Amber's 5' / 3' terminal hydrogens for a label ending in 5 / 3."""
    names = [a["name"] for a in demo.nucleotide("U" if base == "T" else base)[0]]
    if kind == "dna":
        names = [n for n in names if n not in ("O2'", "HO2'")] + ["H2''"]
    if base == "T":
        names = [n for n in names if n != "H5"]
        k = names.index("C5") + 1
        names[k:k] = ["C7", "H71", "H72", "H73"]
    if label.endswith("5"):
        names = [n for n in names if n not in ("P", "OP1", "OP2")] + ["H5T"]
    if label.endswith("3"):
        names.append("H3T")
    return names


def write_topology(path, residues, title):
    """residues: [(label, atom names)]."""
    names, labels, pointers = [], [], []
    for label, atoms in residues:
        pointers.append(len(names) + 1)
        labels.append(label)
        names += atoms
    pointers_section = [len(names)] + [0] * 10 + [len(residues)] + [0] * 19
    os.makedirs(os.path.dirname(path), exist_ok=True)
    write_parm7(path, [("POINTERS", "i", pointers_section), ("ATOM_NAME", "a", names),
                       ("RESIDUE_LABEL", "a", labels), ("RESIDUE_POINTER", "i", pointers)], title=title)


def strand(seq, kind, names):
    """Labels of one strand: names(base, position) with position 'first', 'last' or ''."""
    out = []
    for k, base in enumerate(seq):
        where = "first" if k == 0 else "last" if k == len(seq) - 1 else ""
        label = names(base, where)
        out.append((label, atom_names(label, base, kind)))
    return out


def amber_rna(base, where):
    return base + ("5" if where == "first" else "3" if where == "last" else "")


def amber_dna(base, where):
    return "D" + amber_rna(base, where)


def ldna_old(base, where):  # MDATK 0.0.x: LDA5 / LDA3 at the ends, as D-DNA's DA5 / DA3
    return "LD" + amber_rna(base, where)


def ldna_new(base, _where):  # MDATK 0.1.x: LDA / LDC / LDG / LDT at every position
    return "LD" + base


def r_rna(base, _where):
    return "R" + base


def l_rna(base, where):
    return "L" + amber_rna(base, where)


RNA = ("GCAUGGCAUC", "GAUGCCAUGC")
WOBBLE = ("GGGAUC", "GAUUCC")  # 3 G·U 10
DNA = ("GCATGCAT", "ATGCATGC")
HYBRID = (("GCAUGCAU", "rna", amber_rna), ("ATGCATGC", "dna", amber_dna))


def mg(n):
    return [("MG", ["MG"]) for _ in range(n)]


def fixtures():
    out = {}
    out["rna"] = strand(RNA[0], "rna", amber_rna) + strand(RNA[1], "rna", amber_rna) + mg(2)
    out["rna_r_names"] = strand(RNA[0], "rna", r_rna) + strand(RNA[1], "rna", r_rna)
    out["rna_wobble"] = strand(WOBBLE[0], "rna", amber_rna) + strand(WOBBLE[1], "rna", amber_rna)
    out["lrna"] = strand(RNA[0], "rna", l_rna) + strand(RNA[1], "rna", l_rna)
    out["dna"] = strand(DNA[0], "dna", amber_dna) + strand(DNA[1], "dna", amber_dna) + mg(1)
    out["ldna_old_names"] = strand(DNA[0], "dna", ldna_old) + strand(DNA[1], "dna", ldna_old)
    out["ldna"] = strand(DNA[0], "dna", ldna_new) + strand(DNA[1], "dna", ldna_new)
    out["hybrid"] = [r for seq, kind, names in HYBRID for r in strand(seq, kind, names)]
    broken = [list(r) for r in out["dna"]]
    broken[3] = [broken[3][0], [n for n in broken[3][1] if n != "O4"]]  # DT 4 without O4
    out["dna_missing_atom"] = [tuple(r) for r in broken]
    doubled = [list(r) for r in out["dna"]]
    doubled[2] = [doubled[2][0], doubled[2][1] + ["N1"]]  # DA 3 with a second N1
    out["dna_doubled_atom"] = [tuple(r) for r in doubled]
    return out


def write_fixtures():
    for name, residues in fixtures().items():
        write_topology(os.path.join(OUT, "topologies", f"{name}.parm7"), residues, f"MDBridge restraint fixture {name}")


# ---- the command --------------------------------------------------------------------------------------------

def db(left, right, pairs=None):
    n = pairs if pairs is not None else min(len(left), len(right))
    return "(" * n + "." * (len(left) - n) + " " + "." * (len(right) - n) + ")" * n


FULL_RNA = " ".join(RNA)
FULL_DNA = " ".join(DNA)
COMMAND_CASES = [
    # name, topology, sequence, dot-bracket, options
    ("rna", "rna", FULL_RNA, db(*RNA), []),
    ("rna-r-names", "rna_r_names", FULL_RNA, db(*RNA), []),
    ("rna-offset", "rna", "CAUGGCAUC GAUGCCAUG", db("CAUGGCAUC", "GAUGCCAUG"), ["--offset", "1"]),
    ("rna-window", "rna", FULL_RNA, db(*RNA), ["--r", "2.0", "2.5", "3.5", "4.0", "--rk", "20", "5.5"]),
    ("rna-wobble-off", "rna_wobble", " ".join(WOBBLE), db(*WOBBLE), []),
    ("rna-wobble-on", "rna_wobble", " ".join(WOBBLE), db(*WOBBLE), ["--wobble"]),
    ("lrna", "lrna", FULL_RNA, db(*RNA), []),
    ("dna", "dna", FULL_DNA, db(*DNA), []),
    ("dna-typed-u", "dna", FULL_DNA.replace("T", "U"), db(*DNA), []),
    ("dna-window", "dna", FULL_DNA, db(*DNA), ["--r", "1.5", "2.25", "3.125", "4.0", "--rk", "32", "0"]),
    ("dna-offset", "dna", "CATGCAT ATGCATG", db("CATGCAT", "ATGCATG"), ["--offset", "1"]),
    ("ldna-old-names", "ldna_old_names", FULL_DNA, db(*DNA), []),
    ("ldna", "ldna", FULL_DNA, db(*DNA), []),
    ("hybrid", "hybrid", "GCAUGCAU ATGCATGC", db("GCAUGCAU", "ATGCATGC"), []),
    ("dna-wrong-sequence", "dna", "GGGGGGGG CCCCCCCC", db(*DNA), []),
    ("dna-wrong-offset", "dna", FULL_DNA, db(*DNA), ["--offset", "1"]),
    ("dna-missing-atom", "dna_missing_atom", FULL_DNA, db(*DNA), []),
    ("dna-doubled-atom", "dna_doubled_atom", FULL_DNA, db(*DNA), []),
    ("dna-pair-on-an-ion", "dna", FULL_DNA + " GC", db(*DNA) + " ()", []),
    ("ldna-beyond-topology", "ldna", FULL_DNA + " GC", db(*DNA) + " ()", []),
    # WG-24
    ("r-order", "rna", FULL_RNA, db(*RNA), ["--r", "3", "2", "1", "0"]),
    ("r-order-equal-is-fine", "rna", FULL_RNA, db(*RNA), ["--r", "3", "3", "3", "3"]),
    ("nothing-to-restrain", "rna", "GA", "()", []),
    ("nothing-but-skipped-pairs", "rna", "GG AA", "(( ))", []),
    ("nothing-and-r-order", "rna", "GA", "()", ["--r", "3", "2", "1", "0"]),
]


def run_command(topology, sequence, dotbracket, options):
    """cli.main of `workflow restraints` in a fresh directory: exit, stderr, the file (or None), JSON counts."""
    with tempfile.TemporaryDirectory() as work:
        shutil.copyfile(os.path.join(OUT, "topologies", f"{topology}.parm7"), os.path.join(work, "top.parm7"))
        argv = ["workflow", "restraints", "--top", "top.parm7", "--sequence", sequence, "--dotbracket", dotbracket,
                *options, "-o", "out.dist"]
        out, err = io.StringIO(), io.StringIO()
        here = os.getcwd()
        os.chdir(work)
        try:
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                code = cli.main(argv)
        finally:
            os.chdir(here)
        path = os.path.join(work, "out.dist")
        dist = None
        if os.path.exists(path):
            with open(path, encoding="utf-8", newline="") as fh:
                dist = fh.read()
    result = {"exit": code, "stderr": err.getvalue(), "dist": dist}
    if out.getvalue():
        data = json.loads(out.getvalue())
        result["pairs"], result["restraints"] = data["pairs"], data["restraints"]
    return result


def settings_of(options):
    s = {"wobble": "--wobble" in options, "r1": 2.3, "r2": 2.7, "r3": 3.2, "r4": 3.7, "rk2": 10.0, "rk3": 10.0,
         "res_offset": 0}
    for k, opt in enumerate(options):
        if opt == "--offset":
            s["res_offset"] = int(options[k + 1])
        if opt == "--r":
            s.update(zip(("r1", "r2", "r3", "r4"), (float(v) for v in options[k + 1:k + 5])))
        if opt == "--rk":
            s.update(zip(("rk2", "rk3"), (float(v) for v in options[k + 1:k + 3])))
    return s


def run_helper(text, topology):
    """A helper text run with this interpreter on `topology`: exit, stderr's last line, the file (or None)."""
    with tempfile.TemporaryDirectory() as work:
        script = os.path.join(work, "helix.py")
        with open(script, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(text)
        shutil.copyfile(topology, os.path.join(work, "top.parm7"))
        proc = subprocess.run([sys.executable, "-I", "-B", script, "top.parm7", "out.dist"], cwd=work,
                              capture_output=True, text=True, check=False)
        path = os.path.join(work, "out.dist")
        dist = None
        if os.path.exists(path):
            with open(path, encoding="utf-8", newline="") as fh:
                dist = fh.read()
    return {"exit": proc.returncode, "stderr": proc.stderr, "dist": dist}


# ---- the recorded amber-restraints steps ----------------------------------------------------------------------

def recorded_helpers():
    """[(text id, [case names])] of every helper text the recorded workflow cases write, by first case."""
    found = {}

    def walk(value, case):
        if isinstance(value, dict):
            for key, item in value.items():
                if re.search(r"_helix_[^/]*\.py$", key) and isinstance(item, dict) and "text" in item:
                    found.setdefault(item["text"], [])
                    if case not in found[item["text"]]:
                        found[item["text"]].append(case)
                walk(item, case)
        elif isinstance(value, list):
            for item in value:
                walk(item, case)

    for path in sorted(glob.glob(os.path.join(WORKFLOW, "cases", "*.json"))):
        with open(path, encoding="utf-8") as fh:
            for case in json.load(fh)["cases"]:
                walk(case["result"], case["name"])
    return sorted(found.items(), key=lambda item: item[1][0])


def constants(text):
    """PAIRS, WINDOW, OFFSET and the "Pairs come from" source of a helper text."""
    tail = text[text.index("# --- settings written by MDBridge ---"):]
    values = {}
    for line in tail.splitlines()[1:]:
        m = re.match(r"([A-Z]+) = (.*)$", line)
        if m:
            values[m.group(1)] = ast.literal_eval(m.group(2))
    source = re.search(r"Pairs come from: (.*)\.  Usage:", text).group(1)
    return values["PAIRS"], values["WINDOW"], values["OFFSET"], source


def window_settings(window, offset):
    m = re.fullmatch(r"r1=(\S+), r2=(\S+), r3=(\S+), r4=(\S+), rk2=(\S+), rk3=(\S+),", window)
    s = dict(zip(("r1", "r2", "r3", "r4", "rk2", "rk3"), (float(v) for v in m.groups())), res_offset=offset)
    if amber.restraint_window(s) != window:
        raise AssertionError(f"the window {window!r} does not read back")
    return s


def topology_for(pairs, offset):
    letters = {}
    for i, j, kind in pairs:
        letters[i + offset], letters[j + offset] = kind[0], kind[1]
    n = max(letters, default=2)  # no pairs: a G·C dinucleotide
    seq = "".join(letters.get(k, "A") for k in range(1, n + 1)) if letters else "GC"
    return strand(seq, "rna", amber_rna)


def command_result(pairs, s, topology):
    """What `workflow restraints --pairs` gives (WG-23's functions, WG-24's refusal)."""
    issues = []
    if not pairs:
        issues.append("ERROR: " + improvements_workflow.NO_RESTRAINABLE_PAIRS)
    if not (s["r1"] <= s["r2"] <= s["r3"] <= s["r4"]):
        issues.append("ERROR: restraint distances must satisfy r1 ≤ r2 ≤ r3 ≤ r4")
    if issues:
        return {"exit": 1, "stderr": "".join(i + "\n" for i in issues), "dist": None}
    fixed = improvements_workflow.helix_functions()
    try:
        names, labels, pointers = fixed.read_parm7_names(topology)
        text = fixed.restraint_text(names, labels, pointers, pairs, rna.HBOND_ATOMS, amber.restraint_window(s),
                                    s["res_offset"])
    except ValueError as exc:  # MDBridge's error line (MDATK's cli.main)
        return {"exit": 1, "stderr": f"error: {exc}\n", "dist": None}
    return {"exit": 0, "stderr": "", "dist": text, "pairs": len(pairs), "restraints": text.count("&rst")}


def main():
    if os.path.isdir(OUT):
        shutil.rmtree(OUT)
    os.makedirs(OUT)
    write_fixtures()
    # MDATK v0.0.4.1 first, then with MDBridge's improvements (the patches stay applied)
    mdatk = {name: run_command(top, seq, dbr, opts) for name, top, seq, dbr, opts in COMMAND_CASES}
    improvements_workflow.apply_cli()
    command, pairs_cases = [], []
    for name, top, seq, dbr, opts in COMMAND_CASES:
        result = run_command(top, seq, dbr, opts)
        case = {"name": name, "topology": f"topologies/{top}.parm7", "sequence": seq, "dotbracket": dbr,
                "options": opts, **result}
        if mdatk[name] != result:
            case["mdatk"] = mdatk[name]
        command.append(case)
        s = settings_of(opts)
        pairs, _issues = amber.restraint_pairs(rna.build_model(seq, dbr), s)
        if not pairs:
            continue
        source = f"case {name}"
        helper = run_helper(amber.helix_script(pairs, s, source), os.path.join(OUT, "topologies", f"{top}.parm7"))
        expected = command_result([tuple(p) for p in pairs], s, os.path.join(OUT, "topologies", f"{top}.parm7"))
        if expected["exit"] == 0:
            same = expected["dist"] == helper["dist"]
        elif expected["stderr"].startswith("ERROR: "):  # WG-24 refuses what the helper writes
            same = helper["exit"] == 0
        else:  # the same error
            same = helper["exit"] == 1 and helper["stderr"] == "ERROR: " + expected["stderr"][len("error: "):]
        if not same:
            raise AssertionError(f"{name}: the helper's output differs from helix_dist's: {helper} {expected}")
        pairs_cases.append({"name": name, "topology": case["topology"], "pairs": [list(p) for p in pairs],
                            "r": [s[k] for k in ("r1", "r2", "r3", "r4")], "rk": [s["rk2"], s["rk3"]],
                            "offset": s["res_offset"], "source": source, "pairs_file": pairs_file_text(pairs, s, source),
                            "helper": helper, "command": expected})
    recorded = []
    for k, (text_id, cases) in enumerate(recorded_helpers(), start=1):
        with open(os.path.join(WORKFLOW, "texts", f"{text_id}.txt"), encoding="utf-8", newline="") as fh:
            text = fh.read()
        pairs, window, offset, source = constants(text)
        s = window_settings(window, offset)
        top = os.path.join(OUT, "recorded", f"step_{k:02d}.parm7")
        write_topology(top, topology_for(pairs, offset), f"MDBridge restraint fixture for {cases[0]}")
        helper = run_helper(text, top)
        expected = command_result(pairs, s, top)
        if expected["exit"] == 0 and (helper["exit"] != 0 or helper["dist"] != expected["dist"]):
            raise AssertionError(f"{cases[0]}: the recorded helper's output differs from helix_dist's")
        recorded.append({"helper_text": text_id, "cases": cases, "topology": f"recorded/step_{k:02d}.parm7",
                         "pairs": [list(p) for p in pairs], "r": [s[k2] for k2 in ("r1", "r2", "r3", "r4")],
                         "rk": [s["rk2"], s["rk3"]], "offset": offset, "source": source,
                         "pairs_file": pairs_file_text(pairs, s, source), "helper": helper, "command": expected})
    with open(os.path.join(OUT, "cases.json"), "w", encoding="utf-8", newline="\n") as fh:
        json.dump({"command": command, "pairs": pairs_cases, "recorded": recorded}, fh, indent=1, ensure_ascii=False)
        fh.write("\n")
    print(f"wrote {len(command)} command cases, {len(pairs_cases)} pairs cases and {len(recorded)} recorded "
          f"helpers to {OUT}")


main()
