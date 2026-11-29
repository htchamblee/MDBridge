# Milestone 7: status (2026-11-29)

Milestone 7 (the `workflow` module: MDATK's Project Planner, step generators, runner and `workflow`
commands) is in progress: waves 0, 1 and 2 are done (CI green at 8419721, run 46237783770), wave 3 is being built.

Plan: `docs/specs/m7-plan.md`; owner decisions D1-D14 decided 2026-11-28 (section 7): D1-D7 and
D9-D14 as recommended, D8 changed by the owner (user `.lua` steps are also read from the project's
own `steps/` folder and from folders listed in the project, not only from the user's config folder).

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

Merged (wave-3 integration, 2026-11-29): W3-A RNAdo (RN-01 ... RN-10: `mdbridge rnado`, AppImage
launchers, `rnado-gui.exe`, the window, the bounded output log, the host, co-editing with the analysis
window, the PDB clean-up and builder in RNAdo only), W3-B the planner (PL-01 ... PL-11), W3-C the script
wizard (WZ-01 ... WZ-10), W3-D user step types with one registry per open project and the
outside-paths prompt (US-01 ... US-05; security finding 9 closed). RNAdo hosts the planner and the
wizards and loads the open project's own step types. Open: the RNAdo art (W3-F; the owner chooses a
concept; placeholder icons until then), W3-D's two provisional choices (a project counts as opened from
another place when it is not in the recent list; the key `[workflow] user_step_folders`), W3-E docs.

## The Lua sandbox: reviewed and hardened (merged at 4b4b934)

An independent review (user steps shipped with a project run inside MDBridge, D8) found that a step
could write and read any file (its file names and `ctx.existing_path` were unchecked), run unbounded
in C library calls, allocate beyond the memory cap in C++, and more. Fixed: LUA-10 ... LUA-20 (time and
memory budgets over C and C++ work, a wall-clock limit and a per-plan limit with cancel, read-only
views and pcall, PubChem only when the step's setting asks, control characters escaped, determinism)
and WP-04 / WP-05 (generated file names stay in the step folder; plan writes refuse symbolic links).
Each attack has a test. Left for W3-D: one step-type registry per project (no cross-project name
takeover); open owner questions below.
