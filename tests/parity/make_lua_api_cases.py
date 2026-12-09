#!/usr/bin/env python3
"""What the Lua API of MDBridge's step generators must reproduce (milestone 7 W1-B; docs/specs/m7-plan.md
4.4): Python's formatting, MDATK v0.0.4.1's shell helpers, rna.py, the Mg2+ texts of mg_params.py and the
helper scripts as `embed` writes them, for tests/workflow/test_lua_api.cpp and test_rna.cpp.

    python3 -I -B tests/parity/make_lua_api_cases.py MDATK_CHECKOUT OUT_DIR

OUT_DIR is tests/data/lua-api. It writes (tests/data/README.md, section "lua-api"):

  format_cases.json  format(value, spec) and the conversions !r / !s / !a of f-strings over values and specs
                     (Python 3.13's own behaviour: no MDATK code)
  text_cases.json    base.py fortran_float, shell_quote, extra_lines, extra_flags, env_lines,
                     script_header, require_file
  rna_cases.json     rna.py parse_sequence, strip_spacers, parse_dotbracket, build_model, stems,
                     classify_pairs, fasta_text, secstruct_text, RNAModel.split / ranges / pair_type
  mg_cases.json      mg_params.py frcmod_text and parmed_lines of every set (with and without Cl-)
  embed_cases.json   scripts.embed of each helper with constants as MDATK's steps give them (posre with
                     WG-21's is_nucleic and WG-26, improvements_workflow.posre_text; convert with WG-27,
                     improvements_workflow.CONVERT_WG27; helix with WG-23's base_letter and same_base,
                     improvements_workflow.helix_text)

Values are tagged where JSON cannot hold them: {"float": float.hex()} for every float, {"tuple": [...]}
for a tuple, {"dict": [[key, value], ...]} for a dict (keys in order). An error is {"error": message}.

MDATK runs with D11 (improvements_workflow._patch_names: "MDBridge <VERSION>", dates <DATE>). Where
MDBridge improves rna.py (docs/DIFFERENCES.md RNA-01 ... RNA-03), the case holds the improved result and
MDATK's own under "mdatk". Standard library only; the output does not depend on PYTHONHASHSEED.
"""

from __future__ import annotations

import json
import math
import os
import sys

if len(sys.argv) != 3:
    sys.exit("usage: python3 -I -B tests/parity/make_lua_api_cases.py MDATK_CHECKOUT OUT_DIR")
MDATK, OUT = (os.path.abspath(a) for a in sys.argv[1:3])
HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True
sys.path.insert(0, MDATK)
sys.path.insert(0, HERE)

import improvements_workflow  # noqa: E402

improvements_workflow._patch_names()

from mdatk.workflows import amber, base, mg_params, rna, scripts  # noqa: E402
from mdatk.workflows.scripts import amber2gmx, cp_retype, gmx_posre, helix_dist, prep_pdb, tip4p2005  # noqa: E402


def tag(value):
    """A Python value as tagged JSON."""
    if isinstance(value, bool) or value is None or isinstance(value, (int, str)):
        return value
    if isinstance(value, float):
        return {"float": value.hex()}
    if isinstance(value, tuple):
        return {"tuple": [tag(v) for v in value]}
    if isinstance(value, list):
        return [tag(v) for v in value]
    if isinstance(value, dict):
        return {"dict": [[k, tag(v)] for k, v in value.items()]}
    raise TypeError(type(value))


def outcome(function, *args):
    try:
        return {"result": function(*args)}
    except Exception as exc:  # noqa: BLE001 - the message is the expected data
        return {"error": str(exc)}


def write(name, data):
    os.makedirs(OUT, exist_ok=True)
    text = "{\n" + ",\n".join(f"{json.dumps(k)}: [\n" + ",\n".join(json.dumps(c, ensure_ascii=False, sort_keys=True)
                                                                    for c in v) + "\n]"
                              for k, v in data.items()) + "\n}\n"
    with open(os.path.join(OUT, name), "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)


# --- format ------------------------------------------------------------------------------------------

INTS = [0, 1, -1, 7, 42, -42, 255, 1234, -1234, 1234567, 2 ** 31, 2 ** 53 + 1, 2 ** 63 - 1, -2 ** 63]
FLOATS = [0.0, -0.0, 0.5, 1.0, 2.5, -2.5, 0.125, 0.375, 1.5, 0.1, 0.002, 1e-4, 9.9999e-5, 1e-5, 123.456,
          1234.5, -1234.5678, 1e6, 1e7, 1e16, 1e17, 1e22, 1e-7, 3.14159265358979, 2 / 3, 1e300, 5e-324,
          -1e-310, 299792458.0, 0.000123456, 1.0e-6, 9.5, 0.05, 1e15 + 0.3, 0.9999995, 99.5, 0.00049999,
          math.inf, -math.inf, math.nan]
STRINGS = ["", "ab", "H\u00e9lix", "xxxxxxxxxx", "it's", "\u4e2d\u6587", "a\tb"]
OTHERS = [True, False, None, [1, "a", 2.5], {"a": 1, "b": [True]}]
SPECS = ["", "d", "02d", "03d", "05d", "6d", "+d", " d", "-d", ">5", "<5", "^5", "*^7", "0>4", "=+6", "\u00e9<4",
         ",", "_", "010,", "08,", "x", "X", "#x", "#o", "#b", "_b", "#_x", "o", "b", "c", "n", "e", ".0e", "#.0e",
         ".3e", ".6e", ".8e", "E", "+e", "f", ".0f", "#.0f", ".1f", ".2f", ".3f", ".4f", ".6f", ".8f", "7.1f", "+.2f",
         " .2f", "z.1f", "z", "F", ".1F", "g", ".1g", ".3g", ".10g", ".17g", "#g", "#.3g", "G", ".3", ".12", "%",
         ".1%", ",.2f", "_.3f", "010.3f", "012,.2f", "08.2e", "s", "<10s", ">3s", ".2s", "<6", "<2", ">10", "x<4",
         ".", "abc", "q", "+", "#", "=5", ",s", ".2d", ",n", ",_", "99999999999999999999", ".100f", ".30g"]
FIELDS = ["!r", "!s", "!a", "!r:>12", "!r:.3", "!s:^9", "!x", "!r>"]


def fmt_field(value, field):
    if field.startswith("!"):
        conv, _, spec = field[1:].partition(":")
        if conv == "r>":
            raise ValueError("expected ':' after conversion specifier")
        conversions = {"r": repr, "s": str, "a": ascii}
        if conv not in conversions:
            raise ValueError(f"Unknown conversion specifier {conv}")
        return format(conversions[conv](value), spec)
    return format(value, field)


def format_cases():
    def result(function, *args):
        try:
            return function(*args)
        except Exception as exc:  # noqa: BLE001 - the message is the expected data
            return {"error": str(exc)}

    rows = [{"specs": SPECS, "fields": FIELDS}]
    for value in INTS + FLOATS + STRINGS + OTHERS:
        rows.append({"value": tag(value), "format": [result(format, value, spec) for spec in SPECS],
                     "field": [result(fmt_field, value, field) for field in FIELDS]})
    write("format_cases.json", {"format": rows})


# --- base.py -------------------------------------------------------------------------------------------

class Ctx:  # what script_header reads of a StepContext
    def __init__(self, project, step):
        self.project, self.step = project, step


def text_cases():
    numbers = [0.0, -0.0, 10.0, 0.002, 1.0e-6, 1e-4, 9.9999e-5, 1e7, 9999999.0, 12345678.9, 2.5, -300.0,
               0.1 + 0.2, 1e-5, 1.25e-5, 123.456, 1e22, 1e-300, -0.00001234567, 3.0e-10, 0.33333333333333, 5.0,
               math.nan, math.inf, -math.inf]
    fortran = []
    for x in numbers:
        case = {"x": tag(x), **outcome(base.fortran_float, x)}
        if not math.isfinite(x):  # LUA-09: a clear message instead of "not enough values to unpack"
            case["mdatk"] = case.pop("error")
            case["error"] = f"fortran_float: expected a finite number, got {x!r}"
        fortran.append(case)
    quotes = [{"text": t, **outcome(base.shell_quote, t)} for t in
              ["", "abc", "a b", "it's", "/tmp/my dir/x.pdb", "@%+=:,./-_", "a$b", "H\u00e9lix", "\u00e9 x", "a\nb",
               "x;y", "*", "~/x", "'", "''", "\u0663", "a_b", "-n"]]
    blocks = ["", "\n", "a\nb", "  a  \n\n  b\t\n", "x # y\n#c\n  -a 1 # note\n-b#c", "a\r\nb\rc\u2028d\x85e",
              "\t\n \u3000 \n", "--flag  # two\n  --other\\\n# whole line", "a#b c #d", "\u3000#x", "a\u3000#x"]
    extra = [{"text": t, "lines": base.extra_lines(t), "flags": base.extra_flags(t)} for t in blocks]
    # milestone 9 B1 (WG-45): a separately run script's conda lines only with MDATK_LOCAL, unless conda_separate
    # (MDATK 0.1.4.1's base.env_lines: improvements_workflow.env_lines_b1, the same as v0.0.4.1's for the main script)
    envs = []
    for conda, setup, separate, both in [("", "", False, False), ("  AmberTools26 ", "", False, False),
                                         ("", "module load amber\n\n  source x.sh  \n", False, False),
                                         ("env", "a\r\nb  ", False, False), ("\t", " \n", False, False),
                                         ("  AmberTools26 ", "module load cuda\n", True, False),
                                         ("AmberTools26", "", True, True), ("", "module load amber", True, False),
                                         ("\t", "", True, False)]:
        s = {"conda_env": conda, "env_setup": setup, "conda_separate": both}
        lines = improvements_workflow.env_lines_b1(s, separate)
        if not separate:
            assert lines == base.env_lines(s)
        envs.append({"conda_env": conda, "env_setup": setup, "separate": separate, "conda_separate": both,
                     "lines": lines})
    headers = []
    for title, project, step, conda, setup, script, notes, separate in [
            ("Amber system build", "demo", 1, "", "", "demo_01_amber-build_x.sh", [], False),
            ("SimRNA", "my project", 12, "Amber", "module load x", "s.sh", ["a note", "WARNING: b"], False),
            ("T\u00edtulo", "p", 3, "", "", "t.sh", [""], False),
            ("Amber production", "demo", 3, "AmberTools26", "module load x", "p.sh", ["Amber 26."], True)]:
        lines = improvements_workflow.script_header_b1(title, Ctx(project, step), {"conda_env": conda,
                                                                                    "env_setup": setup}, script,
                                                       notes, separate)
        if not separate:
            assert lines == base.script_header(title, Ctx(project, step), {"conda_env": conda, "env_setup": setup},
                                               script, notes)
        headers.append({"title": title, "project": project, "step": step, "conda_env": conda, "env_setup": setup,
                        "script": script, "notes": notes, "separate": separate,
                        "lines": [improvements_workflow.mask(ln) for ln in lines]})
    requires = [{"path": p, "what": w, "line": base.require_file(p, w)}
                for p, w in [("RNA_CP.lib", "the CP helper"), ("a b.pdb", "pdbtools")]]
    write("text_cases.json", {"fortran_float": fortran, "shell_quote": quotes, "extra": extra, "env_lines": envs,
                              "script_header": headers, "require_file": requires})


# --- rna.py --------------------------------------------------------------------------------------------

def chains_of(chains):
    return [{"id": c.id, "sequence": c.sequence, "start": c.start} for c in chains]


def model_of(model):
    return {"chains": chains_of(model.chains), "dotbracket": model.dotbracket,
            "pairs": [list(p) for p in model.pairs]}


AUTO_IDS = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"


def parse_sequence_improved(text, first_chain="A"):
    """rna.parse_sequence (MDATK's code) with RNA-01 (characters other than bases named as typed: only ASCII
    letters are upper-cased) and RNA-02 (chains without an id named A-Z, a-z, 0-9; more is an error)."""
    import re
    text = (text or "").strip()
    if not text:
        return []
    pieces = []
    if text.startswith(">"):
        chain_id = None
        buf = []
        for line in text.splitlines():
            line = line.strip()
            if line.startswith(">"):
                if buf:
                    pieces.append((chain_id, "".join(buf)))
                    buf = []
                m = re.search(r"\b([A-Za-z0-9]):\d+", line)
                chain_id = m.group(1) if m else None
            elif line:
                buf.append(line)
        if buf:
            pieces.append((chain_id, "".join(buf)))
    else:
        for line in text.splitlines():
            if not line.strip():
                continue
            m = rna._CHAIN_PREFIX.match(line)
            if m and len(line.split(":")[0].strip()) == 1:
                for tok in re.split(r"\s+(?=[A-Za-z0-9]\s*:)", line.strip()):
                    mm = rna._CHAIN_PREFIX.match(tok)
                    pieces.append((mm.group(1), mm.group(2)) if mm else (None, tok))
            else:
                for tok in re.split(r"[\s&+,]+", line.strip()):
                    if tok:
                        pieces.append((None, tok))
    chains = []
    used = set()
    next_k = AUTO_IDS.find(first_chain.upper()) if first_chain else 0
    start = 1
    for cid, seq in pieces:
        seq = "".join(c.upper() if c.isascii() else c for c in re.sub(r"[\s&+,]+", "", seq)).replace("T", "U")
        bad = sorted(set(seq) - set(rna.BASES))
        if bad:
            raise ValueError(f"sequence contains characters other than A, C, G, U: {''.join(bad)}")
        if not seq:
            continue
        if cid is None:
            while next_k < len(AUTO_IDS) and AUTO_IDS[next_k] in used:
                next_k += 1
            if next_k >= len(AUTO_IDS):
                raise ValueError(f"too many chains: at most {len(AUTO_IDS)} (chain ids A-Z, a-z, 0-9)")
            cid = AUTO_IDS[next_k]
        if cid in used:
            raise ValueError(f"chain {cid} is defined twice")
        used.add(cid)
        chains.append(rna.Chain(cid, seq, start))
        start += len(seq)
    return chains


def rna_cases():
    sequences = [
        "", "   ", "GGCAC", "ggcac", "GGTAC", "GGCAC GUGCC", "GGCAC&GUGCC", "GGCAC+GUGCC", "GGCAC,GUGCC",
        "GGCAC\nGUGCC", "GGCAC  &  GUGCC", "A: GGCAC", "A:GGCA B:UGCC", "B: GGCA\nUGCC", "A: GG CA",
        "A : GGCA  B :UGCC", "x:GGCA", "A: GGCA\nA: UGCC", "GGCA\nA: UGCC", ">demo A:1-6\nGGCAUC\n>demo B:7-12\nGAUGCC",
        ">x\nGGC\nAUC\n>y\nGAU", ">x B:3-5\nGGC\n\n>y\n\nAAA", ">only header", "GGXAC", "GG-AC1", "ACGU\u00e9",
        "ACGU\u00df", "AC\u00a0GU", "AC\u3000GU", "A:\u0663", "\u0661:GG", "GG\r\nCC\rUU\u2028AA", ">h A:\u0661\nGG",
        "N", "A: ", "A:\nGG", "GG\n\n\nCC", "GGCA\tUGCC", "AAA\x1cCCC", " A:GG\tB:CC ",
    ]
    many = " ".join(["G"] * 30)
    seq_cases = []
    for text in sequences + [many, " ".join(["A"] * 63)]:
        case = {"text": text, **outcome(lambda t: chains_of(rna.parse_sequence(t)), text)}
        improved = outcome(lambda t: chains_of(parse_sequence_improved(t)), text)
        if improved != {k: case[k] for k in ("result", "error") if k in case}:
            case["mdatk"] = {k: case.pop(k) for k in ("result", "error") if k in case}
            case.update(improved)
        seq_cases.append(case)
    dotbrackets = ["", "....", "((..))", "(( .. ))", "((&..&))", "((+..,))", "  \n\n ((..)) \n(((", "([)]", "(<..>)",
                   "{[(..)]}", "((..)", "(..))", ")(", "((..))x", "(\u00e9)", "..\t..", "((...)).((...))", "&&((..))",
                   "((..))&", "( (..) )"]
    db_cases = [{"text": t, **outcome(lambda x: {"dotbracket": rna.parse_dotbracket(x)[0],
                                                "pairs": [list(p) for p in rna.parse_dotbracket(x)[1]],
                                                "spacers": rna.parse_dotbracket(x)[2]}, t)} for t in dotbrackets]
    spacer_cases = [{"text": t, "result": list(rna.strip_spacers(t))} for t in
                    ["", " ", "ab", " ab", "a b", "a  b", "a &+b,", "a\tb", "&a&&b&"]]
    models = [("GGCAC GUGCC", "(((((&)))))"), ("GGCAC GUGCC", "((((( )))))"), ("GGCACUUCGGUGCC", "(((((....)))))"),
              ("GGGCAC GUGCCC", "(((((( ))))))"), ("GGUGAC GUUGCC", "(((((( ))))))"), ("GGAC GUUC", "(((( ))))"),
              ("ACGU", "(..)"), ("ACGU", "(...)"), ("", "((..))"), ("ACGU", ""), ("ACGU", "  \n "), ("ACGU", "(.)"),
              ("A: GGCA B: UGCC", "((((&))))"), ("GGGAAACCC", "(((...)))"), ("GCGCAAAGCGC", "((((...)).))"),
              ("GGGGAAAACCCCAAAAGGGGAAAACCCC", "((((....))))....((((....))))"), ("GGAACC", "([..)]"),
              ("GUGUAAACACAC", "((((....))))")]
    model_cases = []
    for seq, db in models:
        case = {"sequence": seq, "dotbracket": db}
        try:
            m = rna.build_model(seq, db)
        except ValueError as exc:
            case["error"] = str(exc)
            model_cases.append(case)
            continue
        case["model"] = model_of(m)
        case["stems"] = [[list(p) for p in stem] for stem in m.stems()]
        for wobble in (False, True):
            try:
                keep, skip = rna.classify_pairs(m, wobble)
                case[f"classify_{str(wobble).lower()}"] = {"keep": [list(p) for p in keep],
                                                          "skip": [list(p) for p in skip]}
            except IndexError as exc:  # RNA-03: pairs without a sequence
                case[f"classify_{str(wobble).lower()}"] = {"mdatk": str(exc),
                                                          "error": f"residue {m.pairs[0][0]} is not in the "
                                                                   f"sequence (0 residues)"}
        case["fasta"] = rna.fasta_text(m, "demo")
        case["secstruct"] = rna.secstruct_text(m)
        case["split"] = m.split(m.sequence, "&")
        numbers = [r for p in m.pairs for r in p]
        case["ranges"] = {"numbers": numbers, "text": m.ranges(numbers)}
        case["ranges_all"] = m.ranges(list(range(1, m.length + 1)) + [m.length + 5])
        model_cases.append(case)
    stem_cases = [{"pairs": p, "stems": [[list(x) for x in s] for s in rna.stems([tuple(x) for x in p])]}
                  for p in [[], [[1, 10]], [[1, 10], [2, 9], [3, 8]], [[3, 8], [1, 10], [2, 9]], [[1, 10], [3, 8]],
                            [[1, 4], [2, 3]], [[1, 20], [2, 19], [5, 15], [6, 14], [7, 13]], [[2, 9], [1, 10], [2, 9]]]]
    hbond = {"atoms": [[k, [list(p) for p in v]] for k, v in rna.HBOND_ATOMS.items()],
             "canonical": list(rna.CANONICAL), "wobble": list(rna.WOBBLE)}
    write("rna_cases.json", {"parse_sequence": seq_cases, "parse_dotbracket": db_cases, "strip_spacers": spacer_cases,
                             "models": model_cases, "stems": stem_cases, "hbond_atoms": [hbond]})


# --- mg_params.py --------------------------------------------------------------------------------------

def mg_cases():
    cases = []
    for (model, water) in mg_params.MG_SETS:
        label = amber.WATERS[water][0]
        for chloride in (False, True):
            cases.append({"model": model, "water": water, "water_label": label, "chloride": chloride,
                          "frcmod": mg_params.frcmod_text(model, water, label, chloride),
                          "parmed": mg_params.parmed_lines(model, water, label, f"demo_01_{model}Mg.frcmod",
                                                           chloride)})
    write("mg_cases.json", {"sets": cases})


# --- embed ---------------------------------------------------------------------------------------------

def embed_cases():
    pairs = [(1, 12, "GC"), (2, 11, "GU"), (3, 10, "AU")]
    bonds = {k: v for k, v in rna.HBOND_ATOMS.items() if any(p[2] == k for p in pairs)}
    s = {"r1": 1.5, "r2": 2.5, "r3": 3.5, "r4": 4.5, "rk2": 20.0, "rk3": 20.0}
    specs = [
        ("helix", helix_dist, {"PAIRS": pairs, "BONDS": bonds, "WINDOW": amber.restraint_window(s), "OFFSET": 0},
         "main(sys.argv[1:], PAIRS, BONDS, WINDOW, OFFSET)", "Helix restraints - written by MDBridge <VERSION>.\n\n"
         "Usage:\n    python3 THIS_SCRIPT TOPOLOGY.parm7 OUTPUT.dist\n", ()),
        ("cp-lib", cp_retype, {}, "main(sys.argv[1:])", "  OL3 + CP library\n\nUsage: x  ", ()),
        ("tip4p2005", tip4p2005, {}, "main(sys.argv[1:])", "TIP4P/2005", ("import os",)),
        ("prep", prep_pdb, {}, "main(sys.argv[1:], strip_h=True, strip_5p=%r, gap_ter=%r, strip_water=%r)"
         % (True, False, True), "Prepare", ()),
        ("convert", amber2gmx, {"ALLOW_NBFIX_LOSS": False}, "main(sys.argv[1:], ALLOW_NBFIX_LOSS)", "Amber -> GROMACS",
         ()),
        ("posre", gmx_posre, {"ITP_PATTERN": "demo_04_posre-{mol}_x.itp", "FORCE": 1000.0},
         "main(sys.argv[1:], ITP_PATTERN, FORCE)", "Add RNA position restraints", ()),
        ("helix", helix_dist, {"EMPTY": [], "T1": (1,), "T0": (), "D": {}, "NEST": [{"a": (None, True, 1.5e-7)}],
                               "S": "it's \u00e9", "N": None, "F": float("inf"), "B": False},
         "main()", "Edge constants", ()),
    ]
    cases = []
    for name, module, constants, call, doc, imports in specs:
        text = scripts.embed(module, constants, call, doc, imports)
        if name == "posre":  # WG-21 (MDATK 0.1.0) and WG-26: the helper as MDBridge writes it
            text = improvements_workflow.posre_text(text)
        if name == "convert":  # WG-27: the helper as MDBridge writes it
            text = improvements_workflow._sub(text, *improvements_workflow.CONVERT_WG27)
        if name == "helix":  # WG-23 (MDATK 0.0.16): the helper as MDBridge writes it
            text = improvements_workflow.helix_text(text)
        cases.append({"helper": name, "constants": tag(constants), "call": call, "doc": doc, "imports": list(imports),
                      "constant_lines": [f"{k} = {v!r}" for k, v in constants.items()], "text": text})
    write("embed_cases.json", {"embed": cases})


format_cases()
text_cases()
rna_cases()
mg_cases()
embed_cases()
