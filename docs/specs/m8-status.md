# Milestone 8 status

The plan: `docs/specs/m8-plan.md` (owner decisions D1 ... D12 of 2026-11-30, all decided). The test
audit: `docs/specs/m8-test-audit.md`.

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

No partial row is left; 7 rows wait for the AmberTools CI job (W1-B), listed in the audit.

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
