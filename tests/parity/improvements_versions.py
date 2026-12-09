"""D3 of milestone 9 (docs/DIFFERENCES.md PRJ-15) on the test side: the mdatk_version of a project file or a
parameter log MDBridge writes is the lowest MDATK version that has every key the file uses, and a later version the
file had stays (MDATK 0.1.2's projectfile.saved_version).

LATER_KEYS is src/core/key_versions.cpp's table (check_cpp() compares them; regenerate_all.py runs it on the
checkout before the generators). apply_mdatk() makes MDATK's projectfile.project_text and write_params_log write
that version where they write a project file MDBridge would write (improvements_terms.apply_mdatk() calls it; off
inside improvements_terms.raw(), for the files MDATK writes as inputs): the version MDATK wrote (its __version__, or
the later version a generator keeps, PRJ-09) raised to what the keys need.
"""

from __future__ import annotations

import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
REFERENCE = "0.0.4.1"

# (key, version, MDATK's name, source): src/core/key_versions.cpp kKeyVersions, in its order
LATER_KEYS = [
    ("workflow.step_dirs", "0.0.4.1", "step_folders", "v0.0.4.1 config.py WorkflowParams; TERM-02"),
    ("workflow.supersede_runs", "0.0.12", "", "CHANGELOG 0.0.12, *Move completed runs aside* (workflow.supersede_runs); PRJ-09"),
    ("workflow.parallel", "0.0.7", "", "CHANGELOG 0.0.7, workflow.parallel, default 1; PRJ-09"),
    ("workflow.cpu_cores", "0.0.12", "", "CHANGELOG 0.0.12, two budgets instead of Parallel (workflow.cpu_cores); PRJ-09"),
    ("workflow.gpus", "0.0.12", "", "CHANGELOG 0.0.12, two budgets instead of Parallel (workflow.gpus); PRJ-09"),
    ("workflow.last_node", "0.0.13", "", "CHANGELOG 0.0.13, [workflow] last_node; PRJ-09"),
    ("workflow.user_step_dirs", "", "", "MDBridge's own (US-02)"),
    ("workflow.cluster_mode", "", "", "MDBridge's own (WG-31)"),
    ("workflow.nodes.adopted", "0.0.10", "", "CHANGELOG 0.0.10, *Use this run* (adopted); PRJ-09"),
    ("workflow.nodes.dir_tag", "0.0.13", "folder_tag", "CHANGELOG 0.0.13, folder_tag of a [[workflow.nodes]] entry; PRJ-09, TERM-02"),
    ("workflow.scratch.adopted", "0.0.10", "", "CHANGELOG 0.0.10, *Use this run* (adopted); PRJ-09"),
    ("workflow.scratch.dir_tag", "0.0.13", "folder_tag", "CHANGELOG 0.0.13, folder_tag of a step; PRJ-09, TERM-02"),
    ("amber-build:drop_virtual", "0.0.12", "", "CHANGELOG 0.0.12, Amber build: *Remove Rosetta virtual residues (VRT/XXX)*; WG-29"),
    ("amber-build:pbradii", "0.1.4", "", "CHANGELOG 0.1.4, *GB radii (PBRadii)*; WG-37"),
    ("input-file:kind=dcd", "0.1.4", "", "CHANGELOG 0.1.4, new file kind dcd; WG-39"),
    ("input-file:kind=state", "0.1.4", "", "CHANGELOG 0.1.4, new file kind state; WG-39"),
    ("amber-md:waiting_exit", "0.0.13", "", "CHANGELOG 0.0.13, Amber MD: *While the separate script has not finished*; WG-44"),
    ("amber-md:conda_separate", "0.0.13", "", "CHANGELOG 0.0.13, *Conda in the separate script on a cluster too*; WG-45"),
    ("amber-md:stages.separate", "0.0.13", "", "CHANGELOG 0.0.13, stage option *Run in the separate script*; WG-42"),
    ("amber-md:stages.export", "0.0.13", "", "CHANGELOG 0.0.13, stage option *Pass the trajectory on*; WG-42"),
    ("amber-md:stages.dry", "0.0.13", "", "CHANGELOG 0.0.13, stage option *Dry trajectory label*; WG-42"),
    ("amber-md:stages.dry_pdb", "0.0.13", "", "CHANGELOG 0.0.13, stage option *Dry PDB of its last frame*; WG-42"),
    ("gromacs:waiting_exit", "0.0.13", "", "CHANGELOG 0.0.13, GROMACS: *While the separate script has not finished*; WG-44"),
    ("gromacs:conda_separate", "0.0.13", "", "CHANGELOG 0.0.13, *Conda in the separate script on a cluster too*; WG-45"),
]
_VERSION = {key: version for key, version, _name, _source in LATER_KEYS}


def version_parts(text):
    """core key_versions.cpp versionParts: per '.'-separated part its leading number (-1: none) and the rest; []
    when the text starts with no number."""
    out = []
    for part in str(text).split("."):
        m = re.match(r"[0-9]{0,15}", part)
        digits = m.group(0)
        number = int(digits) if digits else -1
        if not out and number < 0:
            return []
        out.append((number, part[len(digits):]))
    return out


def later(version, than):
    """core::laterMdatkVersion."""
    a, b = version_parts(version), version_parts(than)
    return bool(a) and bool(b) and a > b


def required_version(plain):
    """core::requiredMdatkVersion of a project's plain data (MDBridge's key names, TERM-02)."""
    best = [REFERENCE]

    def key(name):
        version = _VERSION.get(name)
        if version and later(version, best[0]):
            best[0] = version

    def any_(value, path):
        if isinstance(value, dict):
            table(value, path)
        elif isinstance(value, (list, tuple)):
            for item in value:
                any_(item, path)

    def setting(name, value):
        key(name)
        if isinstance(value, str):
            key(f"{name}={value}")

    def nodes(value, path):
        if not isinstance(value, (list, tuple)):
            any_(value, path)
            return
        for node in value:
            if not isinstance(node, dict):
                continue
            tool = node.get("tool")
            tool = tool if isinstance(tool, str) else ""
            for name, item in node.items():
                at = f"{path}.{name}"
                key(at)
                if name == "settings":
                    if isinstance(item, dict) and tool:
                        for k, v in item.items():
                            setting(f"{tool}:{k}", v)
                            if isinstance(v, (list, tuple)):
                                for record in v:
                                    if isinstance(record, dict):
                                        for f, e in record.items():
                                            setting(f"{tool}:{k}.{f}", e)
                else:
                    any_(item, at)

    def table(value, path):
        for name, item in value.items():
            at = f"{path}.{name}" if path else str(name)
            key(at)
            if at in ("workflow.nodes", "workflow.scratch"):
                nodes(item, at)
            else:
                any_(item, at)

    if isinstance(plain, dict):
        table(plain, "")
    return best[0]


def saved_version(plain, had):
    """core::writtenMdatkVersion: the version the keys need, or the file's own when that is later."""
    required = required_version(plain)
    return had if later(had, required) else required


_LINE = re.compile(r'^mdatk_version = "([^"\n]*)"$', re.M)


def with_saved_version(text, plain):
    """The text of a project file or parameter log with its (first) mdatk_version line as MDBridge writes it."""
    m = _LINE.search(text)
    if not m:
        return text
    version = saved_version(plain, m.group(1))
    return text[:m.start(1)] + version + text[m.end(1):]


_applied = set()


def apply_mdatk():
    """projectfile.project_text and write_params_log write MDBridge's mdatk_version (idempotent; the plain data is
    config._to_plain's, so after improvements_terms' TERM-02 names when both apply)."""
    if "projectfile" in _applied:
        return
    _applied.add("projectfile")
    from mdatk import config, projectfile

    import improvements_terms

    original_text = projectfile.project_text

    def project_text(project, *args, **kwargs):
        text = original_text(project, *args, **kwargs)
        if not improvements_terms._enabled[0]:
            return text
        return with_saved_version(text, config._to_plain(project))

    projectfile.project_text = project_text
    original_log = projectfile.write_params_log

    def write_params_log(path, project, *args, **kwargs):
        original_log(path, project, *args, **kwargs)
        if not improvements_terms._enabled[0]:
            return
        with open(path, encoding="utf-8") as fh:
            text = fh.read()
        new = with_saved_version(text, config._to_plain(project))
        if new != text:
            with open(path, "w", encoding="utf-8") as fh:
                fh.write(new)

    projectfile.write_params_log = write_params_log


_CPP_ENTRY = re.compile(r'KeyVersion\{\s*"([^"]*)"\s*,\s*"([^"]*)"\s*,\s*"([^"]*)"\s*,\s*((?:"(?:[^"\\]|\\.)*"\s*)+)\}')


def cpp_table(root=None):
    """[(key, version, MDATK's name, source)] of src/core/key_versions.cpp under root (default: this checkout)."""
    path = os.path.join(root or ROOT, "src", "core", "key_versions.cpp")
    with open(path, encoding="utf-8") as fh:
        text = fh.read()
    out = []
    for m in _CPP_ENTRY.finditer(text):
        source = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(4)))
        out.append((m.group(1), m.group(2), m.group(3), source))
    return out


def check_cpp(root=None):
    """Raise when LATER_KEYS and the C++ table differ. Skipped where the sources are absent (regenerate_all.py's
    fresh tree has none; it runs this on the checkout)."""
    path = os.path.join(root or ROOT, "src", "core", "key_versions.cpp")
    if not os.path.isfile(path):
        return
    cpp = cpp_table(root)
    if cpp != LATER_KEYS:
        diff = [f"  C++ {c!r}\n  py  {p!r}" for c, p in zip(cpp, LATER_KEYS) if c != p]
        raise RuntimeError("tests/parity/improvements_versions.py LATER_KEYS and src/core/key_versions.cpp differ "
                           f"({len(cpp)} and {len(LATER_KEYS)} entries):\n" + "\n".join(diff[:5]))
