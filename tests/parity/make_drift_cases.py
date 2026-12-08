#!/usr/bin/env python3
"""How MDATK 0.1.4.1's workflow generators differ from MDBridge on every recorded workflow case (milestone 9
wave A1: the drift report, docs/specs/m9-drift.md).

    python3 -I -B tests/parity/make_drift_cases.py MDATK_CHECKOUT MDATK_0141_CHECKOUT WORKFLOW_DIR OUT_DIR

MDATK_CHECKOUT is MDATK v0.0.4.1, MDATK_0141_CHECKOUT MDATK 0.1.4.1 (the commit regenerate_all.py names,
MDATK_0141_COMMIT); nothing is written into either. WORKFLOW_DIR is tests/data/workflow (make_workflow_cases.py:
the recorded plans, their fixtures, and MDBridge's expected results and texts, which the tests check MDBridge
against). Every case of WORKFLOW_DIR/cases/*.json runs through MDATK v0.0.4.1 and MDATK 0.1.4.1 unchanged, in
make_workflow_cases.py's worker (the same masking: version, dates, the plan folder); each result is compared
with MDBridge's. Standard library only in this process (the workers import MDATK). Writes
OUT_DIR/workflow_drift.json:

* ``reference``     the MDATK version the record is of (0.1.4.1, tag v0.1.4.1)
* ``summary``       per step type (the case group) and generated file (its name without project, step number
                    and stamp): how many cases have each status
* ``cases``         per case: ``crash`` (0.1.4.1's exception, where it has one), ``issues`` and ``fields`` (the
                    plan-time problems and the step records besides the files: label, describe, resources,
                    ports, folder, inputs, outputs, ok), and per text (``<node>/<file>``, the master and the
                    summary by path) its status, 0.1.4.1's SHA-256 (first 16 hex digits), the lines it adds
                    and drops against MDBridge's text and, for a drift, ``changes`` (below)

Statuses (texts compared after D11's program name and TERM-01's words, make_workflow_cases.d11):

* ``same``       0.1.4.1 writes what MDBridge writes, as 0.0.4.1 does
* ``converged``  0.1.4.1 writes what MDBridge writes, 0.0.4.1 something else (a fix both made)
* ``kept``       0.1.4.1 writes what 0.0.4.1 writes, MDBridge something else (MDBridge's own departure)
* ``drift``      0.1.4.1 differs from both: 0.1.x changed it, and MDBridge's text is not 0.1.4.1's
* ``new``        a text only 0.1.4.1 writes; ``gone``: a text 0.0.4.1 writes and 0.1.4.1 no longer does

A ``drift`` text that MDBridge and v0.0.4.1 both write also has ``changes``: the hunks of the change from
v0.0.4.1's text to 0.1.4.1's, and how many of them MDBridge's text already has (all their added lines present,
none of their dropped lines left). A text whose hunks are all held differs from 0.1.4.1 only by MDBridge's own
departures (the program it calls, D11's names beyond make_workflow_cases.d11).

A text that MDBridge does not write (a helper MDATK writes as a Python text and MDBridge runs as an
``mdbridge`` subcommand: prep.py, cp-lib.py, helix.py ...) is ``kept`` where 0.1.4.1 writes 0.0.4.1's text and
``drift`` where it changed (its lines then counted against 0.0.4.1's text); a text only MDBridge writes is
``kept`` when 0.1.4.1 does not write it either. Only cases and items whose status is not ``same`` are listed.
The output is reproducible.
"""

from __future__ import annotations

import collections
import difflib
import glob
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
sys.dont_write_bytecode = True

import make_workflow_cases as W  # noqa: E402  (pins numpy's kernels for the workers, as there)

VERSION_0141 = "0.1.4.1"
STAMP_RE = re.compile(r"^(?:[^/]*_)?\d\d_|_\d{8}-\d{4}")  # <project>_<NN>_ and _<stamp> in file names


def sha16(text):
    return hashlib.sha256(text.encode("utf-8", "surrogateescape")).hexdigest()[:16]


def version_of(checkout):
    with open(os.path.join(checkout, "mdatk", "__init__.py"), encoding="utf-8") as fh:
        m = re.search(r'^__version__ = "([^"]+)"', fh.read(), re.MULTILINE)
    return m.group(1) if m else "?"


def recorded_cases(workflow_dir):
    """The cases of make_workflow_cases.py as its worker takes them, and MDBridge's results and texts."""
    cases, expected = [], []
    for path in sorted(glob.glob(os.path.join(workflow_dir, "cases", "*.json"))):
        group = os.path.basename(path)[:-len(".json")]
        with open(path, encoding="utf-8") as fh:
            for c in json.load(fh)["cases"]:
                c = dict(c)
                expected.append(c.pop("result"))
                c.pop("mdatk", None)
                c["group"] = group
                cases.append(c)
    return cases, expected


def mdbridge_text(workflow_dir, key, cache={}):  # noqa: B006 - a cache on purpose
    if key not in cache:
        with open(os.path.join(workflow_dir, "texts", key + ".txt"), encoding="utf-8", errors="surrogateescape",
                  newline="") as fh:
            cache[key] = fh.read()
    return cache[key]


def texts_of(result, text):
    """{<node>/<file> or path: text} of a case's step files, master and summary."""
    got = {}
    for nid, step in result["steps"].items():
        for f in step.get("files", []):
            got[f"{nid}/{f['name']}"] = text(f["text"])
    w = result["write"]
    for rel in (w["master"], w["summary"]):
        if rel:
            got[rel] = text(w["written"][rel]["text"])
    return got


def status(new, old, mdb):
    if new == mdb:
        return "same" if old == mdb else "converged"
    return "kept" if new == old else "drift"


def line_counts(new, mdb):
    added = dropped = 0
    for line in difflib.unified_diff(mdb.splitlines(), new.splitlines(), lineterm="", n=0):
        if line.startswith("+") and not line.startswith("+++"):
            added += 1
        elif line.startswith("-") and not line.startswith("---"):
            dropped += 1
    return [added, dropped]


def changes(old, new, mdb):
    """[hunks, hunks MDBridge has] of the change from v0.0.4.1's text to 0.1.4.1's: a hunk MDBridge has adds lines
    that are all lines of MDBridge's text and drops none that MDBridge's text still has (MDBridge's own
    departures elsewhere in the text do not count)."""
    hunks, plus, minus = [], [], []
    for line in difflib.unified_diff(old.splitlines(), new.splitlines(), lineterm="", n=0):
        if line.startswith("@@"):
            hunks.append((plus, minus))
            plus, minus = [], []
        elif line.startswith("+") and not line.startswith("+++"):
            plus.append(line[1:])
        elif line.startswith("-") and not line.startswith("---"):
            minus.append(line[1:])
    hunks = hunks[1:] + [(plus, minus)] if hunks else []
    have = set(mdb.splitlines())
    held = sum(1 for p, m in hunks if all(x in have for x in p) and not any(x in have for x in m if x.strip() and x not in p))
    return [len(hunks), held]


def file_kind(key):
    name = key.rsplit("/", 1)[-1]
    return STAMP_RE.sub("", name) if "/" in key else "(" + STAMP_RE.sub("", name) + ")"


FIELDS = ("label", "ok", "describe", "resources", "ports", "folder", "inputs", "outputs", "forced", "exception")


def compare(c, mdb, old, new, mdb_text, old_text, new_text):
    out = {"name": c["name"], "group": c["group"]}
    if c["group"] == "graph":
        if new != mdb:
            out["graph"] = "kept" if new == old else "drift"
        return out
    if "crash" in new:
        out["crash"] = new["crash"]
        if "crash" in old:
            out["crash_0041"] = old["crash"]
        return out
    if "crash" in old:
        out["crash_0041"] = old["crash"]
        old = None

    def issues(res):
        return [[n, level, W.d11(m), keys] for n, level, m, keys in res["issues"]]

    new_issues = issues(new)
    s = status(new_issues, issues(old) if old else None, mdb["issues"])
    if s != "same":
        out["issues"] = {"status": s, "mdatk_0141": new_issues}
    fields = {}
    for nid in sorted(set(mdb["steps"]) | set(new["steps"])):
        a, b = mdb["steps"].get(nid, {}), new["steps"].get(nid, {})
        o = old["steps"].get(nid, {}) if old else {}
        for k in FIELDS:
            va, vb = W.d11(json.dumps(a.get(k), sort_keys=True)), W.d11(json.dumps(b.get(k), sort_keys=True))
            if va != vb:
                fields[f"{nid}.{k}"] = status(vb, W.d11(json.dumps(o.get(k), sort_keys=True)) if old else None, va)
    if fields:
        out["fields"] = fields
    a = texts_of(mdb, mdb_text)
    b = {k: W.d11(v) for k, v in texts_of(new, new_text).items()}
    o = {k: W.d11(v) for k, v in texts_of(old, old_text).items()} if old else {}
    items = {}
    for key in sorted(set(a) | set(b) | set(o)):
        s = status(b.get(key), o.get(key), a.get(key))
        if s == "drift" and key not in a:
            s = "new" if key not in o else s
            s = "gone" if key not in b else s
        if s == "same":
            continue
        item = {"status": s}
        if key in b:
            base = a.get(key, o.get(key, ""))
            item.update({"mdatk_0141": sha16(b[key]), "lines": line_counts(b[key], base)})
            if s == "drift" and key in a and key in o:
                item["changes"] = changes(o[key], b[key], a[key])
        items[key] = item
    if items:
        out["texts"] = items
    skipped_new = {k: W.d11(v) for k, v in new["write"]["skipped"].items()}
    if skipped_new != mdb["write"]["skipped"]:
        out["skipped"] = skipped_new
    return out


def run_worker(checkout, cases_file, out_file, data_dir):
    subprocess.run([sys.executable, "-I", "-B", os.path.join(HERE, "make_workflow_cases.py"), "--worker", "mdatk",
                    checkout, cases_file, out_file, data_dir], check=True)
    with open(out_file, encoding="utf-8") as fh:
        return json.load(fh)


def main(argv):
    if len(argv) != 4:
        print(__doc__.split("\n\n")[1], file=sys.stderr)
        return 2
    mdatk, mdatk_0141, workflow_dir, out = (os.path.abspath(a) for a in argv)
    if version_of(mdatk_0141) != VERSION_0141:
        sys.exit(f"{mdatk_0141} is MDATK {version_of(mdatk_0141)}, not {VERSION_0141}")
    cases, expected = recorded_cases(workflow_dir)
    tmp = tempfile.mkdtemp(prefix="drift-cases-")
    try:
        cases_file = os.path.join(tmp, "cases.json")
        with open(cases_file, "w", encoding="utf-8") as fh:
            json.dump(cases, fh)
        data_dir = os.path.dirname(workflow_dir)
        old = run_worker(mdatk, cases_file, os.path.join(tmp, "old.json"), data_dir)
        new = run_worker(mdatk_0141, cases_file, os.path.join(tmp, "new.json"), data_dir)
    finally:
        for name in ("cases.json", "old.json", "new.json"):
            if os.path.exists(os.path.join(tmp, name)):
                os.remove(os.path.join(tmp, name))
        os.rmdir(tmp)
    records = []
    summary = collections.defaultdict(lambda: collections.defaultdict(collections.Counter))
    for c, mdb, o, n in zip(cases, expected, old["results"], new["results"]):
        rec = compare(c, mdb, o, n, lambda k: mdbridge_text(workflow_dir, k), old["texts"].__getitem__,
                      new["texts"].__getitem__)
        g = summary[c["group"]]
        g["(cases)"]["all"] += 1
        if "crash" in rec:
            g["(cases)"]["crash"] += 1
        if "graph" in rec:
            g["(cases)"]["graph " + rec["graph"]] += 1
        if "issues" in rec:
            g["(issues)"][rec["issues"]["status"]] += 1
        for key, item in rec.get("texts", {}).items():
            g[file_kind(key)][item["status"]] += 1
        for key, s in rec.get("fields", {}).items():
            g["(step " + key.split(".", 1)[1] + ")"][s] += 1
        if len(rec) > 2:
            records.append(rec)
    doc = {"how": "MDATK v0.0.4.1 and 0.1.4.1 on the recorded workflow cases (tests/data/workflow) against MDBridge's "
                  "expected results; tests/parity/make_drift_cases.py",
           "reference": f"MDATK {VERSION_0141} (tag v{VERSION_0141})",
           "statuses": {"converged": "0.1.4.1 as MDBridge, 0.0.4.1 differs", "kept": "0.1.4.1 as 0.0.4.1, MDBridge "
                        "differs", "drift": "0.1.4.1 differs from both", "new": "only 0.1.4.1 writes it",
                        "gone": "0.0.4.1 writes it, 0.1.4.1 does not"},
           "summary": {g: {k: dict(sorted(v.items())) for k, v in sorted(kinds.items())}
                       for g, kinds in sorted(summary.items())},
           "cases": records}
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "workflow_drift.json"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write("{\n")
        for k in ("how", "reference", "statuses", "summary"):
            fh.write(f"{json.dumps(k)}: {json.dumps(doc[k], ensure_ascii=False)},\n")
        fh.write('"cases": [\n')
        fh.write(",\n".join(json.dumps(r, ensure_ascii=False, separators=(",", ":")) for r in records))
        fh.write("\n]}\n")
    print(f"{len(cases)} cases, {len(records)} with differences -> {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
