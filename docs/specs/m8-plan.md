# Milestone 8 plan: MDBridge's own code in the scripts, and parity verified

Goal: the last step of ARCHITECTURE's "Migration order" before the post-parity phase. Two parts:

1. **No Python of MDATK's own in the preparation scripts.** MDBridge bundles no Python interpreter
   (m7-plan 4.6), but the scripts its plans write still carry six Python helper texts copied byte for
   byte from MDATK 0.0.4.1, run by the simulation machine's `python3`. Milestone 7 left the decision on
   them to this milestone (m7-plan D4). The helpers whose work MDBridge can do itself become `mdbridge`
   subcommands, so the M6 / M7 fixes and the later-MDATK fixes reach the scripts and one
   implementation replaces two.
2. **Parity verified.** ARCHITECTURE "Definition of done": "The Python test suite is the
   specification; each Python test gets a C++ (or CLI-level) counterpart." An audit of every MDATK
   v0.0.4.1 test against MDBridge (appendix `docs/specs/m8-test-audit.md`) lists what is not yet
   checked; milestone 8 closes it, fixes the two bugs the audit found, and ends with parity declared.

After milestone 8: the post-parity phase (milestone 9 onwards): the features of the latest MDATK
(0.1.x), RNAdo as the main window with the analysis window a minor module (owner, 2026-11-29: "We can
do this after parity."), the TERM-02 aliases removed once MDATK writes `step_dirs`.

References: MDATK v0.0.4.1 (the parity reference); "0.1.2" its later `main`; MDBridge base d33ce9c
(milestone 7 complete; `docs/specs/m7-status.md`). The research behind sections 2 and 3:
`docs/specs/m8-helpers.md` (the six helpers, what later MDATK did with them, bugs found by running
their texts) and `docs/specs/m8-test-audit.md` (the 342 MDATK tests, one row each).

Licensing: the helpers are MDATK's own code (the owner's) and are ported freely. Nothing here reads
MDAnalysis. ParmEd (LGPL) stays outside MDBridge: `convert.py` keeps calling it on the run machine.

---------------------------------------------------------------------------------------------------

## 1. Where things stand

- **What scripts need today.** D3 and D6 already made scripts call MDBridge: the default Amber build
  (`lrna` is on by default) runs `"$MDBRIDGE" pdb clean`, restraint-dicts runs `dict finish`, the
  structure builder `build ...`. So the default Amber build already needs both `mdbridge` and
  `python3` (for `prep.py` and `cp-lib.py`). Only amber-restraints and gromacs scripts are free of
  mdbridge. Removing the helpers removes "python3 on PATH", not every Python: AmberTools' `parmed`
  (run by every Amber build) and ParmEd for the GROMACS conversion are Python programs of their own.
- **Later MDATK** (CLAUDE.md: check it first). 0.1.2 still embeds all six helpers and adds about
  3 400 lines of new standard-library helpers; its rule is "runs anywhere python3 exists, no MDATK
  needed". It never turned a helper into a subcommand, but its new analysis-type steps call MDATK
  itself (`python3 -m mdatk ...` or the AppImage). Changes to the six: `helix` 0.0.16 (DNA / L-DNA
  names, T matched with U); `prep` 0.0.12 (`drop_virtual`, the empty-slot message) and 0.0.13
  (phosphate-only residues kept); `posre` 0.1.0 (L-DNA, already WG-21); the others unchanged.
  MDBridge departs from 0.1.2's rule for the reasons in section 2 (to be written into DIFFERENCES).
- **The test suite.** 342 MDATK test functions. Most have counterparts; 49 items are partial or
  missing (section 3), 7 of them need AmberTools, GROMACS or cpptraj, which CI does not have.

## 2. The six helpers

| Helper (MDATK module) | Written by | C++ in MDBridge today | Plan |
|---|---|---|---|
| `helix.py` (helix_dist) | amber-restraints (always) | all of it: `workflow/restraints.cpp`, `mdbridge workflow restraints` | subcommand: `workflow restraints` reads the plan's pairs (D2), 0.0.16 adopted |
| `prep.py` (prep_pdb) | amber-build (`prep`, default on) | in part (`chem::pdbtools`, other semantics) | subcommand `pdb prep`: a line-based port, byte-identical output, then 0.0.12 / 0.0.13 and the fixes below |
| `cp-lib.py` (cp_retype) | amber-build (`ol3cp` + `cp_source = lib`, the defaults) | none (no Amber library / parameter-file code) | subcommand `amber cp-lib`, with a small Amber file layer (OFF, parm.dat, frcmod) |
| `tip4p2005.py` | amber-build (`water = tip4p2005`) | none | subcommand `amber tip4p2005`, on the same layer |
| `convert.py` (amber2gmx) | gromacs (`convert = parmed`, default) | parm7 reader only | **stays Python** (it needs ParmEd and NumPy anyway; a native converter is a large project of its own) |
| `posre.py` (gmx_posre) | gromacs (stages with `posres`) | none | **stays Python** while convert does (moving it alone would put mdbridge on the node that runs `mdrun`) |

Reasons to depart from 0.1.2's "python3 anywhere" (for DIFFERENCES): MDBridge ships no Python; the
default Amber build already needs mdbridge (D3); `helix` exists twice today (C++ and the Python text)
and the two can drift; D4 froze fixes out of the Python texts. With cp-lib and tip4p2005 done, no
Amber preparation script needs `python3` of its own; the Amber file layer is also what later MDATK's
L-RNA library generator and topology check (post-parity) will need.

### 2.1 Bugs found while reading and running the helpers (each a WG item)

- **WG-23 helix restraints refuse DNA.** `baseLetter` (`restraints.cpp`) turns `DT` into `T` while
  the sequence parser reads T as U, so every A·T pair is refused; `LDG` keeps its D. MDBridge's C++
  and the Python text both have it (confirmed by reading `restraints.cpp:274-290` and `rna.cpp:426`).
  MDATK fixed it in 0.0.16; adopt that.
- **WG-24 `workflow restraints` exit status.** It prints `ERROR:` and still writes the file and exits
  0; with nothing to restrain it writes an empty file and exits 0 (MDATK too). Exit 1 in both cases.
- **WG-25 prep.** A phosphate-only residue at a chain start is deleted and the first nucleotide then
  keeps its 5'-phosphate (tleap fails); Rosetta VRT / XXX residues kept (tleap fails); SPC, OPC, T3P
  and other water names not removed; an ion named HG without an element column dropped as a hydrogen;
  both alternate locations of an atom kept; "no atoms found" printed when atoms were found but all
  removed. 0.0.12 / 0.0.13 fix the first two; the others are MDBridge's own.
- **WG-26 posre's `.itp`** says `(written by MDATK)` (against D11); it also restrains no modified
  nucleotides (PSU, the CH residues). Fixed in the Python text (D4 allows changes by WG item).
- **WG-27 convert** gives a traceback instead of its own install advice when ParmEd is missing.

### 2.2 How a helper becomes a subcommand

As D3 did for `pdb clean`: the generator writes `"$MDBRIDGE" <command> ...` instead of
`python3 <helper>.py ...` and no helper file; the plan summary's WP-02 line follows. On the test side,
`tests/parity/improvements_workflow.py` wraps MDATK's generator the same way (remove the helper file,
substitute the line, insert the MDBRIDGE lines), and `regenerate_all.py` rewrites `tests/data/workflow`
(of the 410 recorded cases, those with prep 103, cp-lib 95, helix 13, tip4p2005 3, many of them the
same cases, plus plans and templates). Each subcommand gets its own generated cases: MDATK's helper functions run on fixtures,
with the adopted fixes applied on the test side, compared byte for byte. cp-lib and tip4p2005 need
synthetic AmberTools-style fixtures (OFF libraries, parm.dat, frcmod) because CI has no AmberTools.

### 2.3 Cluster mode: scripts that run where MDBridge is not installed (D12)

Some users run every Amber step, and others such as Rosetta, on a cluster where MDBridge is not
installed. The owner's decision (2026-11-30): no second MDBridge binary shipped with the plan; "Go
with A where possible, D where necessary." A plan setting (off by default, so default plans stay
byte-identical with MDATK's recorded cases) says that the scripts run on a cluster without MDBridge:

- **A, where possible: MDBridge's part runs when the plan is written.** When the input of an
  MDBridge call in a script exists at write time (a hand-picked file, or the output of a step that
  already ran on this machine), MDBridge runs the call while writing (`pdb clean`, `pdb prep`, the
  restraints, `dict finish`, the builder) and the script starts from its result. The script checks
  that the input is the one the result was made from (`sha256sum`, recorded at write time) and stops
  with "the input changed since the plan was written: write the plan again" when it is not.
- **D, where necessary: the step runs in stages.** When an MDBridge call needs a file only the
  cluster makes (the dry tleap / ambpdb system of the two-pass build, a structure from a modelling step
  run there), the step's script is split at that call. The cluster stage ends by packing the files
  the next local stage needs into one tarball (`<project>_<NN>_stage<k>_return.tar.gz`, with a SHA-256
  list of its contents); *Continue* in RNAdo (and `mdbridge workflow continue <tarball>`) checks and
  unpacks it, runs MDBridge's part locally, and packs what the next cluster stage needs into
  `..._stage<k>_upload.tar.gz`, which that stage unpacks and checks before it starts. Each stage
  refuses to start without its inputs. On Windows the local stages run inside MDBridge itself, with no
  WSL.
- **AmberTools' own files.** The cp library and TIP4P/2005 read AmberTools' parameter files: with
  AmberTools on this machine they are read here (A); without it, the first cluster stage packs the
  few files used into its return tarball (D). MDBridge bundles none of them.
- **An unattended run from start to end** needs AmberTools on the user's machine: the preparation
  steps then all run here (A), and only the MD steps (amber-md, gromacs), which need no MDBridge,
  are uploaded to the cluster. The plan summary says, per step, where each stage runs and what is
  carried back and forth.

## 3. The test audit (appendix `docs/specs/m8-test-audit.md`)

| Part | MDATK files | Result |
|---|---|---|
| 1 | test_workflows, test_pdbtools, test_dictionaries, test_workflow_gui, test_workflow_integration, test_cleaning, test_cli (112 functions, 201 cases) | 174 cases covered, 8 different, 11 partial, 8 missing |
| 2 | test_builder, test_molecule_render, test_refine, test_density, test_basepairs, test_annotate (176 cases) | 116 covered, 43 different (mostly CH-18 / CH-19 refusals, no Barnaba), 1 n/a, 11 partial, 5 missing |
| 3 | test_projectfile, test_gui, test_seqpanels, test_molecule_geometry, test_analyses, test_packaging, test_config_selections, test_v002, test_secstruct, test_render_cache, test_pipeline, test_citations (113 functions) | 91 covered, 2 different, 2 n/a, 17 partial, 1 missing |

"Covered" was counted strictly: a counterpart asserting the behaviour was found, or MDBridge's output
equals MDATK's byte for byte on the same input. The 49 partial / missing items, by kind:

- **A real bug (CIT-07).** MDBridge never cites a project's planner steps: `projectCitations` (About,
  *Export citations*, `mdbridge citations`) and the parameter log's `citation_keys`
  (`render_pipeline.cpp:241`) call `projectResources(project, {})` with no steps, where MDATK's
  `project_resources` resolves the plan and adds every step's resources (AmberTools, GROMACS, water
  and ion models). Confirmed by reading both. With it: a test that every resource id a bundled step or
  the pipeline can report is in the reference table, and the table's invariants (parts 3, items 16-17
  and the missing row).
- **Needs external programs (7).** Five `test_workflow_integration` / AmberTools rows (the Amber chain
  run, Mg pairs reaching GROMACS, cp library with TIP4P/2005, 12-6-4 with the cp library, the cp
  retype on AmberTools), a tleap close-contact check of the helix builder, a real cpptraj strip. They
  need the optional AmberTools CI job that milestone 7 named but did not build (D9).
- **Missing assertions in existing tests (about 40).** Workflow and dictionary messages, prep and
  cp-lib run end to end (they become subcommand tests), PubChem's default root and timeout, figure
  registration and SVG layer size, surface winding and volume, rotation samples with det = +1, the
  planner's zoom-to-fit and scroll position, GUI watermarks and wheel guards, TOML round-trip values,
  conda detection details, AppRun dispatch, pipeline reuse after visual-only changes, and others. Each
  row in the appendix names the natural test to extend.
- **Private data (1).** The P-RMSD against an experimental A-form helix used the owner's private
  models; a public A-form RNA entry in `data/sources/pdb` replaces them (D10).

Two weak spots counted as covered are tightened too: `CootVersions`' line-3 check is a tautology, and
`ClosedMeshHasNoPinholes` relaxes MDATK's assertion without a DIFFERENCES entry. A stale comment in
`tests/chem/test_builder.cpp` points at a tleap test in `tests/gui/test_tools.cpp` that does not exist.

## 4. Work breakdown

Each package: code, tests, DIFFERENCES entries, the appendix rows it closes updated.

### Wave 0 (independent; start together)

- **W0-A Citations (CIT-07).** `projectCitations` and the parameter log resolve the project's plan
  (in `app`, which links `workflow`) and pass every step's resources; tests for a project with a plan
  (amber-build + gromacs: AmberTools, GROMACS, the water and ion keys), every reportable id known, the
  table's invariants; a `cli_parity.py` citations case with a workflow.
- **W0-B helix.** WG-23 (0.0.16) and WG-24 in `restraints.cpp` and the command; `workflow restraints`
  takes the plan's pairs (D2); its own cases from MDATK's `helix_dist` on fixtures (RNA, DNA, L-DNA).
- **W0-C prep.** `pdb prep` (`chem`, a line-based port of `prep_pdb`, byte-identical on MDATK's
  cases), then WG-25; cases from MDATK's `prepare()` on fixtures, including the WG-25 inputs.
- **W0-D Amber file layer.** OFF library, parm.dat and frcmod reading and writing in `io` (or a new
  small module); `amber cp-lib`, `amber tip4p2005`; synthetic fixtures; cases from MDATK's
  `cp_retype` / `tip4p2005` functions (including `pol_table`, audit part 1 item 3).
- **W0-E Test gaps: render and GUI** (audit parts 2 and 3: figure registration, SVG layer, surface,
  cartoon piece, watermarks, panel groups, fast quality while dragging, wheel guards in the wizard and
  planner, planner zoom and scroll, seqpanels).
- **W0-F Test gaps: chem, density, refine, dictionaries, core, CLI** (the rest of the appendix's
  partial rows that do not wait on W0-B ... W0-D).

### Wave 1 (after W0-B ... W0-D)

- **W1-A Scripts call the subcommands.** amber-restraints and amber-build write the `"$MDBRIDGE"`
  calls; the test-side patches; `regenerate_all.py`; WG-26 / WG-27 in the remaining texts;
  `tools/extract_workflow_helpers.py` reduced to convert and posre (D6 for `mdb.helper`).
- **W1-B AmberTools CI job** (D9): AmberTools and GROMACS from conda-forge, runs the generated
  scripts of the recorded plans for real (the Amber chain, cp library, TIP4P/2005, 12-6-4, Mg into
  GROMACS), tleap close contacts of the builder's helices, a real cpptraj strip. On demand only (the
  manual `jobs` input; D9), not on a schedule or on pushes.
- **W1-C Deployment docs** (D4): where mdbridge must be installed for running scripts in the default
  mode (this machine, Linux or WSL), `MDBRIDGE`, the version check of D3; running on a cluster in
  cluster mode (D12): what runs where, the tarballs, *Continue*.
- **W1-D Cluster mode** (D12, section 2.3; after W1-A): the plan setting; which script parts are
  MDBridge's (the generators mark them); write-time runs with the input checks (A); stage splitting,
  the return and upload tarballs with their SHA-256 lists, *Continue* in RNAdo and `workflow continue`
  (D); the master script and the runner stop at a stage boundary; the summary's per-stage lines.
  Tested with stand-in AmberTools programs (a round trip simulated end to end), and on the
  AmberTools job (W1-B).

### Wave 2

- **W2-A Parity declared.** The appendix re-audited (every row covered, different or n/a), the
  integration tests green on the AmberTools job, ARCHITECTURE and README updated, the first release
  tagged (D8).

Critical path: W0-D (the Amber file layer, the largest package) -> W1-A -> W1-D -> W1-B -> W2-A. W0-A, W0-E
and W0-F are independent of everything else and can land first.

## 5. Owner decisions (2026-11-30)

The owner's answers: D2 ... D7 "All acceptable."; D8 "Call the first release after parity version
0.1"; D9 "There may be weeks with no updates. Keep it on demand only."; D10 "Good call."; D11 "Yes, we
should eventually replace all external helpers this way." D1 asked what counts as a preparation
script (see D1).

- **D1 Where mdbridge must be** (decided with D12). In the default mode, on the machine that runs
  a preparation script, as today. A preparation script is the script of a step type that builds or
  checks a simulation's inputs and runs no simulation engine: amber-build (tleap, parmed, `pdb
  clean`, today `prep.py` and `cp-lib.py`), amber-restraints (`helix.py`), restraint-dicts (acedrg /
  eLBOW, `dict finish`) and the structure builder (`build`, its tleap check); tleap stays an
  AmberTools program run on the same machine. Not preparation: amber-md (pmemd / sander, cpptraj),
  gromacs (one script converts with ParmEd, writes the position restraints and runs grompp / mdrun,
  so convert and posre stay Python), the refinement steps (Phenix, Coot), VMD and the modelling steps
  (RNAMake, FARFAR2, SimRNA). In cluster mode (D12), never on the cluster.
- **D2 Scope.** (accepted) Recommend all four of helix, prep, cp-lib and tip4p2005 (no `python3` of its own in
  any Amber preparation script; the Amber file layer later MDATK's features need), convert and posre
  kept as Python texts with WG-26 / WG-27. The smaller option is helix and prep only.
- **D3 Version skew.** (accepted) An embedded text froze its code with the plan; a subcommand runs whatever
  mdbridge is installed (already so for D3's `pdb clean`). Recommend: scripts log
  `"$MDBRIDGE" --version` and warn, not fail, when it differs from the version that wrote the plan;
  the summary names the writing version.
- **D4 Shipping for run machines** (changed by D12). No second MDBridge build or binary: the owner,
  2026-11-30, "I don't like the idea of secondary binaries." The docs (W1-C) cover the default mode
  on this machine (Linux, WSL) and cluster mode (D12) for machines without MDBridge.
- **D5 Later-MDATK fixes to adopt with the move.** (accepted) Recommend all: helix 0.0.16; prep 0.0.13 and
  0.0.12's `drop_virtual` as 0.0.12 has it (its option and default); MDBridge's own WG-24 / WG-25
  extras (the water list; the alternate-location rule: keep the first location, "", "A" or "1", as
  `fit_to_map` and `mutate` already do).
- **D6 Lua API v1.** (accepted) Recommend keeping `mdb.helper` and every helper text compiled in, so user steps
  written against v1 keep working, although the built-in steps stop using four of them.
- **D7 Command names.** (accepted) Recommend `workflow restraints --pairs FILE` with a pairs file the step
  writes next to its `.dist` (reproducible, short command line); `pdb prep`; a new `amber` group
  (`amber cp-lib`, `amber tip4p2005`), leaving room for later MDATK's Amber helpers.
- **D8 The first release** (decided): the first release after parity is version 0.1 (W2-A; the
  release job publishes the AppImage, the zip and the installer on a `v*` tag).
- **D9 The AmberTools CI job** (decided: on demand only). AmberTools and GROMACS from conda-forge
  (pinned), as W1-B, started by hand with the manual `jobs` input; it does not run on pushes or on a
  schedule, and it must pass before W2-A.
- **D10 The A-form reference.** (accepted) Recommend a public experimental A-form RNA duplex added to
  `data/sources/pdb` (with its licence row) for the P-RMSD test, replacing the private models MDATK's
  test reads.
- **D11 ParmEd and the clean room** (decided, with a direction). Not needed in milestone 8 (convert
  stays Python). A future native GROMACS converter treats ParmEd (LGPL) as MDAnalysis is treated:
  specs from behaviour, never its code; and, the owner's direction, every helper that leans on an
  outside library is eventually replaced this way (post-parity).

- **D12 Cluster mode** (decided 2026-11-30; section 2.3). The owner: "Users should be able to generate
  all Amber scripts to run on a cluster without MDBridge installed on it. Some users are going to
  need to run every Amber and perhaps other steps like Rosetta on a cluster." and "Go with A where
  possible, D where necessary. If they want a set it ant forget it end to end run, they'll need to
  install Amber locally. Even then they'll need to upload MD steps to the cluster. Maybe when D mode
  is selected, we can make the clusster script pack up the return trip files in a tarball." A = MDBridge's
  part run when the plan is written; D = the step split into cluster and local stages; the return
  trip packed in a tarball. Rejected: C, a self-contained MDBridge binary shipped with the plan (no
  secondary binaries); shell rewrites of the helpers (they would not remove MDBridge from the cluster,
  whose need comes from `pdb clean`, `dict finish` and `build`, and would be a second implementation
  in a fragile language). Recommend the setting off by default, so default plans keep MDATK's texts.

## 6. Definition of done

Every row of `docs/specs/m8-test-audit.md` is covered, different (with its DIFFERENCES entry and
test) or n/a; the integration rows pass on the AmberTools job; no built-in Amber preparation step
writes `helix.py`, `prep.py`, `cp-lib.py` or `tip4p2005.py`; in cluster mode no script of any step
type calls MDBridge, and a plan of every Amber step type runs on the AmberTools job with MDBridge
absent from the run's PATH (its local stages run by MDBridge between them); CI green; ARCHITECTURE
says parity is reached.

## 7. Risks

1. **The Amber file layer** (W0-D) is new code with no MDBridge precedent and only synthetic fixtures
   in regular CI; the AmberTools job (W1-B) is its real check, so it must exist before W2-A.
2. **Regeneration churn.** Up to about 200 recorded cases change in W1-A; one package does all the script
   switches, so `regenerate_all.py` runs once and conflicts between packages are avoided.
3. **Cluster mode's round trips** (D12). Each local stop costs the user a queue wait and two
   transfers, and a wrong or stale file in a tarball would build the wrong system: every tarball
   carries a SHA-256 list, every stage checks its inputs, and A's results are checked against the
   input they were made from. The summary must make the stops obvious before the user starts.
4. **Byte-identical prep.** `chem::pdbtools` writes PDB differently from `prep_pdb`, so `pdb prep` is a
   separate line-based port, not a reuse; a shared writer is a later clean-up.
