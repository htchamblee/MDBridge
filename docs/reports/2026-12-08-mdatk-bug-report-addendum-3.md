# MDATK bug report, addendum 3: issues found since 2026-11-27, checked on 0.1.4.1

- **Date:** 2026-12-08
- **Follows:** `docs/reports/2026-11-25-mdatk-bug-report.md` (001 … 085),
  `docs/reports/2026-11-26-mdatk-bug-report-addendum.md` (086 … 106) and
  `docs/reports/2026-11-27-mdatk-bug-report-addendum-2-builder-geometry.md` (107 … 115, all fixed in 0.1.3).
  Ids continue at `MDATK-BUG-116`. No earlier item is repeated; where an item here is a variant of an earlier
  one, it says so.
- **Source:** the MDATK defects that MDBridge (the C++ successor of MDATK) found and fixed since the last
  report: the `docs/DIFFERENCES.md` entries added since 2026-11-27 (milestone 7, the workflow port: `WG-`,
  `WP-`, `WR-`, `WC-`, `MO-`, `RF-`, `GV-`, `RNA-`, `AM-`, `WZ-`; milestone 8: the six embedded helpers
  `WG-23` … `WG-29`, `AM-04` … `AM-06`, `WG-33`, the 0.1.3 audit's `CH-23` … `CH-26`), the helper research
  (`docs/specs/m8-helpers.md`), the milestone 8 status notes (`docs/specs/m8-status.md`, W1-B and W1-C), the
  0.1.3 audit (`docs/specs/mdatk-0.1.3-audit.md`) and the review of 0.1.4's OpenMM / AMOEBA helper
  (`docs/specs/m9-plan.md` section 5.4).
- **MDATK version checked:** 0.1.4.1, tag `v0.1.4.1`, commit `f3467382935056cc611578e021259cb1ef15ea6e`
  (2026-12-07). `file:line` is that commit, relative to the repository root.
- **Test environment:** Python 3.13.18, MDAnalysis 2.11.0, numpy 2.5.5 (the environment of the earlier
  reports); for the OpenMM items OpenMM 8.3.1 from conda-forge (Python 3.12.16, CPU and Reference
  platforms); AmberTools 26.0's data files from conda-forge where an item needs them. MDATK was run from a
  copy of the tag, not installed, with `python -I -B` and the copy on `sys.path`. `mdatk` below means
  `python -m mdatk` run that way.
- **Status:** *Verified* = reproduced on 0.1.4.1 with the command shown (output quoted as observed);
  *Confirmed by reading* = the cited 0.1.4.1 code still does what is described (not run).
- **Inherited from MDAnalysis:** none of the items is; all are in MDATK's own code.
- **Owner decisions:** the user owns both projects. Items marked **Owner decision** carry a decision taken
  for MDBridge that MDATK may want to follow; the others are plain defects.
- "Suggested fix" says what MDBridge did (with its `docs/DIFFERENCES.md` id) and why, in words. Prefer
  whatever fits MDATK's design.
- Severity scale (as before): **critical data loss** > **wrong results** > **crash** > **misleading
  message** > **minor**.

## Summary

27 items: 2 critical data loss, 5 wrong results, 2 crash, 5 misleading message, 13 minor.
20 Verified, 7 Confirmed by reading.

| Id | Area | Severity | Title | Status |
|---|---|---|---|---|
| MDATK-BUG-116 | Script wizard | critical data loss | Opening a step drops the settings of a later MDATK and replaces values it does not know (variant of 086) | Verified |
| MDATK-BUG-117 | Plan writing | critical data loss | Writing a plan follows symbolic links in the plan folder and overwrites files outside it | Verified |
| MDATK-BUG-118 | Amber build, TIP4P/2005 | wrong results | The TIP4P/2005 box keeps TIP4P-Ew's charges when an atoms line ends in white space; broken boxes give tracebacks | Verified |
| MDATK-BUG-119 | Amber build, citations | wrong results | TIP4P-D builds cite the Joung-Cheatham / Li-Merz ions; tleap loads the CHARMM22 ions | Verified |
| MDATK-BUG-120 | Plan, runs | wrong results | Steps that read from a step with errors are still started (master script; `workflow run --step`) | Verified |
| MDATK-BUG-121 | Runs | wrong results | `workflow run` runs scripts written with other settings | Confirmed by reading |
| MDATK-BUG-122 | Amber build, PDB preparation | wrong results | Alternate locations reach tleap twice, SPC / OPC / T3P waters pass, an `HG` ion is dropped as a hydrogen while reported as kept | Verified |
| MDATK-BUG-123 | Step settings | crash | An integer setting of `inf` stops the whole plan (`OverflowError`); a NaN float setting ends in "not enough values to unpack" | Verified |
| MDATK-BUG-124 | Plan writing | crash | One step's generator error stops the whole write: nothing is written (e.g. a group colour `#zz0000` in the VMD step) | Verified |
| MDATK-BUG-125 | Amber build | misleading message | Without `AMBERHOME` and `tleap` the build says "AmberTools data not found under ."; a `tleap` wrapper gives the wrapper's directory | Verified |
| MDATK-BUG-126 | Helix restraints | misleading message | `workflow restraints` prints `ERROR:` and still writes and exits 0; with no pair it writes an empty file, which the step script reports as "did not write" | Verified |
| MDATK-BUG-127 | Amber build, CP library | misleading message | A `parm10.dat` without its five blocks gives `ERROR: list index out of range` | Verified |
| MDATK-BUG-128 | Amber build, PDB preparation | misleading message | "no atoms found" when atoms were found and all removed; an unwritable output gives a traceback | Verified |
| MDATK-BUG-129 | Amber build, NBfix19 | misleading message | With an own CP frcmod, NBfix19's HO-OS pair also reaches the ribose O4' without a word | Confirmed by reading |
| MDATK-BUG-130 | GROMACS conversion | minor | Without ParmEd the conversion ends in a `ModuleNotFoundError` traceback, not the install advice | Verified |
| MDATK-BUG-131 | Amber MD | minor | `TOP="<path>"`: a hand-picked topology path with `$`, a backtick, `\` or `"` names another file | Verified |
| MDATK-BUG-132 | Structure builder | minor | G·U wobble pairs: U's C6 2.87 Å (H6 1.84 Å) from its own O5', wherever the pair is | Verified |
| MDATK-BUG-133 | GROMACS position restraints | minor | `CH` (the builder's C+) and the CCD's L nucleotides get no position restraints | Verified |
| MDATK-BUG-134 | Sequences (`rna.py`) | minor | `ACGUß` is refused naming `S`; a 27th chain is named `[`; residue 0 gives the last base | Verified |
| MDATK-BUG-135 | Plan checks | minor | Files named in settings are looked up relative to the program's working directory (own CP frcmod, libraries, FARFAR2's FASTA / secstruct) | Confirmed by reading |
| MDATK-BUG-136 | Planner, wizard | minor | *New stamp* within the same minute gives the current stamp again | Confirmed by reading |
| MDATK-BUG-137 | Runs | minor | A program the script leaves running with its output redirected runs on outside the run | Verified |
| MDATK-BUG-138 | Windows | minor | Drive paths go into Linux scripts silently, FARFAR2 / SimRNA write `../../D:/...`, plan writes leave `.tmp`, DISANG files get CR LF | Confirmed by reading |
| MDATK-BUG-139 | Step checks | minor | Base pairs with non-ASCII digits, SimRNA keywords such as `ſlope`, a directory as "existing file" pass the checks | Verified |
| MDATK-BUG-140 | OpenMM AMOEBA, L-RNA | minor | The mirror check trusts four forces by name, and its generalized Kirkwood part cannot fail | Verified |
| MDATK-BUG-141 | OpenMM AMOEBA | minor | The GPU / CPU check leaves the worst atom unchecked and compares the total with Σ\|E_group\| | Confirmed by reading |
| MDATK-BUG-142 | OpenMM AMOEBA, tests | minor | The AMOEBA14 "Table 1" test checks the copy of water14.prm, not the paper | Confirmed by reading |

Fixed in a later MDATK, checked and not itemised: see [Fixed since 0.0.4.1](#fixed-since-0041-not-itemised).
Checked and found not to be MDATK defects: see [Checked, not defects](#checked-not-defects).

---------------------------------------------------------------------------------------------------

## 1. Critical data loss

### MDATK-BUG-116 — Opening a step in the script wizard drops the settings of a later MDATK

- **MDBridge ref:** WZ-06 (PRJ-09, owner decision D9 of MDBridge's milestone 5) · **Area:** script wizard ·
  **Severity:** critical data loss · **Status:** Verified (the load and `normalise`); the wizard's call
  Confirmed by reading
- **Variant of:** MDATK-BUG-086 (unknown project keys deleted by the next save), which 0.1.2 fixed for the
  project file: a step's settings still go through `normalise` when the wizard opens the step.
- **Where:** `mdatk/gui/wizard.py:693` (`_load_node`: `node.settings = tool.normalise(node.settings)`, run
  through `host.without_edit` at `:520`, so no edit is recorded); `mdatk/workflows/base.py:217-224`
  (`normalise`: "Invalid values fall back to their default …; unknown keys are dropped").
- **Reproduce:** a project whose amber-build step has a key of a later MDATK and a water model this version
  does not know (`future_option = "from a later MDATK"`, `water = "tip9p"` under
  `[workflow.nodes.settings]`):
  ```python
  from mdatk.config import Project
  from mdatk.workflows.registry import TOOLS
  p = Project.load("p3.mdatk.toml")
  n = p.workflow.nodes[0]
  print(n.settings.get("future_option"), n.settings.get("water"))   # from a later MDATK tip9p
  s = TOOLS[n.tool].normalise(n.settings)                            # what the wizard assigns
  print(s.get("future_option"), s.get("water"))                      # None spce
  ```
  The load keeps both (it only logs `ignoring unknown settings future_option` and the `tip9p` warning); the
  wizard then replaces the node's settings with the normalised copy, and the next save of the project (any
  later edit) writes it.
- **Description:** a project shared with a user of an older MDATK, or written by a later one, loses the
  later settings of every step that is merely opened in the wizard, and a choice value it does not know
  is silently replaced by the default (`tip9p` → `spce`: a different water model on the next write).
- **Suggested fix (MDBridge WZ-06):** keep the step's unknown keys after the known ones, also through
  *Defaults* and undo; show the known options from a normalised copy and store only what the user edits.
  A value the schema refuses stays in the file with a warning instead of being replaced.

### MDATK-BUG-117 — Writing a plan follows symbolic links in the plan folder

- **MDBridge ref:** WP-05 (security review of 2026-11-28) · **Area:** plan writing · **Severity:** critical
  data loss (a crafted plan folder overwrites a file outside it) · **Status:** Verified
- **Where:** `mdatk/workflows/plan.py:773-780` (`_write_text`: `open(path + ".tmp", "w")` follows a link;
  `os.makedirs` and the join follow a linked step folder); used for every generated file, the master script
  and the summary (`:650`, `:658`, `:660`).
- **Reproduce:**
  ```sh
  echo precious > victim.txt
  mkdir -p o/01_amber-build
  ln -s "$PWD/victim.txt" o/01_amber-build/project_01_amber-build_20260101-0000.sh.tmp
  mdatk workflow generate amber-build --input structure=h.pdb --stamp 20260101-0000 --out-dir o
  head -2 victim.txt
  # #!/bin/bash
  # # Amber system build (OL3+CP) - tleap / ParmEd
  ```
  `victim.txt` now holds the generated script (and has mode 755); the script's name in the step folder is
  left as a link to it. A linked step folder (`01_x -> ~/.config/autostart`) writes the step's files there.
- **Description:** a plan folder unpacked from someone else's archive (a shared project, a cluster's
  return) can carry such links; the next *Write* overwrites the files they point to, with no message.
- **Suggested fix (MDBridge WP-05):** create the temporary file with a random name, exclusively and without
  following a link (`O_CREAT | O_EXCL | O_NOFOLLOW`; on Windows `_O_CREAT | _O_EXCL`), and refuse to write a
  plan file when it or any folder between the plan folder and it is a symbolic link or junction
  (`refusing to write through a symbolic link`); the plan folder itself may be a link. MDBridge uses the same
  temporary-file rule for project saves.

## 2. Wrong results

### MDATK-BUG-118 — The TIP4P/2005 box keeps TIP4P-Ew's charges when an atoms line ends in white space

- **MDBridge ref:** AM-05 · **Area:** Amber build, `tip4p2005` helper · **Severity:** wrong results (and
  crash for broken boxes) · **Status:** Verified
- **Where:** `mdatk/workflows/scripts/tip4p2005.py:153` (`re.sub(r"\S+$", charge, ln)`), `:137-142`
  (`body["atoms"]`, `ln.split()[0]`), `:87-93` (`_m_site` divides by the O-H lengths and the bisector),
  `:177` (only `OSError` and `ValueError` are caught).
- **Reproduce** (synthetic `tip4pewbox.off` files in AmberTools' layout; MDBridge's fixtures under
  `tests/data/amber/fixtures/box*`):
  ```python
  from mdatk.workflows.scripts import tip4p2005 as t
  t.main(["boxtrailing/dat/leap/lib/tip4pewbox.off", "out"])     # exit 0
  ```
  `out/tip4p2005box.off`, unit `TIP4P2005BOX`: `"H1" "HW" 0 1 131072 2 1 0.520000` and
  `"EPW" "EP" 0 1 131072 4 0 -1.040000`, the input's charges, not q_H = 0.5564 and q_M = -1.1128. Other
  inputs: no atoms table → `KeyError: 'atoms'` traceback; an empty line in the atoms table → `IndexError:
  list index out of range` traceback; a water whose O-H vector or bisector has zero length →
  `ZeroDivisionError: float division by zero` traceback; a position line with two numbers → `ERROR: not
  enough values to unpack (expected 3, got 2)`.
- **Description:** when an atoms line ends in a space (a hand-edited or regenerated library), `\S+$`
  matches nothing and the line keeps its charge: a box named TIP4P/2005 with TIP4P-Ew charges, built and
  simulated without a word. AmberTools 26's own `tip4pewbox.off` has no trailing white space, so standard
  installations are not affected.
- **Suggested fix (MDBridge AM-05):** replace the last word before any trailing white space (the white space
  kept); refuse broken boxes with messages: `ERROR: TIP4PEWBOX has no atoms table`, `TIP4PEWBOX atoms table:
  line 3 is empty`, `TIP4PEWBOX positions table: line 2 has 2 numbers, expected x y z`, `TIP4PEWBOX water 1:
  an O-H vector or the H-O-H bisector has zero length, so the M site cannot be placed` (exit 1).

### MDATK-BUG-119 — TIP4P-D builds cite the Joung-Cheatham / Li-Merz ions; tleap loads the CHARMM22 ions

- **MDBridge ref:** WG-22 · **Area:** Amber build, citations · **Severity:** wrong results (the citation
  block of every TIP4P-D build and the project's citation list) · **Status:** Verified
- **Where:** `mdatk/workflows/amber.py:733-745` (`resources`: `ions_jc`, `ions_lm126` whatever the water),
  `:86` (TIP4P-D sources `leaprc.water.tip4pd` and adds no ion file).
- **Reproduce:**
  ```sh
  mdatk workflow generate amber-build --input structure=h.pdb --set water=tip4pd --set mg_count=4 --out-dir o
  grep -h "source\|loadamberparams" o/01_amber-build/*.leap   # leaprc.RNA.OL3, leaprc.water.tip4pd, frcmod.cp
  grep -h -A2 "Please cite" o/01_amber-build/*amber-build*.sh
  # # Please cite (AmberTools, ..., TIP4P-D water, Joung-Cheatham monovalent ions, Li-Merz 12-6 divalent ions, ...
  grep -i "loadamberparams" $AMBERHOME/dat/leap/cmd/leaprc.water.tip4pd
  # loadAmberParams frcmod.tip4pd
  # loadAmberParams frcmod.ions_charmm22
  ```
  (AmberTools 26.0; the file's header comment still names the TIP4P-Ew + Joung-Cheatham set.)
- **Description:** with TIP4P-D the Na⁺, K⁺, Cl⁻ and Mg²⁺ parameters are CHARMM22's (Beglov & Roux 1994),
  which `leaprc.RNA.Shaw` (DESRES) also loads; the build cites papers whose parameters it does not use and
  omits the one it does.
- **Suggested fix (MDBridge WG-22):** with TIP4P-D and ions, cite a resource `ions_charmm22` (Beglov D.,
  Roux B., J. Chem. Phys. 1994, 100, 9050-9063) instead, and say so in the water check (`TIP4P-D:
  leaprc.water.tip4pd loads the CHARMM22 ion parameters (frcmod.ions_charmm22, Beglov & Roux 1994) for Na⁺,
  K⁺, Cl⁻ and Mg²⁺, not the Joung-Cheatham / Li-Merz sets`; with Mg²⁺ 12-6: `Mg²⁺ with the 12-6 model is
  CHARMM22's (microMg / nanoMg replace it)`). With DESRES and another water model, that model's leaprc sets
  the ions again, so the citation follows the water.

### MDATK-BUG-120 — Steps that read from a step with errors are still started

- **MDBridge ref:** WG-02 (master script), WR-01 (selection) · **Area:** plan, runs · **Severity:** wrong
  results (a step runs on files an earlier run left, or on none) · **Status:** Verified
- **Where:** `mdatk/workflows/plan.py:669-700` (`master_script`: a step with errors gets
  `#   (not written: the step has errors)`, every later step its `bash` line); `mdatk/cli.py:1085-1107`
  (`_run_plan_scripts`: `broken` is taken from the selected steps only).
- **Reproduce:**
  ```sh
  printf '[inputs]\n' > p.mdatk.toml
  mdatk workflow template amber -p p.mdatk.toml
  mdatk workflow write --force -p p.mdatk.toml
  grep -v '^$' MDATK_output/project_workflow/project_00_plan_*.sh | tail -6
  # # 01 · Amber · system build
  # #   (not written: the step has errors)
  # # 02 · Amber · helix restraints
  # #   (not written: the step has errors)
  # # 03 · Amber · MD stages
  # bash "03_amber-md/project_03_amber-md_20261208-1801.sh"
  mdatk workflow run -p p.mdatk.toml --step 3
  # ==== step 03: 03 · Amber · MD stages - bash project_03_amber-md_20261208-1801.sh (...)
  ```
  Step 03 reads 01's topology and coordinates and 02's DISANG file; neither the master script nor the run
  of step 03 alone says so (the run then stopped here only because pmemd was not installed). A full `workflow
  run` leaves 03 out (0.1.0's rule), the master script and a run of a selection do not.
- **Suggested fix (MDBridge WG-02, WR-01):** the master script writes `#   (not run: reads from 01 · Amber ·
  system build, which has errors)` instead of the `bash` and "run separately" lines of every step that reads,
  directly or through other steps, from a step with errors; a run leaves out every selected step with a step
  with errors upstream, selected or not, with 0.1.0's line `<label>: not started (it reads from a step with
  errors)`, and exits 1. One relation (`brokenSources`, `readersOf`) serves both.

### MDATK-BUG-121 — `workflow run` runs scripts written with other settings

- **MDBridge ref:** WG-13 · **Owner decision** (MDBridge D14 of milestone 7) · **Area:** runs ·
  **Severity:** wrong results · **Status:** Confirmed by reading
- **Where:** `mdatk/workflows/runner.py:178-184` (`plan_jobs`: "The main scripts of the plan's steps …
  (written or not)"), `:546-560` (`run_script` runs the file on disk; only a missing file is an error,
  `:559`).
- **Description:** after a setting is changed and the plan not written again, *Run* (RNAdo) and `workflow
  run` start the old script under the new step's title, log it as the step's run and cite the new settings'
  resources. 0.1.4's superseded runs and adopted steps do not change this.
- **Suggested fix (MDBridge WG-13):** before a run, generate every selected step's files and compare them
  with the disk, with the program's version and dates masked (files written on another day or by another
  version still count as the same): a step whose file differs is `step NN: its files on disk were written
  with other settings; write the plan first`, one whose files are missing `step NN: its files are not
  written yet; write the plan first`, and nothing runs (`error: nothing was run (use --force to run the
  scripts on disk anyway)`).

### MDATK-BUG-122 — The Amber build's PDB preparation: alternate locations, other waters, `HG`

- **MDBridge ref:** WG-25 d, e, f (f: owner decision D5 of milestone 8) · **Area:** Amber build,
  `prep_pdb` · **Severity:** wrong results (tleap fails on duplicate atoms or builds waters as solute) ·
  **Status:** Verified
- **Where:** `mdatk/workflows/scripts/prep_pdb.py:20` (`WATERS`), `:39-44` (`is_hydrogen`: a blank element
  column and a name starting with H or D), `:117-142` (the ion is counted as kept before the hydrogen test
  drops it), `:109-151` (no alternate-location handling).
- **Reproduce:** a PDB with a residue in two alternate locations, an `SPC` water and a mercury ion whose
  element column is blank:
  ```
  ATOM      1  C4'   G A   1       1.000   0.000   0.000  1.00  0.00           C
  ATOM      2  N9 A  G A   1       2.000   0.000   0.000  1.00  0.00           N
  ATOM      3  N9 B  G A   1       2.100   0.000   0.000  1.00  0.00           N
  HETATM    4  O   SPC W   1      10.000   0.000   0.000  1.00  0.00           O
  HETATM    5  HG   HG M   1      20.000   0.000   0.000  1.00  0.00
  ```
  ```python
  from mdatk.workflows.scripts import prep_pdb as t
  t.main(["prep_in.pdb", "prep_out.pdb"])
  # prep_out.pdb: 4 atoms in 3 chain(s); removed 1 hydrogens, 0 5'-phosphate atoms, 0 water atoms
  # kept the ions of the input: 1 HG (tleap builds them; the ions the build adds come on top)
  ```
  The output has both `N9 A` and `N9 B` and the SPC water; the HG ion is gone, counted as a hydrogen, while
  the next line says it was kept.
- **Description:** crystal structures with alternate locations give tleap duplicate atoms; waters named
  SPC, OPC, T3P, T4P, TIP4, TIP5 … (`pdbtools._WATER` knows them) are passed on as residues; any ion whose
  element column is blank and whose name starts with H (Hg²⁺, `HO`, `HF`) is deleted. 0.1.4's PDB hygiene
  step handles alternate locations when the user adds it before the build; the build's own preparation does
  not. The contradictory ion message is new in 0.1.4 (the ion summary).
- **Suggested fix (MDBridge WG-25):** (d) water is also every name of `pdbtools._WATER` and of an
  independent water-residue table; (e) where the element of a (residue, atom) pair is known from a residue
  table (the CCD's one-atom components, Amber / CHARMM ion residues) that element decides, so `HG` in `HG`
  stays (cysteine's HG is still a hydrogen); (f) keep the first alternate location ("", "A" or "1"), blank
  column 17, remove the others before the chain logic and count them (`, N alternate-location atoms`).

## 3. Crash

### MDATK-BUG-123 — Non-finite numbers in step settings

- **MDBridge ref:** WG-11 (**Owner decision** D13 of MDBridge's milestone 7: refuse non-finite numbers),
  WG-12 · **Area:** step settings · **Severity:** crash (the whole plan of a project with `inf` cannot be
  checked or written) · **Status:** Verified
- **Where:** `mdatk/workflows/schema.py:88-98` (`Option.coerce`: `float(value)` accepts `nan` / `inf`;
  `int(number)` raises `OverflowError` for infinity, which no caller catches; a NaN fails no range check).
- **Reproduce:**
  ```sh
  mdatk workflow generate amber-md --set stages.0.maxcyc=inf --out-dir o
  # error: OverflowError: cannot convert float infinity to integer (set MDATK_DEBUG=1 for the traceback)
  # a project file with `maxcyc = inf` (valid TOML) in a stage:
  mdatk workflow check -p pinf.mdatk.toml
  # error: OverflowError: cannot convert float infinity to integer (set MDATK_DEBUG=1 for the traceback)
  mdatk workflow generate amber-build --input structure=h.pdb --set buffer=nan --out-dir o
  # error: not enough values to unpack (expected 2, got 1)
  mdatk workflow generate amber-build --input structure=h.pdb --set buffer=inf --out-dir o
  # error: buffer: must be <= 50
  ```
- **Description:** `--set stages.0.maxcyc=nan` is refused with Python's `ValueError` text (`cannot convert
  float NaN to integer`), but `inf` or `1e400` is an `OverflowError` that stops the planner for the whole
  plan; NaN in a float setting passes every check and the
  generator then fails with a message that names nothing.
- **Suggested fix (MDBridge WG-11, WG-12):** refuse non-finite numbers in `coerce`: `buffer: expected a
  finite number, got nan` (inf, -inf); give infinity for an integer as `cannot convert float infinity to
  integer`, the same `ValueError` path as NaN; a project's value falls back to the default with that warning.

### MDATK-BUG-124 — One step's generator error stops the whole write

- **MDBridge ref:** WP-01, GV-01 · **Area:** plan writing, VMD step · **Severity:** crash (nothing is
  written) · **Status:** Verified
- **Where:** `mdatk/workflows/plan.py:573-583` (`generate`) and `:749-752` (`generate_step`) call the tool's
  `generate` without the `except Exception` that `:405-408` gives `check` and `output_values` ("a generator
  bug must not break the planner"); `:339` and `:190-192` call `input_ports` / `output_ports` without it.
  The trigger here: `mdatk/workflows/vmd.py:91-95` (`_hex_rgb`: `int(c[k:k + 2], 16)` for any six
  characters).
- **Reproduce:** a project with a residue group coloured `#zz0000` (a hand-edited file):
  ```sh
  printf '[[groups]]\nname = "stem"\nresidues = "1-4"\ncolor = "#zz0000"\n' > g2.mdatk.toml
  mdatk workflow template farfar2-amber -p g2.mdatk.toml
  mdatk workflow write --force -p g2.mdatk.toml
  # error: invalid literal for int() with base 16: 'zz'
  find . -name '*.sh'          # nothing: no step, no master script, no summary
  ```
- **Description:** a failure in one step's generator (here the VMD step's colour) or in a step's ports
  leaves the planner, the wizard or `workflow write` without any file, with a Python message that does not
  name the step; with `--force` the user expects the other steps to be written.
- **Suggested fix (MDBridge WP-01, GV-01):** report a failure of the ports like one of `check`, and one of
  `generate` as the skipped step's reason `internal error while writing this step: <text>`; write the other
  steps, the master script (`#   (not written: internal error while writing this step)`) and the summary.
  The colour: a value that is not `#` and six hexadecimal digits is drawn grey, as other lengths already are.

## 4. Misleading message

### MDATK-BUG-125 — Without AMBERHOME and tleap: "AmberTools data not found under ."

- **MDBridge ref:** WG-33 (docs/installing.md work, W1-C), and the W1-B note on wrapper scripts · **Area:**
  Amber build script · **Severity:** misleading message · **Status:** Verified
- **Where:** `mdatk/workflows/amber.py:1874-1877` (the AmberTools lines of the build script):
  `AMBERHOME="${AMBERHOME:-$(dirname "$(dirname "$(readlink -f "$(command -v tleap)")")")}"`, then
  `ERROR: AmberTools data not found under $AMBERHOME; set AMBERHOME`.
- **Reproduce** (those two lines in a file `amberhome.sh`):
  ```sh
  env -i PATH=/usr/bin:/bin bash amberhome.sh
  # ERROR: AmberTools data not found under .; set AMBERHOME
  # tleap on PATH is a wrapper script (an HPC module's or a site's), not a link into AmberTools:
  env -i PATH=$PWD/site/modules/bin:/usr/bin:/bin bash amberhome.sh
  # ERROR: AmberTools data not found under /…/site/modules; set AMBERHOME
  ```
- **Description:** with neither, `dirname` of an empty path is `.`, so the message names the step folder as
  if it were the AmberTools tried. With a wrapper, `readlink -f` resolves links only, so the guess is the
  wrapper's parent folder; the message is right to say "set AMBERHOME" but does not say that the guess came
  from a wrapper.
- **Suggested fix (MDBridge WG-33):** one line before the guess:
  `[ -n "${AMBERHOME:-}" ] || command -v tleap > /dev/null || { echo "ERROR: AmberTools not found:
  AMBERHOME is not set and tleap is not on PATH; set AMBERHOME or put tleap on PATH" >&2; exit 1; }`; an
  `AMBERHOME` without the data keeps MDATK's message. (A wrapper could be named too: `… under X (guessed from
  the tleap at Y)`; MDBridge has not done that.)

### MDATK-BUG-126 — `workflow restraints` prints an error and still writes and exits 0

- **MDBridge ref:** WG-24, WG-28 · **Area:** helix restraints · **Severity:** misleading message ·
  **Status:** Verified
- **Where:** `mdatk/cli.py:1210-1228` (`cmd_workflow_restraints`: issues are printed, the file is written,
  `return 0`); `mdatk/workflows/amber.py:307` (no restrainable pair is a warning of the step);
  `mdatk/workflows/base.py:420-422` (`require_file` tests `-s`).
- **Reproduce** (`rna.parm7`: any RNA duplex topology; MDBridge's `tests/data/restraints/topologies`):
  ```sh
  mdatk workflow restraints --top rna.parm7 --sequence "GCAUGGCAUC GAUGCCAUGC" \
      --dotbracket "(((((((((( ))))))))))" --r 3.7 2.7 3.2 2.3 -o r1.dist; echo $?
  # ERROR: restraint distances must satisfy r1 ≤ r2 ≤ r3 ≤ r4
  # { ..., "pairs": 10, "restraints": 26 }
  # 0
  mdatk workflow restraints --top rna.parm7 --sequence "GCAUGGCAUC GAUGCCAUGC" \
      --dotbracket ".......... .........." -o r2.dist; echo $?; wc -c < r2.dist
  # WARNING: the secondary structure contains no restrainable base pairs
  # 0
  # 0
  ```
  In a plan, the second case is a warning of the amber-restraints step; its helper writes the empty file and
  the script then stops with `ERROR: … did not write …dist`, which suggests the helper failed.
- **Suggested fix (MDBridge WG-24, WG-28):** an error issue or zero restraints ends with status 1 and writes
  nothing (an existing file is left as it was), the no-pairs case as `ERROR: the secondary structure
  contains no restrainable base pairs`; in the planner nothing to restrain is an error of the step
  (`nothing to restrain: the secondary structure has no base pairs` / `… contains no restrainable base
  pairs`), so the script is not written to fail.

### MDATK-BUG-127 — A `parm10.dat` without its five blocks: `ERROR: list index out of range`

- **MDBridge ref:** AM-04 · **Area:** Amber build, `cp_retype` helper · **Severity:** misleading message ·
  **Status:** Verified
- **Where:** `mdatk/workflows/scripts/cp_retype.py:60-71` (`_parm_sections` takes blocks 0-4 of the
  blank-line split), `:155` (`IndexError` caught and printed as is).
- **Reproduce:** `python3 -c "…cp_retype.main(['shortparm', 'out'])"` on an AMBERHOME tree whose
  `dat/leap/parm/parm10.dat` has three blocks: `ERROR: list index out of range`, exit 1.
- **Suggested fix (MDBridge AM-04):** `ERROR: parm10.dat: 3 of the blocks MASS, BOND, ANGLE, DIHE and
  IMPROPER (separated by blank lines) found; not an Amber parm*.dat file`. Fragile spots MDBridge kept (no
  wrong output on AmberTools 26's files): four blocks and a trailing blank line give an empty IMPROPER block;
  a dihedral key repeated apart from its group gets no CP variants; an improper whose reverse came first is
  left out; `lj_1264_pol_cp.dat` repeats an OP row that AmberTools 26's `lj_1264_pol.dat` already has (same
  value).

### MDATK-BUG-128 — PDB preparation: "no atoms found" when atoms were found; traceback for the output

- **MDBridge ref:** WG-25 g, h · **Area:** Amber build, `prep_pdb` · **Severity:** misleading message ·
  **Status:** Verified
- **Where:** `mdatk/workflows/scripts/prep_pdb.py:177-183` (`no atoms found in X` whenever no atom is
  left), `:184-185` (the output is opened outside the `try` of `:170-175`).
- **Reproduce:**
  ```python
  t.main(["prep_allremoved.pdb", "x.pdb"])     # a file of one water (O and H1)
  # ERROR: no atoms found in prep_allremoved.pdb
  t.main(["prep_in.pdb", "nodir/out.pdb"])
  # Traceback … FileNotFoundError: [Errno 2] No such file or directory: 'nodir/out.pdb'
  ```
- **Suggested fix (MDBridge WG-25 g, h):** keep the message for a file without ATOM / HETATM records;
  otherwise `ERROR: no atoms left in X: all N atom records were removed (H hydrogens, P 5'-phosphate atoms, W
  water atoms[, …])`; an output that cannot be written prints `ERROR: <OSError text>` and exits 1, as an
  unreadable input does.

### MDATK-BUG-129 — With an own CP frcmod, NBfix19's HO-OS pair also reaches the ribose O4'

- **MDBridge ref:** AM-03 · **Owner decision** (MDBridge, 2026-11-29: keep the masks, warn) · **Area:**
  Amber build, NBfix19 · **Severity:** misleading message (a missing warning) · **Status:** Confirmed by
  reading
- **Where:** `mdatk/workflows/amber.py:127` (`changeLJPair @%HO @%OS 3.03 0.01`), `:1173-1176` (the O4'
  warning exists for DNA only).
- **Description:** with *CP parameters: Own frcmod file* the RNA keeps Amber's types, and RNA.lib types the
  ribose O4' OS as well as the bridging O3' / O5'. The NBfix19 pair on `@%OS` therefore also changes every
  HO-O4' pair, which the published pairs (the bridging OR and non-bridging OP oxygens of the CP topology,
  the Supporting Information's `parmed_NBfix19.in`) leave out; the retyped CP library (the default) keeps it
  to O3' / O5'.
- **Suggested fix (MDBridge AM-03):** keep the masks (narrowing them needs a new LJ type for O3' / O5') and
  warn after the CP checks: `with an own CP frcmod the NBfix19 pair 'changeLJPair @%HO @%OS' also acts on
  the ribose O4' (atom type OS, as O3' and O5'), which the published pairs (bridging and non-bridging
  phosphate oxygens, @%OR / @%OP of the CP library) leave out; the retyped CP library keeps it to O3' / O5'`.

## 5. Minor

### MDATK-BUG-130 — Without ParmEd the GROMACS conversion ends in a traceback

- **MDBridge ref:** WG-27 · **Status:** Verified
- **Where:** `mdatk/workflows/scripts/amber2gmx.py:139` (`import parmed as pmd` inside `main`, uncaught).
- **Reproduce:** `…amber2gmx.main(["a.parm7", "a.rst7", "o.top", "o.gro"])` with a `python3` that has no
  ParmEd: `ModuleNotFoundError: No module named 'parmed'` with its traceback; the module's docstring has the
  advice the user needs.
- **Suggested fix (MDBridge WG-27):** `ERROR: the conversion needs ParmEd, which <python3> cannot import
  (<reason>): install it (pip install parmed) or run this script in the AmberTools environment`, exit 1.

### MDATK-BUG-131 — `TOP="<path>"`: a hand-picked topology path with shell characters names another file

- **MDBridge ref:** WC-04 (owner decision of 2026-11-29) · **Status:** Verified
- **Where:** `mdatk/workflows/amber.py:3204` (`f'TOP="{top}"'`; 0.1.0 quotes the other hand-picked paths
  with `shell_quote`).
- **Reproduce:** a topology at `w/$HOME "b"/sys.parm7`:
  ```sh
  mdatk workflow generate amber-md --input coordinates=s.rst7 --input 'topology=w/$HOME "b"/sys.parm7' \
      --input restraints=r.dist --out-dir o
  grep '^TOP=' o/01_amber-md/*amber-md*.sh   # TOP="/…/w/$HOME "b"/sys.parm7"
  # in bash that is: /…/w//root b/sys.parm7
  ```
- **Suggested fix (MDBridge WC-04):** write such a path through `shell_quote` (`TOP='/data/$run "b"/sys.parm7'`)
  and keep `TOP="<path>"` for every other path, so only the scripts that were wrong change.

### MDATK-BUG-132 — G·U wobble pairs: U's C6 2.87 Å from its own O5'

- **MDBridge ref:** CH-26 (the 0.1.3 audit's "G·U caveat"; **Owner decision** of 2026-12-05 to fix it) ·
  **Status:** Verified
- **Where:** `mdatk/builder.py:186-191` (`WOBBLE_TURN = {"G": -11.8, "U": 8.7}`: in-plane turns about C1'),
  unchanged since 0.1.3.
- **Reproduce:**
  ```python
  from mdatk import builder
  t = builder.build_helix("GGUAGCUACC", partner="GGUAGUUACC", hydrogens=True)   # G·U at A5·B6
  # U B6: C6-O5' 2.87 Å, H6-O5' 1.84 Å   (the Watson-Crick U's: 3.24 / 2.20 Å)
  t = builder.build_helix("GGUAGCUACC", partner="GGUAGCUACU", hydrogens=True)   # G·U at the 3' end
  # U B10: C6-O5' 2.87 Å, H6-O5' 1.84 Å
  ```
- **Description:** the in-plane turn turns the U against its own sugar (O4'-C1'-N1 100.4°, crystal
  106-109°); in all 120 neighbourhoods of a G·U or U·G pair (each pair type on either side, both ends, 5'-OH
  and 5'-phosphate) MDBridge found a close contact (least margin -0.131 Å; beside a stacked purine G's
  minor-groove edge comes within 2.95-2.97 Å too). In the 6 crystal G·U pairs of the same 13 structures U
  C6-O5' is 3.14-3.31 Å.
- **Suggested fix (MDBridge CH-26):** move each wobble nucleotide by three turns fitted to the crystal pairs
  (in-plane about C1', about the glycosidic bond, and the whole nucleotide about its P-P line, which keeps
  both O3'-P links): G -9.3° / -7.8° / -1.7°, U 4.4° / -0.1° / 2.3°. Result: no contact in the 120
  neighbourhoods (least margin +0.048 Å), U C6-O5' 3.05 Å, H6-O5' 2.02 Å, G O6-U N3 2.78 Å (crystal 2.80 ±
  0.08), G N1-U O2 2.89 Å (2.88 ± 0.08), U O4'-C1'-N1 104.5°. The fit is in MDBridge's
  `tools/derive_arna_unit.py` (`fit_wobble`), MDATK 0.1.3's tool ported.

### MDATK-BUG-133 — `CH` and the CCD's L nucleotides get no GROMACS position restraints

- **MDBridge ref:** WG-26 · **Status:** Verified
- **Where:** `mdatk/workflows/scripts/gmx_posre.py:15-23` (`is_nucleic`: A C G U T with Amber's prefixes and
  suffixes).
- **Reproduce:** `is_nucleic` gives `True` for G, RG5, LDA, DT3, LG, LDG5 and `False` for `CH`, `0A`, `0C`,
  `0DA`, `PSU`.
- **Description:** since 0.1.3 the builder writes the C+ of G·C+ Hoogsteen pairs as `CH` and the Amber
  build asks for a library with a CH unit; a topology built that way runs its CH unrestrained in every stage
  with `-DPOSRES`.
- **Suggested fix (MDBridge WG-26):** also accept the nucleotides of the CCD extracts beyond A C G U T
  (`CH`; the L-ribonucleotides 0A 0C 0G 0U; the L-deoxyribonucleotides 0DA 0DC 0DG 0DT; with terminal digits
  and N as the others), from data, not by hand.

### MDATK-BUG-134 — `rna.py`: wrong character named, a 27th chain `[`, residue 0 is the last base

- **MDBridge ref:** RNA-01, RNA-02, RNA-03 · **Status:** Verified
- **Where:** `mdatk/workflows/rna.py:151` (`.upper()` with Unicode rules before the character check),
  `:148-160` (`chr(next_id)` past `Z`), `:58-59` (`base`: `self.sequence[resnum - 1]`).
- **Reproduce:**
  ```python
  from mdatk.workflows import rna
  rna.parse_sequence("ACGUß")   # sequence contains characters other than A, C, G, U: S
  rna.parse_sequence("ACGUé")   # ...: É
  rna.parse_sequence(" ".join(["G"] * 27))[-1].id   # '['
  m = rna.build_model("GACUC", "....."); m.base(0), m.base(-1)   # ('C', 'U')
  rna.build_model("", "((...))").base(1)   # IndexError: string index out of range
  ```
- **Suggested fix (MDBridge RNA-01 … 03):** upper-case ASCII letters only and name other characters as
  typed (`...: ß`); continue chain ids with a-z and 0-9 and refuse a 63rd chain (`too many chains: at most 62
  (chain ids A-Z, a-z, 0-9)`); `residue N is not in the sequence (M residues)`.

### MDATK-BUG-135 — Files named in settings are looked up relative to the program's working directory

- **MDBridge ref:** AM-01, MO-01 · **Status:** Confirmed by reading
- **Where:** `mdatk/workflows/amber.py:2114-2126` (`_lib_paths`: the name as given first, then
  `ctx.folder` relative to the working directory, then the step folder under the plan root),
  `:2196-2199` (`_frcmod_new_types`: the working directory and `ctx.folder` only);
  `mdatk/workflows/farfar2.py:252-253` (`open(path)` of the FASTA and secstruct files when *Write FASTA and
  secstruct* is off; the flags give them to rna_denovo relative to the step folder).
- **Description:** the plan-time checks (an own CP frcmod's new types, the units of extra libraries,
  FARFAR2's model and box length) depend on where RNAdo or the command was started: the same project gives
  other issues, or the model of another file.
- **Suggested fix (MDBridge AM-01, MO-01):** look a relative name up in the plan folder and the step folder
  there (an absolute one as it is); FARFAR2: read only the step's own inputs at plan time, and treat a
  named file the planner cannot place as unreadable (no model, *All helix residues* asks for a secondary
  structure).

### MDATK-BUG-136 — *New stamp* within the same minute gives the current stamp again

- **MDBridge ref:** WG-15, WZ-08 · **Status:** Confirmed by reading
- **Where:** `mdatk/workflows/naming.py:41-42` (`new_stamp`: the current minute, `%Y%m%d-%H%M`, `:32`);
  `mdatk/gui/planner.py:1817-1819` (*New stamp*) and `mdatk/gui/wizard.py:876-877` assign it without comparing.
- **Description:** a second click within the minute of the current stamp, or after the clock was set back,
  keeps the stamp, so the next write overwrites the files the tooltip ("files written before keep their
  names") promises to keep. Since 0.1.4 a complete run is moved into `superseded/` first (the default), so
  the loss is limited to written scripts and partial runs.
- **Suggested fix (MDBridge WG-15):** `newStampAfter(now, current)`: the stamp of `now`, or the minute after
  `current` when that is not later.

### MDATK-BUG-137 — A program the script leaves running with its output redirected runs on outside the run

- **MDBridge ref:** WG-16 (the part 0.1.0 did not fix) · **Status:** Verified
- **Where:** `mdatk/workflows/runner.py:574-637` (`run_script` returns when the script has exited and its
  output is closed; the cancel signals the group only while the run lasts, `:583-592`).
- **Reproduce:**
  ```python
  # bg.sh: ( sleep 5; echo done > bg_done.txt ) > /dev/null 2>&1 &  ;  echo started
  code, out = runner.run_script("bg.sh", on_line=lambda l: None)
  # returned after 0.0 s, code 0, output 'started'; background program done yet: False  (done 6 s later)
  ```
- **Description:** a setup command or user script that starts a program in the background with its output
  redirected (`nohup pmemd … > log 2>&1 &`) makes the step "done" while the program runs; the next step
  starts on its incomplete files, and *Cancel* no longer reaches it.
- **Suggested fix (MDBridge WG-16):** keep the script's process group (Windows: its job object) until no
  process of it is left: the run and the next script wait for such programs and a cancel ends them;
  processes that leave the group (`setsid`, daemons) are not followed.

### MDATK-BUG-138 — Windows: paths in Linux scripts, `../../D:/`, `.tmp` left behind, CR LF DISANG files

- **MDBridge ref:** WG-17, MO-04, WG-14 (variant of MDATK-BUG-105 for plan files), WC-05 · **Status:**
  Confirmed by reading (MDATK's Windows build; not run)
- **Where:** `mdatk/workflows/plan.py:374` (hand-picked paths made absolute with `os.path.abspath`, a drive
  path on Windows, written into bash scripts without a word); `mdatk/workflows/farfar2.py:400-403` and
  `mdatk/workflows/simrna.py:331-335` (every path not starting with `/` gets `../../`: `-s
  ../../D:/data/helices.pdb`); `mdatk/workflows/plan.py:773-780` (`os.replace` without the retry of
  `projectfile.replace_file`, `.tmp` left on failure); `mdatk/cli.py:1224` (`workflow restraints` opens the
  DISANG file in text mode: CR LF on Windows, which pmemd on Linux reads into its namelist values).
- **Suggested fix (MDBridge):** a warning per input whose path is a drive or share path, `Topology (parm7):
  a Windows path in a script for Linux / WSL: C:/data/sys.parm7; copy the file next to the plan or give its
  Linux path` (WG-17); a drive letter followed by `/` or `\` counts as absolute (MO-04); plan files written
  with the project files' helper (rename retried for 2 s while the file is busy, no `.tmp` left, WG-14);
  the DISANG file written with LF (WC-05).

### MDATK-BUG-139 — Checks that pass what the programs cannot read

- **MDBridge ref:** MO-02, RF-04 · **Status:** Verified
- **Where:** `mdatk/workflows/rnamake.py:17` (`BP_RE` with `\d`), `mdatk/workflows/simrna.py:205`
  (`.upper()`), `mdatk/workflows/misc.py:54` (`os.path.exists`).
- **Reproduce:** `rnamake.BP_RE.match("A٢٢٢-A251")` matches; `"ſlope".upper() == "SLOPE"`, so the SimRNA
  restraint line passes; an *Existing file* step whose path is a directory gets no warning and passes the
  directory on as a file.
- **Suggested fix (MDBridge):** ASCII digits and ASCII upper case, so such settings get the step's existing
  error / warning (`'A٢٢٢-A251' is not a base pair like A222-A251`, `restraint line not understood: ...`);
  the existing-file check asks for a file (`file not found (yet): <path>` for a directory too).

### MDATK-BUG-140 — The AMOEBA L-RNA mirror check trusts four forces by name; its GK part cannot fail

- **MDBridge ref:** `docs/specs/m9-plan.md` 5.4 item 1 (a) and (b); **Owner decision** D11 (b) of MDBridge's
  milestone 9 · **Area:** OpenMM step, AMOEBA with L-RNA · **Status:** Verified (OpenMM 8.3.1)
- **Where:** `mdatk/workflows/scripts/openmm_md.py:1789-1791` (`EVEN_COMPOUND`), `:2012-2015` (a force whose
  name is in it is skipped), `:1981-1986` (generalized Kirkwood: `sorted(atoms)[:1]`, one atom, and
  `getParticleParameters` returns scalars by OpenMM's API).
- **Reproduce** (the helper's own `load_structure`, `amoeba_system` and `mirror_problems` on an L strand
  GACU built by MDATK with hydrogens; amoeba2018.xml of OpenMM 8.3.1): the pi-torsion's energy function made
  odd, the name kept:
  ```python
  f.setEnergyFunction(f.getEnergyFunction().replace("2*k*sin(phi)^2", "2*k*sin(phi)", 1))   # AmoebaPiTorsion
  H.mirror_problems(system, range(system.getNumParticles()))   # []
  # pi-torsion energy: structure 0.0593, mirror image -0.0593 kcal/mol
  ```
  With `solvent = gk`: every per-particle parameter of the `AmoebaGeneralizedKirkwoodForce` is a `float`
  (`[-0.55194 e, 0.15656 nm, 0.69, 0.15656 nm, 0.0]`), so the test is always empty.
- **Description:** today's amoeba2018 forces are mirror-symmetric (the pi-torsion is `sin(phi)^2`, the
  out-of-plane bend uses `pointangle`, which is never negative), so no L-RNA result is wrong now; but a
  force-field file that changed one of the four forms under the same name would pass, and the GK branch
  gives an assurance it cannot test. MDATK's numeric mirror test (`tests/test_openmm_amoeba_run.py`) runs
  offline only.
- **Suggested fix (MDBridge, planned under D11):** keep the parameter check and add a numeric one in setup:
  the L residues' system in vacuum, energies by force group and forces at the structure and its mirror image
  (x → -x), equal to 1e-9 relative with mirrored forces; it catches any term whatever its name.

### MDATK-BUG-141 — The AMOEBA GPU / CPU check: worst atom unchecked, total against Σ|E_group|

- **MDBridge ref:** `docs/specs/m9-plan.md` 5.4 item 2; **Owner decision** D11 (b) · **Status:** Confirmed
  by reading
- **Where:** `mdatk/workflows/scripts/openmm_md.py:1079-1123` (`reference_check`), `:2596` (tolerance
  1e-3).
- **Description:** (1) the largest per-atom force difference is logged (`:1112-1115`) but not checked: the
  RMS criterion dilutes one atom's error by √N, so in an 84 000-atom box one atom's force wrong by about
  5 kcal/mol/Å passes against an RMS force of 20 kcal/mol/Å (5 / √84 000 / 20 ≈ 9e-4 < 1e-3). (2) The total
  is compared with 1e-3 × Σ|E_group| (`:1104-1109`), looser than |E_total| and adding nothing to the group
  checks. (3) 1e-3 of a water box's electrostatic energy is hundreds of kcal/mol: the check catches broken
  kernels and drivers, not subtle errors.
- **Suggested fix (MDBridge, planned under D11):** keep 1e-3 as the stop (no false stops on correct GPUs);
  add a warning tier (1e-5 relative per group energy, 1e-4 for the RMS force, the worst atom against the RMS
  force); compare the total with |E_total|; measure CPU-against-Reference and GPU-against-Reference, then
  tighten the stop to what the measurements support.

### MDATK-BUG-142 — The AMOEBA14 "Table 1" test checks the copy of water14.prm, not the paper

- **MDBridge ref:** `docs/specs/m9-plan.md` 5.4 item 3; **Owner decision** D11 (b) · **Status:** Confirmed
  by reading
- **Where:** `tests/test_openmm_amoeba.py:582-609` (`LAURY_TABLE_1`, "as the owner of this step read it: …
  (Tinker's traceless convention, the prm's numbers)", compared with `tinker_water(WATER14_PRM)`);
  `mdatk/workflows/scripts/openmm_md.py:1767-1787` (`WATER14_PRM`).
- **Description:** the expected values equal the embedded prm lines, so the test confirms the parsing of
  the copy, not the prm against Laury et al. 2015 Table 1; a convention difference (Tinker's prm holds
  quadrupoles three times the values the energy uses; R0 as an R-min diameter; the angle constant's units;
  the H van der Waals reduction 0.8028 against AMOEBA03's 0.91; whether water14.prm's global keywords equal
  amoebabio18's) would pass. Not checked against the paper here (it was not read for this report).
- **Suggested fix (MDBridge, planned under D11):** have someone who reads the paper, not the prm, record
  Table 1 and its conventions; keep the 18 parameter lines as a data source with their provenance and
  licence, and test the helper's text against that extract.

---------------------------------------------------------------------------------------------------

## Fixed since 0.0.4.1 (not itemised)

Defects of 0.0.4.1 that MDBridge recorded since 2026-11-27 and that a later MDATK had already fixed
(MDBridge follows that version's design where it ports them); all checked fixed in 0.1.4.1.

| MDBridge id | Defect in 0.0.4.1 | Fixed in |
|---|---|---|
| GV-02 | VMD step dropped a residue group's chain (`A:30-40` selected both strands) | 0.0.10 |
| WG-25 b, c | Rosetta VRT / XXX residues passed to tleap; an empty model-check slot reported as "no atoms found" | 0.0.12 |
| WG-25 a, WR-04 | A phosphate-only residue at a chain start deleted and the next nucleotide kept its 5'-phosphate; conda not found from a desktop launch | 0.0.13 |
| WR-03 | Scripts started from a desktop-menu launch missed `~/.bashrc`'s set-up | 0.0.14 |
| PL-02, PL-03 | *Delete connection* deleted the previously selected box; *Arrange* overlapped tall boxes | 0.0.15 |
| WG-23 | Helix restraints failed on every DNA build (`DT` vs U) and read `LDG` as `DG` | 0.0.16 |
| WG-01, WG-04 … WG-10, WG-19, WG-20, WG-21 | Unquoted hand-picked paths; segmented stages ramped again; stage / segment name clash; default restraint mask by (chain, number); all FARFAR2 / SimRNA runs failing gave status 0; SimRNA's silent `ls` exit; earlier outputs reused (clusters, models, designs, VMD frames); secondary-structure file without sequence; models ≥ 100 not annotated; no trajectory without clustering; L-DNA without position restraints | 0.1.0 |
| WG-02 (run), WG-16 (cancel), WR-05 | `workflow run` started readers of a step with errors; a cancel after the script ended did nothing; a cancel between scripts started the next | 0.1.0 (the master script and selections: 120; redirected programs: 137) |
| WG-03, WC-03, WZ-07, PL-04 / WZ-09 | Two steps writing one file only noted; `workflow template` read and saved the project in two steps; the wizard did not follow the plan; *Open folder* failed silently | 0.1.2 |
| AM-02 / AM-06, CH-23, CH-24, CH-25 | NBfix19 cited with the gHBfix19 paper only; the planner step did not cite the triple-helix sources; CH and strained links (111, 114) | 0.1.3 |

Earlier items seen still open in 0.1.4.1 while checking: MDATK-BUG-105's `.tmp` for project files is fixed
(0.1.2), its plan-file counterpart is 138; 086's step-settings counterpart is 116.

## Checked, not defects

- **CIT-07** (a project cites its planner steps): MDBridge's own gap; MDATK's `project_resources` was right.
- **TERM-03 … TERM-06**: MDBridge naming itself where it does the work; no MDATK text is wrong for MDATK.
  TERM-05 (an empty *Python* refused) is a check MDATK may keep.
- **The AMOEBA review's (c) and (d)**, checked with OpenMM 8.3.1: no atom of an amoeba2018 nucleotide has a
  y-axis atom (so the conservative "any y-axis atom is chiral" rule never stops an RNA build), and the
  prochiral hydrogens share their types (RNA: H5' / H5'' type 325; DNA: H5' / H5'' 340, H2' / H2'' 333), so
  the side-based naming of the hydrogens step does not change parameters.
- **WP-04** (generated file names leaving the step folder): MDATK's names come from its own generators and
  sanitised project / tag names; it matters for MDBridge's sandboxed user steps only.
- **PL-09** (dragged boxes stored as integers): cosmetic; MDATK reads both.
- **posre's `(written by MDATK)`** comment and the other MDATK names that TERM-03 replaced: correct in MDATK.
- **W1-B observations outside MDATK:** tleap's `check` reports 16 water-water contacts in any `solvateoct`
  box of AmberTools' TIP4PEWBOX; conda-forge's cpptraj warns "NetCDF compression requires HDF5".
- **prep_pdb's residue key** (MDBridge WG-25 a: taken from the unpadded line, different from `prepare`'s for
  a line ending before column 27): no real ATOM line ends there.
