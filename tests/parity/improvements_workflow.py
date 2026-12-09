"""MDBridge's deliberate differences in MDATK v0.0.4.1's workflow layer (docs/specs/m7-plan.md
section 5, WG-01 ... WG-21, and the owner decisions D3, D6, D9, D11, D13, D14 of section 7), as
test-side patches of MDATK, so that make_workflow_cases.py, make_workflow_goldens.py and
cli_parity.py record MDBridge's behaviour. Where a later MDATK fixed the item, its design is followed
and named (MDATK's own code, ported); every other byte stays as MDATK v0.0.4.1 writes it.

apply_mdatk() patches the workflow library (idempotent; it applies improvements_chem.apply_mdatk()
and improvements_citations.apply_mdatk() first: the generators read input files with the chem
layer and cite with MDBridge's table); apply_cli() also the `workflow` commands (the child of
cli_parity.py calls both). mask() is the masking of generated texts (D11). Each patch with its id:

  D11    the program in generated files: "written by MDBridge <VERSION>", "MDBridge only writes this
         script", "# --- settings written by MDBridge ---" (every text MDATK builds from PROJECT_ABBREV
         and __version__ in mdatk/workflows, and embed's settings line); the version is written as
         <VERSION> and every date (YYYY-MM-DD) as <DATE> (mask(); MDATK 0.1.2 tests/golden.py
         normalises the same way, VERSION_RE / DATE_RE). Literal "MDATK" texts (messages) stay as MDATK has them,
         except the restraint dictionaries' table and the commands the refinement steps name (RF-01,
         RF-02) and the analysis step's label, "MDBridge analysis" (RF-06, apply_schema_defaults)
  D13    (WG-11) a float setting that is NaN or infinite is refused by Option.coerce: "buffer: expected
         a finite number, got nan" (inf, -inf), so normalise() falls back to the default with that
         warning and the command line reports it; MDATK 0.1.2 has not changed it
  WG-12  an integer setting given as inf / 1e400: "cannot convert float infinity to integer" (Python's
         OverflowError text, raised as the ValueError normalise and the command line report; MDBridge's
         core::Option::coerce already words it so, without the key, as for NaN)
  WG-01  (MDATK 0.1.0) every hand-picked input path in a shell line of a run / run-separate script
         goes through shell_quote (unchanged text for ordinary paths): words of command lines outside
         comments and here-documents; a DISANG file (connected or chosen) whose path has white space is
         an error of the MD step (the mdin namelist cannot hold it): "Restraints (DISANG): pmemd reads
         DISANG= up to the first space, and this path has one: <path>; give the file a path without
         spaces" (keys stages.<k>.distres, input:restraints)
  WG-02  the master script does not call a step that reads (through connections, directly or not)
         from a step with errors: "#   (not run: reads from <label>, which has errors)" (several:
         "<a>, <b>, which have errors") instead of its bash / run-separately lines; `workflow run`
         (apply_cli) reports each selected step with errors ("error: <label> has errors and was not
         run: <errors>"), does not start the steps that read from it ("<label>: not started (it reads
         from a step with errors)"), runs the others and exits 1 (MDATK 0.1.0 cli._run_plan_scripts);
         WR-01: also a selected step that reads from a step with errors outside the selection (MDATK
         0.1.0 runs it)
  WG-03  (MDATK 0.1.2 Plan._check_shared_outputs) an output file that another step writes too is an
         error of the later step: "output 'best': <path> is also written by <label>; give one of them
         another file name" (pairs with the same step number and tag keep MDATK's own error)
  WC-04  (owner decision of 2026-11-29; MDATK 0.1.2 still writes TOP="<path>") amber-md's scripts set the
         topology with shell_quote when its path has a character double quotes do not protect ('$', '"', '`',
         '\\'): TOP='/a $b/x.parm7' (MDATK: TOP="/a $b/x.parm7", which the shell expands); every other path keeps
         TOP="<path>"
  WG-04  (MDATK 0.1.0) a stage in segments with a temperature ramp ramps in its first segment only:
         segments 2-N read <stage>-cont.in, the stage without the ramp (temp0, no TEMP0 schedule)
  WG-05  (MDATK 0.1.0) a stage named like another stage's segment run (<stage>-001 ...) or its
         continuation input (<stage>-cont) is an error naming both: "stages eq (segment 1) and eq-001
         would write the same files (<project>_<NN>_eq-001_…): rename one of them"
  WG-06  (MDATK 0.1.0 count_solute_residues) the solute residue count behind the default restraint
         mask :1-N counts residues as tleap reads them: a new residue wherever the name, chain or number
         changes or a TER intervenes; water names of the PDB preparation (prep_pdb.WATERS) are solvent
  WG-07  (MDATK 0.1.0) FARFAR2 and SimRNA run scripts end with "ERROR: every rna_denovo / SimRNA run
         failed (see above)" and status 1 when every run failed, and warn "WARNING: N of M ... runs
         failed (see above): their models / trajectories are missing" otherwise (a failed run returns 1
         and is counted in a temporary folder)
  WG-08  (MDATK 0.1.0) SimRNA clustering: `REF=$(ls ... | head -n 1 || true)`: a SIGPIPE of ls under
         pipefail no longer ends the script without a message
  WG-09  (MDATK 0.1.0) each script removes the outputs of an earlier run first: the SimRNA clusters and
         models ("rm -f <all>_thrs*_clust* <project>_<NN>_model-[0-9]*_<stamp>.pdb"), the FARFAR2
         models and their list, the RNAMake design PDBs, the VMD movie frames
  WG-10  (MDATK 0.1.0) a secondary-structure file with the dot-bracket line only and no sequence typed:
         "the secondary-structure file has no sequence line: type the sequence" (keys sequence,
         input:<port>) in every step that reads one (amber-restraints, simrna, phenix-rsr)
  WG-19  (MDATK 0.1.0) the FARFAR2 models script annotates every extracted model with DSSR: the loop
         globs <project>_<NN>_model-[0-9]*_<stamp>.pdb (0.0.4.1's model-[0-9][0-9] left out models 100 on)
  WG-20  (MDATK 0.1.0) a SimRNA step without clustering writes its output 'trajectory' itself: its run
         script ends with "# all replica trajectories of all runs", cat runs/r*/*.trafl > <all>.trafl and
         the check that it was written (0.0.4.1 promised the file, and only the clustering script wrote it)
  WG-21  (MDATK 0.1.0 gmx_posre.is_nucleic) the GROMACS position-restraint helper takes the L-DNA residue
         names LDA LDC LDG LDT (and their terminal / N variants) for nucleic acid: an L-DNA strand got no
         restraints; every name recognised before is recognised as before (the helper's only change, D4)
  WG-23  (milestone 8; MDATK 0.0.16 helix_dist, unchanged in 0.1.2) the helix restraints read DNA and L-DNA
         topologies: base_letter strips every R / L / D prefix (LDG5 -> G) and same_base matches a T of the
         topology with the U of the secondary structure, in helix_dist's functions (the plan-time DISANG
         file, the topology check, `workflow restraints`) and in the helper text amber-restraints writes
         (HELIX_PATCHES, the texts of tools/extract_workflow_helpers.py PATCHES["helix"])
  WG-24  (milestone 8; MDBridge's own, MDATK 0.1.2 unchanged) `workflow restraints` with an error issue
         (r1 <= r2 <= r3 <= r4 does not hold) or no restrainable pair prints the issues ("ERROR: the
         secondary structure contains no restrainable base pairs" instead of its WARNING) and exits 1
         without writing the file (apply_cli)
  GV-01  (MDBridge's own) a residue group's colour that is not "#" and six hexadecimal digits is drawn
         grey in the VMD script, as one of another length already is (MDATK: int(c, 16) raised a
         ValueError, so the step wrote no files; unchanged in 0.1.2)
  GV-02  (MDATK 0.0.10 vmd.residue_selection, unchanged in 0.1.2) the VMD script keeps a residue
         group's chain qualifiers: "A:30-40" is "chain A and resid 30 to 40" (0.0.4.1 dropped the
         chain, so a group of chain A coloured every chain's residues 30-40), items of several chains
         and unqualified ones "(resid 1 to 12) or (chain A and resid 30 to 40)"; residue numbers are
         ASCII digits (Python's regular expressions also took other scripts' digits, which VMD cannot read)
  WG-18  (D6) the structure builder's script starts MDBridge, "$MDBRIDGE" build ..., unless the step's
         Python setting names another interpreter (then MDATK's "<python> -m mdatk" stays); the plan
         summary records the program under each step that runs it (see D3)
  TERM-05 an empty Python setting of the structure builder is no error ("give the Python interpreter"): it
         runs MDBridge's builder, as python3
  D3     the amber-build L-RNA naming and the restraint dictionaries' renaming run MDBridge instead of
         MDATK's embedded copies of pdbtools.py / dictionaries.py (no such helper file is written):
         "$MDBRIDGE" pdb clean ... / "$MDBRIDGE" dict finish ... with MDATK's arguments, their checks
         "ERROR: mdbridge pdb clean did not write ..." / "mdbridge dict finish"; every script that runs
         MDBridge sets, after its header (and environment lines):
             # MDBridge: the mdbridge program on PATH, unless MDBRIDGE names another
             MDBRIDGE="${MDBRIDGE:-mdbridge}"
         (D6: an AppImage writes its own path instead of mdbridge; not in these cases), and the plan
         summary adds, after the step's "Type:" line (which gets Markdown's two trailing spaces):
             MDBridge: `mdbridge` from PATH (MDBRIDGE in the scripts overrides it)
  D9     (MDATK 0.0.5 / 0.0.5.1 / 0.0.11, physics fixes) amber-build:
         * "Separate HO and O2 Lennard-Jones types first" (split_types) is on by default, and with it
           off a solvated NBfix19 build warns (0.0.5.1's warning instead of 0.0.4.1's info);
         * L-RNA atom types (lrna_types) take TYPE or TYPE:REFERENCE; with microMg / nanoMg every
           L-RNA type gets the Mg2+ pair term of its D-RNA twin (LD and LE as OS, LH as OH by default),
           written after the CP lines ("# non-standard atom types (e.g. an L-RNA library) with the
           terms of their chemical twin", "# LD as OS", changeLJPair ...); a type without a reference is
           an error, the mapping an info; the L-RNA fixes no longer depend on MDATK naming the L
           residues (an input PDB may carry L names already); 0.0.5's messages, except that the
           warning about atom types of extra libraries / parameter files (0.0.5 words it with its
           topology check, which D9 leaves for later) reads: "the <set> pair terms cover the 27
           parmBSC0χOL3 RNA atom types and the L-RNA atom types; other atom types of extra residue
           libraries or parameter files keep the plain combination rule with Mg²⁺", and the CP note
           is 0.0.5's info;
         * the microMg / nanoMg frcmod defines the ion's terms for both type names, Mg2+ and MG;
         * a two-pass build leaves Mg2+ lines (:MG) of the extra ParmEd commands out of the dry pass;
         * the lanthanide trap: with the input PDB present and L residues in it, the names MDATK
           writes for them must be units of the own libraries (Extra residue libraries, loadOff lines
           before loadpdb, units assigned with NAME = ...) or mapped onto one with addPdbResMap;
           otherwise an error with the map line to add (MDATK 0.0.11 _check_lrna_names, its texts with
           "MDATK" as MDATK words them; the warning for a structure of an earlier step is not ported)
  WG-22  amber-build with TIP4P-D water (DESRES's): AmberTools' leaprc.water.tip4pd loads
         frcmod.ions_charmm22 (Beglov & Roux 1994), so the step cites ions_charmm22 instead of ions_jc /
         ions_lm126 and its water check starts with the info "TIP4P-D: leaprc.water.tip4pd loads the
         CHARMM22 ion parameters ..." (with "; Mg²⁺ with the 12-6 model is CHARMM22's ..." when Mg²⁺ is
         added with the 12-6 model); no MDATK version has it (MDBridge's own)
  AM-03  amber-build with an own CP frcmod and NBfix19: a warning after the CP checks that the HO-OS pair
         also acts on the ribose O4' (OS), which the published NBfix19 pairs leave out (MDBridge's own)
  CH-23  (MDATK 0.1.3 citations.helix_resources) the structure-builder step cites the RNA triple helices
         (pdb-triplexes) for the Hoogsteen duplex and the pyrimidine-motif triplex, as the command line does
  CH-24  (MDATK 0.1.3) the structure-builder step's port data counts the CH a helix build writes
         (protonated_c); amber-build checks the structure for CH (after the virtual residues): an error
         unless an own library has a CH unit or addPdbResMap maps it (_protonated_issues)
  AM-06  (MDATK 0.1.3) the ParmEd input's NBfix19 comment gives the full reference of the paper the pair
         values come from (Mlynsky et al., JCTC 2026, doi:10.1021/acs.jctc.6c00924) and the option's help
         names both papers and docs/NBFIX19.md (apply_schema_defaults: amber.NBFIX19_LINES, the tooltip)
  WC-01  `workflow generate --set` of an unknown setting names MDBridge's command: "vmd has no setting 'x'
         (see: mdbridge workflow tools vmd)" (apply_cli)
  WC-03  (MDATK 0.1.2 projectfile.edit_workflow) `workflow template` and the stamp `workflow write` saves
         re-read the project and write it back under one lock (a parameter log is refused first, as save()
         refuses it), so the lock file exists also when the edit fails (apply_cli)
  D14    (WG-13) `workflow run` first generates each selected step's files and compares them with
         the files on disk (dates and the version masked); a step whose files differ or are missing
         is reported, "error: step 03: its files on disk were written with other settings; write the
         plan first" (missing: "... its files are not written yet; write the plan first"), and nothing
         runs (exit 1), unless --force (a new option of `workflow run`) runs them anyway

  RF-01  (W2-D; milestone 6 D13: messages that name the program say MDBridge) the restraint
         dictionaries' SMILES table is MDBridge's: "SMILES of 0A5 (MDBridge table)", "# 0A5: ... - SMILES
         from the MDBridge table", "XYZ is not in MDBridge's table: ...", "(use the MDBridge table for
         the phosphodiester form)"
  RF-02  (W2-D; milestone 6 D13) the refinement steps' fixes name MDBridge's commands: "convert with
         'mdbridge pdb clean --scheme ccd' first", "... with 'mdbridge pdb clean --scheme ccd'", "annotate
         it with 'mdbridge pdb annotate'"
  RF-05  (W2-D; MDATK 0.1.2 refine.model_report / model_issues, without 0.1.x's builder port data) the
         L-DNA names MDBridge reads (NA-01): the CCD's 0DA 0DC 0DG 0DT are CCD entries (the info line,
         no 'not recognised' warning); DNA names the CCD lacks and L-DNA sugars with D-DNA names get
         0.1.2's warnings, whose fix reads "rename them to the CCD components DA, DC, DG, DT (L-DNA: 0DA,
         0DC, 0DG, 0DT; no 5'/3' variants) first: 'mdbridge pdb clean' renames RNA only"
  RF-03  (W2-D; CH-14) Phenix's stacking from the annotation: "the annotation has no STACK records (they
         come from MDATK's barnaba engine; 'mdbridge pdb annotate' writes none)"

Not patched here: WG-14 (Windows file locks), WG-16 (ending programs a script left running) and
D12 (Windows does not run scripts) are behaviour of the writer and the runner, tested in C++; WG-15
(New stamp) is new_stamp_after() below, used by make_workflow_cases.py; WG-17 (a warning for a
Windows path in a script for Linux) appears only on Windows and is tested in C++.
"""

from __future__ import annotations

import datetime as _real_dt
import os
import re
import sys
import types

NAME = "MDBridge"
VERSION = "<VERSION>"
DATE = "<DATE>"
VERSION_RE = re.compile(r"\b(MDBridge|MDATK|mdatk|mdbridge) \d+\.\d+\.\d+(?:\.\d+)?(?:[-+][0-9A-Za-z.]+)?")
DATE_RE = re.compile(r"\b20\d\d-\d\d-\d\d\b")
# WG-30 (D3): the version check after the assignment (the writing version masked as mask() masks it)
MDBRIDGE_LINES = ["# MDBridge: the mdbridge program on PATH, unless MDBRIDGE names another",
                  'MDBRIDGE="${MDBRIDGE:-mdbridge}"',
                  'MDBRIDGE_VERSION="$("$MDBRIDGE" --version)" || { echo "ERROR: MDBridge cannot be run ($MDBRIDGE): '
                  'install it, or set MDBRIDGE to the program" >&2; exit 1; }',
                  'echo "$MDBRIDGE_VERSION"',
                  f'case "$MDBRIDGE_VERSION" in "mdbridge {VERSION} "*) ;; *) echo "WARNING: this script was written by '
                  f'mdbridge {VERSION}; $MDBRIDGE is $MDBRIDGE_VERSION" >&2 ;; esac',
                  ""]
MDBRIDGE_SUMMARY = "MDBridge: `mdbridge` from PATH (MDBRIDGE in the scripts overrides it)"
MDBRIDGE_WORD = '"$MDBRIDGE"'

_applied = False
_applied_cli = False


def mask(text: str) -> str:
    """D11: the version after the program's name and dates, as tests/golden.py of MDATK 0.1.2 masks them."""
    text = VERSION_RE.sub(lambda m: f"{m.group(1)} {VERSION}", text)
    return DATE_RE.sub(DATE, text)


def _sub(text: str, old: str, new: str, count: int = 1) -> str:
    """text with `old` replaced (it must occur at least `count` times: MDATK's text is pinned)."""
    if text.count(old) < count:
        raise AssertionError(f"MDATK's text changed: {old!r} not found")
    return text.replace(old, new)


def apply_mdatk():
    global _applied
    if _applied:
        return
    _applied = True
    here = os.path.dirname(os.path.abspath(__file__))
    if here not in sys.path:
        sys.path.insert(0, here)
    import improvements_chem
    import improvements_citations

    improvements_chem.apply_mdatk()
    from mdatk import citations

    if citations.pipeline_resources is not improvements_citations.pipeline_resources:  # (not applied yet)
        improvements_citations.apply_mdatk()
    _patch_names()
    _patch_coerce()
    _patch_secondary_structure()
    _patch_amber_build()
    _patch_wg22()
    _patch_am03()
    _patch_amber_md()
    _patch_b1_gromacs()
    _patch_modelling()
    _patch_vmd_groups()
    _patch_builder()
    _patch_dicts()
    _patch_refine_names()
    _patch_plan()
    _patch_helix()
    _patch_subcommands()
    _patch_wg33()
    _patch_term03()
    _patch_a2()


# ---------------------------------------------------------------------------------------------
# D11

class _Today:
    def isoformat(self):
        return DATE


class _Date:
    @staticmethod
    def today():
        return _Today()


_DT = types.SimpleNamespace(date=_Date, datetime=_real_dt.datetime, timedelta=_real_dt.timedelta)


def _patch_names():
    from mdatk.workflows import (amber, base, dictstep, farfar2, gromacs, plan, refine, runner,  # noqa: F401
                                 scripts, vmd)

    for module in (amber, base, dictstep, farfar2, gromacs, plan, refine, runner, vmd):
        if hasattr(module, "PROJECT_ABBREV"):
            module.PROJECT_ABBREV = NAME
        if hasattr(module, "__version__"):
            module.__version__ = VERSION
    base._dt = _DT
    plan._dt = _DT
    embed = scripts.embed

    def embed_named(module, constants, call, doc, imports=()):
        return _sub(embed(module, constants, call, doc, imports), "# --- settings written by MDATK ---",
                    f"# --- settings written by {NAME} ---")

    scripts.embed = embed_named
    for module in (amber, gromacs):
        if hasattr(module, "embed"):
            module.embed = embed_named


# ---------------------------------------------------------------------------------------------
# The schema changes alone, for the generators that record MDATK's schema and normalisation without
# the rest of the workflow patches (tools/gen_step_types.py: the defaults; make_step_type_cases.py:
# coerce and normalise; make_workflow_goldens.py: the defaults). Both are idempotent.

def apply_schema_defaults():
    """D9 (MDATK 0.0.5.1): "Separate HO and O2 Lennard-Jones types first" (amber-build split_types)
    is on by default. RF-06 (owner decision of 2026-11-28): the analysis step (key mdatk) is labelled
    "MDBridge analysis"."""
    from mdatk.workflows import amber, misc
    from mdatk.workflows.schema import Option

    for section in amber.AmberBuildTool.sections:
        for opt in section.options:
            if opt.key == "split_types":
                opt.default = True
        keys = [o.key for o in section.options]
        if "strip_water" in keys and "drop_virtual" not in keys:  # WG-29 (MDATK 0.0.12's option)
            section.options.insert(keys.index("strip_water") + 1, Option(*DROP_VIRTUAL[:4], DROP_VIRTUAL[4],
                                                                        requires={"prep": True}))
    for section in amber.AmberRestraintsTool.sections:  # WG-28: the script runs mdbridge, not python3
        for opt in section.options:
            if opt.key == "env_setup" and opt.placeholder == RESTRAINTS_ENV_OLD:
                opt.placeholder = RESTRAINTS_ENV_NEW
    misc.AnalysisTool.label = "MDBridge analysis"  # RF-06
    schema_0141()  # WG-35 ... WG-39 (milestone 9 A2: MDATK 0.1.4's schema)
    nbfix19_texts()  # AM-06
    mdbridge_schema_texts()  # TERM-03 (before TERM-01: a replaced text may have said "folder")
    _schema_terms()


# TERM-03 (MDBridge's own; MDATK 0.1.3 unchanged): the step types' texts name MDBridge where MDBridge does the
# work, and its commands instead of MDATK's; option keys and values stay. (step type, option key or "" for the
# type, field, MDATK's text, MDBridge's)
SCHEMA_TEXTS = [
    ("structure-builder", "", "label", "Structure builder (MDATK)", "Structure builder (MDBridge)"),
    ("structure-builder", "scheme", "tooltip", "Name scheme of mdatk.pdbtools.",
     "Residue names the builder writes: the name schemes of 'mdbridge pdb clean --scheme'."),
    ("structure-builder", "env_setup", "placeholder", "conda activate mdatk",
     "export PATH=$HOME/bin:$PATH   (only mdbridge is needed)"),  # as amber-restraints (WG-28)
    ("structure-builder", "python", "tooltip",
     "Interpreter that can import MDATK. From the standalone AppImage / Windows build the script calls that "
     "program itself instead.",
     "python3 (the default) or empty: the script runs MDBridge's own builder ('mdbridge build'; MDBridge on PATH, "
     "or the AppImage that wrote the plan). Any other interpreter runs MDATK's builder instead ('<python> -m "
     "mdatk build') and must be able to import MDATK."),  # TERM-05: or empty
    ("restraint-dicts", "program", "tooltip",
     "acedrg (CCP4) or phenix.elbow (Phenix) builds the restraints from the SMILES; MDATK then renames the "
     "atoms to the CCD names the model uses.",
     "acedrg (CCP4) or phenix.elbow (Phenix) builds the restraints from the SMILES; MDBridge then renames the "
     "atoms to the CCD names the model uses ('mdbridge dict finish')."),
    ("phenix-rsr", "pairs_source", "tooltip", "('mdatk pdb annotate')", "('mdbridge pdb annotate')"),
    ("vmd", "", "description", "per residue group (MDATK colours)", "per residue group (in the groups' colours)"),
    ("vmd", "group_colors", "tooltip", "One representation per MDATK residue group in its colour",
     "One representation per residue group of the project in its colour"),
    ("amber-build", "lrna", "tooltip", "Runs the PDB tools that MDATK copies into the step folder (replaces "
     "to_lrna.sh)", "Runs 'mdbridge pdb clean --scheme amber' (replaces to_lrna.sh)"),
    ("amber-build", "pbradii", "tooltip", "MDATK's leaprc files do not change it",  # WG-37 (MDATK 0.1.4's option)
     "the leaprc files the build sources do not change it"),
    # WG-45, WG-46 (milestone 9 B1, MDATK 0.1.4.1's options): MDBridge runs the scripts and reports the waiting step
    ("amber-md", "waiting_exit", "tooltip", "MDATK (and the plan's master script) reports",
     "MDBridge (and the plan's master script) reports"),
    ("gromacs", "waiting_exit", "tooltip", "MDATK (and the plan's master script) reports",
     "MDBridge (and the plan's master script) reports"),
    ("amber-md", "conda_separate", "tooltip", "only when MDATK runs it on this computer",
     "only when MDBridge runs it on this computer"),
    ("gromacs", "conda_separate", "tooltip", "only when MDATK runs it on this computer",
     "only when MDBridge runs it on this computer"),
]


def mdbridge_schema_texts():
    """TERM-03: SCHEMA_TEXTS in MDATK's step types (a part of the text replaced where the entry gives one).
    Idempotent."""
    from mdatk.workflows import registry

    for tool, key, field, old, new in SCHEMA_TEXTS:
        t = registry.TOOLS[tool]
        target = type(t) if not key else next((o for sec in t.sections for o in sec.options if o.key == key), None)
        if target is None:  # an option of a later MDATK that schema_0141() adds (WG-37), not added here
            continue
        text = getattr(target, field)
        if new in text:
            continue
        if old not in text:
            raise AssertionError(f"MDATK's text changed: {tool} {key} {field}: {old!r} not found")
        setattr(target, field, text.replace(old, new))


# Milestone 9 A2 (MDATK 0.1.4.1's schema, its own code ported; docs/DIFFERENCES.md WG-35 ... WG-39)
ANY = "__any__"  # schema.ANY of 0.1.4: a requirement that holds when any one of its alternatives does


def requirements_met(requires, values):
    """schema.requirements_met of MDATK 0.1.4 (with ANY)."""
    for key, wanted in requires.items():
        if key == ANY:
            if not any(requirements_met(alt, values) for alt in wanted):
                return False
            continue
        have = values.get(key)
        if wanted is True:
            if not have:
                return False
        elif wanted is False:
            if have:
                return False
        elif isinstance(wanted, (tuple, list, set, frozenset)):
            if have not in wanted:
                return False
        elif have != wanted:
            return False
    return True


# WG-36: the tempi option of 0.1.4 (amber.py STAGE_OPTIONS)
TEMPI_TOOLTIP = ("Temperature of the new velocities (K). Unused, and greyed out, when the stage continues the previous "
                 "stage's velocities (Velocities: Continue), unless the temperature is ramped: the ramp starts at tempi.")
TEMPI_REQUIRES = {"kind": "md", ANY: ({"restart": ("auto", "new")}, {"ramp": True})}
# WG-36: the stage templates' velocities of 0.1.4 (heating New, equilibration and production Continue)
STAGE_RESTART = {"heat": "new", "heat-ramp": "new", "eq": "continue", "eq-free": "continue", "prod": "continue",
                 "prod-free": "continue"}
# WG-37: the amber-build option of 0.1.4 (amber.py PBRADII_CHOICES and the option), after mg_cl_pair
PBRADII_CHOICES = [("default", "tleap's default (mbondi)"), ("mbondi3", "mbondi3 (GBn2, igb=8)"),
                   ("mbondi2", "mbondi2 (OBC, igb=2 / 5)"), ("mbondi", "mbondi (HCT, igb=1)"),
                   ("bondi", "bondi (GBn, igb=7)"), ("amber6", "amber6 (old)")]
LEAP_DEFAULT_PBRADII = "mbondi"
PBRADII = ("pbradii", "GB radii (PBRadii)", "choice", "default",
           "The intrinsic radii tleap writes into the topology (RADII, named in RADIUS_SET) for generalized "
           "Born implicit solvent; explicit-water runs do not use them. Each GB model was parametrised with "
           "one set (Amber manual): mbondi3 for GBn2 (igb=8, with parameters refined for nucleic acids), mbondi2 "
           "for OBC (igb=2 / 5), mbondi for HCT (igb=1), bondi for GBn (igb=7). Written as 'set default "
           "PBRadii …' before loadpdb. Default: no line, tleap's own default (mbondi; MDATK's leaprc files "
           "do not change it). For an implicit-solvent run choose the water model 'none'.")
PBRADII_LINE = re.compile(r"^\s*set\s+default\s+PBRadii\s+(\w+)", re.I | re.M)
# WG-38: 0.1.4's water molarity in the Extra salt pairs tooltip (55.5 M before)
SALT_TOOLTIP_OLD = "Additional cation/Cl⁻ pairs (≈ concentration [M] × number of waters / 55.5)."
SALT_TOOLTIP_NEW = "Additional cation/Cl⁻ pairs (≈ concentration [M] × number of waters / 55.4)."
# WG-39: the file kinds of 0.1.4 (schema.FILE_KINDS), after nc; 0.1.4's `table` comes with the steps that use it
NEW_FILE_KINDS = [("dcd", ("DCD trajectory", (".dcd",))), ("state", ("OpenMM state (XML)", (".xml",)))]


def schema_0141_texts():
    """The help texts of schema_0141() alone (the comments of options 0.0.4.1 has, as MDBridge writes them; for the
    generators that record MDATK's project files with MDBridge's comments): tempi (WG-36) and 55.4 M (WG-38).
    Idempotent."""
    from mdatk.workflows import amber

    for opt in amber.STAGE_OPTIONS:
        if opt.key == "tempi":
            opt.tooltip = TEMPI_TOOLTIP
    for section in amber.AmberBuildTool.sections:
        for opt in section.options:
            if opt.key == "salt_pairs" and opt.tooltip == SALT_TOOLTIP_OLD:
                opt.tooltip = SALT_TOOLTIP_NEW
    schema_b1_texts()  # WG-42


def schema_0141():
    """MDATK 0.1.4's schema in 0.0.4.1's step types (idempotent): schema.ANY in requirements_met (WG-35), tempi
    greyed while a stage continues the velocities and the stage templates' velocities (WG-36), amber-build's GB
    radii (WG-37), 55.4 M (WG-38), the file kinds dcd and state, DCD trajectories for the analysis and VMD steps
    (WG-39)."""
    from mdatk.workflows import amber, misc, schema, vmd
    from mdatk.workflows.schema import Option

    if getattr(schema, "ANY", None) != ANY:
        schema.ANY = ANY
        schema.requirements_met = requirements_met  # Option.is_enabled reads the module's name
    schema_0141_texts()
    for opt in amber.STAGE_OPTIONS:
        if opt.key == "tempi":
            opt.requires = dict(TEMPI_REQUIRES)
    for section in amber.AmberMDTool.sections:
        if section.key == "stages":
            section.templates = [(tid, label, values if "restart" in values or tid not in STAGE_RESTART
                                  else dict(restart=STAGE_RESTART[tid], **values))
                                 for tid, label, values in section.templates]
    for section in amber.AmberBuildTool.sections:
        keys = [o.key for o in section.options]
        if "mg_cl_pair" in keys and "pbradii" not in keys:
            section.options.insert(keys.index("mg_cl_pair") + 1, Option(*PBRADII, choices=PBRADII_CHOICES))
    if "dcd" not in schema.FILE_KINDS:
        items = list(schema.FILE_KINDS.items())
        at = [k for k, _v in items].index("nc") + 1
        items[at:at] = NEW_FILE_KINDS
        schema.FILE_KINDS.clear()  # in place: the modules hold the dict
        schema.FILE_KINDS.update(items)
        for section in misc.InputFileTool.sections:
            for opt in section.options:
                if opt.key == "kind":
                    opt.choices = [(k, v[0]) for k, v in schema.FILE_KINDS.items()]
    for tool in (misc.AnalysisTool, vmd.VMDTool):
        for port in tool.inputs:
            if port.name == "trajectory" and "dcd" not in port.kinds:
                port.kinds = tuple(port.kinds) + ("dcd",)
    schema_b1()  # WG-42 ... WG-46 (milestone 9 B1: MDATK 0.0.13's stage model, as 0.1.4.1 has it)


# Milestone 9 B1 (MDATK 0.0.13's Amber MD stage model as 0.1.4.1 has it, its own code ported; docs/DIFFERENCES.md
# WG-42 ... WG-47): the stage options separate / export / dry / dry_pdb, the step's waiting exit and the conda lines
# of the separate script (MDATK_LOCAL, 'Conda in the separate script on a cluster too')
AUTO_YES_NO = [("auto", "Auto"), ("yes", "Yes"), ("no", "No")]
PRODUCTION_TOOLTIP = (
    "Shorthand for a production run, through the Auto settings below: the stage goes into the separate production "
    "script (with the step's 'Separate production script'), its trajectory is passed on to analysis / visualisation "
    "steps, and with the step's 'Dry, imaged production trajectory' it is dried into dry-prod.nc unless it has a dry "
    "label of its own. 'Run in the separate script' and 'Pass the trajectory on' set to Yes or No override it.")
STAGE_OPTIONS_B1 = [
    ("separate", "Run in the separate script", "choice", "auto",
     "Auto: in the step's separately run script (e.g. on a cluster) when it is a 'Production stage' and the step's "
     "'Separate production script' is on, otherwise in the main script. Yes: in the separate script, also when it is "
     "no production stage or that step option is off. No: in the main script. The main script runs the stages before "
     "the first separate one, waits for the separate script, then runs the rest, so the separately run stages must "
     "follow one another (a stage of the main script between two of them is an error).", {}),
    ("export", "Pass the trajectory on", "choice", "auto",
     "Whether the stage's trajectory goes out on the step's 'Trajectory' output to analysis / visualisation steps. "
     "Auto: when it is a 'Production stage' (with Auto on every stage and no production stage with frames, the last MD "
     "stage with a trajectory goes out, as before). Yes / No: always / never, whatever 'Production stage' says; once a "
     "stage says Yes or No, no other stage goes out in place of the ones asked for. Yes needs trajectory frames "
     "(ntwx > 0).", {}),
    ("dry", "Dry trajectory label", "text", "",
     "A label of letters, digits, '-' and '_' (empty: none): cpptraj autoimages this stage's trajectory, strips the "
     "step's 'Strip mask (trajectory)' and writes <project>_<step>_dry-<label>.nc (and the dry topology) right after "
     "the stage, in its script; stages with the same label are concatenated, in stage order, into one file with an "
     "output of its own. Needs trajectory frames (ntwx > 0). The label 'prod' joins the step's dry production "
     "trajectory (dry-prod.nc). A label takes precedence over the step's 'Dry, imaged production trajectory', which "
     "covers the production stages without one. Reserved: pdb, topology, trajectory and labels starting with pdb_ "
     "(names of the step's other dry outputs). In a project file, dry = true names it after the stage (false: none).",
     {"placeholder": "e.g. relax1"}),
    ("dry_pdb", "Dry PDB of its last frame", "bool", False,
     "Right after the stage, cpptraj strips the step's 'Strip mask' from its final restart and writes "
     "<project>_<step>_dry-<stage>.pdb, with an output of its own - e.g. the structure at the top of a heating ramp. "
     "Independent of the step's 'Dry PDB before production'; needs no trajectory frames.", {}),
]
WAITING_STATUS = 75
WAITING_EXT = ".waiting"
WAITING_EXIT = ("waiting_exit", "While the separate script has not finished", "radio", "status",
                f"What the main script does while the step's separately run script has not finished. Exit status "
                f"{WAITING_STATUS}: it stops with that status ('waiting'), which a batch scheduler counts as a failure "
                f"(sbatch --dependency=afterok cancels the jobs submitted after it, e.g. the separate script). Exit 0 + "
                f"{WAITING_EXT} file: it leaves <main script>{WAITING_EXT} beside itself and exits 0, so those jobs "
                f"start; the file is removed when the script starts and when it finishes. MDATK (and the plan's master "
                f"script) reports the step as waiting either way and does not start the steps after it.")
WAITING_EXIT_CHOICES = [("status", f"Exit status {WAITING_STATUS}"), ("file", f"Exit 0 + {WAITING_EXT} file")]
LOCAL_VAR = "MDATK_LOCAL"
SEPARATE_CONDA = ("conda_separate", "Conda in the separate script on a cluster too", "bool", False,
                  "The separately run script (production, e.g. on a cluster) activates the conda environment only when "
                  f"MDATK runs it on this computer (RNAdo's 'Also run the scripts marked run separately here', or "
                  f"{LOCAL_VAR}=1 bash <script>); a cluster job skips it, as clusters set up their own programs (the "
                  "Setup commands run everywhere). Tick to activate it on the cluster too. With a Cluster job header "
                  "the step's main script skips it as well while the job runs it (in the job, the cluster's modules "
                  "set up the programs).")
# (step type, option key, MDATK v0.0.4.1's help, 0.1.4.1's): the help of options 0.0.4.1 has that B1 changed
B1_TEXTS = [
    ("amber-md", "separate_production", "Production stages go into their own script (e.g. to run them on a cluster).",
     "Production stages go into their own script (e.g. to run them on a cluster). A stage's 'Run in the separate "
     "script' set to Yes or No takes precedence for that stage."),
    ("amber-md", "dry_pdb", "cpptraj strips water and ions from the last restart of the main script (before the "
     "production script) - for a visual check of the equilibrated structure.",
     "cpptraj strips water and ions from the last restart of the main script (before the production script) - for a "
     "visual check of the equilibrated structure. Any MD stage can write one of its own as well ('Dry PDB of its last "
     "frame')."),
    ("amber-md", "strip_mask", "cpptraj mask of atoms removed in the dry PDB / trajectory.",
     "cpptraj mask of atoms removed in the dry PDBs (this one and those of stages)."),
    ("amber-md", "dry_traj", "cpptraj autoimage + strip of the production trajectories (and the matching dry "
     "topology) for visualisation.",
     "cpptraj autoimage + strip of the production trajectories (and the matching dry topology) for visualisation, "
     "concatenated into dry-prod.nc. A production stage with a dry label of its own goes into that label's file "
     "instead; a stage labelled 'prod' joins this one."),
    ("amber-md", "dry_mask", "cpptraj mask removed from the dry trajectory.",
     "cpptraj mask removed from the dry trajectories (the production one and those of stage dry labels)."),
]


def schema_b1_texts():
    """B1's help of options v0.0.4.1 has (WG-42): 'Production stage' and the step's final-structure options, as
    0.1.4.1 words them; the comment of a step-level setting from the step's own option, never from a stage
    option of that key (WG-47, MDATK 0.1.4.1 projectfile._tool_option). Idempotent."""
    from mdatk import projectfile
    from mdatk.workflows import amber, registry

    if not getattr(projectfile._tool_option, "b1", False):
        def _tool_option(tool_name, key):
            """MDATK 0.1.4.1's: a repeated section's options belong to its records, never to the step, even when a
            step option shares the key (amber-md's dry_pdb of a stage and of the step)."""
            tool = projectfile._tool(tool_name)
            if tool is None:
                return None
            for s in tool.sections:
                if s.repeat:
                    if s.key == key:
                        return s
                    continue
                for o in s.options:
                    if o.key == key:
                        return o
            return None

        _tool_option.b1 = True
        projectfile._tool_option = _tool_option
    for opt in amber.STAGE_OPTIONS:
        if opt.key == "production":
            opt.tooltip = PRODUCTION_TOOLTIP
    for tool, key, old, new in B1_TEXTS:
        for section in registry.TOOLS[tool].sections:
            for opt in section.options:
                if opt.key == key and opt.tooltip == old:
                    opt.tooltip = new


def schema_b1():
    """B1's schema (WG-42, WG-45, WG-46; MDATK 0.1.4.1's options): the stage options of Amber MD after 'Production
    stage', the step's waiting exit after 'Separate production script' (GROMACS: only with it), the conda option
    of the separate script at the end of both steps' Environment, and the strip masks needed by stages too (no
    longer greyed with the step's own dry options off). Idempotent."""
    import dataclasses

    from mdatk.workflows import amber, gromacs
    from mdatk.workflows.schema import Option

    schema_b1_texts()
    keys = [o.key for o in amber.STAGE_OPTIONS]
    if "separate" not in keys:
        at = keys.index("production") + 1
        md = {"kind": "md"}
        new = [Option(key, label, kind, default, tooltip, requires=dict(md),
                      **(dict(choices=list(AUTO_YES_NO)) if kind == "choice" else {}), **extra)
               for key, label, kind, default, tooltip, extra in STAGE_OPTIONS_B1]
        amber.STAGE_OPTIONS[at:at] = new  # in place: the stages section holds the list
    for tool, after, requires in ((amber.AmberMDTool, "separate_production", None),
                                  (gromacs.GromacsTool, "separate_production", {"separate_production": True})):
        for section in tool.sections:
            keys = [o.key for o in section.options]
            if after in keys and "waiting_exit" not in keys:
                opt = Option(*WAITING_EXIT, choices=list(WAITING_EXIT_CHOICES))
                if requires:
                    opt = dataclasses.replace(opt, requires=dict(requires))
                section.options.insert(keys.index(after) + 1, opt)
            if section.key == "environment" and "conda_separate" not in keys:
                section.options.append(Option(*SEPARATE_CONDA))
    for section in amber.AmberMDTool.sections:
        for opt in section.options:
            if opt.key in ("strip_mask", "dry_mask"):
                opt.requires = {}


# AM-06 (MDATK 0.1.3, amber.py): the NBfix19 option's help and the ParmEd comment name the paper of the pair values
NBFIX19_TOOLTIP_OLD = ("Off-diagonal Lennard-Jones terms for -NH...N- and -OH...O(phosphate) pairs "
                       "(Kuehrova & Mlynsky JCTC 2019; Mlynsky et al. 2026). The masks assume OL3 + CP.")
NBFIX19_TOOLTIP_NEW = ("Off-diagonal Lennard-Jones terms for -NH...N- and -OH...O(phosphate) pairs with the pair "
                       "values of Mlýnský et al., JCTC 2026, replacing gHBfix19 (Kührová et al., JCTC 2019); see "
                       "docs/NBFIX19.md. The masks assume OL3 + CP.")


def nbfix19_texts():
    """AM-06: amber.NBFIX19_LINES (in place, so every module holding the list sees it) with MDATK 0.1.3's comment
    (tools/gen_workflow_tables.py nbfix19_header, the same lines) and the nbfix19 option's 0.1.3 help (MDBridge's
    document named). Idempotent."""
    import importlib.util
    from mdatk.workflows import amber

    spec = importlib.util.spec_from_file_location(
        "_gen_workflow_tables", os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(
            __file__)))), "tools", "gen_workflow_tables.py"))
    gen = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(gen)
    if gen.NBFIX19_HEADER_OLD[0] in amber.NBFIX19_LINES:
        amber.NBFIX19_LINES[:] = gen.nbfix19_header(amber.NBFIX19_LINES)
    for section in amber.AmberBuildTool.sections:
        for opt in section.options:
            if opt.key == "nbfix19" and opt.tooltip == NBFIX19_TOOLTIP_OLD:
                opt.tooltip = NBFIX19_TOOLTIP_NEW


# WG-29: MDATK 0.0.12's amber-build option (amber.py of 0.0.12, unchanged in 0.1.2): key, label, kind,
# default, tooltip; it requires prep
DROP_VIRTUAL = ("drop_virtual", "Remove Rosetta virtual residues (VRT/XXX)", "bool", True,
                "Drop the virtual residues Rosetta writes into density-scored models (VRT: the root of "
                "the fold tree, atoms ORIG / X / Y; XXX). They are no atoms of the molecule, and tleap "
                "has no unit for them: it cannot type their atoms and fails to save the topology.")
RESTRAINTS_ENV_OLD = "module load python   (only python3 is needed)"
RESTRAINTS_ENV_NEW = "export PATH=$HOME/bin:$PATH   (only mdbridge is needed)"


def _schema_terms():
    """TERM-01 (owner decision 8): the step types' texts in directory terms (labels, tooltips,
    descriptions, placeholders, choices, section titles, template labels, file kinds); keys unchanged.
    Idempotent."""
    from mdatk.workflows import registry, schema
    from improvements_terms import directory_terms as d

    def port(p):
        p.label, p.tooltip = d(p.label), d(p.tooltip)

    for t in registry.TOOLS.values():
        cls = type(t)
        cls.label, cls.description = d(t.label), d(t.description)
        for p in list(t.inputs) + list(t.outputs):
            port(p)
        for sec in t.sections:
            sec.title, sec.tooltip, sec.item_label = d(sec.title), d(sec.tooltip), d(sec.item_label)
            sec.templates = type(sec.templates)((tid, d(label), values) for tid, label, values in sec.templates)
            for o in sec.options:
                o.label, o.tooltip, o.placeholder, o.unit = d(o.label), d(o.tooltip), d(o.placeholder), d(o.unit)
                o.choices = type(o.choices)((c[0], d(c[1]), *c[2:]) for c in o.choices)
    for kind, (label, exts) in list(schema.FILE_KINDS.items()):
        schema.FILE_KINDS[kind] = (d(label), exts)


def apply_coerce():
    """D13 / WG-11 and WG-12: Option.coerce refuses non-finite numbers (see _patch_coerce)."""
    _patch_coerce()


# ---------------------------------------------------------------------------------------------
# D13 / WG-11, WG-12

def _patch_coerce():
    import math

    from mdatk.workflows import schema

    if getattr(schema.Option.coerce, "_mdbridge_finite", False):
        return
    coerce = schema.Option.coerce

    def coerce_finite(self, value):
        if self.kind in ("int", "float") and value is not None and not isinstance(value, bool) \
                and not (isinstance(value, str) and not value.strip()):
            try:
                number = float(value)
            except (TypeError, ValueError, OverflowError):
                number = None
            if number is not None and not math.isfinite(number):
                if self.kind == "float":  # D13 / WG-11
                    raise ValueError(f"{self.key}: expected a finite number, got {number!r}")
                if math.isinf(number):  # WG-12 (MDATK: an OverflowError nobody catches)
                    raise ValueError("cannot convert float infinity to integer")
        return coerce(self, value)

    coerce_finite._mdbridge_finite = True
    schema.Option.coerce = coerce_finite


# ---------------------------------------------------------------------------------------------
# WG-10

def _patch_secondary_structure():
    from mdatk.workflows import amber
    from mdatk.workflows.schema import Issue

    original = amber.secondary_structure

    def secondary_structure(s, ctx, port="secstruct"):
        model, source, issues = original(s, ctx, port)
        value = ctx.value(port)
        if model is not None and not model.chains and value is not None and value.paths \
                and value.data.get("rna_model") is None:
            issues.append(Issue("error", "the secondary-structure file has no sequence line: type the sequence",
                                ("sequence", f"input:{port}")))
            return None, "", issues
        return model, source, issues

    amber.secondary_structure = secondary_structure


# ---------------------------------------------------------------------------------------------
# script helpers

def _insert_mdbridge(text: str) -> str:
    """MDBRIDGE_LINES after the script header: after `cd "$(dirname "$0")"`, its blank line and the
    environment block (D3, D6)."""
    lines = text.split("\n")
    k = lines.index('cd "$(dirname "$0")"') + 2
    if k < len(lines) and lines[k] == "# Environment":
        while lines[k] != "":
            k += 1
        k += 1
    return "\n".join(lines[:k] + MDBRIDGE_LINES + lines[k:])


def _replace_file(files, name, content):
    import dataclasses

    return [dataclasses.replace(f, content=content) if f.name == name else f for f in files]


def uses_mdbridge(files) -> bool:
    return any(f.role in ("run", "run-separate") and MDBRIDGE_LINES[1] in f.content for f in files)


# ---------------------------------------------------------------------------------------------
# amber-build: WG-06, D3, D9

# MDATK 0.0.5: Mg2+ pair references of the L-RNA library types (Dudek & Trylska style): bridging
# phosphate oxygens O3'/O5', sugar ring O4', hydroxyl oxygens O2' / terminal OH
LRNA_DEFAULT_REFS = {"LD": "OS", "LE": "OS", "LH": "OH"}
CP_ALIASES = {"OP": "O2", "OR": "OS"}
ION_TYPES = ("Mg2+", "MG")


_PREP_WATERS = None


def prep_waters():
    """The names `mdbridge pdb prep` removes as water (WG-25 d; chem::isPrepWater): prep_pdb.WATERS, the PDB
    tools' water names and the independent table's (tools/gen_data_tables.py water_residues), as
    make_prep_cases.py gives them to its patched prep_pdb."""
    global _PREP_WATERS
    if _PREP_WATERS is None:
        import independent_tables
        from mdatk import pdbtools
        from mdatk.workflows.scripts import prep_pdb

        _PREP_WATERS = frozenset(prep_pdb.WATERS | set(pdbtools._WATER)
                                 | set(independent_tables.load_generator().water_residues()))
    return _PREP_WATERS


VIRTUAL = frozenset({"VRT", "XXX"})  # prep_pdb.VIRTUAL of MDATK 0.0.12


def count_solute_residues(pdb_path, drop_virtual=False):
    """WG-06 (MDATK 0.1.0 count_solute_residues, with its drop_virtual: WG-29); water is what `pdb prep`
    removes as water (WG-25 d, WG-29)."""
    skip = {"HOH", "WAT", "SOL", "NA", "NA+", "CL", "CL-", "K", "K+", "MG", "MG2", "ZN", "CA"} | prep_waters()
    count, last = 0, None
    try:
        with open(pdb_path, "r", encoding="utf-8", errors="replace") as fh:
            for line in fh:
                if line.startswith("ENDMDL"):
                    break
                if line.startswith("TER"):
                    last = None
                elif line.startswith(("ATOM  ", "HETATM")) and len(line) >= 26:
                    name = line[17:21].strip().upper()
                    if name in skip or (drop_virtual and line[17:20].strip().upper() in VIRTUAL):
                        continue
                    key = (name, line[21], line[22:27])
                    if key != last:
                        count += 1
                        last = key
    except OSError:
        return None
    return count or None


def _frcmod_text(model, water, water_label, chloride=False):
    """D9 (MDATK 0.0.5 mg_params.frcmod_text): the ion's terms under both type names."""
    from mdatk.workflows import mg_params as M

    p = M.get_set(model, water)
    cl_rmin, cl_eps = p.chloride_lj[0] * 10.0 * M.TWO_SIXTH / 2.0, p.chloride_lj[1] / M.KJ_PER_KCAL
    return (f"{M.MODELS[model]} Mg2+ for {water_label} water ({M.CITATIONS[water]}); "
            f"sigma {p.ion[0]} nm, epsilon {p.ion[1]} kJ/mol"
            + (f"; Cl- {p.chloride}: sigma {p.chloride_lj[0]} nm, epsilon {p.chloride_lj[1]} kJ/mol"
               if chloride else "") + "\n"
            "MASS\n"
            + "".join(f"{t:<4} 24.305\n" for t in ION_TYPES)
            + ("Cl-  35.45\n" if chloride else "") +
            "\n"
            "NONB\n"
            + "".join(f"  {t:<8} {p.rmin_half:.8f}  {p.eps_kcal:.8f}\n" for t in ION_TYPES)
            + (f"  Cl-      {cl_rmin:.8f}  {cl_eps:.8f}\n" if chloride else "") +
            "\n")


def _parmed_mg_lines(original, model, water, water_label, frcmod, chloride, extra_types):
    """D9 (MDATK 0.0.5 mg_params.parmed_lines): the pair terms of the twins of non-standard types."""
    from mdatk.workflows import mg_params as M

    lines = original(model, water, water_label, frcmod, False)
    if extra_types:
        p = M.get_set(model, water)
        lines.append("# non-standard atom types (e.g. an L-RNA library) with the terms of their chemical twin")
        for ty, ref in extra_types.items():
            rmin, e = M.amber_pair(*p.rna[CP_ALIASES.get(ref, ref)])
            lines += [f"# {ty} as {ref}", f"changeLJPair :MG @%{ty.replace('*', chr(92) + '*')} {rmin:.8f} {e:.8f}"]
    if chloride:
        p = M.get_set(model, water)
        rmin, e = M.amber_pair(*p.mg_cl)
        lines += [f"# Mg2+-Cl- pair term (optimised with the {p.chloride} Cl- model)",
                  f"changeLJPair :MG :Cl- {rmin:.8f} {e:.8f}"]
    return lines


def _lrna_tokens(s):
    """D9 (MDATK 0.0.5): (type, reference or '') of the L-RNA types, [] when the L-RNA fixes are off;
    independent of the L-nucleotide naming."""
    if not s["lrna_fixes"]:
        return []
    return [tuple(t.split(":", 1)) if ":" in t else (t, "")
            for t in re.split(r"[\s,]+", s["lrna_types"].strip()) if t]


def _mg_type_map(s):
    """Non-standard atom type -> reference type for the Mg2+ pair terms, and the types without one."""
    out, missing = {}, []
    for t, ref in _lrna_tokens(s):
        ref = ref or LRNA_DEFAULT_REFS.get(t, "")
        if ref:
            out[t] = ref
        else:
            missing.append(t)
    return out, missing


# MDATK 0.0.11 scripts/lrna_names.py (the parsing the planner uses)
_LOAD = re.compile(r'^\s*(loadoff|loadamberprep|source)\s+("[^"]*"|\S+)', re.IGNORECASE | re.MULTILINE)
_ASSIGN = re.compile(r'^\s*([^\s=#{}"]+)\s*=', re.MULTILINE)
_MAP_ENTRY = re.compile(r'\{\s*(?:\d+\s+)?"?([^"\s{}]+)"?\s+"?([^"\s{}]+)"?\s*\}')
LANTHANIDE_IONS = {"LA": "lanthanum", "LU": "lutetium"}


def _leap_code(text):
    return "\n".join(line.split("#", 1)[0] for line in text.splitlines())


def _before_pdb(text, pdb=""):
    code = _leap_code(text)
    found = list(re.finditer(r"^.*\bloadpdb\b.*$", code, re.IGNORECASE | re.MULTILINE))
    named = [m for m in found if pdb and os.path.basename(pdb) in m.group(0)]
    m = (named or found or [None])[0]
    return code[:m.start()] if m else code


def _leap_sources(text, pdb=""):
    code = _before_pdb(text, pdb)
    libs, preps, sourced = [], [], []
    for cmd, arg in _LOAD.findall(code):
        {"loadoff": libs, "loadamberprep": preps, "source": sourced}[cmd.lower()].append(arg.strip('"'))
    return libs, preps, sourced, set(_ASSIGN.findall(code))


def _lib_units_text(text):
    return set(re.findall(r"^!entry\.([^.\s]+)\.unit\.atoms table", text, re.MULTILINE))


def _pdb_res_maps(text):
    out = {}
    code = _leap_code(text)
    for m in re.finditer(r"\baddpdbresmap\b", code, re.IGNORECASE):
        start = code.find("{", m.end())
        if start < 0:
            continue
        depth, end = 0, len(code)
        for k in range(start, len(code)):
            depth += {"{": 1, "}": -1}.get(code[k], 0)
            if depth == 0:
                end = k
                break
        for name, unit in _MAP_ENTRY.findall(code[start + 1:end]):
            out.setdefault(name, set()).add(unit)
    return out


def _unmapped(names, units, maps):
    return [m for m in names if m not in units and not (maps.get(m, set()) & units)]


def _consequence(missing):
    silent = [m for m in missing if m in LANTHANIDE_IONS]
    rest = [m for m in missing if m not in LANTHANIDE_IONS]
    text = "tleap would "
    if silent:
        ions = " and ".join(LANTHANIDE_IONS[m] for m in silent)
        text += (f"silently read {' and '.join(silent)} as the {ions} ion of AmberTools' atomic_ions.lib"
                 + (" and " if rest else ""))
    if rest:
        text += "invent parameterless units for " + ("the rest" if silent else ", ".join(rest))
    return text


def _map_suggestion(missing, units):
    entries = [f'{{ "{m}" "{m[1]}0{m[2:]}" }}' for m in missing if f"{m[1]}0{m[2:]}" in units]
    if entries:
        return f"addPdbResMap {{ {' '.join(entries)} }}"
    return 'addPdbResMap { { "LG" "<the library\'s L-G unit>" } ... }'


def _unit_list(units, limit=12):
    return ", ".join(sorted(units)[:limit]) + (" ..." if len(units) > limit else "")


def _lib_paths(paths, ctx):
    found, unread = [], []
    for path in paths:
        path = path.strip()
        here = os.path.join(ctx.root, ctx.folder, path) if getattr(ctx, "root", "") else ""
        for cand in (path, os.path.join(ctx.folder, path) if getattr(ctx, "folder", "") else "", here):
            if cand and os.path.isfile(cand):
                found.append(cand)
                break
        else:
            unread.append(path)
    return found, unread


def _lib_units(paths, ctx):
    found, unread = _lib_paths(paths, ctx)
    units = set()
    for cand in found:
        try:
            with open(cand, encoding="utf-8", errors="replace") as fh:
                units |= _lib_units_text(fh.read())
        except OSError:
            unread.append(cand)
    return units, unread


def _own_libs(s):
    from mdatk.workflows.base import extra_lines

    libs = _leap_sources(s["leap_before_params"] + "\n" + s["leap_before_load"])[0]
    return [f.strip() for f in extra_lines(s["extra_libs"])] + libs


def _check_lrna_names(s, ctx, path):
    """D9 (MDATK 0.0.11 AmberBuildTool._check_lrna_names, the case of an existing input PDB)."""
    from mdatk import pdbtools
    from mdatk.workflows.schema import Issue

    try:
        named = pdbtools.clean(path, scheme="amber", l_ranges=s["lrna_ranges"] or None,
                               terminal_names=s["lrna_terminals"]).structure
    except (OSError, pdbtools.PDBError):
        return []
    names = sorted({r.name for r in named.residues() if r.chirality == "L"})
    leap = s["leap_before_params"] + "\n" + s["leap_before_load"]
    units, unread = _lib_units(_own_libs(s), ctx)
    units |= _leap_sources(leap)[3]
    missing = _unmapped(names, units, _pdb_res_maps(leap))
    if not missing:
        return []
    if unread:
        return [Issue("warning", f"cannot check that the L residue names ({', '.join(names)}) are units of "
                                 f"{', '.join(unread)} until the file can be read (a name in leap's search path "
                                 "is not read)", ("extra_libs",))]
    fix = f"Add under 'Leap commands before loadpdb': {_map_suggestion(missing, units)}"
    return [Issue("error", f"the L-RNA library does not define {', '.join(missing)}, the names MDBridge writes for "
                           f"the L residues, and no addPdbResMap maps them onto its units "
                           f"({_unit_list(units)}). {_consequence(missing)}. {fix}",
                  ("leap_before_load", "extra_libs"))]


def _patch_amber_build():
    from mdatk import pdbtools
    from mdatk.workflows import amber, mg_params
    from mdatk.workflows.base import extra_lines
    from mdatk.workflows.schema import Issue

    A = amber.AmberBuildTool
    amber.count_solute_residues = count_solute_residues  # WG-06

    apply_schema_defaults()  # D9: split_types on by default

    # D9: frcmod with both ion type names, pair terms of the twins
    mg_params.frcmod_text = _frcmod_text
    original_parmed_lines = mg_params.parmed_lines

    A._lrna_tokens = staticmethod(_lrna_tokens)
    A._lrna_types = staticmethod(lambda s: [t for t, _ref in _lrna_tokens(s)])
    A._mg_type_map = staticmethod(_mg_type_map)

    def _parmed(self, s, title, out_parm, wet, ctx=None):
        """MDATK 0.0.4.1's, with 0.0.5.1's dry pass without Mg2+ lines and 0.0.5's twin pair terms."""
        lines = ["#", f"# {title}", f"# ParmEd input written by {amber.PROJECT_ABBREV} {amber.__version__}"]
        cp = self._cp_lib(s)
        if s["nbfix19"] and s["split_types"]:
            lines += ["#", "# Give HO and O2 their own Lennard-Jones types so the pair changes below do not also",
                      "# apply to atom types tleap merged with them (water HW, carbonyl O)",
                      "addLJType @%HO"] + ([] if cp else ["addLJType @%O2"])
        if s["nbfix19"]:
            lines += amber._cp_masks(amber.NBFIX19_LINES) if cp else amber.NBFIX19_LINES
        if s["bph0"]:
            lines += amber._cp_masks(amber.BPH0_LINES) if cp else amber.BPH0_LINES
        if (s["nbfix19"] or s["bph0"]) and self._lrna_types(s):
            lines += amber.lrna_pair_lines(s["nbfix19"], s["bph0"], self._lrna_types(s)[0])
        elif s["nbfix19"] or s["bph0"]:
            lines += amber.LRNA_NOTE
        if wet and self._solvated(s) and s["mg_model"] == "1264":
            lines += ["#", "# 12-6-4 Lennard-Jones terms for Mg2+ (Li & Merz)",
                      f"add12_6_4 :MG watermodel {amber.WATERS[s['water']][3]}"
                      + (" polfile lj_1264_pol_cp.dat" if self._cp_lib(s) else "")]
        if wet and s["hmr"]:
            lines += ["#", "# Hydrogen mass repartitioning (4 fs time steps with SHAKE)", "HMassRepartition"]
        extra = extra_lines(s["parmed_extra"])
        if not wet:  # the dry topology has no ions: Mg2+ lines would select nothing
            extra = [ln for ln in extra if not re.search(r":MG\b", ln, re.IGNORECASE)]
        if extra:
            lines += ["#", "# Extra commands"] + extra
        if wet and self._mg_pairs(s):
            lines += _parmed_mg_lines(original_parmed_lines, s["mg_model"], s["water"],
                                      amber.WATERS[s["water"]][0], self._mg_frcmod(ctx), s["mg_cl_pair"],
                                      self._mg_type_map(s)[0])
        lines += ["#", f"outparm {out_parm}"]
        return "\n".join(lines) + "\n"

    A._parmed = _parmed

    def _check_mg_pairs(self, s):
        """MDATK 0.0.4.1's, with 0.0.5's references of the L-RNA types (D9)."""
        out = []
        model, water = s["mg_model"], s["water"]
        name, wlabel = mg_params.MODELS[model], amber.WATERS[water][0]
        if (model, water) in mg_params.UNAVAILABLE:
            out.append(Issue("error", f"{name} is not available for {wlabel}: "
                                      f"{mg_params.UNAVAILABLE[(model, water)]}", ("mg_model", "water")))
            return out
        if (model, water) not in mg_params.MG_SETS:
            have = sorted({amber.WATERS[w][0] for m, w in mg_params.MG_SETS if m == model})
            out.append(Issue("error", f"no published {name} parameters for {wlabel} (available: "
                                      f"{', '.join(have)})", ("mg_model", "water")))
            return out
        if s["mg_count"] == 0:
            out.append(Issue("warning", f"{name} is selected but no Mg²⁺ is added; it only matters when "
                                        "the input already contains MG ions", ("mg_model", "mg_count")))
        if s["rna_ff"] not in ("ol3", "ol3cp"):
            out.append(Issue("warning", f"the {name} Mg²⁺-RNA pair terms were fitted with parmBSC0χOL3 "
                                        "atom types; RNA atom types of this force field that are not "
                                        "in that set keep the plain combination rule", ("mg_model", "rna_ff")))
        mg_extra = [ln for ln in extra_lines(s["parmed_extra"]) if re.search(r":MG\b|Mg2\+", ln, re.IGNORECASE)]
        if mg_extra:
            out.append(Issue("warning", f"the {name} pair terms are applied after the extra ParmEd commands "
                                        "and replace any Mg²⁺ pair terms set there", ("parmed_extra",)))
        p = mg_params.get_set(model, water)
        has_cl = bool(s["mg_balance"] and s["mg_count"] or s["salt_pairs"])
        if s["mg_cl_pair"] and has_cl:
            out.append(Issue("info", f"{name} for {wlabel} was optimised with the {p.chloride} Cl⁻ model; "
                                     "the Mg²⁺-Cl⁻ pair term is applied, other Cl⁻ interactions use Amber's "
                                     "Cl⁻", ("mg_cl_pair",)))
        if not s["mg_cl_pair"] and has_cl:
            out.append(Issue("warning", f"without the pair term, Mg²⁺-Cl⁻ uses the combination rule with the "
                                        f"optimised {name} parameters - not a published combination (the "
                                        f"authors' pair: σ {p.mg_cl[0]:.3f} nm, ε {p.mg_cl[1]:.2f} kJ/mol) and "
                                        "far too strong Mg²⁺-Cl⁻ contacts", ("mg_cl_pair",)))
        refs = sorted(set(p.rna) | set(CP_ALIASES))
        mapping, missing = _mg_type_map(s)
        bad = [f"{t}:{r}" for t, r in mapping.items() if r not in refs or not re.fullmatch(r"[A-Za-z0-9*+-]{1,4}", t)]
        if bad:
            out.append(Issue("error", f"Mg²⁺ pair types {', '.join(bad)}: write TYPE:REFERENCE with a reference "
                                      f"among {', '.join(refs)}", ("lrna_types",)))
        if missing:
            out.append(Issue("error", f"L-RNA atom type{'s' if len(missing) > 1 else ''} {', '.join(missing)} "
                                      f"{'have' if len(missing) > 1 else 'has'} no Mg²⁺ pair reference: without one "
                                      f"{name} binds those atoms several times too strongly; write e.g. "
                                      f"{missing[0]}:OS under L-RNA atom types", ("lrna_types",)))
        if mapping and not bad:
            out.append(Issue("info", f"Mg²⁺ pair terms for non-standard atom types: "
                                     f"{', '.join(f'{t} as {r}' for t, r in mapping.items())}", ("lrna_types",)))
        if self._cp_lib(s):
            out.append(Issue("info", "phosphate oxygens retyped by the CP library (OP, OR) get the authors' O2 / "
                                     "OS terms - this step's choice, since the authors fitted Mg²⁺ against plain "  # TERM-03
                                     "OL3 phosphate oxygens", ("mg_model", "cp_source")))
        if extra_lines(s["extra_libs"]) or extra_lines(s["extra_frcmod"]):
            out.append(Issue("warning", f"the {name} pair terms cover the 27 parmBSC0χOL3 RNA atom types and the "
                                        "L-RNA atom types; other atom types of extra residue libraries or parameter "
                                        "files keep the plain combination rule with Mg²⁺",
                             ("mg_model", "extra_libs")))
        out.append(Issue("info", f"{name} ({mg_params.CITATIONS[water]}): Mg²⁺-water uses the "
                                 "Lorentz-Berthelot rule, Mg²⁺-RNA the authors' pair terms; GROMACS "
                                 "conversion keeps them as [ nonbond_params ]", ("mg_model",)))
        return out

    A._check_mg_pairs = _check_mg_pairs

    def _check_lrna(self, s, ctx):
        """MDATK 0.0.4.1's, with 0.0.5's TYPE:REFERENCE tokens and 0.0.11's lanthanide trap (D9)."""
        out = []
        if not s["lrna"]:
            return out
        try:
            pdbtools.parse_ranges(s["lrna_ranges"] or None)
        except pdbtools.PDBError as exc:
            out.append(Issue("error", f"L ranges: {exc}", ("lrna_ranges",)))
            return out
        libs = extra_lines(s["extra_libs"]) or extra_lines(s["extra_frcmod"])
        path = ctx.existing("structure")
        n_l = 0
        if path:
            try:
                struct = pdbtools.read_pdb(path)
                notes = pdbtools.assign_chirality(struct, detect=True, l_ranges=s["lrna_ranges"] or None)
            except (OSError, pdbtools.PDBError) as exc:
                out.append(Issue("warning", f"could not check the input PDB: {exc}", ("lrna",)))
                return out
            n_l = sum(1 for r in struct.residues() if r.chirality == "L")
            for note in notes:
                if note.startswith("WARNING:"):
                    out.append(Issue("warning", note[len("WARNING:"):].strip(), ("lrna_ranges",)))
            if n_l:
                out.append(Issue("info", f"{os.path.basename(path)}: {notes[0]}", ("lrna",)))
        elif s["lrna_ranges"].strip():
            n_l = 1
        if n_l and not libs:
            out.append(Issue("error" if path else "warning",
                             "L-RNA residues need their library and parameters: add them under Force field "
                             "(e.g. Dudek & Trylska's nucleic12_LRNA.lib with parm10_LRNA.dat, or your own "
                             "LRNA.lib + frcmod.LRNA)", ("extra_libs", "extra_frcmod")))
        elif n_l and path and _own_libs(s):
            out += _check_lrna_names(s, ctx, path)
        if n_l and "LD" not in s["leap_before_params"] and not s["lrna_fixes"]:
            out.append(Issue("info", "L-RNA libraries use the atom types LD / LH; if leap reports unknown types, "
                                     "add  addAtomTypes { { \"LD\" \"O\" \"sp3\" } { \"LH\" \"O\" \"sp3\" } }  "
                                     "under 'Leap commands before parameters'", ("leap_before_params",)))
        bad = [f"{t}:{r}" if r else t for t, r in _lrna_tokens(s)
               if not re.fullmatch(r"[A-Za-z0-9*+-]{1,4}", t) or (r and not re.fullmatch(r"[A-Za-z0-9*+-]{1,4}", r))]
        if bad:
            out.append(Issue("error", f"L-RNA atom types {', '.join(bad)}: 1-4 letters / digits each (TYPE or "
                                      "TYPE:REFERENCE)", ("lrna_types",)))
        elif s["lrna"] and s["lrna_fixes"] and not self._lrna_types(s) and (s["nbfix19"] or s["bph0"]):
            out.append(Issue("warning", "no L-RNA atom type given: the NBfix19 / 0BPh pairs miss L residues",
                             ("lrna_types",)))
        if not path and ctx.has("structure"):
            out.append(Issue("info", "L-nucleotides are detected from the sugar geometry when the script runs "
                                     "(the input PDB does not exist yet)", ("lrna",)))
        return out

    A._check_lrna = _check_lrna

    split_info = ("tleap gives HO the same Lennard-Jones type as water HW (both zero) and O2 the same as carbonyl O, "
                  "so 'changeLJPair @%HO ...' also changes water-H and carbonyl-O pairs; tick 'Separate HO and O2 "
                  "Lennard-Jones types first' if that is not intended")
    split_warning = ("tleap gives HO the same Lennard-Jones type as water HW (both zero) and O2 the same as carbonyl "
                     "O, so the NBfix19 'changeLJPair @%HO ...' lines also apply to every water hydrogen (and "
                     "carbonyl O) for the whole run; tick 'Separate HO and O2 Lennard-Jones types first' unless you "
                     "reproduce a protocol that did not separate them")
    check = A.check

    def check_d9(self, s, ctx):
        out = check(self, s, ctx)
        return [Issue("warning", split_warning, i.keys) if i.message == split_info else i for i in out]

    A.check = check_d9

    generate = A.generate

    def generate_d3(self, s, ctx):
        files = generate(self, s, ctx)
        if not s["lrna"]:
            return files
        n = ctx.name
        tools_py = n("pdbtools", "py")
        script = n(self.tag, "sh")
        files = [f for f in files if f.name != tools_py]
        text = next(f.content for f in files if f.name == script)
        text = _sub(text, f"python3 {tools_py} clean ", f"{MDBRIDGE_WORD} pdb clean ")
        text = _sub(text, "ERROR: pdbtools did not write", "ERROR: mdbridge pdb clean did not write")
        return _replace_file(files, script, _insert_mdbridge(text))

    A.generate = generate_d3


# ---------------------------------------------------------------------------------------------
# amber-build: WG-22 (milestone 7 W2-A; no MDATK version has it)

CHARMM22_INFO = ("TIP4P-D: leaprc.water.tip4pd loads the CHARMM22 ion parameters (frcmod.ions_charmm22, Beglov & "
                 "Roux 1994) for Na⁺, K⁺, Cl⁻ and Mg²⁺, not the Joung-Cheatham / Li-Merz sets")
CHARMM22_MG = "; Mg²⁺ with the 12-6 model is CHARMM22's (microMg / nanoMg replace it)"


def _charmm22_ions(s):
    """(the box gets CHARMM22 ions, among them a 12-6 Mg2+): TIP4P-D water with ions added"""
    if s["water"] != "tip4pd":
        return False, False
    monovalent = bool(s["neutralize"] or s["salt_pairs"] or (s["mg_balance"] and s["mg_count"]))
    mg126 = bool(s["mg_count"] and s["mg_model"] == "126")
    return monovalent or mg126, mg126


def _patch_wg22():
    """WG-22: AmberTools 26's leaprc.water.tip4pd (sourced by leaprc.RNA.Shaw too) loads
    frcmod.ions_charmm22 (Beglov & Roux 1994: Na+, K+, Cl-, Mg2+) and no Joung-Cheatham or Li-Merz
    file: with TIP4P-D the step cites ions_charmm22 where MDATK cites ions_jc / ions_lm126, and its
    water check says so first."""
    from mdatk.workflows import amber
    from mdatk.workflows.schema import Issue

    A = amber.AmberBuildTool
    resources = A.resources

    def resources_wg22(self, s):
        out = resources(self, s)
        if not (self._solvated(s) and _charmm22_ions(s)[0]):
            return out
        fixed = []
        for r in out:
            if r in ("ions_jc", "ions_lm126"):
                r = "ions_charmm22"
            if r not in fixed or r != "ions_charmm22":
                fixed.append(r)
        return fixed

    A.resources = resources_wg22
    check_water = A._check_water

    def _check_water_wg22(self, s):
        charmm, mg126 = _charmm22_ions(s)
        out = []
        if charmm:
            out.append(Issue("info", CHARMM22_INFO + (CHARMM22_MG if mg126 else ""),
                             ("water", "mg_model") if mg126 else ("water",)))
        return out + check_water(self, s)

    A._check_water = _check_water_wg22


# AM-03 (milestone 7 W2-A; MDATK 0.1.2 warns for DNA only): NBfix19 with an own CP frcmod
O4_WARNING = ("with an own CP frcmod the NBfix19 pair 'changeLJPair @%HO @%OS' also acts on the ribose O4' (atom "
              "type OS, as O3' and O5'), which the published pairs (bridging and non-bridging phosphate oxygens, "
              "@%OR / @%OP of the CP library) leave out; the retyped CP library keeps it to O3' / O5'")
_CP_CHECKS = ("NBfix19 / 0BPh masks assume", "OL3 + CP needs the CP frcmod", "the CP library and parameters",
              "the CP frcmod defines atom types")


def _patch_am03():
    """AM-03: the warning after the CP checks of AmberBuildTool.check (the masks @%O2 / @%OS of an own
    CP frcmod: OS types O4' too; scripts/cp_retype.py retypes only O3' / O5' to OR)."""
    from mdatk.workflows import amber
    from mdatk.workflows.schema import Issue

    A = amber.AmberBuildTool
    check = A.check

    def check_am03(self, s, ctx):
        out = check(self, s, ctx)
        if not (self._cp_frcmod(s) and s["nbfix19"]):
            return out
        k = 0
        while k < len(out) and out[k].message.startswith(_CP_CHECKS):
            k += 1
        return out[:k] + [Issue("warning", O4_WARNING, ("cp_source", "nbfix19"))] + out[k:]

    A.check = check_am03


# ---------------------------------------------------------------------------------------------
# amber-md: WG-01 (DISANG), WG-04, WG-05

# ---------------------------------------------------------------------------------------------
# Milestone 9 B1: MDATK 0.0.13's Amber MD stage model and waiting exit, as MDATK 0.1.4.1 has them (its own code,
# ported: amber.py AmberMDTool, base.py separate_check / skip_when_done / waiting_file / waiting_done / env_lines,
# gromacs.py GromacsTool, plan.py master_script). WG-42 ... WG-47 of docs/DIFFERENCES.md.

FINISHED_PATTERN = r"Total wall time|Run +done at"
FINISHED_FN = ["# a stage counts as finished when its output has the final timing lines",
               '# (pmemd: "Total wall time", sander: "Run   done at")',
               f'finished() {{ [ -s "$1" ] && grep -qE "{FINISHED_PATTERN}" "$1"; }}', ""]
DRY_PROD = "prod"
DRY_LABEL = re.compile(r"[A-Za-z0-9_-]+")
RESERVED_DRY_LABELS = ("pdb", "topology", "trajectory")
RESERVED_DRY_PREFIX = "pdb_"
BOOLEAN_WORDS = ("true", "false", "yes", "no", "on", "off")
STAGES_RAN = "STAGES_RAN"
OUT_OF_DATE_FN = ["# a dry copy is out of date when it is missing or older than the output of one of its runs",
                  'dry_out_of_date() { [ -s "$1" ] || return 0; local f="$1" o; shift; '
                  'for o in "$@"; do [ "$f" -ot "$o" ] && return 0; done; return 1; }', ""]
PART_EXT = ".part"
# WG-45: the comment of the separate script's conda lines names the program that sets MDATK_LOCAL (0.1.4.1: MDATK)
LOCAL_CONDA_COMMENT = "# conda only when MDBridge runs this script on this computer; a cluster job skips it"


def waiting_file(script: str) -> str:
    return script + WAITING_EXT


def dry_label_problem(label: str) -> str:
    if not DRY_LABEL.fullmatch(label):
        return "may hold only letters, digits, '-' and '_'"
    if label in RESERVED_DRY_LABELS or label.startswith(RESERVED_DRY_PREFIX):
        return ("is reserved: dry_pdb, dry_topology, dry_trajectory and dry_pdb_<stage> name the step's other dry "
                "outputs")
    if label.lower() in BOOLEAN_WORDS:
        return "reads as a true/false value: give a name (e.g. the stage's) or leave it empty"
    return ""


class StageRoles:
    def __init__(self, separate, exported, dry, dry_pdbs):
        self.separate, self.exported, self.dry, self.dry_pdbs = separate, exported, dry, dry_pdbs

    @property
    def split(self):
        return any(self.separate)

    @property
    def main(self):
        return [k for k, sep in enumerate(self.separate) if not sep]


def stage_list(names):
    return ("stage " if len(names) == 1 else "stages ") + ", ".join(names)


def env_lines_b1(s, separate=False):
    """0.1.4.1's base.env_lines without what later waves bring (the setup file, P25; MDATK_JOB, C2): in a separately
    run script the conda lines run only when MDATK_LOCAL is set (WG-45), unless conda_separate."""
    lines = []
    if s.get("conda_env", "").strip():
        conda = ['eval "$(conda shell.bash hook)"', f"conda activate {s['conda_env'].strip()}"]
        if separate and not s.get("conda_separate"):
            conda = [LOCAL_CONDA_COMMENT, f'if [ -n "${{{LOCAL_VAR}:-}}" ]; then'] + [f"  {c}" for c in conda] + ["fi"]
        lines += conda
    for line in (s.get("env_setup") or "").splitlines():
        if line.strip():
            lines.append(line.rstrip())
    return lines


def script_header_b1(title, ctx, s, script, notes=(), separate=False):
    from mdatk.workflows import base

    lines = ["#!/bin/bash", f"# {title}",
             f"# Project {ctx.project}, step {ctx.step:02d} - written by {base.PROJECT_ABBREV} {base.__version__} "
             f"on {base._dt.date.today().isoformat()}.",
             f"# {base.PROJECT_ABBREV} only writes this script; review it, then run it with: bash {script}"]
    lines += [f"# {n}" for n in notes]
    lines += ["", "set -eo pipefail", 'cd "$(dirname "$0")"', ""]
    env = env_lines_b1(s, separate)
    if env:
        lines += ["# Environment"] + env + [""]
    return lines


def separate_check(script, finished, what, flag=""):
    tests = [f"  {t} &&" for t in finished[:-1]] + [f"  {finished[-1]}"]
    head = [f"# {what[:1].upper() + what[1:]} run in a separate script, e.g. on a cluster: this step is "
            f"complete once", f"# bash {script} has finished",
            "separate_done() {", *tests, "}", ""]
    if flag:
        head += [f"# While they have not finished, this script exits 0 and leaves {flag}",
                 f"# (instead of exit status {WAITING_STATUS}); every run starts without it", f"rm -f {flag}", ""]
    tail = [f"# The step is not complete before {what} have finished",
            "if ! separate_done; then",
            f'  echo "WAITING: {what} have not finished. Run them (e.g. on a cluster) with:" >&2',
            f'  echo "  bash $PWD/{script}" >&2',
            '  echo "then run this script again." >&2']
    if flag:
        tail += [f'  echo "WAITING: {what} have not finished: bash {script}, then this script again" > {flag}',
                 "  exit 0"]
    else:
        tail.append(f"  exit {WAITING_STATUS}")
    return head, tail + ["fi", ""]


def waiting_done(flag):
    return ["# The step is complete: it no longer waits", f"rm -f {flag}", ""] if flag else []


def skip_when_done(lines, what):
    if not lines:
        return []
    body = list(lines)
    while body and not body[-1].strip():
        body.pop()
    if not any("<<" in ln for ln in body):
        body = [f"  {ln}" if ln else ln for ln in body]
    return (["if separate_done; then", f'  echo "{what} have finished: the work before them is not run again"',
             "else"] + body + ["fi", ""])


def _patch_amber_md():
    """MDATK 0.1.4.1's AmberMDTool (B1: the stage model of 0.0.13 and the ramp checks; WG-04, WG-05 of 0.1.0, which
    MDBridge had already) with MDBridge's departures: WG-01's DISANG check, WC-04's TOP quoting; hand-picked paths are
    quoted by the plan (quote_chosen)."""
    from mdatk.workflows import amber
    from mdatk.workflows.base import PortValue, Tool, require_file, shell_quote
    from mdatk.workflows.naming import sanitize_tag
    from mdatk.workflows.schema import GeneratedFile, Issue, Port

    T = amber.AmberMDTool

    def _choice(st, key):
        value = st.get(key, "auto")
        return value if st.get("kind") == "md" and value in ("yes", "no") else "auto"

    def dry_label(st):
        value = st.get("dry")
        return value.strip() if st.get("kind") == "md" and isinstance(value, str) else ""

    def normalise(self, settings, issues=None):
        settings = dict(settings or {})
        raw = settings.get("stages")
        named = []
        if isinstance(raw, list):
            records = []
            kept = 0
            for rec in raw:
                if isinstance(rec, dict):
                    if any(isinstance(rec.get(key), bool) for key in ("dry", "separate", "export")):
                        rec = dict(rec)
                        for key in ("separate", "export"):
                            if isinstance(rec.get(key), bool):
                                rec[key] = "yes" if rec[key] else "no"
                        if isinstance(rec.get("dry"), bool):
                            if rec["dry"]:
                                named.append(kept)
                            rec["dry"] = ""
                    kept += 1
                records.append(rec)
            settings["stages"] = records
        out = Tool.normalise(self, settings, issues)
        for k in named:
            out["stages"][k]["dry"] = self.stage_tag(out["stages"][k], k)
        return out

    def roles(self, s):
        stages = s.get("stages", [])
        separate = []
        for st in stages:
            mode = _choice(st, "separate")
            separate.append(bool(s.get("separate_production") and st.get("production")) if mode == "auto"
                            else mode == "yes")
        traj = [k for k, st in enumerate(stages) if st.get("kind") == "md" and st.get("ntwx", 0) > 0]
        export = [_choice(st, "export") for st in stages]
        exported = [k for k in traj if (stages[k].get("production") if export[k] == "auto" else export[k] == "yes")]
        if not exported and all(e == "auto" for e in export):
            exported = traj[-1:]
        dry = {}
        for k in traj:
            label = dry_label(stages[k])
            if label and dry_label_problem(label):
                label = ""
            if not label and s.get("dry_traj") and stages[k].get("production"):
                label = DRY_PROD
            if label:
                dry.setdefault(label, []).append(k)
        dry_pdbs = [k for k, st in enumerate(stages) if st.get("kind") == "md" and st.get("dry_pdb")]
        return StageRoles(separate, exported, dry, dry_pdbs)

    T._choice = staticmethod(_choice)
    T.dry_label = staticmethod(dry_label)
    T.normalise = normalise
    T.roles = roles

    def output_ports(self, s):
        roles_ = self.roles(s)
        tags = [self.stage_tag(st, k) for k, st in enumerate(s.get("stages", []))]
        ports = [Port("topology", "Topology (parm7)", ("parm7",)),
                 Port("restart", "Final restart (rst7)", ("rst7",))]
        if roles_.exported:
            ports.append(Port("trajectory", "Trajectory", ("nc",), multiple=True))
        if s.get("dry_pdb") and roles_.main:
            ports.append(Port("dry_pdb", "Dry final PDB", ("pdb",)))
        if roles_.dry:
            ports.append(Port("dry_topology", "Dry topology", ("parm7",)))
        if DRY_PROD in roles_.dry:
            ports.append(Port("dry_trajectory", "Dry trajectory", ("nc",)))
        for label, members in roles_.dry.items():
            if label != DRY_PROD:
                names = [tags[k] for k in members]
                ports.append(Port(f"dry_{label}", f"Dry trajectory {label}" + (
                    f" ({', '.join(names)})" if names != [label] else ""), ("nc",),
                    tooltip=f"Dry, imaged trajectory of {stage_list(names)} (dry label {label})"))
        for k in roles_.dry_pdbs:
            ports.append(Port(f"dry_pdb_{tags[k]}", f"Dry PDB of {tags[k]}", ("pdb",),
                              tooltip=f"Dry PDB of the last frame of stage {tags[k]}"))
        return [p for i, p in enumerate(ports) if p.name not in {q.name for q in ports[:i]}]

    T.output_ports = output_ports

    def check(self, s, ctx):
        out = []
        stages = s["stages"]
        if not stages:
            return [Issue("error", "add at least one stage", ("stages",))]
        tags = [self.stage_tag(st, k) for k, st in enumerate(stages)]
        for k, st in enumerate(stages):
            if tags.count(tags[k]) > 1:
                out.append(Issue("error", f"stage name '{tags[k]}' is used twice", (f"stages.{k}.name",)))
            if st["name"] and tags[k] != st["name"]:
                out.append(Issue("info", f"stage '{st['name']}' is written as '{tags[k]}' in file names",
                                 (f"stages.{k}.name",)))
        top = ctx.data("topology")
        if top.get("box") is False:
            out.append(Issue("error", "the topology has no periodic box; these stages need one (ntb>0)",
                             ("input:topology",)))
        needs = [k for k, st in enumerate(stages) if st["distres"]]
        if needs and not ctx.has("restraints"):
            out.append(Issue("error", f"stages {', '.join(tags[k] for k in needs)} use helix distance "
                                      "restraints but no DISANG file is connected or chosen (an 'Amber · "
                                      "helix restraints' step writes one)",
                             tuple(f"stages.{k}.distres" for k in needs) + ("input:restraints",)))
        modes = self._restart_modes(s, ctx)
        prev_kind = None
        temps = []
        jumps = False
        crd = ctx.data("coordinates")
        prev_temp = crd.get("temp0") if crd.get("velocities", s["input_velocities"]) else None
        prev_name = "the input restart"
        no_frames = []
        for k, st in enumerate(stages):
            key = f"stages.{k}."
            label = f"stage {tags[k]}"
            if st["posres"] and st["posres_wt"] <= 0:
                out.append(Issue("error", f"{label}: positional restraints need a positive weight",
                                 (key + "posres_wt",)))
            if st["kind"] == "min":
                if st["ncyc"] > st["maxcyc"] and st["ntmin"] == "1":
                    out.append(Issue("warning", f"{label}: ncyc exceeds maxcyc, so conjugate gradient never "
                                                "starts", (key + "ncyc",)))
                prev_kind = "min"
                prev_temp = None
                continue
            irest, _ntx = modes[k]
            if st["restart"] == "continue" and prev_kind == "min":
                out.append(Issue("error", f"{label}: cannot continue velocities after a minimisation "
                                          "(use Auto or New)", (key + "restart",)))
            if st["restart"] == "continue" and prev_kind is None and not (
                    ctx.data("coordinates").get("velocities", s["input_velocities"])):
                out.append(Issue("error", f"{label}: the starting coordinates have no velocities to "
                                          "continue (tick 'Input coordinates have velocities' or use New)",
                                 (key + "restart", "input_velocities")))
            if st["dt"] > 0.001 and not st["shake"]:
                out.append(Issue("error", f"{label}: dt > 0.001 ps needs SHAKE", (key + "dt", key + "shake")))
            if st["dt"] > 0.0025 and not top.get("hmr"):
                lvl = "warning" if top.get("hmr") is None else "error"
                out.append(Issue(lvl, f"{label}: dt = {st['dt']:g} ps needs hydrogen mass "
                                      "repartitioning in the topology", (key + "dt",)))
            if st["dt"] > 0.0045:
                out.append(Issue("error", f"{label}: dt above 0.004 ps is unstable", (key + "dt",)))
            if st["thermostat"] == "langevin" and st["gamma_ln"] <= 0:
                out.append(Issue("error", f"{label}: Langevin needs gamma_ln > 0", (key + "gamma_ln",)))
            if st["ensemble"] == "npt" and irest == 0 and st["tempi"] < 50:
                out.append(Issue("warning", f"{label}: heating from {st['tempi']:g} K at constant "
                                            "pressure can collapse the box; heat in NVT first",
                                 (key + "ensemble",)))
            if st["ramp"]:
                if st["ramp_steps"] > st["nstlim"]:
                    out.append(Issue("error", f"{label}: the ramp is longer than the stage",
                                     (key + "ramp_steps",)))
                if irest == 1 and (st["tempi"] <= st["temp0"] if prev_temp is None
                                   else abs(st["tempi"] - prev_temp) >= 1e-6):
                    if prev_temp is None:
                        out.append(Issue("warning", f"{label}: a ramp from tempi on a continued run starts "
                                                    "below the current temperature", (key + "ramp",)))
                    else:
                        out.append(Issue("warning", f"{label}: the ramp starts at tempi = {st['tempi']:g} K, but "
                                                    f"{prev_name} ended at {prev_temp:g} K", (key + "ramp",
                                                                                              key + "tempi")))
            if irest == 1 and not st["ramp"] and st["tempi"] not in (0.0, st["temp0"]) and st["restart"] != "new":
                out.append(Issue("info", f"{label}: tempi is ignored when velocities are continued",
                                 (key + "tempi",)))
            export = _choice(st, "export")
            if st["ntwx"] == 0 and export == "yes":
                out.append(Issue("error", f"{label}: its trajectory is to be passed on ('Pass the trajectory on': "
                                          "Yes), but it writes none (ntwx=0): set ntwx above 0, or 'Pass the "
                                          "trajectory on' to No", (key + "ntwx", key + "export")))
            elif st["ntwx"] == 0 and export == "auto" and st["production"]:
                no_frames.append(k)
            dry = dry_label(st)
            if dry:
                problem = dry_label_problem(dry)
                if problem:
                    out.append(Issue("error", f"{label}: the dry label '{dry}' {problem}", (key + "dry",)))
                if st["ntwx"] == 0:
                    out.append(Issue("error", f"{label}: the dry label '{dry}' needs a trajectory: set "
                                              "'Trajectory frame every (ntwx)' above 0", (key + "dry", key + "ntwx")))
            if st["ntwx"] and st["nstlim"] % st["ntwx"]:
                out.append(Issue("info", f"{label}: nstlim is not a multiple of ntwx", (key + "ntwx",)))
            if not st["netcdf"] and st["ntwx"]:
                out.append(Issue("warning", f"{label}: ASCII trajectories are large and slow; NetCDF "
                                            "(ioutfm=1) is recommended", (key + "netcdf",)))
            if st["ig"] not in (None, -1) and st["segments"] > 1 and st["thermostat"] == "langevin":
                out.append(Issue("warning", f"{label}: a fixed Langevin seed repeats the same random "
                                            "forces in every segment (use ig=-1)", (key + "ig",)))
            if st["ensemble"] == "npt" and st["barostat"] == "mc" and st["taup"] != 1.0:
                out.append(Issue("info", f"{label}: taup has no effect with the Monte Carlo barostat",
                                 (key + "taup",)))
            if temps and abs(st["temp0"] - temps[-1][2]) >= 1e-6 and not (
                    st["ramp"] and abs(st["tempi"] - temps[-1][2]) < 1e-6):
                jumps = True
            temps.append((k, tags[k], st["temp0"]))
            prev_kind = "md"
            prev_temp, prev_name = st["temp0"], label
            dup = amber._duplicated_keys(st["extra_cntrl"])
            if dup:
                out.append(Issue("warning", f"{label}: extra &cntrl settings override generated ones: "
                                            f"{', '.join(dup)}", (key + "extra_cntrl",)))
        roles_ = self.roles(s)
        asked = [j for j in roles_.exported if stages[j]["production"] or _choice(stages[j], "export") == "yes"]
        for k in no_frames:
            instead = ("" if asked else f": the 'Trajectory' output carries stage {tags[roles_.exported[0]]} instead"
                       if roles_.exported else ": the step passes no trajectory on")
            out.append(Issue("warning", f"stage {tags[k]}: production stage without trajectory output (ntwx=0)"
                             + instead, (f"stages.{k}.ntwx",)))
        md_stages = [j for j, x in enumerate(stages) if x["kind"] == "md"]
        if roles_.exported and not asked and not no_frames and roles_.exported[-1] != md_stages[-1]:
            fell = roles_.exported[-1]
            later = [j for j in md_stages if j > fell]
            out.append(Issue("warning", f"{stage_list([tags[j] for j in later])} "
                                        f"{'writes' if len(later) == 1 else 'write'} no trajectory frames "
                                        f"(ntwx=0), so the 'Trajectory' output carries stage {tags[fell]} "
                                        "instead: set ntwx above 0, or say with 'Pass the trajectory on' which "
                                        "stage goes out (No on every stage: none)",
                             tuple(f"stages.{j}.ntwx" for j in later) + (f"stages.{fell}.export",)))
        # WG-05 (MDATK 0.1.0)
        for k, st in enumerate(stages):
            nseg = st["segments"] if st["kind"] == "md" else 1
            if nseg < 2 or tags.count(tags[k]) > 1:
                continue
            parts = [(f"{tags[k]}-{seg:03d}", f"segment {seg}", False) for seg in range(1, nseg + 1)]
            if modes[k][0] == 0 or st["ramp"]:
                parts.append((f"{tags[k]}-cont", f"its input for segments 2-{nseg}", True))
            for tag, what, is_input in parts:
                for j, other in enumerate(stages):
                    one_run = other["kind"] != "md" or other["segments"] < 2
                    if tags[j] == tag and (is_input or one_run):
                        out.append(Issue("error", f"stages {tags[k]} ({what}) and {tag} would write the same files "
                                                  f"({ctx.project}_{ctx.step:02d}_{tag}_…): rename one of them",
                                         (f"stages.{k}.name", f"stages.{j}.name")))
        files = {}
        for dry in roles_.dry:
            files.setdefault(sanitize_tag(f"dry-{dry}"), []).append(dry)
        raw = {r["rtag"]: r for r in self._segments(s, ctx) if r["nc"]}
        for ftag, labels in files.items():
            ks = [k for dry in labels for k in roles_.dry[dry]]
            if len(labels) > 1:
                out.append(Issue("error", f"the dry labels {', '.join(repr(d) for d in labels)} would write the "
                                          f"same file ({ctx.name(ftag, 'nc')}); give them one label or "
                                          "distinct ones", tuple(f"stages.{k}.dry" for k in ks)))
            if ftag in raw:
                r = raw[ftag]
                what = ("the dry production trajectory" if labels == [DRY_PROD] else
                        f"the dry label{'s' * (len(labels) > 1)} {', '.join(repr(d) for d in labels)}")
                seg = f" (segment {r['seg']})" if r["nseg"] > 1 else ""
                out.append(Issue("error", f"{what} would write {ctx.name(ftag, 'nc')}, the trajectory of stage "
                                          f"{tags[r['index']]}{seg}: rename one of them",
                                 tuple(f"stages.{k}.dry" for k in ks) + (f"stages.{r['index']}.name",)
                                 + (("dry_traj",) if DRY_PROD in labels and s["dry_traj"] else ())))
        seps = [k for k, x in enumerate(roles_.separate) if x]
        between = [k for k in range(seps[0], seps[-1] + 1) if not roles_.separate[k]] if seps else []
        if between:
            one = len(between) == 1
            later = next(k for k in seps if k > between[0])
            if all(stages[k]["kind"] == "min" for k in between):
                fix = (f"move {'it' if one else 'them'} before or after the separately run stages (a minimisation "
                       "always runs in the main script)")
            else:
                fix = (f"set 'Run in the separate script' to Yes for {'it' if one else 'them'}, or move "
                       f"{'it' if one else 'them'} before or after the separately run stages" +
                       (" (a minimisation always runs in the main script)"
                        if any(stages[k]["kind"] == "min" for k in between) else ""))
            out.append(Issue("error", f"{stage_list([tags[k] for k in between])} {'runs' if one else 'run'} in the "
                                      "main script between stages of the separate script: stage "
                                      f"{tags[later]} would start from a restart that the main script writes only "
                                      f"once the separate script has finished, so neither could finish; {fix}",
                             tuple(f"stages.{k}.{'kind' if stages[k]['kind'] == 'min' else 'separate'}"
                                   for k in between)))
        if jumps:
            listing = ", ".join(f"{n} {t:g} K" for _k, n, t in temps)
            out.append(Issue("warning", f"MD stages use different temperatures ({listing})",
                             tuple(f"stages.{k}.temp0" for k, _n, _t in temps)))
        if s["engine"] == "pmemd.MPI" and "{n}" not in s["mpi_launcher"] and str(s["nproc"]) not in s["mpi_launcher"]:
            out.append(Issue("warning", "the MPI launcher does not contain {n}; the process count is not "
                                        "passed", ("mpi_launcher",)))
        if s["engine"] == "pmemd" and any(st["kind"] == "md" and st["nstlim"] * st["dt"] > 10_000
                                          for st in stages):
            out.append(Issue("info", "single-core pmemd is slow for long runs; consider pmemd.cuda or "
                                     "pmemd.MPI", ("engine",)))
        if s["separate_production"] and not roles_.split:
            if not any(st.get("production") for st in stages if st["kind"] == "md"):
                out.append(Issue("info", "no stage is marked as production; everything runs in one script",
                                 ("separate_production",)))
            else:
                out.append(Issue("info", "every production stage runs in the main script ('Run in the separate "
                                         "script': No); everything runs in one script", ("separate_production",)))
        if not amber.env_has_amber(s):
            out.append(Issue("info", "no environment setup: pmemd and cpptraj must be on PATH when the "
                                     "script runs", ("env_setup",)))
        # WG-01: DISANG= cannot hold white space
        disang = ctx.inp("restraints")
        if needs and disang and re.search(r"\s", disang):
            out.append(Issue("error", "Restraints (DISANG): pmemd reads DISANG= up to the first space, and this path "
                                      f"has one: {disang}; give the file a path without spaces",
                             tuple(f"stages.{k}.distres" for k in needs) + ("input:restraints",)))
        return out

    T.check = check

    def output_values(self, s, ctx):
        runs = self._segments(s, ctx)
        out = {}
        top = ctx.value("topology")
        if top is not None and top.paths:
            out["topology"] = PortValue(list(top.paths), "parm7", dict(top.data))
        if runs:
            last = runs[-1]["stage"]
            data = {"velocities": last["kind"] == "md"}
            if last["kind"] == "md":
                data["temp0"] = last["temp0"]
            out["restart"] = PortValue([ctx.own(runs[-1]["rtag"], "rst7")], "rst7", data)
        roles_ = self.roles(s)
        tags = [self.stage_tag(st, k) for k, st in enumerate(s["stages"])]
        if roles_.exported:
            out["trajectory"] = PortValue([ctx.from_own(r["nc"]) for r in runs if r["index"] in roles_.exported],
                                          "nc", {"stages": [tags[k] for k in roles_.exported]})
        if s["dry_pdb"] and roles_.main:
            out["dry_pdb"] = PortValue([ctx.own("dry", "pdb")], "pdb")
        if roles_.dry:
            out["dry_topology"] = PortValue([ctx.own("dry", "parm7")], "parm7", {"box": False})
        if DRY_PROD in roles_.dry:
            out["dry_trajectory"] = PortValue([ctx.own("dry-prod", "nc")], "nc",
                                              {"stages": [tags[k] for k in roles_.dry[DRY_PROD]]})
        for label, members in roles_.dry.items():
            if label != DRY_PROD:
                out[f"dry_{label}"] = PortValue([ctx.own(f"dry-{label}", "nc")], "nc",
                                                {"stages": [tags[k] for k in members], "label": label})
        for k in roles_.dry_pdbs:
            out[f"dry_pdb_{tags[k]}"] = PortValue([ctx.own(f"dry-{tags[k]}", "pdb")], "pdb", {"stage": tags[k]})
        return out

    T.output_values = output_values

    def resources(self, s):
        stages = [st for st in s.get("stages", []) if st.get("kind") == "md"]
        dry = s.get("dry_pdb") or s.get("dry_traj") or any(dry_label(st) or st.get("dry_pdb") for st in stages)
        return ["ambertools", "pmemd"] + (["cpptraj"] if dry else [])

    T.resources = resources

    def _separate_done(self, s, ctx, runs, roles_):
        tags = [self.stage_tag(st, k) for k, st in enumerate(s["stages"])]
        tests = [f"finished {r['out']}" for r in runs if roles_.separate[r["index"]]]
        for k in sorted({r["index"] for r in runs if roles_.separate[r["index"]]}):
            for label, members in roles_.dry.items():
                if label != DRY_PROD and members[-1] == k:
                    tests.append(f"[ -s {ctx.name(f'dry-{label}', 'nc')} ]")
            if k in roles_.dry_pdbs:
                tests.append(f"[ -s {ctx.name(f'dry-{tags[k]}', 'pdb')} ]")
        prod = roles_.dry.get(DRY_PROD)
        if prod and roles_.separate[prod[-1]]:
            tests.append(f'[ -s {ctx.name("dry-prod", "nc")} ]')
        return tests

    def generate(self, s, ctx):
        files = []
        runs = self._segments(s, ctx)
        modes = self._restart_modes(s, ctx)
        disang = ctx.inp("restraints")
        solute = self._solute_mask(ctx)
        top, crd = ctx.inp("topology"), ctx.inp("coordinates")  # (hand-picked paths: quote_chosen, WG-01)
        mdin_of = {}
        for k, st in enumerate(s["stages"]):
            irest, ntx = modes[k]
            tag = self.stage_tag(st, k)
            name = ctx.name(tag, "in")
            files.append(GeneratedFile(name, self.mdin(st, irest, ntx, disang, solute), "input",
                                       f"pmemd input of stage {tag}"))
            nseg = st["segments"] if st["kind"] == "md" else 1
            for seg in range(1, nseg + 1):
                mdin_of[(k, seg)] = name
            if nseg > 1 and (irest == 0 or st["ramp"]):  # WG-04 (MDATK 0.1.0)
                cont = ctx.name(f"{tag}-cont", "in")
                files.append(GeneratedFile(cont, self.mdin(dict(st, ramp=False), 1, 5, disang, solute), "input",
                                           f"pmemd input of stage {tag}, segments 2-{nseg}"))
                for seg in range(2, nseg + 1):
                    mdin_of[(k, seg)] = cont
        engine = s["engine"]
        if engine == "pmemd.MPI":
            launcher = s["mpi_launcher"].replace("{n}", str(s["nproc"])).strip()
            pmemd = f"{launcher} pmemd.MPI".strip()
        else:
            pmemd = engine
        min_pmemd = "pmemd" if s["min_engine"] == "pmemd" else "$PMEMD"
        roles_ = self.roles(s)
        sep = roles_.separate
        prod_split = roles_.split
        tags = [self.stage_tag(st, k) for k, st in enumerate(s["stages"])]

        def preamble(title, script, separate=False):
            lines = script_header_b1(title, ctx, s, script, [f"Amber {s['amber_version']}; engine {engine}."],
                                     separate=separate)
            if engine == "pmemd.cuda" and s["gpu"].strip():
                lines += [f"export CUDA_VISIBLE_DEVICES={s['gpu'].strip()}", ""]
            # WC-04 (owner decision of 2026-11-29): a topology path with a character double quotes do not
            # protect goes through shell_quote (TOP='...'); every other path keeps TOP="..."
            top_word = shell_quote(top) if re.search(r'[$"`\\]', top) else f'"{top}"'
            lines += [f'PMEMD="{pmemd}"', f"TOP={top_word}", ""]
            if s["resume"]:
                lines += FINISHED_FN
            return lines

        main_name = ctx.name(self.tag, "sh")
        prod_name = ctx.name("amber-prod", "sh")
        what = ("the production stages" if all(st["production"] for k, st in enumerate(s["stages"]) if sep[k])
                else "the separately run stages")
        main = preamble("Amber MD stages", main_name)
        prod = preamble("Amber production" if what == "the production stages" else "Amber MD stages run separately",
                        prod_name, separate=True) if prod_split else main
        flag = waiting_file(main_name) if prod_split and s["waiting_exit"] == "file" else ""
        waiting = []
        before = []
        after = []
        if prod_split:
            head, waiting = separate_check(prod_name, _separate_done(self, s, ctx, runs, roles_), what, flag)
            main += ([] if s["resume"] else FINISHED_FN) + head
        strip_mask = re.sub(r"[ ]+", "", s["strip_mask"])
        dry_mask = re.sub(r"[ ]+", "", s["dry_mask"])
        parm_written = set()

        def made(path):
            return [require_file(path + PART_EXT, "cpptraj"), f"mv -f {path}{PART_EXT} {path}", ""]

        def dry_copies(k, script):
            out = []
            for label, members in roles_.dry.items():
                if label == DRY_PROD or members[-1] != k:
                    continue
                nc = ctx.name(f"dry-{label}", "nc")
                parm = script not in parm_written
                parm_written.add(script)
                made_from = [r for r in runs if r["index"] in members]
                lines = [f"# Dry, imaged copy of the trajectory of {stage_list([tags[m] for m in members])} "
                         f"(dry label {label})" + (" and the dry topology" if parm else ""),
                         "cpptraj << EOF", 'parm "$TOP"', *[f"trajin {r['nc']}" for r in made_from], "autoimage",
                         f"strip {dry_mask}" + (f" parmout {ctx.name('dry', 'parm7')}" if parm else ""),
                         f"trajout {nc}{PART_EXT} netcdf", "run", "EOF"] + made(nc)
                out.append((nc, [r["out"] for r in made_from], lines))
            if k in roles_.dry_pdbs:
                last = [r for r in runs if r["index"] == k][-1]
                pdb = ctx.name(f"dry-{tags[k]}", "pdb")
                lines = [f"# Strip a dry PDB of the last frame of {tags[k]} for visual checks",
                         "cpptraj << EOF", 'parm "$TOP"', f"trajin {last['rst']}", f"strip {strip_mask}",
                         f"trajout {pdb}{PART_EXT} pdb", "run", "EOF"] + made(pdb)
                out.append((pdb, [last["out"]], lines))
            return out

        held = []
        first_sep = next((k for k, x in enumerate(sep) if x), len(sep))
        prod_group = roles_.dry.get(DRY_PROD)
        prod_held = bool(prod_split and prod_group and prod_group[-1] < first_sep)
        mark_runs = prod_split and any(k < first_sep for k in [m[-1] for m in roles_.dry.values()] + roles_.dry_pdbs)
        prev_rst = crd
        seen_prod = False
        for r in runs:
            st = r["stage"]
            if prod_split and sep[r["index"]]:
                target, seen_prod = prod, True
            else:
                target = (after if seen_prod else before) if prod_split else main
            ref = crd if s["restraint_ref"] == "initial" else prev_rst
            exe = min_pmemd if st["kind"] == "min" else "$PMEMD"
            seg = f" (segment {r['seg']}/{r['nseg']})" if r["nseg"] > 1 else ""
            cmd = (f'{exe} -O -i {mdin_of[(r["index"], r["seg"])]} -p "$TOP" -c {prev_rst} -ref {ref} '
                   f'-o {r["out"]} -r {r["rst"]}' + (f" -x {r['nc']}" if r["nc"] else "") +
                   f' -inf {r["inf"]}')
            target.append(f"# {r['rtag']}{seg}: {st['title'] or st['name']}")
            ran = [f"{STAGES_RAN}=1"] if mark_runs and target is before else []
            if s["resume"]:
                target += [f"if finished {r['out']}; then",
                           f'  echo "{r["rtag"]}: already finished - skipping"',
                           "else", f"  {cmd}", *[f"  {x}" for x in ran], "fi"]
            else:
                target += [cmd, *ran]
            target += [require_file(r["rst"], f"pmemd ({r['rtag']})"), ""]
            prev_rst = r["rst"]
            if r["seg"] == r["nseg"]:
                in_sep = prod_split and sep[r["index"]]
                copies = dry_copies(r["index"], "separate" if in_sep else "main")
                if prod_split and not in_sep and not seen_prod:
                    held += copies
                else:
                    target += [line for _f, _outs, lines in copies for line in lines]
        prod_lines = (["# Dry, imaged copy of the production trajectory (and its topology)", "cpptraj << EOF",
                       'parm "$TOP"'] + [f"trajin {r['nc']}" for r in runs if r["index"] in prod_group]
                      + ["autoimage", f"strip {dry_mask} parmout {ctx.name('dry', 'parm7')}"]) if prod_group else []
        if prod_held:
            dry_prod = ctx.name("dry-prod", "nc")
            held.append((dry_prod, [r["out"] for r in runs if r["index"] in prod_group],
                         prod_lines + [f"trajout {dry_prod}{PART_EXT} netcdf", "run", "EOF"] + made(dry_prod)))
        if prod_split:
            main += skip_when_done(before, what)
            if held:
                main += OUT_OF_DATE_FN
            for path, outs, lines in held:
                main += [f'if [ -n "${{{STAGES_RAN}:-}}" ] || dry_out_of_date {path} {" ".join(outs)}; then']
                main += lines[:-1] + ["fi", ""]
            if after:
                main += waiting + after
                waiting = []
        main_runs = [r for r in runs if not (prod_split and sep[r["index"]])]
        if main_runs and s["dry_pdb"]:
            dry = ctx.name("dry", "pdb")
            main += [f"# Strip a dry PDB of {main_runs[-1]['rtag']} for visual checks",
                     "cpptraj << EOF", 'parm "$TOP"', f"trajin {main_runs[-1]['rst']}",
                     f"strip {strip_mask}", f"trajout {dry} pdb", "run",
                     "EOF", require_file(dry, "cpptraj"), ""]
        if prod_group and not prod_held:
            last = prod if prod_split and sep[prod_group[-1]] else main
            last += prod_lines + [f"trajout {ctx.name('dry-prod', 'nc')} netcdf", "run", "EOF",
                                  require_file(ctx.name("dry-prod", "nc"), "cpptraj"), ""]
        main += waiting + waiting_done(flag)
        files.append(GeneratedFile(main_name, "\n".join(main), "run", "runs the MD stages"))
        if prod_split:
            files.append(GeneratedFile(prod_name, "\n".join(prod), "run-separate", f"runs {what}"))
        return files

    T.generate = generate


def _patch_b1_gromacs():
    """MDATK 0.1.4.1's GROMACS step (B1): the waiting exit of the main script (separate_check, skip_when_done, the
    step's waiting_exit), the separate script's conda lines (MDATK_LOCAL), the stages after production in the main
    script after the wait, and the error for a stage of the main script between production stages. Hand-picked paths
    are quoted by the plan (quote_chosen, WG-01); the helper texts' fixes wrap this (_patch_modelling)."""
    from mdatk.workflows import gromacs
    from mdatk.workflows.base import require_file
    from mdatk.workflows.schema import GeneratedFile, Issue

    G = gromacs.GromacsTool
    check = G.check

    def prod_split_of(s):
        return bool(s["separate_production"] and any(st["production"] and st["integrator"] != "steep"
                                                     for st in s["stages"]))

    def check_b1(self, s, ctx):
        out = check(self, s, ctx)
        stages = s["stages"]
        if not stages or not prod_split_of(s):
            return out
        tags = self._tags(s)
        prod = [bool(st["production"] and st["integrator"] != "steep") for st in stages]
        seps = [k for k, x in enumerate(prod) if x]
        between = [k for k in range(seps[0], seps[-1] + 1) if not prod[k]]
        if not between:
            return out
        one = len(between) == 1
        later = next(k for k in seps if k > between[0])
        steep = [k for k in between if stages[k]["integrator"] == "steep"]
        issue = Issue("error", f"{'stage' if one else 'stages'} {', '.join(tags[k] for k in between)} "
                               f"{'runs' if one else 'run'} in the main script between production stages: "
                               f"stage {tags[later]} would start from a structure that the main script "
                               "writes only once the production script has finished, so neither could "
                               f"finish; make {'it a production stage' if one else 'them production stages'}"
                               f" or move {'it' if one else 'them'} before or after the production stages"
                               + (" (a minimisation always runs in the main script)" if steep else ""),
                      tuple(f"stages.{k}.{'integrator' if k in steep else 'production'}" for k in between))
        at = next((i for i, x in enumerate(out) if x.message.startswith("stages use different temperatures")),
                  len(out))
        return out[:at] + [issue] + out[at:]

    G.check = check_b1

    def generate(self, s, ctx):
        files = []
        n = ctx.name
        tags = self._tags(s)
        top, gro = self._top(s, ctx), self._gro(s, ctx)
        script = n(self.tag, "sh")
        prod_script = n("gromacs-prod", "sh")
        notes = [f"GROMACS {'2024+' if s['gmx_version'] == '2024' else '2023.3'}."]

        def preamble(title, name, separate=False):
            lines = script_header_b1(title, ctx, s, name, notes, separate=separate)
            if s["gmx_version"] == "2023" and s["module"].strip():
                lines += [f"module load {s['module'].strip()}", ""]
            return lines + [f'GMX="{s["gmx"].strip() or "gmx"}"', ""]

        main = preamble("GROMACS: conversion and MD stages", script)
        waiting = []
        prod_split = prod_split_of(s)
        flag = waiting_file(script) if prod_split and s["waiting_exit"] == "file" else ""
        if prod_split:
            done = [f"[ -s {n(tags[k], 'gro')} ]" for k, st in enumerate(s["stages"])
                    if st["production"] and st["integrator"] != "steep"]
            head, waiting = separate_check(prod_script, done, "the production stages", flag)
            main += head
        pre_start = len(main)
        need_posres = any(st["posres"] for st in s["stages"])
        if s["convert"] == "parmed":
            conv = n("convert", "py")
            files.append(GeneratedFile(conv, self._convert_script(s, ctx), "helper",
                                       "ParmEd conversion Amber -> GROMACS"))
            main += ["# Convert the Amber topology / coordinates with ParmEd",
                     f"python3 {conv} {ctx.inp('topology')} {ctx.inp('coordinates')} {top} {gro}",
                     require_file(top, "ParmEd"), ""]
        elif s["convert"] == "acpype":
            base_ = n("acpype")
            main += ["# Convert the Amber topology / coordinates with acpype",
                     f"rm -rf {base_}.amb2gmx",
                     f"acpype -p {ctx.inp('topology')} -x {ctx.inp('coordinates')} -b {base_}",
                     f"cp {base_}.amb2gmx/{base_}_GMX.top {top}",
                     f"cp {base_}.amb2gmx/{base_}_GMX.gro {gro}",
                     require_file(top, "acpype"), ""]
        if need_posres and s["convert"] != "none":
            posre = n("posre", "py")
            pattern = ctx.name("posre-MOLNAME", "itp").replace("MOLNAME", "{mol}")
            files.append(GeneratedFile(posre, gromacs.embed(
                gromacs._gmx_posre, {"ITP_PATTERN": pattern, "FORCE": float(s["posres_fc"])},
                "main(sys.argv[1:], ITP_PATTERN, FORCE)",
                f"Add RNA position restraints to a GROMACS topology - written by {gromacs.PROJECT_ABBREV} "
                f"{gromacs.__version__}.\n\nUsage: python3 THIS_SCRIPT TOPOLOGY.top"), "helper",
                "adds POSRES includes"))
            main += ["# Position restraints for the RNA (used by stages with define = -DPOSRES)",
                     f"python3 {posre} {top}", ""]
        prod = preamble("GROMACS production", prod_script, separate=True) if prod_split else main
        mdrun_flags = []
        if s["gpu"]:
            mdrun_flags.append("-nb gpu -pme gpu -bonded gpu")
        if s["ntomp"]:
            mdrun_flags.append(f"-ntomp {s['ntomp']}")
        if s["extra_mdrun"].strip():
            mdrun_flags.append(s["extra_mdrun"].strip())
        prev_gro, prev_cpt, prev_kind = gro, "", "start"
        after = []
        seen_prod = False
        for k, st in enumerate(s["stages"]):
            tag = tags[k]
            dyn = st["integrator"] != "steep"
            if dyn:
                mode = st["velocities"]
                if mode == "auto":
                    mode = "continue" if prev_kind == "md" else "new"
                gen_vel, cont = mode == "new", mode == "continue"
            else:
                gen_vel, cont = False, False
            files.append(GeneratedFile(n(tag, "mdp"), self.mdp(st, gen_vel, cont, f"{tag}: stage {k + 1}",
                                                               s["mass_repartition"]),
                                       "input", f"mdp of stage {tag}"))
            if prod_split and st["production"] and dyn:
                target, seen_prod = prod, True
            else:
                target = after if seen_prod else main
            ref = f" -r {prev_gro}" if st["posres"] else ""
            cpt = f" -t {prev_cpt}" if (dyn and cont and prev_cpt) else ""
            target += [f"# {tag}",
                       f"$GMX grompp -f {n(tag, 'mdp')} -c {prev_gro}{ref}{cpt} -p {top} -o {n(tag, 'tpr')} "
                       f"-maxwarn {s['maxwarn']}",
                       f"$GMX mdrun -deffnm {n(tag)}" + (" " + " ".join(mdrun_flags) if mdrun_flags else "")
                       + (" -update gpu" if s["gpu"] and s["update_gpu"] and st["integrator"] == "md" else ""),
                       require_file(n(tag, "gro"), f"mdrun ({tag})"), ""]
            prev_gro, prev_cpt = n(tag, "gro"), n(tag, "cpt")
            prev_kind = "md" if dyn else "min"
        if prod_split:
            main[pre_start:] = skip_when_done(main[pre_start:], "the production stages")
            if after:
                main += waiting + after
                waiting = []
        main += waiting + waiting_done(flag)
        files.append(GeneratedFile(script, "\n".join(main), "run", "runs the GROMACS stages"))
        if prod_split:
            files.append(GeneratedFile(prod_script, "\n".join(prod), "run-separate", "production stages"))
        return files

    G.generate = generate


# ---------------------------------------------------------------------------------------------
# FARFAR2, FARFAR2 models, SimRNA, RNAMake, VMD: WG-07, WG-08, WG-09

def _failed_runs(program, runs, fewer, missing):
    return [f"# a failed run does not stop the others and leaves fewer {fewer}; the step fails when every run failed",
            None,  # the xargs line
            'NFAILED=$(ls "$FAILED" | wc -l); rm -rf "$FAILED"',
            f'if [ "$NFAILED" -ge {runs} ]; then echo "ERROR: every {program} run failed (see above)" >&2; exit 1; fi',
            f'if [ "$NFAILED" -gt 0 ]; then echo "WARNING: $NFAILED of {runs} {program} runs failed (see above): '
            f'{missing} are missing" >&2; fi']


def _xargs_failures(text, s, program, fewer, missing, exports_old, exports_new):
    xargs = f"seq 1 {s['runs']} | xargs -P {s['parallel']} -I{{}} bash -c 'run_one {{}}'"
    block = _failed_runs(program, s["runs"], fewer, missing)
    block[1] = xargs + " || true"
    text = _sub(text, f"\n{exports_old}\n", f"\nFAILED=$(mktemp -d)\n{exports_new}\n")
    return _sub(text, f"\n{xargs}\n", "\n" + "\n".join(block) + "\n")


POSRE_OLD = """    if len(core) > 1 and core[0] in "RDL":
        core = core[1:]
"""
POSRE_NEW = """    if len(core) > 2 and core.startswith("LD"):  # L-DNA: LDA LDC LDG LDT (the units of MDATK's L-DNA library)
        core = core[2:]
    elif len(core) > 1 and core[0] in "RDL":
        core = core[1:]
"""


def _other_nucleotides():
    """WG-26: the nucleotides of data/sources/ccd beyond A C G U T (CH; 0A 0C 0G 0U; 0DA 0DC 0DG 0DT), read from
    the extracts as tools/extract_workflow_helpers.py reads them."""
    import csv

    ccd = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "data",
                       "sources", "ccd")

    def rows(name):
        with open(os.path.join(ccd, name), encoding="utf-8", newline="") as fh:
            return list(csv.DictReader(fh, delimiter="\t"))

    names = {r["comp_id"] for r in rows("protonated_cytidine_components.tsv")
             if r["release_status"] == "REL" and r["type"] == "RNA LINKING"}
    names |= {r["comp_id"] for r in rows("ribonucleotide_components.tsv")} - {"A", "C", "G", "U"}
    names |= {r["comp_id"] for r in rows("l_deoxyribonucleotide_atoms.tsv")}
    return sorted(names)


# WG-26 (milestone 8; MDBridge's own): the texts of tools/extract_workflow_helpers.py POSRE_WG26
POSRE_WG26 = [
    ('        body = ["; position restraints on nucleic-acid heavy atoms (written by MDATK)",\n',
     '        body = ["; position restraints on nucleic-acid heavy atoms (written by MDBridge)",\n'),
    ("\n\ndef is_nucleic(resname):\n",
     "\n\n# WG-26: nucleotides MDBridge knows besides A C G U T (data/sources/ccd: modified, L-RNA, L-DNA)\n"
     "OTHER_NUCLEOTIDES = (" + ", ".join(f'"{n}"' for n in _other_nucleotides()) + ")\n"
     "\n\ndef is_nucleic(resname):\n"),
    ('    return core in ("A", "C", "G", "U", "T")\n',
     '    return core in ("A", "C", "G", "U", "T") or core in OTHER_NUCLEOTIDES\n'),
]
# WG-27 (milestone 8; MDBridge's own): tools/extract_workflow_helpers.py PATCHES["convert"]
CONVERT_WG27 = ("    import parmed as pmd\n",
                "    try:\n"
                "        import parmed as pmd\n"
                "    except ImportError as exc:  # WG-27: the install advice instead of a traceback\n"
                "        print(f\"ERROR: the conversion needs ParmEd, which {sys.executable or 'python3'} cannot \"\n"
                "              f\"import ({exc}): install it (pip install parmed) or run this script in the \"\n"
                "              \"AmberTools environment\", file=sys.stderr)\n"
                "        return 1\n")


def posre_text(text: str) -> str:
    """The posre helper text with WG-21 and WG-26."""
    text = _sub(text, POSRE_OLD, POSRE_NEW)
    for old, new in POSRE_WG26:
        text = _sub(text, old, new)
    return text


# WG-23 (milestone 8; MDATK 0.0.16 helix_dist, unchanged in 0.1.2): the same texts as
# PATCHES["helix"] of tools/extract_workflow_helpers.py, which writes src/workflow/helpers/helix.py
HELIX_PATCHES = [
    ('''def base_letter(label):
    """Nucleotide letter of an Amber residue label (G, G5, G3, RG, LG, GN ... -> G)."""
    core = label.strip().upper().rstrip("0123456789")
    if core.endswith("N") and len(core) > 1:
        core = core[:-1]
    if len(core) > 1 and core[0] in "RLD":
        core = core[1:]
    return core
''', '''def base_letter(label):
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
    ("            if 1 <= res <= len(labels) and base_letter(labels[res - 1]) != letter:\n",
     "            if 1 <= res <= len(labels) and not same_base(base_letter(labels[res - 1]), letter):\n"),
]


def helix_text(text: str) -> str:
    """A text holding MDATK 0.0.4.1's helix_dist source (the module, or the helper amber-restraints writes)
    with WG-23 applied."""
    for old, new in HELIX_PATCHES:
        text = _sub(text, old, new)
    return text


def helix_functions():
    """MDATK 0.0.4.1's helix_dist module run with WG-23 applied, as a namespace of its functions."""
    import inspect

    from mdatk.workflows.scripts import helix_dist

    namespace = {"__name__": "helix_dist_wg23"}
    exec(compile(helix_text(inspect.getsource(helix_dist)), helix_dist.__file__, "exec"), namespace)
    return types.SimpleNamespace(**{k: v for k, v in namespace.items() if not k.startswith("__")})


def _patch_helix():  # WG-23
    from mdatk.workflows import amber
    from mdatk.workflows.scripts import helix_dist

    fixed = helix_functions()
    for name in ("base_letter", "same_base", "restraint_text"):
        setattr(helix_dist, name, getattr(fixed, name))
    helix_script = amber.helix_script

    def helix_script_wg23(pairs, s, source):
        return helix_text(helix_script(pairs, s, source))

    amber.helix_script = helix_script_wg23


NO_RESTRAINABLE_PAIRS = "the secondary structure contains no restrainable base pairs"


def _patch_restraints_command(cli):  # WG-24
    original = cli.cmd_workflow_restraints

    def cmd_workflow_restraints(args):
        from mdatk.workflows import rna
        from mdatk.workflows.amber import restraint_pairs

        s = {"wobble": args.wobble, "r1": args.r[0], "r2": args.r[1], "r3": args.r[2], "r4": args.r[3],
             "rk2": args.rk[0], "rk3": args.rk[1], "res_offset": args.offset}
        pairs, issues = restraint_pairs(rna.build_model(args.sequence, args.dotbracket), s)
        nothing = [i.level == "warning" and i.message == NO_RESTRAINABLE_PAIRS for i in issues]
        if pairs and not any(nothing) and not any(i.level == "error" for i in issues):
            return original(args)
        for issue, empty in zip(issues, nothing):
            print(f"{'ERROR' if empty else issue.level.upper()}: {issue.message}", file=sys.stderr)
        return 1  # nothing written

    cli.cmd_workflow_restraints = cmd_workflow_restraints


# ---------------------------------------------------------------------------------------------
# WG-28 / WG-29 (milestone 8 W1-A): the scripts call MDBridge's commands instead of MDATK's helpers

# the pairs file of `workflow restraints --pairs` (restraints::pairsFileText; make_restraints_cases.py
# records the same writer's output)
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


NOTHING_TO_RESTRAIN = "nothing to restrain: the secondary structure has no base pairs"


def _virtual_issues(s, ctx):
    """WG-29 (MDATK 0.0.12 AmberBuildTool._check_input_backbone, its virtual-residue part)."""
    from mdatk.workflows.schema import Issue

    path = ctx.existing("structure")
    if not path:
        return []
    try:
        with open(path, encoding="utf-8", errors="replace") as fh:
            lines = fh.read().splitlines()
    except OSError:
        return []
    virtual = {(ln[21:22], ln[22:27]) for ln in lines if ln.startswith(("ATOM", "HETATM"))
               and ln[17:20].strip().upper() in VIRTUAL}
    if not virtual:
        return []
    name = os.path.basename(path)
    if s["prep"] and s["drop_virtual"]:
        return [Issue("info", f"{name}: {len(virtual)} Rosetta virtual residue(s) (VRT / XXX) are removed before "
                              "tleap", ("drop_virtual",))]
    return [Issue("warning", f"{name} has {len(virtual)} Rosetta virtual residue(s) (VRT / XXX): tleap cannot "
                             "type their atoms; tick 'Remove Rosetta virtual residues'", ("drop_virtual", "prep"))]


def _protonated_issues(s, ctx):
    """CH-24 (MDATK 0.1.3 AmberBuildTool._check_protonated, MDBridge's fix: a library, as the builder writes CH with
    and without hydrogens): N3-protonated cytidines CH in the structure, for which AmberTools has no unit."""
    from mdatk import pdbtools
    from mdatk.workflows.schema import Issue

    ch = "CH"
    path = ctx.existing("structure")
    if path:
        try:
            struct = pdbtools.read_pdb(path)
        except (OSError, pdbtools.PDBError):
            return []
        found = [r for r in struct.residues() if r.name.strip().upper() == ch]
        if not found:
            return []
        where = (f"{os.path.basename(path)} has {len(found)} N3-protonated cytidine(s) {ch} "
                 f"({pdbtools._residue_ranges(found)})")
    else:
        count = ctx.data("structure").get("protonated_c", 0)
        if not count:
            return []
        where = f"the structure from the earlier step has {count} N3-protonated cytidine(s) {ch} (the C+ of G·C+ Hoogsteen pairs)"
    leap = s["leap_before_params"] + "\n" + s["leap_before_load"]
    units, unread = _lib_units(_own_libs(s), ctx)
    units |= _leap_sources(leap)[3]
    if ch in units or _pdb_res_maps(leap).get(ch):
        return [Issue("info", f"{where}: built from the {ch} unit of your own files", ("extra_libs",))]
    fix = (f"list a library with a {ch} unit under Force field (or map {ch} onto one of your units with addPdbResMap "
           "under 'Leap commands before loadpdb')")
    if unread:
        return [Issue("warning", f"{where}: AmberTools' RNA libraries (OL3 and the others) have no {ch} unit; cannot "
                                 f"check {', '.join(unread)} for one until the file can be read. Otherwise {fix}",
                      ("extra_libs",))]
    return [Issue("error", f"{where}: AmberTools' RNA libraries (OL3 and the others) have no {ch} unit, so tleap "
                           f"cannot build them: {fix}", ("extra_libs", "leap_before_load"))]


def _patch_subcommands():
    from mdatk.workflows import amber
    from mdatk.workflows.base import require_file
    from mdatk.workflows.schema import GeneratedFile, Issue

    # amber-build (WG-29)
    A = amber.AmberBuildTool
    check_lrna = A._check_lrna

    def _check_lrna_wg29(self, s, ctx):  # the virtual residues right after the L-RNA checks, as 0.0.12
        return check_lrna(self, s, ctx) + _virtual_issues(s, ctx) + _protonated_issues(s, ctx)  # (CH-24 after them)

    A._check_lrna = _check_lrna_wg29
    output_values = A.output_values

    def output_values_wg29(self, s, ctx):
        drop = bool(s["prep"] and s["drop_virtual"])
        amber.count_solute_residues = lambda path: count_solute_residues(path, drop)
        try:
            return output_values(self, s, ctx)
        finally:
            amber.count_solute_residues = count_solute_residues

    A.output_values = output_values_wg29
    generate = A.generate

    def generate_wg29(self, s, ctx):
        files = generate(self, s, ctx)
        n = ctx.name
        script = n(self.tag, "sh")
        text = next(f.content for f in files if f.name == script)
        helpers = []
        if self._cp_lib(s):
            helpers.append(n("cp-lib", "py"))
            text = _sub(text, f'python3 {helpers[-1]} "$AMBERHOME" .', f'{MDBRIDGE_WORD} amber cp-lib "$AMBERHOME" .')
            text = _sub(text, require_file("RNA_CP.lib", "the CP helper"),
                        require_file("RNA_CP.lib", "mdbridge amber cp-lib"))
        if self._solvated(s) and s["water"] == "tip4p2005":
            helpers.append(n("tip4p2005", "py"))
            text = _sub(text, f'python3 {helpers[-1]} "$AMBERHOME" .', f'{MDBRIDGE_WORD} amber tip4p2005 "$AMBERHOME" .')
            text = _sub(text, require_file("tip4p2005box.off", "the TIP4P/2005 helper"),
                        require_file("tip4p2005box.off", "mdbridge amber tip4p2005"))
        if s["prep"]:
            prep_py, prep_pdb = n("prep", "py"), n("prep", "pdb")
            helpers.append(prep_py)
            line = re.search(rf"^python3 {re.escape(prep_py)} (.*) {re.escape(prep_pdb)}$", text, re.MULTILINE)
            flags = "".join(f" {flag}" for key, flag in (("strip_5p", "--keep-5p"), ("gap_ter", "--no-gap-ter"),
                                                         ("strip_water", "--keep-water"),
                                                         ("drop_virtual", "--keep-virtual")) if not s[key])
            text = _sub(text, line.group(0), f"{MDBRIDGE_WORD} pdb prep {line.group(1)} {prep_pdb}{flags}\n"
                        + require_file(prep_pdb, "mdbridge pdb prep"))
        if not helpers:
            return files
        if MDBRIDGE_LINES[1] not in text:
            text = _insert_mdbridge(text)
        return _replace_file([f for f in files if f.name not in helpers], script, text)

    A.generate = generate_wg29

    # amber-restraints (WG-28)
    R = amber.AmberRestraintsTool
    check_r = R.check

    def check_wg28(self, s, ctx):
        out = check_r(self, s, ctx)
        if not any(i.level == "warning" and i.message == NO_RESTRAINABLE_PAIRS for i in out):
            return out
        model = amber.secondary_structure(s, ctx)[0]
        message = NOTHING_TO_RESTRAIN if not model.pairs else "nothing to restrain: " + NO_RESTRAINABLE_PAIRS
        return [Issue("error", message, i.keys) if i.level == "warning" and i.message == NO_RESTRAINABLE_PAIRS
                else i for i in out]

    R.check = check_wg28
    generate_r = R.generate

    def generate_wg28(self, s, ctx):
        files = generate_r(self, s, ctx)
        model, source, _ = amber.secondary_structure(s, ctx)
        pairs, _ = amber.restraint_pairs(model, s)
        n = ctx.name
        helix_py, pairs_name, dist = n("helix", "py"), n("helix", "pairs"), n("helix", "dist")
        script = n(self.tag, "sh")
        text = next(f.content for f in files if f.name == script)
        line = re.search(rf"^python3 {re.escape(helix_py)} (.*) {re.escape(dist)}$", text, re.MULTILINE)
        text = _sub(text, line.group(0),
                    f"{MDBRIDGE_WORD} workflow restraints --top {line.group(1)} --pairs {pairs_name} -o {dist}")
        text = _sub(text, require_file(dist, "the restraint script"), require_file(dist, "mdbridge workflow restraints"))
        pairs_file = GeneratedFile(pairs_name, pairs_file_text(pairs, s, source), "input",
                                   "base pairs and window for mdbridge workflow restraints")
        files = [pairs_file if f.name == helix_py else f for f in files]
        return _replace_file(files, script, _insert_mdbridge(text))

    R.generate = generate_wg28


# ---------------------------------------------------------------------------------------------
# WG-33 (MDBridge's own; MDATK 0.1.3 unchanged): amber-build without AMBERHOME and without tleap on PATH
# stops with its own message; MDATK's lookup gives "." there and its message named it as the data directory

AMBERHOME_LOOKUP = 'AMBERHOME="${AMBERHOME:-$(dirname "$(dirname "$(readlink -f "$(command -v tleap)")")")}"'
AMBERHOME_GUARD = ('[ -n "${AMBERHOME:-}" ] || command -v tleap > /dev/null || { echo "ERROR: AmberTools not found: '
                   'AMBERHOME is not set and tleap is not on PATH; set AMBERHOME or put tleap on PATH" >&2; exit 1; }')


def _patch_wg33():
    from mdatk.workflows import amber

    A = amber.AmberBuildTool
    generate = A.generate

    def generate_wg33(self, s, ctx):
        files = generate(self, s, ctx)
        script = ctx.name(self.tag, "sh")
        text = next(f.content for f in files if f.name == script)
        if AMBERHOME_LOOKUP not in text or AMBERHOME_GUARD in text:
            return files
        return _replace_file(files, script, _sub(text, AMBERHOME_LOOKUP, AMBERHOME_GUARD + "\n" + AMBERHOME_LOOKUP))

    A.generate = generate_wg33


# ---------------------------------------------------------------------------------------------
# TERM-03 (MDBridge's own): the checks name MDBridge where MDBridge does the work (the schema's texts:
# SCHEMA_TEXTS; the ported L-RNA and Mg²⁺ checks above say it already)

TERM03_ISSUES = [
    ("convert with ParmEd (MDATK carries them over as [ nonbond_params ])",
     "convert with ParmEd (MDBridge's conversion carries them over as [ nonbond_params ])"),
]


def _patch_term03():
    import dataclasses

    from mdatk.workflows import gromacs

    G = gromacs.GromacsTool
    check = G.check

    def check_term03(self, s, ctx):
        out = []
        for i in check(self, s, ctx):
            message = i.message
            for old, new in TERM03_ISSUES:
                message = message.replace(old, new)
            out.append(dataclasses.replace(i, message=message))
        return out

    G.check = check_term03


def _patch_modelling():
    from mdatk.workflows import farfar2, gromacs, rnamake, simrna, vmd

    G = gromacs.GromacsTool if hasattr(gromacs, "GromacsTool") else next(
        v for v in vars(gromacs).values() if isinstance(v, type) and getattr(v, "name", "") == "gromacs")
    generate_g = G.generate

    def generate_gromacs(self, s, ctx):  # WG-21 (MDATK 0.1.0), WG-26, WG-27
        files = generate_g(self, s, ctx)
        posre, convert = ctx.name("posre", "py"), ctx.name("convert", "py")
        files = [_replace_file([f], posre, posre_text(f.content))[0] if f.name == posre else f for f in files]
        return [_replace_file([f], convert, _sub(f.content, *CONVERT_WG27))[0] if f.name == convert else f
                for f in files]

    G.generate = generate_gromacs

    F = farfar2.FarfarTool
    generate_f = F.generate

    def generate_farfar2(self, s, ctx):  # WG-07 (MDATK 0.1.0)
        files = generate_f(self, s, ctx)
        script = ctx.name(self.tag, "sh")
        text = next(f.content for f in files if f.name == script)
        text = _sub(text, '|| return 0\n', '|| return 1\n')
        log = re.search(r'\|\| echo "run \$N failed - see ([^"]+)" >&2\n', text)
        text = _sub(text, log.group(0), f'|| {{ echo "run $N failed - see {log.group(1)}" >&2; : > "$FAILED/$N"; '
                                        'return 1; }\n')
        text = _xargs_failures(text, s, "rna_denovo", "models", "their models", "export FLAGS", "export FLAGS FAILED")
        return _replace_file(files, script, text)

    F.generate = generate_farfar2

    M = farfar2.FarfarModelsTool
    generate_m = M.generate

    def generate_models(self, s, ctx):  # WG-09 (MDATK 0.1.0)
        files = generate_m(self, s, ctx)
        script = ctx.name(self.tag, "sh")
        text = next(f.content for f in files if f.name == script)
        every = ctx.name("model-MODELNUM", "pdb").replace("MODELNUM", "[0-9]*")
        old = f"# Extract the best {s['n_models']} models as numbered PDB files\nK=0\n"
        new = (f"# Extract the best {s['n_models']} models as numbered PDB files (those of an earlier run go first)\n"
               f"rm -f {ctx.name('models', 'txt')} {every}\nK=0\n")
        text = _sub(text, old, new)
        if s["dssr"]:  # WG-19 (MDATK 0.1.0)
            pattern = ctx.name("model-MODELNUM", "pdb").replace("MODELNUM", "[0-9][0-9]")
            text = _sub(text, f"# Annotate every model with DSSR\nfor f in {pattern}; do\n",
                        f"# Annotate every model with DSSR\nfor f in {every}; do\n")
        return _replace_file(files, script, text)

    M.generate = generate_models

    S = simrna.SimRNATool
    generate_s = S.generate

    def generate_simrna(self, s, ctx):  # WG-07, WG-08, WG-09 (MDATK 0.1.0)
        files = generate_s(self, s, ctx)
        script = ctx.name(self.tag, "sh")
        text = next(f.content for f in files if f.name == script)
        text = _sub(text, '|| return 0\n', '|| return 1\n')
        log = re.search(r'\|\| echo "run \$N failed - see ([^"]+)" >&2\n', text)
        text = _sub(text, log.group(0), f'|| {{ echo "run $N failed - see {log.group(1)}" >&2; : > "$FAILED/$N"; '
                                        'return 1; }\n')
        text = _xargs_failures(text, s, "SimRNA", "frames", "their trajectories", "export SIMRNA_DIR",
                               "export SIMRNA_DIR FAILED")
        if not s["cluster"]:  # WG-20 (MDATK 0.1.0): the output 'trajectory' (with clustering its script writes it)
            from mdatk.workflows.base import require_file

            all_trafl = ctx.name("simrna-all", "trafl")
            text += "\n".join(["", "# all replica trajectories of all runs", f"cat runs/r*/*.trafl > {all_trafl}",
                               require_file(all_trafl, "SimRNA"), ""])
        files = _replace_file(files, script, text)
        if s["cluster"]:
            cluster = ctx.name("simrna-cluster", "sh")
            text = next(f.content for f in files if f.name == cluster)
            text = _sub(text, "REF=$(ls runs/r*/*-000001.pdb 2>/dev/null | head -n 1)\n",
                        "REF=$(ls runs/r*/*-000001.pdb 2>/dev/null | head -n 1 || true)\n")
            all_trafl = ctx.name("simrna-all", "trafl")
            models = ctx.name("model-MODELNUM", "pdb").replace("MODELNUM", "[0-9]*")
            text = _sub(text, '[ -n "$REF" ] || { echo "ERROR: no first-frame PDB found in runs/" >&2; exit 1; }\n\n',
                        '[ -n "$REF" ] || { echo "ERROR: no first-frame PDB found in runs/" >&2; exit 1; }\n\n'
                        "# the clusters and models of an earlier run go first: another threshold names its clusters\n"
                        "# differently, and the loop below would read them\n"
                        f"rm -f {all_trafl[:-6]}_thrs*_clust* {models}\n")
            files = _replace_file(files, cluster, text)
        return files

    S.generate = generate_simrna

    R = rnamake.RNAMakeTool
    generate_r = R.generate

    def generate_rnamake(self, s, ctx):  # WG-09 (MDATK 0.1.0)
        files = generate_r(self, s, ctx)
        if not s["dump_pdbs"]:
            return files
        script = ctx.name(self.tag, "sh")
        text = next(f.content for f in files if f.name == script)
        pattern = ctx.name("design-MODELNUM", "pdb").replace("MODELNUM", "[0-9]*")
        old = "\n\n# Build motif paths between the base pairs, optimise sequences, score designs\n"
        new = ("\n\n# The design PDBs of an earlier run go first\nrm -f design.*.pdb " + pattern + "\n" + old[1:])
        return _replace_file(files, script, _sub(text, old, new))

    R.generate = generate_rnamake

    V = vmd.VMDTool
    generate_v = V.generate

    def generate_vmd(self, s, ctx):  # WG-09 (MDATK 0.1.0)
        files = generate_v(self, s, ctx)
        if s["render"] != "movie":
            return files
        script = ctx.name(self.tag, "sh")
        text = next(f.content for f in files if f.name == script)
        exe = s["vmd_exe"].strip() or "vmd"
        batch = "-dispdev text " if s["renderer"] == "TachyonInternal" else ""
        line = f"\n{exe} {batch}-e {ctx.name(self.tag, 'tcl')}\n"
        return _replace_file(files, script, _sub(text, line, "\n# the frames of an earlier run go first\n"
                                                             "rm -f frames/frame.*.tga" + line))

    V.generate = generate_vmd


# ---------------------------------------------------------------------------------------------
# VMD: GV-01, GV-02

_VMD_QUALIFIED = re.compile(r"([A-Za-z][A-Za-z0-9]*):(-?[0-9]+)(?:[-:](-?[0-9]+))?")  # MDATK's "A:30-40"


def vmd_residue_selection(residues: str) -> str:
    """GV-02 (MDATK 0.0.10 vmd.residue_selection): '1-12, 20, A:30-40' -> '(resid 1 to 12 20) or (chain A
    and resid 30 to 40)'; plain ranges alone give 'resid 1 to 12 20'; '' when an item is not a range."""
    by_chain = {}  # chain ("": none) -> resid items, in the order given
    for tok in re.split(r"[,\s]+", (residues or "").strip()):
        if not tok:
            continue
        q = _VMD_QUALIFIED.fullmatch(tok)
        m = re.fullmatch(r"(-?[0-9]+)(?:-(-?[0-9]+))?", tok.split(":")[-1])  # unqualified: read as before
        if not (q or m):
            return ""
        chain, a, b = q.groups() if q else ("", *m.groups())
        by_chain.setdefault(chain, []).append(f"{a} to {b}" if b else a)
    parts = [f"chain {c} and resid {' '.join(items)}" if c else f"resid {' '.join(items)}"
             for c, items in by_chain.items()]
    return parts[0] if len(parts) == 1 else " or ".join(f"({p})" for p in parts)


def vmd_hex_rgb(color: str):
    """GV-01: grey for a colour that is not six hexadecimal digits after its '#'."""
    c = (color or "#888888").lstrip("#")
    if not re.fullmatch(r"[0-9A-Fa-f]{6}", c):
        return (0.5, 0.5, 0.5)
    return tuple(int(c[k:k + 2], 16) / 255.0 for k in (0, 2, 4))


def _patch_vmd_groups():
    from mdatk.workflows import vmd

    vmd.residue_selection = vmd_residue_selection
    vmd._hex_rgb = vmd_hex_rgb


# ---------------------------------------------------------------------------------------------
# structure builder: WG-18 / D6

def _patch_builder():
    from mdatk.workflows import buildstep

    B = buildstep.StructureBuilderTool if hasattr(buildstep, "StructureBuilderTool") else None
    if B is None:
        B = next(v for v in vars(buildstep).values() if isinstance(v, type) and getattr(v, "name", "") ==
                 "structure-builder")

    def runs_mdbridge(s):
        return (s["python"].strip() or "python3") == "python3"

    mdatk_words = B.mdatk

    def mdatk(s):
        return [MDBRIDGE_WORD] if runs_mdbridge(s) else mdatk_words(s)

    B.mdatk = staticmethod(mdatk)
    check = B.check

    def check_term05(self, s, ctx):  # TERM-05: an empty Python runs MDBridge's builder, as python3
        return [i for i in check(self, s, ctx) if i.message != "give the Python interpreter"]

    B.check = check_term05
    generate = B.generate

    def generate_d6(self, s, ctx):
        files = generate(self, s, ctx)
        if not runs_mdbridge(s):
            return files
        script = ctx.name(self.tag, "sh")
        text = next(f.content for f in files if f.name == script)
        text = _sub(text, "\n# MDATK structure builder: ", f"\n# {NAME} structure builder: ")
        text = _sub(text, "# MDATK must be importable by the Python below (installed, or its folder on PYTHONPATH).\n",
                    "# MDBridge must be on PATH, or MDBRIDGE must name the program.\n")
        text = _sub(text, "ERROR: mdatk build did not write", "ERROR: mdbridge build did not write")
        return _replace_file(files, script, _insert_mdbridge(text))

    B.generate = generate_d6

    # CH-23 (MDATK 0.1.3 citations.helix_resources, chosen in one place): the step cites what the command line and
    # the builder window cite for the helix, the RNA triple helices of the Hoogsteen duplex and the
    # pyrimidine-motif triplex too (pdb-triplexes, D19)
    resources = B.resources

    def resources_ch23(self, s):
        used = resources(self, s)
        if (s["mode"] == "helix" and "pdb-4jrd" in used
                and (self._pairing(s) == "hoogsteen" or self._triplex(s) == "hoogsteen")):
            from mdatk.citations import RESOURCES
            used = used + [r for r in ("pdb-triplexes",) if r in RESOURCES]
        if s["mode"] == "helix" and used == ["arnott-arna"]:  # CH-26: the crystal structures of the Watson-Crick unit
            from mdatk.citations import RESOURCES
            used = used + [r for r in ("arna-crystal",) if r in RESOURCES]
        return used

    B.resources = resources_ch23

    # CH-24 (MDATK 0.1.3 buildstep output_values / builder.protonated_cytosines): a helix with N3-protonated
    # cytidines says how many in its port data (MDBridge writes CH with and without hydrogens, D only)
    output_values = B.output_values

    def output_values_ch24(self, s, ctx):
        out = output_values(self, s, ctx)
        if s["mode"] == "helix":
            plus = protonated_cytidines(s["sequence"], self._partner(s), self._pairing(s), self._triplex(s),
                                        self._third(s), s["chirality"])
            if plus:
                out["pdb"].data["protonated_c"] = plus
        return out

    B.output_values = output_values_ch24


# ---------------------------------------------------------------------------------------------
# Milestone 9 A2: MDATK 0.1.4's generator changes (its own code, ported): GB radii (WG-37), the builder's port
# data (WG-40)

def pbradii(s):
    """WG-37 (MDATK 0.1.4 AmberBuildTool.pbradii): the generalized Born radii set the topology will carry: the
    option's, else tleap's default; a 'set default PBRadii' in the step's own leap commands wins."""
    own = PBRADII_LINE.findall("\n".join(s.get(k, "") for k in ("leap_before_params", "leap_before_load",
                                                                   "leap_after_load")))
    if own:
        return own[-1].lower()
    return LEAP_DEFAULT_PBRADII if s.get("pbradii", "default") == "default" else s["pbradii"]


def _patch_a2():
    from mdatk.workflows import amber, buildstep
    from mdatk.workflows.base import extra_lines

    A = amber.AmberBuildTool
    leap = A._leap

    def leap_wg37(self, s, ctx, title, pdb_in, stem, wet, save_pdb):
        """0.1.4: 'set default PBRadii <set>' after the libraries, before the leap commands before loadpdb."""
        text = leap(self, s, ctx, title, pdb_in, stem, wet, save_pdb)
        if s.get("pbradii", "default") == "default":
            return text
        lines = text.split("\n")
        at = lines.index(f'mol = loadpdb "{pdb_in}"') - len(extra_lines(s["leap_before_load"]))
        lines.insert(at, f"set default PBRadii {s['pbradii']}")
        return "\n".join(lines)

    A._leap = leap_wg37
    output_values = A.output_values

    def output_values_wg37(self, s, ctx):
        """0.1.4: every output's data carries box_shape and pbradii after four_site_water."""
        out = output_values(self, s, ctx)
        more = {"box_shape": s["box"] if s["water"] != "none" else "", "pbradii": pbradii(s)}
        for value in out.values():
            items = list(value.data.items())
            at = [k for k, _v in items].index("four_site_water") + 1
            value.data = dict(items[:at] + list(more.items()) + items[at:])
        return out

    A.output_values = output_values_wg37
    B = buildstep.StructureBuilderTool
    output_values_b = B.output_values

    def output_values_wg40(self, s, ctx):
        """0.1.4 (model_data): a helix with hydrogens or 5'-phosphates says so in its PDB's port data."""
        out = output_values_b(self, s, ctx)
        if s["mode"] == "helix":
            for key in ("hydrogens", "phosphate5"):
                if s.get(key):
                    out["pdb"].data[key] = True
        return out

    B.output_values = output_values_wg40


def protonated_cytidines(sequence, partner="auto", pairing="wc", triplex=None, third="auto", chirality="D"):
    """CH-24: chem::protonatedCytidines (MDATK 0.1.3 builder.protonated_cytosines without its hydrogens test): the
    cytidines of the canonical G·C+ Hoogsteen pairs and C+·G-C triples of a D build; 0 for a refused build."""
    from mdatk import builder as Bu
    import improvements_chem as ic

    if (chirality or "D").strip().upper() != "D":
        return 0
    try:
        p, motif = Bu.check_pairing(pairing), Bu.check_triplex(triplex)
        seq, other, _notes = Bu.resolve_partner(sequence, partner, p)
        if other is None or (motif and p != "wc") or ic.refusal(p, motif) or ic.sequence_refusal(p, motif, seq, other):
            return 0
        if p == "hoogsteen":
            kinds = Bu.pairing_kinds(seq, other, p)
        elif motif == "hoogsteen":
            kinds = Bu.triplex_kinds(seq, Bu.resolve_third(seq, third, motif)[0], motif)
        else:
            return 0
    except Bu.BuildError:
        return 0
    return sum(1 for a, b, k in kinds if (a, b, k) == ("G", "C", "canonical"))


# ---------------------------------------------------------------------------------------------
# restraint dictionaries: D3

def _patch_dicts():
    from mdatk.workflows import dictstep

    D = next(v for v in vars(dictstep).values() if isinstance(v, type) and getattr(v, "name", "") == "restraint-dicts")
    generate = D.generate

    def generate_d3(self, s, ctx):
        files = generate(self, s, ctx)
        helper = ctx.name("dictionaries", "py")
        script = ctx.name(self.tag, "sh")
        files = [f for f in files if f.name != helper]
        text = next(f.content for f in files if f.name == script)
        text = _sub(text, f"python3 {helper} finish ", f"{MDBRIDGE_WORD} dict finish ")
        text = _sub(text, "ERROR: dictionaries.py finish did not write", "ERROR: mdbridge dict finish did not write")
        return _replace_file(files, script, _insert_mdbridge(text))

    D.generate = generate_d3


# ---------------------------------------------------------------------------------------------
# restraint dictionaries and refinement: RF-01, RF-02, RF-03 (W2-D)

RF_TEXTS = [
    ("MDATK's table", "MDBridge's table"),  # RF-01
    ("the MDATK table", "the MDBridge table"),
    ("'mdatk pdb clean --scheme ccd'", "'mdbridge pdb clean --scheme ccd'"),  # RF-02
    ("'mdatk pdb annotate'", "'mdbridge pdb annotate'"),
    ("the annotation has no STACK records (they come from the barnaba engine)",  # RF-03
     "the annotation has no STACK records (they come from MDATK's barnaba engine; 'mdbridge pdb annotate' "
     "writes none)"),
]


def rf_text(text: str) -> str:
    for old, new in RF_TEXTS:
        text = text.replace(old, new)
    return text


def _rf_issues(issues):
    import dataclasses

    return [dataclasses.replace(i, message=rf_text(i.message)) for i in issues]


def _patch_refine_names():
    import dataclasses

    from mdatk.workflows import dictstep, refine

    D = next(v for v in vars(dictstep).values() if isinstance(v, type) and getattr(v, "name", "") == "restraint-dicts")
    check, smiles, generate = D.check, D._smiles, D.generate

    def check_rf(self, s, ctx):
        return _rf_issues(check(self, s, ctx))

    def smiles_rf(self, s, codes, preview=False):
        out, notes = smiles(self, s, codes, preview)
        return ({c: (v, "MDBridge table" if origin == "MDATK table" else origin) for c, (v, origin) in out.items()},
                [rf_text(n) for n in notes])

    def generate_rf(self, s, ctx):
        return [dataclasses.replace(f, description=rf_text(f.description)) for f in generate(self, s, ctx)]

    D.check, D._smiles, D.generate = check_rf, smiles_rf, generate_rf

    model_issues = refine.model_issues

    def model_issues_rf(s, ctx, program):
        return _rf_issues(model_issues(s, ctx, program))

    refine.model_issues = model_issues_rf
    _patch_refine_dna()
    annotation_pairs = refine.PhenixRSRTool._annotation_pairs

    def annotation_pairs_rf(self, s, ctx):
        pairs, stacks, source, issues = annotation_pairs(self, s, ctx)
        return pairs, stacks, source, _rf_issues(issues)

    refine.PhenixRSRTool._annotation_pairs = annotation_pairs_rf


L_DNA_PARENTS = ("0DA", "0DC", "0DG", "0DT")
DNA_FIX = ("rename them to the CCD components DA, DC, DG, DT (L-DNA: 0DA, 0DC, 0DG, 0DT; no 5'/3' variants) "
           "first: 'mdbridge pdb clean' renames RNA only")


def _patch_refine_dna():
    """RF-05 (and RF-02): MDATK 0.1.2's model_report and model_issues of the refinement checks, ported
    (MDATK's own code), without 0.1.x's builder port data."""
    from mdatk import pdbtools
    from mdatk.workflows import refine
    from mdatk.workflows.schema import Issue

    reports = {}

    def model_report(path):
        try:
            key = (path, os.path.getmtime(path))
        except OSError as exc:
            return refine.ModelReport(problem=str(exc))
        if key in reports:
            return reports[key]
        report = refine.ModelReport()
        report.foreign_dna, report.l_dna_with_d_names = {}, []
        try:
            s = pdbtools.read_pdb(path)
        except (OSError, pdbtools.PDBError) as exc:
            report.problem = f"could not read {os.path.basename(path)}: {exc}"
            reports[key] = report
            return report
        report.annotated = any(line.startswith("REMARK 950") for line in s.header)
        report.pairs, report.stacks = refine.read_annotation(s.header)
        names_d = {}
        for res in s.residues():
            report.residues.append((res.chain, res.resseq))
            nt = pdbtools._nucleotide(res)
            if nt is None:
                continue
            name = res.name.strip().upper()
            report.nucleotides.append((res.chain, res.resseq, res.icode.strip(), nt.base))
            if name in refine.L_PARENTS or name in L_DNA_PARENTS:
                report.l_parents.append(name)
            elif name in refine.L_VARIANTS:
                report.l_variants.append(name)
                if name.endswith("5") and any(a.name in ("P", "OP1", "OP2", "OP3") for a in res.atoms):
                    report.phosphate5.append(res.label)
            elif name not in refine.CCD_NUCLEOTIDES:
                names = report.foreign_dna if getattr(nt, "sugar", "rna") == "dna" else report.foreign
                names[name] = names.get(name, 0) + 1
            names_d[id(res)] = (nt.chirality, getattr(nt, "sugar", "rna"))
        pdbtools.assign_chirality(s, detect=True)
        for res in s.residues():
            named, sugar = names_d.get(id(res), ("", ""))
            if named == "D" and res.chirality == "L":
                (report.l_dna_with_d_names if sugar == "dna" else report.l_with_d_names).append(res.label)
        report.l_parents = sorted(set(report.l_parents))
        report.l_variants = sorted(set(report.l_variants))
        reports[key] = report
        return report

    refine.model_report = model_report

    def model_issues(s, ctx, program):  # MDATK 0.1.2's, without the builder's port data (0.1.x), RF-02
        out = []
        for port, what in (("model", "model"), ("map", "map")):
            value = ctx.value(port)
            if value and value.paths and value.source and os.path.isabs(value.path) \
                    and not os.path.exists(value.path):
                out.append(Issue("warning", f"{what} file not found (yet): {value.path}", (f"input:{port}",)))
        if not ctx.has("model"):
            return out
        dict_codes, complete = refine.dictionary_codes(ctx)
        have_dicts = ctx.has("dictionaries")
        path = ctx.existing("model")
        if not path:
            if not have_dicts and ctx.data("model").get("chirality") == "L":
                out.append(Issue("warning", f"the model is L-RNA: {program} needs restraint dictionaries for its "
                                            "5'/3' variants (0A5/0A3 ...) - connect a 'restraint-dicts' step",
                                 ("input:dictionaries",)))
            elif ctx.value("model").source:
                out.append(Issue("info", "residue names are checked once the model exists", ("input:model",)))
            return out
        if path.lower().endswith((".cif", ".mmcif")):
            out.append(Issue("info", "mmCIF model: residue names are not checked", ("input:model",)))
            return out
        report = model_report(path)
        if report.problem:
            out.append(Issue("warning", report.problem, ("input:model",)))
            return out
        fix = "convert with 'mdbridge pdb clean --scheme ccd' first"
        if report.foreign:
            names = [f"{n} x{c}" for n, c in sorted(report.foreign.items(), key=lambda kv: -kv[1])]
            out.append(Issue("warning", f"{program} does not recognise the residue names {refine._listing(names)} "
                                        f"(Amber-style names); {fix}", ("input:model",)))
        if report.foreign_dna:
            names = [f"{n} x{c}" for n, c in sorted(report.foreign_dna.items(), key=lambda kv: -kv[1])]
            out.append(Issue("warning", f"{program} does not recognise the DNA residue names "
                                        f"{refine._listing(names)} (Amber-style names); {DNA_FIX}", ("input:model",)))
        if report.l_with_d_names:
            out.append(Issue("warning", f"{len(report.l_with_d_names)} residues have L sugars but D names (e.g. "
                                        f"cpptraj output) and would be restrained as D: "
                                        f"{refine._listing(report.l_with_d_names, 4)}; {fix}", ("input:model",)))
        if report.l_dna_with_d_names:
            out.append(Issue("warning", f"{len(report.l_dna_with_d_names)} DNA residues have L sugars but D names "
                                        f"and would be restrained as D-DNA: "
                                        f"{refine._listing(report.l_dna_with_d_names, 4)}; {DNA_FIX}",
                             ("input:model",)))
        if report.phosphate5:
            out.append(Issue("warning", f"5'-terminal residues named as 5'-OH variants carry a phosphate: "
                                        f"{refine._listing(report.phosphate5, 4)}; the 0A5 ... dictionaries have no "
                                        f"P/OP1/OP2/OP3 - rename them to the CCD components (0A ...) with "
                                        f"'mdbridge pdb clean --scheme ccd'", ("input:model",)))
        if report.l_variants:
            if not have_dicts:
                out.append(Issue("warning", f"the model contains {', '.join(report.l_variants)}, which the Chemical "
                                            "Component Dictionary does not define (it knows 0A/0C/0G/0U): connect "
                                            "a 'restraint-dicts' step with their dictionaries",
                                 ("input:dictionaries",)))
            elif complete:
                missing = [c for c in report.l_variants if c not in dict_codes]
                if missing:
                    out.append(Issue("warning", f"no restraint dictionary for {', '.join(missing)} among the "
                                                "connected dictionaries", ("input:dictionaries",)))
        if report.l_parents and not have_dicts:
            out.append(Issue("info", f"{', '.join(report.l_parents)} are Chemical Component Dictionary entries; "
                                     f"{program} reads them from its monomer library (connect dictionaries if "
                                     "yours lacks them)", ("input:dictionaries",)))
        return out

    refine.model_issues = model_issues


# ---------------------------------------------------------------------------------------------
# the plan: WG-01 (quoting), WG-02 (master), WG-03, D3 / D6 (summary)

_WORD_END = r"(?=[\s;|&)]|$)"


def quote_chosen(text: str, paths) -> str:
    """WG-01: hand-picked paths as words of shell lines, through shell_quote (lines that are not comments,
    outside here-documents; a path already inside quotes or a word of its own keeps its text)."""
    from mdatk.workflows.base import shell_quote

    paths = sorted({p for p in paths if p and shell_quote(p) != p}, key=len, reverse=True)
    if not paths:
        return text
    out, heredoc = [], None
    for line in text.split("\n"):
        if heredoc is not None:
            if line.strip() == heredoc:
                heredoc = None
            out.append(line)
            continue
        m = re.search(r"<<-?\s*'?\"?([A-Za-z_][A-Za-z0-9_]*)", line)
        if not line.lstrip().startswith("#"):
            for p in paths:
                line = re.sub(r"(?<=[\s])" + re.escape(p) + _WORD_END, lambda _m, q=shell_quote(p): q, line)
        if m:
            heredoc = m.group(1)
        out.append(line)
    return "\n".join(out)


def _chosen_paths(step):
    return [p for v in step.ctx.inputs.values() if not v.source for p in v.paths] if step.ctx else []


def broken_sources(plan, nid):
    """The steps with errors a step reads from, directly or through other steps, in plan order (WG-02)."""
    sources = {}
    for e in plan.workflow.edges:
        sources.setdefault(e.target, set()).add(e.source)
    seen, todo = set(), list(sources.get(nid, ()))
    while todo:
        cur = todo.pop()
        if cur in seen or cur not in plan.steps:
            continue
        seen.add(cur)
        todo.extend(sources.get(cur, ()))
    order = plan.order + [n for n in plan.steps if n not in plan.order]
    return [n for n in order if n in seen and plan.steps[n].tool is not None and plan.steps[n].tool.generates
            and not plan.steps[n].ok]


def _patch_plan():
    import dataclasses

    from mdatk.workflows import plan as P
    from mdatk.workflows.schema import Issue

    generate_step = P.generate_step

    def generate_step_quoted(step):  # WG-01
        files = generate_step(step)
        chosen = _chosen_paths(step)
        return [dataclasses.replace(f, content=quote_chosen(f.content, chosen))
                if f.role in ("run", "run-separate") else f for f in files]

    P.generate_step = generate_step_quoted

    check_names = P.Plan._check_steps_and_names

    def _check_steps_and_names(self):  # WG-03 (MDATK 0.1.2 _check_shared_outputs)
        check_names(self)
        claimed = {}
        for nid in self.order:
            step = self.steps[nid]
            if step.tool is None or not step.tool.generates or step.ctx is None:
                continue
            passed = {p for v in step.ctx.inputs.values() for p in v.paths}
            passed |= {str(step.settings.get(key) or "").strip()
                       for key, opt in step.tool.flat_options().items() if opt.kind == "file"}
            for port, value in step.outputs.items():
                for path in value.paths:
                    if os.path.isabs(path) or path in passed or os.path.dirname(path) != step.ctx.folder:
                        continue
                    first = self.steps[claimed.setdefault(path, nid)]
                    if first is step or (first.node.step, first.tool.tag) == (step.node.step, step.tool.tag):
                        continue
                    step.issues.append(Issue("error", f"output '{port}': {path} is also written by "
                                                      f"{first.label}; give one of them another file name"))

    P.Plan._check_steps_and_names = _check_steps_and_names

    def master_script(self):  # WG-02
        lines = ["#!/bin/bash",
                 f"# Master script of plan {self.project} - written by {P.PROJECT_ABBREV} {P.__version__} "
                 f"on {P._dt.date.today().isoformat()}.",
                 "# Runs the main script of every step in plan order.  Scripts marked 'run separately'",
                 "# (e.g. production runs for a cluster) are listed but not started.",
                 "", "set -eo pipefail", 'cd "$(dirname "$0")"', ""]
        for nid in self.order:
            step = self.steps[nid]
            if step.tool is None or not step.tool.generates:
                continue
            lines.append(f"# {step.label}")
            if not step.files and step.ok:
                step.files = P.generate_step(step)
            if not step.ok:
                lines.append("#   (not written: the step has errors)")
            broken = broken_sources(self, nid) if step.ok else []
            if broken:
                labels = [self.steps[n].label for n in broken]
                lines.append(f"#   (not run: reads from {', '.join(labels)}, which "
                             f"{'has' if len(labels) == 1 else 'have'} errors)")
                lines.append("")
                continue
            for f in step.files:
                rel = step.ctx.from_own(f.name)
                if f.role == "run":
                    lines.append(f'bash "{rel}"')
                    if waiting_file(f.name) in f.content:  # WG-44 (MDATK 0.0.13): it waits with exit 0
                        lines.append(f'if [ -e "{waiting_file(rel)}" ]; then echo "WAITING: {rel} waits for its '
                                     'separately run script; run that, then this script again" >&2; exit 0; fi')
                elif f.role == "run-separate":
                    lines.append(f"#   run separately: bash {rel}")
            lines.append("")
        return "\n".join(lines)

    P.Plan.master_script = master_script

    summary_text = P.Plan.summary_text

    def summary_with_program(self):  # D3 / D6 (WG-18)
        text = summary_text(self)
        lines = text.split("\n")
        for nid in self.order:
            step = self.steps[nid]
            if step.tool is None or not step.files or not uses_mdbridge(step.files):
                continue
            head = lines.index(f"## {step.label}")
            k = lines.index(f"Type: {step.tool.label}", head)
            lines[k:k + 1] = [lines[k] + "  ", MDBRIDGE_SUMMARY]
        return "\n".join(lines)

    P.Plan.summary_text = summary_with_program


# ---------------------------------------------------------------------------------------------
# WG-15: the planner's New stamp

def new_stamp_after(now, current: str) -> str:
    """WG-15: a new stamp never equals the current one: the stamp of `now`, or, when that is the current
    stamp (or earlier), the minute after the current one."""
    from mdatk.workflows.naming import STAMP_FORMAT

    stamp = now.strftime(STAMP_FORMAT)
    if current:
        try:
            cur = _real_dt.datetime.strptime(current, STAMP_FORMAT)
        except ValueError:
            return stamp
        if stamp <= current:
            return (cur + _real_dt.timedelta(minutes=1)).strftime(STAMP_FORMAT)
    return stamp


# ---------------------------------------------------------------------------------------------
# the commands: WG-02 (run), D14 / WG-13

STALE = "its files on disk were written with other settings; write the plan first"
UNWRITTEN = "its files are not written yet; write the plan first"


def stale_steps(plan, ids):
    """D14: (node id, message) of the steps in `ids` (None: all) whose generated files differ from the disk
    (dates and versions masked) or are missing there."""
    out = []
    for nid in plan.order:
        if ids is not None and nid not in ids:
            continue
        step = plan.steps[nid]
        if step.tool is None or not step.tool.generates or not step.ok:
            continue
        if not step.files:
            from mdatk.workflows import plan as P

            step.files = P.generate_step(step)
        why = ""
        for f in step.files:
            path = os.path.join(plan.root, step.ctx.from_own(f.name))
            try:
                with open(path, encoding="utf-8", errors="surrogateescape", newline="") as fh:
                    disk = fh.read()
            except OSError:
                why = why or UNWRITTEN
                continue
            want = f.content if f.content.endswith("\n") else f.content + "\n"
            if mask(disk) != mask(want):
                why = STALE
        if why:
            out.append((nid, f"step {step.node.step:02d}: {why}"))
    return out


_INCLUDE_SEPARATE = [False]  # `workflow write --run --include-separate` (cmd_workflow_write_b1)


class JobB1:
    """MDATK 0.1.4.1's runner.ScriptJob as MDBridge's workflow::ScriptJob has it (WG-46)."""

    def __init__(self, step, title, path, citations, node_id, after, separate, role="run", again=False):
        self.step, self.title, self.path, self.citations = step, title, path, citations
        self.node_id, self.after, self.separate, self.role, self.again = node_id, after, separate, role, again

    def waiting_message(self):
        names = ", ".join(os.path.basename(p) for p in self.separate) or "a separately run script"
        return f"waiting for a separately run script: {names}"


class ResultB1:
    def __init__(self, job, status, returncode, message=""):
        self.job, self.status, self.returncode, self.message = job, status, returncode, message


def plan_jobs_b1(plan, node_ids=None, include_separate=False):
    """MDATK 0.1.4.1's runner.plan_jobs as MDBridge's Plan::jobs (WG-46): each step's separate scripts after its main
    script, then the main script again (`again`), with include_separate; `after`: the steps it reads from."""
    from mdatk.citations import step_citations
    from mdatk.workflows import plan as P

    parents = {}
    for e in plan.workflow.edges:
        parents.setdefault(e.target, set()).add(e.source)

    def ancestors(nid):
        seen, todo = set(), list(parents.get(nid, ()))
        while todo:
            n = todo.pop()
            if n not in seen:
                seen.add(n)
                todo += parents.get(n, ())
        return seen

    chosen = [n for n in plan.order if node_ids is None or n in node_ids]
    jobs = []
    for nid in chosen:
        step = plan.steps[nid]
        if step.tool is None or not step.tool.generates or not step.ok:
            continue
        if not step.files:
            step.files = P.generate_step(step)
        path = {f.name: os.path.join(plan.root, step.ctx.from_own(f.name)) for f in step.files}
        separate = [path[f.name] for f in step.files if f.role == "run-separate"]
        after = [a for a in chosen if a in ancestors(nid)]
        passes = [("run", False)] + ([("run-separate", False), ("run", True)] if include_separate and separate else [])
        for role, again in passes:
            for f in step.files:
                if f.role == role:
                    jobs.append(JobB1(step.node.step, step.label, path[f.name], step_citations(step), nid, after,
                                      separate, role, again))
    return jobs


def run_jobs_b1(jobs, project_path=None, on_line=print):
    """MDBridge's workflow::runJobs (runner.cpp; MDATK 0.0.4.1's sequential runner with MDATK 0.1.4.1's waiting
    steps, WG-46): a main script that exits with WAITING_STATUS, or exits 0 leaving its <script>.waiting, or never
    checks its separate scripts, waits; with its separate scripts among the jobs they run next and the main script
    again; else the step waits and the jobs that read from it are not started. Every script runs with MDATK_LOCAL=1
    (WG-45). The first failure stops the run (ScriptFailed), as in v0.0.4.1."""
    from mdatk.projectfile import logged
    from mdatk.workflows import runner

    with_main = {j.node_id for j in jobs if j.role == "run" and j.node_id}
    separate_next = {j.node_id for j in jobs if j.role == "run-separate" and j.node_id}
    waited, rerun, status, results = set(), set(), [], []

    def text_of(path):
        try:
            with open(path, encoding="utf-8", errors="replace") as fh:
                return fh.read()
        except OSError:
            return ""

    def flags(text, path):
        return os.path.basename(path) + WAITING_EXT in text

    child_env = runner.child_env
    runner.child_env = lambda: {**(child_env() or os.environ), LOCAL_VAR: "1"}
    try:
        for i, job in enumerate(jobs):
            rel = os.path.basename(job.path)
            bad = next((k for k in range(i) if job.node_id and jobs[k].node_id
                        and (jobs[k].node_id == job.node_id or jobs[k].node_id in job.after)
                        and status[k] in ("waiting", "skipped")), None)
            if bad is not None:
                status.append("skipped")
                why = "waits for a separately run script" if status[bad] == "waiting" else "did not succeed"
                on_line(f"==== step {job.step:02d}: {job.title} - not started (step {jobs[bad].step:02d} {why})")
                results.append(ResultB1(job, "skipped", None))
                continue
            if job.role == "run-separate" and job.node_id in with_main and job.node_id not in waited:
                on_line(f"{rel} has already finished (its step's main script says so) - not run again")
                status.append("ok")
                results.append(ResultB1(job, "ok", None))
                continue
            if job.again and job.node_id not in rerun:
                on_line(f"{rel}: not run again (" + (
                    "written by an older MDBridge, it cannot tell whether its separately run scripts have finished)"
                    if job.node_id in waited else "it found its separately run scripts finished and ran to its end)"))
                status.append("ok")
                results.append(ResultB1(job, "ok", None))
                continue
            on_line(f"==== step {job.step:02d}: {job.title} - bash {rel}")
            outcome, message = "ok", ""
            with logged(project_path, f"{job.step:02d}", job.title, job.citations) as entry:
                entry.command = f"bash {rel}"
                entry.folder = os.path.dirname(job.path)
                code, output = runner.run_script(job.path, on_line)
                entry.output = output
                entry.summary = f"exit status {code}"
                main = job.role == "run" and bool(job.separate)
                flagged = main and code == 0 and os.path.exists(job.path + WAITING_EXT) and flags(text_of(job.path),
                                                                                                   job.path)
                legacy = main and code == 0 and not flagged and not (
                    f"exit {WAITING_STATUS}" in text_of(job.path) or flags(text_of(job.path), job.path))
                if main and (code == WAITING_STATUS or flagged or legacy):
                    if job.node_id in separate_next and not job.again:
                        waited.add(job.node_id)
                        if not legacy:
                            rerun.add(job.node_id)
                        entry.summary += " (its separately run scripts run next)"
                    else:
                        message = job.waiting_message() + (
                            f" ({rel} was written by an older MDBridge and cannot tell whether that script has "
                            "finished: write the step again)" if legacy else "")
                        entry.status, entry.summary = "waiting", f"exit status {code}: {message}"
                        outcome = "waiting"
                elif code != 0:
                    raise runner.ScriptFailed(f"{rel} (step {job.step:02d}) exited with status {code}")
            if outcome == "waiting":
                on_line(f"==== step {job.step:02d}: {job.title} - {message}")
            status.append(outcome)
            results.append(ResultB1(job, outcome, code, message))
    finally:
        runner.child_env = child_env
    return results


def apply_cli():
    global _applied_cli
    apply_mdatk()
    if _applied_cli:
        return
    _applied_cli = True
    from mdatk import cli

    _patch_restraints_command(cli)  # WG-24

    def _run_plan_scripts(plan, ids, project_path, force=False, include_separate=None):
        """MDATK 0.0.4.1's, with 0.1.0's handling of steps with errors (WG-02), D14's stale check and B1's waiting
        steps and separate scripts (WG-46, MDATK 0.0.10 / 0.0.13: run_jobs_b1)."""
        from mdatk.workflows.runner import ScriptFailed, separate_scripts

        if include_separate is None:
            include_separate = _INCLUDE_SEPARATE[0]

        chosen = [n for n in list(plan.order) + [n for n in plan.steps if n not in plan.order]
                  if ids is None or n in ids]

        def has_errors(nid):
            step = plan.steps[nid]
            return step.tool is not None and step.tool.generates and not step.ok

        broken = [n for n in chosen if has_errors(n)]
        # WR-01 (MDBridge): a selected step that reads from a step with errors outside the selection is not
        # started either (MDATK 0.1.0 looks among the selected steps only)
        sources = {}
        for e in plan.workflow.edges:
            sources.setdefault(e.target, set()).add(e.source)

        def reads_from_errors(nid):
            seen, todo = set(), list(sources.get(nid, ()))
            while todo:
                cur = todo.pop()
                if cur in seen or cur not in plan.steps:
                    continue
                seen.add(cur)
                if has_errors(cur):
                    return True
                todo += sources.get(cur, ())
            return False

        not_started = [n for n in chosen if n not in broken and reads_from_errors(n)]
        if broken or not_started:
            for nid in broken:
                why = "; ".join(i.message for i in plan.steps[nid].issues if i.level == "error")
                print(f"error: {plan.steps[nid].label} has errors and was not run: {why}", file=sys.stderr)
            for nid in not_started:
                step = plan.steps[nid]
                if step.tool is not None and step.tool.generates:
                    print(f"{step.label}: not started (it reads from a step with errors)", file=sys.stderr)
            ids = [n for n in chosen if n not in broken and n not in not_started]
        if not force:
            stale = stale_steps(plan, ids)
            if stale:
                for _nid, message in stale:
                    print(f"error: {message}", file=sys.stderr)
                print("error: nothing was run (use --force to run the scripts on disk anyway)", file=sys.stderr)
                return 1
        jobs = plan_jobs_b1(plan, ids, include_separate)
        if not jobs:
            if broken or not_started:
                return 1
            print("no scripts to run", file=sys.stderr)
            return 1
        try:
            results = run_jobs_b1(jobs, project_path, on_line=lambda line: print(line, flush=True))
        except ScriptFailed as exc:
            print(f"error: {exc}", file=sys.stderr)
            return 1
        if not include_separate:
            for path in separate_scripts(plan, ids):
                print(f"not started (run separately): {path}")
        waiting = [r for r in results if r.status == "waiting"]
        for r in waiting:  # MDATK 0.1.4.1 cli._run_plan_scripts
            print(f"waiting: {r.job.title} is complete once its separately run script has finished; run it, then "
                  "this step again (or use --include-separate): " + " ".join(r.job.separate), flush=True)
        if waiting:
            skipped = sum(1 for r in results if r.status == "skipped")
            if skipped:
                print(f"{skipped} script(s) of later steps not started", flush=True)
            return 1 if broken or not_started else WAITING_STATUS
        return 1 if broken or not_started else 0

    cli._run_plan_scripts = _run_plan_scripts
    cmd_workflow_write = cli.cmd_workflow_write

    def cmd_workflow_write_b1(args):  # WG-46: write --run --include-separate
        _INCLUDE_SEPARATE[0] = bool(getattr(args, "include_separate", False))
        try:
            return cmd_workflow_write(args)
        finally:
            _INCLUDE_SEPARATE[0] = False

    cli.cmd_workflow_write = cmd_workflow_write_b1

    apply_tool_override = cli.apply_tool_override

    def apply_tool_override_named(tool, settings, assignment):  # WC-01: MDBridge's command in the hint
        try:
            apply_tool_override(tool, settings, assignment)
        except ValueError as exc:
            text = str(exc)
            hint = f" (see: mdatk workflow tools {tool.name})"
            if text.endswith(hint):
                raise ValueError(text[: -len(hint)] + f" (see: mdbridge workflow tools {tool.name})") from None
            raise

    cli.apply_tool_override = apply_tool_override_named

    def _edit_project_workflow(path, edit):  # WC-03 (MDATK 0.1.2 projectfile.edit_workflow)
        import contextlib

        from mdatk import projectfile
        from mdatk.config import Project

        projectfile._reject_json(path)
        if projectfile.is_params_log(path):
            raise ValueError(f"{path} is the parameter log of a run; save the project under another name")
        with projectfile._locked(path):  # the read and the write under one lock
            project = Project.from_dict(projectfile.read(path))  # no path resolution: relative paths stay relative
            edit(project.workflow)
            locked = projectfile._locked
            projectfile._locked = lambda _path: contextlib.nullcontext()  # held already (0.1.2 calls _write)
            try:
                project.save(path)
            finally:
                projectfile._locked = locked

    cli._edit_project_workflow = _edit_project_workflow

    def cmd_workflow_run(args):
        from mdatk.workflows.plan import Plan

        project = cli._workflow_project(args)
        plan = Plan(project.workflow, project.workflow_dir, project.groups)
        ids = None
        if args.step is not None:
            ids = [n.id for n in project.workflow.nodes if n.step == args.step]
            if not ids:
                raise ValueError(f"no step number {args.step} in the plan")
        return _run_plan_scripts(plan, ids, cli._project_file(args), force=getattr(args, "force", False),
                                 include_separate=getattr(args, "include_separate", False))

    cli.cmd_workflow_run = cmd_workflow_run
    build_parser = cli.build_parser

    def build_parser_force():
        import argparse

        parser = build_parser()
        for action in parser._actions:
            if isinstance(action, argparse._SubParsersAction) and "workflow" in action.choices:
                for sub in action.choices["workflow"]._actions:
                    if isinstance(sub, argparse._SubParsersAction) and "run" in sub.choices:
                        run = sub.choices["run"]
                        run.add_argument("--force", action="store_true",
                                         help="run the scripts on disk even when the settings would write other "
                                              "files")
                        run.add_argument("--include-separate", action="store_true",  # WG-46 (MDATK 0.0.10)
                                         help="also run the scripts marked 'run separately'")
                        run.set_defaults(func=cmd_workflow_run)
                        write = sub.choices["write"]
                        write.add_argument("--include-separate", action="store_true",
                                           help="with --run: also run the scripts marked 'run separately'")
                        write.set_defaults(func=cli.cmd_workflow_write)
        return parser

    cli.build_parser = build_parser_force
