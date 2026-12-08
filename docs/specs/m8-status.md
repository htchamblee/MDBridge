# Milestone 8 status

The plan: `docs/specs/m8-plan.md` (owner decisions D1 ... D12 of 2026-11-30, all decided). The test
audit: `docs/specs/m8-test-audit.md`.

## W2-A: parity declared, v0.1.0

Every CI job passed on 7a57b0f (runs 47985754821, 47995165357 and 48008648162: Linux, both AppImages,
md-tools with real AmberTools and GROMACS, the three sanitizer shards, parity, regeneration, and
Windows / MSVC after two fixes: MSVC C4456 in src/workflow/cluster.cpp and a POSIX path in
AmberMdatkTests.AmberBuildFiles). The Windows-risk lists below needed nothing else. Parity with MDATK
v0.0.4.1 is declared; the release is tag v0.1.0 (owner D8: "Call the first release after parity
version 0.1"). Milestone 8 is done; milestone 9: `docs/specs/m9-plan.md`.

## Wave 0: done

- **W0-A citations (CIT-07).** A project cites its planner steps (the plan resolved in preview, no
  PubChem lookups); a moved project's user steps that name files outside its directory are not run
  for citations without US-04's review; a user step's unknown resource ids get a plan warning.
- **W0-B helix restraints.** WG-23 (DNA and L-DNA topologies, MDATK 0.0.16; the helper text patched
  the same), WG-24 (`workflow restraints` exits 1 without a file on an error or without pairs),
  `workflow restraints --pairs FILE` (D7), with its generated cases.
- **W0-C `pdb prep`.** `chem::prepareForTleap`, a byte-identical port of prep_pdb, and WG-25 a ... h
  (MDATK 0.0.13, 0.0.12 and MDBridge's own fixes).
- **W0-D the Amber file layer.** OFF libraries, parm.dat and frcmod in `io`; `amber cp-lib`,
  `amber tip4p2005` byte-identical to the helpers (also on AmberTools 26's real files, checked
  locally); AM-04, AM-05; synthetic AmberTools-style fixtures.
- **W0-E render and GUI test gaps** and **W0-F the other test gaps**: every partial and missing row
  outside W1-B's closed; the A-form reference (D10) is PDB 1RNA (CC0) in `data/sources/pdb`.

No partial row is left; the 7 rows that needed real MD programs are closed by W1-B (below).

## Wave 1

- **W1-A the scripts call the subcommands: done.** amber-restraints writes a pairs file next to its
  `.dist` (`mdb.restraints.pairs_file`) and runs `"$MDBRIDGE" workflow restraints --pairs` (WG-28);
  nothing to restrain is a plan error ("nothing to restrain: the secondary structure has no base
  pairs", or "... contains no restrainable base pairs"), which the farfar2-amber template shows until
  the user types a secondary structure with pairs. amber-build runs `"$MDBRIDGE" pdb prep` (with the
  step's options as flags), `amber cp-lib` and `amber tip4p2005` (WG-29), with MDATK 0.0.12's
  `drop_virtual` option (schema via `apply_schema_defaults`), its virtual-residue info / warning, and
  the solute residue count without the removed virtual residues and with WG-25's waters
  (`mdb.chem.is_water`). The GROMACS helpers stay Python: WG-26 (posre's `.itp` says MDBridge; CH and the
  L-nucleotides of `data/sources/ccd` restrained), WG-27 (convert's ParmEd advice). `mdb.helper` and all
  six texts stay compiled in (D6). DIFFERENCES has the departure from MDATK 0.1.2's "python3 anywhere"
  rule (section "Workflow: the scripts call MDBridge's commands"). Not done here: D3's version check in
  the scripts (`"$MDBRIDGE" --version` logged, a warning when it differs from the writing version).
- **Windows / MSVC risks of W1-A** (checked on Linux / GCC 11 only; CI unavailable): the new
  `AmberMdatkTests.AmberBuildPrepAndVirtualResidues` hand-picks a PDB in a temporary directory (a drive
  path `C:/...` in the plan; WG-17 adds a warning there, the test checks only infos and the named
  warnings) and writes it with `std::snprintf`; `RestraintsFromTopologyAndGeneratedScript` now expects
  the topology path in the script line as `onDrive` gives it (the plan's generic absolute path, which
  `shell_quote` leaves alone: ':' and '/' are safe characters); `RestraintsCases.PairsFileOfTheRecordedStepsGivesTheHelpersText`
  reads the recorded pairs files from `tests/data/workflow/texts` (checked out byte for byte, `-text`);
  `mdb.chem.is_water` upper-cases with `io::pythonUpper` (no locale); the GUI planner case
  `planner_template_connect_write` now writes a `.pairs` file and no helper `.py` files, and its plan
  has the restraints step's error; `GromacsHelpers.ConvertWithoutParmedGivesAdvice` is skipped on
  Windows (no python3, as the other helper tests). No new MSVC-specific code: the new C++ is two Lua
  bindings and `chem::isPrepWater`.

- **W1-D cluster mode (D12): done.** `[workflow] cluster_mode` (off by default: the scripts then
  change only by D3's version check, WG-30: `"$MDBRIDGE" --version` logged, a warning when it is not
  the writing version, an error when MDBridge cannot be run). On, no script calls MDBridge: A (WG-31)
  runs the calls whose inputs exist when the plan is written and checks input and result with
  `sha256sum`; D (WG-32) splits a step into cluster stages with return / upload tarballs carrying a
  SHA-256 list, `mdbridge workflow continue` and RNAdo's *Continue...*; AmberTools files are packed
  under their AMBERHOME-relative paths. The master script stops after the first staged step. The plan
  summary has *Where it runs (cluster mode)* per step; the planner has a *Cluster mode* checkbox. User
  docs: `docs/cluster-mode.md`.
- **Windows / MSVC risks of W1-D** (Linux / GCC 11 only): the script-running cluster tests are POSIX
  only (bash, sha256sum, tar); `io::tarball` formats octal fields with `std::snprintf` and handles
  names with '/' only (a drive letter is refused as unsafe); the plan-directory search for `continue`
  and absolute-path checks see `C:/...` as absolute through `core` paths but are untested there;
  `continue` runs MDBridge's commands in-process (no child program); the cluster scripts assume GNU
  `sha256sum`, `tar` and `xargs` on the cluster. New code compiled with GCC `-Werror` only.

- **W1-B checks against real AmberTools and GROMACS (D9): done.** `tests/cli/test_md_tools.cpp`
  (`mdbridge_md_tools_tests`, ctest label `md-tools`; docs/BUILDING.md, Tests) closes the audit's last 7
  missing rows: MDATK's four `test_workflow_integration` tests (five rows: the Amber chain with sander
  for pmemd and the DISANG file from the real parm7, plus GROMACS; the microMg / nanoMg pair terms
  reaching GROMACS; `amber cp-lib` + `amber tip4p2005` accepted by tleap; 12-6-4 with the CP library),
  a real cpptraj strip and tleap's check of the builder's helices (hh AAAAAAAA, a WC duplex and the
  kinds still built). Cluster mode runs end to end with the real programs and no `mdbridge` on the
  scripts' PATH: A (pdb prep and cp-lib when the plan is written) and D (amber-build and
  amber-restraints each stage 1 -> `workflow continue` -> stage 2, then amber-md and GROMACS on their
  results). Gated by `MDBRIDGE_TEST_AMBERHOME` (MDATK's `MDATK_TEST_AMBERHOME` read too) and
  `MDBRIDGE_TEST_GMX`; each test skips with its reason without them. Checked locally with AmberTools
  26.0 (ParmEd 4.3.1, Python 3.14) and GROMACS 2026.3 from conda-forge (micromamba 2.10.0): all 16
  pass (under 3 min with `ctest --parallel 2`). No MDBridge bug found, so no DIFFERENCES
  entry. Observations, all outside MDBridge: tleap's `check` reports 16 water-water close contacts in
  any `solvateoct` box of AmberTools' TIP4PEWBOX (so also in the TIP4P/2005 box made from it; MDATK's
  test checks only "Could not find" and FATAL, as this one does); tleap has no C+ template, so the
  protonated cytidines (CH) of G·C+ Hoogsteen kinds are built atom by atom by tleap (the CH-21
  decision; the test allows reports within CH only); conda-forge's cpptraj prints "NetCDF compression
  requires HDF5" warnings for the dry trajectory (harmless).
  The CI job `md-tools` (`.github/workflows/ci.yml`; a manual run whose `jobs` names md-tools, never on
  pushes, and not part of an empty `jobs`) installs the same versions and runs `ctest -L md-tools`,
  failing on a skipped test. **It has not run on CI yet** (no CI minutes until January): its YAML was
  loaded with Python's yaml, and its steps were run locally as written (Ubuntu 24.04, GCC 13.3, the
  runner image's), except that FetchContent was pointed at local checkouts (this machine's proxy
  refuses GitHub's archive downloads).
- **Windows / MSVC risks of W1-B**: the new test program is POSIX only (bash, the scripts, `std::system`
  with `WEXITSTATUS`, `setenv`); on Windows it compiles to one skipped test (`MdTools.PosixOnly`), with
  every helper inside `#ifndef _WIN32` so /W4 sees no unreferenced functions, but this was compiled
  with GCC only. The CI job is Linux only.

- **W1-C deployment docs (D1, D4, D12): done.** `docs/installing.md`: the downloads (Linux AppImage with a
  link named `mdbridge` on PATH, Windows installer / zip, no macOS); the programs of other projects that
  cleaning (cpptraj) and each step type's script need, and which step types call MDBridge; how the
  scripts find them (the steps' *Conda environment* / *Setup commands*, PATH and program options,
  `AMBERHOME`, `MDBRIDGE` and WG-30's version check, RNAdo's interactive-shell environment); where the
  scripts run (this machine, WSL, a cluster in the default mode with MDBridge installed there, cluster
  mode A / D in short with a link to `docs/cluster-mode.md`); the md-tools checks (a link to BUILDING.md);
  troubleshooting from the scripts', the runner's, `workflow continue`'s and cleaning's own messages.
  README has a documentation index; `docs/cluster-mode.md` links the new page. Structure after MDATK
  0.1.2's README (*Stand-alone downloads*, *What you still install yourself*, *Optional: cpptraj*).
  Every command shown was run on this commit's build (a plan written in both modes, a stand-in cluster
  round trip with the synthetic AmberTools fixtures, the error paths) or checked against `--help` and the
  AppImage's `AppRun`, except running the AppImage itself (no AppImage built) and FUSE-less use (left to
  the AppImage documentation). Found while writing it (not fixed; generator texts, so each would change
  recorded cases): without `AMBERHOME` and `tleap` amber-build stops with `ERROR: AmberTools data not found
  under .; set AMBERHOME` (the `.` is the empty lookup's result); the amber-build check `the CP library and
  parameters are generated from AmberTools' RNA.lib and parm10.dat when the script runs (AMBERHOME or tleap
  on PATH)` is also shown in cluster mode, where `continue` or the plan write makes them; MDATK names in
  texts users read (the structure builder's label *Structure builder (MDATK)*, its `python` option's
  tooltip *Interpreter that can import MDATK ...*, restraint-dicts' *MDATK then renames the atoms*,
  phenix-rsr's `'mdatk pdb annotate'`, the project-file comments `see 'mdatk workflow tools'`).

## MDATK 0.1.3 (the structure-builder geometry and the NBfix19 source)

- **Audit and ports: done.** `docs/specs/mdatk-0.1.3-audit.md`: every 0.1.3 change against MDBridge, with the
  geometry measured on the same builds. Ported: AM-06 (NBfix19's 2026 paper cited first, its reference in
  the ParmEd input, the option's help, `docs/NBFIX19.md` and its test), CH-23 (a helix's sources chosen in
  one place; the planner step now cites the RNA triple helices), CH-24 (the Amber path reports CH: the amber
  scheme, `pdb prep` (WG-25 i), the amber-build check with the structure builder's `protonated_c`), CH-25
  (strained link angles of every build). Already in MDBridge: the refusals 108 / 112 / 113 (CH-18, CH-19),
  the H-bond warning of 111 (CH-18), CH (CH-21, CH-22), 109 / 110 (CH-16 ... CH-18).
- **Owner decision taken (2026-12-05): 0.1.3's crystal-derived Watson-Crick A-RNA unit (MDATK-BUG-115) ported,
  its G·U caveat fixed: done (CH-26).** The 13 crystal structures as data/sources/pdb extracts
  (`tools/extract_pdb_arna.py`), MDATK's derivation ported (`tools/derive_arna_unit.py`, step `arna_unit`; its
  JSON is 0.1.3's byte for byte with numpy's own kernels), every Watson-Crick helix, single strand and mutation
  template on the unit (builds atom for atom 0.1.3's, but CHD-01's names), REMARK 951, the window hint, the
  `arna-crystal` resource. The G·U wobble is MDBridge's: 0.1.3's in-plane turns put U's C6 2.87 Å from its own
  O5' (every position) and leave a contact in all 120 neighbourhoods of a G·U pair; MDBridge's moves (in-plane,
  glycosidic and P-P turns fitted to the 6 crystal G·U pairs) leave none, U C6-O5' 3.05 Å, the pair within one
  SD of the crystal pairs but lambda U (-1.8 SD). The other pairings are unchanged (Arnott bases on their
  nucleotides, as 0.1.3). MDBridge has no chimera or B-DNA, so 0.1.3's junction refits do not apply.
- **Windows / MSVC risks** (Linux / GCC 11 only; CI unavailable): `AmberTables.Nbfix19IsTheDocumentedSource`
  reads `docs/NBFIX19.md` through `MDBRIDGE_SOURCE_DIR` (added to mdbridge_workflow_tests), strips a CR
  before matching (a CR LF checkout) and matches UTF-8 bytes (en dash, Å, ε) with `std::regex` on `char`,
  which MSVC's regex handles as single bytes too; the test writes PDB lines with `std::snprintf` into fixed
  buffers (no `%zu`, ints and doubles only); the amber-build CH test hand-picks a file in a temporary
  directory (a drive path, `generic_string()`, as the virtual-residue test) and names `/tmp/missing/ch.lib`
  as an unreadable library (the message is matched on that name as given, which Windows keeps as typed).
  New C++: `chem::protonatedCytidines` (`std::count_if` into `int` with an explicit cast),
  `helix_detail::strainedLinkNote`, the Watson-Crick link loop (`std::map<std::string, Vec3>`, a local
  lambda named `bondAngle`, no shadowing of `angle`), `chem::protonatedAmberWarning`,
  `chem::prepProtonatedWarning`, `core::citations::helixResources`: no narrowing or shadowing seen by GCC's
  `-Wshadow -Wconversion` set; not compiled with MSVC.
- **Windows / MSVC risks of CH-26** (Linux / GCC 11 only; CI unavailable): the new C++ is table data
  (`arna_unit_tables.inc`: aggregate initialisers of `WcUnit` / `WobbleMove` / `CrystalStatistic`, doubles written
  as decimal literals, UTF-8 only in comments, which MSVC reads with the project's `/utf-8`), `helixTwist()` /
  `helixRise()` replacing two `constexpr` constants (one user outside chem: the builder window's hint, through
  `QString::number`), `turnBase`'s new defaulted `aboutBond` parameter (a local `axis`, no shadowing) and the
  backrub loop over `Atoms::items`. Results are compared with MDATK to the printed digit (NumPy's operation
  order, no contraction, as before): MSVC's `std::sin` / `std::cos` / `std::acos` may differ from glibc's in the
  last bit, which could flip a printed coordinate's last digit of the new templates as of the old ones (the
  existing tolerance of the chem expected data covers the fitted builds only; the Watson-Crick cases are byte for
  byte, as before). The new geometry tests build 193 helices with hydrogens on the test's threads (`buildAll`);
  they use `std::fabs`, `std::atan`, `std::fmod` and no POSIX-only calls. `tools/derive_arna_unit.py` runs only
  in regenerate_all.py (Linux).

## Before v0.1: the three texts found while writing docs/installing.md (owner: fix all three)

- **Done.** WG-33: amber-build without `AMBERHOME` and `tleap` stops with `ERROR: AmberTools not found:
  AMBERHOME is not set and tleap is not on PATH; set AMBERHOME or put tleap on PATH` (MDATK, up to its
  development tree: `ERROR: AmberTools data not found under .; set AMBERHOME`; that message stays for an
  `AMBERHOME` without the data). WG-34: in cluster mode the CP check says `... on this machine when the plan
  is written (cluster mode; AmberTools found here)` or `... on this machine by 'mdbridge workflow continue'
  (cluster mode; AmberTools not found here: the cluster's first stage packs its files, AMBERHOME or tleap
  on PATH there)`; the plan finds AmberTools before the checks, the step context carries it (Lua
  `ctx.cluster_mode`, `ctx.ambertools_here`). TERM-03: the step types, checks and project-file comments
  name MDBridge where MDBridge does the work (*Structure builder (MDBridge)*, the *Python* tooltip as the
  setting behaves, `MDBridge then renames the atoms`, `'mdbridge pdb annotate'`, `see 'mdbridge workflow
  tools'`, `see 'mdbridge list'`, `MDBridge rewrites this`, ...), format names kept. docs/installing.md's
  troubleshooting rows follow. Tests: `ClusterMode.*` (the script's messages, the check in both modes and
  off), `StepTypeRegistry.TextsNameMdbridgeNotMdatk`, `PythonText.ProjectFileCommentsNameMdbridge`; the
  expected data regenerated through `improvements_workflow.py` (`SCHEMA_TEXTS`, `_patch_wg33`,
  `_patch_term03`) and `improvements_terms.py` (`MDBRIDGE_NAMES`).
- **Left as they are (MDATK named as MDATK, or a format):** the header's `Molecular Dynamic Analysis Tool
  Kit (MDATK) project file.` and `mdatk_version`'s comment, the comments of the later-MDATK keys MDBridge
  only keeps (`parallel`, `cpu_cores`: "the scripts MDATK runs"; `adopted`: `'mdatk workflow status
  --adopt'`), the structure builder's script when its *Python* runs MDATK, RF-03's barnaba text, the demo
  (CMD-02), citation names (`Arnott A-RNA fiber model (MDATK helix builder)`, `... (MDATK parallel helices
  and triplexes)`), the analysis window's default file name `MDATK` for a project named `project`
  (`MDATK.mdatk.toml`, `MDATK_citations.bib`), the project summary's `(MDATK's defaults)`, the chart
  style warning `using MDATK chrome`, `pdb clean`'s SEQRES note about MDATK's L-DNA names. Owner question:
  rename the window's default file name and the citation names too? Also open: the structure builder's
  check refuses an empty *Python* (`give the Python interpreter`, MDATK's) although the script would run
  MDBridge for it; the tooltip therefore describes `python3` only. *Since done: TERM-04 and TERM-05
  (next section).*
- **Windows / MSVC risks** (Linux / GCC 11 only; CI unavailable): the new script-running assertions are in
  the POSIX-only part of `test_cluster_mode.cpp`; the `workflow check` assertions (default mode, A, D) run
  on Windows too and depend on `cluster::localAmberhome()` finding no AmberTools there unless `AMBERHOME`
  is set (the D case unsets it and narrows `PATH` with the POSIX-only `ScopedVariable`, so on Windows it is
  not run); `PythonText.ProjectFileCommentsNameMdbridge` searches `projectText()` with `\n` (the in-memory
  text, not a file read back); `core::mdbridgeNames` loops over a `static constexpr` array of
  `std::pair<std::string_view, std::string_view>` with structured bindings (MSVC 2022 accepts both).

## Before v0.1: the rest of MDBridge's name (TERM-04) and an empty structure-builder Python (TERM-05)

- **Done** (owner: agreed to both). TERM-04 renames what TERM-03 left: the window's *Save* suggests
  `MDBridge.mdatk.toml` and *Export citations* without a project name `MDBridge_citations.bib` (were `MDATK...`;
  the extension stays); citation names `Arnott A-RNA fiber model (MDBridge helix builder)`, `Parallel poly(A)
  duplex, PDB 4JRD (MDBridge parallel helices and triplexes)` (ids and references unchanged); `project show`'s
  `(MDBridge's defaults)`; the charts' warning `... using the 'mdatk' style` (was `using MDATK chrome`) and the
  *Outputs* hint `drawn in the 'mdatk' style`; `pdb clean`'s SEQRES note `wrote the CCD components of the
  Amber-style L-DNA names LDA, LDC, LDG, LDT (as MDATK 0.0.13 and later name L-DNA for tleap) and of other
  four-character names ...` (was `of MDATK's Amber-style L-DNA names`); found by grepping: the restraint
  dictionaries' header `renamed by 'mdbridge dict finish'` (was `renamed by MDATK dictionaries.py`; finishing
  again drops either line) and the internal command line's description. TERM-05: the structure builder's
  *Python* may be empty (MDBridge's builder, as `python3`); the check no longer says `give the Python
  interpreter`, the tooltip says `python3 (the default) or empty: ...`, docs/installing.md's step table says
  when the script runs MDATK instead. Tests: `WindowTests::saveAndSaveAs`, `WindowTests::citations`,
  `WindowTests::projectSummaryNamesMdbridge`, `Citations.BuilderResourcesNameMdbridge`,
  `PdbTools.SeqresNoteSaysWhereTheLDnaNamesComeFrom`, `Dictionaries.HeaderNamesMdbridgeDictFinish`,
  `StructureBuilder.EmptyPythonRunsMdbridge`, `StepTypeRegistry.TextsNameMdbridgeNotMdatk`; the expected data
  regenerated through `improvements_citations.py` (`RESOURCE_NAMES`), `improvements_render.py`,
  `improvements_chem.py` (`_seqres_names`, `_patch_dictionary_header`) and `improvements_workflow.py`
  (`SCHEMA_TEXTS`, `_patch_builder`'s check).
- **Still MDATK (formats, output layout, origin):** `.mdatk.toml` and the file dialogs' `MDATK projects`,
  `project show`'s `Type: MDATK project` and `mdatk_version` (for a file MDBridge saved that is the MDATK version
  it is compatible with; *since done, TERM-06:* the row is `MDATK format: <version>, saved <date>`, was `Written
  by: MDATK <version>, ...`), the step log file's `# Step log of the MDATK project`,
  the user settings' header and `~/.config/mdatk/`, the `MDATK_*` output, cache and temporary names, the
  `mdatk` style's hint `MDATK's chart look`, the origin texts (`--version`, About, the desktop file), the demo
  (CMD-02) and TERM-03's kept list.
- **Windows / MSVC risks** (Linux / GCC 11 only; CI unavailable until January): the window tests accept the
  suggested names after `/` or `\` (the dialog's start path is built with `core::pathToUtf8`, not checked
  on Windows); `projectSummaryNamesMdbridge` writes its project with `std::ofstream` in binary mode (LF) into a
  `QTemporaryDir`; `EmptyPythonRunsMdbridge` builds a plan in a `TempDir` with no POSIX calls;
  `SeqresNoteSaysWhereTheLDnaNamesComeFrom` and `HeaderNamesMdbridgeDictFinish` work on in-memory LF texts.
  MDATK's dictionary code recognises only its own header line, so MDATK finishing a dictionary MDBridge
  finished keeps MDBridge's header line as a comment (harmless).

## Notes for wave 1

- W1-A: a Lua binding for `restraints::pairsFileText` (e.g. `mdb.restraints.pairs_file`); the
  farfar2-amber template's restraints step reads the secondary structure the user typed into the
  FARFAR2 step (its secstruct port passes that file on; FARFAR2 derives none), and the recorded
  template case has it empty: an amber-restraints step whose secondary structure has no pairs
  becomes a plan error ("nothing to restrain: the secondary structure has no base pairs"), as
  `--pairs` exits 1 there (WG-24); one recorded case also has a bad window;
  `improvements_workflow.py`'s solute-residue count should take WG-25's wider water list; the
  amber-build option for 0.0.12's `drop_virtual`.
- W1-D: AmberTools files for a cluster stage can be packed under their AMBERHOME-relative paths
  (`amberFiles()`), so the unpacked directory works as AMBERHOME.
- Fragile spots in cp_retype found while porting (no wrong output on AmberTools 26): AmberTools 26's
  lj_1264_pol.dat already has an OP row, so the CP file gets two equal OP rows; an improper variant is
  skipped when its reverse came earlier; a dihedral key repeated away from its group gets no CP
  variants.
