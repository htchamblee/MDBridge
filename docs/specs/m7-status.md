# Milestone 7: status (2026-11-28)

Milestone 7 (the `workflow` module: MDATK's Project Planner, step generators, runner and `workflow`
commands) is in progress: waves 0 and 1 are done, wave 2 is being built.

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

## Wave 2: in progress (from 513481e)

W2-A Amber (`amber-build`, `amber-restraints`, `amber-md`; WG-01, WG-04 ... WG-06, WG-11, WG-22, D9),
W2-B GROMACS and VMD (WG-09, WG-21), W2-C modelling (FARFAR2, SimRNA, RNAMake, the structure builder
with milestone 6's non-Watson-Crick pairings; WG-07 ... WG-10, WG-18 ... WG-20; D6) and W2-D
refinement and planning (restraint dictionaries, Phenix / Coot, note, input file, the analysis
step) run in parallel. W2-E (the `workflow` commands) starts when their generators land.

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

## Review in progress

An independent security review of the Lua sandbox (user steps shipped with a project run inside
MDBridge, D8): escapes, file access beyond a step's inputs, network, resource limits, and the
names of the files a step returns.
