# Milestone 7: status (2026-11-29, W3-E)

Milestone 7 (the `workflow` module: MDATK's Project Planner, step generators, runner and `workflow`
commands, and RNAdo) is complete except the items under "Open" below: waves 0, 1 and 2 are done (CI
green at 8419721, run 46237783770), wave 3 is merged (CI green at 561f539) and its documentation
(W3-E) reviewed against the code.

Plan: `docs/specs/m7-plan.md`; owner decisions D1-D14 decided 2026-11-28 (section 7): D1-D7 and
D9-D14 as recommended, D8 changed by the owner (user `.lua` steps are also read from the project's
own `steps/` directory and from directories listed in the project, not only from the user's config
directory).

## Wave 0: done (CI green at 45b4290)

- W0-A: the generators of the expected data (`tests/parity/make_workflow_cases.py`, 407 cases in 19
  groups; `improvements_workflow.py`; the `cli_parity.py` workflow cases, pending until the commands
  exist), WG-19 ... WG-21.
- W0-B: the Lua host (`src/workflow/lua`: Lua 5.4.9 vendored unmodified and compiled as C++, the
  sandbox, memory cap and instruction budget, `Value` conversion, the determinism lint; LUA-01,
  LUA-02).
- W0-C: the workflow tables (`src/workflow/tables.inc` from `data/sources/amber`, `nbfix`, `mg`) and
  the six helper texts (`src/workflow/helpers`, D4). The microMg / nanoMg sets are committed as facts
  (owner's decision of 2026-11-28, D5).

## Wave 1: done (CI green at 2fa556b, run 46181404352)

- W1-A, the plan engine (`workflow/plan.hpp`, `context.hpp`): resolution, writing (atomic, WG-14),
  master script (WG-02), summary, citation block, templates, graph edits, stamps (WG-15), collisions
  (WG-03); WP-01 ... WP-03. Tested by replaying all 407 recorded cases through stub generators.
- W1-B, the Lua API v1 (`workflow/lua/api.hpp`, `step.hpp`, `rna.hpp`, `text.hpp`): `mdb.*`, `ctx`,
  `workflow::LuaStep`, the port of rna.py, Python's format specs; LUA-03 ... LUA-09, RNA-01 ... RNA-03.
  The owner confirmed LUA-04 (empty tables), LUA-05 (key order), LUA-07 (`print` to the log as a
  warning) and LUA-08 (the raw functions) on 2026-11-28.
- W1-C, the runner (`workflow/runner.hpp`; core's process runner extended: a session of its own,
  waiting for every process of the group, no inherited descriptors): WG-02 (run), WG-13, WG-16,
  WR-01 ... WR-06.
- CI: the regenerate job's limit is 150 min (the same generators took 60 and 101 min on two runners).

## Wave 2: done (CI green at 8419721, run 46237783770)

Every step type of MDATK 0.0.4.1 is a bundled Lua generator matching MDATK's recorded cases byte for
byte under two Lua hash seeds, every written script passes `bash -n`:
- W2-A Amber (`amber-build`, `amber-restraints`, `amber-md`, `secstruct.lua`, `amber_common.lua`, the
  restraints core in C++): WG-01, WG-04 ... WG-06, WG-10, WG-11 (D13), WG-22, D9, AM-01 ... AM-03.
- W2-B GROMACS and VMD: WG-01, WG-09, WG-21, GV-01, GV-02 (MDATK 0.0.10's chain qualifiers).
- W2-C modelling (FARFAR2, SimRNA, RNAMake, the structure builder): WG-07 ... WG-10, WG-18 ... WG-20,
  D6, MO-01 ... MO-03.
- W2-D refinement and planning (restraint dictionaries, Phenix / Coot, note, input file, analysis):
  D3, RF-01 ... RF-06 (RF-06: the analysis step is labelled "MDBridge analysis").
- W2-E the `workflow` commands (`src/app/commands/workflow_commands.cpp`: tools, check, write, run,
  generate, template, restraints; `run` through the runner with the shell environment `Automatic`,
  Ctrl-C, the per-operation limits, D6's program, PubChem through the program's transport): every
  workflow case of `cli_parity.py` passes (no longer pending); WC-01 ... WC-05 (WC-03 follows MDATK
  0.1.2's `edit_workflow`, WC-04 the owner's `TOP=` decision).

## Decided along the way

- NBfix19's source (2026-11-28): Mlýnský, Kührová, Bussi, Otyepka, Šponer & Banáš, J. Chem. Theory
  Comput. 22, 9154-9166 (2026), doi:10.1021/acs.jctc.6c00924, Supporting Information p. 2 (MDATK's
  numbers exactly); not the 2019 article's own NBfix set. W2-A cites it and checks the masks with an
  own CP frcmod (`data/sources/nbfix/README.md`).
- 0BPh: confirmed by Table S1 of the Supporting Information of Mlýnský et al. 2023.
- WG-22 (2026-11-28): with TIP4P-D water (and so with the DESRES force field) AmberTools loads the
  CHARMM22 ions (Beglov & Roux 1994), which MDATK cites as Joung-Cheatham / Li-Merz.
- W1-A's and W1-C's questions, settled as recommended: the "not available" message of a step type
  without a generator; `mdatk workflow tools` in a message becomes `mdbridge workflow tools` (W2-E);
  the recorded cases keep each step's ports; `workflow run` exits 1 also for steps left out because
  they read from a step with errors outside the selection (WR-01); a run waits for programs a script
  left running (WG-16); `workflow run` reads the shell set-up without a terminal as MDATK 0.0.14
  (W2-E; the parity harness turns it off); the scripts get the user's own `QT_QPA_PLATFORM` (W3-A).
- The summary line for an AppImage (D6), settled in W2-C: ``MDBridge: `<path>`, the AppImage that
  wrote the plan (MDBRIDGE in the scripts overrides it)``.
- The `mdatk` step type's label becomes "MDBridge analysis" (owner, 2026-11-28: "the label should
  become “MDBridge analysis”"); its key stays `mdatk`, so saved projects keep loading.
- The workflow commands' JSON keeps MDATK 0.0.4.1's escaped non-ASCII characters, not 0.1.2's
  `ensure_ascii=False` (owner, 2026-11-29: "Keeping the 0.0.4.1 handling of non-ASCII characters is
  fine for now."). WC-04 follows the W2-E plan's rule: `TOP=` differs from MDATK's `TOP="..."` only
  for a topology path with `$`, `"`, a backtick or `\`.
- MO-04 (2026-11-29, found by CI on Windows): FARFAR2, SimRNA and the refinement checks take a
  drive-letter path (`D:/...`, as the plan writes absolute paths on Windows) as absolute.

## Wave 3: started (2026-11-29)

Owner decisions of 2026-11-29 (`docs/specs/m7-plan.md` section 7, "Wave 3 decisions"): RNAdo as one
program with launchers (`rnado-gui.exe` on Windows); a redrawn logo (W3-F); the output log panel in
W3-A; the PDB clean-up and the builder in RNAdo only, and after parity RNAdo becomes the main window
with the analysis window a minor module ("We can do this after parity."); W3-A ... W3-D in parallel
against the extended host interface (`src/app/gui/tools/host.hpp`: jobs, withoutEdit, runScripts,
stopScripts, useForAnalysis, openWizard).

Merged (wave-3 integration, 2026-11-29; CI green at 561f539): W3-A RNAdo (RN-01 ... RN-10: `mdbridge rnado`, AppImage
launchers, `rnado-gui.exe`, the window, the bounded output log, the host, co-editing with the analysis
window, the PDB clean-up and builder in RNAdo only), W3-B the planner (PL-01 ... PL-11), W3-C the script
wizard (WZ-01 ... WZ-10), W3-D user step types with one registry per open project and the
outside-paths prompt (US-01 ... US-05; security finding 9 closed). RNAdo hosts the planner and the
wizards and loads the open project's own step types (RN-10). The owner's later answers of 2026-11-29
(plan section 7, items 6-10) settled the rest: logo concept B (the vortex); a project counts as opened
from another place when the absolute path of its project file changes (replacing W3-D's provisional
"not in the recent list"); "directory" instead of "folder" in every text, the keys `[workflow]
user_step_dirs` and `[user_steps] dirs` (W3-D's provisional `user_step_folders` / `folders`), and
`step_dirs` / `dir_tag` written with MDATK's `step_folders` / `folder_tag` read as aliases.
W3-E (documentation, 2026-11-29): every milestone-7 entry of `docs/DIFFERENCES.md` checked against the
code and its tests (the id index now lists WG, WP, LUA, RNA, WR, AM, MO, RF, GV, WC, US and TERM),
WG-12 and WG-17 recorded, `docs/ARCHITECTURE.md`, `README.md`, `docs/BUILDING.md`, `LICENSING.md`,
`THIRD_PARTY_NOTICES.md`, `data/sources/ATTRIBUTION.md` and `docs/user-steps.md` brought up to date, and
"directory" used throughout `docs/`.

## Module map

- `src/workflow` (`mdbridge_workflow`, no Qt): `plan.hpp` (resolve, write, master, summary, templates,
  graph edits, stamps), `context.hpp` (step context, port values), `runner.hpp` (`selectRun`,
  `runJobs`), `rna.hpp`, `restraints.hpp`, `tables.inc` (from `data/sources`), `helpers/` (the six
  helper texts, D4), `outside_paths.hpp` (US-04).
- `src/workflow/lua`: the vendored Lua (`mdbridge_lua`, `third_party/lua`), the host
  (`mdbridge_lua_host`: sandbox, budgets, `Value` conversion), the API (`mdbridge_lua_api`: `api.hpp`,
  `step.hpp`), the lint (`mdbridge_lua_lint`), the 16 bundled step types (`steps/*.lua`), the user
  step types (`user_steps.hpp`: `ProjectSteps`, `loadProjectSteps`).
- `src/app/commands/workflow_commands.cpp`: `workflow tools / check / write / run / generate /
  template / restraints` (also as `mdbridge rnado ACTION`).
- `src/app/rnado`: RNAdo (`rnado_window`, `rnado_host`, `log_panel`, `co_editing`, `launch`,
  `plan_jobs`, `rnado_app`).
- `src/app/gui/tools`: the host interface `host.hpp` and the PDB clean-up and structure builder
  windows; `src/app/gui/workflow/planner` (`PlannerWidget`), `wizard` (`WizardWindow`),
  `user_steps` (the *User step types* page, the outside-paths prompt).

How they fit: the planner, the wizard and the tool windows know only `tools::Host`; RNAdo implements
it, and `Host::stepTypes()` is the open project's registry (one `ProjectSteps` per open project,
dropped when it closes); RNAdo saves only the plan (`core::editProjectWorkflow`, under the file's lock)
and the analysis window merges what it saved (co-editing, RN-05). `docs/ARCHITECTURE.md` ("Modules")
has the same in prose.

## Open (milestone 7)

- **WG-17**: the warning about a Windows path in a script for Linux / WSL is not implemented (no code,
  no test; DIFFERENCES WG-17).
- **W3-F, the RNAdo art**: concept B chosen; the logo, icon and wordmark are being finalised (the
  committed icons are placeholders until then), with their licence lines (the IBM Plex Sans outlines:
  a placeholder line in `LICENSING.md` and `THIRD_PARTY_NOTICES.md`).
- **The terminology sweep** (TERM-01, TERM-02; DIFFERENCES has placeholders): "directory" in the
  program's texts, the keys `user_step_dirs`, `[user_steps] dirs`, `step_dirs`, `dir_tag` with their
  aliases, and the owner's rule for a project opened from another place (US-04). The documentation
  already describes the result.
- **WZ-06** (a later MDATK's settings kept by the wizard) has no test of its own.
- Not planned for milestone 7 but named by the plan: the optional CI job that runs the `amber`
  template with AmberTools from conda-forge (plan risk 3) does not exist; the scripts are compared as
  text, `bash -n` checked and run with stand-in programs.

## The Lua sandbox: reviewed and hardened (merged at 4b4b934)

An independent review (user steps shipped with a project run inside MDBridge, D8) found that a step
could write and read any file (its file names and `ctx.existing_path` were unchecked), run unbounded
in C library calls, allocate beyond the memory cap in C++, and more. Fixed: LUA-10 ... LUA-20 (time and
memory budgets over C and C++ work, a wall-clock limit and a per-plan limit with cancel, read-only
views and pcall, PubChem only when the step's setting asks, control characters escaped, determinism)
and WP-04 / WP-05 (generated file names stay in the step directory; plan writes refuse symbolic links).
Each attack has a test. Left for W3-D then, done since: one step-type registry per project (no
cross-project name takeover; US-01). The limits were confirmed by the owner on 2026-11-29 (LUA-21's
note in DIFFERENCES).
