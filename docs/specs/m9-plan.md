# Milestone 9 plan: the features of the latest MDATK (0.1.4.1), RNAdo as the main window

Goal: ARCHITECTURE "Migration order" item 9, the post-parity phase. The owner, 2026-12-08: "start on
milestone 9 and implementing the MDATK 0.1.4.1 features." Three parts:

1. **MDATK 0.1.0 ... 0.1.4.1 in MDBridge.** Every user-visible change of those releases (section 2)
   that MDBridge does not have yet, with the 0.0.5 ... 0.0.19 features they build on. The headline of
   0.1.4 is OpenMM (MD stages on the Amber topology, implicit solvent, AMOEBA, adding hydrogens); with
   it come the cluster job scripts of 0.1.0 (with per-program module lines since 0.1.4), the PDB
   hygiene step, and the Amber build's ions by concentration, GB radii and L names in the topology.
2. **Cluster jobs and cluster mode as one design** (section 3): MDATK's cluster profiles and job
   scripts (MD steps submitted to a batch queue) merged with MDBridge's cluster mode (D12 of
   milestone 8: preparation scripts that run where MDBridge is not installed).
3. **RNAdo as the main window** (section 4), with the analysis window a module of it.

References: MDATK v0.0.4.1 (9875bb6, the parity reference; CLAUDE.md: "Tests keep v0.0.4.1 as the
reference"); MDATK 0.1.4.1 = upstream f346738 (tag `v0.1.4.1`, 2026-12-08), its `CHANGELOG.md` (line
numbers below are that file's) and code; MDBridge base 76fdcf0. What MDBridge already took from 0.1.x:
`docs/DIFFERENCES.md` (entries citing 0.1.0 ... 0.1.3), `docs/reports/2026-11-25-mdatk-0.1.1-fix-comparison.md`
(and its note on 0.1.2), `docs/specs/m7-plan.md` section 2 (the later-MDATK rows marked "later"),
`docs/specs/mdatk-0.1.3-audit.md`, `docs/specs/m8-status.md`.

Licensing: MDATK's code (the owner's) is ported freely, its Python helper texts included. Nothing in
0.1.x's new features wraps MDAnalysis; the one reader change (OpenMM's residue numbers, row 54) is
MDATK's own reader. ParmEd stays outside (convert keeps calling it; L names in the topology are a
section rewrite of MDATK's own, row 49). OpenMM is never bundled or linked: the helpers call it on the
run machine, as convert calls ParmEd; its MIT-licensed force-field files are read there, and its
LGPL platform sources are not read. Tinker's `water14.prm` lines that the AMOEBA helper embeds get a
provenance and licence check first (section 5.4). macOS is ignored throughout ("Nothing is on macOS",
the owner rule quoted in `docs/specs/mdatk-0.1.3-audit.md`).

---------------------------------------------------------------------------------------------------

## 1. Where things stand

- **v0.1 is waiting on CI.** Milestone 8 is done up to W2-A: helpers as subcommands (W0-B ... W1-A),
  cluster mode (W1-D), the md-tools checks (W1-B, still never run on CI), deployment docs (W1-C), the
  MDATK 0.1.3 ports and the texts fixed before v0.1 (`m8-status.md`). The project version is 0.1.0
  (`CMakeLists.txt:11`). W2-A (parity declared, the `v0.1` tag, the release job publishing the AppImage,
  zip and installer: D8 of milestone 8, the owner: "Call the first release after parity version 0.1")
  waits on the full CI run that is running now. Milestone 9 starts from the commit that run tags; this
  plan touches no code.
- **How far MDBridge already follows 0.1.x.** Almost all of 0.1.1, 0.1.2 and 0.1.3 (rows 56-67): the
  0.1.2 fixes were MDATK's answers to MDBridge's own bug report (89 of 106 items match MDBridge, 11 are
  better there, 6 were adopted from 0.1.2), the 0.1.1 Lennard-Jones table is MDBridge's own typed
  layer with MDATK's `lj_table` key, and 0.1.3's builder geometry and NBfix19 source are ported (CH-23 ...
  CH-26, AM-06). Of 0.1.0 MDBridge has the fixes of behaviour that 0.0.4.1 already had (M7's WG-01 ...
  WG-21, AP and PRJ items) but none of its new features. Of 0.1.4 it has nothing beyond a trajectory
  reader for DCD and XTC.
- **What 0.1.x builds on.** Most of 0.1.0 and 0.1.4 sits on 0.0.5 ... 0.0.19 features that milestone 7
  classed "later" (m7-plan section 2): the Amber MD step's unbundled production stage and waiting exit
  (0.0.13), previous runs, NAMD MDFF (0.0.8), DNA force fields (0.0.14), the topology check (0.0.5).
  Section 2.2 lists them.
- **Size of the gap.** `git diff --stat v0.1.2 v0.1.4.1` in MDATK: 118 files, +38 480 / -19 939 lines.
  The new 0.1.4 code is mostly `workflows/openmmstep.py` (1 734 lines), its run helper
  `workflows/scripts/openmm_md.py` (3 006), `hygiene.py` (1 330) with `workflows/hygienestep.py` (738),
  `workflows/cluster.py` (518) and `clusters.py` (494), and the helpers `amber_ions.py` (151),
  `lrna_labels.py` (205) and `topcheck.py` (415); its tests `test_openmm_*.py` (6 files, 3 610 lines),
  `test_cluster_*.py` (4, 1 042), `test_hygiene*.py` (3, 823), `test_amber_ions_labels.py` (518).
- **Tests.** MDATK 0.1.4.1's tests are the specification of the new features (ARCHITECTURE
  "Definition of done": each Python test gets a counterpart). The parity tests keep 0.0.4.1 for
  everything 0.0.4.1 has; features that 0.0.4.1 lacks need a second pinned reference (D2).
- **Program names.** MDATK 0.1.4.1 still writes `folder_tag` (`workflows/plan.py:114-120`), so TERM-02's
  aliases (`dir_tag` / `folder_tag`, `step_dirs`) stay.

## 2. Inventory

Status: **has** (MDBridge does it, as MDATK or better, with the evidence named), **partly**, **lacks**,
**n/a**. Size, for one agent: **S** a part of a package (under a day), **M** about one package, **L** a
large package, **XL** several packages. "Runs" says where the new code runs: **C++** (MDBridge;
`mdbridge` subcommands where a script needs it), **Lua** (step generators), **Py** (a Python helper
text that runs on the run machine because it needs OpenMM's Python API or runs where the MD engine
runs; section 2.3), **GUI**, **docs**.

### 2.1 MDATK 0.1.0 ... 0.1.4.1 (80 rows)

| # | Change (CHANGELOG lines) | MDBridge | Size | Depends on | Runs |
|---|---|---|---|---|---|
| | **0.1.4.1** | | | | |
| 1 | macOS build: GObject libraries (17-19) | n/a (macOS) | - | - | - |
| 2 | Release files only after the Linux and Windows builds and tests passed; macOS optional (20-22) | has: `release` job "only when every build and test passed" (ci.yml:882-884); no macOS | - | - | - |
| 3 | NAMD MDFF example project lists 0.1.4's options (23-24) | lacks: no NAMD MDFF step, no `examples/` | S | P3, 18, 38, 47, 49 | docs |
| | **0.1.4 OpenMM · MD stages** | | | | |
| 4 | New step type `openmm-md` (category OpenMM) on the Amber build's topology as built: OL3 + CP, NBfix19 / 0BPh and microMg / nanoMg pairs (CustomNonbondedForce), L-RNA types, 12-6-4, four-site water, HMR (32-35) | lacks: no OpenMM anywhere in `src/workflow` | XL | P14 (stage model), 14 | Lua + Py |
| 5 | Default stages, templates, values and checks as the Amber MD step's; L-BFGS, Langevin middle, MC barostat every 25 steps, PME at the same cutoff; positional restraints by Amber mask, DISANG flat-bottom restraints (36-41) | lacks | L | 4 | Lua + Py |
| 6 | The run helper (`openmm_md.py`): Amber masks, ASCII / NetCDF restarts, DCD frames, checkpoints and continuation, final state, rst7 with velocities and box, final and dry PDB, log of platform, device, speed (42-45) | lacks | L | 4 | Py |
| 7 | Platforms CUDA / OpenCL / CPU / Reference, precision, device index; Environment (module / conda); separate production script, segments, waiting exit, *Cluster job* section as in Amber MD (46-48) | lacks | M | 4, P14, P17, 68 | Lua + Py |
| 8 | Optional single-point check: OpenMM's energy terms against sander's when sander is found (48-49) | lacks | M | 6 | Py |
| 9 | Outputs topology, rst7, final PDB, DCD (new file kind `dcd`, taken by the analysis and VMD steps), dry PDB / topology / production trajectory by cpptraj (50-52) | partly: the kind `dcd`, taken by the analysis and VMD steps (A2, WG-39); the OpenMM step's outputs with E1 | S | 4 | Lua |
| 10 | Cluster profiles learn OpenMM GPU speeds by engine (older profiles read as pmemd.cuda); OpenMM CUDA / OpenCL jobs get a wall-time estimate (53-54) | partly: the speeds learnt by engine (`pmemd`, `openmm`, `openmm-amoeba`, `openmm-gb`, `openmm-amoeba-gk`, `namd`; older profiles read as pmemd.cuda) and the estimate per engine (C1: `workflow/clusters.hpp`, CL-01 ... CL-07); the OpenMM jobs with E1 / C2 | S | 4, 69, 70 | C++ |
| 11 | Environment example (Grace's module line); helper tested with OpenMM 8.3.1 and 8.6.1 (55-56) | lacks | S | 7 | Lua |
| 12 | Cites OpenMM 8 (Eastman et al. 2024) (57) | lacks | S | 4 | C++ (citation table) |
| | **0.1.4 MD stages: velocities and tempi** | | | | |
| 13 | Heat stage and templates *Velocities: New*, equilibration and production *Continue*, in Amber MD and OpenMM; mdin unchanged (60-62) | has for Amber MD (A2, WG-36); the OpenMM step's templates with E1 | S | - (OpenMM part: 4) | Lua |
| 14 | *tempi* greyed when the stage continues velocities unless ramped; options may require one of several conditions (`schema.ANY`) (63-64) | has (A2, WG-35, WG-36, LUA-22: `core::kAnyRequirement`, `mdb.ANY`) | M | - | C++ + GUI |
| | **0.1.4 Cluster profiles: module lines per program** | | | | |
| 15 | A module line per program family (Amber / AmberTools, OpenMM, GROMACS, NAMD); a job loads only its step's; planner warns about modules in the header and programs without a line (69-73) | partly: the module line per family in the profiles, the header's module lines found (C1: `Profile::moduleLines`, `headerModuleLines`, the Clusters page's *Modules* tab); the jobs that load them and the planner's warnings with C2 | M | 68, 69 | C++ + Lua |
| 16 | New profiles start with TAMU HPRC Grace's lines; header keeps `module purge` (74-76) | has (C1: `clusters::graceExample`, *New* on the Clusters page) | S | 15 | C++ |
| 17 | Cluster profiles window: header, modules, queues on tabs (77) | has (C1: the Settings window's Clusters page, its tabs *Job header*, *Modules*, *Queues*; CL-08) | M | 69 | GUI |
| 18 | NAMD MDFF steps write cluster jobs; NAMD speeds as engine `namd` from its logs; warning past the longest queue; *Learn from runs* reads `.log` (78-81) | partly: NAMD speeds as engine `namd` from its logs, *Learn from runs* and `cluster learn` read `.log` (C1); NAMD MDFF's jobs and the queue warning with P3 (wave G) | M | P3, 68-71 | C++ + Lua |
| | **0.1.4 OpenMM · add hydrogens** | | | | |
| 19 | New step type: missing hydrogens by `Modeller.addHydrogens` (amber14, pH, one CPU thread); names, chains, numbers, LINK kept; C5' / C2' hydrogens named by the sugar's hand; *Rebuild every hydrogen*; CH and template-less residues refused (85-90) | lacks | M | 6 | Lua + Py |
| | **0.1.4 OpenMM · AMOEBA** | | | | |
| 20 | AMOEBA system source: amoeba2018.xml with AMOEBA03 water or AMOEBA14 (Tinker's water14.prm, checked against Laury et al. Table 1) (94-96) | lacks | L | 4, 6 | Py |
| 21 | Setup from a PDB with every hydrogen, every MDATK naming scheme read under OpenMM's names and written back; refuses CH, D/L chimeras, 5'-phosphates, template-less residues (97-100) | lacks | M | 20, 19 | Py + Lua |
| 22 | L-RNA / L-DNA on the D templates; mirror-symmetry check of the L residues' parameters in setup and every run (101-104) | lacks | M | 20 | Py (review: 5.4) |
| 23 | Solvation (truncated octahedron default, cube, dodecahedron; 13 Å); every ion placed by replacing waters with one seed: Mg²⁺ with 2 Cl⁻, counter-ions, 0.1 M salt; *Na⁺ / K⁺ / Cl⁻ from other ions*, *Ion placement seed* (105-109) | lacks | M | 20 | Py |
| 24 | Mutual polarisation (1e-5 D), PME 7 Å / vdW 12 Å, no constraints, 1 fs, 2 fs with MTS; the step's stages leave `dt` empty for the system's time step (110-115) | lacks | M | 5, 20 | Py + Lua |
| 25 | Positional restraints by mask on the system PDB; DISANG restraints found by names in its comments (116-117) | lacks | S | 5, 20 | Py |
| 26 | Outputs System PDB, OpenMM state XML (new kind `state`), final PDB, DCD, dry PDB; every force's energy logged (118-119) | partly: the kind `state` (A2, WG-39); the outputs with E4 | S | 9, 20 | Lua + Py |
| 27 | OpenMM 8.0 and later; water placed with amber14's radii and ions by the helper, so the same box on every version (120-123) | lacks | S | 23 | Py |
| 28 | *Check the GPU against the CPU* (default on CUDA / OpenCL): every force's energy and the forces against the Reference platform, relative tolerance 1e-3 (124-126) | lacks | S | 20 | Py (review: 5.4) |
| 29 | Speeds of AMOEBA runs as engine `openmm-amoeba` (127) | has (C1: engine `openmm-amoeba` learnt and estimated apart; the AMOEBA step's job with E4) | S | 10 | C++ |
| 30 | Structure builder's port data say whether the PDB has hydrogens and 5'-phosphates (128) | has (A2, WG-40; `build`, `rna`, `dna`, `l_rna`, `l_dna` with P18) | S | - | Lua |
| 31 | Cites Shi 2013, Zhang 2018, Ren & Ponder 2003, Laury 2015 (129) | lacks | S | 20 | C++ |
| | **0.1.4 OpenMM · implicit solvent** | | | | |
| 32 | *Solvent* option (explicit / implicit); stages get *Ensemble: Auto* (NPT explicit, NVT implicit); hand-set NPT refused under implicit solvent (133-137) | lacks | S | 5 | Lua |
| 33 | Amber topology in generalized Born (GBn2 default, OBC2, OBC1, GBn, HCT) on a build with water `none`; saltcon 0.1 M as sander, dielectrics, optional ACE; RADIUS_SET against the model; L residues get GBn2's nucleic-acid parameters; pair terms beside GB; sander check with EGB (138-148) | lacks | L | 4, 8, 38 | Py + Lua |
| 34 | AMOEBA in generalized Kirkwood (amoeba2018_gk.xml, cavity term, WCA dispersion); mirror check covers both (149-152) | lacks | M | 20, 22 | Py |
| 35 | Engines `openmm-gb`, `openmm-amoeba-gk` (153-154) | has (C1: the engines `openmm-gb`, `openmm-amoeba-gk` and their labels; the steps that run them with E2, E4) | S | 10 | C++ |
| 36 | Cites HCT, OBC, GBn, GBn2, ACE, generalized Kirkwood papers by setting (155-157) | lacks | S | 33, 34 | C++ |
| 37 | OpenMM machine errors explained (PTX version, old driver, no GPU, full GPU, compiler) (159-163) | lacks | S | 6 | Py |
| | **0.1.4 Amber build** | | | | |
| 38 | *GB radii (PBRadii)* option written as `set default PBRadii` before loadpdb; the topology's data carry the set (166-167) | has (A2, WG-37) | S | - | Lua |
| 39 | AMOEBA *Salt* (Li⁺ ... Cs⁺ with F⁻ ... I⁻) and *Divalent ion* (Mg, Ca, Zn, Sr, Ba; Sr / Ba need OpenMM 8.4); masks and the System output carry the ions (171-175) | lacks | S | 23 | Py + Lua |
| 40 | *Trajectory format* DCD or XTC (OpenMM 8.1+); continuation cuts frames; kind `xtc` read by analysis, VMD, cpptraj (179-181) | partly: XTC is read (`src/io/gromacs.cpp`), kind `xtc` exists (gromacs.lua:115); the writer is the helper's | S | 6 | Py + Lua |
| | **0.1.4 PDB hygiene (new step type)** | | | | |
| 41 | `pdb-hygiene` step: *Prepare for* Auto from the connected steps' settings; several consumers get what all accept; conflicts and impossible values are errors naming them (185-189) | lacks | L | 42, 44 | Lua + C++ |
| 42 | Operations: model, alternate locations (occupancy rule), chains, waters / ions / ligands, modified nucleotides to their CCD parent (39 codes, PSU relabelled), CH, PDB v2 names, hydrogens (strip, keep, OpenMM), missing heavy atoms for each residue's hand, TER, 5'-phosphates, name schemes, records, LINK, CRYST1; a report residue by residue (190-195) | partly: `pdb clean` / `pdb prep` (chem::pdbtools, prep.cpp: first alternate location, waters, VRT / XXX, CH warning, phosphate-only residues), the name schemes, LINK records; lacks the CCD-parent table, the occupancy rule, missing heavy atoms, the report, OpenMM hydrogens | L | 19 (hydrogen branch) | C++ (`pdb hygiene`) + Py (hydrogens) |
| 43 | The planner scans an existing input and says what the script will do; port data describe the result (195-196) | lacks | M | 42 | C++ |
| 44 | `StepContext.consumers` (a step knows the steps its outputs feed); open wizards of the feeding steps re-check when settings change (198-199) | has (A2, WG-41, WZ-11, LUA-22) | M | - | C++ + Lua API + GUI |
| 45 | Phenix / Coot and the AMOEBA source name the hygiene step in their messages about unusable PDBs (201) | lacks | S | 41 | Lua |
| | **0.1.4 Amber build: ions, L names** | | | | |
| 46 | *Ions of the input* keep / remove; the planner counts the input's ions and warns when the build adds Mg²⁺ or salt on top, with the estimated concentration (204-209) | partly: the input's ions are kept (MDATK's default; WG-25's HG rule); no option, count or warning | M | - | Lua + C++ |
| 47 | Mg²⁺ and extra salt as concentrations (10 mM, 150 mM): a first tleap run saves the solvated box, a helper counts its waters N and writes `addIonsRand` lines, round(c × N / 55.4 M); *Count the input's Mg²⁺*; the build log lists them (210-215) | lacks | M | 46 | C++ (`amber ions`) + Lua; cluster mode: D7 |
| 48 | Water molarity 55.4 M (the *Extra salt pairs* tooltip said 55.5) (215-217) | has (A2, WG-38) | S | - | C++ (schema text) |
| 49 | *L names in the topology* (L-RNA; Automatic with own L-RNA files): RESIDUE_LABEL rewritten to LG5 / LC / LC3 (L-DNA LDA) after tleap and ParmEd, and on the dry topology before ambpdb in a two-pass build; stops when the PDB does not match (218-223) | lacks | M | W0-D's Amber layer (has), a parm7 section writer | C++ (`amber lrna-labels`) + Lua; cluster mode: D7 |
| 50 | The topology check reports the box's ions with concentrations, residues whose label disagrees with their sugar's hand, and whether waters and added ions add up (224-226) | lacks: no topology check (m7-plan: "later") | M | P1, 47, 49 | C++ (`amber topcheck`) |
| 51 | NAMD MDFF: no *L residues* needed for a topology with L names; suggests the build option when names and geometry disagree (227-228) | lacks | S | P3, 49 | Lua |
| 52 | Builds by numbers without the new options write the same scripts and inputs (229-230) | n/a (a convention MDBridge keeps: default plans stay byte-identical) | - | - | - |
| | **0.1.4 Large systems** | | | | |
| 53 | The OpenMM helper writes System, final and dry PDBs past 9 999 residues renumbered 1 ... 9 999 in chains after a TER; serials wrap, CONECT left out (233-237) | lacks | S | 6 | Py |
| 54 | MDATK's PDB reader reads OpenMM's hexadecimal residue numbers, hybrid-36 and the water tiles' ids; `pdb check` of earlier PDBs (237-238) | has (A2, RD-B14: both PDB readers, `io::pdbNumber`) | S | - | C++ |
| 55 | README: AMOEBA speed of a first GPU run and what to trade for speed (239-241) | lacks | S | 20 | docs |
| | **0.1.3** | | | | |
| 56 | Watson-Crick A-RNA from the crystal-derived unit (115) (247-261) | has (CH-26) | - | - | - |
| 57 | Hoogsteen duplexes and triplexes from RNA crystal structures (107, 109, 110) (263-274) | has, differently (CH-16 ... CH-20, mdatk-0.1.3-audit) | - | - | - |
| 58 | The builder cites its crystal structures (276-282) | has (CH-23, CH-26; resource id `pdb-triplexes` kept) | - | - | - |
| 59 | Refused builds, new warnings, CH (108, 111-114) (284-297) | has (CH-18 ... CH-25) | - | - | - |
| 60 | NBfix19's 2026 paper cited, `docs/NBFIX19.md` (299-311) | has (AM-06) | - | - | - |
| | **0.1.2** | | | | |
| 61 | Results that change: elements, RMSD, pair search, selections, energy, H-bonds, guessed bonds, validation, heatmaps, videos, density fit (319-348) | has (fix comparison note: 89 of 106 match, 11 better, 6 adopted; DIFFERENCES per entry) | - | - | - |
| 62 | Analysis window: open and save keep a project as it was (350-370) | has (AP-01 ... AP-20, PRJ items) | - | - | - |
| 63 | Readers and command line: errors that name the file (372-390) | has (RD / LD / CLI items) | - | - | - |
| 64 | Rendering, charts and the layout preview (392-406) | has (RN items) | - | - | - |
| 65 | PDB tools, builder, AppImage (408-416) | has (CH-01 ... CH-04, CH-09, CH-15; MDBridge's AppImage is its own) | - | - | - |
| 66 | By design: 023, 026, 061, 071 (418-425) | n/a | - | - | - |
| | **0.1.1** | | | | |
| 67 | A documented Lennard-Jones table for topologies without atom types (429-457) | has, differently (DIFFERENCES "Energy metadata `lj_table`", `docs/GENERIC_LJ.md`) | - | - | - |
| | **0.1.0** | | | | |
| 68 | *Cluster job* section of Amber MD and GROMACS (`cluster`, `job_header`, `job_scope`, `job_submit`): `<project>_<NN>_job_<stamp>.<ext>` running main, separate and main script; `<project>_00_submit_<stamp>.sh` with Slurm dependencies, long jobs as several in a row (465-475) | lacks | L | P14, 69 | Lua + C++ |
| 69 | Cluster profiles per user (`<config>/mdatk/clusters.toml`): header, GPU, queues, cushion, wall-time line, submit command, run speeds; RNAdo *Cluster profiles...* with *Duplicate*; `mdatk cluster list` (476-480) | has (C1: `workflow/clusters.hpp`, `<config>/mdatk/clusters.toml` shared with MDATK, unknown entries kept (CL-01), RNAdo *Settings…* / *Cluster profiles…* with *Duplicate* (D16, CL-08), `mdbridge cluster list`) | M | - | C++ + GUI |
| 70 | Estimated wall time from the three nearest earlier runs on the profile's GPU; `mdatk cluster learn` from pmemd.cuda `.out` files (480-485) | has (C1: `clusters::estimate`, MDATK's arithmetic; `mdbridge cluster learn` from pmemd.cuda, OpenMM and NAMD logs) | M | 69 | C++ |
| 71 | Job file written again when the main script waits; *Write cluster jobs* / `workflow jobs`; learning only from runs newer than `.started` (486-490) | lacks | M | 68, P14 | C++ + GUI |
| 72 | Conda lines skipped in a job (`MDATK_JOB=1`) unless *Conda in the separate script on a cluster too* (491-493) | partly: the separate script's `MDATK_LOCAL` and *Conda in the separate script on a cluster too* (P17, B1, WG-45); `MDATK_JOB` comes with the job files (C2) | S | P17 | Lua |
| 73 | Amber build *RNA force field: None* (no `leaprc.RNA.*`, nothing RNA-only; refused with RNA or NBfix19 / 0BPh) (494-499) | lacks: choices ol3cp ... shaw (step_types.inc:94-100) | S | P23 (a DNA force field to build anything) | Lua |
| 74 | Fixes: analyses (triclinic imaging, distance-only H-bonds, `dt_ps`, self contacts, CONECT of a ligand, caches, CHAMBER / CMAP) (501-523) | has (DIFFERENCES "Fixes adopted from MDATK 0.1.x", AN-04, the fix comparison) | - | - | - |
| 75 | Fixes: Amber, GROMACS and NAMD steps (524-545) | partly: WG-01, WG-04 ... WG-06, WG-10, WG-21 adopted; the NAMD, L-DNA title and single-residue L-DNA chain items wait for P3 / P23 | S | P3, P23 | Lua |
| 76 | Fixes: modelling steps (546-558) | has (WG-07 ... WG-09, WG-19, WG-20); the run-audit item waits for P9 | - | - | - |
| 77 | Fixes: ensembles, model check, PDB tools, builder (559-570) | partly: PDB tools and builder have them (CH-05, CH-06, CH-08); ensembles and model check wait for P8 / P10 | - | P8, P10 | - |
| 78 | Fixes: running plans, project files (572-580) | partly: WG-02, WG-16, PRJ-10 have them; deleting completed runs and the setup file's quoting wait for P6 / P25 | - | P6, P25 | - |
| 79 | Fixes: cluster jobs (580-585) | partly: the profiles' fixes (a queue limit such as 1.1 h, only the wall time leaving a resource list, the time step pmemd reports, a profiles file edited by hand) in C1; the submit script's with C2 | S | 68 | Lua + C++ |
| 80 | Fixes: RNAdo and the analysis window (587-605) | has (AP-11, AP-12, AP-15 and others; the profile-window items with C1: a typed cell or cushion stored, closing RNAdo saves, an unreadable file kept, small screens) | - | 69 | - |

**Counts:** has 28, partly 13, lacks 36, n/a 3 (after C1, rows 10, 15-18, 29, 35, 69, 70, 79; after B1, row 72: has 22,
partly 9, lacks 46; after A2: has 22, partly 8, lacks 47; before: has 15, partly 10, lacks 52). Every *lacks* row except 73 and the NAMD rows (3, 18, 51) is 0.1.4 or 0.1.0's
cluster jobs.

### 2.2 What 0.1.x builds on: 0.0.5 ... 0.0.19 (27 rows)

These are milestone 7's "later" rows, rechecked against MDBridge. The four rows first marked **audit**
(P11, P16, P20, P21) were checked in wave A1 (2026-12-08; by the code and the drift record,
`docs/specs/m9-drift.md`).

| # | Change (CHANGELOG lines) | MDBridge | Size | Needed by |
|---|---|---|---|---|
| P1 | *Check the final topology* (`topcheck.py`: neutral box, Mg²⁺ count and charge, pair terms) (0.0.5, 2222-2238) | lacks | M | 50 |
| P2 | Run a selection; independent steps at the same time; CPU / GPU budgets, stop buttons (0.0.6 2202-2209, 0.0.7 2188-2201, 0.0.12 1663-1708) | partly: selections run (runner.cpp:723); `parallel` / `cpu_cores` kept only (project_model.inc:556-559, PRJ-09) | L | - |
| P3 | NAMD MDFF on the Amber topology, template `amber-mdff` (0.0.8 2136-2158); every restraint a plan setting (0.0.15 713-738); helpers `namd_mdff.py`, `namd_energy.py` | lacks | XL | 3, 18, 51, 75 |
| P4 | Generated L-RNA library (`lrna_lib.py`) (0.0.8, 2159-2177) | partly: W0-D's OFF / parm layer was shaped for it (amber_off.hpp:4); no generator | M | - |
| P5 | L-RNA names before tleap (`lrna_names.py`) (0.0.10, 2047-2066) | partly: the planner check (M7 D9); no run-time check | S | - |
| P6 | Previous runs, separately run production (0.0.10 2067-2088); completed runs move aside (0.0.12 1633-1662) or are deleted (0.0.13 1263-1272) | partly: `adopted`, `supersede_runs` kept only | L | 78 |
| P7 | Custom scripts, `user-script` step (0.0.10 2111-2125, 0.0.13 1317-1326) | partly: Lua user step types (M7 W3-D), a different mechanism | M | - |
| P8 | Model checks (`model-check`, `pdb qc`), LINK records as bonds (0.0.12 1329-1401, 0.0.13 1149-1166) | lacks | L | 77 |
| P9 | Rosetta decoy table, validity filters, run audit, frames (`rosetta-audit`, `frame-check`) (0.0.12, 1402-1471) | lacks | L | 76 |
| P10 | Decoy ensembles, map-model scores, statistics, decoy interfaces (`register-census`, `ensemble-compare`, `map-model-score`, `body-hybrids`, `decoy-interface`) (0.0.12, 1472-1602) | lacks | XL | 77 |
| P11 | The full set of decoys on the FARFAR2 box (0.0.12, 1709-1734) | lacks: no collection ports or listed files, no *Every decoy (PDB)* / *Decoy table* outputs (FARFAR2's ports drift, m9-drift 2) | M | P8 ... P10 (the steps that take the set) |
| P12 | Script wizard: the commands a step runs (0.0.12, 1735-1751) | lacks | M | - |
| P13 | MDATK and RNAdo in the applications menu (`mdatk desktop`) (0.0.12, 1603-1632) | partly: the AppImage's desktop file and the Windows installer's entries; no `desktop install` | S | section 4 |
| P14 | Amber MD: per-stage dry trajectories, the production stage unbundled (`separate`, `export`, `dry` per stage), the waiting exit (0.0.13, 800-898) | has (B1: WG-42 ... WG-44, WG-46, WG-47; the waiting exit of 0.0.10 with it, GROMACS too) | L | 4, 7, 68, 71 |
| P15 | Folder tags, a record of the step folders, `workflow status` / `manifest` (0.0.13, 899-980) | partly: `dir_tag` / `step_dirs` read and written (TERM-02); no manifest or status | M | - |
| P16 | Output log of each step (0.0.13, 1243-1251) | partly: a run's output reaches RNAdo's log panel (log_panel.cpp) and the step log (`LogEntry.output`, runner.cpp:515-527); no `<script>.log` beside the script with start and closing lines | S | P6 |
| P17 | Separately run (cluster) scripts without conda (`MDATK_LOCAL`) (0.0.13, 1252-1262) | has (B1: WG-45) | S | 72 |
| P18 | B-form DNA helices, D/L chimeras, linked partner strands, L-DNA chain ends and junction dihedrals (0.0.13 1002-1044, 1069-1148; 0.0.17 656-664; 0.0.18 627-653; 0.0.19 609-624) | lacks (DIFFERENCES:3860-3861) | XL | - |
| P19 | DNA and L-DNA residue names; three-character names only (0.0.13 1045-1068, 0.0.17 665-675) | has (NA-01, CH-07) | - | - |
| P20 | PDB tools: LINK records follow the residues (0.0.13, 1167-1203) | partly: SEQRES three-character names (CH-07), the backbone-atom test for LA / LDA (mutate.cpp:163, secstruct.cpp:340); no `follow_links` (pdbtools.hpp:18 "without its LINK records"), no internal names at LINK-bonded ends, `--strip-5p` does not keep a LINKed phosphate | M | 42, P8, P18 |
| P21 | RNAdo window, running scripts, planner and dialogs (0.0.13 981-1001, 1273-1316) | partly: wrapping tool rows (forms::FlowLayout), *Close project* in both windows, selectable dialog text, conda found for scripts (runner.cpp); not found: *Select all* / *Clear selection* / *Write selected steps*, lasting check marks, moving a connection's end (drag modes Move / Connect / Pan), scrolling while dragging, new steps in the visible area (planner_widget.hpp:130), the run question listing every script (rnado_window.cpp:1074: 20) | M | section 4 |
| P22 | Cat-proof mode (0.0.14, 747-754) | partly: the setting is kept (settings.hpp `cat_proof`) | S | - |
| P23 | DNA force fields and a mirrored L-DNA library (0.0.14, 755-785) | lacks (no `dna_ff`) | M | 73, 75 |
| P24 | Planner: boxes keep apart, outlined connections (0.0.15, 688-697) | lacks | M | - |
| P25 | Missing programs reported before a step runs; setup file (0.0.15, 698-712) | lacks | M | 78 |
| P26 | RNAdo a program of its own, logo, scripts from the menu, both programs end with their windows (0.0.11 1928-1994, 0.0.12 1752-1773, 0.0.14 786-797) | has (M7 W3-A, the owner's logo, runner environment) | - | - |
| P27 | Helix restraints on DNA (0.0.16, 678-685); L-RNA Mg²⁺ pair twins, HO / O2 separation (0.0.5, 0.0.5.1, 2210-2238) | has (WG-23; M7 D9) | - | - |

**Counts:** has 5, partly 11, lacks 11 (after B1; after A1's audit: has 3, partly 12, lacks 12; before: partly 9,
lacks 11, audit 4).

### 2.3 Python on the run machine, C++ in MDBridge

The rule of milestone 8 (D1, D2, D11) applied to MDATK 0.1.4.1's 16 helper texts
(`workflows/scripts/`): a helper of a **preparation** step whose work MDBridge can do becomes an
`mdbridge` subcommand (cluster mode then runs it at write time or at a stop, section 3); a helper that
needs **OpenMM's Python API** or runs **where the MD engine runs** stays a Python text the plan writes,
ported byte for byte with MDBridge's fixes as WG items (as `convert.py` and `posre.py`).

| Helper (0.1.4.1) | Needs | Plan |
|---|---|---|
| `prep_pdb`, `cp_retype`, `tip4p2005`, `helix_dist` | stdlib | done (M8: `pdb prep`, `amber cp-lib`, `amber tip4p2005`, `workflow restraints`); 0.1.4's `prep.py` changes (ions of the input) go into `pdb prep` |
| `amber_ions` (row 47) | stdlib | **C++**: `amber ions` (counts the box's waters, writes the `addIonsRand` lines) |
| `lrna_labels` (row 49) | stdlib | **C++**: `amber lrna-labels` (RESIDUE_LABEL of a parm7, on W0-D's layer) |
| `topcheck` (P1, row 50) | stdlib | **C++**: `amber topcheck` (MDBridge's parm7 reader) |
| `lrna_lib`, `lrna_names` (P4, P5) | stdlib | **C++**: `amber lrna-lib`, `amber lrna-names` (when P4 / P5 are taken up) |
| hygiene (`mdatk.pdbtools` + `mdatk.hygiene`, rows 41-43) | stdlib | **C++**: `pdb hygiene`; its hydrogen branch calls the OpenMM helper (Py) |
| `openmm_md` (rows 4-40, 53) | OpenMM, NumPy | **Py**: stays. OpenMM's `app` layer (AmberPrmtopFile, ForceField XML, Modeller, PDBFile) exists only in Python; the run is on the GPU machine, in cluster mode on a cluster without MDBridge. A C++ runner against OpenMM's C++ API would re-implement the prmtop and XML parsers and would put MDBridge on the cluster |
| `namd_mdff`, `namd_energy` (P3) | stdlib | **Py** for now: they run beside NAMD; moving them would put MDBridge on the NAMD node or add a stop to every MDFF run (D6) |
| `amber2gmx` (ParmEd), `gmx_posre` | ParmEd | **Py** (M8 D2; D11's native converter is later) |
| `decoy_validity`, `silent_scores` (P9) | MDATK itself, stdlib | **C++** when P9 is taken up (`decoy_validity` imports MDATK's own model check) |

So after milestone 9 the Python a plan needs on its run machines is that of the MD engines: OpenMM's
(which must be importable anyway), ParmEd's for GROMACS, and NAMD MDFF's standard-library helpers.
The owner's direction for the long term (D11 of milestone 8: "Yes, we should eventually replace all
external helpers this way.") applies to the stdlib helpers here; OpenMM's helper is the engine's own
driver, which the owner may want to confirm (D6).

## 3. Cluster jobs and cluster mode: one design

MDATK 0.1.0 / 0.1.4 and MDBridge's cluster mode answer different questions:

- **MDATK's cluster jobs** (rows 68-72, 15-18): *how* a step's scripts are submitted to a batch queue.
  A profile per user and cluster (header, module lines per program family, GPU, queues, cushion,
  learnt speeds); a job file per MD step (Amber MD, GROMACS, OpenMM, NAMD MDFF) with an estimated wall
  time; one submit script with dependencies. MDATK assumes MDATK is where the plan is written and the
  scripts are self-contained (python3 helpers).
- **MDBridge's cluster mode** (D12, `docs/cluster-mode.md`): *where MDBridge's part runs* when the
  cluster has no MDBridge: at write time (A) or at a stop between cluster stages (D), with SHA-256
  checked tarballs and `workflow continue`.

They are orthogonal and combine as follows (proposed; D8, D9 for the open choices):

1. **Profiles** are MDATK's: the same `clusters.toml` (format, keys, location `<config>/mdatk/`, as
   MDBridge already shares `~/.config/mdatk/` for settings; D9), `mdbridge cluster list / learn`, the
   *Cluster profiles...* window in RNAdo. MDBridge keeps unknown keys (as for project files, 0.1.2's
   086). Module families: MDATK's four (amber, openmm, gromacs, namd).
2. **Job files** for the MD steps as MDATK writes them (byte-compared with 0.1.4.1), in either mode:
   MD steps never call MDBridge, so cluster mode does not change them.
3. **Stages as jobs** (MDBridge's addition, D8): in cluster mode a staged preparation step (amber-build,
   amber-restraints, ... `-stage<k>` scripts) gets a job file per cluster stage when the step names a
   profile: the profile's header, the module line of its program family (amber for the Amber steps), the
   longest queue's limit (no learnt speeds for tleap), MDATK's job body (`.started`, finished runs
   skipped). Without a profile the stage scripts stay plain scripts, as today.
4. **The submit script stops where the plan stops.** `<project>_00_submit_<stamp>.sh` submits every
   job up to the first stop and the jobs that do not depend on it (Slurm `afterok` chains inside each
   run of jobs); the jobs after a stop cannot be chained to a local step. `workflow continue` (and
   RNAdo's *Continue...*) then writes `<project>_00_submit-after-<NN>-stage<k>_<stamp>.sh` into the
   upload tarball: it submits the next stage and the jobs downstream of it, again up to the next stop.
   The master script already ends at the first stop (W1-D); the plan summary lists the submit scripts.
5. **Wall times across a stop.** MDATK estimates from the system's atoms, known once the topology
   exists (row 71). A return tarball of an amber-build stage carries the topology's atom count (a
   one-line file in the SHA-256 list), so `continue` writes the downstream MD jobs with estimates. A
   build that runs entirely on the cluster (no stop) gives the longest queue's limit with MDATK's note,
   until *Write cluster jobs* / `workflow jobs` is run with the topology copied back.
6. **New MDBridge calls in the Amber build** (rows 47, 49, 50; D7). Each would be a stop in cluster
   mode. Proposed: (a) the calls that change files stop, batched: `amber ions` between the two tleap
   runs is one stop, `amber lrna-labels` after tleap / ParmEd joins the stop the build already has
   (or makes one at the end); (b) `amber topcheck` only reports, so it never stops a plan: it runs at
   the next local touch (`continue`, or `workflow check --results` on files copied back) and the summary
   says so; (c) the planner counts the stops per step and suggests the settings without them (ions by
   count, L-RNA libraries with L names). With AmberTools on the machine with MDBridge the build can run
   there in the default mode, as `docs/cluster-mode.md` already advises.
7. **Variables.** MDATK's `MDATK_JOB` / `MDATK_LOCAL` are kept by name (they are script conventions,
   like the `MDATK_*` names TERM-03 kept); WG-30's version check stays in default-mode scripts only.
8. **What stays MDATK's convention:** file names (`_job_`, `_00_submit_`), job directives per scheduler,
   the wall-time arithmetic (5 min overhead, 2 per minimisation, cushion, 5-min rounding, nearest three
   runs), the engines and their labels, the profile file format. Fixes found while porting are WG items
   (DIFFERENCES), as for every helper.

Tests: MDATK 0.1.4.1's `test_cluster_*.py` as counterparts (profiles, estimate, job texts, NAMD jobs,
GUI); job files byte-compared with 0.1.4.1's on recorded plans; cluster mode's stand-in round trip
(W1-D's tests) extended with job files and the split submit scripts; on the md-tools job, a Slurm-free
check that every job file runs as a plain `bash` script.

## 4. RNAdo as the main window

The owner, 2026-11-29 (m7-plan, wave 3 decisions, item 4): "Eventually, I think the analysis window
should be a minor module more akin to the PDB cleaner and builder, leaving RNAdo as the main window. We
can do this after parity."

Scope (wave R):

- **What opens.** `mdbridge gui`, the Linux desktop entry and AppImage default, and `mdbridge-gui.exe`
  on Windows open RNAdo. `mdbridge rnado`, the `rnado` link and `rnado-gui.exe` stay as aliases (scripts
  and shortcuts written before keep working). The analysis window alone stays reachable as
  `mdbridge gui --analysis [PROJECT]` (tests, users who only analyse).
- **The analysis window as a module.** Opened from RNAdo's menu (*Analysis...*), from the outputs of
  the steps that make trajectories (Amber MD, OpenMM, GROMACS, the `mdatk` analysis step: *Analyse...*
  fills the project's inputs from that port) and from a project file that holds analysis settings only.
  It runs in the same process on the same project document: the co-editing of two programs
  (`src/app/rnado/co_editing.cpp`, M7 W3-A) becomes in-process sharing; the file-watching path stays
  for MDATK or a second MDBridge working on the same file.
- **One shell.** Recent projects, settings, About, citations and the log panel are RNAdo's; the
  analysis window's *Open in RNAdo...* goes; the PDB clean-up, structure builder and (later) PDB
  hygiene and cluster-profile windows hang off the same menu.
- **Not in scope:** merging the two into one window with docks (option b of D5); changes to the
  command line; MDATK's own layout (MDATK keeps `mdatk gui` as the analysis window: this is a
  DIFFERENCES entry, an owner decision against the convention).
- **Where it fits.** It touches only `src/app` and packaging, but every later wave adds windows and
  menu items (profiles, hygiene, OpenMM wizards); doing it right after wave A means they attach to the
  final shell once (D4). Size L. Tests: the GUI shell tests (tests/gui), launch dispatch (AppRun, the
  Windows executables), the co-editing tests rewritten for one process.

## 5. Work breakdown

One agent at a time. Each package: code, tests, parity data
through generators (`tests/parity/regenerate_all.py`, never edited by hand), DIFFERENCES entries
naming the MDATK version whose design they follow, status in `docs/specs/m9-status.md`. Every package
that writes generated scripts compares them byte for byte with MDATK 0.1.4.1's generators on recorded
plans, MDBridge's departures applied on the test side (as `improvements_workflow.py` does for 0.0.4.1).

### 5.1 Waves

**Wave A: foundations** (no new step type)

- **A1 Reference, audit and specs.** MDATK 0.1.4.1 pinned as a second reference (D2): `regenerate_all.py`
  `--mdatk-0141` (f346738), a venv with its dependencies, the steps that need it skipped without it;
  `--mdatk-latest` (0.1.1) folded into it where its cases allow. A drift report: 0.1.4.1's generators on
  every recorded 0.0.4.1 plan against MDBridge's output, so the changes 0.1.x made to existing step types
  are known before any package changes them. The audit rows of 2.2 (P11, P16, P20, P21) checked. A test
  audit appendix `docs/specs/m9-test-audit.md`: every 0.1.4.1 test that 0.0.4.1 lacks, with its planned
  counterpart (the 0.1.4 files of section 1 first). The provenance check of 5.4.3. Owner: docs,
  `tests/parity/regenerate_all.py`, `tests/data/README.md`. Size M.
- **A2 Schema and small generator changes.** `schema.ANY` (requirements any-of) in `core` step types,
  the Lua API (an addition to API v1, D6 of milestone 8 kept) and the wizard (row 14); velocities
  defaults and tempi greying (13); `PBRadii` (38); 55.4 M (48); port kinds `dcd`, `state` (9, 26); the
  builder's `hydrogens` / `phosphate5` port data (30); OpenMM's residue numbers in the PDB reader (54);
  `StepContext.consumers` and the wizard re-checks (44). Owner: `src/core/step_types*`, the Lua API
  (`src/workflow/lua/api.cpp`), wizard forms, `src/io/pdb_topology.cpp`. Size L.

**Wave R: RNAdo as the main window** (section 4). Owner: `src/app`, packaging launchers. Size L.

**Wave B: the Amber MD stage model** (P14, P17)

- **B1** Per-stage `separate`, `export`, `dry` options, the waiting exit (exit status 75) in the main
  script, runner and master script, `MDATK_LOCAL` conda skipping, 0.0.13's production stage unbundled.
  Prerequisite of OpenMM's stages and of every job file. Owner: `amber-md.lua`, `src/workflow/runner.cpp`,
  `plan.cpp`. Size L.

**Wave C: cluster jobs** (rows 15-17, 68-72, 79, 10's estimate machinery; section 3)

- **C1 Profiles.** `core` or `workflow` profile model and `clusters.toml` I/O (unknown keys kept,
  unreadable file kept as `.unreadable`), speeds learnt from pmemd `.out` (engines table ready for
  OpenMM and NAMD), the estimate, `mdbridge cluster list / learn`, the *Cluster profiles...* window with
  tabs. Size L.
- **C2 Job files and submit scripts.** The *Cluster job* section on Amber MD and GROMACS, job files,
  `_00_submit_`, `workflow jobs` / *Write cluster jobs*, rewriting on the waiting exit, `MDATK_JOB`;
  merged with cluster mode as in section 3 (stage jobs if D8, the split submit scripts, the atom count in
  return tarballs). Size L.

**Wave D: the Amber build of 0.1.4** (rows 46-50, P1)

- **D1** `pdb prep`'s ions of the input and the planner's count and warning; `amber ions` and the
  two-tleap build; `amber lrna-labels` (a parm7 section writer on W0-D's layer); `amber topcheck` with
  0.1.4's reports; the cluster-mode stops of section 3 item 6 (D7). Size L.

**Wave E: OpenMM** (rows 4-12, 19-40, 53, 55)

- **E1 OpenMM on the Amber topology.** The `openmm-md` step type (schema from 0.1.4.1's
  `openmmstep.py`, stages, checks, generator in Lua), the helper text embedded (`openmm_md.py`, byte for
  byte plus WG fixes), outputs and file kinds, platforms and Environment, sander single-point check,
  machine errors, XTC, large-system renumbering, the cluster job section and engine speeds (with C).
  Size XL (split E1a step and stages, E1b run helper and outputs, E1c checks, jobs, citations).
- **E2 Implicit solvent** (32, 33, 35, 36): GB on the Amber topology (needs A2's PBRadii and a water
  `none` build). Size M.
- **E3 Add hydrogens** (19): the step type and the helper's `hydrogens` command. Size M.
- **E4 AMOEBA** (20-29, 31, 34, 39): system source, water models, solvation and ions, polarisation and
  MTS, mirror check, GPU check, generalized Kirkwood; the review points of 5.4 resolved first. Size XL.

**Wave F: PDB hygiene** (rows 41-45)

- **F1** `chem::hygiene` and `mdbridge pdb hygiene` (a port of `mdatk.hygiene`, MDATK's own code; the
  39 modified-nucleotide parents from the CCD in `data/sources/ccd`, `_chem_comp.mon_nstd_parent_comp_id`,
  never MDATK's table as data; missing heavy atoms from MDBridge's builder templates, mirrored for L);
  the `pdb-hygiene` step with *Prepare for* profiles from `consumers`; the scan of an existing input
  (run at write time like cluster mode's A); the hydrogen branch through E3's helper. Size XL.

**Wave G: the rest of 0.0.x's step types** (P3 NAMD MDFF with rows 3, 18, 51; P23 DNA force fields with
row 73; P2, P6, P8 ... P10, P12, P15, P18, P24, P25). Planned in a later document (D12); NAMD MDFF first.

### 5.2 Critical path

A1 -> A2 -> B1 -> C1 -> C2 -> E1 -> E4. Wave R sits between A2 and B1 off the path's data (it delays
everything after it by its own length, but removes GUI rework later). D1 needs only A2 (and C2 for its
cluster-mode stops' submit lines); E2 and E3 need E1; F1 needs A2 and, for hydrogens, E3. With one
agent the order proposed (D4) is A1, A2, R, B1, C1, C2, E1, E3, E2, D1, E4, F1, then wave G.

OpenMM could come before the cluster jobs (A, B1, E1 ... E4, then C): OpenMM is usable without job
files (scripts run by hand on a GPU machine), and the *Cluster job* section and engine speeds would be
added to it in C. That puts the headline feature first at the cost of revisiting E1 in C2.

### 5.3 Verification approach

- **Generated texts** (every wave): byte-exact against MDATK 0.1.4.1's generators on recorded plans,
  with MDBridge's departures applied test-side; recorded through generators only.
- **MDATK's tests as specification**: each 0.1.4.1 test function gets a counterpart (the appendix of
  A1). Tests that need only the helper's own Python (masks, DISANG reading, ion counts, PDB renumbering,
  Tinker water conversion: `test_openmm_md.py`, `test_openmm_amoeba.py`, `test_openmm_implicit.py` need
  no OpenMM; the `*_run.py` files import it with `importorskip`) run in the regular regenerate step against the helper text
  MDBridge writes, so the embedded text is MDATK's tested code plus its WG fixes.
- **Real OpenMM, gated** (as W1-B): `tests/cli/test_md_tools.cpp` (or a sibling `test_openmm_tools.cpp`)
  gated by `MDBRIDGE_TEST_OPENMM` (a Python that imports OpenMM), skipping with its reason without it.
  Small systems on the CPU and Reference platforms: an Amber-topology chain (min, short heat and
  production, continuation from a checkpoint, DCD and XTC), the sander single-point comparison (with
  `MDBRIDGE_TEST_AMBERHOME`), GB with each model, add hydrogens on a D and an L duplex, AMOEBA setup and a
  few steps in water and in GK, the AMOEBA14 water, the ion placement's reproducibility (same seed, same
  box on two OpenMM versions), a 10 000-residue box for row 53, and the mirror test of 5.4.1. The
  on-demand `md-tools` CI job (D9 of milestone 8: on demand only) gains OpenMM from conda-forge, pinned
  (8.3.1, Grace's, and 8.6.1, the newest MDATK tested), and fails on a skipped test as it does now. The
  package that adds it edits `ci.yml`; this plan does not.
- **GPUs**: CI has none. *Check the GPU against the CPU* (row 28) is exercised on CI as CPU against
  Reference (which also calibrates 5.4.2); a GPU run is a documented manual procedure on the owner's
  machine (MDATK's first GPU run was on an RTX A2000, CHANGELOG 239-241), its log kept in `docs/reports/`.

### 5.4 Review points for OpenMM and AMOEBA (resolved in E4 before porting, or by D11)

1. **Does the L-RNA mirror check cover every term that can carry handedness?** MDATK's
   `mirror_problems` (`openmm_md.py:1956-2029`) checks parameters, not energies: multipoles with a
   y-axis atom or y components (dipole y, quadrupole xy / yz: correct, those change sign in a frame
   rebuilt from mirrored atoms), periodic torsions and stretch- / angle-torsions with phases other than
   0 / 180°, torsion-torsion grids, and refuses forces it does not know. Gaps found while reading:
   (a) the pi-torsion, in-plane and out-of-plane bend and stretch-bend forces are trusted by **name**
   (`EVEN_COMPOUND`), not by their energy expression, so a force-field file that changed one of them
   under the same name would pass; (b) the generalized Kirkwood test looks at **one atom**
   (`sorted(atoms)[:1]`) and can never fail, since OpenMM's GK parameters are scalars by API; (c) any
   y-axis atom counts as chiral, including z-bisect and three-fold frames that are not (conservative:
   a false stop, not a miss); (d) whether amoeba2018 types the prochiral hydrogens (H5' / H5'', H2' /
   H2'') differently, in which case the side-based naming of row 19 is what makes L right; the parameter
   check would not see a wrong name. Proposal: keep MDATK's check and add a **numeric** one in setup and
   on CI: the L residues' system in vacuum, energies by force group and forces at the structure and at
   its mirror image (x -> -x), equal to 1e-9 relative and mirrored forces; it catches any term whatever
   its name. MDATK's test (`tests/test_openmm_amoeba_run.py`) does this offline only.
2. **Is 1e-3 tight enough for the GPU / CPU check?** The check (`reference_check`, `openmm_md.py:1079-1123`)
   stops when a force group's energy differs by more than max(0.01 kcal/mol, 1e-3 × |E|), the total by
   more than 1e-3 × Σ|E_group| (looser than |E_total|), or the RMS force difference exceeds 1e-3 of the
   RMS force; the largest per-atom difference is logged but not checked. 1e-3 of the electrostatic
   energy of an 84 000-atom water box is hundreds of kcal/mol, so the check catches broken kernels and
   drivers, not subtle errors; mixed-precision platforms usually agree with Reference far better, but
   AMOEBA's induced dipoles (converged to 1e-5 D) add their own scatter. Proposal (D11): keep 1e-3 as
   the stop (no false stops on correct GPUs), add a warning tier (1e-5 relative per group energy, 1e-4
   for the RMS force, the worst atom against the RMS force), measure CPU-vs-Reference on CI and
   GPU-vs-Reference on the owner's GPU, then tighten the stop to what the measurements support; check
   the total against |E_total|.
3. **AMOEBA14 water against the paper.** The helper embeds water14.prm's lines (`WATER14_PRM`,
   `openmm_md.py:1763-1787`) and converts them as OpenMM converted AMOEBA03 (`water_parameters`; the run
   test checks the conversion against amoeba2018.xml's own AMOEBA03, which validates the units). The
   comparison with Laury et al. 2015 Table 1 (`tests/test_openmm_amoeba.py:582-597`) uses values "as the
   owner of this step read it", equal to the prm's numbers, so it confirms the transcription of the prm,
   not the prm against the paper. To check independently, by someone who reads the paper and not the
   prm: the quadrupole convention of Table 1 (Tinker's prm holds three times the values the energy uses:
   does the table list prm or energy values?), R0 as R-min diameter, the angle constant's units, the H
   van der Waals reduction (0.8028 against AMOEBA03's 0.91), and whether water14.prm's global keywords
   equal amoebabio18's (the helper assumes they do and changes only the water's own lines). And the
   data rule: the 18 parameter lines enter `data/sources/forcefields` with their provenance (the paper's
   table and Tinker's file with its licence); if Tinker's licence does not allow redistributing the
   lines, MDBridge takes the numbers from the paper (facts) and a test keeps the helper's text equal to
   the extract. *Checked in A1* (`docs/specs/m9-amoeba14-provenance.md`): the helper's 19 lines are
   water14.prm's byte for byte and its global settings are amoebabio18's; Tinker's licence (non-commercial,
   no making available to third parties without consent) does not let the lines be assumed
   redistributable, so the fallback applies unless the owner decides otherwise; the questions for Table 1
   are listed there.

## 6. Owner decisions

Decided 2026-12-08: the owner answered "Yes to both" to tagging v0.1 and to taking every
recommendation below as written (D1 ... D12 as recommended).

- **D1 Version naming after v0.1.** (a) MDBridge's own numbers: v0.2, v0.3 ... at the end of each
  group of waves (e.g. v0.2 with cluster jobs and OpenMM on the Amber topology, v0.3 with AMOEBA and
  hygiene), release notes naming the MDATK versions whose features each brings; (b) MDATK's numbers
  (MDBridge 0.1.4 when it has MDATK 0.1.4's features): v0.1 already means 0.0.4.1 parity, so the numbers
  would mean two things; (c) dates. **Recommend (a).**
- **D2 Parity reference for the new features.** CLAUDE.md: "Tests keep v0.0.4.1 as the reference."
  (a) Keep 0.0.4.1 only: the new features are tested against MDATK-free expectations; (b) add 0.1.4.1
  (f346738) as a second pinned reference for what 0.0.4.1 lacks, 0.0.4.1 staying for everything it has;
  later MDATK releases move the pin only by owner decision; (c) move every reference to 0.1.4.1.
  **Recommend (b)**, with CLAUDE.md's line extended accordingly; `--mdatk-latest` (0.1.1) folds into it.
- **D3 `mdatk_version` in project files MDBridge saves.** (a) The lowest MDATK version that has every
  key the file uses (0.0.4.1 for a file without later keys; 0.1.4 once it holds an OpenMM step), so
  MDATK 0.0.4.1 keeps opening plain projects; (b) always 0.1.4.1. **Recommend (a)**; MDATK 0.1.2's rule
  that a newer file's version is never lowered is kept.
- **D4 Order of the waves.** (a) A1, A2, R, B1, C1, C2, E1, E3, E2, D1, E4, F1, then G (cluster jobs
  before OpenMM: E1 gets its job section once); (b) OpenMM first: A1, A2, B1, E1 ... E4, R, C, D1, F1;
  (c) R last. **Recommend (a)**; (b) if OpenMM on a GPU workstation is wanted soonest.
- **D5 RNAdo as the main window.** (a) As section 4: RNAdo is what `gui` and the launchers open, the
  analysis window a module in the same process, `gui --analysis` kept; (b) one window with the
  analysis pages docked into RNAdo; (c) launchers only (RNAdo first, two processes as now).
  **Recommend (a)**, in wave R right after A.
- **D6 Which helpers become C++** (section 2.3). (a) Preparation-step helpers (`amber ions`,
  `lrna-labels`, `topcheck`, `lrna-lib`, `lrna-names`, `pdb hygiene`) become subcommands; MD-engine
  helpers (`openmm_md`, `namd_mdff`, `namd_energy`, convert, posre) stay Python texts; (b) also NAMD
  MDFF's helpers become subcommands (A at write time where the inputs exist, a stop otherwise);
  (c) everything stays Python as in MDATK. **Recommend (a)**; the OpenMM helper stays Python as long as
  OpenMM's force-field and topology layer is Python-only.
- **D7 The new MDBridge calls of the Amber build in cluster mode** (section 3 item 6). (a) Stops,
  batched, reporting-only checks never stopping, the planner counting stops and naming the settings
  without them; (b) in cluster mode only, write MDATK's Python texts for these three (python3 on the
  cluster; departs from milestone 8's "no python3 of its own in Amber preparation scripts" there);
  (c) extend A to run AmberTools' preparation programs (tleap) at write time when AmberTools is on this
  machine. **Recommend (a)**; (c) is the default-mode advice already in `docs/cluster-mode.md`.
- **D8 Job files for cluster stages.** (a) MDATK's scope only (MD steps); (b) also a job per cluster stage
  of a staged preparation step when the step names a profile (section 3 item 3), the submit scripts split
  at stops. **Recommend (b)**: the users of D12 run every Amber step, and perhaps Rosetta, on the cluster.
- **D9 Where profiles live.** (a) MDATK's `<config>/mdatk/clusters.toml`, shared with MDATK (one set of
  learnt speeds for both programs); (b) MDBridge's own file. **Recommend (a)**, as settings already are.
- **D10 OpenMM checks on CI.** (a) Extend the on-demand md-tools job with OpenMM 8.3.1 and 8.6.1 from
  conda-forge (CPU / Reference), never on pushes or a schedule (D9 of milestone 8); GPU checks by hand;
  (b) a separate on-demand job `openmm-tools`. **Recommend (a)** (one conda set-up).
- **D11 AMOEBA review outcomes** (5.4). (a) Port MDATK's checks as they are; (b) port them and add the
  numeric mirror test, the warning tier and the |E_total| comparison, tightening the GPU stop after
  measurement, and have the AMOEBA14 values checked against the paper independently (the owner holds the
  paper: a reading of Table 1's conventions, or the PDF for the spec writer). **Recommend (b)**: "Reliable
  geometry is infinitely more important than runtime." (owner, m6-plan) applies to energies as well.
- **D12 The rest of 0.0.x (wave G).** (a) In milestone 9 after F1, NAMD MDFF first; (b) a milestone 10
  of its own. **Recommend (b)**, with NAMD MDFF at its start: milestone 9 ends when 0.1.4.1's own
  features are in (the 52 *lacks* rows but 3, 18, 51 and 73).

Decided 2026-12-08, after wave A1 (owner's answers to its two questions):

- **D13 Source of the AMOEBA14 water parameters** (`m9-amoeba14-provenance.md`). Tinker's licence does
  not let MDBridge assume `water14.prm`'s lines are redistributable. Options: (a) the numbers from the
  paper (Laury et al., Table 1); (b) written consent from Tinker's authors; (c) read `water14.prm` from the
  user's own Tinker install. The owner chose "(a)". The ten Table 1 questions of the provenance note's
  section 5 are answered from the paper before E4 ports the water.
- **D14 Mg²⁺ twin pair terms and the `LE` L-RNA atom type** (drift report, amber-build). MDATK 0.1.x
  adds `LE` and writes the twins (LD/LE as OS, LH as OH) in every microMg/nanoMg build. The owner: "Don't
  load the twin unless L-RNA is in the system. Extra junk like this accumulates." So D1 keeps MDBridge's
  rule (twins and L-RNA types only when the system has L-RNA) and records 0.1.x's default as a departure.
- **D3, confirmed after wave A2.** Since A2 every amber-build step saves `pbradii`, a key 0.0.4.1 lacks,
  so under D3 every project with an amber-build step declares 0.1.4. Asked whether to leave keys at their
  default out of saved files instead, the owner: "Apply D3 as written. I'm the only user so far, so there
  aren't old copies of 0.0.4.1 in the wild. No one has any use for old versions." D3 (a) is implemented
  as written (a small package after wave R), every key written whatever its value.
- **D15 Wave R's provisional choices** (m9-status, wave R). The owner, 2026-12-09:
  1. `gui` opens RNAdo under MDBridge's name and icon: "Keep as is".
  2. Duplicate launchers: "Remove the extra launchers. Only need one, which launches RNAdo." The
     RNAdo desktop entry and Start-menu entry, the `rnado` AppImage link, `rnado-gui.exe`, the desktop
     entry's analysis-window action and the "MDBridge analysis window" Start-menu entry go; the one
     launcher opens RNAdo. The command line (`mdbridge rnado ...`, `gui --analysis`) is not a launcher
     and stays (small package after D3). Done 2026-12-09: m9-status "D15 One launcher".
  3. `--script` and the screenshot options need `--analysis`: "Keep it. Command line options are only
     useful for testing, since just about any user is going to edit and run their projects through
     the GUI."
  4. "Analysis settings only" as wave R defined it: "Keep as is."
  5. Settings: "Maybe we should have a settings window? Cluster setting could live there. What else
     might make sense there? Conda environment settings?" Decided as section 6.1 (D16).

Decided 2026-12-09, after wave B1 (owner's answers to its questions):

- **B1's runner and wording.** (1) Runs stay one script at a time, the first failure stopping the run,
  until wave G's parallel runs (P2); so the settings window's *Running* page gets no "jobs at once"
  setting before wave G. The owner: "Yes". (2) The scripts' comments and messages say "MDBridge" where
  MDATK says "MDATK" (D11), the variable keeping MDATK's name `MDATK_LOCAL`. The owner: "Yes".
- **D17 `mdbridge_version` instead of `mdatk_version`** (replaces D3). Told that under D3 projects with
  an amber-md or gromacs step declare 0.0.13, the owner: "Should these just record mdbridge_version
  instead? MDATK can be updated to accept this." Asked three follow-ups, the owner chose: every file
  MDBridge stamps with a version (project files, parameter logs, step-folder and moved-run manifests,
  caches, cleaning keys) records `mdbridge_version`, the MDBridge version that wrote it; a file MDATK
  wrote has its `mdatk_version` replaced when MDBridge saves it (read, never written), so D3's table of
  key versions goes; and the MDATK side (accept `mdbridge_version` as a meta entry in each format and
  keep it on save) is written up for MDATK in `docs/specs/mdatk-mdbridge-version.md`. Done 2026-12-09: m9-status
  "D17 `mdbridge_version`" (DIFFERENCES PRJ-16).

- **D18 FFmpeg is the user's, not shipped.** The owner, 2026-12-09: "I don't think we should include the
  ffmpeg sources in the release List it as a dependency instead perhaps." Told that releases bundle
  MDBridge's LGPL-only FFmpeg libraries and so attach their source archives, and asked whether a link to
  FFmpeg's own source would do: "Can we not just provide a link to the original source and be covered?"
  Told that FFmpeg's own checklist asks for the exact corresponding source hosted with the binaries (and
  that the Windows DLLs carry vcpkg's patches): "Got it, don't ship it then." Asked whether MDBridge
  should then accept a user's FFmpeg built with GPL parts, the owner chose "Allow the user's FFmpeg".
  So: releases (AppImage, Windows installer and zip) carry no FFmpeg libraries and no FFmpeg source
  archives; MDBridge loads the user's FFmpeg shared libraries at run time, video export is unavailable
  with a clear note when they are missing or unsuitable, and the GPL / non-free refusal goes (the
  user's own FFmpeg is not distributed by MDBridge). Package "FF" (after C1's fix, before C1's second
  part).

### 6.1 The settings window (D16)

Decided 2026-12-09. Proposed after D15 item 5; the owner: "Go ahead with that plan. Add color scheme
options for the MDBridge window itself, and options to hide "Cat-proof mode" or change it to "Dog-proof
mode"."

Rule: a setting describes this computer and its user; nothing that changes results (force fields,
waters, ions, step defaults) lives there, so a project writes the same scripts on any machine. Opened
from RNAdo's menu (one shell, D5). Pages:

1. **Clusters.** The cluster profiles in `<config>/mdatk/clusters.toml` (D9, shared with MDATK, with its
   learnt speeds): host, scheduler, partition and account, modules, where Amber and GROMACS live there.
   Wave C1. *Done in C1's first part* (m9-status "C1"): MDATK 0.1.4.1's profile and window (job header with the
   scheduler's directives, partition and account in the header or a queue's directives, module lines per
   program, GPU, queues, cushion, wall-time line, submit command, run speeds); the other pages follow in C1's
   second part.
2. **Programs on this computer.** AMBERHOME, `gmx`, the conda program, the Python for helpers, with a
   *Detect* button that says what it found and where (replacing guesses, MDATK-BUG-125). Wave C1.
3. **Conda environments.** The default environment each tool's new steps start with (OpenMM,
   Rosetta / FARFAR2, Phenix, ChimeraX, VMD, NAMD), checked to exist and to hold the tool. The step's
   own `conda_env` stays the record in the project. Wave C1.
4. **User step folders.** `[user_steps] dirs` of `settings.toml` (milestone 7). Wave C1.
5. **Running.** *Run* on this computer or a cluster profile by default; the GPU OpenMM uses (E1).
   Jobs at once only with wave G's parallel runs (B1's answer above).
6. **Appearance.** The colour scheme of MDBridge's windows: follow the system, light or dark (the
   window chrome, not the 3D view's molecule colours). The keyboard lock of MDATK 0.0.14 (P22, moved
   here from wave G): shown as "Cat-proof mode" (MDATK's label, the default), as "Dog-proof mode", or
   hidden. Its on/off state stays MDATK's shared `cat_proof` key; the label choice and the colour
   scheme are MDBridge's own settings. Clearing the recent projects list; the renderer (Vulkan or
   OpenGL). Wave C1.

Departures from MDATK (no settings window; the label and colour scheme) go to DIFFERENCES.

## 7. Definition of done

Every row of 2.1 is has, n/a, or (3, 18, 51, 73) assigned to wave G with the owner's agreement; every
0.1.4.1 test of the A1 appendix has its counterpart; the generated scripts of 0.1.4.1's new options
equal MDATK's (with the recorded departures); the OpenMM, AMOEBA and cluster-mode-with-jobs checks pass
on the md-tools job; RNAdo opens as the main window; DIFFERENCES has an entry per departure with the
MDATK version it follows; CI green; the release named by D1 tagged.

## 8. Risks

1. **OpenMM without GPUs on CI.** The CPU / Reference runs check the helper and the physics set-up, not
   CUDA; GPU behaviour rests on the manual procedure and on MDATK's own runs. Mitigation: the GPU check
   (row 28) on by default, its log reviewed.
2. **A Python helper of 3 006 lines kept byte-for-byte.** Fixes go in as WG items on the text (D4 of
   milestone 7 allowed changes by WG item); a later MDATK release that changes the helper is a re-port.
3. **Two parity references.** A generator change in MDBridge could be checked against the wrong one;
   each recorded case names its reference (A1), and `regenerate_all.py` refuses a step without it.
4. **Cluster mode's stops multiply** (D7, D8): each costs a queue wait and two copies; the planner's stop
   count and the summary keep them visible.
5. **Data provenance of new tables** (modified-nucleotide parents, AMOEBA14 water, ion sets): each from
   `data/sources` with its licence before the code that uses it.
