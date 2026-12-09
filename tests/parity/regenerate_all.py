#!/usr/bin/env python3
"""Regenerate every committed reference file and compare it with the committed one, byte for byte.

    python3 tests/parity/regenerate_all.py --mdatk MDATK_CHECKOUT --out FRESH_DIR \\
        [--mdatk-latest MDATK_LATEST] [--mdatk-0141 MDATK_0141] [--python PY] [--pytest-python PY] [--gui-python PY]
        [--only STEP ...] [--list]

Runs every generator of tests/data/README.md (tests/parity/*.py and tools/gen_*.py) in the
documented order into FRESH_DIR, a new folder tree that mirrors the repository: FRESH_DIR/tests/data
for the test data, FRESH_DIR/src/core and src/io for the tables of tools/gen_*.py. The generators are
copied to FRESH_DIR/tests/parity and FRESH_DIR/tools first and run from there, so the ones that read
earlier outputs (the topology fixtures, the loader's files, demo_dry.parm7 ...) read the fresh ones,
never the committed ones. The committed public-source extracts of data/sources/ (inputs, made by
tools/extract_*.py from downloads) are copied to FRESH_DIR/data/sources: tools/gen_data_tables.py
writes src/core/include/mdbridge/core/detail/data_tables_independent.inc from them, and
tests/parity/independent_tables.py loads the same tables through it to patch MDAnalysis in the
generators that depend on them. The bundled fonts of data/fonts are copied to FRESH_DIR/data/fonts
too: the render generators give them to Matplotlib (improvements_fonts.py). Then every
committed file is compared with its fresh copy; each difference is printed with a unified-diff
excerpt (a hex excerpt for binary files). Exit status 1 on any difference, missing or unexpected
file, or generator failure.

PY (default: this interpreter) runs the generators; it needs Python 3.13 (textwrap, json's messages
and the Unicode tables depend on the version), MDAnalysis 2.11.0, numpy and scipy (MDATK's
dependencies, at the versions of the reference environment). --pytest-python (default: PY) runs
the two generators that import MDATK's tests (make_pdb_cases.py, make_cif_cases.py) and needs pytest
too. --gui-python (default: PY) runs make_gui_cases.py, which drives MDATK's GTK 3 window: PY's
packages plus PyGObject and pycairo built against the system's GTK 3 (tests/parity/requirements-gui.txt),
and Xvfb on PATH unless DISPLAY is set. MDATK_CHECKOUT is a checkout of MDATK v0.0.4.1; nothing is written into it. MDATK_LATEST is MDATK
0.1.1 (commit LATEST_COMMIT, read only), for the step that records project files a later MDATK writes
(make_mdatk_latest_projects.py); without it that step is skipped and its
files are not compared. MDATK_0141 is MDATK 0.1.4.1 (tag v0.1.4.1, commit MDATK_0141_COMMIT, read only),
the second pinned reference (owner decision D2 of milestone 9) for what v0.0.4.1 does not have, and the
source of the drift record (make_drift_cases.py) and of the edit model's cases (make_edit_model_cases.py); without it its steps are skipped and their files are not
compared, likewise. Each step names its reference (--list); a step never runs on another one. FRESH_DIR must not
exist or be empty. Standard library only.

--only runs the named steps alone (see --list), on a tree seeded with the committed files the
steps do not write; their outputs are compared. For trying out a change to one generator.

Special cases handled here (tests/data/README.md):

* make_projects.py writes time stamps: it runs with --fixed-clock, the clock of the committed run.
  The hand-made files of projects/ (no generator) are copied in, then reference.py records what
  MDATK reads from all of them (run in projects/, names relative: messages name the file).
* MDATK's logged() leaves lock files (.NAME.mdatk.toml.lock, ignored by git) next to the project
  files make_projects.py writes; they are removed before reference.py runs.
* make_project_file_golden.py writes manifest.txt (sizes that depend on the temporary folder),
  which is deleted; make_writer_vectors.py writes two files besides the six the tests use, which
  are deleted (round2_vectors.json is python/round2_vectors.json's twin, unicode_classes.json
  was folded into src/core/unicode_tables.inc).
* Expected data is MDAnalysis 2.11.0 with MDBridge's independent tables patched in
  (independent_tables.py, applied by the generators that depend on the tables); it needs only the
  copied data/sources/ and tools/gen_data_tables.py, which run first.
* gen_step_types.py writes tests/data/step-types/step_types.json besides its table; the step-type
  cases run after it. The loader cases run before the export cases (which use the loader's files),
  the topology fixtures and their dumps before everything that reads them.
* MDAnalysis caches XTC / TRR frame offsets in hidden files next to the trajectories
  (.NAME_offsets.npz / .lock); they are removed after every step and never compared.
* Version stamps: a few files record Python's full version (3.13.N) in a header; the patch number
  is masked on both sides (PATCH_STAMPED below).
* make_analysis_cases.py pins numpy's and OpenBLAS' kernels itself (generic x86-64 ones, one
  thread), which makes its output the same on most machines, though not on every CI runner (its
  RMSDs with a fit selection moved by a few ulps on one).
* rigid/rigid_cases.json, analysis/spatial_extra_cases.json and the analysis case files of
  make_analysis_cases.py but spatial_cases.json depend on the CPU's OpenBLAS / LAPACK kernels
  (MACHINE_DEPENDENT below): where their bytes differ, they are compared as JSON with numbers
  within a relative 1e-12 (an array's sha256 is ignored where its values agree).
  The JSON records of the render generators (tests/data/render/figures, charts, molecule) get
  the same comparison (MACHINE_DEPENDENT_JSON_UNDER: BLAS products of 3 x 3 rotations).
  The chem generators' files (FITTED below: fitted helices, density fits, Kabsch, the helices' 3 x 3
  products; kernels pinned by chem_common.py) get a looser comparison where their bytes differ:
  numbers within a relative 1e-6 and the decimals inside strings (PDB coordinates, notes) within one
  unit of their last printed digit.
* The pinned kernels do not give the reference machine's bits on every CI runner (KERNEL_PROBE
  below: the density fits' flips, a 3 x 3 product and LAPACK's eigh, moved by a few ulps on one).
  There, and only there, the results that follow a path through such numbers (PATH_DEPENDENT: the
  global density fits' evaluation counts, the least-squares closures of the non-Watson-Crick builds
  and of their command-line cases, the GUI cases' density fits within D10's tolerances) are compared
  for what does not depend on the path; this is printed, and every other number is compared as above.
  The GUI cases with a density fit (FITTED_TEXT, FITTED_GUI below) are compared as the GUI harness
  compares their "fitted" files.
  Everything else must match exactly.

Committed files without a generator (NOT_GENERATED: the hand-made project files, the golden
documents of tests/core/test_text.cpp and test_topology.cpp) are listed and not compared.
"""

from __future__ import annotations

import argparse
import difflib
import json
import math
import os
import re
import shutil
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DATA = "tests/data"
# MDATK 0.1.1 (main after the version commit; not tagged): --mdatk-latest, the CI checkout
LATEST_COMMIT = "1efa0ef44e9cb0d04b9c04a409919f7913f59fdb"
# MDATK 0.1.4.1 (tag v0.1.4.1): --mdatk-0141, the second pinned reference (milestone 9, D2)
MDATK_0141_COMMIT = "f3467382935056cc611578e021259cb1ef15ea6e"
# the references a step can run on: its option, and the MDATK version the checkout must be
REFERENCES = {"0.0.4.1": ("--mdatk", "0.0.4.1"), "0.1.1": ("--mdatk-latest", "0.1.1"),
              "0.1.4.1": ("--mdatk-0141", "0.1.4.1")}

# committed files no generator writes (inputs and hand-made goldens); copied where a step reads them
HANDMADE_PROJECTS = ["handwritten.mdatk.toml", "datetimes.mdatk.toml", "empty_params_log.toml",
                     "missing_log.mdatk.toml", "other_format.toml", "broken.mdatk.toml", "preset.json"]
NOT_GENERATED = (["tests/data/README.md",
                  "tests/data/text/tomlio_golden.toml",       # by hand from tomlio.dumps; repeated in test_text.cpp
                  "tests/data/topology/golden_model.json"]    # MDATK's chain numbering / Reporter events
                 + [f"{DATA}/projects/{name}" for name in HANDMADE_PROJECTS])

# files whose header records Python's full version: "3.13.N" compares as "3.13.x"
PATCH_STAMPED = {
    "src/core/case_tables.inc", "src/core/unicode_tables.inc",
    "tests/data/text/textwrap_cases.toml", "tests/data/python/json_loads_cases.json",
    "tests/data/python/posixpath_cases.json", "tests/data/python/string_repr_cases.json",
    "tests/data/project-file/golden/params_log.toml",   # MDATK records platform.python_version()
}
PATCH_RE = re.compile(rb"(?<![0-9.])3\.13\.[0-9]+(?![0-9.])")

# the tables of tools/gen_*.py
DATA_TABLES = "src/core/include/mdbridge/core/detail/data_tables_independent.inc"
TABLES = ["src/core/unicode_tables.inc", "src/core/case_tables.inc", "src/core/citation_data.inc",
          "src/core/step_types.inc", "src/core/panel_tables.inc", DATA_TABLES, "src/core/selection_tables.inc",
          "src/io/pdb_tables.inc", "src/analysis/covalent_radii.inc", "src/analysis/energy_lj_tables.inc",
          "src/render/core/mpl_colors.inc", "src/chem/helix_tables.inc", "src/chem/component_tables.inc",
          "src/chem/triplex_tables.inc", "src/chem/arna_unit_tables.inc", "src/workflow/tables.inc",
          "src/workflow/helpers"]
# tables of TABLES the generators read (with --only, copied into the fresh tree when their step does not run)
READ_TABLES = ["src/chem/arna_unit_tables.inc"]
SOURCES = "data/sources"  # committed inputs of tools/gen_data_tables.py, copied into the fresh tree
FONTS = "data/fonts"  # the bundled fonts the render generators give Matplotlib (improvements_fonts.py), copied too

# Outputs that legitimately depend on the CPU: compared byte for byte, and where the bytes differ, as
# JSON documents with the same structure, strings and case count whose numbers agree within
# FLOAT_TOLERANCE (relative, at least 1 in scale). Nothing else gets this leeway.
MACHINE_DEPENDENT = {
    # numpy computes the rotations, products and SVDs of mdatk/density.py with OpenBLAS / LAPACK,
    # whose kernels are chosen per CPU (SkylakeX on the reference machine, Haswell / Zen on runners
    # without AVX-512): results differ in the last bits (relative 2e-16 on such a runner); the C++
    # test compares them within a few 1e-15 (tests/data/README.md)
    "tests/data/rigid/rigid_cases.json",
    # kabsch and the ring SVDs of mdatk/spatial.py / stacking.py: the same OpenBLAS / LAPACK kernels
    # (the C++ test compares them within 1e-14)
    "tests/data/analysis/spatial_extra_cases.json",
    # make_analysis_cases.py pins OpenBLAS to its Nehalem kernels, one thread, and numpy's dispatch
    # to X86_V2, which makes these files the same on every machine tried locally, but not on every
    # CI runner: run 56 (45523543930) regenerated the RMSD with a fit selection of 382 / 388 atoms
    # (kabsch: BLAS products and LAPACK's SVD) 12 to 33 ulps away from the committed values
    # (relative < 1e-14), with the committed files, MDATK and the wheels unchanged since runs 50 and
    # 54 reproduced them byte for byte. Array records keep a sha256 of their values; it is ignored
    # where the values themselves agree within the tolerance (numerically_equal). With other kernels
    # (--native, OPENBLAS_CORETYPE=Haswell / Core2) these four stay within 1e-13. Not
    # spatial_cases.json: its degenerate kabsch inputs (kabsch[12]) get a different rotation from
    # other kernels, which no tolerance covers; it has always matched byte for byte when pinned.
    "tests/data/analysis/demo_dry_cases.json",
    "tests/data/analysis/demo_dry_variants.json",
    "tests/data/analysis/micro_cases.json",
    "tests/data/analysis/systems_cases.json",
    # make_molecule_geometry_cases.py pins the same kernels; its spline weights go through a small
    # BLAS matmul and its Gaussian kernels through np.exp, so a runner with other kernels may move
    # the last bits of these (the C++ test compares them within 1e-5 A)
    "tests/data/render/molecule_geometry/styles.json",
    "tests/data/render/molecule_geometry/scenes.json",
    "tests/data/render/molecule_geometry/ndimage.json",
    # make_numerics_cases.py: least_squares' and lsmr's BLAS dot products and LAPACK's SVD / QR /
    # eigenvalues (np.roots), pinned like make_analysis_cases.py; the FFT and Powell parts are exact
    "tests/data/numerics/numerics_cases.json",
}
# The JSON records of the render generators (make_figure_cases.py, make_chart_cases.py,
# make_molecule_cases.py): view rotations and the trace's projection go through BLAS products
# (3 x 3 matrices), which the generators pin like make_analysis_cases.py; numpy's AVX-512 kernels
# move them by an ulp (tried with --native). Their .npz files (images, geometry) did not change.
MACHINE_DEPENDENT_JSON_UNDER = ("tests/data/render/figures/", "tests/data/render/charts/",
                                "tests/data/render/molecule/",
                                # make_density_shadow_cases.py: placement / view products, kabsch's SVD
                                "tests/data/render/density_shadow/")
FLOAT_TOLERANCE = 1e-12
# The chem generators' fitted and BLAS-dependent outputs (milestone 6, docs/specs/m6-plan.md 4.1 and
# risk 3; chem_common.py pins the kernels as make_analysis_cases.py does): least-squares closures of
# the rebuilt helices, Powell's path in the density fits (it follows every CC, i.e. BLAS dot products),
# Kabsch's SVD of the mutations and the helices' 3 x 3 products. Where their bytes differ they are
# compared as JSON with the same structure: numbers (and float.hex() strings) within FITTED_TOLERANCE
# (relative, at least that much absolute), and the decimal numbers inside strings (PDB coordinates,
# CCs, angles and distances in notes) within one unit of their last printed digit (D10: "within their
# printed rounding"; the PDB columns' 0.001 Å) with the rest of the string equal. The .mrc maps of the
# builder and density-fit steps are compared byte for byte (made without BLAS products).
FITTED = {f"tests/data/chem/{n}" for n in ("annotate_cases.json", "dict_cases.json", "builder_cases.json",
                                            "builder_fitted_cases.json", "density_fit_cases.json")}
FITTED_TOLERANCE = 1e-6
# The GUI cases with a density fit (milestone 6: W3-B's tools/builder_fit, W3-A's canvas/density_fit;
# make_gui_cases.py pins the kernels with chem_common.pin_kernels, its MDATK workers inherit them):
# Powell's path runs through BLAS dot products, so where their bytes differ they are compared as the
# GUI harness compares the case's "fitted" files (tests/data/README.md "gui"), with owner decision
# D10's tolerances on runners with other kernels (KERNEL_PROBE, PATH_DEPENDENT below).
# FITTED_TEXT: texts compared as FITTED strings (decimal numbers within one unit of their last printed
# digit, the rest equal); with other kernels within the tolerance given (the case's 0.01 Å for the
# fitted PDB, D10's CC 1e-3 for the reports and the step log).
D10_ANGLE, D10_SHIFT, D10_CC = 0.5, 0.2, 1e-3  # degrees, Å at the model centre, fit_cc
FITTED_TEXT = {"tests/data/gui/tools/builder_fit.json": D10_CC,
               "tests/data/gui/tools/builder_fit/out/in_fit.pdb": 0.01,
               "tests/data/gui/tools/builder_fit/out/p.mdatk.toml": D10_CC}
# FITTED_GUI: canvas/density_fit's case (snapshots of the placement, the log) and the project files
# its window saved. MDATK rounds the transform to 6 decimals and fit_cc to 4 and writes them as
# Python floats ("1e-06", "6.3e-05"), so they are compared as values: a placement table (one with
# `transform` and `anchor`) with its transform within FITTED_TOLERANCE (with other kernels: D10's
# angle and shift at the model centre, the anchor's mean), fit_cc within FITTED_TOLERANCE (D10_CC),
# fit_info and every other string as FITTED_TEXT, every other value equal; a project file parsed
# (tomllib) that way and its text equal but for the [density] lines of transform, fit_cc, fit_info.
FITTED_GUI = {"tests/data/gui/canvas/density_fit.json", "tests/data/gui/canvas/density_fit/out/p.mdatk.toml",
              "tests/data/gui/canvas/density_fit/mdatk/p.mdatk.toml"}
DECIMAL_RE = re.compile(r"-?\d+\.(\d+)")
HEX_FLOAT_RE = re.compile(r"^-?0x[0-9a-f]\.[0-9a-f]+p[+-][0-9]+$")  # float.hex() of a finite float
# Pinning does not give the reference machine's bits on every CI runner. On one (CI run 45898985841,
# whose make_analysis_cases.py RMSDs with a fit selection also moved, as on the runner noted above)
# make_density_fit_cases.py's flips moved by a few ulps (FitProblem.flips: rel.T @ rel over a model's
# atoms and LAPACK's eigh, no iteration), while every other pinned number of the chem steps kept its
# bits (libm's sin / cos, BLAS dot products, the FFTs, the 3 x 3 rotations, Kabsch, the reference
# helix fits); OPENBLAS_CORETYPE, OPENBLAS_L2_SIZE, glibc's FMA / AVX-512 variants, the x87 precision
# and buffer alignment did not reproduce it on the reference machine. Results that follow a path
# through such numbers then move further:
# * Powell's evaluation count of a global density fit (4423 / 4440, 5208 / 5159), its transform and
#   CC staying within FITTED_TOLERANCE; compared within EVALUATIONS_TOLERANCE there, as the numerics
#   tests compare SciPy's nfev without glibc (tests/numerics/test_optimize.cpp: 5 %);
# * the least-squares closures of the non-Watson-Crick builds and triplexes (CH-16, owner decision
#   D17: continuation, every step converged) are reproducible within D10 on any kernel, but not bit
#   for bit; there they are compared with D10 (_closure_problem: every atom within 0.05 Å, the heavy
#   atoms within 0.01 Å RMSD, the notes' numbers within one unit of their last printed digit, the
#   rest equal). The command-line cases with "fitted" (cli_cases.json) get the same. (MDATK's own
#   closure, four truncated passes, landed up to 2.8 Å apart there and was compared with its numbers
#   masked until W2-A.)
# The probe: the flips of the fresh density_fit_cases.json equal the committed ones bit for bit
# (None when the step did not run: everything is compared as before).
KERNEL_PROBE = "tests/data/chem/density_fit_cases.json"
CLI_CASES = "tests/data/cli/cli_cases.json"
PATH_DEPENDENT = {"tests/data/chem/builder_fitted_cases.json", KERNEL_PROBE, CLI_CASES, *FITTED_TEXT, *FITTED_GUI}
EVALUATIONS_TOLERANCE = 0.05
EVALUATIONS_PATH_RE = re.compile(r"\$\.problems\[\d+\]\.fit_model\[\d+\]\.evaluations")
REBUILT_PATH_RE = re.compile(r"\$\.rebuilt\[\d+\]")
PDB_ATOM_PREFIXES = ("ATOM  ", "HETATM")

# files a generator writes that are deliberately not kept (tests/data/README.md)
DISCARDED = ["tests/data/project-file/golden/manifest.txt",
             "tests/data/project-file/vectors/round2_vectors.json",
             "tests/data/project-file/vectors/unicode_classes.json"]

OFFSETS_RE = re.compile(r"^\..+_offsets\.(npz|lock)$")  # MDAnalysis' hidden XTC / TRR offset caches


class Step:
    def __init__(self, name, script, args, outputs, *, flags=("-I", "-B"), pytest=False, cwd=None,
                 mdatk_path=False, before=None, after=None, reference="0.0.4.1", gui=False):
        self.name = name
        self.script = script          # relative to the root of the tree
        self.args = args              # function(ctx) -> list of arguments
        self.outputs = outputs        # paths (files or directories) relative to the root it writes
        self.flags = list(flags)
        self.pytest = pytest
        self.cwd = cwd                # function(ctx) -> directory; default: an empty directory of its own
        self.mdatk_path = mdatk_path  # MDATK importable through PYTHONPATH (scripts without -I)
        self.before = before
        self.after = after
        self.reference = reference    # the MDATK version it records (REFERENCES; 0.1.1: --mdatk-latest)
        self.gui = gui                # runs with --gui-python (GTK 3, PyGObject, pycairo; Xvfb)


def d(ctx, rel=""):
    return os.path.join(ctx["root"], DATA, rel) if rel else os.path.join(ctx["root"], DATA)


def copy_handmade_projects(ctx):
    folder = d(ctx, "projects")
    for name in os.listdir(folder):  # the lock files of MDATK's logged() (.NAME.mdatk.toml.lock)
        if name.startswith(".") and name.endswith(".lock"):
            os.remove(os.path.join(folder, name))
    for name in HANDMADE_PROJECTS:
        shutil.copyfile(os.path.join(ROOT, DATA, "projects", name), os.path.join(d(ctx, "projects"), name))


def remove(*rel):
    def run(ctx):
        for path in rel:
            full = os.path.join(ctx["root"], path)
            if os.path.exists(full):
                os.remove(full)
    return run


def copy_committed(*rel):
    """Committed inputs a step reads that an earlier, skipped step would have written."""
    def run(ctx):
        for path in rel:
            full = os.path.join(ctx["root"], path)
            if not os.path.exists(full):
                os.makedirs(os.path.dirname(full), exist_ok=True)
                shutil.copyfile(os.path.join(ROOT, path), full)
    return run


def topology_files(ctx):
    folder = d(ctx, "topology")
    return [os.path.join(folder, n) for n in sorted(os.listdir(folder)) if n.endswith(".pdb")] + \
        [os.path.join(folder, "demo_dry.parm7")]


def project_files(ctx):
    return sorted(os.listdir(d(ctx, "projects")))


M = lambda ctx: ctx["mdatk"]  # noqa: E731


def case_step(name, script, out, **kw):
    """A generator called as SCRIPT MDATK_CHECKOUT OUT_DIR."""
    return Step(name, f"tests/parity/{script}", lambda ctx: [M(ctx), d(ctx, out)], [f"{DATA}/{out}"], **kw)


BUILDER_MAPS = ("helix_moved", "strand_moved", "strand_nan")  # make_builder_cases.py's maps
DENSITY_FIT_MAPS = ("fit_helix", "fit_unrelated", "fit_partial", "fit_nan", "fit_strand", "fit_demo")

# In the order of tests/data/README.md, dependencies first.
STEPS = [
    Step("unicode_tables", "tools/gen_unicode_tables.py", lambda ctx: [], ["src/core/unicode_tables.inc"],
         flags=["-I"]),
    Step("case_tables", "tools/gen_case_tables.py", lambda ctx: [], ["src/core/case_tables.inc"], flags=["-I"]),
    Step("citation_data", "tools/gen_citation_data.py", lambda ctx: [M(ctx)], ["src/core/citation_data.inc"]),
    Step("step_types", "tools/gen_step_types.py", lambda ctx: [M(ctx)],
         ["src/core/step_types.inc", f"{DATA}/step-types/step_types.json"]),
    Step("panel_tables", "tools/gen_panel_tables.py", lambda ctx: [M(ctx)], ["src/core/panel_tables.inc"]),
    Step("data_tables", "tools/gen_data_tables.py", lambda ctx: [], [DATA_TABLES], flags=["-I", "-B"]),
    Step("covalent_radii", "tools/gen_covalent_radii.py", lambda ctx: [], ["src/analysis/covalent_radii.inc"],
         flags=["-I", "-B"]),
    # the energy analysis' residue templates and Amber atom types (AN-25, AN-26)
    Step("energy_lj", "tools/gen_energy_lj.py", lambda ctx: [], ["src/analysis/energy_lj_tables.inc"],
         flags=["-I", "-B"]),
    Step("selection_tables", "tools/gen_selection_tables.py", lambda ctx: [], ["src/core/selection_tables.inc"],
         flags=["-I"]),
    Step("pdb_tables", "tools/gen_pdb_tables.py", lambda ctx: [], ["src/io/pdb_tables.inc"], flags=["-I"]),
    # Matplotlib's named colours, colour cycle and the bundled colormaps (milestone 4)
    Step("mpl_tables", "tools/gen_mpl_tables.py", lambda ctx: [], ["src/render/core/mpl_colors.inc"],
         flags=["-I", "-B"]),
    # the builder's and the restraint dictionaries' reference tables (milestone 6 W0-B; CCD, Arnott
    # A-RNA, PDB 4JRD; CH-18: the RNA triple helices 3P22, 4PLX, 6SVS, 7JNH), checked against MDATK's
    # embedded tables
    Step("chem_tables", "tools/gen_chem_tables.py", lambda ctx: [M(ctx)],
         ["src/chem/helix_tables.inc", "src/chem/component_tables.inc", "src/chem/triplex_tables.inc"],
         flags=["-I", "-B"]),
    # CH-26 (MDATK 0.1.3, MDATK-BUG-115): the crystal-derived Watson-Crick A-RNA unit and the G·U wobble from the
    # 13 RNA duplex crystal structures of data/sources/pdb (numpy and SciPy, kernels pinned; rounded output)
    Step("arna_unit", "tools/derive_arna_unit.py", lambda ctx: [], ["src/chem/arna_unit_tables.inc"],
         flags=["-I", "-B"]),
    # the workflow generators' tables (milestone 7 W0-C; AmberTools names, NBfix19 / 0BPh, the Mg2+ sets
    # when data/sources/mg holds them) and the six small helper scripts' texts (D4), checked against
    # MDATK's tables and its embed output
    Step("workflow_tables", "tools/gen_workflow_tables.py", lambda ctx: [M(ctx)], ["src/workflow/tables.inc"],
         flags=["-I", "-B"]),
    Step("workflow_helpers", "tools/extract_workflow_helpers.py", lambda ctx: [M(ctx)], ["src/workflow/helpers"],
         flags=["-I", "-B"]),
    # project files: MDATK's own files (fixed clock), the hand-made ones, and what MDATK reads from them
    Step("projects", "tests/parity/make_projects.py", lambda ctx: ["--fixed-clock", d(ctx, "projects")],
         [f"{DATA}/projects/{n}" for n in ("default.mdatk.toml", "full.mdatk.toml", "split.mdatk.toml",
                                            "split.log.toml", "MDATK_params_log.toml")],
         flags=["-B"], mdatk_path=True, after=copy_handmade_projects),
    Step("expected", "tests/parity/reference.py", lambda ctx: ["--out", d(ctx, "expected"), *project_files(ctx)],
         [f"{DATA}/expected"], flags=["-B"], mdatk_path=True, cwd=lambda ctx: d(ctx, "projects")),
    Step("textwrap", "tests/parity/textwrap_cases.py",
         lambda ctx: [M(ctx), d(ctx, "text/textwrap_cases.toml")], [f"{DATA}/text/textwrap_cases.toml"]),
    case_step("python", "python_cases.py", "python"),
    case_step("project_file_golden", "make_project_file_golden.py", "project-file/golden",
              after=remove(f"{DATA}/project-file/golden/manifest.txt")),
    case_step("writer_vectors", "make_writer_vectors.py", "project-file/vectors",
              after=remove(f"{DATA}/project-file/vectors/round2_vectors.json",
                           f"{DATA}/project-file/vectors/unicode_classes.json")),
    case_step("workflow_goldens", "make_workflow_goldens.py", "project-file/workflow"),
    case_step("model", "make_model_cases.py", "project-model"),
    # the keys each MDATK release writes (D3 of milestone 9: the mdatk_version a saved file declares, PRJ-15)
    Step("key_set", "tests/parity/make_key_sets.py",
         lambda ctx: [M(ctx), d(ctx, "key-versions/mdatk-0.0.4.1.json")], [f"{DATA}/key-versions/mdatk-0.0.4.1.json"]),
    Step("key_set_011", "tests/parity/make_key_sets.py",
         lambda ctx: [ctx["mdatk_latest"], d(ctx, "key-versions/mdatk-0.1.1.json")],
         [f"{DATA}/key-versions/mdatk-0.1.1.json"], reference="0.1.1"),
    Step("key_set_0141", "tests/parity/make_key_sets.py",
         lambda ctx: [ctx["mdatk_0141"], d(ctx, "key-versions/mdatk-0.1.4.1.json")],
         [f"{DATA}/key-versions/mdatk-0.1.4.1.json"], reference="0.1.4.1"),
    # project files a later MDATK (0.1.1) writes: keys 0.0.4.1 does not know, its step log (D9)
    Step("mdatk_latest", "tests/parity/make_mdatk_latest_projects.py",
         lambda ctx: [ctx["mdatk_latest"], d(ctx, "project-file/mdatk-0.1.1")], [f"{DATA}/project-file/mdatk-0.1.1"],
         reference="0.1.1"),
    # the GUI's edit model follows later MDATK: group renames and references, located problems (milestone 5 W0-B,
    # on 0.1.1; milestone 9 A2: on 0.1.4.1, with 0.1.2's checks of the analysis parameters, PRJ-14)
    Step("edit_model", "tests/parity/make_edit_model_cases.py",
         lambda ctx: [ctx["mdatk_0141"], d(ctx, "project-model/validate_cases.json"), d(ctx, "edit-model")],
         [f"{DATA}/edit-model"], reference="0.1.4.1"),
    Step("step_type_cases", "tests/parity/make_step_type_cases.py", lambda ctx: [M(ctx), d(ctx, "step-types")],
         [f"{DATA}/step-types/{n}" for n in ("coerce_cases.json", "digit_cases.json", "normalise_cases.json",
                                             "requirements_cases.json", "setting_comments.json",
                                             "option_text_cases.json", "registry_cases.json")]),
    Step("selection_fixtures", "tests/parity/make_selection_fixtures.py", lambda ctx: [M(ctx), d(ctx, "topology")],
         [f"{DATA}/topology/{n}" for n in ("fixture_chains.pdb", "fixture_noelements.pdb", "fixture_segids.pdb",
                                           "fixture_chains_ba.pdb", "demo_dry.parm7")]),
    Step("topology_dumps", "tests/parity/dump_topologies.py",
         lambda ctx: [d(ctx, "topology"), *topology_files(ctx)],
         [f"{DATA}/topology/{n}.topology.json" for n in ("fixture_chains.pdb", "fixture_noelements.pdb",
                                                         "fixture_segids.pdb", "fixture_chains_ba.pdb",
                                                         "demo_dry.parm7")], flags=["-I", "-B"]),
    Step("atom_selection", "tests/parity/make_atom_selection_cases.py", lambda ctx: [M(ctx), d(ctx, "selections")],
         [f"{DATA}/selections/atom_selection_cases.json", f"{DATA}/selections/atom_selection_distance_cases.json"]),
    Step("selections", "tests/parity/make_selections_cases.py", lambda ctx: [M(ctx), d(ctx, "selections")],
         [f"{DATA}/selections/selections_cases.json"]),
    case_step("parm7", "make_parm7_cases.py", "io/parm7"),
    case_step("external", "make_external_cases.py", "io/external"),
    case_step("dataset", "make_dataset_cases.py", "dataset"),
    case_step("trajectories", "make_trajectory_cases.py", "io/trajectories"),
    Step("pdb", "tests/parity/make_pdb_cases.py", lambda ctx: [M(ctx), d(ctx, "io/pdb")],
         [f"{DATA}/io/pdb/pdb_cases.json"], pytest=True),
    case_step("loader", "make_loader_cases.py", "io/loader"),
    # the analyses on the demo files (topology fixtures, trajectory cases) and MDATK's micro systems;
    # numpy / OpenBLAS kernels pinned inside (tests/data/README.md)
    case_step("analysis", "make_analysis_cases.py", "analysis"),
    case_step("export", "make_export_cases.py", "io/pdb/export"),          # uses the loader's files
    case_step("maps", "make_map_cases.py", "io/maps"),
    # milestone 6: the chem layer (W0-A; improvements_chem.py applied, docs/specs/m6-plan.md 4.2): the
    # PDB tools, annotation, dictionaries (with the synthetic dictionaries cli reads), the structure
    # builder (with the maps cli's build fit reads) and the density fit (the demo frame through
    # MDAnalysis); their numbers are compared within the chem tolerance (FITTED)
    Step("pdbtools", "tests/parity/make_pdbtools_cases.py", lambda ctx: [M(ctx), d(ctx, "chem")],
         [f"{DATA}/chem/pdbtools_cases.json"], pytest=True),
    Step("annotate", "tests/parity/make_annotate_cases.py", lambda ctx: [M(ctx), d(ctx, "chem")],
         [f"{DATA}/chem/annotate_cases.json"]),
    Step("dict", "tests/parity/make_dict_cases.py", lambda ctx: [M(ctx), d(ctx, "chem")],
         [f"{DATA}/chem/dict_cases.json", f"{DATA}/chem/dictionaries"], pytest=True),
    Step("builder", "tests/parity/make_builder_cases.py", lambda ctx: [M(ctx), d(ctx, "chem")],
         [f"{DATA}/chem/builder_cases.json", f"{DATA}/chem/builder_fitted_cases.json"]
         + [f"{DATA}/chem/maps/{n}.mrc" for n in BUILDER_MAPS]),
    Step("density_fit", "tests/parity/make_density_fit_cases.py", lambda ctx: [M(ctx), d(ctx, "chem")],
         [f"{DATA}/chem/density_fit_cases.json"] + [f"{DATA}/chem/maps/{n}.mrc" for n in DENSITY_FIT_MAPS]),
    # milestone 7: the workflow layer (W0-A; improvements_workflow.py applied, docs/specs/m7-plan.md 4.2):
    # every template and step type with one change at a time, the plan-time checks on fixtures it writes
    # (and on topology/demo_dry.parm7), plan-level cases and graph edits; texts stored once by SHA-256
    case_step("workflow_cases", "make_workflow_cases.py", "workflow"),
    # milestone 9 A1: MDATK 0.1.4.1's generators on every recorded workflow case against MDBridge's expected
    # results (and v0.0.4.1's): the drift record behind docs/specs/m9-drift.md
    Step("drift_0141", "tests/parity/make_drift_cases.py",
         lambda ctx: [M(ctx), ctx["mdatk_0141"], d(ctx, "workflow"), d(ctx, "mdatk-0.1.4.1")],
         [f"{DATA}/mdatk-0.1.4.1/workflow_drift.json"], reference="0.1.4.1"),
    # the Lua API of the generators (milestone 7 W1-B): Python's format specs, base.py's helpers, rna.py,
    # mg_params.py's texts and the helper scripts as embed writes them
    case_step("lua_api", "make_lua_api_cases.py", "lua-api"),
    # the helix restraints of `workflow restraints` (milestone 8 W0-B): MDATK's helix_dist on RNA, DNA and
    # L-DNA fixtures (WG-23, WG-24), the pairs file of --pairs, the helper texts of the workflow cases above
    case_step("restraints", "make_restraints_cases.py", "restraints"),
    # milestone 8 W0-C: the Amber build's PDB preparation (`pdb prep`, WG-25): MDATK's prep_pdb with
    # improvements_prep.py on the workflow fixtures above and fixtures of its own
    Step("prep", "tests/parity/make_prep_cases.py",
         lambda ctx: [M(ctx), d(ctx, "workflow/fixtures"), d(ctx, "chem")], [f"{DATA}/chem/prep_cases.json"]),
    # milestone 8 W0-D: `amber cp-lib` / `amber tip4p2005`, MDATK's cp_retype / tip4p2005 helpers run on the
    # synthetic AmberTools files it writes (fixtures/), AM-04 / AM-05 applied
    case_step("amber", "make_amber_cases.py", "amber"),
    # the commands of the command line on files the steps above wrote (demo system, loader, export
    # and map files, the parameter log of projects/, the chem steps' maps and dictionaries, the workflow
    # fixtures)
    Step("cli", "tests/parity/cli_parity.py", lambda ctx: ["--mdatk", M(ctx), "--write", d(ctx, "cli/cli_cases.json")],
         [f"{DATA}/cli/cli_cases.json"]),
    case_step("rigid", "make_rigid_cases.py", "rigid"),
    # milestone 6: SciPy's FFT, ndimage, Powell, least_squares and cKDTree pairs (no MDATK)
    Step("numerics", "tests/parity/make_numerics_cases.py", lambda ctx: [d(ctx, "numerics")], [f"{DATA}/numerics"]),
    Step("distances", "tests/parity/make_distance_cases.py", lambda ctx: [M(ctx), d(ctx, "analysis")],
         [f"{DATA}/analysis/distance_cases.json"]),
    case_step("citations", "make_citation_cases.py", "citations"),
    case_step("cif", "make_cif_cases.py", "io/cif", pytest=True),
    Step("secstruct", "tests/parity/make_secstruct_cases.py", lambda ctx: [M(ctx), d(ctx, "chem")],
         [f"{DATA}/chem/secstruct_cases.json"]),
    # milestone-3 spec probes (docs/specs/m3-rmsd.md, m3-universe-notes.md): read the demo system,
    # the loader's files and the trajectories written above
    Step("rmsd", "tests/parity/make_rmsd_cases.py", lambda ctx: [M(ctx), d(ctx, "analysis")],
         [f"{DATA}/analysis/rmsd_cases.json"]),
    Step("universe", "tests/parity/make_universe_cases.py", lambda ctx: [M(ctx), d(ctx, "analysis")],
         [f"{DATA}/analysis/universe_cases.json", f"{DATA}/analysis/universe_files"]),
    # milestone 3: the analysis framework (registry, instance ids, labels, cache keys, runner)
    Step("analysis_framework", "tests/parity/make_analysis_framework_cases.py",
         lambda ctx: [M(ctx), d(ctx, "analysis")], [f"{DATA}/analysis/framework_cases.json"]),
    case_step("spatial_extra", "make_spatial_cases.py", "analysis"),
    # milestone 3: the analysis cache and the analyze pipeline on the demo files
    Step("pipeline", "tests/parity/make_pipeline_cases.py", lambda ctx: [M(ctx), d(ctx, "analysis")],
         [f"{DATA}/analysis/pipeline_cases.json"]),
    # milestone 4: Matplotlib's colours and colormaps, MDATK's chain palettes and themes
    case_step("colors", "make_color_cases.py", "render/colors"),
    # milestone 4: axis limits, ticks and tick labels (Matplotlib as MDATK uses it, thin_ticks)
    case_step("ticks", "make_tick_cases.py", "render/ticks"),
    # milestone 4: the bundled IBM Plex fonts, Matplotlib's font choice and text metrics (no MDATK)
    Step("text", "tests/parity/make_text_cases.py", lambda ctx: [d(ctx, "render/text")], [f"{DATA}/render/text"]),
    # milestone 4: what MDATK's figures, charts, 3D representations and render commands show and
    # write (contents only, no reference images); the figure step writes the input datasets the
    # chart and molecule steps read; the command step needs ffmpeg / ffprobe
    Step("render_figures", "tests/parity/make_figure_cases.py", lambda ctx: [M(ctx), d(ctx, "render")],
         [f"{DATA}/render/inputs", f"{DATA}/render/figures"]),
    Step("render_charts", "tests/parity/make_chart_cases.py", lambda ctx: [M(ctx), d(ctx, "render")],
         [f"{DATA}/render/charts"]),
    Step("render_molecule", "tests/parity/make_molecule_cases.py", lambda ctx: [M(ctx), d(ctx, "render")],
         [f"{DATA}/render/molecule"]),
    Step("render_cli", "tests/parity/make_render_cli_cases.py", lambda ctx: [M(ctx), d(ctx, "render")],
         [f"{DATA}/render/cli"]),
    # milestone 4: the 3D representations' geometry (W0-F; the demo files written above)
    case_step("molecule_geometry", "make_molecule_geometry_cases.py", "render/molecule_geometry"),
    # milestone 4: the density shadow (W0-I; the maps written by the map and figure steps)
    case_step("density_shadow", "make_density_shadow_cases.py", "render/density_shadow"),
    # milestone 4: residue shading, orientation, the example dataset and numpy's PCG64 (W0-H)
    case_step("shading", "make_shading_cases.py", "render/shading"),
    # milestone 5: the GUI test harness' own open -> save case (W0-F; the projects written above)
    Step("gui_harness", "tests/parity/make_gui_harness_cases.py", lambda ctx: [M(ctx), d(ctx)],
         [f"{DATA}/gui/harness"]),
    # milestone 5: MDATK's GTK window driven by action scripts (W0-A; under Xvfb, which it starts
    # when DISPLAY is unset): open / save of the projects above, per page edits, the AP items, canvas
    # actions on the demo files; milestone 6 W3-B: the PDB clean-up and structure builder windows
    # (tools); milestone 7 W0-A: the Project Planner and the script wizard (workflow; reads the workflow
    # fixtures); reads the committed MDATK 0.1.1 file when mdatk_latest was skipped
    Step("gui", "tests/parity/make_gui_cases.py", lambda ctx: [M(ctx), d(ctx)],
         [f"{DATA}/gui/{topic}" for topic in ("roundtrip", "pages", "ap", "canvas", "tools", "workflow")], gui=True,
         before=copy_committed(f"{DATA}/project-file/mdatk-0.1.1/plan.mdatk.toml")),
]


def remove_offsets(folder: str) -> None:
    for here, _dirs, files in os.walk(folder):
        for name in files:
            if OFFSETS_RE.match(name):
                os.remove(os.path.join(here, name))


def committed_files(prefixes: list[str]) -> list[str]:
    """Committed files (git ls-files; a plain walk outside a checkout) under the given paths."""
    try:
        run = subprocess.run(["git", "-C", ROOT, "ls-files", "-z", "--", *prefixes], capture_output=True,
                             check=True)
        files = [p for p in run.stdout.decode("utf-8", "surrogateescape").split("\0") if p]
    except (OSError, subprocess.CalledProcessError):
        files = []
        for prefix in prefixes:
            full = os.path.join(ROOT, prefix)
            if os.path.isfile(full):
                files.append(prefix)
            for here, _dirs, names in os.walk(full):
                files += [os.path.relpath(os.path.join(here, n), ROOT).replace(os.sep, "/") for n in names]
    return sorted(f for f in set(files) if not OFFSETS_RE.match(os.path.basename(f)))


def fresh_files(root: str, prefixes: list[str]) -> list[str]:
    out = []
    for prefix in prefixes:
        full = os.path.join(root, prefix)
        if os.path.isfile(full):
            out.append(prefix)
        for here, _dirs, names in os.walk(full):
            out += [os.path.relpath(os.path.join(here, n), root).replace(os.sep, "/") for n in names]
    return sorted(set(out))


def under(path: str, prefixes) -> bool:
    return any(path == p or path.startswith(p.rstrip("/") + "/") for p in prefixes)


def read(path: str) -> bytes:
    with open(path, "rb") as fh:
        return fh.read()


def normalised(rel: str, data: bytes) -> bytes:
    return PATCH_RE.sub(b"3.13.x", data) if rel in PATCH_STAMPED else data


WIDTH = 240  # characters of a diff line shown


def numerically_equal(old: bytes, new: bytes) -> tuple[bool, str]:
    """JSON documents equal but for float rounding (MACHINE_DEPENDENT); the reason when not."""
    try:
        a, b = json.loads(old), json.loads(new)
    except ValueError as exc:
        return False, f"not JSON: {exc}"
    worst = [0.0, ""]

    def walk(x, y, path):
        if isinstance(x, str) and isinstance(y, str) and HEX_FLOAT_RE.match(x) and HEX_FLOAT_RE.match(y):
            x, y = float.fromhex(x), float.fromhex(y)  # float.hex() strings compare as numbers
        if isinstance(x, bool) or isinstance(y, bool) or not isinstance(x, (int, float)) \
                or not isinstance(y, (int, float)):
            if type(x) is not type(y):
                return f"{path}: {x!r} / {y!r}"
            if isinstance(x, list):
                if len(x) != len(y):
                    return f"{path}: {len(x)} / {len(y)} entries"
                return next((r for r in (walk(p, q, f"{path}[{i}]") for i, (p, q) in enumerate(zip(x, y))) if r),
                            None)
            if isinstance(x, dict):
                if list(x) != list(y):
                    return f"{path}: keys {list(x)} / {list(y)}"
                # an array record of make_analysis_cases.py: its sha256 hashes "values", which are
                # compared themselves (within the tolerance)
                skip = {"sha256"} if "values" in x and isinstance(x.get("sha256"), str) else set()
                return next((r for r in (walk(x[k], y[k], f"{path}.{k}") for k in x if k not in skip) if r),
                            None)
            return None if x == y else f"{path}: {x!r} / {y!r}"
        if math.isnan(x) or math.isnan(y) or math.isinf(x) or math.isinf(y):
            return None if repr(x) == repr(y) else f"{path}: {x!r} / {y!r}"
        diff = abs(x - y) / max(1.0, abs(x), abs(y))
        if diff > worst[0]:
            worst[:] = [diff, f"{path}: {x!r} / {y!r}"]
        return None if diff <= FLOAT_TOLERANCE else f"{path}: {x!r} / {y!r} (relative {diff:.1e})"

    problem = walk(a, b, "$")
    return (False, problem) if problem else (True, f"largest relative difference {worst[0]:.1e} ({worst[1]})")


def _strings_close(x: str, y: str, tolerance: float = 0.0) -> bool:
    """FITTED strings: equal but for decimal numbers within one unit of their last printed digit or
    `tolerance` (the spaces before a number may differ with its sign, as in PDB columns)."""
    a, b = DECIMAL_RE.split(x), DECIMAL_RE.split(y)
    if len(a) != len(b):
        return False
    xs, ys = [m.group(0) for m in DECIMAL_RE.finditer(x)], [m.group(0) for m in DECIMAL_RE.finditer(y)]
    texts_a, texts_b = a[0::2], b[0::2]  # (split also returns the captured digits)
    if [t.rstrip(" ") for t in texts_a[:-1]] + texts_a[-1:] != [t.rstrip(" ") for t in texts_b[:-1]] + texts_b[-1:]:
        return False
    for p, q in zip(xs, ys):
        digits = len(p.split(".")[1])
        if len(q.split(".")[1]) != digits or abs(float(p) - float(q)) > max(1.000001 * 10.0 ** -digits, tolerance):
            return False
    return True


def _placement_difference(p: list, q: list, anchor) -> tuple[float, float]:
    """Two placements (3 x 3 rotation row-major + translation): the angle in degrees of p q^T and
    the distance between the points they move the model centre to (the anchor points' mean)."""
    trace = sum(p[3 * i + m] * q[3 * i + m] for i in range(3) for m in range(3))
    angle = math.degrees(math.acos(max(-1.0, min(1.0, (trace - 1.0) / 2.0))))
    points = [a for a in (anchor or []) if isinstance(a, list) and len(a) == 3]
    centre = [sum(a[k] for a in points) / max(len(points), 1) for k in range(3)]
    shift = math.sqrt(sum((sum((p[3 * i + m] - q[3 * i + m]) * centre[m] for m in range(3)) + p[9 + i] - q[9 + i]) ** 2
                          for i in range(3)))
    return angle, shift


def _gui_fit_problem(x, y, path: str, path_dependent: bool) -> str | None:
    """FITTED_GUI values (parsed JSON or TOML); None when they agree, else where they do not."""
    number = (int, float)
    if isinstance(x, dict) and isinstance(y, dict):
        if list(x) != list(y):
            return f"{path}: keys {list(x)} / {list(y)}"
        placement = "transform" in x and "anchor" in x
        for k in x:
            p, q, at = x[k], y[k], f"{path}.{k}"
            if p == q:
                continue
            if placement and k == "transform" and isinstance(p, list) and isinstance(q, list) \
                    and len(p) == len(q) == 12 and all(isinstance(v, number) for v in p + q):
                if path_dependent:
                    angle, shift = _placement_difference(p, q, x.get("anchor"))
                    if angle > D10_ANGLE or shift > D10_SHIFT:
                        return f"{at}: {angle:.3f}° / {shift:.3f} Å apart (D10: {D10_ANGLE}°, {D10_SHIFT} Å)"
                    continue
                far = [i for i, (a, b) in enumerate(zip(p, q)) if abs(a - b) > FITTED_TOLERANCE * max(1.0, abs(a), abs(b))]
                if far:
                    return f"{at}[{far[0]}]: {p[far[0]]!r} / {q[far[0]]!r}"
            elif placement and k == "fit_cc" and isinstance(p, number) and isinstance(q, number):
                if abs(p - q) > (D10_CC if path_dependent else FITTED_TOLERANCE * max(1.0, abs(p), abs(q))):
                    return f"{at}: {p!r} / {q!r}"
            else:
                problem = _gui_fit_problem(p, q, at, path_dependent)
                if problem:
                    return problem
        return None
    if isinstance(x, list) and isinstance(y, list):
        if len(x) != len(y):
            return f"{path}: {len(x)} / {len(y)} entries"
        return next((r for r in (_gui_fit_problem(p, q, f"{path}[{i}]", path_dependent)
                                 for i, (p, q) in enumerate(zip(x, y))) if r), None)
    if isinstance(x, str) and isinstance(y, str):
        return None if _strings_close(x, y, D10_CC if path_dependent else 0.0) else f"{path}: strings differ"
    return None if x == y and type(x) is type(y) else f"{path}: {x!r} / {y!r}"


def gui_fit_equal(rel: str, old: bytes, new: bytes, path_dependent: bool = False) -> tuple[bool, str]:
    """A FITTED_GUI file: JSON or a project file (TOML) compared as _gui_fit_problem; the reason when not."""
    a, b = old.decode("utf-8"), new.decode("utf-8")
    try:
        if rel.endswith(".toml"):
            import tomllib

            x, y = tomllib.loads(a), tomllib.loads(b)
        else:
            x, y = json.loads(a), json.loads(b)
    except ValueError as exc:
        return False, f"cannot be read: {exc}"
    problem = _gui_fit_problem(x, y, "$", path_dependent)
    if problem:
        return False, problem
    if rel.endswith(".toml"):
        def without_fitted(text):
            out, density = [], False
            for line in text.split("\n"):
                if line.startswith("["):
                    density = line == "[density]"
                if density and line.startswith(("transform = ", "fit_cc = ", "fit_info = ")):
                    line = line.split(" = ")[0] + " = <fitted>"
                out.append(line)
            return "\n".join(out)

        if without_fitted(a) != without_fitted(b):
            return False, "the text differs outside the [density] placement"
    return True, "the placement within " + ("D10's tolerance (other kernels)" if path_dependent else "the chem tolerance")


D10_RMSD, D10_ATOM = 0.01, 0.05  # Å: owner decision D10 for the rebuilt helices
D10_NUMBER_RE = re.compile(r"-?\d+(?:\.\d+)?")


def _d10_text_close(x: str, y: str) -> bool:
    """D10's notes: equal but for their numbers (decimals and integers) within one unit of the last
    printed digit (the spaces before a number may differ with its sign)."""
    a, b = D10_NUMBER_RE.split(x), D10_NUMBER_RE.split(y)
    if len(a) != len(b) or [t.rstrip(" ") for t in a[:-1]] + a[-1:] != [t.rstrip(" ") for t in b[:-1]] + b[-1:]:
        return False
    for p, q in zip(D10_NUMBER_RE.findall(x), D10_NUMBER_RE.findall(y)):
        digits = len(p.split(".")[1]) if "." in p else 0
        if (len(q.split(".")[1]) if "." in q else 0) != digits or abs(float(p) - float(q)) > 1.000001 * 10.0 ** -digits:
            return False
    return True


def _d10_lines_problem(x: str, y: str, what: str) -> str | None:
    """Texts of a rebuilt helix compared with D10 (owner decision; CH-16's closures are reproducible
    within it on any kernel): the same lines; PDB atom records with the same columns 1-30 and 55-, every
    atom within D10_ATOM and the heavy atoms within D10_RMSD; every other line as _d10_text_close."""
    a, b = x.split("\n"), y.split("\n")
    if len(a) != len(b):
        return f"{what}: {len(a)} / {len(b)} lines"
    squares = []
    for i, (p, q) in enumerate(zip(a, b)):
        if p.startswith(PDB_ATOM_PREFIXES) or q.startswith(PDB_ATOM_PREFIXES):
            if p[:30] != q[:30] or p[54:] != q[54:]:
                return f"{what} line {i + 1}: {p[:WIDTH]!r} / {q[:WIDTH]!r}"
            try:
                d = math.dist([float(p[c:c + 8]) for c in (30, 38, 46)], [float(q[c:c + 8]) for c in (30, 38, 46)])
            except ValueError:
                return f"{what} line {i + 1}: unreadable coordinates"
            if d > D10_ATOM:
                return f"{what} line {i + 1}: {d:.3f} Å apart (D10: {D10_ATOM} Å)"
            if not p[12:16].strip().lstrip("0123456789").startswith("H"):
                squares.append(d * d)
        elif not _d10_text_close(p, q):
            return f"{what} line {i + 1}: {p[:WIDTH]!r} / {q[:WIDTH]!r}"
    if squares and math.sqrt(sum(squares) / len(squares)) > D10_RMSD:
        return f"{what}: heavy-atom RMSD {math.sqrt(sum(squares) / len(squares)):.4f} Å (D10: {D10_RMSD} Å)"
    return None


def _closure_problem(x: dict, y: dict, path: str) -> str | None:
    """A rebuilt helix of builder_fitted_cases.json made with other kernels: inputs equal, text and
    notes as _d10_lines_problem, the heavy atoms the same within D10."""
    if list(x) != list(y):
        return f"{path}: keys {list(x)} / {list(y)}"
    for key in x:
        if key == "text":
            problem = _d10_lines_problem(x[key], y[key], f"{path}.text")
        elif key == "notes":
            problem = (f"{path}.notes: {len(x[key])} / {len(y[key])} notes" if len(x[key]) != len(y[key])
                       else _d10_lines_problem("\n".join(x[key]), "\n".join(y[key]), f"{path}.notes"))
        elif key == "heavy":
            if [r[:3] for r in x[key]] != [r[:3] for r in y[key]]:
                problem = f"{path}.heavy: other atoms"
            else:
                d = [math.dist(p[3:6], q[3:6]) for p, q in zip(x[key], y[key])]
                rmsd = math.sqrt(sum(v * v for v in d) / max(len(d), 1))
                problem = (f"{path}.heavy: RMSD {rmsd:.4f} Å, largest {max(d, default=0):.4f} Å (D10)"
                           if rmsd > D10_RMSD or max(d, default=0) > D10_ATOM else None)
        else:
            problem = None if x[key] == y[key] else f"{path}.{key}: {x[key]!r} / {y[key]!r}"
        if problem:
            return problem
    return None


def kernels_match(root: str) -> bool | None:
    """KERNEL_PROBE: whether this machine's pinned kernels gave the reference machine's flips bit for
    bit; None when the density fit step did not write its file."""
    fresh = os.path.join(root, KERNEL_PROBE)
    if not os.path.isfile(fresh):
        return None
    try:
        a, b = json.loads(read(os.path.join(ROOT, KERNEL_PROBE))), json.loads(read(fresh))
        return [p.get("flips") for p in a["problems"]] == [p.get("flips") for p in b["problems"]]
    except (ValueError, KeyError, TypeError, AttributeError):
        return None


def cli_closures_equal(old: bytes, new: bytes) -> tuple[bool, str]:
    """cli_cases.json where the pinned kernels differ (PATH_DEPENDENT): every case equal but the ones
    with "fitted", whose stderr and written texts are compared as _d10_lines_problem; the reason when
    not."""
    try:
        a, b = json.loads(old)["cases"], json.loads(new)["cases"]
    except (ValueError, KeyError, TypeError) as exc:
        return False, f"not the cases document: {exc}"
    if [c.get("name") for c in a] != [c.get("name") for c in b]:
        return False, "other cases"
    loose = 0
    for x, y in zip(a, b):
        if x == y:
            continue
        name = x.get("name")
        if "fitted" not in x or list(x) != list(y) \
                or any(x[k] != y[k] for k in x if k not in ("stderr", "written")):
            return False, f"case {name}"
        problem = _d10_lines_problem(x["stderr"], y["stderr"], f"{name} stderr")
        if not problem and list(x["written"]) != list(y["written"]):
            problem = f"{name}: written {list(x['written'])} / {list(y['written'])}"
        for file in x["written"] if not problem else ():
            p, q = x["written"][file], y["written"][file]
            if list(p) != list(q) or any(p[k] != q[k] for k in p if k != "text"):
                problem = f"{name} {file}"
            elif "text" in p:
                problem = _d10_lines_problem(p["text"], q["text"], f"{name} {file}")
            if problem:
                break
        if problem:
            return False, problem
        loose += 1
    return True, f"{loose} fitted case(s) compared within D10"


def fitted_equal(old: bytes, new: bytes, path_dependent: bool = False) -> tuple[bool, str]:
    """JSON documents equal within the chem tolerance (FITTED); with path_dependent (the pinned
    kernels differ from the reference machine's, KERNEL_PROBE) evaluation counts within
    EVALUATIONS_TOLERANCE and rebuilt helices as _closure_problem (D10); the reason when not."""
    try:
        a, b = json.loads(old), json.loads(new)
    except ValueError as exc:
        return False, f"not JSON: {exc}"
    count = [0]
    loose = [0]

    def walk(x, y, path):
        if path_dependent and x != y:
            if REBUILT_PATH_RE.fullmatch(path) and isinstance(x, dict) and isinstance(y, dict):
                loose[0] += 1
                return _closure_problem(x, y, path)
            if EVALUATIONS_PATH_RE.fullmatch(path) and type(x) is int and type(y) is int:
                loose[0] += 1
                within = abs(x - y) <= EVALUATIONS_TOLERANCE * max(abs(x), abs(y))
                return None if within else f"{path}: {x} / {y} (beyond {EVALUATIONS_TOLERANCE:.0%})"
        if isinstance(x, str) and isinstance(y, str) and HEX_FLOAT_RE.match(x) and HEX_FLOAT_RE.match(y):
            x, y = float.fromhex(x), float.fromhex(y)
        if isinstance(x, str) and isinstance(y, str):
            if x == y:
                return None
            count[0] += 1
            return None if _strings_close(x, y) else f"{path}: strings differ beyond the last digit"
        if isinstance(x, bool) or isinstance(y, bool) or not isinstance(x, (int, float)) \
                or not isinstance(y, (int, float)):
            if type(x) is not type(y):
                return f"{path}: {x!r} / {y!r}"
            if isinstance(x, list):
                if len(x) != len(y):
                    return f"{path}: {len(x)} / {len(y)} entries"
                return next((r for r in (walk(p, q, f"{path}[{i}]") for i, (p, q) in enumerate(zip(x, y))) if r), None)
            if isinstance(x, dict):
                if list(x) != list(y):
                    return f"{path}: keys {list(x)} / {list(y)}"
                return next((r for r in (walk(x[k], y[k], f"{path}.{k}") for k in x) if r), None)
            return None if x == y else f"{path}: {x!r} / {y!r}"
        if isinstance(x, int) and isinstance(y, int):
            return None if x == y else f"{path}: {x} / {y}"
        if math.isnan(x) or math.isnan(y) or math.isinf(x) or math.isinf(y):
            return None if repr(x) == repr(y) else f"{path}: {x!r} / {y!r}"
        if x != y:
            count[0] += 1
        diff = abs(x - y) / max(1.0, abs(x), abs(y))
        return None if diff <= FITTED_TOLERANCE else f"{path}: {x!r} / {y!r} (relative {diff:.1e})"

    problem = walk(a, b, "$")
    if problem:
        return False, problem
    extra = (f"; {loose[0]} path-dependent result(s) compared with their wider tolerances (D10, evaluation counts)"
             if loose[0] else "")
    return True, f"{count[0]} values within the chem tolerance{extra}"


def lines_of(text: str) -> list[str]:
    """Lines split at "\n" only (str.splitlines also splits at \f, \x1c, U+2028 ... inside JSON strings)."""
    lines = [line + "\n" for line in text.split("\n")]
    lines[-1] = lines[-1][:-1]
    return lines if lines[-1] else lines[:-1]


def excerpt(rel: str, old: bytes, new: bytes, max_lines: int) -> list[str]:
    try:
        a, b = old.decode("utf-8"), new.decode("utf-8")
    except UnicodeDecodeError:
        a = b = None
    if a is not None and "\0" not in a and "\0" not in b:
        diff = list(difflib.unified_diff(lines_of(a), lines_of(b), f"committed/{rel}", f"fresh/{rel}", n=2))
        # long lines (one-line JSON documents): show each changed line around its first difference
        removed = [i for i, line in enumerate(diff) if line.startswith("-") and not line.startswith("---")]
        added = [i for i, line in enumerate(diff) if line.startswith("+") and not line.startswith("+++")]
        focus = {}
        for i, j in zip(removed, added):
            x, y = diff[i], diff[j]
            k = next((n for n, (p, q) in enumerate(zip(x[1:], y[1:])) if p != q), min(len(x), len(y)) - 1)
            focus[i] = focus[j] = k
        lines = []
        for i, line in enumerate(diff):
            if len(lines) >= max_lines:
                lines.append("    ... (diff truncated)\n")
                break
            body = line.rstrip("\n")
            if len(body) > WIDTH:
                k = max(0, focus.get(i, 0) - WIDTH // 3)
                body = body[0] + ("... " if k else "") + body[1 + k:1 + k + WIDTH] + " ..."
            lines.append("    " + body + "\n")
            if not line.endswith("\n"):
                lines.append("    \\ No newline at end of file\n")
        if not lines:  # identical lines: line ends or a trailing newline differ
            lines.append("    (the texts differ only in line ends)\n")
        return lines
    first = next((i for i, (x, y) in enumerate(zip(old, new)) if x != y), min(len(old), len(new)))
    start = max(0, first - 16)
    return [f"    binary: committed {len(old)} bytes, fresh {len(new)} bytes, first difference at byte {first}\n",
            f"    committed[{start}:{start + 48}] {old[start:start + 48].hex(' ')}\n",
            f"    fresh    [{start}:{start + 48}] {new[start:start + 48].hex(' ')}\n"]


def _parity_module(name: str):
    """A module of tests/parity of this checkout, loaded from its file."""
    import importlib.util
    spec = importlib.util.spec_from_file_location(name, os.path.join(ROOT, "tests", "parity", name + ".py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def prepare(root: str, steps: list[Step], only: bool) -> None:
    """The fresh tree: the generators, the source extracts, empty output folders and (with --only)
    the committed inputs."""
    for sub in ("tools", "tests/parity"):
        os.makedirs(os.path.join(root, sub))
        for name in os.listdir(os.path.join(ROOT, sub)):
            if name.endswith(".py"):
                shutil.copyfile(os.path.join(ROOT, sub, name), os.path.join(root, sub, name))
    for rel in committed_files([SOURCES, FONTS]):
        os.makedirs(os.path.dirname(os.path.join(root, rel)), exist_ok=True)
        shutil.copyfile(os.path.join(ROOT, rel), os.path.join(root, rel))
    for sub in ("src/core", "src/io", DATA):
        os.makedirs(os.path.join(root, sub), exist_ok=True)
    for step in STEPS:
        for out in step.outputs:
            folder = out if not os.path.splitext(out)[1] else os.path.dirname(out)
            os.makedirs(os.path.join(root, folder), exist_ok=True)
    if only:
        written = [o for s in steps for o in s.outputs]
        # CH-26: the chem patches read the Watson-Crick unit the arna_unit step writes (improvements_chem.arna_unit)
        for rel in READ_TABLES:
            if rel not in written:
                os.makedirs(os.path.dirname(os.path.join(root, rel)), exist_ok=True)
                shutil.copyfile(os.path.join(ROOT, rel), os.path.join(root, rel))
        for rel in committed_files([DATA]):
            if not under(rel, written) and rel not in NOT_GENERATED[:1]:
                os.makedirs(os.path.dirname(os.path.join(root, rel)), exist_ok=True)
                shutil.copyfile(os.path.join(ROOT, rel), os.path.join(root, rel))


def run_step(step: Step, ctx: dict, logs: str) -> tuple[bool, float]:
    root = ctx["root"]
    python = ctx["pytest_python"] if step.pytest else ctx["gui_python"] if step.gui else ctx["python"]
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    env["LC_ALL"] = "C.UTF-8"
    env["PYTHONIOENCODING"] = "utf-8"
    if step.mdatk_path:
        env["PYTHONPATH"] = ctx["mdatk"]
    if step.cwd:
        cwd = step.cwd(ctx)
    else:
        cwd = os.path.join(root, "run", step.name)
        os.makedirs(cwd, exist_ok=True)
    if step.before:
        step.before(ctx)
    cmd = [python, *step.flags, os.path.join(root, step.script), *step.args(ctx)]
    log_path = os.path.join(logs, step.name + ".log")
    start = time.monotonic()
    with open(log_path, "wb") as log:
        log.write(("$ " + " ".join(cmd) + f"\n(in {cwd})\n").encode())
        log.flush()
        code = subprocess.run(cmd, cwd=cwd, env=env, stdout=log, stderr=subprocess.STDOUT).returncode
    ok = code == 0
    if ok and step.after:
        step.after(ctx)
    remove_offsets(os.path.join(root, DATA))
    elapsed = time.monotonic() - start
    print(f"{'ok  ' if ok else 'FAIL'} {step.name:<20} {elapsed:7.1f} s", flush=True)
    if not ok:
        with open(log_path, "rb") as fh:
            tail = fh.read().decode("utf-8", "replace").splitlines()[-25:]
        print(f"     exit status {code}; last lines of {log_path}:")
        for line in tail:
            print("     | " + line)
    return ok, elapsed


def mdatk_version(checkout: str) -> str:
    """mdatk.__version__ of a checkout, read from its text (nothing imported); "" if there is none."""
    try:
        with open(os.path.join(checkout, "mdatk", "__init__.py"), encoding="utf-8") as fh:
            found = re.search(r'^__version__ = "([^"]+)"', fh.read(), re.MULTILINE)
    except OSError:
        return ""
    return found.group(1) if found else ""


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--mdatk", help="MDATK checkout at v0.0.4.1 (read only)")
    parser.add_argument("--mdatk-latest", help=f"MDATK checkout at 0.1.1, commit {LATEST_COMMIT} (read only); "
                                               "without it the steps on 0.1.1 are skipped")
    parser.add_argument("--mdatk-0141", help=f"MDATK checkout at 0.1.4.1, commit {MDATK_0141_COMMIT} (read only); "
                                             "without it the steps on 0.1.4.1 are skipped")
    parser.add_argument("--out", help="new folder for the fresh tree (must not exist or be empty)")
    parser.add_argument("--python", default=sys.executable,
                        help="interpreter of the generators: Python 3.13 with MDAnalysis 2.11.0, numpy, scipy")
    parser.add_argument("--pytest-python", help="interpreter with pytest too, for make_pdb_cases.py and "
                                                "make_cif_cases.py (default: --python)")
    parser.add_argument("--gui-python", help="interpreter with GTK 3's PyGObject and pycairo too "
                                             "(tests/parity/requirements-gui.txt), for make_gui_cases.py "
                                             "(default: --python)")
    parser.add_argument("--only", nargs="+", metavar="STEP", help="run these steps only (see --list)")
    parser.add_argument("--max-diff-lines", type=int, default=40, help="diff lines shown per file")
    parser.add_argument("--list", action="store_true", help="list the steps and their outputs")
    args = parser.parse_args(argv)

    if args.list:
        for step in STEPS:
            print(f"{step.name:<20} [MDATK {step.reference}] {step.script}  ->  {', '.join(step.outputs)}")
        print("not generated (not compared):", ", ".join(NOT_GENERATED))
        return 0
    if not args.mdatk or not args.out:
        parser.error("--mdatk and --out are required")
    mdatk = os.path.abspath(args.mdatk)
    if not os.path.isfile(os.path.join(mdatk, "mdatk", "projectfile.py")):
        parser.error(f"{mdatk} is not an MDATK checkout")
    root = os.path.abspath(args.out)
    if os.path.exists(root) and os.listdir(root):
        parser.error(f"{root} is not empty")
    mdatk_latest = os.path.abspath(args.mdatk_latest) if args.mdatk_latest else None
    if mdatk_latest and not os.path.isfile(os.path.join(mdatk_latest, "mdatk", "projectfile.py")):
        parser.error(f"{mdatk_latest} is not an MDATK checkout")
    mdatk_0141 = os.path.abspath(args.mdatk_0141) if args.mdatk_0141 else None
    given = {"0.0.4.1": mdatk, "0.1.1": mdatk_latest, "0.1.4.1": mdatk_0141}
    for reference, (option, version) in REFERENCES.items():  # a step never runs on another reference
        if given[reference] and mdatk_version(given[reference]) != version:
            parser.error(f"{option} {given[reference]} is MDATK {mdatk_version(given[reference]) or '?'}, not {version}")
    steps = STEPS
    if args.only:
        names = {s.name for s in STEPS}
        unknown = [n for n in args.only if n not in names]
        if unknown:
            parser.error(f"unknown steps {unknown}; --list shows them")
        steps = [s for s in STEPS if s.name in args.only]
    for reference, (option, _version) in REFERENCES.items():
        skipped = [s.name for s in steps if s.reference == reference and not given[reference]]
        steps = [s for s in steps if s.reference != reference or given[reference]]
        if skipped:
            print(f"(no {option}: {', '.join(skipped)} skipped, its files not compared)")

    analysis_versions = _parity_module("analysis_versions")
    try:  # the test side's analysis versions are the C++ ones (cache keys in the expected data)
        analysis_versions.check_cpp(ROOT)
        _parity_module("improvements_versions").check_cpp(ROOT)  # D3's key table (PRJ-15) too
    except RuntimeError as exc:
        parser.error(str(exc))

    os.makedirs(root, exist_ok=True)
    logs = os.path.join(root, "logs")
    os.makedirs(logs)
    prepare(root, steps, bool(args.only))
    ctx = {"root": root, "mdatk": mdatk, "mdatk_latest": mdatk_latest, "mdatk_0141": mdatk_0141, "python": args.python,
           "pytest_python": args.pytest_python or args.python, "gui_python": args.gui_python or args.python}
    for key in ("python", "pytest_python", "gui_python"):
        version = subprocess.run([ctx[key], "-I", "-c", "import sys; print(sys.version.split()[0])"],
                                 capture_output=True, text=True)
        print(f"{key.replace('_', ' ')}: {ctx[key]} (Python {version.stdout.strip() or '?'})")
    print(f"MDATK: {mdatk}" + (f"\nMDATK latest: {mdatk_latest}" if mdatk_latest else "")
          + (f"\nMDATK 0.1.4.1: {mdatk_0141}" if mdatk_0141 else "") + f"\nfresh tree: {root}\n")

    total = time.monotonic()
    failed = []
    for step in steps:
        ok, _ = run_step(step, ctx, logs)
        if not ok:
            failed.append(step.name)
    total = time.monotonic() - total

    # compare
    prefixes = sorted({o for s in steps for o in s.outputs})
    committed = [f for f in committed_files(prefixes if args.only else [DATA, *TABLES])
                 if f not in NOT_GENERATED]
    generated_by_steps = [o for s in STEPS for o in s.outputs]
    unaccounted = [f for f in committed if not under(f, generated_by_steps)]
    committed = [f for f in committed if under(f, prefixes)]
    fresh = [f for f in fresh_files(root, prefixes) if f not in DISCARDED]
    missing = sorted(set(committed) - set(fresh))
    extra = sorted(set(fresh) - set(committed))
    differing, tolerated = [], []
    other_kernels = kernels_match(root) is False  # PATH_DEPENDENT results compared with their wider tolerances
    for rel in sorted(set(committed) & set(fresh)):
        old, new = read(os.path.join(ROOT, rel)), read(os.path.join(root, rel))
        if old == new or normalised(rel, old) == normalised(rel, new):
            continue
        if rel in FITTED:
            ok, why = fitted_equal(old, new, other_kernels and rel in PATH_DEPENDENT)
            if ok:
                tolerated.append((rel, why))
                continue
            print(f"(fitted {rel}: beyond the chem tolerance at {why})")
        elif rel in FITTED_TEXT:
            tolerance = FITTED_TEXT[rel] if other_kernels else 0.0
            if _strings_close(old.decode("utf-8"), new.decode("utf-8"), tolerance):
                tolerated.append((rel, "decimals within their last printed digit" +
                                  (f" or {tolerance:g} (other kernels)" if tolerance else "")))
                continue
            print(f"(fitted {rel}: decimals beyond their last printed digit" +
                  (f" or {tolerance:g})" if tolerance else ")"))
        elif rel in FITTED_GUI:
            ok, why = gui_fit_equal(rel, old, new, other_kernels)
            if ok:
                tolerated.append((rel, why))
                continue
            print(f"(fitted {rel}: {why})")
        elif rel == CLI_CASES and other_kernels:
            ok, why = cli_closures_equal(normalised(rel, old), normalised(rel, new))
            if ok:
                tolerated.append((rel, why))
                continue
            print(f"(path-dependent {rel}: differs at {why})")
        elif rel in MACHINE_DEPENDENT or (rel.endswith(".json") and rel.startswith(MACHINE_DEPENDENT_JSON_UNDER)):
            ok, why = numerically_equal(old, new)
            if ok:
                tolerated.append((rel, why))
                continue
            print(f"(machine-dependent {rel}: beyond the tolerance at {why})")
        differing.append((rel, old, new))

    print(f"\n{len(steps)} generators in {total:.0f} s; {len(committed)} committed files compared")
    if not args.only:
        print("not generated, not compared: " + ", ".join(NOT_GENERATED))
    if other_kernels:
        print(f"OTHER KERNELS this CPU's pinned kernels do not give the reference machine's bits (the flips of "
              f"{KERNEL_PROBE} differ); path-dependent results ({', '.join(sorted(PATH_DEPENDENT))}) are "
              f"compared with their wider tolerances (D10 for the fitted helices, evaluation counts within "
              f"{EVALUATIONS_TOLERANCE:.0%}; regenerate_all.py KERNEL_PROBE)")
    for rel, why in tolerated:
        within = ("numbers within the chem tolerance (FITTED)" if rel in FITTED or rel in FITTED_TEXT or rel in FITTED_GUI
                  else "the other kernels' structure check (OTHER KERNELS)" if rel == CLI_CASES
                  else f"numbers within {FLOAT_TOLERANCE:g}")
        print(f"TOLERATED    {rel}: not byte-identical on this CPU (machine-dependent), {within}; {why}")
    for rel in unaccounted:
        print(f"NO GENERATOR {rel} (committed, but written by no step; list it in NOT_GENERATED)")
    for rel in missing:
        print(f"MISSING      {rel} (committed, not written)")
    for rel in extra:
        print(f"UNEXPECTED   {rel} (written, not committed)")
    for rel, old, new in differing:
        print(f"DIFFERS      {rel}")
        sys.stdout.writelines(excerpt(rel, old, new, args.max_diff_lines))
    if failed:
        print("failed generators: " + ", ".join(failed) + f" (logs in {logs})")
    bad = failed or unaccounted or missing or extra or differing
    print("RESULT: " + ("differences found" if bad else "the committed files are what the generators write"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
