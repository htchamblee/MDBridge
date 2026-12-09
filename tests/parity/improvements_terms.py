"""MDBridge's terminology and key names, applied to MDATK's outputs on the test side (docs/DIFFERENCES.md
TERM-01, TERM-02; owner decision 8 of docs/specs/m7-plan.md section 7, "Later answers", and the owner's
later decision on `step_folders`).

TERM-01  every text a person reads says "directory" / "directories" / "subdirectory" where MDATK says
         "folder" / "folders" / "sub-folder" (labels, tooltips, messages, help, comments in project
         files and scripts, summaries): directory_terms(text). Names stay as they are: keys and file
         names (`step_folders` as MDATK writes it, a log entry's `folder = ...`, `"folder":` in JSON),
         placeholders (`{folder}`), keys and variables (`folder = ...`), identifiers and paths (`ctx.folder`, `runs/folder`, `folder.cif`,
         `no-step-folders`), quoted names ('folder'). The articles need no change ("a folder" -> "a
         directory": both words start with a consonant sound).
TERM-02  the project file's `[workflow] step_folders` is written `step_dirs`, and a step's later-MDATK key
         `folder_tag` is written `dir_tag`; reading accepts both names (the MDATK name is an alias; a table
         with both uses the new one and warns: core::projectFromPlain). apply_mdatk() patches MDATK's
         config (_to_plain writes the new names, _from_plain reads both) and projectfile.config_doc
         (the comments of the new paths, every comment in directory terms), so that the generators that
         record MDATK's project files and plain data record MDBridge's. rename_keys() / rename_key_lines()
         do the same to data recorded without the patch (MDATK 0.1.1's files).

TERM-03  the comments of project files and parameter logs name MDBridge where MDBridge does the work and
         its commands instead of MDATK's (mdbridge_names: "see 'mdbridge workflow tools'", "Edit with care;
         MDBridge rewrites this", "generated scripts that MDBridge ran", "Per-run parameter log of MDBridge");
         names of the format stay (format = "mdatk-project", "MDATK project file", the "mdatk" chart
         style; MDATK's version stamp mdatk_version became MDBridge's mdbridge_version with D17, PRJ-16), and so do the comments of the keys only a later MDATK uses (parallel,
         adopted: what MDATK does with them). The step types' texts: improvements_workflow.SCHEMA_TEXTS.

directory_terms is the only rule for TERM-01: each generator applies it to the texts it records that
MDBridge writes or shows (C++ side: the same words in the sources, checked by the tests that compare
with these files).
"""

from __future__ import annotations

import contextlib
import logging
import re

# a word "folder" / "folders" (optionally "sub-folder" / "subfolder") that is not part of a name: no
# letter, digit, '_', '.', '/', '\\', '$' or '-' next to it ("a/folder", "ctx.folder", "no-step-folders"),
# no '{' before it ("{folder}"), no '.' + name character after it ("folder.cif"); a '.' ending a sentence
# is fine, and so is a '}' after it ("${RNAMAKE:?set RNAMAKE to the RNAMake folder}")
_WORD = re.compile(r"(?<![A-Za-z0-9_.{/\\$-])(?P<sub>[Ss]ub-?|SUB-?)?(?P<w>[Ff]older|FOLDER)(?P<s>[sS])?"
                   r"(?![A-Za-z0-9_/\\$-])(?!\.[A-Za-z0-9_])")
_QUOTES = "\"'`"


def _replacement(m: re.Match) -> str:
    word, plural, sub = m.group("w"), m.group("s"), m.group("sub")
    upper = word.isupper()
    new = ("DIRECTORIES" if upper else "directories") if plural else ("DIRECTORY" if upper else "directory")
    if sub:
        return ("SUB" if upper else sub[0] + "ub") + new
    return new[0].upper() + new[1:] if word[0] == "F" else new


def directory_terms(text: str) -> str:
    """TERM-01: `text` with "folder" words in prose said in directory terms; names left alone."""
    if "older" not in text and "OLDER" not in text:
        return text

    def replace(m: re.Match) -> str:
        start, end = m.start(), m.end()
        before = text[start - 1] if start > 0 else ""
        after = text[end] if end < len(text) else ""
        if before and before in _QUOTES and after == before:  # a quoted name: 'folder', "folder"
            return m.group(0)
        if re.match(r"[ \t]*=(?!=)", text[end:]):  # a key or a variable: folder = ..., { folder = ctx.folder }
            return m.group(0)
        return _replacement(m)

    return _WORD.sub(replace, text)


# TERM-03: MDATK's comment texts and MDBridge's (whole phrases, so that nothing else changes)
MDBRIDGE_NAMES = (
    ("(see 'mdatk list')", "(see 'mdbridge list')"),
    ("(see 'mdatk workflow tools')", "(see 'mdbridge workflow tools')"),
    ("Edit with care; MDATK rewrites this", "Edit with care; MDBridge rewrites this"),
    ("generated scripts that MDATK ran", "generated scripts that MDBridge ran"),
    ("generated script that MDATK ran", "generated script that MDBridge ran"),
    ("Per-run parameter log of MDATK;", "Per-run parameter log of MDBridge;"),
)


def mdbridge_names(text: str) -> str:
    """TERM-03: `text` with MDBRIDGE_NAMES' phrases in MDBridge's words."""
    for old, new in MDBRIDGE_NAMES:
        text = text.replace(old, new)
    return text


def comment_terms(text: str) -> str:
    """TERM-01 and TERM-03: a comment as MDBridge writes it."""
    return mdbridge_names(directory_terms(text))


def terms_deep(value):
    """directory_terms on every string of a JSON-like value (keys unchanged)."""
    if isinstance(value, str):
        return directory_terms(value)
    if isinstance(value, list):
        return [terms_deep(v) for v in value]
    if isinstance(value, tuple):
        return tuple(terms_deep(v) for v in value)
    if isinstance(value, dict):
        return {k: terms_deep(v) for k, v in value.items()}
    return value


# ---------------------------------------------------------------------------------------------
# TERM-02: the renamed keys

WORKFLOW_KEYS = {"step_folders": "step_dirs"}  # WorkflowParams
NODE_KEYS = {"folder_tag": "dir_tag"}  # PlanNode (MDATK 0.1.x), nodes and scratch
RENAMED = {**WORKFLOW_KEYS, **NODE_KEYS}
OLD_NAME = {new: old for old, new in RENAMED.items()}


def _renamed_table(table: dict, names: dict) -> dict:
    return {names.get(k, k): v for k, v in table.items()}


def rename_keys(plain):
    """A project's plain data (to_dict of MDATK, or a table read from its file) with TERM-02's names: the
    workflow table's step_folders and its nodes' / scratch steps' folder_tag, in place of order."""
    if not isinstance(plain, dict):
        return plain
    out = dict(plain)
    workflow = out.get("workflow")
    if isinstance(workflow, dict):
        workflow = _renamed_table(workflow, WORKFLOW_KEYS)
        for key in ("nodes", "scratch"):
            if isinstance(workflow.get(key), list):
                workflow[key] = [_renamed_table(n, NODE_KEYS) if isinstance(n, dict) else n for n in workflow[key]]
        out["workflow"] = workflow
    return out


_KEY_LINE = re.compile(r"^(step_folders|folder_tag)(?= = )", re.M)


def rename_key_lines(text: str) -> str:
    """A project file's text (as MDATK writes it) with TERM-02's names: the lines `step_folders = ...` and
    `folder_tag = ...` (MDATK writes both only in their tables) and their comments in directory terms."""
    return _KEY_LINE.sub(lambda m: RENAMED[m.group(1)], text)


def project_text_terms(text: str) -> str:
    """A project file's text as MDBridge writes it from MDATK's: TERM-02's key names, and TERM-01 / TERM-03 in
    its comments (only the comment lines: values are the user's; the phrases TERM-03 changes are not wrapped
    differently)."""
    text = rename_key_lines(text)
    lines = text.split("\n")
    in_multiline = False
    for i, line in enumerate(lines):
        if not in_multiline and line.lstrip().startswith("#"):
            lines[i] = comment_terms(line)
        # a multi-line string value (notes = """...): its lines are values, not comments
        if line.count('"""') % 2 == 1 or line.count("'''") % 2 == 1:
            in_multiline = not in_multiline
    return "\n".join(lines)


_applied = set()
log = logging.getLogger("mdatk.config")
_enabled = [True]  # False inside raw(): MDATK's own behaviour, for inputs that MDATK writes


@contextlib.contextmanager
def raw():
    """apply_mdatk()'s patches switched off: MDATK writes and reads as it does itself (the input files a
    generator has MDATK write in its improved pass)."""
    _enabled[0] = False
    try:
        yield
    finally:
        _enabled[0] = True
_LOCATION = re.compile(r"(\bworkflow)\.step_folders\b|(\bworkflow\.(?:nodes|scratch)\[\d+\])\.folder_tag\b")


def renamed_location(message: str) -> str:
    """A message's location with TERM-02's names ("project.workflow.step_dirs: expected ...")."""
    return _LOCATION.sub(lambda m: f"{m.group(1)}.step_dirs" if m.group(1) else f"{m.group(2)}.dir_tag", message)


def _drop_duplicates(value: dict, names: dict, where: str) -> dict:
    """core::projectFromPlain: a table with both a key and its MDATK name uses the new key, with a warning."""
    out = dict(value)
    for old, new in names.items():
        if old in out and new in out:
            log.warning("%s: both %r and %r given; %r is used", where, new, old, new)
            out.pop(old)
    return out


def _without_duplicates(project: dict) -> dict:
    out = dict(project)
    workflow = out.get("workflow")
    if isinstance(workflow, dict):
        workflow = _drop_duplicates(workflow, WORKFLOW_KEYS, "project.workflow")
        for key in ("nodes", "scratch"):
            if isinstance(workflow.get(key), list):
                workflow[key] = [_drop_duplicates(n, NODE_KEYS, f"project.workflow.{key}[{i}]") if isinstance(n, dict)
                                 else n for i, n in enumerate(workflow[key])]
        out["workflow"] = workflow
    return out


def apply_mdatk():
    """TERM-01 / TERM-02 in MDATK's parameter model and project file writer (idempotent; after
    improvements_core_io.apply_project where both apply): the plain data (_to_plain, to_dict, the project
    file) has step_dirs / dir_tag, reading takes both names (config._ALIASES; a table with both uses the
    new one, with a warning), config_doc gives the comments of the new paths, every comment in directory
    terms. Works for MDATK 0.0.4.1 and 0.1.x (whose PlanNode has folder_tag). Applies D17's mdbridge_version
    too (improvements_stamp.apply_mdatk), which is MDBridge's wherever its key names are."""
    from mdatk import config, projectfile

    if "config" not in _applied:
        _applied.add("config")
        for old, new in WORKFLOW_KEYS.items():
            config._ALIASES[("WorkflowParams", new)] = old
        for old, new in NODE_KEYS.items():
            config._ALIASES[("PlanNode", new)] = old
        original_to_plain = config._to_plain

        def _to_plain(obj):
            out = original_to_plain(obj)
            name = type(obj).__name__
            if not isinstance(out, dict) or not _enabled[0]:
                return out
            if name == "Project":
                return rename_keys(out)
            if name == "WorkflowParams":
                return rename_keys({"workflow": out})["workflow"]
            if name == "PlanNode":
                return _renamed_table(out, NODE_KEYS)
            return out

        config._to_plain = _to_plain
        config.Project.to_dict = lambda self: config._to_plain(self)
        original_from_plain = config._from_plain

        def _from_plain(tp, value, where, *unknown):  # MDATK 0.1.4 passes `unknown` (keys it keeps) on
            if getattr(tp, "__name__", "") != "Project" or not isinstance(value, dict) or not _enabled[0]:
                return original_from_plain(tp, value, where, *unknown)
            try:
                return original_from_plain(tp, _without_duplicates(value), where, *unknown)
            except ValueError as exc:  # its location by the key's name (core::projectFromPlain)
                renamed = renamed_location(str(exc))
                if renamed == str(exc):
                    raise
                raise ValueError(renamed) from None

        config._from_plain = _from_plain
    if "projectfile" not in _applied:
        _applied.add("projectfile")
        original_doc = projectfile.config_doc

        def config_doc(path, stack=()):
            if not _enabled[0]:
                return original_doc(path, stack)
            path = tuple(path)
            if path and path[0] == "workflow" and path[-1] in OLD_NAME:
                path = path[:-1] + (OLD_NAME[path[-1]],)
            text = original_doc(path, stack)
            return comment_terms(text) if isinstance(text, str) else text

        projectfile.config_doc = config_doc
        for name in ("_META_DOCS", "_LOG_DOCS"):  # the step log entries' comments ("Working folder of the command.")
            if hasattr(projectfile, name):
                original = getattr(projectfile, name)
                setattr(projectfile, name, _Docs(original, {k: comment_terms(v) if isinstance(v, str) else v
                                                            for k, v in original.items()}))
        original_text = projectfile.project_text

        def project_text(*args, **kwargs):  # TERM-03: the header ("Edit with care; MDBridge rewrites this")
            text = original_text(*args, **kwargs)
            return _header_terms(text) if _enabled[0] else text

        projectfile.project_text = project_text
        original_log = projectfile.write_params_log

        def write_params_log(path, *args, **kwargs):  # TERM-03: "Per-run parameter log of MDBridge; ..."
            original_log(path, *args, **kwargs)
            if _enabled[0]:
                with open(path, encoding="utf-8") as fh:
                    text = fh.read()
                with open(path, "w", encoding="utf-8") as fh:
                    fh.write(_header_terms(text))

        projectfile.write_params_log = write_params_log
    import improvements_stamp  # D17 (PRJ-16): the mdbridge_version of the files MDBridge writes

    improvements_stamp.apply_mdatk()


def _header_terms(text: str) -> str:
    """TERM-03 in the comment lines of a file MDATK's writer made with the other patches applied."""
    return "\n".join(mdbridge_names(line) if line.lstrip().startswith("#") else line for line in text.split("\n"))


class _Docs(dict):
    """A table of comments in directory terms, MDATK's own inside raw()."""

    def __init__(self, original, terms):
        super().__init__(terms)
        self._original = original

    def get(self, key, default=None):
        return dict.get(self, key, default) if _enabled[0] else self._original.get(key, default)

    def __getitem__(self, key):
        return dict.__getitem__(self, key) if _enabled[0] else self._original[key]

    def __contains__(self, key):
        return dict.__contains__(self, key)
