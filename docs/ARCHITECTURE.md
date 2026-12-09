# MDBridge: C++ architecture plan

Status: agreed plan; milestones 1 (skeleton), 2 (`core` + `io`, with the commands `init`, `info`,
`export-pdb` and `density info`), 3 (`analysis`: the ten analyses, `analyze` and `list`, the
cache, the frame-parallel runner), 4 (`render`: figures, charts, the structure view with the
software and Vulkan renderers, MP4 video with bundled LGPL FFmpeg, the commands `render`, `charts`
and `preview`) and 5 (`app`: MDATK's analysis window in Qt Widgets with its six pages, the canvas
layout editor whose structure panel is the 3D view, jobs, undo, recovery copies, and the commands
`demo`, `clean` and `citations`) are done. Milestone 6 (`chem`) is done (`docs/specs/m6-status.md`):
PDB hygiene, annotation, restraint dictionaries and SMILES, the Watson-Crick helix builder, mutations,
the other pairings and triplexes of the helix builder (fitted, from 4JRD and RNA triple helices),
the density fit, the `numerics` library, the commands `pdb`, `build`, `dict` and `density fit` /
`simulate`, the density fit in the window and the PDB clean-up and structure builder windows.
Milestone 7 (`workflow`) is complete (`docs/specs/m7-status.md` lists the small items left open): every step
type of MDATK 0.0.4.1 as a bundled Lua generator matching MDATK's recorded cases byte for byte, the
plan engine, the runner and the `workflow` commands, user step types, and RNAdo, the second program
with the Project Planner, the script wizard, the PDB clean-up and the structure builder
(`docs/specs/m7-plan.md`). Milestone 8 is planned (`docs/specs/m8-plan.md`). The C++ successor of MDATK is named
**MDBridge** and lives in its own repository (`htchamblee/MDBridge`). MDATK v0.0.4.1 is the parity
reference; MDATK itself is still developed (0.1.2 at the time of writing), and MDBridge follows later
MDATK's designs where they fix 0.0.4.x issues (`CLAUDE.md`).

## Why

MDBridge must never ask a user to manage a language runtime. A chemist who only uses email should
download one file, start it, and work. Python cannot promise that (virtual environments, conda,
minor releases that break compatibility), and the roadmap (real-time Vulkan rendering of systems
with millions of atoms) needs native performance.

## Delivery

| Platform | Binary | Build from source |
|---|---|---|
| Linux | AppImage (one file, no install, no admin rights) | CMake, dependencies fetched at configure time |
| Windows | installer (.exe) | CMake, same |

macOS is not supported. Graphics: Vulkan 1.3 is required for the full 3D view; a simpler
software rasterizer is the fallback (machines without Vulkan 1.3: older GPUs, virtual machines,
remote desktops), with fewer representations and effects but the same panels and videos.
Standard: C++20; minimum compilers GCC 11 (RHEL 9) and MSVC 2022 (Windows; no MSYS2). Build: CMake; dependencies fetched (FetchContent / vcpkg manifest) so
a source build does not pollute the system.

## Toolkit and libraries

- GUI: Qt 6 (Widgets for the sidebar, wizard and planner; a Vulkan window for the 3D view;
  charts drawn with MDBridge's own QPainter code, replacing Matplotlib (Qt Charts, Qt Graphs and
  QCustomPlot are GPL in their open-source editions and are not used))
- Trajectories and topologies: own readers and writers (parm7, PDB, GRO, DCD, XTC/TRR, AMBER NetCDF
  and ASCII, MRC/CCP4, mmCIF), matched to what MDAnalysis reads; chemfiles was dropped in
  milestone 2 because it reads these formats differently and parity needs MDAnalysis' behaviour
- Linear algebra: Eigen; neighbour search: own cell list / nanoflann. So far neither is used: the
  3 x 3 and k x 3 SVDs (`core/linalg.hpp`), the analyses' cell grid and the pair search of
  `numerics` are MDBridge's own
- Numerics: what MDATK takes from SciPy, ported with SciPy's notice (ndimage filters and
  interpolation, Powell / Brent, `least_squares` TRF with LSMR) or vendored unmodified (SciPy's FFT,
  ducc0, `third_party/ducc0`), so results follow SciPy's (milestone 6, owner decisions D3, D4)
- Video: FFmpeg libraries, own LGPL-only build (no x264); AV1 (SVT-AV1) in MP4 by default, FFmpeg's
  `mpeg4` as the fallback (milestone 4, owner decision D1)
- Scripting: Lua 5.4.9, vendored unmodified (`third_party/lua`) and compiled as C++, for the step
  generators of the planner and the script wizard, in a sandbox (no `io`, `os`, `package`,
  `debug`; time and memory budgets) that also runs the step types users and projects add
  (milestone 7, owner decisions D1 and D8)
- Interim only: an embedded, private Python interpreter inside the bundle for pieces not yet
  ported (never visible to the user, never installed on the system), with permissively
  licensed packages only. Not needed so far: milestones 1-6 ported everything they cover, and no
  build bundles Python (`docs/specs/m7-plan.md` 4.6)

Dependency rule: every bundled dependency is permissive (MIT, BSD, Apache, zlib, Boost, ...)
or LGPL, so the licence chosen after legal review (see `LICENSING.md`) is not constrained.
No GPL code is bundled or copied: Barnaba (GPL) is replaced by MDBridge's own base-pair
annotation, and the FFmpeg build is LGPL-only. MDATK's own Python code (same copyright holder)
may be ported freely.

## Modules

Each module is a library with a C++ API; only `app` depends on Qt widgets.

| Module | Contents | Depends on |
|---|---|---|
| `core` | data model (topology, coordinates, selections, residue groups), `.mdatk.toml` project file, step log, citations, settings | - |
| `io` | trajectory/topology readers, NetCDF/parm7, PDB read/write, MRC/CCP4 maps, mmCIF dictionaries | core |
| `numerics` | the SciPy pieces MDATK uses, ported (ndimage filters and interpolation, Powell / Brent, `least_squares` TRF with LSMR, `cKDTree.query_pairs`) or vendored (SciPy's ducc0 FFT, `third_party/ducc0`), and `density_centroid` | core, io |
| `chem` | PDB hygiene (L-RNA detection, naming schemes, chains, renumbering), base pairs, dot-bracket, annotation, helix builder, mutations, dictionary renaming, the rigid-body density fit | core, io, numerics |
| `analysis` | RMSD, contacts, H-bonds, Mg/O-Mg-O, stacking, energy, trace/proximity; parallel over frames; result cache | core, io, chem |
| `render` | Vulkan scene (trace, cartoon, licorice, surfaces, density shadow), panels and charts, video encoding; usable headless for batch videos | core, io, analysis, chem, numerics |
| `workflow` | `src/workflow` (target `mdbridge_workflow`, no Qt): the plan engine (`plan.hpp`: resolution, writing, master script, summary, templates, graph edits, stamps; `context.hpp`: the step context and port values), the runner (`runner.hpp`), `rna.hpp`, `restraints.hpp`, the tables of `data/sources` (`tables.inc`), the six helper texts (`helpers/`), the paths outside the project directory (`outside_paths.hpp`), cluster mode (`cluster.hpp`) and the cluster profiles shared with MDATK (`clusters.hpp`: `<config>/mdatk/clusters.toml`, run speeds, wall-time estimates). `src/workflow/lua`: the Lua host (`mdbridge_lua_host`: the sandboxed state, limits, `Value` <-> Lua, the determinism lint `mdbridge_lua_lint`) on the vendored Lua (`mdbridge_lua`, `third_party/lua`), the API of the generators (`mdbridge_lua_api`: `api.hpp`, `step.hpp`'s `LuaStep`), the 16 bundled step types (`steps/*.lua`, compiled in) and the user step types (`user_steps.hpp`: `ProjectSteps`, one registry of step types per open project) | core (the Lua API also chem) |
| `app` | Qt GUI and the CLI: thin front ends over the same libraries. `rnado`: RNAdo, the workflow planner and since milestone 9 the main window (`mdbridge gui`, `mdbridge rnado`, `mdbridge-gui.exe` on Windows: window, output log panel, co-editing with other programs, its host and the analysis window's shell); `gui`: the analysis window, RNAdo's module in the same process on its document (`gui/analysis_shell.hpp`), or alone (`mdbridge gui --analysis`); `gui/tools`: the host interface (`tools/host.hpp`) and the PDB clean-up and structure builder windows; `gui/workflow/planner` (the Project Planner widget), `gui/workflow/wizard` (the script wizard), `gui/workflow/user_steps` (the *User step types* page, the prompt about paths outside the project directory); `gui/settings`: the Settings window (milestone 9 D16; pages: Clusters, the cluster profiles); `commands`: the command line, with the `workflow` commands | all |

The workflow GUI parts know their window only through `tools::Host` (MDATK 0.1.2's `gui/host.py`):
the project document (every plan edit is an edit of it, so undo and the modified marker cover it), the
step log, messages and questions (a `Prompter` that tests answer), Save, background jobs with Cancel,
script runs (`runScripts` / `stopScripts` through `workflow::runJobs`), *Use for analysis*, the wizard,
and the open project's step types (`Host::stepTypes()`). RNAdo implements it (`rnado/rnado_host.hpp`)
and puts the planner in its central area, the wizards and the tool windows above it; tests host the
same widgets with stand-ins (owner decision D7; wave-3 decision 4). Since milestone 9 (wave R, owner
decision D5) RNAdo is the main window and the analysis window its module: opened from RNAdo
(*Analysis…*, *Analyse…* on a step's trajectory through `Host::useForAnalysis`, a project of analysis
settings only), it edits RNAdo's document and leaves the program's parts to RNAdo through
`AnalysisShell` (`gui/analysis_shell.hpp`: Open, New, Save, the project log, citations, About, the
log, the questions). When a project opens, RNAdo loads its user steps
(`workflow::lua::loadProjectSteps`: the project's `steps/`, the directories it lists, the settings'
directories, the user directory) into a registry of its own that starts from the program's built-in
generators; plans of that project resolve against it, and closing the project drops it. Another
program (MDATK's analysis window, a second MDBridge) can have the same project file open: RNAdo saves
only `[workflow]` while the analysis settings have no unsaved change here, re-reading the file under
its lock first and taking the analysis settings the other program saved (`core::editProjectWorkflow`),
and the whole project otherwise, asking before it replaces settings saved meanwhile; the analysis
window alone saves the plan it finds in the file, and each program notices the other's saves
(`docs/DIFFERENCES.md` RN-05, MW-04). The `workflow` commands use the same engine, runner and registry.

Analyses run in one pass over the frames, frame-parallel (`runAnalyses`, `analysis.hpp`): one
thread reads the trajectory in order, worker threads run each analysis' per-frame step, and
results go to per-frame slots, so they are byte-identical for any thread count; first-frame steps
(rmsd reference, hbonds hydrogen guess, trace / atoms alignment reference and links) run in a
sequential `prepare` on the first frame. Threads: `RunOptions::threads` (`Pipeline::setThreads`),
else the environment variable `MDBRIDGE_THREADS` (a positive integer; `1` is the sequential run),
else the hardware concurrency capped at 16.

PDB hygiene stays in C++ (it shares chirality and base logic with the builder and analyses);
Lua generators call it rather than reimplement it, through `chem/generator_api.hpp` (value-in /
value-out functions with MDATK's messages, milestone 6).

External programs (cpptraj, Amber, GROMACS, Rosetta, SimRNA, RNAMake, Phenix, Coot, acedrg,
eLBOW, VMD) stay external: they are validated, published tools that keep users' work
publishable. MDBridge writes and (on request) runs their scripts.

## Compatibility

- MDATK's `.mdatk.toml` project files open in MDBridge, and the CLI commands keep their names
  and options. One key is renamed (owner decision of 2026-11-29, `docs/specs/m7-plan.md` section 7
  item 10): MDBridge reads `[workflow] step_folders` (and a later MDATK's node key `folder_tag`) as
  aliases of `step_dirs` (`dir_tag`) and writes the new names; until MDATK makes the same change,
  MDATK 0.0.4.1 ignores `step_dirs` in a project MDBridge saved (DIFFERENCES TERM-02). Files of a later MDATK (0.1.x) open too: keys MDBridge does not know, in any table,
  are kept and saved back unchanged, with one warning (owner decision D9 of milestone 5;
  `docs/DIFFERENCES.md` PRJ-09).
- The analysis cache is not compatible (recomputed).
- Generated scripts must match the Python generators' output for the same settings.
- Paths stored in project files: relative ones resolve against the project file's directory. On
  Linux this is exactly MDATK's Python (posixpath; CI compares). MDATK 0.0.4.1 also has a
  Windows build (a beta: `packaging/windows`, MSYS2's Python bundled with PyInstaller), where these
  paths follow Python's `ntpath` (`expanduser`, `isabs`, `normpath(join(folder, path))`), which CI
  cannot run and which leaves absolute paths unnormalised and writes `\`. MDBridge sets its own
  Windows rules there (`src/core/include/mdbridge/core/ntpath.hpp`, pure string functions tested on
  every platform); they point at the same file as Python 3.13's `ntpath` except for drive-relative
  paths on another drive (`docs/DIFFERENCES.md`, "Windows paths", lists every difference):
  - `/` and `\` both separate.
  - Absolute: drive paths (`C:\x`, `C:/x`), UNC paths (`\\server\share\x`, `//server/share/x`) and
    root-relative paths (`\x`, `/x`), which take the drive of the project's directory.
  - Drive-relative `C:x`: against the project's directory when that is on drive C (the letter's case
    ignored), otherwise against `C:/`.
  - `~` and `~\x` expand to `%USERPROFILE%` (else `%HOMEDRIVE%%HOMEPATH%`), and `~user` as Python's
    ntpath guesses it (a sibling of the profile directory when that is named `%USERNAME%`).
  - Resolved paths, absolute ones included, are normalised and written in generic form: `/`
    separators, no `.` or `..` (never above the drive or UNC root), drive letter as written
    (`C:\data\..\a.pdb` becomes `C:/a.pdb`). The project's directory is in the same form
    (`C:/projects/p`), and so are the default output directories against the current directory.
  - Device paths (`\\?\C:\x`, `\\.\pipe\x`) are kept exactly as written.
  - Stored text is compared case-sensitively; nothing is case-folded (MDATK 0.0.4.1 never calls
    `normcase` either; only the "same drive?" test of a drive-relative path ignores case, as
    `ntpath.join` does).

## Migration order (speed first)

1. Skeleton: CMake, Qt 6 + Vulkan window, AppImage and Windows installer in CI; opens an existing
   `.mdatk.toml`. Proves the delivery promise before any science moves.
2. `core` + `io`: project file, trajectory and topology reading, PDB/maps.
3. `analysis`: all analyses, compared against Python on the test trajectories.
4. `render`: Vulkan structure view and representations; Qt charts (retires Matplotlib);
   video encoding.
5. `app`: GUI pages, canvas layout editor, CLI.
6. `chem`: hygiene, base pairs, annotation, builder, dictionaries.
7. `workflow`: Lua generators for every step type, planner, wizard, runner.
8. MDBridge's own code in the scripts and parity verified: the Python helper texts the preparation
   scripts carry become `mdbridge` subcommands where MDBridge can do their work (MDBridge itself
   bundles no Python); every MDATK v0.0.4.1 test has its counterpart (`docs/specs/m8-plan.md`).
9. After parity: the features of the latest MDATK, RNAdo as the main window
   (`docs/specs/m9-plan.md`).

## Definition of done (per module)

A module is done when it reproduces MDATK v0.0.4.1 on the existing test trajectories, PDB files
and workflows: the same numbers within floating-point tolerance, the same generated files
byte for byte (except time stamps), and the same project files. Images and videos cannot match
Matplotlib's or an encoder's bytes: for them "the same" means the same contents (owner decision D10
of milestone 4: the data, colours, ticks, labels and legends a figure shows, its layout within a
tolerance, a video's metadata; `docs/specs/m4-plan.md` section 3), with no golden reference images.
The Python test suite is the specification; each Python test gets a C++ (or CLI-level) counterpart.

Parity is the floor, not the goal: MDBridge is meant to surpass MDATK. Where MDATK (or MDAnalysis,
whose behaviour it inherits) has a bug, a crash, a misleading message or a numerically fragile
result, MDBridge fixes it instead of reproducing it. Each such fix is a deliberate difference: it
is listed in `docs/DIFFERENCES.md` with the reason, and the parity tests check MDBridge's improved
behaviour there (the expected data is adjusted on the test side, as for the independent data tables,
`tests/parity/independent_tables.py`). Behaviour that is merely a convention (output formats, file
names, orders users rely on, option names) stays as MDATK has it.

## Repository and parity checks

Own repository, `htchamblee/MDBridge`, with its own licence, releases, CI and issues (MDATK
stays GPLv3; MDBridge's licence follows the legal review, all rights reserved until then).
Parity is checked by comparing outputs: MDBridge's CI checks out `htchamblee/MDATK` at the
frozen tag `v0.0.4.1`, runs both on the same inputs and compares numbers (floating-point
tolerance), generated scripts and files (byte for byte except time stamps) and project files.
Shared test inputs are copied into MDBridge or read from that checkout; the user's private
research structures are never committed to either repository.
