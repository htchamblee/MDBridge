# Milestone 8 research: the six embedded Python helpers

Read-only research, 2026-11-30. Sources: MDBridge at `d33ce9c`, MDATK v0.0.4.1, MDATK v0.1.0-1-g1efa0ef and v0.1.2. I opened no MDAnalysis source. Probes were run with `python3 -I -B` on copies of the helper texts.

## 0. Recommendations at a glance

| Helper (MDATK module) | Written by (option) | C++ in MDBridge today | Later MDATK | Recommendation | Size |
|---|---|---|---|---|---|
| `helix.py` (helix_dist) | amber-restraints (always) | **all of it**: `workflow/restraints.cpp` (a port of the helper's parm7 reading and DISANG text) + `mdbridge workflow restraints` | 0.0.16: DNA / L-DNA names, T matched with U; still embedded in 0.1.2 | **subcommand now** (the existing `workflow restraints`, plus a way to pass the plan's pairs), adopt 0.0.16 in the C++ | small |
| `prep.py` (prep_pdb) | amber-build (`prep`, default on) | partly: `chem::pdbtools` (read / write, `strip5primePhosphates`, solvent test), with other semantics | 0.0.12 `drop_virtual` (VRT / XXX), empty-slot message; 0.0.13 phosphate-only residues kept; still embedded | **subcommand now** (`pdb prep`, line-based port of MDATK's text plus the 0.0.12 / 0.0.13 fixes) | small-medium |
| `cp-lib.py` (cp_retype) | amber-build (`rna_ff = ol3cp`, `cp_source = lib`, both defaults) | none (no OFF / parm.dat / frcmod code) | unchanged to 0.1.2 | **subcommand now** if the owner accepts "mdbridge on the machine that builds"; else keep the text | medium |
| `tip4p2005.py` | amber-build (`water = tip4p2005`) | none | unchanged to 0.1.2 | same decision as cp-lib (do both or neither) | medium |
| `convert.py` (amber2gmx) | gromacs (`convert = parmed`, default) | parm7 reader and `io::LjTable` only; no GROMACS topology writer | unchanged to 0.1.2 | **keep the Python text**: it needs ParmEd (Python, NumPy) anyway; a native Amber -> GROMACS converter is a separate large project | large |
| `posre.py` (gmx_posre) | gromacs (any stage with `posres`, conversion not `none`) | none for `.top`; `io::parseResidueName` could replace `is_nucleic` | 0.1.0 L-DNA (already WG-21); still embedded | **keep the Python text** while convert stays Python (moving it alone adds an mdbridge requirement to the script that runs `mdrun`) | small |

Nothing should be dropped: each helper serves a live option. One small text fix is worth a WG item
whatever the decision: posre writes `; position restraints on nucleic-acid heavy atoms (written by
MDATK)` into every `.itp` it makes (section 2.6, item 4), which is not what D11 says.

## 1. Where things stand

### 1.1 How the helpers get into a script

- The bodies live in `src/workflow/helpers/*.py`. `tools/extract_workflow_helpers.py` takes them from
  MDATK 0.0.4.1's `inspect.getsource` output, checks them against MDATK's `embed`, checks the published
  constants against `data/sources/nbfix/{cp_types,tip4p2005}.tsv`, applies `PATCHES` (only WG-21, posre,
  MDATK 0.1.0's text) and writes `helpers.sha256`. `src/workflow/CMakeLists.txt:13-29` stops the
  configuration if a body differs from its sum; `helpers.cpp` compiles them in (`helper_texts.inc`).
- A generator calls `mdb.helper(name, constants, call, doc)` (Lua API v1, `api.hpp:19`), which runs
  `text::embed` (`src/workflow/text.cpp:759-776`): shebang, new docstring, body, `# --- settings written
  by MDBridge ---`, constants as Python repr, `sys.exit(<call>)`. The file has role `helper`, mode 755,
  and is named `<project>_<NN>_<tag>_<stamp>.py`.
- The scripts call it as `python3 <file> ...`, without `-I`.

### 1.2 What the scripts already need: mdbridge on the machine that runs them

D3 and D6 already made scripts call MDBridge. `text::mdbridgeLines` (`text.cpp:747-757`, Lua
`mdb.text.mdbridge_lines`, `amber_common.lua:122-130, 149-169`) writes, after the header and
environment block:

```
# MDBridge: the mdbridge program on PATH, unless MDBRIDGE names another
MDBRIDGE="${MDBRIDGE:-mdbridge}"
```

When MDBridge itself runs as an AppImage, it writes that AppImage's path instead (D6 / WG-18, quoted
when needed). On Windows the scripts run in Linux or WSL, so it writes `mdbridge` from PATH
(DIFFERENCES WG-18). The plan summary adds a line under each such step (WP-02). Scripts that run
MDBridge today:

- **amber-build** whenever `lrna` is on, **which is the default** (`step_types.inc:484-487`). It runs
  `"$MDBRIDGE" pdb clean ... --scheme amber` (`amber-build.lua:1113-1120`, and 1154-1160 for the dry
  pass). 58 recorded texts contain that call.
- **restraint-dicts**: `"$MDBRIDGE" dict finish` (D3, `dicts.lua:404-411`).
- **structure-builder**: `"$MDBRIDGE" build helix|mutate|fit` (D6). Only a `python` setting other than
  `python3` keeps MDATK's `<python> -m mdatk`.

So **the default Amber build already needs both `python3` (prep, cp-lib) and `mdbridge`** on the
machine where it runs. Of the scripts that carry helpers, amber-restraints and gromacs are the ones
that do not yet need mdbridge.

Where mdbridge must be installed, as the docs say today. DIFFERENCES WG-18 and WP-02 say: "MDBridge
must be on PATH, or MDBRIDGE must name the program". WR-06 / D12 say that on Windows the scripts are
written, not run, and the user should "Copy the project folder to a Linux machine or cluster, or open
it in WSL ... and run each script there with: bash <script>". m7-plan D12 leaves running through WSL
for later. No user-facing text (README "Using it", BUILDING) explains how to put the Linux mdbridge on
a cluster or into WSL. The only Linux build is the AppImage. It needs glibc 2.34 or newer
(BUILDING.md:133-136, so RHEL 9 or Ubuntu 22.04 and later; RHEL 8 clusters cannot run it) and, as any
AppImage, FUSE or `APPIMAGE_EXTRACT_AND_RUN=1`. I did not verify which AppImage runtime
`build_appimage.sh` embeds. This is a documentation gap whatever milestone 8 decides.

### 1.3 Two opposite design principles

- MDATK, `mdatk/workflows/scripts/__init__.py` (unchanged 0.0.4.1 to 0.1.2): helpers use "only the
  Python standard library so that MDATK can copy its source into a generated script ... that runs
  anywhere `python3` exists - no MDATK, ParmEd or NumPy needed on the machine that runs the simulation".
  (convert.py breaks this rule: it imports ParmEd.) MDATK kept to this to 0.1.2. All six are still
  embedded there, and eight more stdlib helpers were added: lrna_lib 357 lines, lrna_names 228,
  topcheck 259, namd_mdff 1474, namd_energy 98, decoy_validity 434, silent_scores 589, plus the
  modelcheck copy. MDATK's new analysis-type steps, by contrast, call MDATK itself (`python3 -m mdatk
  ensemble|map|pdb|decoys|frame ...` or the AppImage; ensemblestep.py, framestep.py,
  interfacestep.py). No helper was ever turned into an `mdatk` subcommand.
- MDBridge, `docs/ARCHITECTURE.md` "Migration order", item 8: "Remove the embedded Python". Also
  "MDBridge must never ask a user to manage a language runtime" (ARCHITECTURE.md:25). D3 and D6
  already put `mdbridge` on the run machine.

CLAUDE.md asks to prefer later MDATK's design unless there is a reason not to. Later MDATK keeps the
helpers embedded. Reasons to depart, to be stated in DIFFERENCES: MDBridge ships no Python; D3 has
already made the default Amber build need mdbridge; two implementations of helix (C++ and the Python
text) already exist and can drift apart; D4 freezes fixes in the Python texts.

## 2. Per helper

### 2.1 `helix.py` (MDATK scripts/helix_dist.py, 102 lines)

1. **What it does.** `python3 <project>_<NN>_helix_<stamp>.py TOPOLOGY.parm7 [OUTPUT.dist]`. It reads
   ATOM_NAME, RESIDUE_LABEL and RESIDUE_POINTER of the parm7 at their %FORMAT widths and checks each
   paired residue's base letter against the pair type. For every hydrogen bond of every pair it writes
   one `&rst iat=i,j, <window> &end` block, with the atom found by residue number (+ OFFSET) and name.
   Without an output argument it writes to stdout. On stderr it prints "wrote N restraints for M base
   pairs to X from TOP"; on errors `ERROR: ...` and exit 1. Constants: `PAIRS` [(i, j, "GC") ...];
   `BONDS` (the HBOND_ATOMS of the pair types used); `WINDOW` (`r1=..., rk3=...,`); `OFFSET`.
   Written by **amber-restraints** (`amber-restraints.lua:64-114`): `python3 <helix.py> <top> <dist>`
   (a hand-picked topology is shell-quoted, WG-01), then `require_file(dist, "the restraint script")`.
   When the topology already exists at plan time, the step also writes the same `.dist` itself
   (`mdb.restraints.disang`), and `check` runs the same code to report a mismatch (lines 27-35). 13 of
   the 410 recorded cases carry the helper.
2. **C++ today.** Identical functionality. `workflow/restraints.hpp/.cpp` is a port of
   `read_parm7_names`, `base_letter`, `atom_index` and `restraint_text`, with MDATK's messages, used for
   the plan-time file and the check. `mdbridge workflow restraints --top --sequence --dotbracket
   [--offset] [--wobble] [--r R1 R2 R3 R4] [--rk RK2 RK3] -o DIST` (`workflow_commands.cpp:668-690,
   753-768`) is a port of MDATK 0.0.4.1's own `mdatk workflow restraints` (cli.py:746-763, 983-993).
   It prints JSON `{output, pairs, restraints}` on stdout and `LEVEL: message` issue lines on stderr.
3. **Later MDATK.** 0.0.16 (CHANGELOG:380-385, commit 9466a51): `base_letter` strips R / L / D
   prefixes in a loop (DG, LDG5 -> G) and a new `same_base` matches T with U. Before, "the step failed
   on every DNA build" (`residue 2 is DT in the topology but the secondary structure expects U`).
   Unchanged after that; still embedded in 0.1.2 (amber.py:314). `cmd_workflow_restraints` is
   unchanged in 0.1.2.
4. **Bugs and fragile behaviour.**
   - DNA and L-DNA topologies always fail. I confirmed it on the MDBridge text: `base_letter("DT") ==
     "T"`, and MDBridge's sequence parser turns T into U (rna.cpp:426-428), so every A-T pair fails.
     `base_letter("LDG") == "DG"`. MDBridge reads L-DNA names (NA-01). The C++ `restraints::baseLetter`
     (restraints.cpp:274-290) has the same 0.0.4.1 behaviour, so plan time and run time agree, both
     wrong. Not in DIFFERENCES; m7-plan section 2 puts it under "later".
   - The `workflow restraints` command (MDATK and MDBridge) prints an `ERROR:` issue (for example
     r1 <= r2 <= r3 <= r4 does not hold) and still writes the file and exits 0. With no restrainable
     pair it writes an empty file and exits 0.
   - The helper writes an empty file when no pair is restrainable. The script's `[ -s ]` check then
     says "the restraint script did not write ...", which is misleading. The planner does warn
     beforehand.
5. **As a subcommand.** Shape: the existing `"$MDBRIDGE" workflow restraints --top TOP ... -o DIST`.
   The pairs are always known at plan time: `secondary_structure` takes a port model, or a file that
   must exist when the plan is written, or the typed settings. Two ways to pass them:
   (a) `--sequence '<seq>' --dotbracket '<db>'` with `shell_quote`. The command recomputes the pairs
   with the same `restraintPairs`. This is MDATK's existing CLI, but it rebuilds the model from text and
   must give the same pair numbering as the port model.
   (b) Recommended: a new `--pairs "1-12:GC,2-11:AU"` (or a plan-time `<...>_helix_<stamp>.pairs`
   input file) together with `--window` / `--offset`. The script then holds exactly what the plan
   computed, as the PAIRS constant does now.
   Also exit 1 on an error issue and on zero restraints (a fix). Reuses restraints.cpp completely.
   Script change: drop the `.py` file; `python3 <helix.py> TOP DIST` becomes the mdbridge call; add the
   MDBRIDGE lines (amber-restraints does not have them yet) and the WP-02 summary line; the require
   message becomes "mdbridge workflow restraints did not write". The test side patches MDATK's
   generator the way `generate_d3` does (improvements_workflow.py:813-824): remove the helper file,
   substitute the line, `_insert_mdbridge`. Then regenerate (13 cases plus templates and plan cases).
   Adopting 0.0.16 in C++ also changes the plan-time DISANG and the check, so it is one difference
   entry naming 0.0.16. **Small.**

### 2.2 `prep.py` (MDATK scripts/prep_pdb.py, 104 lines)

1. **What it does.** `python3 <prep.py> INPUT.pdb OUTPUT.pdb`. It works on records line by line, first
   model only (stops at ENDMDL), ATOM / HETATM only. It drops waters (HOH WAT H2O TIP TIP3 SOL DOD) and
   hydrogens (element H / D, or a name starting with H / D when the element field is blank). It starts
   a new chain at a TER, a chain id change, or (gap_ter) a residue-number gap, and writes TER there. It
   removes P OP1 OP2 OP3 O1P O2P O3P from the first residue of every chain (strip_5p) and renames
   RA / ADE / A5 / A3 ... to A C G U. It ends with TER and END. On stderr it prints a summary line;
   errors exit 1, a wrong argument count exits 2.
   Written by **amber-build** when `prep` is on (the default), `amber-build.lua:1100-1111`: call
   `main(sys.argv[1:], strip_h=True, strip_5p=<strip_5p>, gap_ter=<gap_ter>,
   strip_water=<strip_water>)` (all default True). Script line: `python3 <prep.py> <pdb> <prep.pdb>`,
   no require_file (the helper's exit status stops the script under `set -e`). It is followed by
   `"$MDBRIDGE" pdb clean` when lrna is on. 103 of the 410 cases carry it.
2. **C++ today.** Only partly. `chem::pdbtools` (pdbtools.hpp) has PDB read / write (`io::PdbStructure`),
   `strip5primePhosphates` (P / OP1-3 / O1P-O3P off the first nucleotide of each TER segment; "lone
   phosphate residues removed"), `isSolvent`, record policies and renaming schemes, and `pdb clean
   --strip-5p`. It has no hydrogen stripping, no water stripping with prep's name list, no TER at
   numbering gaps, and no virtual-residue removal. Segmentation is by TER records and the output
   writer is different, so `pdb clean` cannot reproduce prep's bytes. The prep algorithm itself is
   MDATK's own code and can be ported freely.
3. **Later MDATK.** 0.0.12 (commits f1140f4 / e5f1e5d; CHANGELOG:1091-1102) added `drop_virtual`
   (Rosetta VRT / XXX, a new option *Remove Rosetta virtual residues*, on by default, "only builds that
   failed change") and the "empty slot of a model check" error. 0.0.13 (commit 7324b32;
   CHANGELOG:838-842) added `nucleotide_keys`: only residues with sugar atoms lose a 5'-phosphate, so a
   PO2 bridge or a phosphate ion is kept. Before, "tleap built the strands unconnected". 0.0.12 also
   gave `mdatk pdb clean` the flags `--strip-h` and `--drop-virtual` ("`mdatk pdb clean --scheme amber
   --strip-5p --strip-h --drop-virtual` turns a Rosetta decoy into a tleap input",
   CHANGELOG:1085-1090), but the Amber build still embeds prep_pdb in 0.1.2 (amber.py:1621-1630).
4. **Bugs and fragile behaviour**, confirmed by running the MDBridge text:
   - A phosphate-only residue at a chain start (PO4, a PO2 bridge) is deleted as "5'-phosphate atoms",
     and the real first nucleotide then **keeps** its P / OP1, because only the first residue is
     stripped. tleap's 5' unit has no P, so the build fails. MDATK 0.0.13 fixed this.
   - Rosetta VRT / XXX residues are kept, and tleap cannot type them. MDATK 0.0.12 fixed this.
   - The water list misses SPC, T3P, T4P, OPC, TIP4 and others (refine.lua's own list has them), so an
     SPC water passes through.
   - An atom whose element field is blank and whose name starts with H is dropped as hydrogen; a
     mercury ion `HG` is lost.
   - Alternate locations are not handled: atoms of both A and B conformers are kept, so tleap gets
     duplicate atoms. No MDATK version handles this.
   - "ERROR: no atoms found in X" is printed when atoms were found but all were removed.
   - Opening the output is outside the `try`, so an unwritable output gives a traceback.
5. **As a subcommand.** Proposed `"$MDBRIDGE" pdb prep INPUT -o OUTPUT [--keep-5p] [--no-gap-ter]
   [--keep-water] [--keep-virtual]` (the defaults follow the step's options). Implement it as a
   line-based C++ port (a new `chem::prepareForTleap`) so the output is prep_pdb's byte for byte, then
   adopt 0.0.13 and 0.0.12's `drop_virtual` as differences naming those versions (with drop_virtual on
   and no option, or the 0.0.12 option as a schema change; owner choice). Optionally widen the water
   list and handle altlocs (keep the first or highest-occupancy location) as MDBridge's own fixes.
   Merging prep into the following `pdb clean` call (0.0.12's flag design) would save a step but
   changes TER segmentation and output bytes. Possible later, not in milestone 8.
   Script change: `python3 <prep.py> IN OUT` becomes `"$MDBRIDGE" pdb prep IN -o OUT` plus a
   `require_file`. The MDBRIDGE lines are already present in default builds. A build with lrna off then
   newly needs mdbridge (the WP-02 line appears). The test side needs a generate patch (drop the `.py`,
   substitute the line) and a new parity generator that runs MDATK's `prep_pdb.prepare` on fixture PDBs,
   with the 0.0.13 / 0.0.12 changes applied on the test side, so the C++ is checked against MDATK's
   function and not against itself. **Small-medium.**

### 2.3 `cp-lib.py` (MDATK scripts/cp_retype.py, 160 lines)

1. **What it does.** `python3 <cp-lib.py> "$AMBERHOME" .`. It reads `$AMBERHOME/dat/leap/lib/RNA.lib`
   and retypes OP1 / OP2 from O2 to OP and O5' / O3' from OS to OR (only atoms with exactly that type,
   so terminal OH stay) in `.atoms` and `.atomspertinfo`, writing `RNA_CP.lib`. It reads
   `parm/parm10.dat` and writes `frcmod.cp`: MASS lines for OP / OR; every BOND / ANGLE / DIHE /
   IMPROPER line that contains O2 or OS, repeated for each OP / OR substitution (multi-term dihedrals
   kept together, reversed duplicates skipped); NONB values from Steinbrecher, Latzer & Case 2012
   (checked against `data/sources/nbfix/cp_types.tsv` by the extractor). If `parm/lj_1264_pol.dat`
   exists it also writes `lj_1264_pol_cp.dat` with OP / OR lines copied from O2 / OS. Errors exit 1.
   Written by **amber-build** when `rna_ff = ol3cp` and `cp_source = lib` (both defaults),
   `amber-build.lua:1081-1089`. It is preceded by the AMBERHOME lines (from tleap on PATH, then a check
   for RNA.lib) and followed by `require_file("RNA_CP.lib", "the CP helper")`. 95 cases.
2. **C++ today.** None. MDBridge has no OFF-library, parm.dat or frcmod reader or writer. The analysis
   module has an Amber type table (energy_parameters.cpp) built from `data/sources`, unrelated. The
   text processing is MDATK's own code and can be ported.
3. **Later MDATK.** Byte-identical in 0.1.0 and 0.1.2 (diff empty). 0.0.8 added `lrna_lib.py`, which
   builds the L-RNA library by mirroring the D library, from RNA_CP.lib when CP is on (amber.py
   1571-1583 of 0.1.2). It is the same kind of OFF / parm processing.
4. **Bugs and fragile behaviour.** No wrong output found. Fragile spots: `_parm_sections` assumes
   parm10.dat's blank-line layout (MASS, then the hydrophilic line plus BOND, ANGLE, DIHE, IMPROPER).
   A different layout would assign sections wrongly without a word, or end in "ERROR: list index out of
   range" (IndexError is caught, so the message is Python's). `open()` has no encoding argument (the
   files are ASCII, so harmless). Output order relies on dict order (guaranteed from Python 3.7).
5. **As a subcommand.** Proposed `"$MDBRIDGE" amber cp-lib AMBERHOME OUTPUT_DIR` (a new `amber`
   group; neither MDATK version has one). It still reads AmberTools' files when the script runs, so
   MDBridge redistributes no AmberTools data. Port about 130 lines; the output must equal the Python
   text's byte for byte. Tests: CI has no AmberTools (ci.yml has no ambertools, AMBERHOME or parmed),
   and MDATK's own test skips without `MDATK_TEST_AMBERHOME`. They therefore need generated synthetic
   fixtures in RNA.lib / parm10.dat layout, with expected outputs from MDATK's `cp_retype` functions run
   by a parity generator, plus an optional local test against a real AmberTools installation. The work
   creates the C++ Amber OFF / parm / frcmod layer that the post-parity `lrna_lib`, `ldna-lib` and
   `topcheck` would reuse. Script change: one line and the require message. The MDBRIDGE lines are
   already present when lrna is on. **Medium.**

### 2.4 `tip4p2005.py` (MDATK scripts/tip4p2005.py, 182 lines)

1. **What it does.** `python3 <tip4p2005.py> "$AMBERHOME" .` (or a path to `tip4pewbox.off`). It writes
   `frcmod.tip4p2005` (Abascal & Vega 2005: OW LJ from sigma 3.1589 Å and eps/k 93.2 K, the d_OM 0.1546
   bond, the H-H distance, zero-force angles) and `tip4p2005box.off`. The box is AmberTools'
   TIP4PEWBOX renamed TIP4P2005BOX, with M sites moved to d_OM along the bisector and charges
   q_H = 0.5564, q_M = -2 q_H. A single-molecule unit TIP4P2005 is laid out like T4E. The constants are
   checked against `data/sources/nbfix/tip4p2005.tsv`. Errors exit 1.
   Written by **amber-build** when solvated with `water = tip4p2005` (`amber-build.lua:1090-1099`),
   followed by `require_file("tip4p2005box.off", ...)`. 3 cases.
2. **C++ today.** None.
3. **Later MDATK.** Byte-identical in 0.1.2.
4. **Bugs and fragile behaviour.** None found. It depends on `tip4pewbox.off` having the single unit
   TIP4PEWBOX with O, H1, H2, EPW per water, and checks this with clear messages. Output order and
   formatting depend on Python's `{:.6f}` and libm `sin` / `cos`; a C++ port must use the same
   formatting (`core` already has Python formatting).
5. **As a subcommand.** `"$MDBRIDGE" amber tip4p2005 AMBERHOME|tip4pewbox.off OUTPUT_DIR`. Same
   fixture problem as cp-lib (the OFF box comes from AmberTools). Decide together with cp-lib: if one
   stays Python, the build script still needs python3 and little is gained. **Medium** (small code,
   most of the work in exact OFF output and tests).

### 2.5 `convert.py` (MDATK scripts/amber2gmx.py, 172 lines)

1. **What it does.** `python3 <convert.py> TOP.parm7 CRD.rst7 OUT.top OUT.gro` (all paths shell-quoted,
   WG-01). It imports **ParmEd**, refuses 12-6-4 topologies (LENNARD_JONES_CCOEF), and finds LJ type
   pairs that do not follow the combining rule (NBfix19, 0BPh, Mg pair terms; relative tolerance 1e-5).
   When there are such pairs it renames atom types so each LJ index has its own name, saves .top and
   .gro with ParmEd, and inserts `[ nonbond_params ]` (and `[ pairtypes ]` with fudgeLJ when
   gen-pairs = yes) after `[ atomtypes ]`. If ParmEd already wrote the section it leaves it unchanged.
   Constant `ALLOW_NBFIX_LOSS` turns "no [ atomtypes ]" from an error into a warning.
   Written by **gromacs** when `convert = parmed` (`gromacs.lua:401-409, 435-441`), followed by
   `require_file(top, "ParmEd")`. 32 cases.
2. **C++ today.** MDBridge reads every parm7 section (`io::readParm7Sections`) and has `io::LjTable`
   (A / B by type pair), which covers `modified_pairs`. There is no GROMACS topology writer, and the
   bulk of the conversion (bonded terms and Amber dihedral and improper conventions, per-dihedral 1-4
   SCEE / SCNB, exclusions, CMAP, 4-site water virtual sites, settles, HMR masses) is ParmEd's.
3. **Later MDATK.** Byte-identical in 0.1.2.
4. **Bugs and fragile behaviour.** It needs ParmEd importable by whichever `python3` is first on PATH.
   If it is not, `import parmed` inside `main` raises an uncaught `ModuleNotFoundError` traceback
   instead of the docstring's advice ("Needs ParmEd (pip install parmed or the AmberTools
   environment)"). It relies on ParmEd internals (`atom.atom_type` copied with `copy.copy`,
   `flag_list`) and on the layout of ParmEd's `[ defaults ]`.
5. **As a subcommand.** A native converter would remove ParmEd from the GROMACS path, but it is a large
   project. ParmEd is LGPL, so matching its output would need the clean-room process MDBridge uses for
   MDAnalysis (behaviour-only specs from running it); this is my reading of the LICENSING spirit, and
   the owner must confirm it. A middle way (`mdbridge gromacs nbfix` doing only the `[ nonbond_params ]`
   step after a ParmEd run) still needs ParmEd and Python and splits the type renaming across two
   programs. Not worth it. **Keep the text**; at most a WG item to catch the ImportError with the
   install advice. A native converter is **large**, post-parity at the earliest.

### 2.6 `posre.py` (MDATK scripts/gmx_posre.py, 86 lines, WG-21 applied)

1. **What it does.** `python3 <posre.py> TOPOLOGY.top`, which edits the file in place. For each
   `[ moleculetype ]` it collects the heavy atoms of nucleic-acid residues from `[ atoms ]`
   (`is_nucleic`: digits stripped, trailing N stripped, an LD / R / D / L prefix stripped, then A C G U
   T). It writes one `.itp` per molecule (name from `ITP_PATTERN`, force constant `FORCE`) and inserts
   `#ifdef POSRES / #include / #endif` before the next moleculetype or system. If the file already has
   `#ifdef POSRES` it leaves it unchanged; with no nucleic molecule it prints a warning.
   Written by **gromacs** when any stage has `posres` and the conversion is not `none`
   (`gromacs.lua:452-464`). No require_file. 30 cases.
2. **C++ today.** No `.top` handling. `io::parseResidueName` (NA-01) would be a better `is_nucleic`.
3. **Later MDATK.** 0.1.0 L-DNA (already WG-21); unchanged in 0.1.2.
4. **Bugs and fragile behaviour.**
   - Modified nucleotides (PSU, CH ...) get no restraints. `is_nucleic("CH")` is False; I ran this.
   - With `convert = acpype`, acpype's own `#ifdef POSRES` (if it writes one, not verified) makes the
     helper do nothing, so the restrained atom set is acpype's.
   - Sanitised molecule names could collide (two names that differ only in punctuation share one
     `.itp`). ParmEd's names are unique, so this is low risk.
   - **The `.itp` text says `(written by MDATK)`** (posre.py:29). Each run on a user's machine writes
     MDATK's name into an MDBridge plan's output, contrary to D11 ("written by MDBridge"), and no
     DIFFERENCES entry records it. Under D4 the fix needs a WG item, a `PATCHES` entry, and the same
     substitution in improvements_workflow.py (as WG-21 did).
5. **As a subcommand.** `"$MDBRIDGE" gromacs posre TOP --itp-pattern P --force F`, about 60 lines of
   C++. **Small**, but the GROMACS main script runs conversion, posre, grompp and the mdrun stages
   (`gromacs.lua:411-470`), typically on a GPU node. While convert stays Python, moving posre swaps
   "python3" for "python3 + mdbridge" there and gains nothing. Keep it with convert.

## 3. Other Python in generated scripts (Lua steps and recorded texts)

`grep python` in `src/workflow/lua/steps/*.lua` and the 816 recorded texts. The only `python3`
command lines are the six helpers. The other Python:

- **amber-build** runs `parmed -O ... -i <...>.in` (AmberTools' ParmEd, a Python program) whenever
  NBfix19 / 0BPh / extra ParmEd lines (on by default), Mg pairs, 12-6-4 or HMR are used
  (`amber-build.lua:1143-1148, 1176-1196`). So **AmberTools' Python is in practice always present where
  the Amber build runs**, and removing the helpers removes the "python3 on PATH" requirement but not
  Python itself.
- **gromacs**: convert.py imports ParmEd (with NumPy). The `acpype` choice is a Python program too.
- **coot-rsr** writes `<...>_coot-rsr_<stamp>.py`, run by Coot's own embedded Python (`refine.lua:1304,
  1339`; "plain Python 2.7 / 3", refine.lua:995-996), not by python3.
- **structure-builder** with a `python` setting other than `python3` writes `<python> -m mdatk build
  ...` (MDATK installed; kept by D6 on purpose).
- Third-party programs that bundle Python (phenix.real_space_refine, phenix.elbow, acedrg) are called by
  name; MDBridge needs no python3 for them.
- None of amber-md, simrna, farfar2, rnamake, vmd, note, input-file or dicts needs python3.

## 4. What the simulation machine needs today (helpers only)

- `python3` on PATH, **standard library only** for helix, prep, cp-lib, tip4p2005 and posre (imports:
  sys, os, re, math, itertools, copy, typing). The minimum is **3.6** (f-strings throughout, variable
  annotations in cp-lib / tip4p2005). Output order of cp-lib's MASS / NONB and polarizability lines
  relies on dict order, which only 3.7 guarantees (CPython 3.6 keeps it in practice). Python 2 cannot
  run any of them.
- convert.py also needs **ParmEd** (and its NumPy) importable by that same `python3`, typically
  AmberTools' conda Python.
- The scripts call `python3 file.py`, not `python3 -I`. The step directory comes first on `sys.path`,
  and PYTHONPATH / user site-packages apply, so another `parmed` in the environment can be picked up.
  This is low risk.
- In addition (section 1.2): `mdbridge` for default Amber builds (lrna), restraint-dicts and the
  structure builder.

## 5. Python in MDBridge's packaging, CI and sources

- **Nothing in Python ships to users.** `packaging/linux/build_appimage.sh`, `AppRun`,
  `packaging/windows/build_windows.ps1` and `mdbridge.iss` mention no `.py`. The only `.py` files under
  `src/` are the six helper bodies, compiled in as text (never executed by MDBridge).
  `THIRD_PARTY_NOTICES.md:18` covers CPython algorithms ported to C++ (textwrap, splitlines, the json
  scanner, fnmatch / glob), not Python code.
- Developer and CI Python only: `packaging/make_icon.py`, `packaging/smoke_test.py`,
  `packaging/art/**` (logo generator), `tools/*.py` (extractors, Qt / lavapipe download, shaders), and
  `tests/parity/**` (MDATK reference runs, regenerate_all.py). ci.yml sets up Python 3.12 / 3.13 for
  these. `cmake/CheckShaders.cmake` only names a Python tool in a message.
- C++ tests run the helper texts with python3 when available and skip otherwise
  (test_gromacs_vmd.cpp:224-440, 549-580; test_amber.cpp:726-751, 834-851; test_refine.cpp compiles the
  Coot script).

## 6. Cross-cutting points for the plan

- **Parity mechanics.** Each replacement follows D3's pattern. On the test side
  `tests/parity/improvements_workflow.py` wraps MDATK's generator to remove the helper `GeneratedFile`,
  substitute the `python3 ...` line with the `"$MDBRIDGE" ...` call and require message, and
  `_insert_mdbridge` when the script lacks the lines. WP-02's summary line follows from
  `uses_mdbridge`. Then `regenerate_all.py` rewrites `tests/data/workflow` (never by hand). Cases
  touched: prep 103, cp-lib 95, convert 32, posre 30, helix 13, tip4p2005 3 (of 410), plus template and
  plan cases. The run-time behaviour of each subcommand needs its own generated cases: MDATK's helper
  functions run on fixtures, with the adopted later-MDATK fixes applied on the test side.
- **Lua API v1.** `mdb.helper(name, ...)` is part of the documented API surface (m7-plan 4.4, api.hpp:19),
  though not in docs/user-steps.md. Retiring texts would break a user step that calls
  `mdb.helper("prep", ...)`. Options: keep the texts compiled in for API v1 (cheap) or announce a
  removal with API v2.
- **Reproducibility and version skew.** An embedded text freezes the code with the plan, so the step
  directory can be archived and rerun anywhere. A subcommand runs whatever `mdbridge` is installed on
  the run machine. D6 pins the AppImage path when the plan was written from one, but a cluster
  `mdbridge` may be a different version. This is already true for D3. A cheap mitigation: the script
  checks the version (or records `"$MDBRIDGE" --version` in its log), and the summary names the
  version that wrote it.
- **Deployment** (section 1.2): glibc 2.34+, FUSE or extract-and-run, and inside WSL for Windows users.
  A headless CLI-only Linux build would make "mdbridge on the cluster" much easier. The Qt-free
  `mdbridge_commands_cli` exists as a test target (tests/CMakeLists.txt:242-244) and could be built
  against an older glibc. It is not shipped today.
- **Missing-program checks** (MDATK 0.0.15, post-parity): MDATK lists tleap / parmed / ambpdb / cpptraj
  for the Amber build but not python3. Whatever milestone 8 decides, the later port should list
  `mdbridge` and / or `python3` per step.
- **Future helpers.** Later MDATK adds about 3 400 lines of stdlib helpers (lrna_lib, lrna_names'
  run-time check, topcheck, namd_mdff, namd_energy, decoy_validity, silent_scores, modelcheck). The
  milestone 8 policy decides whether each later becomes an `mdbridge` command or a Python text.
  Porting cp-lib / tip4p2005 now builds the Amber file layer that lrna_lib and topcheck need.

## 7. Questions only the owner can decide

1. **Policy.** Is "mdbridge (Linux) on every machine that runs a step's script" acceptable as the rule,
   replacing MDATK's "python3 anywhere" (D3 already applies it to default Amber builds)? Or only for
   preparation steps (amber-build, amber-restraints), keeping the GROMACS / MD-node scripts free of
   mdbridge?
2. **Scope for milestone 8.** helix + prep only (lowest risk, C++ mostly exists), or also cp-lib +
   tip4p2005 (which removes python3 from the Amber build entirely and builds the Amber file layer)?
   convert / posre kept as Python texts?
3. **Later-MDATK fixes to adopt with the move.** helix: 0.0.16 DNA / L-DNA and T = U. prep: 0.0.13
   phosphate-only residues, and 0.0.12 `drop_virtual`: as a fixed behaviour or as 0.0.12's new option
   (a schema change)? MDBridge's own extras: the wider water list, the altloc rule, exit 1 from
   `workflow restraints` on an error issue or zero restraints.
4. **Command names.** `workflow restraints --pairs ...` (or a plan-time pairs file) vs `--sequence /
   --dotbracket`; `pdb prep`; a new `amber` group (`amber cp-lib`, `amber tip4p2005`) and later
   `gromacs posre`, vs one `workflow helper <name>` group.
5. **Version pinning.** Should scripts that call mdbridge check or record its version (D3 / D6 scripts
   included)?
6. **Shipping for run machines.** Document installing the AppImage on clusters and in WSL
   (APPIMAGE_EXTRACT_AND_RUN, glibc 2.34), and/or ship a CLI-only Linux build for older-glibc
   clusters?
7. **Lua API.** Keep `mdb.helper` and the texts for API v1 after the built-in steps stop using them?
8. **Small text fixes while helpers stay Python** (each a WG item under D4): posre's `(written by
   MDATK)` in the .itp; convert's uncaught ParmEd ImportError.
9. **ParmEd and clean room.** If a native GROMACS converter is ever wanted, does the MDAnalysis clean-room
   rule extend to ParmEd (LGPL)?

## 8. Suggested milestone 8 packages (if the owner accepts the recommendations)

| Package | Content | Size |
|---|---|---|
| M8-A helix | `workflow restraints` gains `--pairs` (or a pairs file) and exit-status fixes; amber-restraints calls it; 0.0.16 in restraints.cpp; test-side patch; DIFFERENCES entry | small |
| M8-B prep | `chem` port of prep_pdb (line-based, byte-exact), `pdb prep`; 0.0.13 / 0.0.12 fixes; parity generator for prep cases; amber-build call; test-side patch | small-medium |
| M8-C Amber files | C++ OFF / parm.dat / frcmod handling; `amber cp-lib`, `amber tip4p2005`; synthetic fixtures with MDATK-generated expectations; optional real-AmberTools check | medium |
| M8-D docs and deployment | where mdbridge must be installed (Linux, cluster, WSL), MDBRIDGE, AppImage on headless nodes; summary / version line | small |
| M8-E remaining texts | posre `.itp` wording (WG item), convert ImportError message (WG item); `extract_workflow_helpers.py` reduced to the texts that remain | small |
