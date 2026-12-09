#!/usr/bin/env python3
"""The keys an MDATK version writes into a project file and a parameter log (owner decision D3 of milestone 9).

    python3 -I -B tests/parity/make_key_sets.py MDATK_CHECKOUT OUT_FILE

MDATK_CHECKOUT is the MDATK release to record (regenerate_all.py runs it on v0.0.4.1, 0.1.1 and 0.1.4.1); nothing
is written into it and nothing of MDBridge is patched in: the keys are MDATK's own, under MDATK's names. Writes
OUT_FILE (JSON):

* ``mdatk_version``  mdatk.__version__
* ``project``        the entries about the file in a project file (projectfile.project_text of a new project:
                     its top-level keys that are no field of the model)
* ``params_log``     the top-level keys of a parameter log (projectfile.write_params_log)
* ``model``          the path of every field of the parameter model (config.Project, depth first in declaration
                     order; list items left out), as a project file names it
* ``steps``          per step type (registry.TOOLS, in registration order) the keys of its settings: each
                     option of a plain section, and for a repeated section its key and ``<section>.<option>``
                     for each option of its records
* ``choices``        per step type the values a choice or radio setting takes (Option.choices), by the key of
                     ``steps``: a value a later release added makes a file that MDATK reads differently

MDBridge's table of the keys it writes that MDATK v0.0.4.1 lacks (src/core/key_versions.cpp) is checked against
these records by tests/core/test_key_versions.cpp: every key MDBridge writes is in v0.0.4.1's record or in the
table, and each table entry's version agrees with the records of 0.1.1 and 0.1.4.1. The output is reproducible.
"""

from __future__ import annotations

import dataclasses
import json
import os
import sys
import tempfile
import tomllib
import typing

if len(sys.argv) != 3:
    sys.exit("usage: python3 -I -B tests/parity/make_key_sets.py MDATK_CHECKOUT OUT_FILE")
MDATK, OUT = (os.path.abspath(a) for a in sys.argv[1:3])
sys.dont_write_bytecode = True
sys.path.insert(0, MDATK)

import mdatk  # noqa: E402
from mdatk import config as C  # noqa: E402
from mdatk import projectfile as PF  # noqa: E402
from mdatk.workflows import registry  # noqa: E402


def unwrap(tp):
    """The dataclass inside Optional[...] / List[...] (else the type itself)."""
    while True:
        origin, args = typing.get_origin(tp), typing.get_args(tp)
        if origin is typing.Union:
            tp = [a for a in args if a is not type(None)][0]
        elif origin in (list, typing.List) and args:
            tp = args[0]
        else:
            return tp


def model_paths(cls, prefix=()):
    hints = typing.get_type_hints(cls)
    for f in dataclasses.fields(cls):
        path = prefix + (f.name,)
        yield ".".join(path)
        sub = unwrap(hints[f.name])
        if dataclasses.is_dataclass(sub):
            yield from model_paths(sub, path)


def step_keys(tool):
    keys = []
    for section in tool.sections:
        if section.repeat:
            keys.append(section.key)
            keys.extend(f"{section.key}.{opt.key}" for opt in section.options)
        else:
            keys.extend(opt.key for opt in section.options)
    return keys


def step_choices(tool):
    out = {}
    for section in tool.sections:
        for opt in section.options:
            if opt.kind in ("choice", "radio"):
                key = f"{section.key}.{opt.key}" if section.repeat else opt.key
                out[key] = [str(c[0]) for c in opt.choices]
    return out


def main():
    fields = [f.name for f in dataclasses.fields(C.Project)]
    project = C.Project()
    meta = [k for k in tomllib.loads(PF.project_text(project)) if k not in fields]
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "params_log.toml")
        PF.write_params_log(path, project, {})
        with open(path, "rb") as fh:
            params_log = list(tomllib.load(fh))
    out = {
        "how": "tests/parity/make_key_sets.py: the keys this MDATK writes (its own names; nothing of MDBridge applied)",
        "mdatk_version": mdatk.__version__,
        "project": meta,
        "params_log": params_log,
        "model": list(model_paths(C.Project)),
        "steps": {name: step_keys(tool) for name, tool in registry.TOOLS.items()},
        "choices": {name: step_choices(tool) for name, tool in registry.TOOLS.items()},
    }
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(out, fh, indent=1, ensure_ascii=False)
        fh.write("\n")


if __name__ == "__main__":
    main()
