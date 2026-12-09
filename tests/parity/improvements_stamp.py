"""D17 of milestone 9 (docs/DIFFERENCES.md PRJ-16) on the test side: every file MDBridge writes with a version
stamp records `mdbridge_version`, the MDBridge version that wrote it, where MDATK records its `mdatk_version`
(the entry's comment: "MDBridge version that wrote this file.").

apply_mdatk() makes MDATK's projectfile.project_text and write_params_log write that stamp where they write a
project file or parameter log MDBridge would write (improvements_terms.apply_mdatk() calls it; off inside
improvements_terms.raw(), for the files MDATK writes as inputs, which keep MDATK's mdatk_version), and makes
projectfile.read and Project.from_dict take mdbridge_version as an entry about the file, as MDBridge reads it
(no unknown setting; improvements_core_io.apply_project's from_dict has it in its list too). MDBRIDGE_VERSION is
the version CMakeLists.txt gives MDBridge (`project(MDBridge VERSION ...)`, src/core/version.hpp.in's kVersion;
check_cpp() compares them, regenerate_all.py runs it on the checkout before the generators), so a new MDBridge
version changes it here and regenerates the files that record it. The analysis cache and the cleaning marker,
which the comparators mask (cli_parity.masked_cache_json), need nothing here.
"""

from __future__ import annotations

import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
COMMENT = "# MDBridge version that wrote this file."
MDBRIDGE_VERSION = "0.1.0"


def check_cpp(root=None):
    """Raise when MDBRIDGE_VERSION is not CMakeLists.txt's project(MDBridge VERSION ...) under root (default: this
    checkout). Skipped where the file is absent (regenerate_all.py's fresh tree)."""
    path = os.path.join(root or ROOT, "CMakeLists.txt")
    if not os.path.isfile(path):
        return
    with open(path, encoding="utf-8") as fh:
        m = re.search(r"^project\(MDBridge\s[^)]*?\bVERSION\s+([0-9][0-9A-Za-z.]*)", fh.read(), re.M | re.S)
    if not m or m.group(1) != MDBRIDGE_VERSION:
        raise RuntimeError(f"tests/parity/improvements_stamp.py MDBRIDGE_VERSION {MDBRIDGE_VERSION} is not the version "
                           f"of CMakeLists.txt ({m.group(1) if m else '?'})")


# the stamp MDATK writes (its comment line, if any, and the entry), the first top-level one
_STAMP = re.compile(r'^(?:#[^\n]*\n)?mdatk_version = "[^"\n]*"$', re.M)


def with_stamp(text: str) -> str:
    """The text of a project file or parameter log with MDATK's stamp as MDBridge writes it (D17)."""
    m = _STAMP.search(text)
    if not m:
        return text
    return text[:m.start()] + f'{COMMENT}\nmdbridge_version = "{MDBRIDGE_VERSION}"' + text[m.end():]


_applied = set()


def apply_mdatk():
    """projectfile.project_text and write_params_log write mdbridge_version (idempotent)."""
    if "projectfile" in _applied:
        return
    _applied.add("projectfile")
    from mdatk import projectfile

    import improvements_terms

    original_text = projectfile.project_text

    def project_text(*args, **kwargs):
        text = original_text(*args, **kwargs)
        return with_stamp(text) if improvements_terms._enabled[0] else text

    projectfile.project_text = project_text
    original_log = projectfile.write_params_log

    def write_params_log(path, *args, **kwargs):
        original_log(path, *args, **kwargs)
        if not improvements_terms._enabled[0]:
            return
        with open(path, encoding="utf-8") as fh:
            text = fh.read()
        new = with_stamp(text)
        if new != text:
            with open(path, "w", encoding="utf-8") as fh:
                fh.write(new)

    projectfile.write_params_log = write_params_log
    original_read = projectfile.read

    def read(path, *args, **kwargs):
        data = original_read(path, *args, **kwargs)
        if isinstance(data, dict):
            data.pop("mdbridge_version", None)
        return data

    projectfile.read = read
    from mdatk import config

    original_from_dict = config.Project.from_dict.__func__

    def from_dict(cls, data, *args, **kwargs):
        if isinstance(data, dict) and "mdbridge_version" in data:
            data = {k: v for k, v in data.items() if k != "mdbridge_version"}
        return original_from_dict(cls, data, *args, **kwargs)

    config.Project.from_dict = classmethod(from_dict)
