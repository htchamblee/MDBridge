# Milestone 9: how MDATK 0.1.4.1's generators differ from MDBridge on the recorded plans

Wave A1 of `docs/specs/m9-plan.md` (section 5.1), 2026-12-08, MDBridge at 551282c, MDATK 0.1.4.1 at
f346738 (tag `v0.1.4.1`). Before any package changes an existing step type, this says which of the
behaviour MDBridge recorded against v0.0.4.1 MDATK 0.1.x changed, and how.

**Record.** `tests/data/mdatk-0.1.4.1/workflow_drift.json`, written by `tests/parity/make_drift_cases.py`
(regenerate step `drift_0141`, run with `--mdatk-0141`; `tests/data/README.md`). It takes every case of
`tests/data/workflow/cases/` (411 cases: every template, every step type with each option changed one at a
time, plan-level cases and graph edits; `make_workflow_cases.py`), runs it through MDATK v0.0.4.1 and 0.1.4.1
unchanged, and compares both with MDBridge's expected result (which `tests/workflow` checks MDBridge
against). Texts are compared after D11's program name and TERM-01's words. Statuses: **same**,
**converged** (0.1.4.1 writes what MDBridge writes, v0.0.4.1 did not: a fix both made), **kept** (0.1.4.1
writes v0.0.4.1's text, MDBridge another: MDBridge's own departure, such as an `mdbridge` subcommand in
place of a Python helper), **drift** (0.1.x changed it and MDBridge's text is not 0.1.4.1's), **new** (only
0.1.4.1 writes it), **gone**. For a drifted text the record also counts the hunks of v0.0.4.1 -> 0.1.4.1 and
how many MDBridge already has. The record is regenerated with the workflow cases, so it follows MDBridge
as packages take 0.1.x's changes.

## 1. Summary

372 of the 411 cases differ somewhere. Texts (generated files, master scripts and summaries) that are not
**same**: drift 594, kept 202, converged 197, new 138.

*After A2* (the record regenerated with A2's changes and its 12 new cases): 349 of the 423 cases differ;
texts drift 623, kept 209, converged 204, new 145. The table below is A1's, with A2's numbers where they
changed: amber-build 86 cases (issues converged 47, drift 35; texts converged 97, drift 343, kept 79, new
116; the step outputs' port data drift in 14 cases, from 78), amber-md 69 (texts drift 65), input-file 21,
mdatk 3, vmd 37 (the trajectory ports converged: 0 drift, from 35). A2's own texts: the `set default PBRadii`
hunk of every `tool:amber-build:pbradii=*` case's `tleap.leap` is held (1 of its 2 hunks; the other is the
default `LE` type, D1), and its port data are 0.1.4.1's.

| Step type (case group) | cases | 0.1.4.1 crashes | issues | texts |
|---|---|---|---|---|
| amber-build | 79 | 1 | converged 41, drift 35 | converged 90, drift 315, kept 72, new 109 |
| amber-md | 68 | 2 | converged 2, drift 4, kept 4 | converged 6, drift 64, kept 3, new 2 |
| amber-restraints | 13 | 0 | converged 1 | drift 7, kept 14 |
| coot-rsr | 9 | 0 | drift 3 | - |
| farfar2 | 20 | 0 | - | converged 20 |
| farfar2-models | 7 | 0 | - | converged 7 |
| graph edits | 5 | 0 | - | (2 results drift) |
| gromacs | 32 | 0 | drift 1 | drift 56, kept 30 |
| input-file, note, mdatk | 23 | 0 | - | - (step folders and ports, below) |
| phenix-rsr | 24 | 0 | converged 1, drift 3 | converged 1 |
| plan | 27 | 0 | converged 20 | converged 30, drift 96, kept 33, new 21 |
| restraint-dicts | 13 | 0 | - | kept 26 |
| rnamake | 11 | 0 | - | converged 10 |
| simrna | 9 | 0 | converged 1 | converged 18 |
| structure-builder | 28 | 0 | - | drift 19, kept 8 |
| templates | 7 | 0 | converged 4, drift 2 | converged 13, drift 37, kept 16, new 6 |
| vmd | 36 | 1 | - | converged 2 |

In short: the modelling steps (FARFAR2, FARFAR2 models, SimRNA, RNAmake, VMD, Phenix) **converged**: 0.1.0
made the fixes MDBridge made in milestone 7 (WG-01, WG-07 ... WG-09, WG-10, WG-11's secondary-structure
files, VMD's chain groups). The **Amber build, Amber MD and GROMACS drift**: 0.0.5 ... 0.1.4 changed their
scripts, and those changes are the 0.0.x rows of m9-plan 2.2 that milestone 9 takes (P1, P14, P17) or wave G
takes (P4, P5, P15). **Port data and ports** drift wherever 0.1.4 added keys (PBRadii, box shape, DCD, L
names, structure builder's nucleic acids). Nothing that 0.1.4.1 writes for a v0.0.4.1 plan is a regression
of an MDBridge fix: the four cases where 0.1.4.1 crashes are the four where v0.0.4.1 crashes (WG-11:
`amber-build:buffer=nan`, `amber-md:stages.3.dt=nan`, `amber-md:stages.0.maxcyc=inf`, `vmd:group-colours`),
which MDBridge handles.

## 2. By step type

### amber-build (wave D1 unless named)

- **Topology check after every build** (0.0.5, P1, row 50): every script ends with `python3 <check>.py
  <topology>.parm7 | tee <check>.log`, and `check.py` is a new file in 78 of 79 cases (the `plan.md` and
  master lists name it). MDBridge has no check; D1 brings it as `mdbridge amber topcheck` (D6: a stdlib
  helper becomes a subcommand), reporting-only in cluster mode (m9-plan section 3 item 6).
- **`LE` among the L-RNA atom types by default** (0.0.10, twin map): `addAtomTypes { ... { "LE" "O" "sp3" } }`
  in 71 `tleap.leap` and 2 `tleap-dry.leap` texts, and with microMg / nanoMg the Mg²⁺ pair terms of the
  twins **LD and LE as OS, LH as OH** in every such build's `parmed.in` (0.0.5; 11 cases; the planner's
  info "Mg²⁺ pair terms for non-standard atom types: ..."). MDBridge (D9 (2) of milestone 7) writes the
  twins only when *L-RNA atom types* is set and keeps v0.0.4.1's default type list without LE: to decide in
  D1 whether to take 0.1.x's defaults (a physics default, so likely yes, as a WG item).
- **L-RNA set-ups** (P4, P5, row 49): with L residues the build now generates the L-RNA library
  (`lrna-lib.py`, 3 cases: wave G, P4), checks the L names against the loaded libraries at run time
  (`lrna-names.py`, 14: wave G, P5; MDBridge has the plan-time check, D9 (5)), and relabels the topology
  (`labels.py`, 14: row 49, D1, as `mdbridge amber lrna-labels`). The planner's lanthanide-trap error now
  also fires for own libraries whose units carry no L names (`fixture:l_duplex:libs*`, 5 cases), where
  MDBridge passes them: wave G with P5.
- **Port data**: `box_shape` (`oct`) and `pbradii` (`mbondi`) on the topology, coordinates and PDB (78
  cases; row 38, A2), `l_labels` (14; row 49, D1), and `solute_residues` counted as tleap reads residues
  (blank chain ids: 12, not 6; 0.1.0, row 75; D1).
- **Helper texts** MDBridge does not write (it runs `mdbridge pdb prep`, `pdb clean`, `amber cp-lib`,
  `amber tip4p2005`): `prep.py` drifts in 77 cases (0.1.4's ions of the input, *drop virtual*, the CH
  report, phosphate-only residues: `pdb prep` has the last three (WG-25, CH-24), the ions come with D1, row
  46), `pdbtools.py` in 76 (0.0.13 ... 0.1.3's PDB tools: L-DNA, CH, VRT / XXX, the `standard` scheme, the
  `atom` record policy, empty slots, LINK records: `pdb prep` already drops VRT / XXX and keeps CH,
  `pdb clean` reads CH (CH-22); the rest is P20 and rows 41-45, wave F1). `cp-lib.py` and `tip4p2005.py` are kept (0.1.4.1 writes v0.0.4.1's).
- **Converged**: NBfix19's 2026 citation and comments in every `parmed.in` (AM-06), `addLJType @%HO`
  first by default (P27, D9 (1)), both Mg²⁺ type names in `mg.frcmod` (D9 (3)), the dry pass without Mg
  lines (D9 (4)), the planner's issues of 41 cases (the HO / O2 warning gone, L-RNA type syntax).
- **Issues that drift** (35 cases): the topology-check, L-RNA-library and Mg-twin infos above, and the CP
  O2 / OS note reworded.

### amber-md (wave B1)

- **The production stages unbundled and the waiting exit** (0.0.13, P14): the main script wraps the stages
  before production in `if separate_done; then ... else ... fi` and ends with `exit 75` (*WAITING*) until
  the separately run script has finished (55 of 68 `amber-md.sh`, all 218 hunks new to MDBridge).
- **`MDATK_LOCAL`** (0.0.13, P17): the separate production script activates conda only when MDATK runs it
  (`if [ -n "${MDATK_LOCAL:-}" ]`).
- **Planner**: a main stage between separately run stages is an error (`stages.2.production=True`), the
  ramp check compares *tempi* with the previous stage's temperature (0.0.13; row 14's greying is A2).
- **Port data**: `trajectory.data.stages`, `restart.data.temp0` (64 cases); with `stages=[prod]` no *Dry
  final PDB* port.
- **Converged**: the segment and continuation inputs (`heat-cont.in`, `eq-cont.in`), `restraintmask`
  over every residue tleap reads (WG-06), quoted spaced paths.

*After B1* (the record regenerated with B1's changes and its 26 new cases, 97 amber-md cases): every `amber-md.sh` is
**converged** but one (`shell-characters-in-topology`: WC-04's `TOP='...'` on top of B1's text), `amber-prod.sh`
converged 10, kept 1 (WC-04), drift 2 (the separate script's conda comment names MDBridge, WG-45); the port data and
ports converged (no drift left); issues converged 23, kept 4 (WG-11's NaN / infinity and WG-01's spaced paths,
MDBridge's own). B1 is done (DIFFERENCES WG-42 ... WG-47).

### gromacs (wave B1)

- The same restructuring as Amber MD (`separate_done`, waiting exit; 28 of 32 `gromacs.sh`, 128 hunks) and
  its planner error for a stage between production stages. `posre.py` restrains DNA and L-DNA (0.1.0): its
  one hunk is in MDBridge's text already (28 of 28; the text differs only by MDBridge's own departures).
  `convert.py` is kept.
- *After B1*: every `gromacs.sh` converged (33 of 33); `gromacs-prod.sh` differs in one case only by WG-45's conda
  comment; the planner error converged.

### amber-restraints, restraint-dicts

- `helix.py` (MDBridge runs `workflow restraints`): 0.0.16's DNA / L-DNA base letters and T = U (7 cases),
  which `workflow restraints` already does (WG-23, WG-24). `dictionaries.py` / `dicts.sh` are kept.
- Converged: the secondary-structure file without a sequence (WG-10) is a plain error, not an internal one.

### coot-rsr, phenix-rsr (wave F1)

- The warnings about Amber-style residue names now also suggest *a 'PDB hygiene' step* (row 45).

### farfar2, farfar2-models, simrna, rnamake, vmd: converged

- Scripts: all converged (failed runs counted, earlier outputs removed first, spaced paths, VMD's chain
  groups). **Ports**: FARFAR2 gains *Every decoy (PDB)* (a collection) and FARFAR2 models *Decoy table*
  (P11, P9: wave G), FARFAR2's silent output carries a `density_weight` port datum (wave G, with P9 / P10); VMD's and the
  `mdatk` step's trajectory input take `dcd` (row 9, A2).

### structure-builder

- `build.sh`: the crystal-derived A-RNA unit is cited (CH-26: MDBridge's text has the references; the
  remaining difference is the program name in the citation's label, MDBridge's D11 departure). Port data:
  `build`, `rna`, `dna`, `l_rna`, `l_dna` (23 cases) and the hydrogens / 5'-phosphate keys (row 30, A2;
  `dna` / `l_dna` with P18, wave G); the secondary-structure port's tooltip names DNA G·T and chimeras (P18).

### Plan level and graph edits

- Steps that write no files (input-file, note, mdatk) get no step folder (`folder` ""; 0.0.13, P15: wave G).
- `new_node_id` never reuses an id (0.1.0's `last_node`: MDBridge keeps the key, PRJ-09; wave G with P2 /
  P6), and two templates are new (`amber-mdff`, P3; `decoy-validation`, P9: wave G).
- The plan cases' scripts drift as their steps do above; the master script and summary list the new files.

## 3. What the waves take from this

| Wave | Drift it takes |
|---|---|
| A2 | port data `pbradii`, `box_shape` (row 38), `dcd` port kinds (row 9), the builder's port data (row 30), tempi greying (row 14): taken (WG-35 ... WG-40); the builder's `build` / `rna` / `dna` / `l_rna` / `l_dna` keys stay with P18 |
| B1 | Amber MD's and GROMACS's unbundled production and waiting exit, `MDATK_LOCAL`, their planner checks (P14, P17) |
| D1 | the topology check (P1, row 50), L names in the topology (row 49), `solute_residues`, ions of the input (row 46), and the decision on 0.0.5's default Mg²⁺ twins and `LE` (D9 (2) of milestone 7) |
| F1 | LINK records and the rest of `pdbtools.py` (P20, rows 41-45), the Coot / Phenix messages |
| G | generated L-RNA library and runtime name check (P4, P5), step folders of fileless steps (P15), FARFAR2's decoy set and table (P9, P11), node ids and the new templates |

Each package that changes a recorded text regenerates `workflow/` and this record together; a text that
becomes **converged** (or **kept**, with a DIFFERENCES entry) is done.
