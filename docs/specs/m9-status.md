# Milestone 9 status

The packages of `docs/specs/m9-plan.md` section 5.1 as they land (owner decisions D1 ... D12 of section 6
decided 2026-12-08 as recommended).

## A1 Reference, audit and specs (2026-12-08)

- **MDATK 0.1.4.1 pinned as the second reference** (D2): `tests/parity/regenerate_all.py --mdatk-0141`
  (`MDATK_0141_COMMIT` f3467382935056cc611578e021259cb1ef15ea6e, tag `v0.1.4.1`). Every step names its
  reference (`Step.reference`: 0.0.4.1, 0.1.1 or 0.1.4.1; `--list` shows it); a step whose reference is not
  given is skipped and its files are not compared, and a checkout of another version is refused for every
  reference (`mdatk.__version__`). CLAUDE.md's "Check later MDATK first" says so. CI's regenerate job checks
  0.1.4.1 out beside v0.0.4.1 and 0.1.1 (`mdatk-0141`).
- **Environment.** 0.1.4.1 needs what v0.0.4.1 needs (MDAnalysis >= 2.4, numpy >= 1.25, scipy >= 1.8,
  matplotlib >= 3.6), so `tests/parity/requirements-regenerate.txt` serves both and no new interpreter
  option was added. Checked in a fresh Python 3.13.18 venv from that file: MDAnalysis 2.11.0, numpy 2.5.5,
  scipy 1.18.1, matplotlib 3.11.2, pytest 9.1.1 (the rest as pinned); 0.1.4.1's whole suite there: 2022
  passed, 108 skipped (OpenMM, GTK, AmberTools), 29 errors (GUI fixtures without `gi`), none failed. CI
  gets it the way it gets v0.0.4.1's: the regenerate job's venv, plus the third checkout.
- **`--mdatk-latest` (0.1.1) not folded**: neither of its steps gives the same bytes on 0.1.4.1.
  `mdatk_latest` records files 0.1.1 writes (`mdatk_version = "0.1.1"`; 0.1.4.1 also writes other comments,
  `restart = "new"` / `"continue"` for the default stages and the cluster options' texts), the round-trip
  fixture of "a later MDATK's file" (D9 of milestone 5); a 0.1.4.1 file would be a further fixture (with
  D3, A2). `edit_model`: renames, references and descriptions are identical, but 0.1.4.1's
  `Project.problems()` also lists 0.1.2's finite / positive checks of the analysis cutoffs and radii
  (MDATK-BUG-012) in 18 validate cases, which the 0.1.1 record and MDBridge's edit model do not (MDBridge
  reports them from `validate()`, PRJ-01); moving the step would change the expected data, a behaviour
  change for A2 to decide, not a fold. (Running it on 0.1.4.1 also needs `improvements_terms`'s
  `_from_plain` wrapper to pass 0.1.4's extra `unknown` argument through.) So CI keeps three checkouts.
- **Drift report**: `docs/specs/m9-drift.md`, from `tests/data/mdatk-0.1.4.1/workflow_drift.json`
  (`tests/parity/make_drift_cases.py`, step `drift_0141`).
- **Section 2.2's audit rows** P11 (lacks), P16, P20, P21 (partly) checked; counts has 3, partly 12,
  lacks 12.
- **Test audit**: `docs/specs/m9-test-audit.md`, 1314 functions of 0.1.4.1 that v0.0.4.1 lacks (none
  confirmed yet: counterparts are planned or named from MDBridge's records).
- **Provenance check of 5.4.3**: `docs/specs/m9-amoeba14-provenance.md`; for the owner: section 4's choice
  and section 5's questions on Table 1.

## A2 Schema and small generator changes (2026-12-08)

MDATK 0.1.4's (and for PRJ-14 0.1.2's) design, ported from MDATK's own code; DIFFERENCES "Milestone 9 A2"
(WG-35 ... WG-41, LUA-22, WZ-11, RD-B14, PRJ-14). The parity data keep v0.0.4.1 as the reference, these items
applied on the test side (`improvements_workflow.schema_0141()` / `_patch_a2()`, `improvements_cli.py`,
`improvements_chem.py`, `improvements_readers_pdb.py`); the drift record compares the recorded plans with 0.1.4.1.

- **Row 14 `schema.ANY`**: `core::kAnyRequirement` ("__any__") in `core::requirementsMet` (the wizard's greying
  and hiding), the step-type table (`tools/gen_step_types.py` writes the alternatives as tables), the Lua API
  (`mdb.ANY`, checked when a file loads; an addition to API 1, D6 of milestone 8 kept: LUA-22) and
  docs/user-steps.md (WG-35).
- **Rows 13, 14 velocities and tempi** (Amber MD): the templates' *Velocities* New (heating) / Continue
  (equilibration, production), tempi greyed unless new velocities or a ramp, 0.1.4's tooltip, and the info
  "tempi is ignored" no longer for a ramped stage (WG-36). The OpenMM step's half comes with E1.
- **Row 38 PBRadii**: the option, the leap line, the `box_shape` / `pbradii` port data (WG-37). **Row 48**:
  55.4 M (WG-38). **Rows 9, 26**: the kinds `dcd`, `state`, DCD for the analysis and VMD steps (WG-39;
  0.1.4's `table` waits for the steps that use it). **Row 30**: the builder's `hydrogens` / `phosphate5`
  port data (WG-40).
- **Row 44 `StepContext.consumers`**: the plan engine, `ctx.consumers([port])` in Lua (LUA-22), and the
  wizards: MDBridge's wizards already follow every change of the plan, so a feeding step's open wizard checks
  again (WG-41, WZ-11).
- **Row 54 OpenMM's residue numbers**: `io::pdbNumber` (0.1.4's `pdb_number`) in both PDB readers (RD-B14).
  The helper's renumbering (row 53) and two of `test_pdb_large_systems.py`'s tests move to E1.
- **MDATK-BUG-012 (A1's open decision)**: MDBridge's validate() takes 0.1.2's checks and words for the analysis
  parameters and the time step override (PRJ-14; MDBridge keeps its inner <= outer check for valid cutoffs
  only), so the edit model's parity step `edit_model` moved to the 0.1.4.1 reference (`--mdatk-0141`;
  `improvements_terms`' `_from_plain` passes 0.1.4's `unknown` argument on). `--mdatk-latest` (0.1.1) now
  serves `mdatk_latest` alone.
- **Tests**: `StepTypeSchema.MdatkLaterSchema`, `StepConsumers.*` (MDATK's five consumer tests),
  `LuaStep.RequirementsWithAlternatives`, `LuaStep.ContextNamesTheStepsItsOutputsFeed`,
  `WizardTests::tempiGreyedWhileAStageContinuesVelocities`, `WizardTests::feedingStepsCheckAgain`,
  `Pdb.ReadsNumbersPastTheField`, `Loader.OpenmmResidueNumbersPastTheField`; new workflow cases
  (`pbradii=mbondi3+leap-lines`, `pbradii=mbondi3+water=none`, `vmd` / `mdatk` `trajectory=dcd`) and the
  requirement cases with ANY. Test audit: A2's seven functions have counterparts (m9-test-audit.md).
- **Inventory**: section 2.1 has 22, partly 8, lacks 47, n/a 3 (rows 9 and 26 partly: the OpenMM outputs
  with E1 / E4).

## R RNAdo as the main window (2026-12-08)

Section 4 of the plan, option (a) of D5; the owner's design, which no MDATK version has (MDATK keeps `mdatk gui`
as its analysis window): DIFFERENCES "Milestone 9 wave R" (MW-01 ... MW-05).

- **What opens** (MW-01, MW-02): `mdbridge gui [PROJECT]`, the AppImage (no command, a project file, links named
  `mdbridge-gui*`), `mdbridge.desktop` and `mdbridge-gui.exe` open RNAdo under MDBridge's name and icon;
  `mdbridge rnado`, links named `rnado*` and `rnado-gui.exe` are aliases under RNAdo's. `mdbridge gui --analysis
  [PROJECT]` is the analysis window alone; its checks (`--preview-screenshot`, `--screenshot-frames`, `--script`,
  `--script-output`) need `--analysis`. The desktop entry's action is *Analysis window alone*; the installer adds a
  Start-menu entry *MDBridge analysis window*. (D15 then removed RNAdo's own launchers and these two entries: see
  "D15 One launcher" below.)
- **The analysis window as a module** (MW-03 ... MW-05): opened by RNAdo's *Analysis…* (Ctrl+Shift+A), by
  *Analyse…* on a step's trajectory output (Amber MD's trajectory and dry trajectory, GROMACS's; the analysis
  step's *Use for analysis*), and by a project that holds analysis settings only; in RNAdo's process on RNAdo's
  document (`gui/analysis_shell.hpp`). RNAdo saves the plan alone while the analysis settings have no unsaved
  change, else the whole project, asking first about settings another program saved meanwhile; the file-watching
  path stays for MDATK or a second MDBridge on the same file. Open / New / Close / Save, recent projects, the
  project log, citations, About, the log, the questions and the recovery copies are RNAdo's; *Open in RNAdo…*
  and `rnado/launch.*` went.
- **Tests**: `RnadoTests::analysisWindowIsAModule`, `analysisSettingsSavedMeanwhile`,
  `closingWithTheAnalysisWindow`, `analysisOnlyProjectOpensTheAnalysisWindow`, `analyseAStepsTrajectory`,
  `useForAnalysisOpensTheAnalysisWindow`, `recoveryCopies`, `citations`, `launchDispatch` (the program run:
  `gui`, `rnado`, `gui --analysis`, the refused combinations; on Windows `mdbridge-gui.exe` and `rnado-gui.exe`),
  `aSecondProgramOnTheSameFile` (the file-watching path, milestone 7's two-window test kept),
  `WindowTests::workflowShells`, `Process.AppRunRecordsTheQtPlatformAndStartsRnado`; the smoke test checks
  RNAdo's window for `gui PROJECT` and `--gui-exe`, and the analysis window's checks with `--analysis`.
- **Left for the owner** (provisional choices, see the report of wave R): the name and icon of `mdbridge gui`
  (MDBridge's, so the window groups with the launcher that started it), the two menu entries `mdbridge.desktop`
  and `rnado.desktop` (and *MDBridge* / *RNAdo* on Windows) that now open the same window, the analysis window's
  checks needing `--analysis`, and what counts as a project of analysis settings only. Decided 2026-12-09 (D15 of
  the plan): items 1, 3 and 4 kept as they are; the launchers reduced to one (below).

## D3 The `mdatk_version` MDBridge writes (2026-12-09)

D3 (a) as written, confirmed by the owner after A2 (section 6 of the plan); DIFFERENCES PRJ-15.

*Replaced by D17 (below) the same day: what this section describes is gone.*

- **The rule**: a saved project file declares the lowest MDATK version that has every key it uses
  (`core::requiredMdatkVersion`), or the file's own version when that is later (MDATK 0.1.2's `saved_version`:
  never lowered). 0.0.4.1 for a project without later keys; 0.1.4 once it holds an amber-build step (`pbradii`,
  0.1.4; `drop_virtual`, 0.0.12) or an input-file of kind `dcd` / `state`; the plan budget keys of 0.0.7 ... 0.0.13
  when set. Every key is written whatever its value.
- **The table** (`core::keyVersions`, src/core/key_versions.cpp): the keys MDBridge writes that v0.0.4.1 lacks,
  each with the MDATK release that introduced it and its source (CHANGELOG / code); MDBridge's own keys
  (`user_step_dirs`, `cluster_mode`) with no version. The keys each MDATK release writes are recorded from
  v0.0.4.1, 0.1.1 and 0.1.4.1 (`tests/parity/make_key_sets.py`, steps `key_set`, `key_set_011`, `key_set_0141`;
  `tests/data/key-versions`), and `KeyVersions.EveryWrittenKeyHasAVersion` fails for a key MDBridge writes that
  is neither v0.0.4.1's nor in the table, or whose version disagrees with the records.
- **Per file type**: project files and recovery copies (the rule); parameter logs (the project's version: MDATK
  writes its version there too and the log is a project to replay); the cleaning marker (its keys are v0.0.4.1's:
  0.0.4.1 as before); the analysis cache (`mdbridge_version`, unchanged). ED-07's kept comments: only for a file
  whose version is later than its keys need.
- **Parity data**: `tests/parity/improvements_versions.py` (the same table, compared with the C++ one by
  `regenerate_all.py`) applies the rule to MDATK v0.0.4.1's project files and parameter logs wherever
  `improvements_terms.apply_mdatk()` applies TERM-02; the recorded projects with an amber-build step now say 0.1.4.

## D15 One launcher (2026-12-09)

D15 item 2 of the plan (the owner: "Remove the extra launchers. Only need one, which launches RNAdo.");
DIFFERENCES MW-01, MW-02.

- **The one launcher** opens RNAdo: `mdbridge.desktop` (no actions any more), the AppImage (no command, a project
  file, a link named `mdbridge-gui*`) and `mdbridge-gui.exe` with the Start-menu entry *MDBridge* (and its optional
  desktop shortcut).
- **Removed**: `data/rnado.desktop` and RNAdo's hicolor icons from the install (so from the AppDir;
  `build_appimage.sh` checks they are not there), the AppRun case for links named `rnado*`, the desktop action
  *Analysis window alone*, `rnado-gui.exe` (its CMake target, entry point `rnadoEntryMain` and icon resource) with
  the Start-menu entry *RNAdo*, its desktop-shortcut task and its start after installing, and the Start-menu entry
  *MDBridge analysis window*. An installation over an older MDBridge deletes `bin\rnado-gui.exe` and the two
  Start-menu entries (`[InstallDelete]`) and the desktop shortcut *RNAdo* when it starts that `rnado-gui.exe`
  (`CurStepChanged`; MDATK's installer makes a desktop shortcut of that name, which stays).
- **Kept** (the command line, not launchers): `mdbridge rnado [PROJECT] [--open ...]`, `rnado ACTION ...` and
  `AppImage rnado ...`; `mdbridge gui --analysis` and `mdbridge-gui.exe --analysis`.
- **Name and icon**: RNAdo has MDBridge's name, icon and desktop file however it starts, `mdbridge rnado` included
  (before: RNAdo's, `rnado` / AppUserModelID `MDBridge.RNAdo`), so nothing refers to a removed desktop id. RNAdo's
  icon is no longer compiled in, and its files (`data/icons/rnado-<px>.png`, `rnado.ico`, `rnado.svg`) were deleted
  by owner decision (2026-12-09); `packaging/art` now writes only the wordmark lockups, which RNAdo's About box shows.
  MDBridge's icon is new (owner's choice of concepts, 2026-12-09): a D/L chimeric duplex seen side on, pairs 2-8
  of MDBridge's own A-form model on the left (D-RNA) and its mirror image across the plane perpendicular to the
  helix axis on the right (L-RNA), drawn by `packaging/art/make_mdbridge_icon.py` (`rnadoart/chimera.py`), which
  writes `data/icons/mdbridge.png`, `.ico` (each size drawn for that size) and `.svg`; `packaging/make_icon.py`
  (the two atoms and a bridge) is gone.
  The screenshot report has `application` and `desktop_file`.
- **Tests**: `RnadoTests::launchDispatch` (MDBridge's name and desktop file for `gui` and `rnado`; on Windows
  `mdbridge-gui.exe` alone), `Process.AppRunRecordsTheQtPlatformAndStartsRnado` (a link named `rnado` works as the
  AppImage), the smoke test (`--rnado-exe` and the AppImage link check removed; the name checked), CI's Windows job
  (an installation over an older MDBridge's seeded shortcuts and `rnado-gui.exe` removes them, another program's
  desktop shortcut *RNAdo* stays, no removed Start-menu entry made) and `build_windows.ps1`.

## B1 The Amber MD stage model (2026-12-09)

Rows P14 and P17 of the plan (section 2.2), MDATK 0.0.10's waiting exit and 0.0.13's stage model as MDATK 0.1.4.1 has
them, ported from MDATK's own code; DIFFERENCES "Milestone 9 B1" (WG-42 ... WG-47, LUA-23).

- **Amber MD** (`amber-md.lua`): the stage options `separate`, `export`, `dry`, `dry_pdb` (Auto following
  *Production stage*), the dry copies right after their stages (`.part`, held copies of the main script's stages
  before the separate script, `STAGES_RAN`, `dry_out_of_date`), the outputs and their data (`trajectory.stages`,
  `restart.temp0`, `dry_<label>`, `dry_pdb_<stage>`), 0.0.13's checks (a main stage between separately run ones,
  dry labels, Pass the trajectory on, the ramp from the previous temperature, different temperatures) and the
  separate script's title *Amber MD stages run separately*.
- **The waiting exit** (WG-44): the main script of Amber MD and GROMACS waits for its separate script (exit status
  75, or exit 0 and `<main script>.waiting` with the new option *While the separate script has not finished*),
  skips the work production starts from once it has finished, and runs the stages after it; the master script
  stops after a step that waits with exit 0 (`plan.cpp`). Shared helpers: `md_common.lua`.
- **`MDATK_LOCAL`** (WG-45): the separate script's conda lines only when MDBridge runs it here; *Conda in the
  separate script on a cluster too*; the runner sets `MDATK_LOCAL=1`; `script_header` / `env_lines` take
  `separate` (LUA-23, an addition to API 1).
- **GROMACS** (`gromacs.lua`): the same waiting exit and conda lines, the stages after production after the wait,
  and the error for a stage of the main script between production stages.
- **The runner** (`runner.cpp`, WG-46): `JobState::Waiting`; `Plan::jobs(ids, true)` with each step's separate
  scripts and its main script again; the steps that read from a waiting step not started; `workflow run` /
  `write --run` `--include-separate`, exit status 75 when a step waits; RNAdo's *Also run the scripts marked 'run
  separately'* (and the wizard's) runs them, a run that ends waiting says *Waiting for separately run scripts*.
  The runner stays sequential (MDATK 0.1.x's parallel runs: P2, wave G), so D16's *Running* page gets no
  jobs-at-once setting from B1.
- **Project files** (WG-47): the new keys with their comments and in `core::keyVersions` (0.0.13: a project with an
  Amber MD or GROMACS step declared 0.0.13 under D3, until D17); true / false for `dry`, `separate`, `export` in stage
  records; a step-level setting commented with the step's option, not a stage option of the same key (0.1.4.1).
- **Cluster mode** (D12 of milestone 8) is unchanged: MD steps never call MDBridge, so their scripts are the same
  in both modes; a waiting step stops the master script as a cluster-mode stop does (`docs/cluster-mode.md`,
  section *MD steps with a separately run script*). Milestone 8's rule that Amber preparation scripts need no
  python3 of their own is untouched (B1 changes no preparation step).
- **Parity data**: `tests/parity/improvements_workflow.py` (`schema_b1()`, `_patch_amber_md()`,
  `_patch_b1_gromacs()`, the master script, `plan_jobs_b1` / `run_jobs_b1`), 26 new workflow cases (`b1:*`,
  `plan:b1:*`) besides the variants of the new options, the command-line cases `workflow_run_waiting`,
  `workflow_run_include_separate`, `workflow_write_run_include_separate`, the `lua-api` text cases of separate
  scripts. The drift record: every Amber MD and GROMACS script of the recorded plans now **converged** with MDATK
  0.1.4.1's generators but for MDBridge's departures (WG-45's comment, WC-04's `TOP='...'`), and so are their
  port data and issues (m9-drift.md).
- **Tests**: `tests/workflow/test_amber_stages.cpp` (`AmberStages.*`, `AmberStagesRun.*`: MDATK 0.1.4.1's
  tests/test_amber_stages.py and test_workflows.py's three tests of `MDATK_LOCAL`, scripts run with stand-in pmemd,
  cpptraj and gmx on POSIX), `ProjectIo.AStepOptionAndAStageOptionOfOneKeyKeepTheirOwnComments`,
  `WizardTests::stageEditorOffersTheDryAndScriptOptionsOfMdStages`, `RnadoTests::runScriptsWaitingAndTheSeparateScriptsOption`.
  Test audit: B1's 42 functions have counterparts (m9-test-audit.md); two parts of them wait for wave G (the
  *Check previous runs* state of a cut-off copy, P6; the `<script>.log` output log, P16).
- **Inventory**: section 2.2 has 5, partly 11, lacks 11 (P14, P17 has); section 2.1 row 72 partly (`MDATK_JOB` with
  C2): has 22, partly 9, lacks 46, n/a 3.

## D17 `mdbridge_version` (2026-12-09)

D17 of the plan (replaces D3; the owner: "Should these just record mdbridge_version instead? MDATK can be updated
to accept this."); DIFFERENCES PRJ-16, which marks PRJ-15 and TERM-06 replaced.

- **Written**: every file MDBridge stamps records `mdbridge_version = "<kVersion>"` (the program's own version, as
  `mdbridge --version` reports it; comment `MDBridge version that wrote this file.`) where MDATK writes
  `mdatk_version`: project files (`projectText`: saves, `editProjectWorkflow`, recovery copies), parameter logs, the
  cleaning marker (`"project": "MDBridge"` too), the analysis cache (unchanged). MDBridge has no step-folder identity
  files or moved-run manifests yet. Nothing MDBridge writes has `mdatk_version`.
- **Read**: `mdatk_version` and `mdbridge_version` are meta entries (no unknown-key warning, never saved back);
  `core::fileWriter` says who wrote a file (a file with `mdatk_version` is MDATK's: MDBridge never writes it).
- **What replaced D3's uses**: ED-07's kept comments for a file of a later program (an MDATK later than 0.0.4.1
  or an MDBridge later than this one: `core::writtenByLaterProgram`), recovery copies saying so with
  `recovery_comments = true`; RNAdo's co-editing no longer compares the file's version (MDATK 0.1.2's
  `other_data`); `project show`'s row is `Written by  MDBridge 0.1.0, saved ...` / `MDATK 0.1.4.1, saved ...`
  (TERM-06's `MDATK format` replaced, since the stamp now names the writer).
- **Removed**: `src/core/key_versions.*`, `Project::mdatkVersion`, `writtenMdatkVersion`, `core::modelPaths`,
  `tests/core/test_key_versions.cpp`, `tests/parity/improvements_versions.py`, `make_key_sets.py` and
  `tests/data/key-versions` (regeneration steps `key_set`, `key_set_011`, `key_set_0141`: 74 generators now).
- **Parity data**: `tests/parity/improvements_stamp.py` writes the stamp into MDATK's saves wherever
  `improvements_terms.apply_mdatk()` applies TERM-02 (the version from CMakeLists.txt: a version bump
  regenerates the recorded files that hold it), and makes the test side read `mdbridge_version` as a meta entry.
- **MDATK's side**: `docs/specs/mdatk-mdbridge-version.md` (config.py `Project.from_dict`, projectfile.py `read`,
  workflows/supersede.py `WRITTEN_BY`; what a save of MDATK does with the `mdbridge_version` it read).
- **Tests**: `ProjectCompat.SavesAreStampedMdbridgeVersion`, `ProjectCompat.FileWriterAndVersions`,
  `ProjectDocument.EveryMdatkProjectRoundTripsByteForByte` and `LaterMdatkCommentsAreKept` (the stamp, recovery
  copies, a later MDBridge's file), `Cleaning.RunsReusesAndForces`, `WindowTests::projectSummaryWrittenBy`. Test
  audit: MDATK's `test_bug086_the_version_of_a_newer_file_does_not_go_back` is a recorded departure.
- **Left for the owner**: the label of `project show`'s row (`Written by`, provisional; TERM-06's owner wording
  was for a version that did not name the writer), and what MDATK's save does with an `mdbridge_version` it read
  (the plan says "keep it on save"; the MDATK note recommends replacing it, as MDBridge replaces `mdatk_version`).

## C1 Cluster profiles and the Settings window, first part (2026-12-09)

Rows 10, 15-18, 29, 35, 69, 70, 79, 80 of the plan (section 2.1), D9 and the first page of D16 (section 6.1), as MDATK
0.1.4.1 has them, ported from MDATK's own code (`mdatk/clusters.py`, `cli.py`, `gui/clusterdialog.py`, `gui/rnado.py`);
MDATK 0.1.4.1 is the latest MDATK, so nothing later was there to follow. DIFFERENCES "Milestone 9 C1" (CL-01 ... CL-08).

- **The model** (`src/workflow/clusters.cpp`, `mdbridge/workflow/clusters.hpp`): profiles, queues and run speeds;
  `<config>/mdatk/clusters.toml` read and written as MDATK reads and writes it (shared with MDATK on Linux, D9;
  `%APPDATA%\MDBridge` on Windows, CL-02), entries MDATK does not know kept (CL-01), an unreadable file reported
  (`ProfilesFile::unreadable`); module lines per family (amber, openmm, gromacs, namd) and the header's module lines;
  speeds from pmemd.cuda `.out` files, the OpenMM step's logs and NAMD's logs, by engine (`pmemd`, `openmm`,
  `openmm-amoeba`, `openmm-gb`, `openmm-amoeba-gk`, `namd`: the engines table ready for E1 ... E4 and NAMD MDFF);
  `learn`, `speed`, `queueFor`, `estimate` (MDATK's arithmetic exactly), `hms`, `timeLine`, `withoutTime`,
  `graceExample`, `atomsIn` (what C2's job files need).
- **The commands**: `mdbridge cluster list [-v]`, `mdbridge cluster learn PROFILE PATH...`
  (`src/app/commands/cluster_commands.cpp`), MDATK's output (CL-06, CL-07).
- **The Settings window** (`src/app/gui/settings`): RNAdo's *Settings…* (Ctrl+,) and MDATK's *Cluster profiles…*
  open it; a list of pages (Clusters) and the page shown, Save and Close; closing it, or RNAdo, saves every page, and
  a page that cannot save keeps it (and RNAdo) open. A new page is one line in `makePages()`. The Clusters page is
  MDATK 0.1.4.1's window (CL-08).
- **Parity data**: `tests/parity/make_cluster_cases.py` (step `clusters_0141`, reference 0.1.4.1; 75 generators now):
  `tests/data/mdatk-0.1.4.1/clusters/cluster_cases.json`, replayed by `ClusterRecord.*` and `ClusterCommands.MatchMdatk`
  (the files MDBridge writes byte for byte equal to MDATK's).
- **Tests**: tests/workflow/test_cluster_profiles.cpp (`ClusterRecord.*`, `ClusterProfiles.*`),
  tests/cli/test_cluster_commands.cpp, tests/gui/test_settings.cpp (`gui.settings`), `RnadoTests::layoutMenuAndShortcuts`.
  Test audit: C1's 15 functions have counterparts, and 7 more written here (C2's 4 functions of the profiles and the
  profile part of a fifth, NAMD's speeds of wave G, the OpenMM speeds of E1 and the profile parts of E2's and E4's).
- **Inventory**: section 2.1 has 28, partly 13, lacks 36, n/a 3.
- **Left for C1's second part** (D16's other pages assigned to C1): Programs on this computer, Conda environments,
  User step folders, Appearance (the colour scheme, the Cat-proof label); *Running* waits for E1 (the GPU) and wave
  G (jobs at once).
- **For the owner**: on Windows the profiles are MDBridge's own file (CL-02, as the settings file there), so MDATK
  and MDBridge share them on Linux only.
