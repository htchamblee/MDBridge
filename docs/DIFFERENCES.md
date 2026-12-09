# Deliberate differences from MDATK v0.0.4.1 and MDAnalysis 2.11.0

MDBridge reproduces MDATK v0.0.4.1, and through it MDAnalysis 2.11.0, wherever users rely on the
behaviour. Where the reference has a bug, a crash, a misleading message or a numerically fragile
result, MDBridge does better instead (docs/ARCHITECTURE.md, "Definition of done"). Each entry below
says what differs, why, and how it is tested. The parity tests expect MDBridge's behaviour. Their
expected data is adjusted on the test side; generated files are never edited by hand.

## Data and licensing

- **Independent data tables.** Residue names of the `protein`, `nucleic` and `water` macros, the
  atom-name sets of `backbone`, `nucleicbackbone`, `nucleicbase` and `nucleicsugar`, element symbols,
  masses, the force-field name → element table and the PDB writer's ion names come from public
  sources (wwPDB CCD, PDB v3.3, IUPAC-IUB, CIAAW 2024, NUBASE2020, the Amber and GROMACS manuals,
  OpenMM 8.1.2; data/sources/ATTRIBUTION.md), not from MDAnalysis. Names that would collide with a
  standard-residue atom name of another element are dropped (tools/gen_data_tables.py). Masses are
  found under the element symbol and its upper-case spelling, so `LI` gets lithium's mass where
  MDAnalysis gives 0. *Why:* licensing (LGPL tables are not carried). *Tested:*
  tests/parity/independent_tables.py patches MDAnalysis' data before every generator that depends on
  it, and checks every CCD reference name.
- **Residue-scoped ion rule.** An atom whose (residue, atom name) is a one-atom ion or a known
  mercury/chlorine site (`CA`/`CA` → Ca, `CD`/`CD` → Cd, `EMC`/`HG` → Hg, `SOD`/`SOD` → Na, ...;
  table `kIndResidueAtomElements`) gets that element's type and mass. The PDB writer starts its name
  in column 13 when the element has two letters. MDAnalysis decides by name alone, so a calcium ion
  named CA is carbon there. *Tested:* io/loader/files/ions.pdb and ions.gro; residue_rule_universe and
  residue_rule_pdb_text post-process MDAnalysis' results.
- **No Barnaba.** Barnaba is GPL. With `analyses.basepairs.engine = "barnaba"`, MDBridge logs
  `WARNING: basepairs: Barnaba is not available in MDBridge; using the builtin detector` and runs its
  builtin detector (meta `engine = "builtin"`, no `lw_first_frame`, `noncanonical` has no effect).
  (MDATK without Barnaba installed stops at setup with an installation hint.) The params, and so the
  cache key, keep the project's values; the parity cases leave the barnaba engine out. *Tested:*
  tests/analysis/test_basepairs.cpp.

## Analysis cache

- **Own cache files.** MDBridge writes its own archives and manifest in the same cache directory
  (`MDBridge_cache.json`, `<name>-<key>.mdbridge.npz` / `<name>-<key>.mdbridge.json`;
  src/analysis/include/mdbridge/analysis/cache.hpp), so they never collide with MDATK's
  (`MDATK_cache.json`, `<name>-<key>.npz` / `.json`). It does not read MDATK's cache: results are
  recomputed once. The archives are numpy `.npz` files; data keys, cache keys and the JSON
  descriptions keep MDATK's meaning (the manifest's version field is `mdbridge_version`). *Why:*
  the stored format is MDBridge's to evolve, and a project shared between MDATK and MDBridge keeps
  both caches intact. *Tested:* tests/analysis/test_pipeline.cpp; cli_parity.py compares cache files
  by meaning.
- **Analysis versions.** An analysis' version (part of its cache key) is bumped whenever an
  improvement below can change its results for real inputs, so caches written before the change are
  not reused. MDBridge has not been released, so one bump (MDATK's version + 1) covers every
  improvement of this release: energy 2 (AN-01-AN-05, AN-07, AN-08, RD-P12's float64 charges,
  SEL-13, AN-25-AN-27), hbonds 2 (AN-01-AN-04, AN-09, AN-10, SEL-13, distance-only pairs counted once),
  rmsd 2 (AN-16-AN-18, AN-20), proximity 2 (AN-01-AN-04,
  AN-15, SEL-13), atoms 3 (AN-13, AN-14, AN-20, SEL-13), contacts 2 (AN-01-AN-04, SEL-13, a group with itself, TOP-01)
  and mg 2 (AN-01-AN-04, SEL-13),
  basepairs 2 (AN-01-AN-04, AN-11, SEL-13, NA-01), stacking 2 (AN-01-AN-04, AN-12, NA-01) and trace 5 (SEL-13, TOP-01, NA-01, AN-20; its key
  now covers every group). The fixes taken from MDATK 0.1.x ("Fixes adopted from MDATK 0.1.x" below, and
  the 0.1.2 designs of AN-14 and AN-20) are in this release's bump. MDATK numbers its own versions
  independently: 0.1.2 has energy 3, hbonds 3, contacts 3, trace 6, atoms 3, mg 2, basepairs 2,
  stacking 2, rmsd 2 and proximity 2 (0.1.1: energy 2, hbonds 2, contacts 2, trace 5), so an equal
  number names other results in the two programs for most analyses. The caches never meet (own files,
  above); the numbering matters only when the parity reference moves. The test side gives MDATK's analyses these
  versions from one table, tests/parity/analysis_versions.py, which regenerate_all.py checks against
  the C++ descriptors.

## Frame-parallel runner

MDATK processes the frames of a pass one after the other. MDBridge processes them on several
threads (`MDBRIDGE_THREADS`, default: the processor's threads, at most 16; 1 runs sequentially).
The trajectory is read in order on one thread, analyses that need the frames in order see them in
order, and results are retired in frame order, so arrays, metadata, logs, progress calls, frame
times, the frame left current and the first error are identical to a sequential run, bit for bit.
*Why:* speed; MDATK's single-threaded loop is the bottleneck on long trajectories. *Tested:*
tests/analysis/test_parallel.cpp (every parity case with 1, 2, 4 and 8 threads, errors, reader
failures, cancellation); ctest runs every analysis parity test with 4 threads and again with 1
(`<test>/threads1`).

## Order effects of the neighbour search

MDATK's pairs without a periodic box come in the traversal order of scipy's k-d tree, which depends on
how scipy was built. MDBridge returns them sorted by (i, j). The pair set and every distance are
identical. With a periodic box (`use_pbc`) the pairs are sorted by (i, j) too (AN-03, below).
*Why:* a defined order that does not depend on the build of a library. Visible consequences:
- energy sums over pairs (elec, vdw, net force) can differ in the last bits;
- H-bond hydrogen guess: a hydrogen exactly as far from two donors goes to the donor with the lowest
  index (MDATK: the first in tree order);
- stacking map entries within a frame are in (i, j) order;
- `atoms` analysis: distance-guessed bond rows are sorted by (i, j).

*Tested:* test_contacts_hbonds.cpp (tie case), test_mg_stacking.cpp (sorted comparison),
test_structure.cpp, test_energy.cpp (tolerances).

## Periodic geometry (`use_pbc`; src/analysis/spatial.cpp)

MDATK computes periodic pairs with MDAnalysis' `capped_distance` and corrects difference vectors for
orthorhombic cells only. MDBridge has one float64 minimum image for every cell shape
(`PeriodicCell` in spatial.hpp) and uses it for the pairs and for every vector. The analyses whose
periodic results change have version 2 (contacts, energy, hbonds, mg, stacking, proximity,
basepairs; "Analysis cache" above), so caches written before recompute. *Tested:* the expected data of every case with
`use_pbc` (and of the distance cases) comes from tests/parity/improvements_periodic.py, an
independent numpy implementation of the same geometry that the generators patch into MDATK
(bit-identical results); test_periodic.cpp also checks the cases below directly, and the cell list
against comparing every pair.

- **AN-01 One exact periodic distance.** MDAnalysis' brute-force route scaled each axis difference
  by L * fl32(1 / L), so every distance was off by up to 2^-24 relative, even for pairs that need no
  image: a pair at exactly 3.5 Å was kept for L = 25 and dropped for L = 30, and points far outside
  the cell got errors of up to 0.5 Å (1e10 Å away: 1.48 instead of 1.0). The grid route wrapped in
  float32. MDBridge takes the difference of the float32 positions in float64 and reduces it by
  whole cells (v - L * nearbyint(v / L), repeated while |v| > L / 2; triclinic cells along c, b, a
  and then the shortest of the 27 neighbouring images). A pair needing no image has exactly the
  open path's distance, and a pair is kept iff d² <= c², the open path's test (MDAnalysis' brute
  force tested sqrt(d²) <= c). Periodic energies change in about the sixth digit (MDAnalysis' grid
  wrapped in float32), counts only at boundary pairs. *Why:* results must not depend on the box
  size or route.
  *Tested:* distance_cases.json `exact` column (495 cases); test_periodic.cpp
  ExactBoundaryForEveryBoxSize, FarOutsidePointsAreExact.
- **AN-02 No size-dependent errors.** `Cutoff must be positive`, `Cutoff <c> too large for box (max
  <m>)` and `Any of the box dimensions cannot be 0` came only from MDAnalysis' grid route (both sets
  of at least 10 points and a small cutoff, or n·m >= 1e8), so a project could fail on a large
  system and work on a small one. MDBridge never raises them: a cell list with bins at least one
  cutoff wide prunes candidates (all candidates along a direction narrower than three bins; points
  more than 10^4 cells away are compared with everything), and the result does not depend on the
  sizes. A cell without periodic geometry (angles that admit no third box vector, an angle outside
  (0, 180), a non-finite triclinic length) gives plain distances; an orthogonal axis with an
  infinite or zero length is not periodic. A point with a NaN or infinite coordinate is in no pair.
  *Tested:* NoSizeDependentErrorsAndSameResultForAnySize, CellListMatchesAllPairs, the former error
  cases of distance_cases.json.
- **AN-03 Pair order.** Periodic pairs come sorted by (i, j), as without a box (MDAnalysis: brute
  force row-major, grid cell by cell with j descending). The consequences listed under "Order effects
  of the neighbour search" now apply with `use_pbc` too. *Tested:* test_periodic.cpp (sorted order),
  the `use_pbc` analysis cases.
- **AN-04 Minimum-image vectors for triclinic cells.** MDATK's `minimum_image_vectors` corrected
  orthorhombic cells only (angles within `np.allclose` of 90), so H-bond angles, Mg geometry,
  stacking offsets and the energy net force were wrong across a face of a triclinic cell (net force
  195 vs 26 kcal/mol/Å for the same system), and for angles such as 90.0005° the pairs used
  triclinic images while the vectors were not corrected. MDBridge uses the pair search's image for
  every vector and one orthogonality test everywhere: the three angles exactly 90 after rounding to
  float32. *Tested:* spatial_extra_cases.json `improved`; systems_cases.json `periodic_tric_*`.
- **AN-05 Energy net force direction.** MDATK multiplied the real difference vector by the force
  divided by the clamped distance max(r, 0.5), so for r < 0.5 Å the force was scaled by r / 0.5.
  MDBridge uses the unit vector times the force at the clamped distance (zero for r = 0); for
  r >= 0.5 nothing changes, bit for bit. *Tested:* test_energy.cpp
  NetForceAtClampedDistanceHasFullMagnitude (open and across a face); the energy cases (expected
  values from the patched MDATK step in improvements_periodic.py).
- **AN-11 Base pairs on wrapped trajectories.** MDATK ignored the cell, so a duplex wrapped across a
  face had no base pairs (every `periodic_*` case: 0 per frame). With `use_pbc` and a periodic cell
  every donor-acceptor and C1'-C1' distance the detector reads is a minimum-image distance; without
  `use_pbc` nothing changes. The register proposed making each residue pair whole by its first
  atoms; per-distance images are used instead because the distances read are at most 12.5 Å while
  reference atoms across a pair (P-P about 18 Å) can be more than half a 25 Å cell apart, where whole
  residues would pick the wrong image. *Tested:* systems_cases.json `periodic_*_pbc` (basepairs).
- **AN-12 Stacking rings split by wrapping.** Centroid, normal and planarity came from raw positions,
  so a ring wrapped atom by atom was "non-planar" and missed. With `use_pbc` each ring atom is put at
  the minimum image of the ring's first atom first. *Tested:* systems_cases.json `periodic_*_pbc`
  (stacking).

## Readers and topologies

- **Self-bonds** (`CONECT 1 1`, kept by MDAnalysis) are dropped; the topology model has none.
- **TOP-01: chains from bonds only when the bonds hold the residues together** (MDATK 0.1.0,
  analysis/structure.py `chain_ids`, lines 75-84; core::chainIds). Without chain IDs or segments that
  tell chains apart, the bonded fragments do; but a PDB file whose only CONECT records are its
  ligand's leaves every other atom a fragment of its own, and MDATK 0.0.4.1 made every residue its own
  chain (no backbone links in the structure view, wrong chain colours and legend). When some residue's
  atoms lie in more than one fragment, every residue is in chain 0. Part of the trace analysis'
  version 5; the contacts of a group with itself take their strand ends from these chains ("Contacts
  of a group with itself"). *Tested:* test_topology.cpp (ChainsFromBondsOnlyWhenTheyHoldTheResidues);
  systems_cases.json `noh_conect_self` (the heavy-atom demo without chain IDs, CONECT for one bond of
  residue 24 only: one chain, so the contacts of residues 1-24 against themselves leave out every
  sequence neighbour, 12-13 included, and the trace has one chain); the generators' chain_ids is 0.1.0's
  (tests/parity/improvements_core_io.py).
- **`info` residue-name ranking:** equal counts are ordered by name (MDATK: numpy's argsort order,
  which depends on the CPU's sort kernel).
- **Distance selections** (`around`, `sphzone`, ...) compute distances directly. The grid-search
  artefact of MDAnalysis with cutoff 0 and no box (atoms on opposite faces reported at distance 0) does
  not occur. Pairs at exactly the cutoff may differ.
- **Unsupported selection features** are rejected with an error instead of being evaluated: `smarts`,
  `cyzone`/`cylayer` with coordinates, `type_index`, and bond / angle objects of topologies with bonds
  (marked `unsupported` in atom_selection_cases.json).
- **RMSD:** numpy's RuntimeWarnings for non-finite or empty input are not reproduced (MDATK ignores
  them).

### PDB, GRO and the loader (src/io/pdb_topology.cpp, loader.cpp, trajectory.cpp)

Expected data: tests/parity/improvements_readers_pdb.py, called by make_loader_cases.py,
make_export_cases.py, make_pipeline_cases.py and cli_parity.py. MDAnalysis runs on *equivalent* rewrites
of the files (a rewrite MDAnalysis reads the way MDBridge reads the original), and the errors MDBridge
words itself replace MDAnalysis'. Errors marked RM follow the reader-message rule
(docs/IMPROVEMENTS.md): they name the file and the line, say what was expected, are ValueErrors and are
never rewrapped in MDAnalysis' "Failed to construct topology ..." / ChainReader texts.

- **Reader warnings (LD-03).** MDATK loads with every Python warning ignored, so defaulted cells,
  elements, masses, serials and skipped records went unnoticed. MDBridge's readers report them through
  `io::readerWarning()` (src/io/include/mdbridge/io/warnings.hpp): one warning per kind and file, with
  a count and the first line. `loadSystem()` collects them in `core::System::warnings`
  (`readTopologyFile()`: `TopologyFile::warnings`); `info` prints each as `WARNING: <message>` on
  stderr, `analyze` (Pipeline::system()) and `export-pdb` log them as `WARNING: <message>` (hidden by
  `-q`, like their other log lines); a warning issued outside a load goes to `core::logWarning()`.
  *Tested:* test_loader.cpp (ReaderWarnings, SystemWarnings, WarningScopes); cli_cases.json (`info_pdb`,
  `export_pdb_trajectory`, the `inputs.dt_ps` cases).
- **Hybrid-36 CONECT serials (RD-B01).** CONECT serials are decoded like ATOM serials (`A0000` =
  100000), so files with more than 99,999 atoms keep their bonds (MDAnalysis: `invalid literal for
  int() ...`). *Tested:* io/loader/files/hy36.pdb.
- **Malformed CONECT records (RD-B09, RD-B11).** A record MDAnalysis calls corrupt (its length
  rule), or with a field that is no serial, is skipped alone with a warning (MDAnalysis drops every
  CONECT bond of the file, or fails); a blank partner field is no partner. The per-pair "CONECT record
  to TER entry" and the single-entry warnings become one counted warning each. *Tested:*
  conect_one_bad.pdb, conect_bad_int.pdb, conect_variants.pdb.
- **Bad hybrid-36 atom serial (RD-B02), RM:** `<file> line 1: invalid hybrid-36 atom serial 'Aa000'`
  (MDAnalysis: KeyError `'a'` or UnboundLocalError). *Tested:* hy36_bad.pdb.
- **One atom-line rule (RD-B04).** Both passes take a line as an atom when columns 1-6 are `ATOM  ` or
  `HETATM` (MDAnalysis' topology pass strips the line first and tests a prefix, its coordinate pass does
  not, so an indented line gave `Inconsistency in file ...`). Other lines that start with ATOM/HETATM
  (indented, `ATOMS`, `ATOM 123456`) are ignored with one warning. *Tested:* leading_space.pdb.
- **Model and record errors (RD-B05), RM:** `<file>: no ATOM or HETATM records`, `<file> line 5: ATOM
  or HETATM record after END (line 4)`, `<file>: model 2 has 6 atoms, model 1 has 7 (line 11)`
  (MDAnalysis: numpy IndexErrors, or the Inconsistency error when the model is read). Every model's
  atom count is checked when the file is opened, so a file with inconsistent models fails at load
  instead of in the middle of an analysis. *Tested:* remarks_only.pdb, endmdl_first.pdb,
  models_mismatch.pdb, models_more.pdb.
- **Empty files (RD-B06), RM:** `<file>: file is empty` for PDB and GRO (MDAnalysis: `Compressed file
  ended before the end-of-stream marker was reached`). *Tested:* empty.pdb.
- **Text that is not UTF-8 (RD-B07).** Bytes that are not part of valid UTF-8 are read as Latin-1, with
  one warning naming the first line (MDAnalysis rejects the file). HEADER / COMPND / REMARK texts are
  cut by characters of the decoded line (MDAnalysis cuts bytes, so a cut through a character failed).
  *Tested:* latin1_name.pdb, invalid_utf8.pdb, header_cut_utf8.pdb.
- **Bad coordinates (RD-B08), RM:** `<file> line 3: x coordinate '   1.0x0' is not a number` (with
  `(model k)` in multi-model files; GRO likewise with `(frame k)`). *Tested:* bad_coordinate.pdb.
- **Cells do not depend on the read order (RD-B03).** Every model's cell is fixed when the file is
  opened: its last CRYST1, else the cell of the nearest earlier model in the file (MDAnalysis: of the
  model read before, so random access gave other cells). A CRYST1 before the first MODEL counts as
  earlier, so the common layout "one CRYST1, then MODEL records" (cpptraj) keeps its box (MDAnalysis
  never reads it). CRYST1 placeholder / unreadable-record warnings come once, with the line.
  *Tested:* models_some_cryst.pdb and models_one_cryst.pdb (in and out of order), export cases.
- **Partial element column (RD-B10).** Atoms whose columns 77-78 are blank, in a file where others are
  filled, get type, element and mass guessed from the name (with the residue rule), as in a file without
  the column (MDAnalysis: type `""`, mass 0, silently). One warning counts the atoms whose mass stays
  unknown (types that are no element). *Tested:* elements.pdb, segids.pdb, conect_duplicate_serial.pdb
  (dumps and export cases).
- **Per-atom warnings (RD-B11)** (unknown elements, missing resids, made-up serials) are one counted
  warning each.
- **No time information (RD-B13).** PDB and multi-frame GRO files keep 1 ps between frames, and warn
  that the file has no time information (unless inputs.dt_ps is given).
- **GRO field width (RD-G01).** The width is the distance between the decimal points of y and z, and the
  x field's point must agree (GROMACS' own rule); otherwise `<file> line 3: cannot determine the
  coordinate field width ...` (MDAnalysis takes the first point from column 26 and read 11-character
  fields as 1-character ones, silently). *Tested:* wide.gro.
- **GRO structure errors (RD-G02, RD-G03, RD-G04), RM:** `<file>: missing box line after atom 7 (line
  9)`, `<file>: the header (line 2) says 7 atoms but the file has 4 atom lines`, `<file>: no atoms (the
  atom count on line 2 is 0)`,
  `<file> line 2: atom count ' seven' is not an integer` (MDAnalysis: UnboundLocalError, IndexError,
  `invalid literal for int()`). *Tested:* no_box.gro, too_few.gro, bad_count.gro.
- **GRO box line (RD-G05).** When splitting on blanks fails, the values are read as 10-character fields
  (GROMACS' %10.5f, which run together beyond 9999 nm), else as run-together numbers with five decimals,
  **signs kept** (MDAnalysis' fallback pattern dropped them); otherwise `<file> line 10: GRO box line
  '   3.0   4.0' has neither 3 nor 9 values`. MDATK 0.1.2 (report item 072) refuses every box line but
  blank-separated and unsigned run-together ones; MDBridge keeps reading GROMACS' signed 10-character
  fields: a triclinic box has negative vectors, and they run together when they fill the ten columns.
  *Tested:* neg_box.gro, packed_box.gro, bad_box.gro.
- **GRO boxes that are no cell (RD-G06)** warn: `<file>: 1 box is zero; no periodic box (line 10)`,
  `... box has vectors that do not form a cell ...`. *Tested:* zero_box.gro, bad_cell.gro.
- **Multi-frame GRO (RD-G07).** Every frame of a GRO file is read (GROMACS trajectories are such frames
  one after another; MDAnalysis reads the first only). A later frame with another atom count is an
  error; text after the last frame that is no complete frame is ignored with a warning. MDATK 0.1.2
  (report item 046) reads the first frame and warns; MDBridge keeps reading them all. *Tested:*
  frames.gro.
- **Mixed chains (LD-01).** Each trajectory gets the format of MDATK's extension table for its own
  extension (MDATK applied the table only when all files shared one extension: `.rst7` + `.inpcrd`
  failed, `.crd` became CHARMM CRD). *Tested:* loader_cases.json (time.rst7 + time.inpcrd).
- **GROMACS .top (LD-02).** `.top` stays parm7 (MDATK's mapping), but a file whose first line is not
  `%VE` gives `<file>: not an Amber parm7 topology (GROMACS .top files are not supported)`. *Tested:*
  test_loader.cpp GromacsTopFile.
- **Time step validation (LD-04).** validate() reports `The time step override must be a positive number of
  ps (not set or 0: the times stored in the trajectory).` (MDATK 0.1.2's words since PRJ-14) for NaN, infinite
  and negative values, and loadSystem() rejects them
  (MDATK passed them on: NaN or decreasing times). *Tested:* test_project_model.cpp ValidateTimeStep,
  test_loader.cpp InvalidTimeStep, loader_cases.json.
- **The time step override replaces the files' times (LD-05).** With `inputs.dt_ps` set, frame k of
  the trajectory (of the chain, counted from 0) is at k x dt_ps whatever the files' time stamps, for
  every consumer (analysis time axes, the frame axis without analyses, frames chosen by time); a file
  that stores its own times with another step says so: `inputs.dt_ps (2.5 ps) replaces the time step in
  <file> (10.0 ps)`. The cache keys' input fingerprint gets `"time_axis": "frame x dt_ps"` when the
  override is set, so results cached with the file's times are recomputed. MDATK 0.0.4.1 (MDAnalysis'
  `dt`) kept a NetCDF file's stored times, so its time axis disagreed with the PDB export by time (frame x
  dt) and, for a chain of NetCDF files each starting at its own first time, was not monotonic; MDBridge
  first kept the file's times with a warning. This follows MDATK 0.1.0 (`mdatk/io/loader.py` _FrameTimes,
  `analysis/base.py` run_analyses, `pipeline.py` input_fingerprint): MDBridge applies it in
  `io::openTrajectory` / `openTrajectories` (`io::withFrameTimes`) and to coordinates read from the
  topology file (MDATK 0.1.0's run_analyses uses frame x dt_ps there too). *Tested:* `Loader.SystemWarnings`,
  trajectory cases.json (every case with a dt), pipeline_cases.json, cli_cases.json, the analysis cases
  with `inputs.dt_ps`.
- **No coordinates (LD-06):** `<file> has no coordinates; give a trajectory with --traj` (MDATK:
  AttributeError `No trajectory loaded into Universe`, a traceback in `info`). *Tested:*
  loader_cases.json, cli_cases.json `info_parm7_alone`.

## Amber, DCD and GROMACS readers (docs/IMPROVEMENTS.md 2.1, 2.4-2.6)

Expected data: the generators record MDAnalysis; tests/parity/improvements_readers_amber.py turns
it into MDBridge's behaviour (per item, below). Error texts follow the reader-message rule: they name
the file and, where known, the line, columns, section or frame. Warnings go through the reader-warning
channel (LD-03, `io::readerWarning`); tests/data/io/trajectories/cases.json lists each case's
warnings (`warnings`, computed by improvements_readers_amber.trajectory_warnings(); test_trajectory.cpp
expects exactly these, and none for the other cases).

parm7 topologies (src/io/parm7.cpp; tested by io/parm7/topology*, test_parm7.cpp
`ImprovedTopologyRules`):
- **RD-P01** An unknown section right after POINTERS is skipped like one anywhere else (MDAnalysis:
  `UnboundLocalError ... 'numlines'`). unknown_first.parm7 loads. MDATK 0.1.2 (report item 042) refuses
  the file and asks to move the section to the end; MDBridge keeps skipping it: the position of a
  section it does not read is no reason to refuse the topology.
- **RD-P02 / RD-P03 / RD-P04** Python texts replaced: `<file>: unexpected end of file in %FLAG MASS
  (expected 8 data lines, found 1)`; `<file>: required section %FLAG POINTERS is missing` (was an
  empty StopIteration); `<file>: required section %FLAG ANGLES_WITHOUT_HYDROGEN is missing` (was
  KeyError `'anga'`); `<file> line L: expected a %FLAG line after the 8 data lines of %FLAG MASS,
  found '...'`; `<file> line L: expected %FORMAT or %COMMENT after %FLAG MASS, found '...'`;
  `<file> line L, %FLAG RESIDUE_POINTER field 2: '1x' is not an integer`; a second header line
  without a second word is the "'TITLE' missing in header" error (was IndexError). POINTERS is read
  up to the next %FLAG: any count of at least 12 values is accepted (`<file>: %FLAG POINTERS needs
  at least 12 integers (found N)`, `<file> line L: %FLAG POINTERS value 'x' is not an integer`), so
  pointer_lines_short.parm7 (30 values in 3 lines) loads.
- **RD-P05** A blank numeric field before the last non-blank field of a line is an error (`<file>
  line L: blank field F in %FLAG MASS`) instead of shifting every later value. A blank text field
  there is the empty string (chain_blank.parm7: residue 3 has chain ID "", MDAnalysis drops it and
  ignores RESIDUE_CHAINID). Trailing blank fields stay allowed.
- **RD-P06** Data lines are counted from each section's %FORMAT (fields per line), not from a fixed
  per-section constant: charge_three_per_line.parm7 (`3E24.16`) loads.
- **RD-P07** `D` / `d` exponents are accepted in real fields.
- **RD-P08** RESIDUE_POINTER must start at 1, increase strictly and stay within the atoms
  (`<file>: %FLAG RESIDUE_POINTER is not increasing at residue 3 (11, then 6)`, `... residue 1 starts
  at atom 3; the first residue must start at atom 1`); MDAnalysis accepted such files with wrong
  residue membership (resptr_zero, resptr_unsorted, residue_pointer_offset are now errors).
- **RD-P09** `<file>: ATOMIC_NUMBER 119 of atom 1 is not an element` (was KeyError `119`).
- **RD-P10** Bond, angle and dihedral entries are checked: `<file>: %FLAG BONDS_INC_HYDROGEN entry k:
  atom index 4 is not a multiple of 3` / `refers to atom 41 of 40` / `is negative`, `... entry 5 has 2
  of 3 values` (negative third and fourth dihedral indices are Amber flags and stay accepted).
- **RD-P11** Topology errors never name MDAnalysis' parser classes. parm7: every error names the
  file (MDBridge never wrapped them). PDB: an error that is not one of the reader's own RM messages
  reads `<file>: cannot read PDB topology: <message>`. GRO: `<file> line 6: residue number '    x'
  (columns 1-5) is not an integer` (or `atom number ... (columns 16-20)`), `<file> line 5: no atom
  name in columns 11-15` (MDAnalysis: `Failed to load from the topology file ... with parser <class
  'MDAnalysis.topology.GROParser.GROParser'>.\nError: Couldn't read the following line ...` / `Missing
  atom name on line: 5`). *Tested:* bad_line.gro, missing_name.gro (loader topology_cases.json).
- **RESIDUE_CHAINID with the wrong count (LD-03)** is ignored as before (one segment SYSTEM), with
  `<file>: %FLAG RESIDUE_CHAINID has 7 values for 8 residues; chain IDs are not read`. *Tested:*
  test_parm7.cpp TopologyVariants (chain_short, chain_long).
- **RD-P12** Charges are the field divided by 18.2223 in float64 (MDAnalysis: float32 field divided
  by float32(18.2223) in float32, ~1e-8 relative error). Every expected value built from a parm7
  topology (topology dumps, selections, energies, the command line) uses these charges:
  improvements_readers_amber.apply() (called by independent_tables.apply()) wraps TOPParser.parse.
- **RD-P14** Count mismatches: `<file>: %FLAG MASS has 39 values for 40 atoms` (was "Length of masses
  does not match number of atoms.\nExpect: 40 Have: 39").

Amber NetCDF (src/io/netcdf.cpp; io/trajectories/cases.json):
- **RD-N01** Cell lengths (0, 0, 0) mean no cell for that frame (MDAnalysis: TypeError
  `'NoneType' object is not subscriptable`). zero_box.nc loads.
- **RD-N02** Atom-count mismatch: the message of the other readers, `The topology and NCDF trajectory
  files don't have the same number of atoms!\nTopology number of atoms 8\nTrajectory: <file> Number
  of atoms 7` (was advice about MDAnalysis' n_atoms argument); in a chain, the chain's checks report
  it (chain_atoms_differ_nc).
- **RD-N03** `<file>: variable 'coordinates' has no 'units' attribute (expected 'angstrom')`, `...
  'units' attribute of variable 'x' is not text ...` (were AttributeErrors).
- **RD-N04** `<file>: file is empty`, `<file>: unsupported NetCDF variant (CDF-5)`, `<file>: truncated
  header`, `<file>: corrupt NetCDF header (...)`, `<file>: file ends inside frame 3 (expected N bytes,
  found M)` (were numpy / mmap texts).
- **RD-N05** A streaming record count (0xFFFFFFFF) takes the records the file holds (new case
  streaming.nc); no records: `<file>: trajectory has no frames`.
- **RD-N06** dt is computed from the scaled times, as the frames' times are (MDAnalysis ignored the
  time scale_factor for dt): mda_scaled, coords_int_f64scale, coords_float_f64scale,
  time_short_scaled.
- **RD-N07** A cell variable without the frame dimension, (cell_spatial) / (cell_angular), is the
  cell of every frame (new case cell_constant.nc); any other shape is an error (cell_per_frame_scalar).
- **RD-N08** CDF-1 (32-bit offsets) files are read, with `WARNING: <file>: NetCDF file uses 32-bit
  offsets (CDF-1); the Amber convention asks for 64-bit offsets (CDF-2)`. cdf1, cdf1_dt and
  chain_bad_first load (expected data: MDAnalysis on a CDF-2 copy).
- **RD-N10** A file of more than one frame without a time variable (and no inputs.dt_ps) warns once,
  when it is opened, in the PDB / GRO readers' words (RD-B13): `<file>: the file has no time
  information; frames are taken to be 1 ps apart (set inputs.dt_ps for the real time step)`
  (MDAnalysis: `Reader has no dt information, set to 1.0 ps` on every dt / time access).

Amber ASCII (src/io/amber_ascii.cpp):
- **RD-A01** One frame without a box line is one non-periodic frame (MDAnalysis: empty
  StopIteration; MDATK 0.1.2, report item 040: an error, `a single frame without a box line cannot be
  read`). MDBridge keeps reading it: with the topology's atom count the frame is complete, so there
  is nothing to refuse.
- **RD-A02** The layout is checked against the atom count at open: every coordinate line has 10
  fields, the frame's last 3N mod 10 (or 10); `<file> line L: expected 10 coordinates for 7 atoms,
  found 5 (does the topology match?)`; the line after the first frame is a box line (3 values) or the
  next frame's first line, else `<file> line 5: expected a box line (3 values) or the first 10
  coordinates of the next frame, found 4 values ...` (MDAnalysis mis-framed the data or gave numpy's
  reshape text).
- **RD-A03** One atom: box lines are recognised (every second line, when there is an even number of
  data lines and all of them hold three positive values); MDAnalysis read 3 periodic frames as 6.
  MDATK 0.1.2 (report item 047) only warns that box lines may be read as frames; MDBridge keeps
  recognising them.
- **RD-A04** Trailing blank lines are ignored; an incomplete last frame is ignored with `<file>: the
  last frame is incomplete (lines 18-18) and is ignored` (partial.mdcrd). Frame count = complete frames.
- **RD-A05** `<file> line 2, columns 1-8: '********' is not a number (Fortran overflow: the value does
  not fit the field)`; rst7: `<file> line 2: time 'abc' is not a number`, `... atom count 'abc' is
  not a non-negative integer`, `<file> line 6: expected 6 coordinates, found 3 (the file has 8
  atoms)`, `<file>: the file ends at line 3; 7 atoms need 6 lines`.
- **RD-A06, RD-B06** `<file>: file is empty` (mdcrd and rst7: cases mdcrd_empty, rst7_empty) /
  `<file>: no frames after the title` (were EOFErrors).

DCD / XTC / TRR (src/io/dcd.cpp, gromacs.cpp):
- **RD-D01** NSAVC = 0 is read as 1: dt = DELTA, times (frame + ISTART) * DELTA, with `<file>: the
  DCD header's frame interval (NSAVC) is 0; it is taken as 1 step` (MDAnalysis: ZeroDivisionError;
  MDATK 0.1.2, report item 043, refuses the file: `DCD header has frame interval (NSAVC) 0`). MDBridge
  keeps reading it: the coordinates are intact, only the times are uncertain, and the warning says how
  they are taken. Expected data: MDAnalysis on a copy with NSAVC 1.
- **RD-D02** `<file>: 4-dimensional DCD files are not supported` (was numpy's broadcast text).
- **RD-D03** XDR errors name the file and, while reading a frame, the frame: `<file> frame 4: XTC read
  error = compression`, `<file>: XDR read error = magic`.

Error classes: the new reader errors (NetCDF, mdcrd, rst7, DCD 4-D) are OSErrors, so a chain of files
reports them as they are (a ValueError would be rewrapped as "Unable to read <file> with <class
...>"); parm7 errors are ValueErrors.

## Selections (src/core/atom_selection.cpp, src/core/selections.cpp)

The selection language stays MDAnalysis' (keywords, precedence, matching). Where MDAnalysis or MDATK
selects the wrong atoms, accepts a typo silently or reports an internal Python text, MDBridge does
the following instead. *Tested* (all items): tests/data/selections/atom_selection_cases.json,
atom_selection_distance_cases.json and selections_cases.json, whose MDAnalysis / MDATK answers
tests/parity/improvements_selections.py turns into MDBridge's (its model of the grammar is checked
against MDAnalysis on every case whose answer is kept); tests/core/test_atom_selection.cpp and
test_selections.cpp; cli_cases.json (`info_groups`); framework_cases.json (cache keys).

- **SEL-01 Reversed `prop` operands.** `prop 6 > x` means x < 6 (the operator is mirrored).
  MDAnalysis negates it (x <= 6), so the boundary was included or excluded the wrong way round.
- **SEL-02 Malformed `prop` operators** are errors: `invalid operator '><' in prop (use <, >, <=,
  >=, ==, !=)`. MDAnalysis dropped text before the operator (`prop x ><5` meant x < 5) or failed with
  Python texts (`too many values to unpack`, `could not convert string to float: '>'`). The
  operator is the run of `<>=!` characters after the property; anything else is reported.
- **SEL-03 Arguments that run out** name what the keyword expects: `around: expected a distance
  and a selection, e.g. 'around 3.5 resname MG'` (likewise isolayer, sphzone, sphlayer, cyzone,
  cylayer), `point: expected x y z radius`, `atom: expected segid resid name`, `same: expected
  'same <property> as <selection>'`, `prop: expected 'prop [abs] <property> <op> <value>'`.
  MDAnalysis: `float() argument must be ... not 'NoneType'`, `pop from an empty deque`, `deque
  index out of range`, `argument of type 'NoneType' is not iterable`, ...
- **SEL-04 End of the selection.** `Unexpected end of selection after 'and'` (any token: `name`,
  `not`, `(`, `group`, ...) and `Unexpected end of selection (expected ')')` replace MDAnalysis'
  `Unknown selection token: 'None'` / `Unexpected token 'None'` / `Unexpected token: 'None'
  Expected: ')'`. A selection of blanks only is `empty selection` (an empty string still selects
  nothing).
- **SEL-05 `atom` arguments** may not be keywords, `and`, `or` or parentheses (`atom A 1 and` is
  `atom: expected segid resid name`; MDAnalysis read `and` as the atom name and selected nothing). A
  leading backslash escapes, as for other values (`atom \and 1 P`: segid `and`).
- **SEL-06 Distance keywords** no longer raise the grid search's errors (`Cutoff ... too large for
  box (max ...)`, `Cutoff must be positive`, `Any of the box dimensions cannot be 0`), which
  depended on the atom counts and the box; every cutoff gets exact minimum-image distances. A
  negative distance or radius is always an error (`around: distance must not be negative`,
  `sphzone: radius must not be negative`, also isolayer, sphlayer, point); MDAnalysis selected
  nothing for a negative cutoff on the brute-force route. *Also tested:* AtomSelection.CutoffsBeyondTheBox.
- **SEL-08 Messages.** `Unknown 'same' property 'RESID' (choose one of: fragment, x, y, ...)`
  instead of `Unknown same property : RESIDChoose one of : dict_keys([...])`; an unknown token whose
  lower-case spelling is a keyword gets a hint: `Unknown selection token: 'AND' (keywords are lower
  case: did you mean 'and'?)`, and since SEL-19 a misspelt one too: `Unknown selection token:
  'resnam' (did you mean 'resname'?)`. New messages are not wrapped in `Selection failed: '...'`.
- **SEL-09 Float ranges** (`mass`, `charge`, ...) accept in each bound what a single value accepts
  (`mass 12:+13`, `mass -inf:inf`, `charge 1E-1:2`); a piece that is no number and no range of two
  numbers is `Failed to parse number: <piece>` (`mass :3`, `mass 1:2abc`). MDAnalysis failed with
  `could not convert string to float: ''` and ignored text after the upper bound.
- **SEL-10 Reversed `resid` ranges** (lower resid above the upper one) select nothing, with or
  without insertion codes. With insertion codes MDAnalysis selected both end residues (`resid 3:1`
  on a PDB file: residues 3 and 1).
- **SEL-13 Element fallback per atom** (`atomElements`, used by heavy-atom filters, H-bonds, Mg
  ligands, generic LJ in energy and the structure panel): an atom without an element gets the guess
  from its own name; atoms with one keep it. MDATK guessed every atom of the group from its name as
  soon as one atom had no element, so an atom's element depended on the group it was in (one Amber
  extra point switched a whole system to name guessing; `CL1` became C). No recorded case changes
  (their topologies have all elements or none), but results can change for topologies with partly
  missing elements, so the analyses that use elements are bumped (contacts, energy, hbonds, mg,
  basepairs, trace, proximity, atoms; "Analysis cache" above).
- **SEL-14 Invalid group names in `group:`.** The name after `group:` runs to the next blank or
  parenthesis; a name a group may not have (validate()'s `[A-Za-z0-9_.-]+`), or a defined group with
  such a name, is `group name 'bad name' may only contain letters, digits, '_', '.' and '-'`. MDATK
  resolved `group:bad name` as the group `bad` ("unknown residue group 'bad'") and left `group:Ünï`
  to MDAnalysis (`Unknown selection token: 'group:Ünï'`); `group:A+B` and `group:a'b` were names.
- **SEL-15 Repeated group names:** the first group of a name wins in `group:` expansion and in the
  groups recorded in cache keys, as in `core::group()` and the GUI (MDATK: the last one in the
  expansion). validate() still reports the repetition.
- **SEL-19 Selection errors: MDATK 0.1.x's frame, MDBridge's messages, hints** (follows MDATK
  0.1.1 `mdatk/selections.py` `syntax_error`, `_syntax_hint`, `suggest`; also covers SEL-04,
  SEL-08 and CLI-07). `select()` reports `invalid selection 'X' (expanded: 'Y'): <message>
  (<hint>)`: the text as written (stripped), its expansion only when it differs (also from the text
  after `sel:`), the parser's own message (SEL-03, SEL-04, SEL-08 ...; MDATK 0.1.x shows
  `MDAnalysis says: <MDAnalysis' message>`, which MDBridge has no use for) and a hint where one
  helps. MDATK 0.0.4.1 printed `invalid selection 'X' -> 'Y': ...`, the expansion even when it was
  the text itself (`invalid selection 'name (' -> 'name (': ...`). The hints, as 0.1.x's:
  - a token that is (by case or a typo) a group's name: `Unknown selection token: 'Target' (to use
    the residue group write group:Target)`, in place of a keyword hint;
  - a misspelt keyword: `(did you mean 'resname'?)` (`keywords are lower case: did you mean 'and'?`
    when only the case differs, as SEL-08); no hint for `and` / `or` themselves where a selection
    should start, or when nothing is close (0.1.x: `'foo' is not a selection keyword`, which repeats
    the message);
  - `group Target` (MDAnalysis' own group keyword): `Selection failed: 'Failed to find group:
    Target' (write group:Target, with a colon, to use the residue group)`, or `(residue groups are
    written group:<Name>)` when no group is close;
  - `Unexpected token: 'x' Expected: ')'`: `(a parenthesis is not closed)`. The end of the selection
    needs no hint: SEL-04's `Unexpected end of selection (expected ')')` says it (0.1.x hints at
    MDAnalysis' `'None'` token instead);
  - an upper-case `AND`, `OR` or `NOT` read as a value: `invalid selection 'resid 1 AND name P':
    Selection failed: 'Failed to parse value: AND' (keywords are lower case: did you mean 'and'?)`,
    for the first such word of the expansion, when no other hint applies (MDATK 0.1.2
    `syntax_error`; an unknown token keeps its own hint, so `NOT name P` gets SEL-08's). *Tested:*
    selections_cases.json (`resid 1 AND name P`, `resid 1 Or (resid 2)`, `NOT name P`).

  "Close" is 0.1.x's `suggest`: a candidate equal ignoring case, else Python difflib's
  `get_close_matches(..., n=1, cutoff=0.6)` on the lower-case spellings, reimplemented in
  `core::suggestName` / `core::similarity` (src/core/suggest.cpp; no suggestion for a name of 200 or
  more characters, where difflib's junk heuristic would start). The errors carry their kind and
  offending token (`SelectionError::kind()`, `token()`), as 0.1.x's do, so that a later change can
  put the setting's location in front of the message. *Also tested:* `Selections.SuggestLikeDifflib`
  (ratios and suggestions against difflib, selections_cases.json `similarity` / `suggest`),
  `Selections.MessagesNameTheProblem`; cli_cases.json (`info_groups`, `export_bad_selection`).
- **SEL-20 Unknown groups suggest the group meant** (follows MDATK 0.1.1 `selections.py`
  `unknown_group_error`). `unknown residue group 'Tagret' (defined: Aptamer, Target); did you mean
  'Target'?`, and when a group's own selection names it, `unknown residue group 'Tagret' in the
  selection of group 'Uses' (defined: ...)` (MDATK 0.0.4.1 named neither). The defined groups are
  listed once each, in order. *Tested:* selections_cases.json (groups set `typos`).
- **SEL-21 Circular group definitions named** (follows MDATK 0.1.1 `selections.py`
  `expand_groups`). A group whose expansion reaches itself is `group definitions are nested in a
  circle: group:Circle1 → group:Circle2 → group:Circle3 → group:Circle1`, from the group where the
  expansion started; MDATK 0.0.4.1 expanded until the depth limit and reported `group definitions
  are nested too deeply (circular reference?)`, which now only nine nested distinct groups give.
  *Tested:* selections_cases.json (`Loop1` / `Loop2`, `Circle1` ...).
- **SEL-22 Why a selection matched nothing** (follows MDATK 0.1.1 `selections.py`
  `explain_empty`). `selection 'group:Far' matched no atoms: group 'Far' (residues '900-910')
  matches no atoms - the structure's residues are numbered 1-302`: each group the text uses is tried
  on its own, the empty ones are named with their definition (residue ranges add the structure's
  residue numbers); otherwise each top-level and / or part is tried: `selection 'name P and resid
  999' matched no atoms: the part 'resid 999' matches no atoms`, or `each part matches atoms, but
  not in this combination (check 'and' / 'or')`. Parts that do not stand alone (`around 3 ...`) are
  skipped. The tries use the same structure and frame as the selection (with `use_pbc` off, an open
  box, SEL-17). The text is shown stripped. MDATK 0.0.4.1: `selection 'X' matched no atoms`.
  *Tested:* selections_cases.json, cli_cases.json (`info_groups`), analysis micro / variant cases.
- **SEL-16 (kept)** A residue number in a group's ranges means `resid N`, as the `resid` keyword:
  `45` excludes `45A` on files with insertion codes; ranges `44-46` include them. **SEL-11 (kept)**
  `and` and `or` have the same precedence and combine left to right (`A or B and C` is
  `(A or B) and C`); parenthesise to group otherwise.

## Density maps (src/io/include/mdbridge/io/mrc.hpp)

- Truncated or corrupt gzip data raises MapError naming the file ("file too short for an MRC header",
  "file is shorter than its header says", "Error -3 while decompressing data: ...", "CRC check failed
  ...", ...) where Python raises EOFError / zlib.error / BadGzipFile without the path. A member's
  trailer is checked only when the map needs data beyond it.
- Header sizes beyond the file raise "file is shorter than its header says" without allocating
  (Python: MemoryError or OverflowError).
- min/max of maps whose extreme is ±0 may differ in the sign of the zero; a NaN result keeps the first
  NaN's bits.
- Simulated maps use the C library's exp(), as numpy does without SIMD kernels.

## Project files

- An integer field given an integral number beyond 64 bits is an "expected an integer" error (Python
  keeps a big integer). NaN or infinity in an integer field gives "cannot convert float NaN to integer"
  / "cannot convert float infinity to integer" as a ProjectError.
- A planner node's `files` value that is not a string gives "<where>.files.<port>: expected a file
  path, got <repr>" (MDATK crashes).
- **Windows paths** (src/core/include/mdbridge/core/ntpath.hpp). MDATK 0.0.4.1 has a Windows build
  (a beta: `packaging/windows`, MSYS2's Python bundled with PyInstaller); there `resolve_paths` uses
  Python's `ntpath` as it is: `expanduser`, the path itself when `isabs`, else
  `normpath(join(folder, path))`. MDBridge's rules: `/` and `\` both separate; drive, UNC and
  root-relative paths are absolute (root-relative takes the project directory's drive); `C:x` resolves
  against the project directory when that is on drive C, otherwise against `C:/`; `~` expands to
  %USERPROFILE% (else %HOMEDRIVE%%HOMEPATH%) and `~user` as `ntpath.expanduser` guesses it (the
  profile directory's sibling `C:\Users\user` when the profile directory is named %USERNAME%, else
  unchanged); results are normalised and written with `/` (`C:\data\..\a.pdb` → `C:/a.pdb`); device
  paths (`\\?\`, `\\.\`) are kept as written; comparison is case-sensitive (MDATK never calls
  `normcase`; the same-drive test of `C:x` ignores the letter's case, as `ntpath.join` does). On
  Linux paths follow posixpath exactly, as MDATK does. Deliberate differences from MDATK's
  Windows build (checked with Python 3.12's and 3.13's `ntpath`), each for one reason: a stored path
  means one file, whatever the process's per-drive current directories, the Python version bundled or
  how the path was typed.
  1. *Separators and normalisation.* MDATK writes `\` in resolved relative paths
     (`C:\projects\p\sub\a.pdb`) and keeps absolute ones exactly as given (`C:\data\..\a.pdb`,
     `C:\Users\me/a.pdb` from `~/a.pdb`, `\\server\share\x\..\a.pdb`); MDBridge normalises every
     result to one generic form with `/` (the same file; one text to compare and store; the
     command line prints it so, the interface shows it with `\`, WN-12).
  2. *A drive-relative path on another drive.* `D:a.pdb` with the project on C: MDATK keeps `D:a.pdb`,
     which Windows resolves against the process's current directory on drive D when the file is opened
     (a GUI program does not control it); MDBridge uses `D:/a.pdb` (`D:` alone: `D:/`).
  3. *Root-relative paths and the Python version.* `\data\a.pdb`: Python 3.13 (and MDBridge) put it on
     the project directory's drive; Python 3.12 and older count it as absolute and keep `\data\a.pdb`
     (the current drive when opened). Which Python MDATK's bundle has depends on MSYS2 at build time;
     MDBridge's rule does not.
  4. *`cleaning.cpptraj_path`* counts as a path when it holds `/` or `\` (MDATK: `os.sep`, `\` only),
     so `bin/cpptraj` is resolved against the project directory as `bin\cpptraj` is, instead of against
     the current directory when cpptraj is started.
  5. *Output directories against the current directory* (`output.out_dir` relative or empty): MDATK's
     `abspath` asks Windows (`GetFullPathNameW`: per-drive current directories; trailing dots and spaces
     of names removed); MDBridge applies the string rules above to the current directory.
  6. The recent-projects list is in `%APPDATA%\MDBridge\settings.toml` (owner decision D16, PRJ-12;
     MDATK's Windows build: `%USERPROFILE%\.config\mdatk\settings.toml`, not shared).
  *Tested:* tests/core/test_ntpath.cpp on every platform (`~user` against Python 3.13's
  `ntpath.expanduser`).
- **PRJ-01: every numeric analysis parameter is validated.** MDATK checks only `contacts.cutoff <= 0`
  and Mg inner > outer, so NaN passes everything, and negative or NaN H-bond, Mg, stacking and
  energy cutoffs, `energy.dielectric = 0` (infinite energies), angle cutoffs outside 0-180 and
  `proximity_search_radius <= 0` give silent zero, NaN or inf series. validate() now requires every
  cutoff, radius and tolerance to be a finite number > 0 ("H-bond distance cutoff must be
  positive." / "... must be finite."), the H-bond and stacking angle cutoffs to lie in [0, 180]
  ("... must be between 0 and 180 degrees."), and keeps the Mg inner <= outer check for valid
  cutoffs; the checks stand where MDATK's two did (core::analysisParameterProblems; milestone 9 A2 took
  MDATK 0.1.2's checks and words for them, PRJ-14). *Why:* silent
  nonsense results. *Tested:* project-model/validate_cases.json (new cases), cli_cases.json
  (info_invalid_parameters, analyze_invalid_parameters); tests/parity/improvements_cli.py applies
  the same checks to MDATK's validate().
- **PRJ-02: a clamped RMSD reference frame is reported.** `analyses.rmsd.reference_frame` beyond
  the analysed frames (or negative) is still clamped to the last (first) frame, now with
  `WARNING: RMSD: reference frame 999 is beyond the 24 analysed frames; using the last` (`... -3 is
  negative; using the first`). Results and cache keys are unchanged. *Tested:*
  analysis/demo_dry_variants.json (rmsd_reference_999 / -3), cli_cases.json
  (analyze_reference_beyond / _negative).
- **PRJ-03: RMSD targets with the same data key are a validation problem.** Labels `A B` and `A_B`
  both give the key `rmsd/A_B`; MDATK silently overwrites the first series. validate() reports
  `RMSD targets 1 and 2 give the same data key 'A_B'; rename one.` *Tested:* validate_cases.json
  (rmsd keys), cli_cases.json.
- **PRJ-04 / PRJ-05: index and frame texts.** `--set groups.--1.name=x` reports
  `groups.--1.name: no list element '--1'` and `--frames 1:x` reports
  `--frames: '1:x' is not a frame number or range` (MDATK: `invalid literal for int() with base
  10: ...`). *Tested:* cli_cases.json (init_set_index_dashes, init_frames_bad, init_frames_bad_part),
  test_commands.cpp.
- **PRJ-07: a Project property given as a key gets a hint.** `--set out_dir=x` (or a top-level
  `out_dir` / `cache_dir` / `workflow_dir` key in a project file) names the field meant in the
  unknown-key warning (PRJ-09): `project.out_dir (did you mean output.out_dir?)`
  (`output.cache_dir`, `workflow.out_dir`). *Tested:* from_dict_cases.json (properties as keys),
  cli_cases.json (init_set_property, init_set_cache_dir).
- **PRJ-09: unknown keys are kept (owner decision D9 of milestone 5).** MDATK warns about every key
  its model does not know (`project.workflow: ignoring unknown key 'parallel'`, one line each) and
  drops it, so saving a project of a later MDATK lost its settings (0.1.x's plan budgets, adopted
  runs, directory tags). MDBridge keeps every unknown key of every table, at any depth (lists of tables
  included), with its value and type as read, and writes it back after the table's own fields; one
  warning names them all: `project: 2 unknown keys kept and saved back unchanged (from a newer
  MDATK, or misspelt?): project.bogus, project.inputs.nope` (`core::unknownKeysWarning`; none when
  the file cannot be read). `--set` warns only about the keys it adds and, as MDATK, cannot set a
  key the model does not know (`unknown parameter`). Unknown keys inside an analysis section are part
  of that analysis' cache key, as everything in the section is. The keys MDATK 0.1.x added to the
  plan are modelled with 0.1.1's comments (config.py `WorkflowParams`, `PlanNode`):
  `workflow.supersede_runs`, `parallel`, `cpu_cores`, `gpus`, `last_node` and per step `adopted`,
  `dir_tag` (MDATK 0.1.x's `folder_tag`, read under both names and written as `dir_tag`: TERM-02);
  they are written only when the file had them, so files of MDATK 0.0.4.1 come out as
  before (unset means what 0.1.x reads for a file without them: `parallel` 1). Step logs of 0.1.x
  (statuses `waiting` and `stopped`, the step `workflow supersede`) are read and kept as they are.
  MDBridge still writes its own comments (0.0.4.1's, so options of step types 0.0.4.1 lacks have
  none). `mdatk_version` stayed what a later MDATK wrote (`0.1.1` was saved as `0.1.1`), files without
  it, or of 0.0.4.1 and older, got `0.0.4.1` (PRJ-15: the version their keys need); since PRJ-16 (D17)
  every save writes `mdbridge_version` instead. MDATK 0.1.1 only writes
  the key and drops it when reading (config.py `from_dict`, projectfile.py `read`); nothing branches
  on it. *Tested:* project-file/mdatk-0.1.1 (files MDATK 0.1.1 writes,
  tests/parity/make_mdatk_latest_projects.py run by regenerate_all.py with `--mdatk-latest`): what
  MDBridge reads equals what 0.1.1 reads, and a save keeps every key, value and order, the step log
  byte for byte (test_project_io.cpp `ProjectCompat`; the stamp: PRJ-16); from_dict_cases.json and
  cli_cases.json with tests/parity/improvements_core_io.py applying the same rule to MDATK.
- **PRJ-10: the step-log marker inside the settings is no log** (MDATK 0.1.0, projectfile.py
  `_log_start`, lines 399-418, and `append_log`, 488-492). MDATK 0.0.4.1 took the first marker line
  anywhere in a project file for the start of its log, so the marker pasted into the notes or a
  custom script (with a piece of another project file) made the next entry go without a marker of its
  own and the next save cut the settings at the notes: the file was no TOML. A marker starts the log
  only where the text before it is complete TOML (else the first one, for a damaged file), for saving,
  appending and moving the log out. A separate log file (`log_file`) that is gone starts again with the
  next entry instead of failing it. *Tested:* test_project_io.cpp (LogMarkerInsideTheSettingsIsNoLog,
  MissingSeparateLogStartsAgain, MdatkLatestProjectsSurviveASave: 0.1.1's file holds the marker in
  its notes and a script).
- **PRJ-11: comments stay valid TOML** (MDATK 0.0.13, tomlio.py `_comment_text`, lines 59-65 and
  171-174). Control characters other than tab in a comment (a free-form key such as a panel option
  named with one, which its comment quotes) become spaces, and a header item with line breaks is one
  comment line per line; MDATK 0.0.4.1 wrote them as they were, and the file did not load. Text
  without them is unchanged. *Tested:* test_toml_writer.cpp (CommentsHoldNoControlCharacters,
  MDATK 0.1.1's texts).
- **PRJ-12: the user settings file keeps its other entries** (AP-17; MDATK 0.0.14, projectfile.py
  `_user_settings` / `add_recent`). Updating the recent list rewrote the settings file MDATK and
  MDBridge share with `recent` alone, deleting what MDATK keeps there (RNAdo's `cat_proof`). Every
  other entry now stays in its place, with 0.0.14's comments, and the file is written to `.tmp` and
  renamed (MDATK writes it in place). Locations per owner decision D16: Linux keeps the shared
  `$XDG_CONFIG_HOME/mdatk/settings.toml` (else `~/.config/mdatk`) for the list, MDBridge's own
  settings go to `$XDG_CONFIG_HOME/mdbridge/` (`core::mdbridgeConfigDir`); Windows keeps both in
  `%APPDATA%\MDBridge\`. A settings file that is not TOML (cut off, edited by hand, not UTF-8) is not
  written over, which would lose every setting in it: it is renamed `settings.toml.unreadable`, with
  `WARNING: <file> cannot be read (<reason>): it is kept as <file>.unreadable and a new settings file
  starts`, and a new file holds the list; one that cannot be read at all (no permission, a directory) is
  left alone and nothing is written (`could not update the recent projects list: ...`). Before, both
  were replaced by a file holding `recent` alone. Follows MDATK 0.1.2 (`projectfile.py`
  `_settings_to_change`). *Tested:* test_project_io.cpp (RecentListKeepsOtherSettings: MDATK 0.1.1's
  text for the same file; UnreadableSettingsFileIsKept; ConfigFolders).
- **PRJ-13: on Windows a save waits for a program reading the file.** Project files, parameter logs,
  the settings file and recovery files are written to `<name>.tmp` and renamed over the file
  (`os.replace` in MDATK 0.0.4.1 and 0.1.1, no retry). Windows refuses to replace a file while
  another program has it (or the new file) open, even for a moment: a virus scanner, the search
  indexer or a sync client reading the file just written makes the save fail with `rename: Access
  is denied.` (seen in CI: GuiTests ap13_unsaved_changes, run 45790979168). MDBridge tries the
  rename again for up to 2 s (10 ms, doubling to 100 ms) while Windows reports the file busy
  (access denied, sharing or lock violation); after that, or on any other error, the save fails
  with the system's message as before, and `<name>.tmp` is removed (MDATK leaves it). On Linux a
  rename does not wait for readers: one try, as before. *Tested:* test_project_io.cpp
  (ProjectSave.AFailedReplaceLeavesNoTemporaryFile on every platform; on Windows
  WaitsForAProgramReadingTheFile, a handle sharing read, write and delete closed after 300 ms, and
  GivesUpOnAFileHeldOpen, a handle without delete sharing held past the 2 s).
- **RN-20: `visual.renderer = "vulkan"` is accepted** (owner decision D7, docs/specs/m4-plan.md).
  MDATK knows `auto`, `software` and `vtk` (VTK, optional); MDBridge's GPU renderer is Vulkan, so
  `vulkan` is a valid value besides them (`vtk` keeps meaning "the GPU renderer", RN-16), and the
  message for an unknown value reads `Unknown renderer 'opengl' (auto, software, vtk or vulkan).`
  Values stay case-sensitive as in MDATK; project files and their comments are unchanged. *Tested:*
  project-model/validate_cases.json ("renderer", "renderer vulkan", "renderer case", "everything");
  tests/parity/improvements_cli.py applies the same rule to MDATK's validate().

## Command line

- **No tracebacks.** Where MDATK crashes with a Python traceback (`info` with a parm7 file alone,
  corrupt gzip maps, map dimensions too large to allocate), MDBridge prints `error: <message>` and exits
  with 1. *Tested:* cli_cases.json (`mdatk_crash` cases), tests/cli/test_commands.cpp.
- **CLI-01: KeyErrors without Python's quotes.** `error: unknown analysis 'nope' (known: ...)` and
  `WARNING: skipping data source 'bogus@Nope': unknown analysis ...` (MDATK prints str(KeyError),
  the message's repr in quotes). The step log keeps `KeyError: '...'` (a project-file convention).
  *Tested:* cli_cases.json (analyze_unknown, analyze_layout), pipeline_cases.json.
- **CLI-02: external data is read before the frame loop.** A missing or unreadable
  `inputs.external` file fails before the analyses run (same message, `external data: ...`), so no
  run time is wasted and nothing is cached for the failed run; MDATK finds it after the pass.
  *Tested:* cli_cases.json (analyze_external_bad / _missing), pipeline_cases.json (errors).
- **CLI-03: `stop=end`** in `frame selection start=30 stop=end step=1 selects no frames ...`
  (MDATK: Python's `None`). *Tested:* cli_cases.json, io/loader/loader_cases.json,
  pipeline_cases.json.
- **CLI-04: map errors always name the map.** `density info` prints MapError texts with the path,
  gzip errors included (MDATK: `Not a gzipped file (b'XY')`, `CRC check failed ...` without it), and
  `{path}: cannot determine the byte order of the map header`; a MODE or cell angles that only make
  sense in the other byte order give `... byte order of the map header (mode 33554432)` / `(cell
  angles [...])` instead of `unsupported MRC mode 33554432` / `non-orthogonal cell angles [6.47e-41,
  ...]`. *Tested:* io/maps/read_cases.json, cli_cases.json (density_info_* compared in full).
- **CLI-07: selection errors** (`info`'s group entries, `analyze`, `export-pdb`) are SEL-19 ...
  SEL-22's: `invalid selection 'group:Broken' (expanded: '(name ()'): Selection failed: 'Unexpected
  token '(''`, `selection 'group:Target' matched no atoms: group 'Target' (residues '13-24') matches
  no atoms - the structure's residues are numbered 1-1`. *Tested:* cli_cases.json.
- **CLI-08: PDB export checks every frame first.** A frame with a coordinate beyond the PDB limits
  stops the export before any file is written: `PDB files must have coordinate values between
  -1000.000 and 9999.999 Angstroem: frame 2 is outside this range; no files were written.` (MDATK
  aborts at that frame and leaves the earlier files.) *Tested:* io/pdb/export/export_cases.json,
  cli_cases.json (export_coordinate_limits).
- **EXP-01: the PDB export's atom subset** (MDATK 0.0.10, io/pdb_export.py lines 19-40). A subset
  of commas only (`,`, ` , , `) is `',' names no residue group (leave the atom subset empty to export
  every atom)`, and a comma list of plain names that are not all groups names the first unknown one
  with the message `group:<name>` gets (`unknown residue group 'Nope' (defined: Aptamer, Target)`,
  with SEL-20's suggestion for a typo: `...; did you mean 'Target'?`);
  MDATK 0.0.4.1 parsed both as a selection (`Unknown selection token: 'Aptamer,'`).
  *Tested:* selections_cases.json (export cases, `Aptamer, Tagret` among them), with
  tests/parity/improvements_core_io.py.
- **EXT-01: two external series of one key keep both** (MDATK 0.1.0, io/external.py lines 111-121).
  Two files of one name (`run1/rmsd.dat`, `run2/rmsd.dat`) or two columns whose names read alike gave
  the same series key, and the later series replaced the earlier one. The later one now gets a key of
  its own, `rmsd.rmsd-2`, `-3` ..., labelled `rmsd: rmsd (2)` (the same column named twice still
  replaces). *Tested:* io/external/load_cases.json (duplicate_names, same_key_twice), with
  tests/parity/improvements_core_io.py.
- **A single-value option given twice takes the last value**, as argparse does (`--top`, `-o`,
  `--cache-dir`, `--frames`, `--project`, `--cpptraj`, `--conda-env`, `--only`, `--frame-list`,
  `--times`, `--selection`; a repeated `--traj` replaces the earlier list). This is MDATK's
  behaviour, listed because CLI11 rejects repeats by default. *Tested:* cli_cases.json
  (init_options_twice, analyze_options_twice, export_options_twice).
- JSON presets: `init` with a `.json` preset reports that MDBridge uses TOML project files.

## Demo, cleaning and citations commands (src/app/commands/demo.cpp, citations.cpp; src/analysis/cleaning.cpp; src/core/process.cpp)

`demo` is a port of MDATK's `mdatk/demo.py` and writes MDATK's files byte for byte for the same
arguments (demo.parm7, demo.nc; demo.mdatk.toml apart from `saved`): numpy's `default_rng(7)`
(normal, `shuffle`), numpy's evaluation order without fused multiply-adds, scipy's KD-tree queries
as exact searches. `clean` and the cleaning inside `analyze`, `render` and `export-pdb` are a port of
`mdatk/cleaning/cpptraj.py` and `conda.py`: the same cpptraj script (byte for byte apart from its
first line, CMD-08), directory (`<cache>/cleaned/<key>` or `cleaning.output_dir`), file
names, marker `MDATK_clean.json`, `conda run` command lines and messages, so MDATK and MDBridge reuse
each other's cleaned files. MDATK 0.1.1's demo.py, cpptraj.py and conda.py are unchanged from
0.0.4.1; its pipeline change is adopted (CMD-05). *Tested:* cli_cases.json (`demo_*`, `clean_*`,
`analyze_clean*`, `export_clean`, `demo_run` against the Qt program; tests/parity/cli_parity.py runs
a fake cpptraj and a fake `conda run`), tests/cli/test_cleaning.cpp.

- **CMD-01: `demo` refuses impossible arguments before writing anything.** `--n-frames 0` (MDATK:
  `error: [Errno 5] trying to go over trajectory limit` after writing demo.parm7), a negative count
  (`negative dimensions are not allowed`) and a time step that is not a positive finite number
  (MDATK writes a trajectory whose frames are all at 0 ps, go back in time or are at NaN ps, and a
  project with the PDB time `nanps`) give `the demo needs at least one frame (--n-frames 0)` and
  `the time between frames must be a positive number of ps (--dt 0.0)`; the library's sequence
  (not a command option) must have at least four of A, C, G, U (MDATK: KeyError or IndexError).
  MDATK 0.1.2 refuses them too, with the same messages (report item 092). *Tested:* cli_cases.json
  (demo_no_frames, demo_negative_frames,
  demo_bad_dt; tests/parity/improvements_cli.py patches MDATK's build_demo the same way),
  `Demo.RefusesImpossibleArguments`.
- **CMD-02: the demo's hint names MDBridge:** `Next: mdbridge render -p d/demo.mdatk.toml   (or:
  mdbridge gui d/demo.mdatk.toml)`. The files keep MDATK's texts (the parm7 title `MDATK synthetic
  RNA aptamer/target demo`, the notes `... written by 'mdatk demo' ...`) so that they are MDATK's
  byte for byte. *Tested:* cli_cases.json (NAMING in cli_parity.py), `Demo.Command`.
- **CMD-03: cancelling cleaning stops cpptraj at once, with its children.** MDATK checks the cancel
  flag between reads of cpptraj's output, so a cancel waits until cpptraj next prints (it is silent
  for long stretches of a large trajectory), and `terminate()` ends `conda run` but not the cpptraj
  it started. MDBridge's process runner (src/core/process.hpp, also for the planner's scripts in
  milestone 7) polls every 50 ms, starts the program in its own process group (Windows: a job
  object) and ends the whole group: SIGTERM, SIGKILL after 10 s (Windows: at once, as Python's
  terminate()). MDATK 0.1.2 (report item 100) ends cpptraj's process group on POSIX too; on Windows it
  ends only the program it started, so a cpptraj run through `conda run` keeps running, where
  MDBridge's job object ends both. *Tested:* `Process.CancelEndsTheProcessGroup`, `Cleaning.Cancel`.
- **CMD-04: cpptraj's output is decoded line by line.** MDATK decodes each 4 KiB chunk on its own,
  so a UTF-8 character split between two reads becomes two U+FFFD; MDBridge decodes whole lines
  (invalid bytes still become U+FFFD) and writes cpptraj.log with the bytes cpptraj wrote (MDATK:
  the decoded text; the same file for UTF-8 output). *Tested:* `Process.LineSplitter`.
- **CMD-05: cleaned files are matched by their key everywhere** (MDATK 0.1.0, pipeline.py
  `cleaned_if_available`): previews and the interface's structure view use cleaned files only when
  the marker names the key of the current inputs and settings, also in a directory given as
  `cleaning.output_dir` (MDATK 0.0.4.1 used any cleaned files found there). Previews never start
  cpptraj. *Tested:* `Cleaning.OutputDirNeedsTheKey`, `ProjectView.CleaningWithoutCleanedFilesShowsTheRawFiles`.
- **CMD-06: `mdbridge citations [common options] [--bibtex FILE] [--json]`** (new; owner decision
  D14, AP-16; specification on MDATK's functions: tests/parity/citations_command.py). The project:
  `-p` and the overrides of every analysis command. Cited: the settings' resources (as MDATK's About
  dialog: `project_resources`, `keys_for`; the planner steps' and the pipeline's, CIT-07) followed by the run-time references of the cached results
  (meta `citation_keys` of the analyses the cache manifest's last run lists; none when one of them
  is missing; CIT-06, `core::citations::withRunKeys`). Text (default): MDATK's About text,
  `Resources this project uses (N references; each generated script lists only its own):`, a blank
  line, per resource `<name>[ - <note>]` and its references indented by four spaces and a blank
  line; then, when the cache adds references, `Recorded by the cached results of the last run:` and
  those references; without any: `This project uses no external resource with a reference yet.`
  `--json`: `{"keys", "settings_keys", "run_keys" (the cache's, unfiltered), "resources": [{"id",
  "name", "note", "keys"}]}` (indent 2, non-ASCII as it is). `--bibtex FILE` writes the BibTeX
  entries and prints `Wrote N references to FILE` (with `--json`, the JSON instead); nothing to cite:
  `Nothing to cite yet: The project uses no external resource with a reference.` and no file.
  *Tested:* cli_cases.json (`citations_*`), `Citations.SettingsAndRunKeys`, `Citations.Command`.
- **CMD-07: programs started from the AppImage get the user's environment** (as MDATK's frozen
  build: `frozen.child_env`): `LD_LIBRARY_PATH` and `PATH` entries inside `$APPDIR` and a
  `FONTCONFIG_FILE` there are left out, so cpptraj and conda do not load the AppImage's libraries.
  *Tested:* `Process.ChildEnvironmentLeavesTheAppImageOut`.
- **CMD-08: the cpptraj script names the program that wrote it** (owner decision): its first line
  is `# Generated by MDBridge <version> on <local time, seconds>` (MDATK: `# Generated by MDATK
  0.0.4.1 on ...`, which in MDBridge's files named a program that did not write them). The rest of
  the script is MDATK's byte for byte. The script is a record, not an input: the cleaning key hashes
  the settings and the inputs' fingerprints, never the script, and reuse checks the marker's key and
  the cleaned files. So MDATK and MDBridge still reuse each other's cleaned files. Not changed in
  MDATK 0.1.1 (its cpptraj.py writes `MDATK <version>`). *Tested:* cli_cases.json (`clean_*`,
  `analyze_clean*`, `export_clean`; tests/parity/improvements_cli.py gives MDATK's script MDBridge's
  first line, and the normalisation of cli_parity.py and tests/cli/test_commands.cpp accepts only
  `MDBridge <version>`), `Cleaning.Script`.
- The parameter log's `[run.inputs.cleaning]` holds `key`, `script`, `log` and `reused`, as MDATK's
  (MDBridge wrote `key` and `reused = true` alone while it could only reuse MDATK's cleaned files).

## Citations (src/core/citations.cpp, src/core/citation_data.inc)

Owner decision (2026-11-25): a method is cited by the people who originated it, not by one
implementation of it; an implementation of common knowledge, or of a method published by others,
is not a reason to cite the implementation. Every method MDBridge took over from MDAnalysis, NumPy,
SciPy and Matplotlib through MDATK was checked against that rule (the inventory is in
`src/core/include/mdbridge/core/citations.hpp` and below).

- **CIT-01: the software MDATK ran on is not cited; the RMSD's superposition methods are.**
  MDATK's `pipeline_resources` cites MDAnalysis (Michaud-Agrawal 2011, Gowers 2016), NumPy (Harris
  2020), SciPy (Virtanen 2020) and Matplotlib (Hunter 2007) for every project, because MDATK ran on
  them. MDBridge does not use these packages, so they are not cited and their resources and
  references are no longer in the table. Of the methods MDBridge reproduces, two decide a reported
  result and have a published originator outside those projects; they are cited when the project
  uses them (`analyses.rmsd` enabled with targets and `superposition`): resource `qcp`
  (Theobald 2005, doi:10.1107/S0108767305015266; Liu, Agrafiotis and Theobald 2010,
  doi:10.1002/jcc.21439) for a target superposed without a fit selection (MDAnalysis' `rms.rmsd`,
  which implements QCP; `rmsd_qcp.cpp`), and resource `kabsch` (Kabsch 1976,
  doi:10.1107/S0567739476001873; Kabsch 1978, doi:10.1107/S0567739478001680) for a target
  superposed on a fit selection (`kabsch` of `spatial.cpp`). Not cited, as common knowledge or
  standard algorithms whose implementation does not change a result: distance and neighbour searches
  (cell grids, k-d trees), minimum-image distances in triclinic cells, the geometric criteria of
  the H-bond, contact, stacking and Mg analyses, plane fits, bond guessing by distance, pairwise
  summation, linear interpolation, Gaussian and uniform filters and trilinear resampling of the
  surface and density shadow, axis ticks and figure layout; the selection language (MDAnalysis'
  syntax, in the tradition of CHARMM's and VMD's) is an interface convention, not a method. Colour
  maps (viridis family, cividis, ColorBrewer, Tableau) are styling and not cited (owner decision);
  their licences stay in `packaging/licenses`. The random numbers (PCG64, SeedSequence, ziggurat)
  only make the example data of the layout preview and are not cited. *Why:* citations should
  credit the originators of what a result depends on; citing packages MDBridge does not run
  misstates how a result was produced. *Tested:* citation_cases.json (`references`, `resources`,
  `pipeline` with RMSD variants, `project`; tables and functions from MDATK with
  tests/parity/improvements_citations.py applied, which tools/gen_citation_data.py applies to
  src/core/citation_data.inc too), cli_cases.json and render/cli/render_cli_cases.json (params and
  step logs of `render` / `charts`), `Citations.MethodsByTheirOriginators`.
- **CIT-02: Barnaba is not cited.** MDATK cites Barnaba (Bottaro 2019) when
  `analyses.basepairs.engine = "barnaba"` and a secondary-structure panel reads dynamic pairs.
  MDBridge never runs Barnaba (see "No Barnaba" above: its builtin detector runs instead), so it is
  not cited; the table keeps its entry. *Tested:* citation_cases.json (`pipeline`, base-pair
  engines), `Citations.MethodsByTheirOriginators`.
- **CIT-03: the bond-guess warning cites the covalent radii.** When the energy analysis excludes
  bonded pairs along guessed bonds (AN-07), its warning names the source of the radii the guess
  uses (AN-14): `WARNING: energy: the topology has no bonds; bonded pairs are excluded along bonds
  guessed from distances on the first analysed frame (covalent radii: Cordero et al., Dalton Trans.
  2008, 2832-2838, doi:10.1039/b801115j)` (owner decision). *Why:* the radii decide which pairs
  are excluded and so the reported energies; they are Cordero et al.'s data, not common knowledge.
  The method (a distance cut-off over summed radii) stays uncited (CIT-01); since CIT-06 the radii
  are in the citation table and a run that guessed bonds cites them in the project's citations. *Tested:* micro_cases.json and systems_cases.json energy logs
  (tests/parity/improvements_analyses.py, AN-07, records the message).
- **CIT-04: the energy analysis' parameters without parm7 are cited by what was used.** MDATK's
  per-element table (`GENERIC_LJ`: Amber parm99 / parm10 types, Joung-Cheatham ions cut to four
  decimals, and Ca (1.71, 0.12), Mn (1.2, 0.05) and a default (1.9, 0.1) that match no published
  set) was an uncited ad-hoc mix. MDBridge replaces it by published parameters (AN-25 - AN-27,
  under "Analyses") and cites their originators when a run uses them, by what it used: the
  analysis' log line (`energy: Lennard-Jones parameters without parm7: N atoms from Amber
  force-field residue templates (OL3, TIP3P), M atoms from Amber atom types by element; partial
  charges ... Cite: Cornell et al. 1995, doi:...; ...`) and its metadata `lj_references` (citation
  keys in first-use order). Owner policy: cite who originated the numbers actually used. The
  analysis uses only charges and Lennard-Jones parameters, so: the protein and nucleic templates
  (ff14SB, OL15, OL3) cite Cornell et al. 1995 alone, since their charges are ff94's and every
  Lennard-Jones class in the three files has the R* / ε of a parm94.dat type (checked class by
  class against parm94.dat, SHA-256 `34021e968833329f...` of ParmEd's copy; parm99 and parm10 kept
  those values); the torsion refinements that name these force fields (ff14SB, bsc0, χOL3, OL15
  and their parts) do not enter the energies and are not cited for them. TIP3P water: Jorgensen et
  al. 1983; ions: Joung and Cheatham 2008 (monovalent), Li et al. 2013 (divalent, 12-6 CM set), Li
  et al. 2015 (3+ / 4+, IOD set). The typed layer: parm94's types Cornell et al. 1995, Cl and Br
  (parm99) Wang et al. 2000, the TIP3P water oxygen Jorgensen et al. 1983, the ions Joung and
  Cheatham 2008 / Li et al. 2013; the extra point (no Lennard-Jones term) nobody. Li et al. 2015
  joins the citation table (tests/parity/improvements_citations.py, `verified` from Crossref); the
  others were in MDATK's and were checked against Crossref too. Not traced further: the charges of
  the residues Amber added after ff94 (ASH, GLH, LYN, CYM, HYP), which were fitted later in ff94's
  scheme; they are cited as ff94's. No project resource is added: which force fields a run uses
  depends on the residues it meets, which the settings do not tell, so `pipelineResources` stays as
  it was and the run names them. *Why:* owner policy, cite the originators of what a result
  depends on, only when it is used. *Tested:* `EnergyParameters.*` (test_energy.cpp), the energy
  logs and metadata of micro_cases.json, systems_cases.json, demo_dry_variants.json,
  pipeline_cases.json and cli_cases.json (improvements_analyses.py), citation_cases.json.
- **CIT-05: the `atoms` analysis' bond-guess warning cites the covalent radii.** When the topology
  has no bonds among the structure atoms, the `atoms` analysis (structural view) guesses them
  (AN-13, AN-14) and now says so, once per run: `WARNING: structural view: the topology has no bonds
  among the structure atoms; bonds are guessed from distances on the first analysed frame (covalent
  radii: Cordero et al., Dalton Trans. 2008, 2832-2838, doi:10.1039/b801115j)` (MDATK: silent), as
  the energy analysis' warning does (CIT-03). *Why:* the radii decide the drawn bonds; they are
  Cordero et al.'s data. *Tested:* `AnalysisImprovements.AtomsBondGuessWarningCitesCovalentRadii`,
  the `atoms` logs of systems_cases.json (improvements_analyses.py).
- **CIT-06: run-time citations reach the project's citations.** What a run used that its settings
  do not tell is recorded in the result's metadata `citation_keys` (citation keys in first-use
  order): the energy analysis' `lj_references`, then Cordero et al. 2008 when it guessed bonds
  (exclusions, AN-07, or the parameters' chain ends and neighbours, AN-25 / AN-26); the `atoms`
  analysis' Cordero et al. 2008 when it guessed its bonds (CIT-05). The parameter log
  (`citation_keys`, `citations`) and the render step's entry in the project's step log cite the
  settings' references (as before) followed by those the cached results of the run record
  (`analysis::Pipeline::runCitationKeys`: the entries of the run's analysis keys, in that order,
  each entry's keys in its order; `core::citations::withRunKeys`: without repeats and unknown
  keys). Without cached results (no analysis ran or the entries are gone; results cached before
  this change have no `citation_keys`) only the settings' citations appear. The About dialog, the
  BibTeX export and generated script headers are not in MDBridge yet; they are to cite through
  `withRunKeys` too. Cordero et al. 2008 joins the citation table (Crossref-verified). *Why:*
  owner decision: cite what a result depends on wherever the project is cited, not only in a log
  line. *Tested:* `Pipeline.RunCitationKeysFromTheCache`, the energy and atoms metadata of the
  analysis cases, the parameter and step logs of cli_cases.json (improvements_citations.py
  `_patch_run_citations`), citation_cases.json.
- **CIT-07: a project cites its planner steps (a parity fix: MDBridge now does what MDATK does).**
  MDATK's `project_resources(project)` (About, *Export citations*, the parameter log's
  `citation_keys`) resolves the project's plan when its workflow has steps and puts every planner
  step's resources first (`plan_resources`: the steps in plan order whose tool writes files, steps
  with errors included, steps in a loop of connections not), then the pipeline's; a plan that cannot
  be built (ValueError, KeyError, OSError) counts as none. MDBridge passed no steps, so a project with
  a plan cited neither AmberTools, GROMACS nor the water and ion models it uses, in `mdbridge
  citations`, About, *Export BibTeX* or the parameter log (found by the milestone 8 test audit, no
  test had a plan in its citations project). Now `app::projectResourceIds` resolves the plan
  (`app::planStepResources`: `Plan::order`, `ResolvedStep::generates`, `Plan::stepResources`) with
  the project's step types: the built-in generators and its user steps (W3-D: the project file's
  `steps/`, the directories it lists, the user's; their path settings resolved as US-02 says; RNAdo
  passes its open registry), and every place that cites a project uses it (the `citations` command,
  the parameter log, the analysis window's *Citations*, *About* and *Export BibTeX*, RNAdo's
  *About*). US-04 holds for the user steps: where nobody has answered its question (the analysis
  window, the parameter log), a project opened from another place that names paths outside its
  directory (`workflow::openedFromAnotherPlace` and `workflow::outsidePaths`, the condition under
  which RNAdo asks, `user_steps::checkPathsAtOpen`) resolves with the built-in step types alone: none
  of its user steps' functions runs, their resources are left out, and the windows' text ends with
  `User steps not cited: the project was opened from another place and names files outside its
  directory; open it in RNAdo to review them.` (`ProjectCitations::userStepsLeftOut`); once the paths
  are inside, or the project was saved where it is, they are cited. RNAdo's *About* uses its open
  registry, checked when the project opened. `mdbridge citations` uses them as the `workflow`
  commands do and prints the user steps' problems and the paths outside the directory on stderr
  (US-03, US-04). A user step reporting a resource id the citation table lacks gets a warning in the
  plan, `resource id 'x' is not in the citation table and will not be cited` (`keysFor` drops it
  silently; the built-in steps' ids are all known, see below). Listing citations never reaches the network: the plan is resolved, never written, in
  preview (`mdb.pubchem` refuses there, LUA-18; MDATK fetches only while writing too), with step types
  loaded without a PubChem transport (`app::citationStepTypes`). Two small departures: any error
  while resolving (a user step failing, a limit) cites the pipeline only, where MDATK lets other
  exceptions than those three through; each operation has 10 s, the planner's limit on the interface
  thread (PL-11), since About resolves there. MDATK 0.1.2's `project_resources` is unchanged; its
  `step_resources(step)` asks a tool for resources that depend on its inputs (amber-build's DNA force
  fields, its generated L-RNA libraries), features MDBridge does not have yet (post-parity), so it is
  not adopted; `Plan::stepResources` is where it would go. *Tested:* cli_cases.json
  (`citations_workflow*`: amber-build with TIP4P/2005, nanoMg and HMR feeding gromacs, the
  restraints, restraint dictionaries with a PubChem compound, VMD and a note; a plan with an unknown
  step type, a loop and a step with errors; MDATK's `project_resources` on the same projects),
  `ProjectCitations.TheProjectCitesEveryPlannerStep` (MDATK's test_script_header_cites_its_own_step_only:
  abascal2005 and abraham2015 for the project, each script its own step; the parameter log),
  `ProjectCitations.StepsThatAreNotPlannedOrCannotBeResolved` (user steps counted; a failing one
  leaves the pipeline), `ProjectCitations.UnreviewedUserStepsAreLeftOut` (a moved project with an
  outside path: its user step is not cited and none of its functions runs, a print sink records
  none; cited with the paths inside, after a save in place, and by the command with its warning),
  `ProjectCitations.UnknownResourceIdsOfAUserStepAreWarned`, `ProjectCitations.ListingLooksNothingUp` (a PubChem transport that counts its
  calls: none), `ProjectCitations.CommandCitesThePlan`, `ProjectCitations.EveryResourceAToolCanReportIsKnown`
  (MDATK's test_every_resource_a_tool_can_report_is_known, extended to every option of every step
  type that writes files, and to amber-build's options over its water x Mg2+ grid: `keysFor` and
  `grouped` drop an unknown id without a word, so the test is what keeps a step from going uncited),
  `Citations.TableInvariants` (MDATK's test_registry_is_consistent_and_bibtex_parses).
- VTK is not cited either (RN-16, under "Rendering: the render, charts and preview commands").

## Analyses (non-periodic improvements)

Expected data: `tests/parity/improvements_analyses.py` patches MDATK (and the RMSD probes) to the
behaviour below before `make_analysis_cases.py`, `make_analysis_framework_cases.py`,
`make_pipeline_cases.py`, `make_rmsd_cases.py` and `cli_parity.py --write` record it; hand-made
checks are in tests/analysis/test_improvements_analyses.cpp. Version bumps (new cache keys): energy 2,
hbonds 2, rmsd 2, proximity 2, atoms 3, trace 5 ("Analysis cache" above has every analysis' version).

- **Setup order (SEL-17, AN-13).** Every analysis' setup starts on the first analysed frame
  (MDATK: on frame 0 of the trajectory, or on the rmsd reference frame for analyses set up after
  rmsd), so selections with distance keywords and the `atoms` analysis' guessed bonds no longer
  depend on the analysis order or the rmsd settings; `atoms` guesses its bonds in prepare() from the
  first analysed frame. *Tested:* setup_frame of every recorded case (all the first analysed frame),
  test_rmsd_analysis.cpp `EverySetupStartsOnTheFirstAnalysedFrame`.
- **Periodicity of selections (SEL-17).** `around`, `sphzone`, ... in the analyses' selections use the
  cell only with `analyses.use_pbc` (MDATK: whenever the frame has one). The groups that `info` and the
  window's *Inspect system* count are selected the same way (`AnalysisContext::select`, which drops the
  frame's cell without `use_pbc`), so they count the atoms the analyses use; before, they always used
  the cell (`around 6 resid 1` on a molecule across a cell corner: 85 atoms instead of the analyses'
  62). Follows MDATK 0.1.2 (`mdatk info` and *System info* select with `periodic=use_pbc`). *Tested:*
  `SelectionsHonourUsePbc`, cli_cases.json `info_around_pbc_false` / `info_around_pbc_true`
  (improvements_cli.py patches MDATK's `info` the same way).
- **use_parm7 with another topology (AN-06).** `WARNING: energy: use_parm7 is set but the topology
  <file> is not a parm7 file; Lennard-Jones parameters come from force-field residue templates and
  Amber atom types` (MDATK: silent). The warning when a parm7 file's parameters cannot be read ends
  the same way (MDATK: `...; using generic element parameters`), naming the assignment of AN-25 /
  AN-26 instead of MDATK's per-element table. *Tested:* systems_cases
  logs (pdb / gro / noh / aromatic), test_energy.cpp.
- **Energy exclusions without topology bonds (AN-07).** With `exclude_bonded > 0` and no bonds:
  `WARNING: energy: the topology has no bonds; bonded pairs are excluded along bonds guessed from
  distances on the first analysed frame (covalent radii: Cordero et al., Dalton Trans. 2008,
  2832-2838, doi:10.1039/b801115j)` (the citation: CIT-03), and the exclusions follow the bonds the `atoms` guesser
  (below) finds on the whole system (MDATK: nothing excluded, silently). MDATK 0.1.2 (report item 019)
  only warns, `... (exclude_bonded = 3 has no effect)`, and still excludes nothing; MDBridge keeps its
  exclusions: without them a guessed-bond topology (PDB, GRO) gives other energies than the parm7
  file of the same structure. *Tested:* micro and systems_cases energy logs and values.
- **Exclusions along any path (AN-08).** Pairs joined by at most `exclude_bonded` bonds through any
  atoms are excluded (MDATK: only paths that start at a direct A-B bond and run through A). *Tested:*
  `ExclusionsThroughOtherAtoms`; the recorded chains give the same keys.
- **Energy parameters without parm7: residue templates (AN-25).** Without a parm7 topology (or with
  `use_parm7 = false`, or a parm7 file that cannot be read) MDATK gave every atom one Lennard-Jones
  (R*, ε) per element (`GENERIC_LJ`, CIT-04): every hydrogen Amber's `HP` (1.1 Å), which made
  hydrogen-bonded interfaces strongly repulsive (MDATK's demo duplex, strand against strand, first
  frame: vdW +145.4 kcal/mol with the table against -34.7 with the topology's parameters).
  Measured on the generated `noh` system (the demo's heavy atoms, chain IDs, no bonds): 468 of
  511 atoms take template parameters and 43 the typed layer (the two 5' residues, which keep their
  phosphate and so match no Amber template); with chain ends decided by bonds alone it was 221 and
  290. MDBridge
  matches each residue of the analysed atoms against the residue templates of Amber's force fields
  as OpenMM 8.1.2 converts them (amber14: protein.ff14SB, DNA.OL15, RNA.OL3, tip3p with the
  Joung-Cheatham and Li-Merz TIP3P ions; MIT; data/sources/forcefields, tools/gen_energy_lj.py ->
  src/analysis/energy_lj_tables.inc, never typed by hand). Candidates: the template named like the
  residue (upper case), with its terminal variants when it is the middle form (Amber's N/C-prefixed
  amino acids, 5/3/N-suffixed nucleotides); a name that is not a template stands for the templates
  pdbNames.xml makes it an alias of (HIS, HSD -> HID / HIE / HIP; WAT, SOL, TIP3 -> HOH; ADE -> A
  ...); a one-atom residue is an ion template named like the residue or the atom (as written, upper
  case, without charge signs and digits: `Na+` -> NA) of the same element. An atom maps to the
  template atom of its name, else by pdbNames.xml's aliases (residue-specific first, then the
  Protein / Nucleic / HOH ones: `O1P` -> OP1, `HO5'` <- `H5T`, ...), one template atom per atom, and
  its element (when known) must be the template atom's. A residue *matches* a template when every
  atom maps; *completely* when every template atom is mapped too (hydrogens included). Exactly one
  complete match: that template, whatever the residue's position. Otherwise the templates that
  contain the residue are narrowed by its position in its chain when it has terminal variants: it
  starts a chain when it does not continue the residue before it (by index), ends one when the
  next does not continue it. Residue r + 1 continues residue r unless the evidence agrees on a
  break: a new chain (another segment, or another chain ID where the topology has chain IDs), or a
  gap or reset in the numbering (resid(r + 1) is neither resid(r) + 1 nor resid(r) with another
  insertion code) *and* no bond between the two (the topology's bonds where either residue has
  any, else those AN-14's guess finds on the first analysed frame). So consecutive numbering in
  one chain is never split by geometry (MDATK's synthetic demo has O3'-P distances of 0.8-3.9 Å),
  and a bond bridges a numbering gap. Without chain IDs (GRO) and with numbering that runs on
  across strands, two strands are not told apart this way; their ends still match by their atoms
  when hydrogens are present. Start -> N / 5', end -> C / 3', both -> the nucleic N form (no amino-acid
  template; such a residue falls through), neither -> the middle form. If the remaining templates
  give every atom the same R* and ε (HID / HIE / HIP without hydrogens do), the residue takes them;
  else (none left, or they disagree, e.g. a 5'-terminal nucleotide with its phosphate) it falls to
  AN-26. R* = σ 2^(1/6) / 2 and ε / 4.184 from OpenMM's σ (nm) and ε (kJ/mol): Amber's values to
  about 1e-15 relative (P: 2.1000000000000005). Lorentz-Berthelot combination, as before. The water
  model is unknown without a topology that says it: TIP3P's are assumed throughout, for the water
  template (O 1.7683 / 0.152, charges -0.834 / 0.417), the ion templates and the ion and `OW`
  types of AN-26 (the TIP3P sets of Joung and Cheatham and of Li et al.; their SPC/E or TIP4P-Ew
  sets differ, e.g. Na+ 1.212 / 0.3526 for SPC/E). A 4-site water (TIP4P, OPC) matches the TIP3P
  template by its O and H (its extra point takes AN-26's `EP`) and takes no charges.
  *Why:* the force field's own parameters per atom type reproduce Amber's energies (demo duplex:
  -34.62 kcal/mol from the templates with the parm7 file's charges, -34.63 from a PDB of the
  same frame, against -34.67 with the parm7 file's own parameters, whose base hydrogens and
  hydroxyl hydrogens use simplified types). *Tested:* `EnergyParameters.DemoMatchesTheTemplates`,
  `IncompleteResiduesAndTermini`, `ChainEndsFromChainIdsNumberingAndBonds`, the energy cases of micro_cases.json, systems_cases.json,
  demo_dry_variants.json (energy_generic_lj), pipeline_cases.json and cli_cases.json
  (tests/parity/energy_parameters.py, the same rules on MDATK's side).
- **Energy parameters without parm7: Amber atom types (AN-26).** An atom of a residue no template
  matches (ligands, modified nucleotides, other residues, ions with other names) takes the values
  of one Amber atom type, the design of MDATK's later generic tables (same owner; the values read
  from parm10.dat, frcmod.ionsjc_tip3p and frcmod.ions234lm_126_tip3p, whose SHA-256 match those
  that design records; data/sources/forcefields/amber_lj_types.tsv, tools/extract_amber_lj.py): a
  hydrogen by the element of the atom it is bonded to (topology bond, else the nearest non-hydrogen
  atom of its residue within 1.45 Å on the first analysed frame; none: as on nitrogen): on N `H`
  (0.6, 0.0157), on O `HO` (0, 0), on S `HS` (0.6, 0.0157), otherwise `H1` (1.387, 0.0157); an atom
  alone in its residue whose element has a TIP3P ion set: that ion (Joung-Cheatham Li+ ... I-,
  Li-Merz 12-6 CM Mg2+, Ca2+, Sr2+, Ba2+, Mn2+, Fe2+, Co2+, Ni2+, Cu2+, Zn2+, Cd2+); C, N, O, P,
  S, F, Cl, Br, I: `C`, `N`, `O`, `P`, `S`, `F`, `Cl`, `Br`, `I` of parm10.dat; a metal of that ion
  list inside a larger residue: its ion's; any other element: carbon's, with `WARNING: energy: no
  Lennard-Jones parameters for element(s) 'X' (N atoms); carbon's (Amber type C) are used`
  (metadata `lj_default_elements`). Extra points (virtual sites, lone pairs) take parm10.dat's `EP`
  (0, 0: no Lennard-Jones term), are no atom's bonded neighbour, are left out of template matching
  (their residue then takes no template charges) and are not reported as unknown elements: an atom
  whose element is no chemical element (CIAAW symbols) and whose name is a water virtual site of
  OpenMM's force fields (M, M1, M2, LP1, LP2, OM), GROMACS' TIP4P `MW`, or starts with `EP` or `LP`
  (Amber's `EPW`, `EP1`, lone pairs), and the virtual-site names of OpenMM's water residues in them
  whatever their guessed element (`OM` of CHARMM's `TP4E`). Refinements of that design, where the bonded neighbours are
  known (the topology's bonds where the residue has any, else AN-14's guess on the first analysed
  frame), all parm10 types: a carbon with four neighbours `CT` (1.908, 0.1094; sp3, as Amber types
  them) instead of `C` (1.908, 0.086); an oxygen with two neighbours `OS` (1.6837, 0.17; ether,
  ester, phosphate ester), `OH` (1.721, 0.2104) when one of them is a hydrogen, `OW` (1.7683, 0.152;
  TIP3P's) when both are. Without hydrogens a carbon rarely has four neighbours, so it stays `C`.
  No UFF or other generic force field (owner decision). *Why:* MDATK's table gave every hydrogen
  one radius and two elements values of unknown origin. Measured on the demo duplex (strand against
  strand, first frame, vdW, kcal/mol): -34.74 from the types alone (every residue renamed),
  -34.67 parm7, +145.4 MDATK's table. *Tested:* `EnergyParameters.TypedLayer`, `ExtraPoints`, the systems cases.
- **Energy charges without topology charges (AN-27).** MDATK computed no electrostatics without
  topology charges (PDB, GRO). MDBridge gives the atoms of a residue that matches a template
  *completely* (AN-25, hydrogens included) the template's partial charges; a residue with a missing
  or extra atom gets none (never part of a residue's charge set), and the run says so: `WARNING:
  energy: the topology has no partial charges; K of N atoms take the charges of the force-field
  residue template they match completely (hydrogens included); the other M atoms (R residues) have
  no charge, so their electrostatic terms are zero` (all or none matched: no warning, or MDATK's
  `topology has no partial charges; electrostatics will be zero`). Topology charges (parm7, PSF,
  ...) take precedence for every atom and are never mixed with template charges: the formats store
  a charge for every atom or for none (a 0 is a charge), and two charge models in one sum would be
  inconsistent. Metadata: `charge_source` `topology`, `templates` (every atom), `partial` or
  `none`; `charge_atoms` {topology, template, none}, `lj_atoms` {parm7, template, typed} (atoms of
  both groups), `lj_source` `parm7`, `templates`, `typed` or `templates+typed` (MDATK: `generic`).
  *Why:* a PDB or GRO of a standard system then gives the force field's electrostatics (demo duplex,
  PDB of the first frame: -48.36 kcal/mol from OL3's charges; the demo's own parm7 has synthetic
  charges, -43.76). *Tested:* `EnergyParameters.AnalysisChargesMetadataAndLog`, the systems and
  pipeline cases.
- **Guessed hydrogens (AN-09, AN-10).** Without topology bonds a hydrogen goes to the donor nearest by
  the pair search's distance (minimum image with use_pbc; MDATK: the plain distance), and a nitrogen
  that gets a hydrogen is not an acceptor, as with topology bonds (MDATK: kept as acceptor, so PDB
  and parm7 files of one structure gave different counts). *Tested:* systems_cases pdb_nobonds /
  gro_nobonds H-bond counts and maps.
- **Bond guess (AN-14; residue rule of MDATK 0.1.2).** The `atoms` analysis (and AN-07's exclusions,
  and AN-26's atom typing) guesses bonds from covalent radii (Cordero et al. 2008,
  data/sources/covalent_radii; distance <= r_i + r_j + 0.4 Å, carbon's radius for unknown elements),
  never between two hydrogens, never to an atom of a one-atom residue (ions: covalent radii would bond
  Mg to its water), within a residue, between neighbouring residues (residue indices 1 apart, whatever
  their chains or segments: O3'–P across a chain-ID break) and between two sulfurs of any residues (a
  disulfide). MDATK 0.0.4.1: 1.95 Å (a 2.05 Å disulfide missed), hydrogens within 1.25 Å, neighbouring
  residue indices only. The residue rule follows MDATK 0.1.2 (`structure.py` `atom_bonds`, report item
  071). It replaces MDBridge's earlier rule, consecutive residues of one chain only, which missed a
  disulfide between residues that are not neighbours and the O3'–P link of chains joined across a
  chain-ID or segment change; the false inter-chain link that rule was meant to prevent needs the two
  chain ends within bonding distance, which separate chains are not (0.1.2's reason for withdrawing the
  second half of 071). MDBridge differs from 0.1.2 in its distances: 0.1.2 bonds two heavy atoms within
  max(1.95 Å, r_i + r_j + 0.4 Å) and a hydrogen only within 1.25 Å. The 1.95 Å floor matters only for
  C, N and O pairs, whose r_i + r_j + 0.4 Å (1.72-1.92 Å) is already above their bond lengths, and
  1.25 Å misses S–H (1.34 Å) and P–H (1.42 Å) bonds that the radii find. MDBridge also keeps its
  one-atom-residue rule, which its radii need (Mg 1.41 Å would bond a water oxygen up to 2.47 Å away;
  0.1.2 gives elements it does not list 0.80 Å and has no such rule). The template matching of AN-25
  still ends a chain at a chain-ID or segment change. *Tested:* systems_cases `bonds` (bonds.pdb: CYS 1
  SG – CYS 3 SG 2.05 Å and A 4 O3' (chain A) – A 5 P (chain B) 1.60 Å are bonds), the `atoms` bonds of
  the PDB / GRO / heavy-atom cases (unchanged: the demo's two strands are not within bonding distance),
  `CovalentRadiusBondGuess`.
- **Proximity members (AN-15).** Residues of the proximity set are at distance 0 also when no other
  structure atoms remain (MDATK: left at inf). *Tested:* demo_dry_variants structure_target_only.
- **Degenerate RMSD (AN-16).** For fewer than 3 atoms, collinear or coincident sets (by the weighted
  inner-product matrix: q <= 1e-10 p^2) or no convergence in 50 Newton steps, the RMSD is the exact
  superposition RMSD: the optimal rotation from a Jacobi eigen-solution of the 4 x 4 key matrix and
  the residual summed after rotating; one atom gives 0 (MDAnalysis: NaN, or values off by up to 10 Å
  that change chaotically with the last input bit). Reached by the default "Backbone" target of a
  1-2 residue group. *Tested:* rmsd_cases.json (expected: numpy's SVD value, within 1e-10 of the
  coordinates' size; the nearly collinear float32 sets are that ill-conditioned) and its demo series.
- **RMSD near 0 (AN-17).** Where E0 - lambda < 4096 eps E0 the residual is recomputed with the
  optimal rotation; identical structures (the reference frame against itself) give exactly 0
  (MDAnalysis: up to 5e-6 Å). The register proposed 64 eps; the Newton iteration stops at a relative
  step of 1e-14, and identical sets were seen at 250 eps, so 4096 eps (about 1e-12 E0) is used. The
  QCP value is kept bit for bit everywhere else. *Tested:* rmsd_cases.json (identical, translated,
  rotated, noise <= 1e-6 families), the rmsd series of every recorded case, cli_cases.json.
- **Fits of fewer than 3 or collinear atoms (AN-18).** Translation only, with `WARNING: RMSD target
  'X': fit selection has N atoms; superposition is translation only` (or `N collinear atoms`) (MDATK:
  translation only silently below 3 atoms, an arbitrary LAPACK-dependent rotation about the line for
  collinear ones). *Tested:* `TranslationOnlyFit`.
- **use_pbc without a usable cell (AN-19).** One warning per run: `use_pbc is on but trajectory frame
  K has no usable periodic cell; distances are not periodic` (missing cell, a length or angle not
  finite or not positive, an angle of 180° or more; MDATK: silent). The trajectory file is not named:
  the runner sees one concatenated trajectory. *Tested:* `UsePbcWithoutUsableCell`.
- **Non-finite coordinates (AN-20).** Atoms with a NaN or infinite coordinate are in no pair on the
  open path too (MDATK: the analysis aborted with scipy's `data must be finite, check for nan or inf
  values`); one warning per run of consecutive analysed frames: `frame K: N atoms have non-finite
  coordinates; they are left out of distance searches` (`frames K1-K2: up to N atoms ...`).
  *Tested:* test_spatial.cpp (the recorded error cases), `NonFiniteCoordinates`.
  With `visual.align_frames` (the default) the trace and atoms analyses store such a frame unaligned
  when its trace points, or the alignment reference's, are not all finite, and an RMSD target with a
  fit selection gives NaN for a frame whose fit atoms are not all finite (MDATK 0.0.4.1 and 0.1.1: the
  run stopped with numpy's `SVD did not converge`). Each says so once per run and names the
  trajectory frames: `structural view: frame 2 has non-finite trace coordinates; its trace is stored
  unaligned` (`frames 2, 5-7 have ...; their traces are stored unaligned`; the atoms analysis: `its
  atoms are` / `their atoms are`), `structural view: the alignment reference (frame 0) has
  non-finite trace coordinates; the frames of the trace are stored unaligned`, `RMSD target
  'Complex': frame 2 has non-finite fit coordinates; its value is NaN` and `RMSD target 'Complex':
  the reference frame (frame 0) has non-finite fit coordinates; every value is NaN`. Follows MDATK
  0.1.2 (`structure.py` TraceAnalysis / AtomsAnalysis.process, `rmsd.py` process), which stores and
  computes the same without these warnings: MDBridge names the frames because an unaligned frame
  jumps in the video and a NaN leaves a gap in the series. *Tested:* systems_cases `pdb_blown` (C4'
  of residue 1 NaN in frame 2 of 4: trace, atoms, and the RMSD with `fit_selection = group:Aptamer`)
  and `pdb_blown_reference` (NaN in frame 0), `StructureAnalyses.BlownUpFramesAndBondGuess`,
  `RmsdAnalysis.Systems`.
- **Unknown structure groups (AN-21).** `WARNING: structural view: unknown residue group 'X' ignored`
  from the trace analysis' setup (once per run of the structural view; MDATK: silent). *Tested:*
  demo_dry_variants structure_unknown_group.

## Fixes adopted from MDATK 0.1.x (analysis)

MDATK fixed these after 0.0.4.1; MDBridge takes MDATK's design (same owner; its code ported), cited per
entry by version and file. Expected data: MDATK 0.0.4.1 patched to the same behaviour on the test side
(tests/parity/improvements_analyses.py, improvements_readers_amber.py, improvements_readers_pdb.py,
improvements_citations.py); the parity tests keep 0.0.4.1 as the reference. No analysis version is bumped
for them: MDBridge has not been released, and hbonds, contacts and trace already carry this release's one
bump ("Analysis cache" above).

- **H-bonds by distance only count each atom pair once.** Without the angle (no hydrogens in the
  topology, or `use_angle = false`) MDATK counted a donor-acceptor pair once per direction when both atoms
  can donate and accept (every N / O of a heavy-atom PDB, two hydroxyls), inflating the count, maps and
  per-residue series by up to 2x. Now a pair already counted with the donor in group A is not counted
  again with the donor in group B (MDATK 0.1.0, `mdatk/analysis/hbonds.py` process(); MDBridge
  src/analysis/hbonds.cpp process()). Distance-only runs with an angle are unchanged. Measured: the
  `noh` system (the demo's heavy atoms, no hydrogens; systems_cases.json) 114, 114, 72, 108 -> 57, 57, 36,
  54 H-bonds over its four frames (every N / O there both donates and accepts, so every pair was counted
  twice). *Tested:* systems_cases.json `noh` and `noh_no_angle`, the only cases whose results changed.
- **Contacts of a group with itself.** (MDATK 0.1.0, `mdatk/analysis/contacts.py` version 2; MDBridge
  src/analysis/contacts.cpp; register AN-23, which kept these as conventions.) (1) The map holds each
  residue pair once (i < j), and `per_res_a` / `per_res_b` counted it on one residue only, so a residue's
  count depended on index order; now both arrays are each residue's row plus its column (equal). (2)
  Residues next to each other in sequence (`|resindex difference| <= 1`) are left out only within one
  chain (`core::chainIds`: chain ID, segment, then bonded fragments when they hold every residue
  together, TOP-01): the last residue of a strand and
  the first of the next (a duplex's closing base pair) are no neighbours and count. (3) The `atom_pairs`
  series is labelled `A–B atom contacts`, not `heavy-atom contacts`, when hydrogens count
  (`heavy_only = false`); the output label (`outputLabel`, chart and panel titles) says the same. *Why:*
  bugs: order-dependent counts, missing contacts of the closing pair, a wrong label. *Tested:*
  demo_dry_variants.json `contacts_self_duplex` (the demo duplex against itself: per_res_a equals
  per_res_b; the closing pair 12-13, 14 atom contacts on the first frame, was left out before), the contacts_same_group / contacts_all_atoms cases of
  micro_cases.json and demo_dry_variants.json; systems_cases.json `noh_conect_self` (chains from
  TOP-01); `AnalysisFramework.InstanceKeysAndLabels`.
- **Structure trace cache key covers every group.** The trace result records every residue group's
  residues (`group_member`, `group_index`), which colour the view and choose the residues of the 3D
  representations, but its cache key covered only the groups shown (`visual.structure_groups`) and the
  Mg selection, so editing a group that is not shown reused a stale trace. Its selection texts (and so
  the key's `groups`) are now every group plus the Mg selection (MDATK 0.1.0,
  `mdatk/analysis/structure.py` TraceAnalysis.selection_texts; MDBridge src/analysis/structure.cpp
  TraceDescriptor). *Tested:* framework_cases.json (selection texts and keys), pipeline_cases.json and
  cli_cases.json cache keys.
- **parm7 LJ reader: CHAMBER and CMAP format lines.** MDATK's parm7 section reader (which reads the
  Lennard-Jones table of the energy analysis) required a repeat count and no inner parentheses in
  `%FORMAT`, and raised `cannot parse format line` for CHAMBER's `(a80)` (CTITLE) and `(i2,a78)`
  (FORCE_FIELD_TYPE) and ff19SB's `(8(F9.5))` (CMAP parameters), before checking whether the section was
  wanted; the energy analysis then warned and fell back to other parameters. Now `(a80)` reads with a
  repeat count of 1, `(8(F9.5))` as `8F9.5`, and a section whose format still cannot be parsed is
  skipped when it is not wanted (MDATK 0.1.0, `mdatk/io/parm7.py` `_FMT` and read_sections; MDBridge
  src/io/parm7.cpp searchFormat / readParm7Sections). The topology reader already skipped such
  sections. *Tested:* read_cases.json `format_no_count`, `format_inner_parens`,
  `format_unparsed_unwanted`, `format_unparsed_wanted` (tests/parity/make_parm7_cases.py),
  `Energy.Parm7WithChamberAndCmapFormatLines` (the demo's parm7 with CHAMBER and CMAP sections gives the
  same energies, `lj_source` parm7).
- **Energy metadata `lj_table`; citation resource `generic_lj`.** A run without parm7 parameters records
  `lj_table`, MDATK 0.1.1's key (`mdatk/analysis/energy.py` finalize, `generic_lj.py` TABLE_NAME): the
  name of the table its parameters come from, here `Amber force-field residue templates (OpenMM amber14:
  ff14SB, OL15, OL3, TIP3P with Joung-Cheatham and Li-Merz ions), then Amber parm10 atom types,
  Joung-Cheatham and Li-Merz (CM) ions for TIP3P (docs/GENERIC_LJ.md)`, after `n_excluded_pairs` as in
  MDATK; MDBridge's own `lj_source`, `lj_atoms`, `lj_references` and `lj_default_elements` stay (AN-25 -
  AN-27, CIT-04). `docs/GENERIC_LJ.md` records both layers as MDATK 0.1.1's `docs/GENERIC_LJ.md` records
  its table: rules, every number with its file, SHA-256 and publication, and a test
  (`EnergyParameters.GenericLjDocument`) that keeps the document equal to the extracts in
  data/sources/forcefields. MDATK 0.1.1's citation resource `generic_lj` (`mdatk/citations.py`,
  `_citation_data.py`) is in the citation table, so its params logs and project citations resolve; its
  keys are those of MDBridge's typed layer (Cornell 1995, Wang 2000, Jorgensen 1983, Joung 2008, Li
  2013: MDATK's four plus TIP3P's water oxygen `OW`). It is never a project resource: MDBridge cites the
  energy parameters per run (CIT-04, CIT-06). The values differ from MDATK 0.1.1's for every run without
  parm7 (demo duplex, strand against strand: -34.62 kcal/mol from the templates, MDATK 0.1.1 -34.1,
  parm7 -34.67). *Tested:* `EnergyParameters.AnalysisChargesMetadataAndLog`, the energy metadata of the
  analysis, pipeline and cli cases, citation_cases.json, `Citations.MethodsByTheirOriginators`.

## Nucleotide names: DNA, L-DNA and CCD components (src/io/pdb.cpp, src/chem/secstruct.cpp)

- **NA-01 L-DNA names, the CCD's own atom names and the backbone guard** (follows MDATK 0.1.1
  `mdatk/pdbtools.py` `parse_residue_name`, `has_backbone_atoms`, `standard_atom_name`, and their
  readers `secstruct.PairDetector`, `analysis/basepairs.py`, `analysis/stacking.py` `ring_atoms`,
  `analysis/structure.py`'s trace flag `backbone`, `render/molecule/topology.py`,
  `render/residues.py` `one_letter` and the sequence panel; MDATK 0.0.13 - 0.0.17). MDATK 0.0.4.1
  read D-DNA (DA, DA5, DA3, DAN, THY ...) but no L-DNA, took any residue named like a nucleotide for
  one, and looked for the standard atom names only. MDBridge:
  - reads the L-DNA names: the CCD's L-deoxyribonucleotides 0DA 0DC 0DG 0DT, and MDATK's own LDA LDC
    LDG LDT (LDA5 / LDA3 / LDAN in older files) as L-DNA A C G T (`io::parseResidueName`; the
    sequence panel, base pairs and the molecule view's base colours). MDATK 0.0.4.1: `X` / no base;
  - takes a residue for a nucleotide by its name only when it has a backbone atom (a primed name,
    an old-style `*` or P; `io::hasBackboneAtoms`): in the CCD, LA and RA are the lanthanum and
    radium ions and LDA a detergent, which neither pair (the base-pair detector) nor show as `A` in
    the sequence panel (through the trace's new per-row array `backbone`; a trace cached without it
    reads the names alone, as 0.1.x does);
  - reads the atoms that the CCD names its own way in 0DA (adenine N9A, C8A, N7A, C5A, C6A, N6A, N1A,
    C2A, N3A, C4A; H8A, H2A, HN61, HN62; H2P on a protonated OP2) and 0DT (C5M, the methyl carbon) by
    their standard names (N9 ... C7; `io::standardAtomName`) in the base-pair detector, the stacking
    rings and the molecule topology, so their pairs, rings and bonds are found. An atom of the
    standard name wins over a renamed one in the detector.

  The tables come from the CCD (data/sources/ccd/l_deoxyribonucleotide_atoms.tsv, cut by
  `tools/extract_ccd.py`: the released L-DNA linking components whose atoms and bonds match DA, DC,
  DG or DT, each atom with the matching standard atom by a graph match that keeps names where the
  bonds allow), not from MDATK's or MDAnalysis' tables; the result is the same as 0.1.x's
  `CCD_ATOM_NAMES`. Not adopted here: 0.1.x's PDB reading and writing of the components' names
  (`read_pdb` / `write_pdb`), its naming schemes and the `pdb clean` changes (the PDB tools). The
  cache versions of base pairs (2), stacking (2) and the trace (5) already differ from MDATK's
  ("Analysis cache"). *Tested:* chem/secstruct_cases.json (`residue_names`; detector cases `L-DNA
  0DA with CCD atom names`, `LDA without a backbone`, `LA without a backbone`), io/pdb/pdb_cases.json
  (`residue_names`), render/shading one_letter, `Pdb.BackboneAtomsAndComponentAtomNames`,
  `Shading.OneLetterNeedsABackbone`; the trace's `backbone` array in every analysis case. Expected
  data: tests/parity/improvements_nucleotides.py.

## Chemistry reference data (src/chem/helix_tables.inc, component_tables.inc; milestone 6 W0-B)

The structure builder's and the restraint dictionaries' tables come from primary sources in
`data/sources/` (data/sources/ATTRIBUTION.md), not from MDATK's embedded copies, and
`tools/gen_chem_tables.py` (step `chem_tables` of `tests/parity/regenerate_all.py`) compares them
with MDATK 0.0.4.1's: every difference is printed, and one that is not listed below fails the step.

- **Sources and what agrees** (owner decisions D5, D6 of docs/specs/m6-plan.md; not a difference
  in behaviour). The Arnott A-RNA monomer (`builder.py` `_BACKBONE`, `_BASES`) is read from
  nucgen.dat's `$ARNA` block as facts (Arnott, Hukins & Dover 1972; data/sources/helix): every
  name, order and number equals MDATK's; OA / OB are OP1 / OP2 by the sign of every 4JRD phosphate.
  The dictionaries' components 0A 0C 0G 0U (`dictionaries.py` `COMPONENTS`; MDATK names the CCP4
  monomer library as its source) are taken from the wwPDB CCD (data/sources/ccd/ribonucleotide_*.tsv)
  through two named steps that are MDATK's documented conventions: the standard residue's atom
  names (the CCD's 0A calls H61 / H62 / H5'' HN6A / HN6 / H5', H5'A, matched by bonds and by
  mirror-image position) and the deprotonated phosphate (HOP2, HOP3 removed, OP2 and OP3 charged
  -1). The heavy atoms, elements, charges, bond orders, the hydrogens of each heavy atom, the names
  and the L-ribose chirality signs (`L_CHIRALITY`, from the CCD's ideal coordinates) then equal
  MDATK's, as do the CH2 rules (H5' pro-S in D, as IUPAC-IUB 1983's H5'1, mirrored in L) and the
  amino rules of A and C. MDATK's 4JRD nucleotide is chain A residue 10 of PDB 4JRD to 0.0007 A
  (data/sources/pdb). MDATK's comment that the CCD's descriptors and ideal coordinates of 0A ... 0U
  describe the D enantiomer does not hold for the CCD read (2026-11-14: InChI `/m0/s1`, CIP S S R S,
  L ideal coordinates); it concerns the monomer library's copies. *Tested:* the generator's checks;
  tests/chem/test_reference_tables.cpp (bond lengths, the A-RNA O3'-P link of 1.59 A, compositions
  and charges).
- **CHD-01 Guanine's amino hydrogens H21 / H22** (owner-approved: decision D15 of
  docs/specs/m6-plan.md). MDATK puts H21 cis to N1 (the Watson-Crick
  edge) and H22 on the N3 side: the builder's hydrogen rules (`_H_RULES["G"]`), so every built or
  mutated G, and the dictionaries' naming rule (`COMPONENTS["0G"].hpos` `H21:N2,C2,N1,cis`), so a
  finished 0G dictionary. The CCD's G and DG put H21 trans to N1 (on the N3 side) and H22 cis to
  N1, in both their model and ideal coordinates, as does 0G's model (its ideal coordinates have
  the pair the other way round, a CCD inconsistency the generator prints); deposited files differ
  (the NMR entry 2KOC follows the CCD, 1ZIH MDATK). MDBridge follows the CCD, the PDB's own
  definition of the names, per the owner's rule for data (primary source kept):
  `kHydrogenPositions` has G / 0G H21 trans and H22 cis to N1. For the implementers (W1-C, W1-D,
  W2-A): the builder places H22 on the N1 side and H21 on the N3 side, and the pair tables that
  name the Watson-Crick-edge hydrogen of N2 (`_PAIR_HBONDS`: wc G·C, reverse-wc G·C, reverse-
  Hoogsteen G·G) use H22; the parity generators patch MDATK the same way (improvements_chem.py
  `_patch_reference_data`: `_H_RULES["G"]`, those `_PAIR_HBONDS` entries and both strand orders, and
  `COMPONENTS` 0G / 0G5 / 0G3 from `gen_chem_tables.hydrogen_rules()`), so every chem expected file
  and command-line case with a guanine's hydrogens records the CCD names.
  A and C are unchanged (H61 cis to N1, H41 cis to N3, as MDATK). 0.1.1: not changed. *Tested:* the
  generator; `ReferenceTables.HydrogenPositionsAndChirality`; the chem expected data
  (builder_cases.json, builder_fitted_cases.json, dict_cases.json, the `build_*` / `dict_*` cases).
  The builder's rules and pair tables (src/chem/helix.cpp `kHydG`, `chem::pairHbonds`):
  `HelixCases.Templates` (guanine's template bit for bit), `HelixGeometry.NamesTerminalsHydrogensAndPhosphate`
  (H22 nearer N1 and donating to the partner C's O2).
- **CHD-02 The 4JRD helix frame** (owner-approved: decision D16 of docs/specs/m6-plan.md). MDATK's 4JRD nucleotide (`_JRD_NUCLEOTIDE`, used by every
  non-Watson-Crick pairing and triplex) is said to be in the frame of the 4JRD duplex's screw
  (fitted to A3-A11 / B2-B10, axis along z), but its z axis is 4.44° from that screw's axis
  (Kabsch least squares of each residue onto the next: twist 41.748°, rise 3.792 Å, the numbers
  MDATK rounds to 41.75 / 3.79), and the nucleotide is rounded to 0.001 Å / 0.01°. The frame's
  origin is not derivable from the entry. In its frame the rigid duplex (nucleotide, screw, two-fold
  about z) is 1.115 Å RMSD from 4JRD and links O3' to the next P at 1.77 Å; in the screw's frame
  0.535 Å and 1.48 Å (crystal 1.60 Å). MDBridge's `kJrdNucleotide` is chain A residue 10 in the
  screw's frame (z along the axis, strand 1 5'->3' towards -z, x through C1', which is at phi 0,
  z 0), with `kJrdTwist` 41.748411° and `kJrdRise` 3.791704 Å, all computed by the generator from
  4JRD and rounded to 1e-6 only. Consequences for W2-A: the non-Watson-Crick builds differ from
  MDATK's by more than D10's tolerance, so their expected data comes from MDATK patched with these
  tables (`gen_chem_tables.jrd_nucleotide()` in improvements_chem.py `_patch_reference_data`:
  `_JRD_NUCLEOTIDE`, `JRD_TWIST`, `JRD_RISE`; `_HELIX_START` and
  `_SCREW_PRIOR` are starting values the fits refine), and the `REMARK 951 NUCLEOTIDE OF PDB 4JRD,
  TWIST` line of the hh helix prints 41.7 where MDATK prints 41.8. 0.1.1: not changed. *Tested:* the
  generator (rigid equality, frame tilt, both RMSDs); `ReferenceTables.JrdNucleotideAndScrewCloseTheBackbone`.

## Rendering (milestone 4): overview

Milestone 4 ports MDATK's presentation layer (`mdatk/render/`: figures, panels, charts, the
structure view and its 3D representations, the video, the `render` / `charts` / `preview` commands)
and Matplotlib's colour, tick and layout rules. Figures are compared by their contents, not their
pixels (owner decision D10): the expected data of `tests/data/render` records what MDATK's figures
contain (data, colours, ticks, labels, legends, images, colour bars, layout boxes) and what its
software renderer, molecule geometry, density shadow and commands produce, and the C++ tests compare
MDBridge's with it; there are no golden reference images. The sections below list the deliberate
differences. The plan's improvement items (docs/specs/m4-plan.md section 4, with their status) are
here:

| Items | Section |
|---|---|
| RN-01, RN-04, RN-14 | Rendering: plot panels (charts: RN-01, RN-14 too) |
| RN-02 | Rendering: structure view and sequence panels (the panels' `No data: no frames`), the video frame loop, the render commands |
| RN-03, RN-08, RN-09, RN-33 | Rendering: structure view |
| RN-05, RN-10, RN-11, RN-50 | Rendering: charts (RN-11 also: the render commands) |
| RN-06 | Rendering: the figure framework, the video frame loop |
| RN-07 | Rendering: video encoding, the render commands |
| RN-12, RN-13, RN-18 | Rendering: colours and themes (RN-12, RN-13 also: the render commands) |
| RN-15 | Rendering: the render commands |
| RN-16 | Rendering: structure view, the Vulkan 3D renderer, the render commands |
| RN-17 | kept as MDATK has it (Rendering: the video frame loop) |
| RN-19 | Rendering: molecule geometry |
| RN-20 | Project files |
| RN-21 ... RN-25 | Rendering: residue shading, orientation and the example dataset |
| RN-26 ... RN-29 | Rendering: software 3D renderer |
| RN-30 ... RN-32 | Rendering: density shadow |
| RN-40 ... RN-42 | Rendering: sequence and secondary-structure panels |
| D5, D6, D8, D9, D11, D13 (owner decisions) | charts (D5), colours (D6), the render commands (D8, D9), structure view (D11), interface (D13) |
| D15, D16 (owner decisions) | the Vulkan 3D renderer (D15), video encoding (D16) |
| CIT-01 ... CIT-07 | Citations (CIT-07: the planner steps cited, a parity fix; CIT-03 also: Analyses, AN-07; CIT-04 also: Analyses, AN-25 ... AN-27) |

## Rendering: colours and themes (src/render/core)

Colour strings follow Matplotlib 3.11.2's `to_rgba` grammar exactly (names in its priority order and
case rules, `C0`-`C9`, hex of 3 / 4 / 6 / 8 digits, grey levels in Python's `float()` syntax, its
error messages); colormaps, `with_extremes`, the chain palettes and MDATK's themes give Matplotlib's
and MDATK's numbers bit for bit. The expected data is Matplotlib's and MDATK's
(`tests/parity/make_color_cases.py`), with `tests/parity/improvements_colors.py` for the entries
below. *Tested:* `tests/render/test_colors.cpp` (`render/colors/color_cases.json`).

- **Ordinal colours for more than five classes (RN-18).** MDATK's `theme.ordinal(n)` kept its four
  ramp colours when a class matrix had more than five classes, so with the panel's `vmin -0.5` /
  `vmax n - 0.5` several classes shared one colour while the colour bar labelled them apart.
  MDBridge gives classes 1 .. n-1 the n - 1 evenly spaced steps of the ramp
  (`LinearSegmentedColormap.from_list(ramp, N = n - 1)`); up to five classes (every class matrix
  MDATK 0.0.4.1 makes has three) the colours are MDATK's. *Tested:* `Theme.Ramps` (n up to 13, every
  class a distinct colour).
- **NaN colour components (RN-12, part).** An RGB(A) tuple with a NaN component is rejected
  (`RGBA values should be within 0-1 range`); Matplotlib's range test lets NaN through, which drew
  nothing or black later. `colorProblem()` / `isColorLike()` give the message for `check()` (which
  names the project field, W3-B). *Tested:* `Color.ToRgbaTuples`.
- **Bundled colormaps only (RN-13, owner decision D6).** `visual.chain_palette` and the other map
  names accept the qualitative maps tab10, tab20, tab20b, tab20c, Set1-3, Pastel1-2, Dark2, Accent,
  Paired and the perceptual viridis, plasma, inferno, magma, cividis, each also reversed (`_r`), as
  in Matplotlib's registry. Any other name gives `'jet' is not a bundled colormap; choose from tab10,
  ... (or one of them reversed, with "_r")`, with `; did you mean 'Set2'?` for a name that differs in
  case only (MDATK: Matplotlib's registry error in the middle of the render, or its other maps).
  *Tested:* `Colormap.Names`.
- **Invalid colormap data is reported when the map is made.** Matplotlib builds the lookup table
  lazily and raised `data mapping points must start with x=0 and end with x=1` (a single colour in
  `from_list`) at the first use; MDBridge raises the same message when the map is created, and also
  rejects a map without colours or with fewer than one entry. *Tested:* `Colormap.Errors`.

## Rendering: axis ticks and numbers (src/render/core/ticks.cpp)

Tick locations, tick labels, offset / scientific-notation texts, autoscaled and colour-bar limits are
Matplotlib 3.11.2's bit for bit (ported with its notice); MDATK's `thin_ticks` likewise. Differences:

- **`thin_ticks` with `max_ticks` < 1.** MDATK: `max_ticks = 0` (the `max_ticks` option of the
  heatmap and contact-map panels) crashed the render with `ZeroDivisionError`; negative values
  labelled every row. MDBridge takes any value below 1 as 1 (one label, the first row).
  *Tested:* test_ticks.cpp `ThinTicks` (cases marked `improved` in
  `tests/data/render/ticks/tick_cases.json`, written by `make_tick_cases.py` from MDATK's
  `thin_ticks(n, 1)`).
- **Inputs Matplotlib cannot handle, unreachable from MDATK's figures:** `MaxNLocator` with fewer
  than one bin throws `std::invalid_argument` (Matplotlib divides by zero and returns garbage); a
  formatter with a fixed offset on an empty view interval uses exponent 0 (Matplotlib: `math domain
  error`); the offset search stops at 10^-400 instead of looping forever on intervals one ulp wide.
  An empty `steps` list means Matplotlib's default steps (Matplotlib: `IndexError`). *Tested:*
  test_ticks.cpp `MaxNLocatorRejectsNoBins`, `ScalarFormatter` (the recorded error cases).

## Rendering: fonts and text (src/render/core/font.cpp, text.cpp; src/render/text_qt.cpp)

MDATK draws text with Matplotlib's Agg backend in the DejaVu fonts Matplotlib ships. MDBridge
bundles IBM Plex fonts (`data/fonts`, unmodified files of IBM's releases, SIL Open Font License
1.1; sources and checksums in `data/sources/fonts/README.md`) compiled into the programs, chooses
among them with Matplotlib's font-manager scoring, and lays text out with its own TrueType reader.
Differences:

- **IBM Plex Serif instead of DejaVu Sans (FONT-01).** Every text of figures, charts, videos and
  previews (labels, ticks, titles, legends, notes, MDATK's "monospace" sequence letters) and the
  whole interface (window, pages, dialogs; the GUI tests too) are drawn in IBM Plex Serif
  (Regular, Bold, Italic, Bold Italic) instead of Matplotlib's DejaVu Sans / Sans Mono. *Why:* the
  owner's decision: DejaVu Sans draws capital I and small l as near-identical strokes (and 1 close
  to them); Plex Serif's slab serifs keep I, l and 1 apart, which matters for chain letters, atom
  and residue names and numbers in labels. Sequence text is IBM Plex Mono (FONT-03). The
  interface's fixed-width text (the log view, multi-line TOML / command fields, text dialogs) uses
  IBM Plex Mono too (same release family, the same unambiguous I / l / 1) instead of the system's
  fixed font, because those need aligned columns. Matplotlib's font *choice* is kept: the family
  names a text asks for are MDATK's (`sans-serif`, `monospace`) and the generic lists start with
  IBM Plex Serif (sans-serif, serif) or IBM Plex Mono (monospace), so the face follows Matplotlib's
  style and weight scoring (bold, italic, bold italic). Conventions are unchanged (options, file names, layout
  rules); only the font, so text widths, tick label sizes and hence the constrained layout's
  margins differ from MDATK's by the fonts' metrics. *Follows:* no MDATK version (0.1.1 still uses
  Matplotlib's DejaVu Sans). *Tested:* the parity data are generated with the same fonts in
  Matplotlib (`tests/parity/improvements_fonts.py`, applied by `render_common.setup`,
  `make_text_cases.py` and `cli_parity.py`: Matplotlib's font list is the six bundled Plex Serif
  and Plex Mono files, IBM Plex Serif first in `font.sans-serif` / `font.serif`, IBM Plex Mono
  first in `font.monospace`, also in rcParamsDefault, so that the `default` chart style keeps them,
  and Plex Serif the font manager's default family), so `FigureCase.LayoutTicksAndTextsAsMatplotlib`, the chart, preview, video and GUI cases
  compare MDBridge with Matplotlib drawing in the same font, within the same tolerances as before
  (figure boxes within 1.01 % of the figure, every tick equal; the standalone charts' minimum box
  tolerance is 8 px instead of 6 px, for the 200 px wide charts at 50 dpi whose 7 px title glyphs
  Matplotlib's hinting widens by up to 0.3 px each);
  `BundledFonts.AreTheReleaseFiles` (the files' checksums, names, metrics), `FontChoice.AsMatplotlibsFontManager`
  (Matplotlib's choice among the six faces for 1080 property sets), `TextQt.BundledFontsFromResources`
  (the interface's fonts), `WindowTests::pagesFitTheSideBar` (the wider serif text still fits the
  side bar, no page scrolls sideways).
- **Sequence text in IBM Plex Mono (FONT-03).** Everything that shows a nucleic-acid or protein
  sequence is drawn in IBM Plex Mono (Regular, Bold; IBM Plex Math for the glyphs it lacks, such as
  Greek): the sequence panel's one-letter cells (bold) and the secondary-structure panel's letters,
  which MDATK asked Matplotlib for in `monospace` (DejaVu Sans Mono), and the residue tick labels
  (one-letter code and number, "G15") of the heatmap and contact-map panels and of the matrix
  charts, which MDATK drew in the default sans-serif. *Why:* the owner's decision: sequences read
  as columns of letters, and Plex Mono keeps every letter the same width and I / l / 1 apart. In
  the interface, sequence text belongs in `interfaceFixedFont()` (Plex Mono), as the log already
  is; today the window shows sequences only in the log (the Inspect system output goes there), so
  nothing else changed. *Follows:* no MDATK version. *Tested:* the parity generators make the same
  choice in Matplotlib (`improvements_fonts.py`: Plex Mono first in `font.monospace`, and
  `apply_mdatk()` gives MDATK's residue tick labels `family="monospace"`), so the sequence,
  secondary-structure, heatmap, contact-map and matrix-chart cases compare boxes drawn in the same
  font; `TextMetrics.AsMatplotlibUnhinted` (sequence and dot-bracket strings on both Plex Mono
  faces, exact), `FontChoice.AsMatplotlibsFontManager` (`monospace` gives Plex Mono, also bold
  and italic), `TextMetrics.LayoutDetails` (fixed advances, Greek from the fallback).
- **One fallback font for missing glyphs: IBM Plex Math (FONT-02).** IBM Plex Serif has no
  SUPERSCRIPT PLUS SIGN (U+207A) or SUPERSCRIPT MINUS (U+207B), which the ion legend entries
  (RN-08: Mg²⁺, Na⁺, Cl⁻ ...) and the interface's labels ("Analyse Mg²⁺ coordination") show. They
  come from IBM Plex Math (Regular, its only face; owner's decision: one fallback, of the same
  release family), per glyph: in figures as Matplotlib's FT2Font falls back between the fonts of a
  font list (the clusters whose glyph is missing take the next font and the line is shaped again in
  runs of one font and script, so there is no kerning or ligature across a font change; the
  fallback's Regular serves every face); vector output (SVG, PDF) writes such runs as text in the
  fallback family; in the interface the fonts are the family lists Plex Serif, Plex Math and Plex
  Mono, Plex Math (Qt's font fallback). Every other character MDBridge's figures and interface
  show is in Plex Serif (checked over all non-ASCII characters of `src/`, MDATK's figure and window
  labels and the parity generators). Characters neither font has (CJK, Arabic-Indic digits, emoji,
  Roman numeral signs, which only user data such as file names or residue names can bring) are
  the fallback's `.notdef` box in figures (Matplotlib: its Last Resort font's box glyph) and Qt's
  system fallback in the interface; no third font is bundled. *Tested:* `TextMetrics.AsMatplotlibUnhinted`
  (strings with superscript charges on every face, exact against Matplotlib with the same fallback),
  `TextMetrics.LayoutDetails`, `TextQt.FontRunsOfVectorText`.

- **Unhinted text metrics and glyphs.** With its default `text.hinting`, Matplotlib 3.11 measures and
  draws glyphs hinted by FreeType's TrueType interpreter: advances and heights snap to whole pixels,
  so a label's width depends on the dpi grid and on the FreeType build (with IBM Plex Serif, FONT-01,
  up to 0.61 px per glyph, 0.81 px for a single glyph at 37.5 px per em, and 2.02 px in height
  against the unhinted outline at MDATK's sizes). MDBridge measures and draws the unhinted outlines, exactly as Matplotlib does with
  `text.hinting: no_hinting` (width, height, descent and every glyph position equal in 26.6 fixed
  point, kerning, ligatures and the IBM Plex Math fallback included). *Why:* the same layout and text pixels on Linux, Windows
  and any server, at every dpi, independent of a font engine's version or the system's font
  settings; the figure layout tolerance (docs/specs/m4-plan.md, section 3) covers the difference.
  *Tested:* `tests/render/test_text.cpp` (`TextMetrics.AsMatplotlibUnhinted`: exact against
  `no_hinting`, and within 0.7 px per glyph (at least 1 px) / 2.1 px / 1.5 px of the default
  hinting, for every case of `tests/data/render/text/text_cases.json`).
- **Figures never use the machine's fonts.** MDATK's text follows the Matplotlib configuration of the
  machine it runs on (`font.family` of a matplotlibrc, other DejaVu releases or fonts installed
  there), so the same project renders differently on two machines. MDBridge always uses the bundled
  faces (FONT-01 ... FONT-03); font properties choose among them as Matplotlib's `findfont` scores.
  *Tested:* `FontChoice.AsMatplotlibsFontManager`, `BundledFonts.AreTheReleaseFiles` (the files'
  checksums).
- **Text pixels come from the outlines.** Raster figures fill the glyph outlines as paths with Qt's
  antialiasing instead of FreeType's glyph bitmaps (Agg); shapes and positions are the unhinted
  outline's, the antialiasing differs slightly (no gamma). A text image is identical wherever the
  same build runs: CI draws one on the build machine and on a bare Rocky Linux 9 without fonts,
  fontconfig or X11 and compares the pixels (`packaging/smoke_test.py --compare-text-report`).
- **No display needed.** `render`, `charts`, `preview` (and `fonts`) start Qt on its `offscreen`
  platform on Linux whatever `DISPLAY` or `QT_QPA_PLATFORM` say, like MDATK's Agg backend, which
  never needed a display. *Tested:* `TextQt.BatchPlatform`, the smoke test's `fonts` check.

## Rendering: the figure framework (src/render/core figure*.cpp, display_list.cpp; src/render/figure_qt.cpp)

MDATK composes its figures with Matplotlib (GridSpec, the "constrained" layout engine, Agg, SVG and
PDF backends). MDBridge has its own figure model with Matplotlib's layout rules ported (constrained
layout of one GridSpec with height ratios and MDATK's pads, tick / label / title / colour-bar space
from the text metrics, legends with "best" placement, colour bars right of their axes, twin axes),
a display list, and QPainter backends (QImage, QSvgGenerator, QPdfWriter). Differences:

- **Exact canvas size (RN-06, the figure part).** Matplotlib sizes a figure in inches
  (`w / dpi`) and truncates the canvas back to pixels, so some sizes and dpis give a canvas a pixel
  smaller than requested (MDATK then stops with `canvas size ... not even` / `choose a DPI that
  divides the resolution`). MDBridge's figure is exactly `w x h` pixels at any dpi; inches and
  points are derived from it. *Tested:* `FigureFramework.FrozenLayoutAndExactPixels`,
  `FigureRaster.ExactSizeAndColours` (1000 x 562 at dpi 77, 320 x 180 at dpi 120).
- **Layout solved in closed form.** Matplotlib's constrained layout feeds its margins to the
  kiwisolver constraint solver; MDBridge computes the same solution directly (columns and rows fill
  the figure, inner sizes in the grid's ratios), with Matplotlib's two passes, margins, colour-bar
  pads, submerged-margin matching and collapse warning. Positions differ from Matplotlib's by the
  text metrics only (the unhinted text above): every axes, twin and colour-bar box, tight box, axis
  label, title, text and legend of the drawn figure cases lies within 1.01 % of the figure size of
  Matplotlib's in IBM Plex Serif (FONT-01; 1.25 % with DejaVu Sans; tolerance 1.5 %, docs/specs/m4-plan.md section 3), and every tick and tick label is
  equal (the automatic bin counts agree on every axis). *Tested:* `tests/render/test_figure.cpp`
  (`FigureCase.LayoutTicksAndTextsAsMatplotlib` on `tests/data/render/figures`).
- **"Best" legend locations follow MDBridge's text widths.** Matplotlib places a `loc="best"`
  legend where it covers the fewest line vertices, line segments, points and texts; its box width
  comes from the hinted text, up to 7 % narrower than the unhinted text at small pixel sizes (8.8 pt
  at 60 dpi). With Matplotlib's box size MDBridge's search picks Matplotlib's location in every case;
  with its own (wider) box, 2 of the 23 "best" legends of the figure cases (in IBM Plex Serif;
  3 with DejaVu Sans) go to another corner where the wider box fits better. *Tested:* `FigureCase.LayoutTicksAndTextsAsMatplotlib` (the
  location for Matplotlib's box in Matplotlib's axes box, and the box size).
- **Vector output keeps text as text in the bundled fonts.** SVG files have `<text>` elements in the
  IBM Plex families (one per run of the figure face or of its fallback, FONT-02; Matplotlib's
  default SVG output converts text to paths); PDF pages embed the
  bundled faces. Raster images fill the glyph outlines (above). The SVG size is given in mm (the
  same physical size as Matplotlib's pt). *Tested:* `FigureSvg.TextAsTextAndPhysicalSize`,
  `FigurePdf.PageOfTheFigureSize`.

## Rendering: plot panels (src/render/panels plots.cpp)

The time-series, dual-axis, heatmap and contact-map panels are MDATK's (`mdatk/render/panels.py`)
on MDBridge's figure model; every figure case of these panels has the same contents as MDATK's
(lines, dots, cursors, targets, legends, images and the RGBA they show, colour bars and their
tables, ticks, labels, titles, animated artists at the first, middle and last frame; layout within
the tolerance). Differences:

- **Heatmap cells at the midpoints between frame times (RN-01).** MDATK made every column of a
  residue heatmap `t[1] - t[0]` wide, so with non-uniform times (concatenated runs with different
  time steps) the cells sat at the wrong times and the moving cursor left the cell of its frame.
  MDBridge's column edges are the midpoints between frame times, half a step outward at both
  ends; uniform times give MDATK's cells, one frame `t0 - 0.5 .. t0 + 0.5` as MDATK. *Tested:*
  `tests/render/test_plot_panels.cpp` (`PlotArithmetic.ColumnEdgesAtMidpoints`; the case
  `heatmap_uneven_times`, 12 frames 10 ps apart then 12 frames 2 ps apart, whose expected data
  `improvements_render.py` makes MDATK's panel record with these edges; `PlotFrameLoop.
  UnevenColumnsDrawnAtTheirWidths`: the drawn image shows each frame's column at its time).
- **Heatmap `vmin` above `vmax` (RN-04).** The plan expected MDATK to stop with Matplotlib's
  `minvalue must be less than or equal to maxvalue`. It does not: the heatmap's colour bar runs
  `nonsingular()` on the reversed norm through Matplotlib's norm callbacks, which set the new vmin
  while the old vmax is still in place, so `vmin = 5, vmax = 1` silently became `0.9 .. 5` (an
  artefact of the callback order; Matplotlib without a colour bar does raise). A negative-valued
  matrix with the default `vmin = 0` was never an error (vmax is at least 1e-9: everything shows the
  lowest colour). MDBridge swaps reversed limits (the given ones, or a `vmin` above the largest
  value) and warns `heatmap <key>: vmin 5 is above vmax 1; using vmin 1, vmax 5`. *Tested:*
  `PlotArithmetic.HeatmapNormSwapsReversedLimits`, the case `heatmap_vmin_above_vmax` (norm,
  colour bar, pixels and the warning). Validating the options in `check()` is part of RN-15.
- **NaN-aware running mean (RN-14).** The time-series panel's `smooth` (and the series charts'
  smoothing, which use the same function) averaged with a convolution, so one NaN (an empty RMSD
  target, a NaN frame) blanked every window it fell in. MDBridge averages each window's finite
  values (MDATK's edge padding and window); a value is NaN only where its whole window is.
  *Tested:* `PlotArithmetic.RunningMeanNanAware`, the cases `ts_nan_smooth` and `ts_smooth`
  (and the chart records, regenerated with the same patch).

## Rendering: charts (src/render/panels/charts.cpp; src/render/core/figure_formats.cpp)

The standalone charts are MDATK's (`mdatk/render/charts.py`): the same charts (every series, or
`output.charts.series`; the matrices with `include_heatmaps`), sizes, chrome, smoothing, targets,
labels, title templates, file names, log (`Wrote N chart file(s) to D`), progress (`Chart <key>`)
and warnings. Every chart case has MDATK's paths, files, messages and figure contents
(`tests/render/test_charts.cpp` against `tests/data/render/charts`; the files' first bytes and
sizes from the Qt backend in `tests/render/test_charts_qt.cpp`). Differences:

- **Matrix-chart cells at the midpoints between frame times (RN-01), NaN-aware smoothing (RN-14).**
  The heatmap panel's improvements (above) apply to the charts, which share the code. *Tested:*
  the cases `uneven_times` (two runs with different time steps) and `nan_smoothing`.
- **Matrix-chart height capped (RN-05).** A matrix chart is 0.18 in per residue row tall, so a
  system of thousands of residues gave images beyond Agg's 2^16 px limit (a crash after the
  analyses ran) and, below it, images of hundreds of megabytes. MDBridge caps the height at 2^15 px
  (the row labels are thinned to 40 anyway) and warns `chart K: N rows need H px at D dpi; height
  capped at 32768 px`. *Tested:* `ChartHeight.CappedAtTwoToTheFifteen`, the case `matrix_tall`
  (700 rows at 300 dpi).
- **Matrix keys in `output.charts.series` (RN-10).** MDATK dropped them silently (only series were
  charted from that list). MDBridge charts a requested matrix as a matrix chart: after the series,
  each matrix once, before the other `include_heatmaps` matrices. A pair-map key (no chart type)
  warns `chart series K is a pair map; charts draw series and matrices (a contact_map panel shows
  it)`. *Tested:* `ChartRun.MatrixSeriesAndPairMaps`, the cases `missing_and_matrix`,
  `matrix_series`, `matrix_series_heatmaps`.
- **Formats checked first (RN-11).** MDATK wrote every format Matplotlib and pillow know and failed
  with Matplotlib's `ValueError` traceback at the first unknown one, after the analyses ran and
  after the files before it were written. MDBridge writes png, svg, pdf, jpg / jpeg (Qt's JPEG
  plugin), tif / tiff, eps and ps (its own writers: an uncompressed RGBA TIFF; PostScript Level 2
  with text as glyph outlines and, as Matplotlib's PS backend, no transparency) and checks the list
  before anything is drawn: `chart format 'bogus' is not supported (choose from png, svg, pdf, jpg,
  jpeg, tif, tiff, eps, ps)` (`check()` reports the same, W3-B). Matplotlib's gif, webp, avif,
  svgz, pgf, raw and rgba are no longer offered. The plan assumed jpg and eps failed in MDATK; they
  did not, and they still work. *Tested:* `ChartFormats.CheckedBeforeAnythingIsWritten`, the cases
  `formats`, `format_jpg_eps`, `format_tif_ps`, `format_unknown`, `format_unknown_two`;
  `ChartFiles.*` and `ChartPostScript.VectorsTextAndImage` (Qt).
- **Title and colour bar in the theme's colours (RN-50).** `style_axes` styled the axes' centre
  title, but charts set the left one, which stayed Matplotlib's black at 12 pt; the matrix charts'
  colour bar (outline, ticks, labels) stayed black too: black on the dark theme's near-black
  surface, unreadable. MDBridge draws the title in the theme's ink at 11 pt (as `style_axes`
  meant) and the colour bar's outline in the grid colour, its ticks muted and its tick labels and
  label in ink2 (sizes unchanged). Matplotlib's `default` style is unchanged. *Tested:* every chart
  case with MDATK's chrome; `dark_heatmaps`.
- **Styles (owner decision D5).** MDATK applied any Matplotlib style sheet (`ggplot`,
  `seaborn-v0_8`, a style file or URL) and warned only for unknown names, with Matplotlib's
  message. MDBridge draws MDATK's chrome (`mdatk`, or empty) and Matplotlib's `default` look; any
  other name warns, for each chart as MDATK warned, `unknown matplotlib style 'ggplot' (MDBridge
  draws the styles 'mdatk' and 'default'); using the 'mdatk' style` (TERM-04; first `using MDATK chrome`)
  and draws MDATK's chrome. *Tested:*
  `style_default`, `style_default_smoothing`, `style_default_color`, `style_ggplot`,
  `style_unknown`, `heatmaps_dark_style`.

## Rendering: molecule geometry (src/render/molecule)

The 3D representations (MDATK's `mdatk/render/molecule/topology.py`, `geometry.py`, `surface.py`,
`scene.py`) give MDATK's topology roles, DrawLists, surfaces and colours (vertices within 1e-5 Å,
indices exact; `tests/render/test_molecule_geometry.cpp` against
`tests/parity/make_molecule_geometry_cases.py`), with these differences:

- **Oversized surface grids (RN-19).** A `surf` grid of more than 2^26 points (a blown-up frame with
  atoms thousands of Å apart, or an implausibly large system: 2^26 points is a 400 Å cube at 1 Å,
  600 Å at the 1.5 Å used above 5000 atoms) is refused before anything is allocated, with
  `surface grid of NX x NY x NZ points is too large (at most 67108864 points)`. MDATK allocated it
  (numpy needs over 30 bytes per point): a `MemoryError` that left the surface out of that frame,
  or, below what the allocator refuses, gigabytes of memory and minutes per frame. MDBridge's scene
  leaves the surface out of that frame with MDATK's warning, once per representation
  (`3D representation K (surf) not drawn on some frames: surface grid of ...`), and draws the other
  representations. A representation whose geometry fails for any other reason is skipped the same
  way (MDATK caught only `ValueError`, `MemoryError`, `IndexError` and `FloatingPointError`; others
  aborted the video). *Tested:* `MoleculeGeometry.OversizedSurfaceGridIsRefused`.
- **Nearest atom of a surface vertex.** scipy's `cKDTree` is replaced by a cell grid; where two atoms
  are exactly as near, MDBridge takes the lower atom index (cKDTree's choice depends on its tree).
  *Tested:* `MoleculeGeometryParity.SurfacesMatchMdatk` (distances where the indices differ),
  `MoleculeGeometry.NearestPointsAgreeWithBruteForce`.

## Rendering: software 3D renderer (src/render/molecule/software.cpp)

The built-in renderer (MDATK's `mdatk/render/molecule/software.py`: z-buffer with sphere and stick
impostors and mesh rasterisation, tile culling of hidden spheres, the front-most translucent layer,
fog, glow tint and halo, ink outlines, alpha anti-aliasing, `fast` quality) gives MDATK's RGBA bit
for bit on every recorded render (37 images of scenes and of the synthetic items of MDATK's
`tests/test_molecule_render.py`; `tests/render/test_molecule_render.cpp` against
`tests/parity/make_molecule_cases.py`, plan tolerance >= 99.5 % of pixels equal, all within 2/255).
It renders on several threads (bands of rows; the image does not depend on their number) where
MDATK used one. Differences (the generator applies RN-26 and RN-27 to MDATK test-side,
`improvements_render.SOFTWARE_RENDERER`):

- **Halo seam at the molecule's box (RN-26).** The edge anti-aliasing compares each alpha with its
  3 x 3 mean over the molecule's bounding box (plus 2 px). MDATK filtered that box alone, with zeros
  outside it, so inside a glow halo (which reaches beyond the box) every pixel along the box's edge
  was averaged with zeros: a rectangle about 17 % darker drawn into the halo around every glowing
  molecule (e.g. alpha 61, 48, 60 across the edge where the halo rises smoothly through 61, 66, 72).
  MDBridge's mean sees the real neighbours around the box (zeros only beyond the image); where the
  image around the box is clear the result is MDATK's to the bit. *Tested:*
  `MoleculeRender.HaloHasNoSeamAtTheMoleculeBox`, `MoleculeRender.MatchesMdatkRenders` (the glow
  renders).
- **Fast quality at odd sizes (RN-27).** `fast` renders at half size: MDATK used
  `int(round(size * 0.5))` (round half to even), so a 101 x 77 view became 50 x 38, doubled to
  100 x 76: the last column and row stayed transparent and the image was scaled by 100 / 101 (a
  103-px view became 52 px, doubled to 104 and cropped: scaled by 104 / 103). MDBridge renders
  `ceil(size / 2)` pixels with the view's limits widened to exactly two pixels per half pixel, then
  crops: the whole image is covered at the view's scale. Even sizes are unchanged. *Tested:*
  `MoleculeRender.FastQualityAtOddSizesCoversTheWholeImage`, `MatchesMdatkRenders` (case `fast`).
- **Unusable views and primitives (RN-28).** Equal x or y limits made MDATK fail with
  `ZeroDivisionError: float division by zero` (the panel then logged `3D representation not drawn
  (2D trace shown instead): float division by zero`); reversed limits failed for spheres with
  numpy's `negative dimensions are not allowed` (and drew meshes mirrored); NaN limits, rotation or
  depth range gave garbage. MDBridge throws
  `std::invalid_argument("3D view limits are empty, reversed or not finite")` (or `... rotation or
  depth range is not finite`, `3D view size must be at least 1 x 1 pixels`). Primitives whose
  screen position is not finite in float32 or lies beyond 2^40 px are skipped like MDATK's
  non-finite atoms (MDATK cast such values to integers: undefined results); non-finite glow
  values count as no glow (MDATK: NaN colours); a sphere far larger than the image is rasterised
  only where it is on the image (MDATK built its whole sprite of (2r + 3)^2 entries: gigabytes, or a
  `MemoryError`, for a sphere 10^4 pixels across). Inconsistent items (colour or owner counts, triangle indices out of range) throw
  `std::invalid_argument` instead of numpy's `IndexError`. *Tested:*
  `MoleculeRender.UnusableViewsAndPrimitives`.
- **Halo strength independent of earlier renders (RN-29).** MDATK cached the halo's normalisation
  (`_disc_norm`) under the halo size rounded to 0.01 px, computed from the first size that rounded
  there, so a render's halo depended on which renders the process had made before (by up to the
  normalisation's change over 0.005 px). MDBridge computes it for the exact size; no recorded render
  collides. *Tested:* `MoleculeRender.HaloDoesNotDependOnEarlierRenders`.
- **Fragment order.** MDATK numbered every fragment (`2^32` fragments per buffer at most: `scene too
  large for the built-in renderer`); MDBridge keys fragments by their primitive's rank in MDATK's
  fragment order, which picks the same front-most fragment and breaks depth ties the same way, with
  `2^32` primitives per buffer at most.

## Rendering: density shadow (src/render/molecule/density_shadow.cpp)

The projected density map of the structure view (MDATK's `project_density`, `_above_level`,
`shadow_rgba` and `anchored` in `mdatk/density.py`, with scipy's order-1 `affine_transform`) gives
MDATK's images, extents and placements (images and RGBA within 1e-6, bit-identical on the parity
cases; placements within 1e-9; `tests/render/test_density_shadow.cpp` against
`tests/parity/make_density_shadow_cases.py`, which applies the items below test-side and records
MDATK's own outcome next to them), with these differences:

- **Non-finite voxels (RN-30).** MDATK's `np.maximum(map - level, 0)` keeps NaN, so one NaN voxel
  made the integrated image NaN where it was sampled and the peak NaN, i.e. the whole shadow NaN
  (an infinite voxel gave inf / inf = NaN or a blank image). MDBridge counts non-finite voxels (and
  any non-finite difference to the level) as no density, and a non-finite level (the map level of a
  map holding NaN is NaN, as in MDATK) gives no shadow. *Tested:*
  `DensityShadow.AboveLevelMatchesMdatk`, `DensityShadow.ProjectDensityMatchesMdatk` (cases
  `nan_voxel`, `inf_voxel`, `*_map_level`).
- **Non-finite inputs (RN-31).** A NaN view, centre or voxel size (a map with NaN cell lengths reads
  fine) or an infinite placement made MDATK fail in `int(math.ceil(...))` with `cannot convert float
  NaN to integer` (or an `OverflowError`), which the structure panel logged as `density map not
  drawn: cannot convert float NaN to integer`. MDBridge raises `ValueError("density map placement,
  view or grid is not finite")` at the same point. *Tested:* `DensityShadow.ProjectDensityMatchesMdatk`
  (cases `nan_centre`, `nan_view`, `inf_translation`, `nan_voxel_size`).
- **Unusable anchors (RN-32).** `anchored` with a ragged stored anchor (a hand-edited project file)
  raised numpy's `inhomogeneous shape` `ValueError`, and with NaN in the anchor or in the reference
  frame `LinAlgError: SVD did not converge`; the map was not drawn. MDBridge uses the stored
  placement as it is (as MDATK does for an anchor of another shape) and returns a note
  (`density anchor ignored: ...`) for the caller's warning. *Tested:* `DensityShadow.AnchoredMatchesMdatk`
  (cases `ragged`, `nan_anchor`, `nan_reference`).

## Rendering: structure view (src/render/panels/structure.cpp)

The structure panel (MDATK's `StructurePanel` in `mdatk/render/panels.py`, with `stage.py` and
`renderers.py`) draws what MDATK draws: the projected trace (points, links, the two glow halos,
ions), residue tags, the time label, the legend, the bare equal-aspect window, the density shadow
behind or in front (following a followed centre) and the 3D layer of the representations (the
molecule library's scene, the built-in software renderer), with the 2D trace as the fallback for a
frame whose 3D render fails. `tests/render/test_structure_panel.cpp` compares every figure case
whose first panel is a structure view with MDATK's record (`tests/parity/make_figure_cases.py`;
positions, sizes, colours, widths, texts, legend, limits, the shadow's extent and RGBA, the 3D
layer's size and coverage, the panel's notes and animated artists, its warnings) at the first,
middle and last frame. The generator applies the items below to MDATK test-side
(`tests/parity/improvements_render.py`); differences:

- **Non-finite coordinates (RN-03, the structure part).** One NaN trace point (a blown-up frame)
  made MDATK's bounding-sphere radius NaN and the figure failed with Matplotlib's `Axis limits
  cannot be NaN or Inf`. MDBridge frames the view by the finite points (the model centre too),
  warns once (`structure view: non-finite coordinates in frame(s) 3; left out of the view (those
  residues are not drawn there)`, at most ten frame numbers then `and N more`) and leaves those
  points, their links, halos and tags out of the frames concerned. With `align_frames` (the default)
  such a frame reaches the view only since AN-20's alignment rule (MDATK 0.1.2): before, `analyze`
  stopped at the trace's `SVD did not converge`. MDATK 0.1.2 frames the view the same way (report item
  032). *Tested:* case `structure_nan` (was MDATK's error), `StructurePanel.NonFiniteFrameIsLeftOut`;
  the trace of such a frame: systems_cases `pdb_blown`.
- **Ion legend (RN-08).** MDATK's legend always said `Mg²⁺`, whatever `analyses.mg.mg_selection`
  and `show_ions` selected. MDBridge names the element of the trace's ions (`meta.ion_labels`:
  residue name, charge signs and digits dropped): `Mg²⁺`, `Na⁺` (NA, SOD), `K⁺` (K, POT),
  `Ca²⁺` (CA, CAL), `Zn²⁺`, `Mn²⁺`, `Cl⁻` (CL, CLA), `Li⁺`, `Rb⁺`, `Cs⁺`, and `Ions` for a
  mixture, unknown names or no labels. *Tested:* `StructurePanel.IonAndChainLegend`; the demo's
  `Mg²⁺` in every case.
- **Chain legend (RN-09, owner decision D11).** MDATK's chain-colour legend numbered the chains
  (`Chain 1`, `Chain 2`) while the sequence panel and residue ranges use the chain names. MDBridge
  writes `Chain A` (the trace's chain names, letters from the chain index when the trace has none,
  as the sequence panel does; the number only for a chain without a name). *Tested:* cases
  `structure_chain`, `structure_chain_palette`, `protein_trace`, `chains_sequence`,
  `StructurePanel.IonAndChainLegend`.
- **`renderer = "vtk"` (RN-16, the panel part).** MDATK probed for VTK and, without it, noted `VTK
  is not installed (pip install vtk); using the built-in renderer`. In MDBridge `vtk` (like
  `vulkan`) means the GPU renderer: the frame loop and the GUI install the Vulkan renderer
  (`setStageRendererFactory`); where there is none the panel uses the built-in renderer with the
  note `the GPU renderer (Vulkan) is not available; using the built-in renderer` (logged as a
  `3D representations:` warning). *Tested:* case `rep_trace_vtk`, `StructurePanel.GpuRendererNote`.
- **Density level of maps with non-finite voxels (RN-33).** The shadow's contour level is `mean +
  level x rms` of the map; with one NaN voxel MDATK's level was NaN, and with RN-30 such a map
  showed no shadow at all. MDBridge computes the level from the finite voxels (the same value as
  MDATK's when all voxels are finite), so the map's shadow shows. *Tested:*
  `StructurePanel.DensityLevelFromFiniteVoxels`.
- **No analysed frames (RN-02, the panel part).** A trace without frames made MDATK fail with an
  `IndexError`; the panel shows `No data: no frames`.
- **The centre warning names its setting (RN-51; follows MDATK 0.1.1 `render/panels.py`
  `_view_centre`).** A `visual.center_on` that matches no residue warns `Structure view ›
  Orientation › Centre on: no residue of the structure view matches 'Z:99'; using the model centre`
  (MDATK 0.0.4.1: `structure view centre: ...`), the readable location MDATK 0.1.x gives that
  setting. *Tested:* case `structure_centre_unknown`, `StructurePanel` zoom-and-centre test.

## Rendering: residue shading, orientation and the example dataset (src/render/core)

The structure view's colours and glow (MDATK's `mdatk/render/coloring.py`, `residues.py`), its
orientation (`orientation.py`) and the GUI's example dataset (`example.py`, with the demo's
nucleotide geometry) give MDATK's numbers bit for bit (`tests/render/test_shading.cpp` against
`tests/parity/make_shading_cases.py`; rotations through numpy's BLAS within 1e-15, sin / cos / exp
bit for bit with glibc). The example series are seeded as MDATK seeds them: zlib's crc32 of the data
key into numpy's `default_rng` (SeedSequence, PCG64, `uniform` / `normal` / `integers`, ported from
numpy 2.5.5 with its notice), so the preview shows the same placeholder curves. The expected data
is MDATK's with `tests/parity/improvements_shading.py` for the entries below.

- **Example data of a single-strand structure (RN-21).** With one structure group (or one chain in
  the loaded reference frame), MDATK's example base pairs sliced `a[:m - 2]` with `m = 0` and the
  example dataset failed with `IndexError: shape mismatch`, so the GUI's layout preview broke.
  MDBridge gives such a structure no example pairs (a frayed end never goes below zero pairs).
  *Tested:* `ExampleDataset.SingleStrandAndLargeGroupsRN21RN25`, cases `single_strand`,
  `single_strand_atoms`.
- **Angles next to -180 degrees (RN-22).** `wrap_degrees` used `np.isclose(a, -180)`, whose relative
  tolerance turned every angle between -180 and -179.9982 into +180: a drag or a matrix read back
  near -180 jumped by up to 0.0018 degrees. MDBridge folds only -180 itself (within 1e-9) to +180.
  *Tested:* `Orientation.AnglesNextToMinus180StayRN22`, the `wrap` cases.
- **Unreadable `visual.label_residues` (RN-23).** MDATK ignored a spec it could not parse without a
  word (no tags from it, `label_every` tags kept). MDBridge keeps that behaviour and warns once:
  `visual.label_residues: invalid residue range item 'x'; no residue-number tags from it`.
  *Tested:* `Residues.RowsTagsAndShading` (tags with their log lines).
- **Chain-qualified `visual.label_residues` (RN-24).** MDATK dropped the chain of `B:12` and tagged
  residue 12 of every chain; MDBridge tags it on chain B only (chain names as `residue_rows` reads
  them, which already honoured the chain). *Tested:* `Residues.ChainQualifiedTagsRN24`.
- **Large residue groups in the example data (RN-25).** `group_resids` listed every number of a
  group's ranges before keeping the first 400 (a group `1-1000000000` took gigabytes and minutes),
  and the schematic trace's sequence had 120 letters, so a shown group of more than 120 residues
  raised `IndexError`. MDBridge stops at 400 residues and repeats the sequence. *Tested:* case
  `big_groups`, `ExampleDataset.GroupResids`.
- **Fewer than one example frame.** `exampleDataset` needs at least one frame
  (`the example dataset needs at least one frame`; MDATK: `IndexError` at `t[-1]`). One frame gives
  MDATK's NaN placeholders (`t / t[-1]`). *Tested:* case `one_frame`.

## Rendering: sequence and secondary-structure panels (src/render/panels/seqpanels.cpp)

The `sequence` and `secondary` panels (MDATK's `mdatk/render/seqpanels.py`) show what MDATK's show:
with MDATK's frozen axes boxes their records (`dumpFigure`) equal MDATK's at every recorded position
of every figure case that has one (cells, letters, boxes, tags, chain labels, the re-flow after the
layout with its cell size and rows, the note and its warning, arcs within and between chains,
halos, colours, fonts and limits; numbers within 1e-9, text extents within the layout tolerance),
and MDBridge's own layout places their axes within 1.5 % of the figure size
(`tests/render/test_seqpanels.cpp` against `tests/parity/make_figure_cases.py`, with the items
below applied by `tests/parity/improvements_render.py`). A dataset without frames gives
`No data: no frames` in both panels, as RN-02 asks for every panel (MDATK built them and failed
later). The differences:

- **Unusable `per_row` (RN-40).** The sequence panel read `int(options.per_row)`: a value `int()`
  cannot read (`"x"`, `"7.5"`, a list) raised `ValueError` / `TypeError` out of `build_figure`, which
  stopped the render or the preview with a traceback; a negative value inverted the x axis and gave
  boxes of tens of thousands of points squared over the whole figure. MDBridge shows
  `No data: option 'per_row' must be a whole number of residues per row (0: automatic), not -3` and
  carries on; 0, empty and values `int()` truncates (`7.9`, `"7"`, `0.5` = automatic) are read as
  MDATK reads them. *Tested:* `SeqPanels.UnusablePerRowIsAMessageRN40`, case
  `sequence_per_row_invalid`.
- **Unknown `source` (RN-41).** The secondary panel treated every `source` other than `first` and
  `dotbracket` as `dynamic`, so a typo (`dynamc`, `dot-bracket`) silently showed the base-pair
  analysis instead of the intended pairs. MDBridge shows `No data: unknown source 'dynamc' (option
  'source': dynamic, first or dotbracket)`; the analyses it requires are unchanged (`basepairs` for
  any source but `dotbracket`). *Tested:* `SeqPanels.UnknownSourceIsAMessageRN41`, case
  `secondary_source_unknown`.
- **"No data" frame (RN-42).** A "No data" panel shows its message on the axes' frame (left and
  bottom spines in the grid colour), but the secondary panel hid its spines before reading the
  dot-bracket or the base-pair map, so its messages (`no dot-bracket given`, a dot-bracket of the
  wrong length, no `basepairs/map`) floated without a frame. MDBridge's sequence and secondary
  panels keep the frame every other "No data" panel has. *Tested:*
  `SeqPanels.NoDataPanelsKeepTheirFrameRN42`, cases `secondary_dotbracket_empty`,
  `secondary_dotbracket_length`. The structure view likewise keeps the frame when its proximity
  (`No data: proximity`) or atoms (`No data: atoms`) result is missing, which it notices after
  hiding its spines (W2-B; *tested:* `StructurePanel.MissingResultsShowNoData`).

## Rendering: the Vulkan 3D renderer (src/render/vulkan/scene_renderer.cpp, src/render/panels/vulkan_stage.cpp)

MDATK's GPU path was VTK (`renderer: vtk`): OpenGL impostor spheres and sticks with VTK's own
lighting, no outlines, the glow tint and halo computed in numpy, and a crash risk without EGL
(RN-16). MDBridge's GPU renderer is Vulkan 1.3 and draws the software renderer's picture: the
primitives are set up on the CPU exactly as the software renderer sets them up (pixel boxes, the
spheres' quarter-pixel phase, the widened triangle edges, the capsule bound of the sticks), the
shaders repeat its per-pixel arithmetic in float32 (impostor spheres and cylinders, mesh
triangles, the depth key with ties to the later primitive, the same lighting), and compute passes
composite as the software renderer does (depth cue, glow tint, the halo from a quarter-resolution
grid with scipy's Gaussian and the disc normalisation, ink outlines, edge anti-aliasing, the
front-most translucent layer, fast quality). Differences:

- **Same look, not same pixels.** On lavapipe the images equal the software renderer's on every
  molecule case; on other drivers float32 rounding (division, square roots) may move single
  pixels. The tests require coverage IoU >= 0.99 and SSIM >= 0.97 against the software renderer on
  every render case and every scene of `tests/data/render/molecule` (also larger, rotated,
  glowing and fast), and the resolved G-buffer against `SoftwareRenderer::resolve` (>= 99.5 %
  of pixels, owners and depths). *Tested:* `VulkanScene.*`.
- **`renderer = "auto"` uses the GPU (RN-16).** MDATK's `auto` always meant its built-in
  renderer. In MDBridge `auto` uses the Vulkan renderer when it runs on a GPU, silently (same
  picture), and the software renderer otherwise; a Vulkan driver that runs on the CPU (Mesa's
  lavapipe) is left to the software renderer, which is about twice as fast there (`VulkanScene.
  Benchmark`; kept so by owner decision D15, docs/specs/m4-plan.md). `vtk` and `vulkan` use Vulkan on any device, the CPU's included, and fall back to
  the software renderer with the RN-16 note. The program installs this choice at start
  (`installGpuStageRenderers` in `main`), so figures, previews and video frames all use it; the
  device opens on first use only. *Tested:* `VulkanStage.*` (`AutoLeavesACpuDriverToTheSoftwareRenderer` on a CPU driver).
- **A GPU failure never stops a video.** When the GPU cannot draw a frame (device lost, out of
  memory, a scene or image beyond the device's limits) that frame and every later one are drawn by
  the software renderer, with one warning `3D representations: the GPU renderer failed (...);
  using the built-in renderer` (MDATK: VTK errors or crashes inside `Render()`). Unusable views and
  items raise the software renderer's errors (RN-28). *Tested:*
  `VulkanScene.UnusableViewsAndItemsThrowAsTheSoftwareRenderer`, `VulkanStage.InstallsAndUninstallsTheFactory`.

## Rendering: video encoding (src/render/video encoder.cpp)

MDATK pipes RGBA frames into an `ffmpeg` executable; MDBridge links its own LGPL-only build of
FFmpeg's libraries with SVT-AV1 (`packaging/ffmpeg`; owner decisions D1, D2) and writes the same
kind of file: MP4, `yuv420p`, `moov` in front (faststart), no audio, frame k at k / fps with the
frame rate read as `ffmpeg -r` reads it, the same temporary name `.MDATK_tmp_<pid>_<name>` in the
target directory renamed at the end and removed on failure. Stream metadata (frame count, size,
`r_frame_rate`, time base 1/15360 at 30 fps, duration) equals what `ffmpeg -r 30 ... -movflags
+faststart` writes; verified against the ffmpeg command line while writing the encoder.

- **Codec mapping and quality (RN-07).** MDATK passes `codec` to ffmpeg; with `libx264` (the project
  files' default, kept by `init`: D12) a build without x264 fell back silently to the first of
  libx264 / libopenh264 / mpeg4, and `crf` was used only for libx264 / libx265 (`mpeg4` always got
  `-q:v 3`). x264 and x265 are GPL and cannot be bundled, so `libx264`, `libx265`, `h264` and `hevc`
  map to the AV1 encoder `libsvtav1` with one warning, `video: codec libx264 is not bundled (GPL);
  using libsvtav1 (AV1)` (`h264` / `hevc`: without "(GPL)"); `av1`, `libsvtav1` and `mpeg4` are
  used as named; any other name is used if FFmpeg has that encoder (as MDATK passed it through), else
  `video: encoder X is not available; using libsvtav1` (or `mpeg4`). `crf` is always on the x264 /
  x265 scale (0-51, clamped) and is mapped: SVT-AV1 `crf = round(crf * 63 / 51)` (20 -> 25,
  23 -> 28, 51 -> 63; preset 8, kept by owner decision D16 after a side-by-side quality
  comparison with presets 9 and 10 on the demo: preset 10 encodes about 2x faster but gives 30-50 %
  larger files, about 6-8 dB lower PSNR and stale text (the time label shows a nearby frame's
  number in ~98 of 120 frames)), mpeg4 `qscale = round(3 * 2^((crf - 20) / 6))` clamped to 2-31
  (20 -> 3, MDATK's fixed value; 23 -> 4; 26 -> 6; 41 and above -> 31; Python's rounding, half to
  even), MDATK 0.1.2's mapping (`render/video.py` `rate_options`), which keeps x264's rule that 6 crf
  steps halve the bit rate (MDBridge's earlier piecewise-linear mapping halved it within 3 steps). When
  SVT-AV1 cannot encode the size (below 4x4) the encoder falls back to mpeg4 with
  `video: libsvtav1 cannot encode WxH (<reason>); using mpeg4`. *Tested:*
  tests/render/test_video_encoder.cpp (`VideoCodecChoice.*`, `SizesSvtAv1CannotEncodeFallBackToMpeg4`).
- **Colours tagged BT.709.** ffmpeg converts RGBA to `yuv420p` with the BT.601 matrix and leaves
  the stream untagged; players read untagged HD video as BT.709, so MDATK's videos show slightly
  shifted hues (greens and reds). MDBridge converts with the BT.709 matrix (limited range) and tags
  the stream `bt709` / `bt709` / `bt709` / `tv`, so players show the colours as drawn. *Tested:*
  `Av1Default24Frames320x180` (colour tags); decoded frames were checked at 44 dB PSNR (AV1) and
  42 dB (mpeg4) against the RGBA input while writing the encoder.
- **LGPL check at run time.** The encoder refuses FFmpeg libraries whose `avcodec_configuration()`
  contains `--enable-gpl` or `--enable-nonfree` or whose licence is not LGPL (MDBridge may only be
  combined with LGPL builds), with a message naming the configuration. *Tested:*
  `VideoFfmpeg.LgplOnlyBuild`; the configure-time check is in cmake/FindFFmpegLGPL.cmake.
- **Messages.** MDATK reports `FFmpeg exited with code N: <stderr>` or `FFmpeg stopped
  unexpectedly`; MDBridge's `VideoError`s say which step failed (`video: cannot write PATH: ...`,
  `video: cannot open the encoder libsvtav1 for WxH at 30/1 fps: ...`, `video size WxH is not even
  (yuv420p needs even sizes of at least 2x2)`) with FFmpeg's own error text, without pointer
  addresses. Without FFmpeg in the build: `video encoding is not available in this build`. FFmpeg
  and SVT-AV1 print nothing on the console. *Tested:* `VideoFiles.ClearErrors`,
  `VideoFfmpeg.NotAvailableMessage`.

## Rendering: the video frame loop (src/render/video/frame_loop.cpp, src/render/video_qt.cpp)

MDATK's `render_video` builds the figure once, marks the panels' animated artists, draws the
static rest once (Matplotlib blitting) and per frame updates the panels, restores the background,
draws the animated artists and pipes the RGBA buffer into ffmpeg. MDBridge does the same steps on
its own figure (the static and animated display-list layers, QPainter composition) with the same
positions (`0, s, 2s, ...`; RN-17 kept), log lines (`Rendering N video frame(s) at WxH, F fps ->
PATH`, `Wrote PATH (N frames)`), progress (`Video frame k/n` every `n // 200` frames and after the
last), cancellation between frames and temporary file (removed on failure or cancellation, an
existing file at the target kept; `VideoRender.CancelLeavesNoFile`,
`VideoRender.ExistingFileKeptOnFailure`). Differences:

- **Frames composed on several threads.** The panels are updated in order on the calling thread
  (they and the 3D stage renderer they call keep per-frame state), each frame's animated layer is
  composed over the background on a pool of threads (at most 8; the 3D renderer has its own
  threads) and the frames are encoded in order on a thread of their own, while the next frames are
  drawn; the encoder's RGBA -> yuv420p conversion runs on several threads too (whole rows per
  thread). MDATK did all of it one frame at a time (with ffmpeg in a second process). Composition
  is a pure function of the background and the frame's layer, and the conversion computes every row
  from the whole frame, so the frames and the encoder's input are the same bytes for any number of
  threads. *Tested:* `FrameLoop.FramesInOrderAndIdenticalForAnyThreadCount`,
  `QtVideo.ComposedFramesIdenticalForAnyThreadCount`,
  `QtVideo.RepresentationsThroughTheStageRendererFactory`, `VideoFiles.ConversionThreadsGiveTheSameVideo`
  (the same mpeg4 file for 1, 3 and 8 conversion threads and for padded rows).
- **No analysed frames (RN-02, the video part).** MDATK started ffmpeg on zero frames (or failed
  in the panels); MDBridge stops with `VideoError: no analysed frames to render` before anything is
  written. *Tested:* `VideoRender.NoFramesIsAnError`.
- **No canvas size errors (RN-06, the video part).** The canvas is exactly `figure_size(w, h)`
  (even) pixels for any dpi, so MDATK's `canvas size WxH is not even` and `canvas is WxH px but ...
  choose a DPI that divides the resolution` cannot occur (`render_odd_size`: 333 x 187 at dpi 37
  gives 332 x 186, as MDATK's). *Tested:* `RenderCliCases/VideoRun.AsMdatksVideo`.
- **Quality check.** Decoded mpeg4 frames are within 42 dB (RGB PSNR) of the composed ones at the
  default 1920 x 1080; at the parity cases' 320 x 180 yuv420p's chroma subsampling alone limits RGB
  to about 35 dB (thin coloured lines), and the luma is within 42 dB. AV1 videos are checked by
  their metadata only (the bundled FFmpeg has no AV1 decoder). *Tested:*
  `QtVideo.DecodedFramesWithin38dB`; metadata (frame count, size, frame rate, pixel format,
  streams, faststart; not the codec name, RN-07) against `tests/data/render/cli` by
  `RenderCliCases/VideoRun.AsMdatksVideo` and `QtVideo.FullRun24Frames320x180` (MDATK's
  `test_full_run` video).

## Rendering: the render, charts and preview commands (src/app/commands/render_pipeline.cpp, src/render/panels/checks.cpp)

`render`, `charts` and `preview` take MDATK's options (`--video` / `--no-video`, `--charts` /
`--no-charts`, `--pdb` / `--no-pdb`, `--force`, `--from-cache`; `--series`, `--formats`, `--dpi`;
`--frame`, `--output`) and print MDATK's JSON / path. A full run keeps MDATK's order and progress
ranges, one time stamp for all its files, the log lines (`<program> <version> - output directory D`,
`Finished in N s`), the params log (`MDATK_params_log.toml`: inputs, cache keys, time stamp,
`outputs`, citations) and the step log entry `render` / `Analyses and outputs` in the project file
(files, `N frames analysed; M file(s) written to D`, status and summary of a failure). Every command
line of `tests/data/cli/cli_cases.json`'s render cases prints and writes what MDATK does, figures and
videos compared by their metadata (sizes, ffprobe's stream data and faststart; the contents of the
figures are compared by tests/render). Differences:

- **Program line and environment.** The first log line names MDBridge and its version (MDATK:
  `Molecular Dynamic Analysis Tool Kit (MDATK) 0.0.4.1`); the params log's `environment` table is
  MDBridge's (`mdbridge`, `platform`, `qt`, `ffmpeg`: the bundled libraries' versions) instead of
  Python's packages and the `ffmpeg -version` line; `run.project` is `MDBridge`. *Tested:*
  `RenderCommands.FullRunStampsEveryFileLogsTheStepAndWritesTheParamsLog`.
- **Settings checked before the analyses (RN-11, RN-12, RN-13, RN-15; RN-04's option check).**
  MDATK found unknown chart formats, invalid colours, unknown chain palettes and panel options of the
  wrong type in the middle of a video or chart run, after the analyses, as Matplotlib tracebacks
  (`ValueError: Invalid RGBA argument`, `TypeError`), sometimes after files were written. MDBridge's
  `check()` (every command that checks a project: `info`'s `problems`, `analyze`, `export-pdb`,
  `render`, `charts`, `preview`) reports them with the other problems, each naming its field:
  `output.charts.formats: chart format 'gif' is not supported (choose from png, svg, pdf, jpg, jpeg,
  tif, tiff, eps, ps)`; colours with Matplotlib's grammar and message (`groups[k].color`,
  `visual.base_color` / `proximity_color` / `glow_color` / `ion_color`, `density.color` with a map,
  `output.charts.color` when set): `visual.glow_color: Invalid RGBA argument: 'gold-ish'`;
  `visual.chain_palette: 'Tab10' is not a bundled colormap; choose from ... ; did you mean 'tab10'?`
  (owner decision D6); panel options the panels cannot read: `layout.panels[1].options.ylim:
  expected two numbers, got 5`, `smooth` / `frame` / `max_ticks` (`expected a whole number`;
  `max_ticks` at least 1, MDATK divided by it), `target` / `vmin` / `vmax` (`expected a number`),
  the contact map's `mode` (`expected instant, frame or frequency, got 'mean'`; MDATK silently drew
  `instant`). Values the panels accept as MDATK did (`"5"`, `true`, `2.7` truncated) pass. The runs
  from the cache, which skip `check()` as in MDATK, check these settings alone before reading the
  cache. *Tested:* cli_cases.json (`render_invalid`, `render_from_cache_invalid`,
  `charts_bad_format_check`, `charts_bad_format`), `RenderCommands.InvalidSettingsNameTheirFields`,
  `RenderProblems.*`.
- **Preview formats (RN-11).** The preview's file format (from `--output`'s extension) is checked
  before the analyses run: `preview format 'gif' is not supported (choose from ...)` (MDATK: a
  Matplotlib `ValueError` after the analyses). A name without an extension is written as
  `name.png`, as Matplotlib's `savefig` writes it, and MDBridge prints that name (MDATK printed the
  name without `.png`). JPEG needs Qt's `qjpeg` image plugin, shipped in the AppImage and the Windows
  installer (both packaging scripts check it). *Tested:* cli_cases.json (`preview_bad_format`,
  `preview_no_extension`, `preview_jpg`), `RenderCommands.FormatsAreCheckedBeforeTheAnalyses`.
- **No analysed frames (RN-02).** The video, the charts and the preview stop with `no analysed
  frames to render` before a figure is built (MDATK: an `IndexError` in the panels, the preview at
  position -1). *Tested:* `RenderPipeline.NoAnalysedFramesToRender`.
- **`output.video.ffmpeg_path` (owner decision D8).** Not used: the bundled FFmpeg libraries encode,
  and the setting stays in project files. A project naming another executable gets the log line `Note: output.video.ffmpeg_path (P) is not
  used; MDBridge encodes with its bundled FFmpeg libraries` and its video (MDATK: `error: ffmpeg not
  executable at P`). *Tested:* cli_cases.json (`render_ffmpeg_path`),
  `RenderCommands.FfmpegPathIsNotUsedAndTheDensityMapIsFitted`.
- **Density maps without a placement (owner decision D9 of milestone 4, retired in milestone 6).**
  Milestone 4 had no density fit and reported `WARNING: density map not drawn: no placement (run
  density fit)`; since milestone 6 (W2-C) a shown map without a placement is fitted before the video
  or the preview as MDATK does (`auto_fit`; see "Chemistry ... Automatic density fit before
  rendering"). *Tested:* `RenderCommands.FfmpegPathIsNotUsedAndTheDensityMapIsFitted`.
- **Codec warnings (RN-07).** The video's codec choice warns in MDBridge's words (see "Video
  encoding"): `WARNING: video: codec libx264 is not bundled (GPL); using libsvtav1 (AV1)` for the
  default codec, `WARNING: video: encoder nosuchcodec is not available; using libsvtav1` (MDATK:
  `FFmpeg encoder nosuchcodec unavailable; using libx264`). *Tested:* cli_cases.json (every video
  case).
- **No VTK citation (RN-16).** MDATK cites VTK for `visual.renderer = "vtk"`; MDBridge has no VTK
  (`vtk` means its Vulkan renderer), so the params log, the step log and the BibTeX export never cite
  it. *Tested:* citation_cases.json (`pipeline`, `project`), `Citations.VtkIsNeverCited`.
- **`probe-video` (a check command of MDBridge's own).** `mdbridge probe-video FILE` prints what a
  video holds as JSON (streams, codec, size, frame rate, time base, frame and packet counts, pixel
  format, colour tags, `faststart`), read back with the bundled FFmpeg libraries, so a machine
  without `ffprobe` can check a `render` (the smoke test does so on a bare Rocky Linux 9). MDATK has
  no such command. *Tested:* packaging/smoke_test.py.
- **Locale.** The batch commands start Qt on the offscreen platform; on a host without a UTF-8
  locale Qt's notice about switching to `C.UTF-8` is not printed (the switch is made silently), and
  numbers in logs and files keep the decimal point whatever the user's locale.

## Index of the ids (milestones 5, 6 and 7)

The deliberate differences of the interface (milestone 5), of the chemistry and numerics layers
(milestone 6) and of the workflow layer and RNAdo (milestone 7), by id; each entry below says what
MDATK does, what MDBridge does instead and why, which MDATK version's design it follows, and how it is
tested. The milestone-7 ids: WG (docs/specs/m7-plan.md section 5), WP, LUA, RNA, WR, AM, MO, RF, GV, WC
(the "Workflow: ..." sections), US, RN, PL, WZ, TERM.

| Ids | Section | Items |
|---|---|---|
| AP-01 ... AP-20 | the analysis window (AP items; tests/data/gui) | 01 no clamping on load, 02 every digit, 03 colour text, 04 chart formats, 05 unknown choices, 06 paths as written (D8), 07 empty slots, 08 smaller preset keeps panels, 09 swaps refused with bad options, 10 located form errors, 11 Save as asks about the final name, 12 start-up error shown, 13 unsaved changes (D6), 14 closing during a job, 15 table edits on focus loss, 16 run citations, 17 recent list keeps other keys, 18 dialog details in full, 19 MDBridge's choices, 20 drawing off the interface thread |
| WN-01 ... WN-14 | the window shell | 01 layout (D4), 02 shortcuts (D11), 03 modified marker and questions, 04 recovery copies, 05 another program changed the file, 06 Close project, 07 citations, 08 shells (D2), 09 the start, 10 drawing warnings, 11 pages fit the side bar (100 / 150 / 200 %), 12 paths shown with the platform's separators, 13 keyboard and screen readers (D10; canvas keys), 14 settings locations (D16) |
| ED-01 ... ED-08 | the edit model | 01 lossless fields, 02 paths as written, 03 located problems, 04 form errors in words, 05 undo / redo / modified, 06 group rename cascade, 07 later MDATK's comments, 08 recovery and external changes |
| FW-01 ... FW-08 | the field widgets | 01 ranges as hints, 02 digits and colours kept, 03 lists and unknown choices, 04 problems on the field, 05 cells commit on focus loss, 06 load / save identity, 07 wheel and keyboard, 08 picks inside the project relative |
| PV-01 ... PV-03 | problems as you type | 01 checked as you type, 02 badges and the problems list, 03 the widgets' own problems |
| PG-01 ... PG-06 | Structure view and Outputs pages | 01 rotation sliders, 02 chart format boxes, 03 chart styles, 04 density buttons (D2), 05 texts for the side bar, 06 a focused field destroyed |
| GP-01 ... GP-05 | Input, Residue groups and Analyses pages | 01 renames cascade, 02 removed groups in use, 03 Groups from chains (D15), 04 Pick colour and the swatch, 05 texts naming MDAnalysis or Barnaba |
| TW-01 ... TW-08 | the PDB clean-up and structure builder windows (milestone 6) | 01 hosted tools, in RNAdo only since milestone 7 (D1, wave-3 decision 4), 02 *Check* of a file that is not UTF-8, 03 a cancelled fit, 04 closing during a build, 05 annotation engines without Barnaba, 06 a missing reference PDB named, 07 the other pairings built (W2-A), the kinds RNA does not form greyed out (CH-18), 08 paths and files as the platform and the command line have them |
| RN-01 ... RN-10 | RNAdo, the workflow planner (milestone 7 W3-A) | 01 a program of its own (D7, wave-3 decisions 1, 3, 4), 02 the host and its runs, 03 the output log panel, bounded, 04 standard error and step marks from the runner, 05 both programs on one file, 06 starting RNAdo from the analysis window, 07 *Use the plan's files*, 08 the scripts get the user's own QT_QPA_PLATFORM, 09 plans that look compounds up resolved on the job thread, 10 the planner, the wizards and the project's own step types wired in |
| PL-01 ... PL-11 | the Project Planner (milestone 7 W3-B) | 01 a hosted widget, undoable plan edits, a click does not reorder, 02 *Delete connection* only the connection (0.0.15), 03 *Arrange* by height (0.0.15), 04 *Open directory* failures said (0.1.2), 05 bars wrap, texts elided (0.0.15), 06 the canvas by keyboard and screen reader (WN-13), 07 PubChem writes on the job thread with Cancel (LUA-18), 08 *Run…* through `selectRun` (WG-02, WG-13), 09 dragged positions as floats, 10 the canvas fills its area, *Change…* stores picked paths (D8), 11 10 s for a plan resolved after an edit, user steps written on the job thread |
| WZ-01 ... WZ-10 | the script wizard (milestone 7 W3-C) | 01 hosted by RNAdo, every change an edit (D7), 02 numbers keep every digit (0.1.2), 03 text an option cannot take flagged, 04 the live preview off the interface thread, 05 PubChem steps written as a job (LUA-18), 06 a later MDATK's settings kept (PRJ-09), 07 the wizard follows the plan (0.1.2), 08 *New* never gives the current stamp (WG-15), 09 *Open directory* failures said (0.1.2), 10 layout at every scale |
| JB-01 ... JB-04 | jobs and the log | 01 closing asks and waits, 02 the log never floods, 03 Copy / Save / dark styles, 04 failures |
| WA-01 ... WA-09 | the window's actions | 01 job buttons while a job runs, 02 what blocks a job (D7), 03 Open video, 04 Inspect system, 05 cleaned files shown, 06 the desktop through Qt, 07 the still fits the screen, 08 Centre on model, 09 run citations |
| WF-01 ... WF-03 | the density fit in the window (milestone 6 W3-A) | 01 one undo step, nothing on Cancel, 02 a map changed during the fit, 03 the reference frame reloaded only for new cleaned files |
| LE-01 ... LE-10 | the canvas and the Layout & panels page | 01 the structure panel as the 3D view, 02 no drawing on the interface thread, 03 one drag one undo step, 04 MDATK's angles, 05 AP-07 ... AP-10 on the page, 06 data labels, 07 titles follow renames, 08 no frame announcement, 09 MDATK's pointer positions, 10 wheel bursts |
| FONT-01 ... FONT-03 | Rendering: fonts and text | IBM Plex Serif in the interface and figures, Plex Math fallback, Plex Mono |
| CH-01 ... CH-26, D7, D13 | Chemistry: PDB tools, annotation, builder, dictionaries, density fit (expected data; D-numbers of docs/specs/m6-plan.md) | 01 residue numbers below -999, 02 wrapped numbers reported, 03 one-character `--combine-into`, 04 CONECT records that cannot be remapped, 05 2'-deoxy residues with RNA names (0.1.0), 06 chain ends bonded to unknown residues (0.1.0), 07 three-character SEQRES names (0.0.17), 08 mutation specs without a chain (0.1.0), 09 hydrogens of mutated bases (D11), 10 unusable resolutions and spacings, 11 non-finite voxels, 12 `density fit --save` keeps paths, 13 missing input files named, 14 no Barnaba (D9), 15 reversed ranges, 16 the non-WC closure by continuation (D17), 17 a continuous backbone torsion term in the closure, 18 realistic non-WC geometry and the kinds RNA does not form refused (D18), 19 pyrimidines on the Hoogsteen strand and non-A hh levels refused (D19), 20 statistics over independent structures and crystal against solution, 21 C+ as the CCD's CH (D19), 22 the tools read CH, 23 the helix's sources chosen in one place (0.1.3), 24 the Amber path reports CH (0.1.3), 25 strained link angles of every build (0.1.3), 26 the crystal-derived Watson-Crick A-RNA unit (0.1.3) and a G·U wobble without contacts; D7 PubChem root, D13 program name in records, automatic density fit before rendering |
| CHD-01, CHD-02 | Chemistry reference data | 01 guanine's H21 / H22 as the CCD (owner decision D15), 02 the fitted 4JRD screw frame, hh TWIST 41.7 (D16) |
| DIC-01, DIC-02 | Chemistry: restraint dictionaries | 01 charges that are no finite number, 02 unbounded integers and full Unicode upper case; MDATK's SMILES checked against the CCD |
| NU-01 ... NU-03 | Numerics | 01 pair search order and negative radii, 02 least_squares without LAPACK (iterates to rounding), 03 the exact subproblem with a structured Jacobian (dense from the sparsity, a faster SVD of tall matrices) |
| WG-01 ... WG-22 | Workflow (milestone 7; docs/specs/m7-plan.md section 5): the plan engine (02, 03, 14, 15, 17), the runner (02, 13, 16), the Amber steps (01, 04 ... 06, 11, 12, 22), the modelling steps (01, 07 ... 10, 18 ... 20), the GROMACS and VMD steps (01, 09, 21) | 01 hand-picked paths quoted (0.1.0), 02 the master and `run` leave out readers of a step with errors (0.1.0, extended to the master), 03 two steps writing one output an error (0.1.2), 04 a stage in segments ramps once (0.1.0), 05 a stage named like a segment run an error (0.1.0), 06 residues counted as tleap reads them (0.1.0), 07 runs that all fail fail the step (0.1.0), 08 SimRNA's first frame without a silent exit (0.1.0), 09 earlier outputs removed first (0.1.0), 10 a secondary-structure file without a sequence (0.1.0), 11 non-finite numbers refused (D13), 12 an integer given as infinity a message, 13 scripts written with other settings not run (D14), 14 plan files written as project files (0.1.2's helper), 15 a new stamp never the current one, 16 a run ends with the last program its script started (0.1.0), 17 Windows paths in scripts for Linux (open), 18 the builder's script runs MDBridge (D6), 19 every FARFAR2 model annotated (0.1.0), 20 SimRNA without clustering writes its trajectory (0.1.0), 21 L-DNA position restraints (0.1.0), 22 TIP4P-D cites the CHARMM22 ions (MDBridge's own) |
| WG-23, WG-24, D7 (milestone 8 W0-B) | Workflow: the helix restraints (src/workflow/restraints.cpp, `workflow restraints`) | 23 DNA and L-DNA topologies (0.0.16), 24 status 1 and no file on an error or without pairs, D7 `--pairs FILE` |
| WG-26 ... WG-29 (milestone 8 W1-A) | Workflow: the scripts call MDBridge's commands | 26 posre names MDBridge and restrains CH / L-nucleotides, 27 convert's ParmEd advice, 28 amber-restraints runs `workflow restraints --pairs`, nothing to restrain an error, 29 amber-build runs `pdb prep` / `amber cp-lib` / `amber tip4p2005`, `drop_virtual` (0.0.12) |
| WG-25 (milestone 8) | Workflow: the PDB preparation, `mdbridge pdb prep` (W0-C) | a phosphate-only residues keep their atoms (0.0.13), b Rosetta's VRT / XXX removed (0.0.12), c an empty slot named (0.0.12), d other water names, e an HG ion without an element column no hydrogen, f the first alternate location (D5), g "no atoms found" only when there were none, h an unwritable output an error, i CH kept and reported (0.1.3, CH-24) |
| D3, D6, D9 (milestone 7) | Workflow: the refinement steps (D3), the modelling steps (D6, with WG-18), the Amber steps (D9) | D3 `mdbridge dict finish` / `pdb clean` instead of copied helpers, D6 the scripts start MDBridge by its path or from PATH, D9 the Amber physics fixes of 0.0.5 ... 0.0.11 |
| WP-01 ... WP-05 | Workflow: the plan engine | 01 a failing generator fails its own step only, 02 the summary names the MDBridge the scripts start (D3, D6), 03 Windows plan paths with '/', 04 generated files stay in their step directory, 05 plan writes never follow a symbolic link |
| LUA-01 ... LUA-21 | Workflow: the Lua host and its sandbox | 01 time and memory budgets, 02 output without hash order, 03 patterns within the budget, 04 empty tables as the API expects, 05 MDATK's key order (`mdb.dict`), 06 a fixed hash seed, 07 `print` to the log, 08 the raw functions and read-only views, 09 `fortran_float` of NaN named, 10 work in C counted, 11 a deadline, Cancel and a limit per plan, 12 C++ memory counted, 13 no exception across the interpreter, 14 text made safe to show, 15 sorting without the locale or the clock, 16 `pcall` cannot swallow running out of memory, 17 `ctx.existing_path` inside the plan directory only, 18 `mdb.pubchem` as the plan specifies it, 19 two small bugs, 20 a user step's outputs inside the plan, 21 built-in steps read their settings' files anywhere |
| RNA-01 ... RNA-03 | Workflow: RNA sequences and secondary structures | 01 other characters named as typed, 02 chains named A-Z, a-z, 0-9, 03 a residue outside the sequence an error |
| WR-01 ... WR-06 | Workflow: the runner | 01 readers of a step with errors outside the selection not started, 02 a session of their own and no inherited descriptor, 03 the shell's set-up for a desktop launch (0.0.14), 04 conda found off PATH (0.0.13), 05 no script started after a cancel, 06 the Windows message names MDBridge (D12) |
| AM-01 ... AM-06 | Workflow: the Amber steps (01 ... 03, 06); Amber files: the CP library and TIP4P/2005 (04, 05; milestone 8) | 01 relative file names looked up in the plan, 02 NBfix19 cites its own paper (2026), 03 an own CP frcmod warns that NBfix19 reaches O4', 04 a parm10.dat without its five blocks named, 05 a broken TIP4P-Ew box refused with a message, its charges always replaced, 06 NBfix19's paper cited first, its reference in the ParmEd input, docs/NBFIX19.md (0.1.3) |
| MO-01 ... MO-04 | Workflow: the modelling steps | 01 FARFAR2's existing FASTA / secstruct not read at plan time, 02 base pairs and keywords read in ASCII, 03 the planner step refuses what the builder refuses, 04 absolute Windows paths stay absolute |
| RF-01 ... RF-06 | Workflow: the refinement and planning steps | 01 MDBridge's SMILES table, 02 MDBridge's commands named, 03 where STACK records come from, 04 an existing-file step given a directory warns, 05 the L-DNA names (0.1.2), 06 "MDBridge analysis" (owner) |
| GV-01, GV-02 | Workflow: the GROMACS and VMD steps | 01 colours that are not `#rrggbb` drawn grey, 02 chain qualifiers in VMD selections (0.0.10) |
| WC-01 ... WC-05 | Workflow: the commands | 01 the hint names `mdbridge workflow tools`, 02 Ctrl-C stops what runs, 03 `template` and the stamp under one lock (0.1.2), 04 amber-md's topology quoted for the shell (owner), 05 the DISANG file with LF line ends |
| US-01 ... US-05 | Workflow: user step types (milestone 7 W3-D) | 01 one registry of step types per open project, 02 where user steps come from (D8; `[workflow] user_step_dirs`, `[user_steps] dirs`), 03 the *User step types* page, 04 paths outside the project directory (the absolute path of the project file changed), 05 the step log names the user steps |
| WG-33, WG-34 (milestone 8, before v0.1) | Workflow: the version check and cluster mode | 33 amber-build without AMBERHOME and tleap says so, 34 the CP check in cluster mode says where and when the CP files are made |
| WG-35 ... WG-41, LUA-22, WZ-11, RD-B14, PRJ-14 (milestone 9 A2) | MDATK 0.1.4's schema, small generator changes and readers | 35 requirements with alternatives (`schema.ANY`), 36 stage templates' velocities and tempi greyed, 37 GB radii (PBRadii) and `box_shape` / `pbradii` port data, 38 55.4 M, 39 file kinds `dcd` and `state`, 40 the builder's `hydrogens` / `phosphate5` port data, 41 `StepContext.consumers`; LUA-22 `mdb.ANY` and `ctx.consumers` added to API 1; WZ-11 feeding steps' wizards check again; RD-B14 OpenMM's residue numbers past 9999; PRJ-14 MDATK 0.1.2's checks of the analysis parameters (all 0.1.4 but PRJ-14: 0.1.2) |
| MW-01 ... MW-05 (milestone 9 wave R, D15) | RNAdo as the main window, the analysis window its module | 01 `mdbridge gui` and its launcher open RNAdo, `rnado` an alias on the command line, `gui --analysis` the analysis window alone (owner, D5 (a)), 02 one launcher: the desktop entry, AppImage and installer (D15: RNAdo's own launchers and the analysis-window entries removed, also on upgrade), 03 the analysis window as RNAdo's module (*Analysis…*, *Analyse…*, a project of analysis settings only), 04 one project in one process (Save of the plan or of the whole project, the file-watching path kept for other programs, recovery copies), 05 one shell (log, project log, citations, About, questions are RNAdo's; *Open in RNAdo…* gone) |
| PRJ-15 (milestone 9 D3) | The `mdatk_version` MDBridge writes | the lowest MDATK version that has every key the file uses (owner, D3 (a)), a later file's version kept (0.1.2); replaced by PRJ-16 |
| PRJ-16 (milestone 9 D17) | The version stamp: `mdbridge_version` | every file MDBridge stamps records the MDBridge version that wrote it, never `mdatk_version` (owner, D17); MDATK's `mdatk_version` read as an entry about the file, replaced on save; `project show`'s `Written by` row |
| WG-42 ... WG-47, LUA-23 (milestone 9 B1) | The Amber MD stage model, the waiting exit and separately run scripts | 42 the stage options `separate` / `export` / `dry` / `dry_pdb`, dry copies and outputs, 43 the planner's checks (a main stage between separate ones, dry labels, ramps), 44 the waiting exit (exit status 75 or exit 0 + `.waiting`; master script), 45 `MDATK_LOCAL` conda lines of the separate script (comment names MDBridge), 46 waiting steps and `--include-separate` in the runner, `workflow run` and RNAdo, 47 the stage options in project files; LUA-23 `separate` for script headers (all 0.0.10 / 0.0.13 as 0.1.4.1) |
| TERM-01 ... TERM-06 | Terminology: directory, not folder; MDBridge's name | 01 "directory" in every text a person reads (owner, 2026-11-29), 02 `step_dirs` / `dir_tag`, MDATK's names read as aliases, 03 MDBridge's name where MDBridge does the work (owner, before v0.1), 04 the rest of MDBridge's name: the window's default file name, the builder's citation names, messages (owner, before v0.1), 05 the structure builder's empty *Python* is MDBridge's builder (owner, before v0.1), 06 `project show`'s `MDATK format` row, not `Written by` (owner; replaced by PRJ-16) |

## Interface: 3D view and figure preview (src/app/gui, src/app/commands/project_view.cpp, src/render/view.cpp, software_view.cpp)

Milestone 4's interface (owner decision D13) shows an opened project's structure in the 3D view and a
read-only preview of its figure; the interactive layout editor (MDATK's canvas: dragging panels,
rotating the model in the figure, moving the density map) is milestone 5. What it draws is MDATK's:
the reference frame is `Pipeline.structure_preview()` (the first analysed frame of the cleaned files
MDATK left, else the raw files; cpptraj never runs), the 3D scene is the structure panel's 3D layer
of that frame (the project's representations, colours, `visual.rotation`, depth cue toward the panel
surface, glow, ions), and the preview is the GUI canvas' figure (`example_dataset` with that frame,
`build_figure` at `output.video`'s size and dpi scaled to the space available, the watermark
`Example data – layout preview (structure: reference frame)`, panels at 35 % of the example time
axis). Deliberate differences from MDATK's GUI:

- **A 3D view of the reference frame (milestone 4; removed from the window in milestone 5, owner
  decision D4 as amended).** Milestone 4's window had a 3D view (Vulkan, or the software view) above
  the preview. The analysis window of milestone 5 has MDATK's layout instead: the figure canvas takes
  the right side and its structure panel becomes the 3D view (W2-A). Until then `gui --screenshot`
  opens the chosen renderer's view in a window of its own for the renderer check (smoke_test.py
  `--gui`). *Tested:* `ProjectView.*` (tests/cli/test_project_view.cpp), `ViewCamera.*`,
  `SoftwareView.*`, packaging/smoke_test.py `--gui`, `WindowTests::layoutAndShortcuts` (no 3D view).
- **The reference frame loads by itself.** MDATK drew the schematic duplex until "Load real frame"
  was pressed; MDBridge loads the reference frame on a worker thread as soon as a project is opened
  (progress in the status bar), so the preview's structure panel shows the real trace and the
  watermark says so; it loads again when the input files, cleaning or groups change. When the frame
  cannot be loaded (missing or unreadable input files, a bad selection) the preview keeps the
  schematic structure and the reason is shown in the status bar, never in a dialog; the window stays usable. With cleaning on and no
  cleaned files yet, the raw files are shown, as MDATK, with a note in the status bar.
  *Tested:* `ProjectView.CleaningWithoutCleanedFilesShowsTheRawFiles`, `ProjectView.MissingInputsFail`,
  smoke_test.py (`gui runs 5 s and quits (a project without input files)`).
- **Software 3D view.** Without Vulkan the 3D view draws the molecule with the built-in software
  renderer (the structure panel's) on a worker thread, at fast quality while dragging; it shows the
  last image until the next one is ready, so the interface never waits for it. *Tested:*
  `SoftwareView.DrawsTheMoleculeAsTheSoftwareRenderer` (same pixels as the renderer, mouse rotation,
  zoom and reset).
- **Screenshots for checks.** `mdbridge gui PROJECT --screenshot PNG [--preview-screenshot PNG]`
  waits until the structure and the preview are drawn and reports what was shown (renderer,
  `molecule`, pixel `coverage`, the preview's size, load problems) as JSON (MDATK had no such check).

## Interface: the analysis window (milestone 5, AP items; tests/data/gui)

The expected behaviour of MDBridge's analysis window is MDATK v0.0.4.1's GTK window driven by action
scripts (`tests/parity/make_gui_cases.py`, tests/data/README.md "gui") with these fixes applied on
the test side (`tests/parity/improvements_gui.py`); each case keeps MDATK's own result under `mdatk`.
The window itself lands in milestone 5's waves 1 and 2 (docs/specs/m5-plan.md section 6); the C++ GUI
tests (`mdbridge_gui_tests`) replay the cases. *Tested:* the case named after each item, in
`tests/data/gui/<topic>/` (`roundtrip`, `pages`, `ap`, `canvas`).

- **AP-01: no clamping on load.** MDATK's spin boxes and sliders clamp a loaded value to their range,
  so opening and saving rewrote valid settings (`contacts.cutoff` 25 -> 20, `hbonds.angle_cutoff`
  60 -> 90, `energy.cutoff` 60 -> 50, `video.width` 7682 -> 7680, `visual.zoom` 0.01 -> 0.05, a
  rotation of -200 -> -180). MDBridge's fields hold any value of the setting's type; a field the user
  did not change saves its loaded value verbatim (the whole window round-trips losslessly), a value
  typed beyond the range is kept and left to validation, and the wheel zoom multiplies the stored
  zoom (within MDATK's wheel limits 0.05 ... 50). Values the user or the canvas sets keep MDATK's
  storage rounding (rotation, representation size / opacity, map opacity: 3 decimals). *Why:* opening
  a file must not change it. MDATK 0.1.2 keeps loaded values too (report item 001). *Tested:*
  `roundtrip/lossy_values`,
  `ap/ap01_set_out_of_range`, `canvas/wheel_zoom_from_tiny`, every `roundtrip/open_save_*`.
- **AP-02: optional numbers keep every digit.** MDATK showed `inputs.dt_ps` and
  `energy.target_value` with `%g` and saved what it showed (0.0123456789 -> 0.0123457, -1234567.5 ->
  -1234570). MDBridge shows and stores the shortest round-trip text. MDATK 0.1.2 keeps every digit
  too (002). *Tested:*
  `roundtrip/lossy_values`, `ap/ap02_typed_numbers`.
- **AP-03: colour fields keep their text.** MDATK's colour buttons parse with GDK and write
  `#rrggbb`: Matplotlib colours MDATK itself accepts became black (`tab:orange`, `#ff000080`) or were
  rewritten (`gold` -> `#ffd700`). MDBridge keeps the text; its picker writes `#rrggbb`. MDATK 0.1.2
  keeps colours as written too (003). *Tested:* `roundtrip/lossy_values`.
- **AP-04: chart formats as set.** Three check boxes saved `["jpg", "svg"]` as `["svg"]`. MDBridge
  keeps the list (validation flags unknown entries). MDATK 0.1.2 keeps it too and shows the formats
  without a check box as "+ jpg" (004). *Tested:* `roundtrip/lossy_values`.
- **AP-05: unknown drop-down values stay.** A stored value outside a drop-down's list was
  saved as the previous project's choice (`visual.renderer = "vulkan"` -> `"software"`) or as `""`.
  MDBridge keeps it (shown as unknown and flagged); so does MDATK 0.1.2 (005). *Tested:*
  `ap/ap05_unknown_choice`,
  `roundtrip/lossy_values`.
- **AP-06: paths written as the file had them (owner decision D8).** MDATK's window made every path
  absolute on load and saved them so (`topology = "/home/.../system.parm7"`), which broke a project
  directory that is moved or shared. MDBridge writes relative paths relative (to the project's directory);
  *Save as* into another directory rebases them (`data/system.parm7` -> `../data/system.parm7` for a copy
  in `sub/`); absolute and `~` paths stay. The paths it reads are resolved against the project's
  directory as before. MDATK 0.1.2 does the same (006). *Tested:* `roundtrip/relative_paths`, every round
  trip.
- **AP-07: empty slots stay empty.** A 4-slot preset with 2 panels was saved with 4 (two untitled
  `contacts/atom_pairs` series). MDBridge saves the panels there are; a slot becomes a panel when its
  editor is changed (and so do the slots before it, which are positional) or a panel is dragged onto
  it. *Tested:* `ap/ap07_empty_slots`, `canvas/swap_into_empty_slot`, `pages/layout_page`.
- **AP-08: a smaller preset keeps the panels.** equal_4 -> single dropped panels 2 ... 4 at once
  and for good. MDBridge keeps them (rendering warns `layout single has 1 slots; ignoring 5 extra
  panel(s)`, as M4's render does) and a larger preset shows them again. As MDATK 0.1.2 (`gui/app.py`
  `_slot_editor`, `_more_panels_note`), the Layout page lists the panels without a slot below the
  slots, after the note `3 more panels of this project have no slot in this grid: kept (and saved),
  not drawn. A grid with more slots shows them again.`, and each slot has *Remove this panel*: its
  panel is deleted and the panels after it move up one slot (one undo step, `Remove panel 2`; an
  empty slot has nothing to remove). MDBridge lists each slot-less panel (`Panel 4: Residue heatmap
  over time – <title or data label>`) with a *Remove* of its own, where 0.1.2 has one *Remove* for all
  of them: one can keep some. A removal is refused while a slot whose panel would move up has options
  that do not parse (`Panel not removed; fix this first: ...`, as AP-09); the removed slot's own text
  goes with it. *Tested:* `ap/ap08_preset_round_trip`, `roundtrip/open_save_full` (6 panels on 4
  slots: MDATK dropped two), `CanvasTests::removePanelsAndPanelsWithoutSlot`.
- **AP-09: swaps and preset changes with invalid options are refused.** MDATK raised out of the
  signal handler (the swap silently not done, a traceback on the terminal). MDBridge logs `Panels not
  swapped; fix this first: <located message>` (MDATK 0.1.0, c6d8d15) and, for a preset change, `Grid
  preset not changed; fix this first: ...` with the preset put back. *Tested:* `ap/ap09_swap_bad_options`.
- **AP-10: located form errors.** MDATK named Python's errors with the field path (`inputs.stop:
  invalid literal for int() with base 10: 'x'`, `layout: panel options '{bad': Expecting ...`).
  MDBridge names the place as MDATK 0.0.10's `problems.py` does (`Input & cleaning › Frames › Stop:
  'x' is not a whole number`, `... › Target value: 'low' is not a number`, `Layout & panels › Panel 1
  (Structure) › Options: '{bad' is not valid JSON: <json's message>` or `... is not a JSON object`);
  0.1.1 still had the Python texts for numbers, so MDBridge follows its locations and words the
  reasons; MDATK 0.1.2 names the field in words too (010). *Tested:* `ap/ap10_form_errors`,
  `ap/ap09_swap_bad_options`.
- **AP-11: Save as asks about the final name.** MDATK appended `.mdatk.toml` after the overwrite
  question, so an existing `name.mdatk.toml` was replaced unasked. MDBridge asks about the final name
  (MDATK 0.1.0, 172df88). *Tested:* `ap/ap11_save_as_suffix`.
- **AP-12: a start-up load error is shown in the window.** MDATK printed `warning: could not load
  ...` on stderr only. MDBridge also logs `ERROR: Could not open <path>: <reason>` and `These are the
  default settings instead (unsaved).` (MDATK 0.1.0, 13d4fea). *Tested:* `ap/ap12_start_broken`.
- **AP-13: unsaved changes are not lost unasked (owner decision D6).** MDATK's New, Open and closing
  discarded edits. MDBridge asks Save / Discard / Cancel when the project differs from what was last
  loaded or saved. *Tested:* `ap/ap13_unsaved_changes`.
- **AP-14: closing during a job asks and waits.** MDATK's analysis window cancelled its worker on
  close without waiting (a daemon thread), so a render could end in the middle of writing its
  video. MDBridge asks (*Cancel it and close* / Cancel), cancels and waits for the job's own clean-up,
  and asks again after 15 s (*Keep waiting*, *Close anyway*); MDATK 0.1.1's RNAdo question (0.0.11),
  which its analysis window never got (section "jobs and the log", JB-01). *Tested:*
  `JobRunnerTest::closeWaitsForTheJobsCleanUp`, `closeAsksAgainWhenTheJobDoesNotStop`,
  `WindowTests::closingDuringAJob`, `ActionTests::closeDuringRender`.
- **AP-15: table edits are kept when the cell is left by a click.** MDATK 0.0.4.1 dropped text typed
  into a table cell (groups, trajectories, external data, RMSD targets) unless Enter confirmed it.
  MDBridge stores a cell on Enter, on focus loss and before a save (MDATK 0.1.0, 608f322; FW-05).
  *Tested:* `FormsTest::tableCellsCommitOnFocusLossAndEnter`.
- **AP-16: About and Export citations name the run's references too.** MDATK cited the settings'
  resources only; MDBridge adds the run-time references the cached results of the last run record
  (`core::citations::withRunKeys`, CIT-06; as the `citations` command). MDBridge-specific (WN-07,
  WA-09). *Tested:* `WindowTests::citations`, `ActionTests::aboutAndBibtexWithRunKeys`, the
  `citations_*` cases of `cli_parity.py`.
- **AP-17: the recent list keeps the settings file's other keys.** MDATK 0.0.4.1 rewrote
  `settings.toml` with `recent` only, deleting newer MDATK's keys (0.0.14's `cat_proof`). MDBridge
  keeps every other key (MDATK 0.0.14) and writes atomically; a file that is not TOML is kept as
  `settings.toml.unreadable` and one that cannot be read is not written (MDATK 0.1.2; PRJ-12).
  *Tested:* `ap/ap17_recent_keeps_settings`, `ProjectIo.UnreadableSettingsFileIsKept`.
- **AP-18: dialog details in full.** MDATK cut message details at 3 000 characters (a long list of
  problems or a traceback lost its end), its texts could not be selected and the still preview was
  scaled to a fixed 1 200 px. MDBridge shows the whole text, selectable and scrollable (MDATK 0.1.0,
  `dialogtext.py`), keeps it in the log, and fits the still to the screen (WA-07). *Tested:* the
  recorded dialogs (`detail` uncut), `ActionTests::resultDialogScreenshots`.
- **AP-19: MDBridge's choices offered.** MDATK offered choices MDBridge does not have (base-pair
  engine `barnaba`, renderer `vtk`, every Matplotlib chart style). The drop-downs offer MDBridge's
  (the built-in base-pair engine; renderers `auto`, `software`, `vulkan`, RN-20; chart styles `mdatk`
  and `default`, D5 of milestone 4); a stored value outside them is kept (AP-05). *Tested:*
  `FormsTest::unknownChoicesAreKeptAndShown`, `PagesTest::chartStylesAreMdbridgesAndTypedNamesStay`
  (FW-03, PG-03, GP-05).
- **AP-20: nothing is drawn on the interface thread.** MDATK built and drew the figure in GTK's main
  loop and rebuilt it for every wheel notch. MDBridge draws on a worker; a rotation, zoom or map
  move redraws the structure panel only and the full figure follows debounced (LE-01, LE-02).
  *Tested:* `CanvasTests::rotationRedrawsOnlyTheStructure`, `canvas/wheel_zoom`.

AP-14, AP-15, AP-16, AP-19 and AP-20 leave no trace in the recorded files and messages: their
packages' Qt tests above cover them.

The window's saves of a file a later MDATK wrote follow the edit model (PRJ-09, ED-07): its
comments stay; and a step-log marker pasted into the notes starts no log (PRJ-10, MDATK 0.1.1's
`_log_start`). improvements_gui.py applies both to MDATK's saves, so `roundtrip/open_save_mdatk_0_1_1`
expects the file back as it was (only `saved` new, and the stamp `mdbridge_version` in place of
`mdatk_version`: PRJ-16).

## Interface: the window shell (src/app/gui/main_window.cpp, gui/dialogs, gui/pages/page_registry.cpp; milestone 5 W1-A)

MDATK v0.0.4.1's window (`gui/app.py`): header with *Open project* and its drop-down (recent
projects from the shared `settings.toml`, D16; *Demo project…*; *Browse…*), *Save*, *Save as…*,
the *Workflow* menu and the main menu (*New project (defaults)*, *Create demo system…*, *Project
log…*, *Export citations (BibTeX)…*, *About and citations*); six page buttons; the 520 px side bar
with the page title and the page; the figure canvas on the right; the log (*Log (pipeline and
cpptraj output)*); the action bar (*Render*, *Cancel*, progress `Idle`, *Open output directory*, *Open
video*); MDATK's texts for the log lines (`Opened project …`, `Saved project …`, `New project with
default settings (unsaved).`, `Loaded the settings of the run logged in …`, `Demo system ready: …`,
`Wrote N references to …`), the dialogs (`Could not open …`, `Some settings are invalid`, `The
project has no file yet`, `Nothing to cite yet`, the project log's `time  step  [status]  title`
lines) and the suggested file names (`<project_name or MDATK>.mdatk.toml`,
`<project_name>_citations.bib`). Deliberate differences:

- **WN-01: layout (D4).** No separate 3D view (above). The canvas is MDATK's layout editor (LE-01 ..
  LE-10 below); it redraws 120 ms after a change (MDATK's debounce) and with *Refresh* (F5).
  *Load real frame* is gone (the reference frame loads by itself). Qt's Fusion style in the system's light or dark scheme
  (D3). *Tested:* `WindowTests::layoutAndShortcuts`, `pagesAndSections`, `screenshots`.
- **WN-02: shortcuts (D11).** MDATK's Ctrl+O, Ctrl+S, Ctrl+Shift+S, Ctrl+R (Ctrl+P, Ctrl+Shift+W
  reserved for the planner and wizard) plus Ctrl+N, Ctrl+W (*Close project*), Ctrl+Q, Ctrl+Z /
  Ctrl+Shift+Z (Ctrl+Y) undo / redo of the edit model (D5; also header buttons), Ctrl+L (fold the
  log, as RNAdo), F5 and Ctrl+1 ... Ctrl+6 for the pages. *Tested:* `layoutAndShortcuts`,
  `undoRedo`.
- **WN-03: the modified marker and the questions (AP-13, D6).** The title is `<file or "unsaved
  project">[*] - MDBridge` with Qt's modified marker. New, Open (also a recent entry, a drop and the
  demo's project), *Close project* and closing the window ask Save / Discard / Cancel when the
  project is modified; text typed into a field but not committed counts (it is committed first, as
  before every save). Save with a file another program changed since it was read asks before
  replacing it. *Tested:* `ap/ap13_unsaved_changes`, `WindowTests::newProjectAsks`, `closeProject`,
  `closingAsks`, `externalChange`.
- **WN-04: recovery copies (D6).** Every 2 minutes a modified project is copied (core::writeRecovery,
  `<config>/mdbridge/recovery`); the project file is never written without Save. A copy is removed
  when the project is saved or its changes discarded, and offered at the next start (*Recover*,
  *Discard the copy*, *Not now*). Copies written in the last 150 s are not offered: they may belong to
  another MDBridge window that is still open. *Tested:* `WindowTests::recoveryCopies`.
- **WN-05: another program changed the file (MDATK 0.1.1's co-editing notice; its merge since
  milestone 7, RN-05).** A file watcher (and each activation of the window) notices a change on
  disk. A plan RNAdo saved is taken over; analysis settings another program saved are reloaded
  without unsaved changes here, else a bar offers *Reload them* (asking first) or *Keep mine*; a
  file whose settings did not change (a comment, a step log a run appended) says nothing; a file
  deleted or moved keeps the old bar. *Tested:* `externalChange`, `RnadoTests::aSecondProgramOnTheSameFile`.
  As RNAdo's module (milestone 9 wave R, MW-04) the window watches no file: RNAdo does, for both.
- **WN-06: Close project (MDATK 0.0.13)** returns to the default settings tied to no file (`Closed
  <name>: default settings (unsaved).`). *Tested:* `closeProject`.
- **WN-07: citations (AP-16).** *About and citations* shows MDBridge's version, licences and the
  citation text of the settings followed by the run-time references of the cached results
  (`citationText`), with *Copy citations*, *Export BibTeX…* and *Graphics…*; *Citations…* shows the
  same text with *Copy*, *Copy as JSON* (the `citations --json` form) and *Export BibTeX…*. The texts
  are selectable (MDATK 0.1.0). *Tested:* `WindowTests::citations`, `aboutAndGraphics`.
- **WN-08: the RNAdo menu (D2 until milestone 7; D7 and wave-3 decision 4 since).** MDATK 0.0.4.1's
  *Workflow* menu (Project Planner, Script wizard, PDB clean-up, Structure builder in the analysis
  window) became MDATK 0.0.11's *RNAdo* menu: *Open in RNAdo…* (Ctrl+P), *Script wizard / PDB
  clean-up / Structure builder: open in RNAdo…* (Ctrl+Shift+W for the wizard), which start the RNAdo
  program on the project file (RN-06), and *Use the plan's files as inputs* (RN-07). The analysis
  window no longer opens the planner, the wizard or the tool windows (owner decision 4: "Move it to
  RNAdo only"); they are in RNAdo (RN-01, TW-01). Milestones 5 and 6 had the planner and the wizard
  as disabled shells. (Cancel is enabled while a job runs; the demo runs as a job; *Render*, *Open
  output directory* and *Open video* are the window's actions, WA-xx.) *Tested:* `workflowShells`,
  `layoutAndShortcuts`, `demoProject`, `closingDuringAJob`. **Milestone 9 wave R (MW-05):** the *RNAdo*
  menu went with *Open in RNAdo…*: RNAdo is the main window and opens this one; *Use the plan's files
  as inputs* is in the main menu (and on the Input page).
- **WN-09: what the start says (AP-12).** As MDATK 0.1.0: the window logs the error (the log
  unfolded) and names it in the status bar, besides MDATK's stderr line; no dialog. Warnings of the
  file read at the start (unknown keys, D9) go to stderr as MDATK's do (its log handler is attached
  after the file is read); later opens log them. A start without a project, or with one that loads,
  adds nothing to the log and nothing to the recent list (MDATK's start). *Tested:*
  `ap/ap12_start_broken`, `WindowTests::startWithBrokenFile`, `roundtrip/open_save_datetimes`.
- **WN-10: drawing warnings in the log.** MDATK logs a warning of each redraw after an edit (`WARNING:
  layout single has 1 slots; ...`). MDBridge's preview draws on a worker thread; its warnings are
  logged when they differ from the last drawing's, never for the project as opened (MDATK draws it
  before its log handler is there), and the render's warn-once memory starts afresh with each
  project shown. *Tested:* `pages/structure_page` (`Centre on` warning), `roundtrip/open_save_full`
  (no warning for the 6 panels on 4 slots of the file as opened).
- **WN-11: every page fits the 520 px side bar.** MDATK v0.0.4.1's pages hold rows that are wider
  than its side bar at GTK's default theme (several widgets side by side, long check-button texts,
  tables): the content is cut off on the right. MDBridge follows MDATK 0.1.1, whose rows are flow
  rows (`widgets.flow_row`, the groups move onto a further line) and whose test checks that no page
  scrolls sideways: a form row of several widgets and a row of buttons wrap onto further lines
  (`forms::FlowLayout`; a list editor's Add / Remove / move / Browse buttons too), a check box's
  long text wraps, the rotation sliders and their angle line shrink and wrap, and a list editor
  sizes its columns to the table's width (each its content's
  width while all fit, else the widest shrink alike with their cells' text elided but never below
  their column label's width, so no label is clipped; it scrolls sideways only when even the
  header's minimum widths do not fit). *Tested:* `mdbridge_gui_window_tests`
  `pagesFitTheSideBar` (with every section open, no widget of any page reaches past its viewport,
  no table scrolls sideways and no column label is clipped) with the GUI tests' font pinned to the bundled IBM Plex Serif 9 pt (the
  application's font, FONT-01; with DejaVu Sans, the only font of the Linux CI, the list editors'
  button rows had made the Input page 3 px too wide); no button or label of a page or of the header,
  page bar and action bar is smaller than its minimum size (no text cut off). The same test runs at
  150 % and 200 % (`gui.window.scale150` / `scale200`: Qt's `QT_SCALE_FACTOR`, the device pixel
  ratio checked), and screenshots of all six pages are taken at each scale (`window-<page>.png`,
  `-150`, `-200`; CI artifacts).
- **WN-12: paths shown with the platform's separators.** MDBridge stores a path in one generic form
  with `/` (the Windows path rules, "Project files") and std::filesystem joins a name to a directory
  with `\`, so on Windows the interface showed `C:/Users/me/out\video.mp4`, and `/` forms elsewhere,
  where Windows users read `\`. On Windows every path in interface text is shown with `\`
  throughout: the window title, the recent list (text and tooltips), the external-change notice,
  log lines (the window's and the pipeline's own messages as the log view shows them), questions and
  result / error dialogs, *Open output directory* / *Open video*, the status bar, the problems list,
  badges' and fields' problem tooltips. One helper does it (`gui::displayPath` for a path,
  `gui::displayPathsIn` for a message: each absolute Windows path in it, a drive letter or a UNC /
  device prefix, up to the next white space, quote or `:`; the home, temporary, project, output and
  cache directories as a whole, so spaces in them are kept inside the path). Storage is unchanged:
  project files, settings, parameter logs, the cache, the file watcher, the URLs handed to the
  desktop and the stderr line of a failed start (MDATK's) keep their forms; the command line prints
  what it printed. On Linux the helpers return their input. MDATK has no such rule (its
  Windows build shows Python's mixed forms). *Tested:* `WindowTests::pathsShownNatively` (the Windows
  rules on every platform: mixed joins, paths before `:`, quoted paths, UNC and device paths, roots
  with spaces, text without paths unchanged; the log view's transform; the window's title, log and
  status bar), the window and action tests' `shown()` helpers (`gui::displayPath`: native on the
  Windows CI, unchanged on Linux), `cli_parity.py --mdbridge` (298 of 298: the command line's output
  unchanged).
- **WN-13: keyboard and screen-reader access (owner decision D10).** MDATK names its icon buttons;
  its canvas (`gui/canvas.py`, also in 0.1.1) has no keyboard use at all. MDBridge:
  every control takes the keyboard focus with Tab (the header's tool buttons too, which a Qt tool
  bar leaves out; the page buttons are one group, entered with Tab, moved in with the arrow keys and
  shown with Space; Ctrl+1 ... Ctrl+6 as before), Tab goes round the window in its visual order
  (header, page bar, page, canvas, log, action bar) and through a page section by section (the
  Layout page's slot editors, rebuilt with each preset, are put back in their place in the order;
  multi-line texts pass Tab on), every focusable widget has an accessible name (the field's label;
  a spin box's or editable combo's text part too; a page's scroll area the page's title; the canvas
  "Figure canvas" with a description of its mouse and keys), Esc closes the dialogs, and the canvas
  shows the focus with the style's focus frame. **Keyboard on the canvas (addition; MDATK's canvas
  has no keyboard use):** with the canvas focused, the arrow keys turn the structure as a 10-pixel
  drag would (5°; Shift: 1°), + and - zoom it as a wheel notch; a burst of keys (at most 500 ms
  apart) is one undo step (*Rotate structure* / *Zoom the structure*, as LE-10); Esc still cancels a
  drag. Panel swaps and slot edits keep their keyboard path through the Layout & panels page (Ctrl+5).
  *Tested:* `WindowTests::everyFocusableWidgetIsNamed` (every page with all sections open and the
  window's bars: no focusable widget without an accessible name), `everyControlTakesTheKeyboardFocus`
  (no button, field, list, slider or canvas without Tab focus; the round through the window; the
  page-button group), `tabOrderVisitsEveryField` (each page: Tab from its first field reaches every
  field editor, sections in order, never caught), `escapeClosesDialogs`, `layoutAndShortcuts` (D11),
  `CanvasTests::keyboardRotatesAndZooms` (the angles of the same mouse path, the zoom, one undo step
  per burst); `gui.window.scale150` / `scale200` repeat the naming and Tab tests at 150 % and 200 %.
- **WN-14: where the settings are (owner decision D16).** Linux: the recent list in MDATK's shared
  `$XDG_CONFIG_HOME/mdatk/settings.toml` (else `~/.config/mdatk`; its other keys kept, AP-17),
  MDBridge's own settings and the recovery copies in `$XDG_CONFIG_HOME/mdbridge` (`recovery/`);
  nothing else goes into MDATK's directory. Windows: both in `%APPDATA%\MDBridge` (without APPDATA,
  `%USERPROFILE%\AppData\Roaming\MDBridge`); MDATK's Windows build keeps its own file in
  `%USERPROFILE%\.config\mdatk`, which is not shared. MDBridge uses no Qt settings (no registry
  entries). *Tested:* `ProjectIo.ConfigFolders` (core, both platforms' rules),
  `WindowTests::settingsLocations` (opening a project writes the recent list there, a recovery copy
  goes to `<own directory>/recovery`, saving removes it).

## Interface: the edit model (src/core/project_document.cpp, problems.cpp; milestone 5 W0-B)

MDATK's GUI binds its widgets straight to the `Project` dataclasses (gui/widgets.py `Binder`) and
saves whatever the widgets hold. MDBridge's GUI binds to `core::ProjectDocument` by field path
(`analyses.contacts.cutoff`, `layout.panels.2.options`), a Qt-free model tested on every compiler.
Its deliberate differences from MDATK v0.0.4.1:

- **ED-01: lossless fields** (milestone 5 AP-01 .. AP-05; MDATK 0.1.1 had the same bugs, 0.1.2 fixed
  them: report items 001-005). MDATK's
  spin buttons clamped loaded values to their ranges (`contacts.cutoff` 25 saved as 20, `visual.zoom`
  0.01 as 0.05), optional numbers went through `%g` (`inputs.dt_ps` 0.0123456789 saved as 0.0123457),
  colour buttons rewrote colours (`tab:orange` and `#ff000080` saved as `#000000`, `gold` as
  `#ffd700`), chart formats were three check boxes (`["jpg", "svg"]` saved as `["svg"]`) and combos
  replaced values not in their lists. The document holds exactly what was read: no value is clamped,
  rounded or replaced; numbers show as the project writer writes them (shortest round trip), colours
  and choices are text, lists stay lists; giving a field the text it shows changes nothing, so a field
  the user does not edit is saved back as read. Ranges are the checks' business (ED-03). *Tested:*
  test_project_document.cpp `EveryFieldGivenItsOwnTextChangesNothing` (every field of every fixture
  project and MDATK 0.1.1 file: no change, no undo step), `ValuesMdatksWidgetsRewroteAreKept` (the
  values above, saved byte for byte).
- **ED-02: paths as written; Save As rebases them** (AP-06, owner decision D8). MDATK's GUI wrote
  every path absolute on save (`topology = "demo.parm7"` became `/home/.../demo/demo.parm7`), so a
  moved or shared project directory broke after one save. The document keeps paths as the file has them
  (relative to the project's directory, `~`, absolute) and gives the resolved project (what
  `loadProject` reads) to runs; Save As to another directory rewrites the relative paths (the ones
  `resolvePaths` resolves, planner files and path settings included) so that they still name the same
  files (`inputs/a.parm7` saved from /p into /q is `../p/inputs/a.parm7`; another Windows drive: the
  absolute path); the undo steps are rebased too. *Tested:* `PathsStayAsWritten`,
  `SaveAsRebasesRelativePaths`, `RelativePath`.
- **ED-03: located problems** (AP-10; the presentation of MDATK 0.0.10, `mdatk/problems.py` and
  `config.py` `problems()` of 0.1.1). Every line of `validate()` (which stays MDATK v0.0.4.1's
  blocking rules with MDBridge's fixes, owner decision D7) is also a `Problem` with its field path,
  page and location ("Analyses › Hydrogen bonds › Group A"), in 0.1.1's words where 0.1.1 has the same
  check (`unknown residue group 'X' (defined: Aptamer, Target); did you mean ...?` for v0.0.4.1's
  `contacts: unknown residue group 'X'.`; "Residue group names must be unique: 'A' is also the name of
  group 1."); the command line keeps printing `validate()`'s lines. Field and location are 0.1.1's
  for every problem both have. *Tested:* `ProblemsOfEveryValidateCaseAreLocated` (every
  validate_cases.json input: one problem per validate() line, each on an existing field; against
  MDATK 0.1.1's `problems()` of the same inputs, data/edit-model, tests/parity/make_edit_model_cases.py),
  `DescribeAsMdatkLatest` (describe() of 64 fields), `DocumentProblemsUseResolvedPaths`.
- **ED-04: form errors in words** (AP-10). MDATK showed Python's texts (`inputs.stop: invalid literal
  for int() with base 10: 'x'`, `panel options '{bad': Expecting property name ...`). A field given text
  it cannot hold is refused with a located message and keeps its value: "Input & cleaning › Frames ›
  Stop: 'x' is not a whole number", "'4,5' is not a number", "'maybe' is not true or false", "Options:
  not valid JSON: ...", "options must be a JSON object"; values of the wrong type set by path give the
  project file's messages ("expected a number, got 'far'"). *Tested:* `TextOfFields`, `GetAndSetByPath`.
- **ED-05: undo, redo and a modified flag** (owner decisions D5, D6; AP-13). MDATK has neither. Every
  edit and canvas action is one undo step holding a snapshot of the whole project (a drag is one step:
  `beginGroup` / `endGroup`, `cancelGroup` restores the state before it), at most 200 steps, not saved.
  The project counts as modified while it differs from the last opened or saved state (undoing back to
  it clears the flag). *Tested:* `UndoAndRedo`, `GroupsAreOneStep`, `UndoKeepsAtMostTheLimit`,
  `EditAndListeners`, `ListItems`.
- **ED-06: renaming a residue group renames its uses** (MDATK 0.0.10; follows 0.1.1's
  `Project.rename_group`, `group_references`, `selections.rename_group_tokens`). In v0.0.4.1 a renamed
  group left every analysis, selection, panel and chart that used the old name pointing at nothing.
  Fields holding a group name (analysis groups, representation groups, groups shown), selections that
  are the name or a list of group names, analysis instances in data keys
  (`contacts@Aptamer+Target/atom_pairs`) and `group:<name>` tokens in any other text (planner settings
  and panel options included) follow the rename; `group:<name>er`, other groups and the notes stay; the
  changed fields are returned (as field paths; 0.1.1 writes `groups[1].selection`). Keys MDBridge keeps
  without knowing them (PRJ-09) are written back unchanged, also by a rename. *Tested:*
  `RenameGroupAsMdatkLatest` (14 rename and 5 reference cases: the changed fields, errors and resulting
  project are 0.1.1's), `RenameGroupIsOneStep`.
- **ED-07: a later MDATK's file keeps its comments** (owner decision D9, with PRJ-09). MDBridge writes
  v0.0.4.1's comments, so saving a file of MDATK 0.1.1 replaced 0.1.1's comments (`# RNAdo's plan and
  script wizard`, the options of step types 0.0.4.1 lacks) with older or no ones. For a file a later
  program wrote (`core::writtenByLaterProgram`: an `mdatk_version` later than 0.0.4.1, or, since PRJ-16, an
  `mdbridge_version` later than this MDBridge's), each entry the file had keeps the comment
  above it in the file; entries it did not have get MDBridge's (the stamp `mdbridge_version`, which
  replaces the file's `mdatk_version`, PRJ-16; a recovery copy says `recovery_comments = true`, since its own
  stamp is this MDBridge's). Such a file comes back byte for byte but for its stamp;
  the only exception is the blank line MDATK's log move leaves at the end of a project file, which
  MDATK's own next save drops too (golden/split.resaved.mdatk.toml). *Tested:*
  `EveryMdatkProjectRoundTripsByteForByte` (all 18 project files MDATK 0.0.4.1 and 0.1.1 wrote, open ->
  save without an edit: byte for byte but for the stamp, step logs and log files untouched, the resolved project equal to
  `loadProject`'s), `LaterMdatkCommentsAreKept` (an edit changes its line only; recovery copies keep
  them), `HandMadeProjectsKeepTheirValues`.
- **ED-08: recovery copies and external changes** (owner decision D6; MDATK 0.0.11 notices other
  programs' saves). The document can write a recovery copy (a project file with `recovery_of` and
  `recovery_folder` entries, written atomically into `<mdbridge config>/recovery/`; the project file is
  never written without Save), list the copies and reopen one (modified, at its original path, paths
  rebased when its directory differs). `changedOnDisk()` tells whether the project file's settings changed
  since it was opened or saved (a step log appended by a run is no change). *Tested:* `RecoveryCopies`,
  `ChangedOnDisk`.

## Interface: the field widgets (src/app/gui/forms; milestone 5 W0-C)

MDATK's pages are GTK widgets read and written by its `Binder` (gui/widgets.py) when the project is
loaded and collected. MDBridge's field widgets are bound to `core::ProjectDocument` by field path:
each shows the document's value, again after every change (undo, redo, open) without making an edit,
and stores what the user enters as one undo step (text when editing finishes: Enter, leaving the
field, or `FormContext::commitPendingEdits()` before a save; a pick at once). The editor is named
after its field path. Deliberate differences from MDATK v0.0.4.1:

- **FW-01: no clamping, ranges as hints** (AP-01; MDATK 0.1.1 still clamped, 0.1.2 keeps loaded values).
  MDATK's spin buttons
  rewrote loaded values to their ranges (`contacts.cutoff` 25 saved as 20, `video.width` 7682 as
  7680). A number field holds any text of the field's type; MDATK's spin range is shown in the tooltip
  ("Usual range: 0.5 to 20 (other values are kept)") and a value outside it is flagged as a warning,
  never changed; the arrows step by MDATK's step, rounded to its digits (4.5 + 0.1 is 4.6), and stop at
  the range's ends but never move a value that is already outside into it. Range errors of
  `validate()` flag the field as errors. *Tested:* test_forms.cpp `numbersAreNeverClamped`,
  `numberArrowsStepWithinTheRangeHint`.
- **FW-02: every digit and every colour kept** (AP-02, AP-03; not fixed in 0.1.1, fixed the same way in
  0.1.2). Optional numbers
  show the project writer's shortest round-trip text (MDATK's `%g` saved `dt_ps` 0.0123456789 as
  0.0123457). Colour fields are text with a swatch and a picker (MDATK: a GTK colour button that wrote
  `tab:orange` and `#ff000080` as `#000000`, `gold` as `#ffd700`): any text is kept as typed, the
  swatch shows what Matplotlib's grammar (RN-12) reads, text it cannot read is flagged with its
  message (`Invalid RGBA argument: 'x'`); only a colour picked in the dialog is written `#rrggbb`.
  *Tested:* `optionalNumbersKeepEveryDigit`, `coloursAreKeptAsTyped`.
- **FW-03: lists and unknown choices kept** (AP-04, AP-05). A list field keeps every entry
  (`formats = ["jpg", "svg"]`; a page's check boxes come with W1-C). A fixed combo shows a value it
  does not offer as `<value> (unknown)`, flags it (with `validate()`'s message where it has one, else
  as a warning) and never replaces it, also not by the previous project's choice; picking an item
  stores the item's project value (the item data). Free-text combos (group names, palettes, codecs)
  keep the text as typed: no completion and no case-insensitive swap for an item. Base-pair engine and
  renderer offer MDBridge's choices (AP-19, RN-20). *Tested:* `chartFormatsAreKeptAsAList`,
  `unknownChoicesAreKeptAndShown`, `checkBoxesAndEditableCombos`.
- **FW-04: form errors and problems on the field** (AP-10; flags as MDATK 0.1.1's `set_flag`, colours
  of its `FLAG_COLORS`). Text a field cannot hold is refused with its located message (`Input &
  cleaning › Frames › Stop: 'x' is not a whole number`), stays shown and flagged (tinted, an icon at the
  end of line edits, the message as tooltip and accessible description above the field's hint); the
  document keeps its value; Esc shows the stored value again. The document's problems flag their
  fields (recomputed once per change for all widgets) and tint list cells. *Tested:*
  `formErrorsAreLocatedAndKeepTheValue`, `documentProblemsFlagTheirField`.
- **FW-05: table cells commit on focus loss** (AP-15; adopts MDATK 0.1.0 608f322
  `keep_edit_on_leave`). MDATK 0.0.4.1 dropped text typed into a table cell (groups, trajectories,
  external data, RMSD targets) when the cell was left by a click. A cell is stored on Enter, when it
  loses the focus (a click elsewhere, on a button of the editor) and before a save. Rows are the
  document's items: added (with MDATK's defaults for the row), removed and moved as one undo step each,
  a Browse… of several files as one step; rows without a name or selection are kept (MDATK dropped
  them on collect) and flagged by the checks. *Tested:* `tableCellsCommitOnFocusLossAndEnter`,
  `listEditorRowsAndUndo`, `pathFieldsBrowseWithMdatksFilters`.
- **FW-06: load and save without an edit is the identity.** A form of every field of each of the 20
  fixture projects (MDATK 0.0.4.1 and 0.1.1 files, hand-written ones), every field given Enter without
  typing, saves the file back byte for byte with no undo step (MDATK: `test_widgets_roundtrip_project`
  checks the demo only, and its widgets rewrote values, AP-01 .. AP-05). Only text the user types is
  stored; a multi-line field shows a lone carriage return as a line break but writes it back unchanged
  unless the text is edited. *Tested:* `everyFieldOfEveryFixtureSavesBackByteForByte`.
- **FW-07: the mouse wheel and the keyboard** (MDATK 0.0.4 `test_value_widgets_ignore_the_mouse_wheel`,
  owner decision D10). Spin boxes, combos and sliders ignore the wheel unless they have the keyboard
  focus (MDATK ignored it always) and no longer take the focus from it; every editor and button is
  reachable with Tab and has an accessible name. File dialogs are the platform's (D3) with MDATK's
  filters, each pattern also in lower and upper case (MDATK's match ignores case; Qt's dialogs do not on
  Linux). *Tested:* `valueWidgetsIgnoreTheMouseWheel`, `everyEditorIsNamedAndReachable`.
- **FW-08: files picked inside the project directory are stored relative** (owner decision, in the spirit
  of D8; MDATK 0.0.4.1 and 0.1.1 store the dialog's absolute path). A file or directory chosen with
  *Browse…* (path fields and the list editors' Browse) that lies inside the directory of the project's
  file, the directory itself included, is stored relative to it as a user would write it, with `/`
  separators on every platform (`inputs/system.parm7`, `.`; `./~x.nc` for a name starting with `~`,
  which would read as the home directory); a pick outside the directory (a parent or a sibling directory,
  another drive or share on Windows) or in a project not saved yet stays absolute, with the platform's
  separators. So a project directory that is moved or shared keeps working (AP-06), and Save as rebases
  these paths like typed ones. The test is lexical: a pick through a symbolic link stays absolute; on
  Windows letter case is ignored (ASCII letters; `relativePath` compares components as `ntpath.relpath`
  does, which also makes Save as rebase `C:\Work\Proj` paths against `c:\work\proj` to the short form). *Tested:* `pickedPathsInsideTheProjectAreRelative`
  (mdbridge_gui_forms_tests): the decision, path fields, lists of files and of records, resolution and
  the saved file.

## Interface: problems as you type (src/app/gui/problems, gui/forms/form_context.cpp; milestone 5 W1-D)

MDATK v0.0.4.1 checks the settings only when a job starts and shows `validate()`'s lines in a message
box. MDBridge shows them while the project is edited, with MDATK 0.0.10's presentation as MDATK 0.1.1
has it (`gui/problemview.py`, `schedule_check` / `check_problems` of `gui/app.py`); what is an error
stays `validate()`'s, v0.0.4.1's blocking rules with MDBridge's fixes (owner decision D7: 0.0.10's
"only what is about to run can block it" waits for the post-parity phase, as it changes CLI output).

- **PV-01: checked as you type** (follows MDATK 0.1.1). The problems are those of the project as the
  fields show it: text typed into a field and not yet stored is checked too (on a copy; the document
  is not edited), and text the field cannot take is a located error at the field (`Input & cleaning ›
  Frames › Stop: 'abc' is not a whole number`), as 0.1.1's `store_fields` errors. Typing schedules one
  check 400 ms (0.1.1's `CHECK_DELAY_MS`) after the last key; Esc schedules one for the value shown
  again. A change of the document (a stored field, undo, a row added) is checked at once, once for all
  widgets; the changes of an undo group (a canvas drag, one per mouse move) are not checked one by
  one: the last check stands until the drag pauses for 400 ms. *Tested:* test_problems.cpp
  `typedTextIsCheckedOncePerBurst`, `escapeDropsTheTypedProblem`, `aDragIsCheckedWhenItPauses`.
- **PV-02: page badges and the problems list** (0.0.10 / 0.1.1). Each page button can carry a
  `ProblemBadge`: the number of the page's problems (`Problem::page()`; "99+" from 100), red when one
  is an error, amber (0.1.1's `#c64600`) for warnings only, hidden at none, with 0.1.1's summary as
  tooltip (`• Frames › Stop: …`, six lines and "… and n more"). The `ProblemsPanel` lists every problem
  with the level's icon, its location in 0.1.1's words (`Residue groups › Group 2 (Target) ›
  Residues`; "Project" for none) and its message, and a click (or Enter) on a row shows the field: the
  window shows the field's page and calls its `revealField`, which can use `revealFieldIn` (the field
  widget or list cell of the path, else of its nearest parent, scrolled into view and focused without
  selecting a line edit's text, as 0.1.1's `grab_focus_without_selecting`); a click on a badged page
  cycles through its problems (`nextOnPage`, 0.1.1's `_on_page_button_release`). 0.1.1 shows the list
  in a popover behind a header button; MDBridge gives it as a panel the window places (W1-A).
  *Tested:* `everyValidateProblemLandsOnItsField` (every problem of the 120 cases of
  `validate_cases.json` is listed with `describeField`'s location, and each error has a field widget
  or list cell of exactly its path in a form built from the field factory, on its page, and the jump
  focuses it), `badgesCountEachPage`, `clickingARowJumpsToTheField`, `summariesAndCounts`.
- **PV-03: the field widgets' own problems are listed** (not in 0.1.1, whose spin buttons clamp
  and whose colour buttons cannot hold a wrong colour). What a field widget flags by itself and the
  checks do not report (a value outside MDATK's spin range, FW-01; a choice the combo does not offer,
  FW-03; a colour Matplotlib cannot read, FW-02, an error at render time) is listed and counted by the
  badges at its field, at the widget's level (the range hint and unknown choices as warnings), where
  the field has no other problem; the range hint follows typed text, and each goes away with the value
  or the widget.
  *Tested:* `rangeHintWarningsAreListed`.

## Interface: the Structure view and Outputs pages (src/app/gui/pages; milestone 5 W1-C)

The two pages keep MDATK v0.0.4.1's sections, field order, labels and hints (`gui/app.py`
`_tab_visual`, `_representation_frame`, `_density_frame`, `_tab_outputs`; 0.1.1's are the same) as
folding sections (`section:structure.orientation` ...). Deliberate differences:

- **PG-01: the rotation sliders keep what they do not change** (AP-01). MDATK's three sliders
  (-180 ... 180, step 0.5) stored all three angles from the sliders, so a stored -200 became -180
  as soon as another axis moved. MDBridge's sliders work in thousandths of a degree (MDATK's
  3-decimal storage rounding), store only the axis moved, and show a stored angle beyond the range
  at the slider's end with its value text, the angle label (`format_angles`) and a warning flag
  saying it is kept. A slider drag is one undo step ("Rotate structure", as the canvas's drag).
  *Tested:* test_pages.cpp `rotationSlidersAndAngleLabel`, the case `pages/structure_page`.
- **PG-02: chart formats as check boxes for every format** (AP-04 on the page; completes FW-03).
  MDATK offered PNG / SVG / PDF and saved the ticked ones (`["jpg", "svg"]` -> `["svg"]`, none ->
  `["png"]`). MDBridge offers every format the charts write (RN-11: PNG, SVG, PDF, JPG, TIF, EPS,
  PS); entries the list has beyond them (`jpeg`, `tiff`, `.PDF` counts as PDF, `bogus`) keep a box of
  their own, unsupported ones named `(not supported)` and flagged with the charts' message.
  Ticking appends, unticking removes; the order and every other entry stay; no box ticked is stored
  as `[]` (the charts then write PNG, MDATK's fallback). *Tested:* `chartFormatsKeepEveryEntry`, the
  case `pages/outputs_page`.
- **PG-03: MDBridge's chart styles offered** (AP-19, owner decision D5 of milestone 4). MDATK
  listed `mdatk` and every Matplotlib style; the drop-down offers `mdatk` and `default`, and any
  typed name is kept (the charts warn and use MDATK's look). *Tested:*
  `chartStylesAreMdbridgesAndTypedNamesStay`.
- **PG-04: density fit buttons** (owner decision D2). *Global search* and *Refine* were shown
  disabled with "(comes with milestone 6)" in their tooltips until milestone 6 W3-A made them run the
  fit (section "the density fit in the window", WF-01 ... WF-03); *Centre on model* needs the
  reference frame on the canvas and is enabled by the window when it has it; *Clear* and the map-mode
  toggle work. Choosing another map file forgets the placement of the previous map as MDATK does,
  in the same undo step as the new name. *Tested:* `densityButtonsAndStatus`,
  `anotherMapForgetsThePlacementInOneStep`.
- **PG-05: texts that do not fit the side bar.** Qt's check boxes do not wrap: the parameter-log
  check box reads "Write MDATK_params_log.toml" with the rest of MDATK's text as a hint below it; the
  renderer's hint names the Vulkan renderer instead of VTK (AP-19, RN-20). *Tested:* the page
  screenshots (`screenshots`, CI artifacts).
- **PG-06: a focused field can be destroyed.** Closing a page while one of its fields had the
  focus crashed (the editor's focus-out committed into the half-destroyed field widget);
  `FieldWidget`'s destructor now disconnects its editors first. *Tested:* every page case of
  `mdbridge_gui_tests` ends with a focused field.

The GUI cases `pages/structure_page` and `pages/outputs_page` (and the AP cases that only touch these
pages: `ap05_unknown_choice`, `ap07_empty_slots`) ran against a test-only page host
(tests/gui/page_host.hpp) until the window had its pages; they run in the window now, as every case
(tests/data/README.md "gui"). The structure case's rotation
is set as floats (`-30.0`; a slider holds no integers), so its expected file reads as MDATK's.

## Interface: the Input, Residue groups and Analyses pages (src/app/gui/pages; milestone 5 W1-B)

The *Input & cleaning*, *Residue groups* and *Analyses* pages lay out MDATK v0.0.4.1's
(`gui/app.py` `_tab_input`, `_tab_groups`, `_tab_analyses`): the same sections, labels, field order,
check box texts, tooltips and hints, built from the bound field widgets (FW-xx). The analysis group
drop-downs list the current group names and follow every change of the groups, keeping their text
(MDATK `_groups_changed`; `test_panel_group_dropdowns_and_auto_title`, the group part). Deliberate
differences (ids GP-xx; the page frame, sections and test host are W1-C's, PG-xx):

- **GP-01: renaming a group renames its uses** (MDATK 0.0.10; follows 0.1.1's `commit_group_name`,
  `tests/test_groups_gui.py`). In v0.0.4.1 a group renamed in the table left every analysis, selection
  (`group:Aptamer`), representation, data key and the proximity set naming the old group, so the
  project failed validation. A name typed into the table renames the group through
  `ProjectDocument::renameGroup` (ED-06) as one undo step; the status line under the table says
  `Renamed Aptamer → Binder in 11 places` (the changed fields as its tooltip, also logged). Empty,
  invalid (spaces ...) and taken names are refused with `Group Target not renamed: <reason>`; a new
  row's first name, or one of several rows of a name, is set without a cascade. Automatic panel titles
  follow with the layout page (W2-A). *Tested:* test_pages.cpp `renamingAGroupRenamesItEverywhere`,
  `badNamesAreRefused`.
- **GP-02: removing a used group says where** (MDATK 0.1.1 `_report_removed_groups`). `Removed group
  still in use, change these settings: Target in analyses.contacts.group_b, ...` (the settings keep
  naming it; validation flags them). *Tested:* `removingAUsedGroupSaysWhere`.
- **GP-03: Groups from chains** (owner decision D15; MDATK 0.0.10 `chaingroups.py`, ported from 0.1.1
  as `src/app/chain_groups.cpp`). *Groups from chains* adds one group per polymer chain of the
  topology that no group selects yet (water and ions left out; chain IDs, else segment ids, else bonded
  fragments, else residues within 2 Å; the simplest residue spec that selects exactly the chain:
  `1-4`, `A:1-4`, a `chainID A and resid ...` or an `index` selection; names `Chain_A` / `Chain_1`,
  colours not yet used). Choosing a topology (typed or browsed, 500 ms after the last change) fills
  empty groups, or replaces the untouched default groups when there are at least as many chains and
  the defaults do not already select one each, renaming their uses (`Aptamer` -> the first chain);
  user-made groups are never changed (the status line names the chains left to the button). The file
  is read on a worker thread; an answer for a project or topology replaced meanwhile is dropped. One
  undo step. MDATK 0.1.1's results for the same files are the expected ones (checked once with its
  code). *Tested:* `chainGroupsAsMdatkLatest`, `groupsFromChainsButton`,
  `choosingATopologyReplacesUntouchedDefaults`, `loadingAProjectDropsPendingReads`.
- **GP-04: Pick colour… without a selection; the swatch in the cell.** *Pick colour…* with no group selected says `Select a group first.` in the
  status line instead of a dialog. The colour swatch is drawn in the colour cell (MDATK: a column of
  its own). *Tested:* `sectionsAndFields`, `pickColourWritesHex`, `revealFindsFieldsCellsAndRows`.
- **GP-05: texts that named MDAnalysis or Barnaba.** The topology tooltip says `another topology`
  (MDATK: `another MDAnalysis topology`; MDBridge reads the files itself); the base-pair engine offers
  the built-in engine only (AP-19). The group hint keeps MDATK's "raw MDAnalysis selection string":
  the selection language is MDAnalysis' grammar.

*Run cleaning now* and *Inspect system* are the window's actions (W2-B; the page emits
`runCleaningRequested` / `inspectSystemRequested`); *Detect* fills the conda environment as MDATK's
`detect_conda` (`core::conda::findCpptrajEnvs`). The GUI test data of `pages/analyses_page` now expects a number
field of a float setting to store a float when an integer is entered (`angle_cutoff = 25.0`, as MDATK's
`spin_float` and MDBridge's number fields do); `improvements_gui.on_set` had stored the case's integer.

## Interface: jobs and the log (src/app/gui/jobs)

The window's background jobs (render, cleaning, export, …; M7's script runner reuses it) run
through `JobRunner`, MDATK's `gui/worker.py` with 0.1.1's `gui/jobs.py` JobControl: one job at a
time (a second start reports `Another job is still running.`), the job on a worker thread with a
`core::Reporter`, progress throttled as `worker.py` (a value at least 0.5 % above the last one
shown, 1.0, or a step back), MDATK's texts (`<title> …`, `NN%  message`, `Cancelling …`,
`Cancelled`, `Failed`, `<title>: done`; log `--- <title> ---`, `Cancelled.`), busy widgets
disabled and stop widgets enabled while it runs, the result or the failure handed to the
interface thread (the failure handler before the error dialog, as 0.1.1's `on_failure`). The log
view is 0.1.1's `gui/logpanel.py` without the per-step parts (M7): lines from any thread inserted
in batches every 40 ms, at most 2 000 per batch (the newest, with the note `… N line(s) not
shown: they came faster than the log can show them`), 5 000 to 6 000 lines kept, 0.1.1's styles,
Copy, Save, Clear, follow, fold on Ctrl+L. Deliberate differences:

- **JB-01: closing during a job asks and waits (AP-14).** MDATK's analysis window cancelled the worker
  on close and quit without waiting (a daemon thread, `worker.py`), so a render could end in the
  middle of writing its video. MDBridge asks first (*Cancel it and close* / Cancel), then cancels
  the job and waits for it to end, its own clean-up included, while the log and progress go on
  updating; after 15 s (0.1.1 RNAdo's `jobs.stop(wait=15.0)`) it asks again: *Keep waiting*,
  *Close anyway* (the job is abandoned to the process exit, the log says so) or Cancel. Destroying
  the runner with a job running cancels and waits too, unless the user chose *Close anyway*.
  Follows 0.1.1 RNAdo's close question (0.0.11), which the analysis window never got.
  *Tested:* `JobRunnerTest::closeWithoutAJobDoesNotAsk`, `closeQuestionAnsweredCancelKeepsTheJob`,
  `closeWaitsForTheJobsCleanUp` (the job removes its partial file before close returns),
  `closeAsksAgainWhenTheJobDoesNotStop`, `destroyingTheRunnerWaitsForTheJob`
  (tests/gui/test_jobs.cpp).
- **JB-02: the log never floods the interface.** MDATK v0.0.4.1 posted one main-loop callback per log
  line and progress value, and trimmed the buffer after every line; a chatty cpptraj or a long
  trajectory made the window unresponsive. The log follows 0.1.1's batched panel (above) for the
  analysis window too; without a GIL the queue needs no `FLOOD_PAUSE_S` sleep (the producing
  thread only takes a short lock). Progress updates are coalesced besides the throttle: at most
  one is pending, it shows the newest value (frame-parallel analyses report from several threads,
  whose interleaved fractions would pass MDATK's "step back" test every time). *Tested:*
  `LogViewTest::aMillionLinesFromAThread`, `aMillionLinesFromTheInterfaceThread` and
  `aFloodingJobCanBeCancelled`: 10^6 lines, no event-loop stall of 0.2 s, at most 6 000 lines,
  the newest line shown, Cancel effective within the flood; `keepsFiveToSixThousandLines`,
  `aFloodShowsTheNewestLinesAndANote`, `JobRunnerTest::progressTextAndThrottle`.
- **JB-03: Copy and Save in the analysis window's log; dark-palette styles.** MDATK v0.0.4.1's log had
  Clear only; Copy, Save (`Log saved to <path>`, or `ERROR: could not write <path>: <reason>` in the
  log; written atomically) and the follow toggle are 0.1.1's output-log controls. The 0.1.1 colours
  are GNOME's light-theme shades; on a dark palette (D3) the same hues in lighter shades are used
  (`#99c1f1` info, `#f66151` stderr, `#ff7b63` error, `#ffa348` warning). *Tested:*
  `LogViewTest::styles`, `clearCopySave`, `foldsWithCtrlL`, `followsTheEnd`.
- **JB-04: failures carry no traceback; failed result handlers are failures.** MDATK logged the Python
  traceback of an unexpected exception; C++ exceptions have none, so the log gets `ERROR: <title>
  failed: <message>` (MDATK's `error()` line) and the handler gets the exception itself
  (`JobFailure::error`) to tell kinds apart (AP-10's located problems). An exception from the
  result handler on the interface thread is reported as the job's failure instead of escaping the
  event loop; a non-standard exception reads `unknown error`. *Tested:*
  `JobRunnerTest::failuresReachTheInterface`.

## Interface: the window's actions (src/app/gui/actions; milestone 5 W2-B)

MDATK v0.0.4.1's jobs and desktop actions (`gui/app.py` render, run_cleaning, inspect_system,
preview_frame, export_pdbs, rerender_from_cache, open_output_dir, open_video, centre_density;
`gui/desktop.py` latest_video) on the window's JobRunner (one job at a time, progress, Cancel,
the close question; section "jobs and the log") and the pipelines of the command line
(`analysis::Pipeline`, `RenderPipeline` with the Qt RenderBackend), so a run from the window
writes what `mdbridge render` writes (files, params log, the project's step log). Kept: the job
titles (`Rendering`, `Cleaning`, `Inspecting`, `Rendering still`, `Exporting PDBs`, `Re-rendering
from cache`), the result dialogs and their texts (`Render finished` with `Video: …`, `Charts: N
file(s)`, `PDB files: N`, `Parameter log: …` or `Nothing was enabled.`; `Cleaning finished` /
`Cleaned files reused` with topology, trajectory and cpptraj script; `PDB export finished` with
the files; `Re-render finished` with `N file(s) written`), the error titles (`Please fix these
parameters before rendering`, `Please fix these parameters first`, `Invalid parameters`, `The
output directory does not exist yet.`, `No video has been rendered yet.`, `Cannot read the density
map`), Inspect system's log lines (`System (raw|cleaned files): {json}`, `  group G: N atoms, M
residues (G1–A12)`, `  group G: ERROR …`), the still's file (`<temp>/MDATK_still_<pid>.png`) and
its log line `Still frame written to …`, Re-render's progress split (video 0–0.85, charts
0.85–1) and Render still's (analyses 0–0.9), latest_video's rule (the newest file named like
`output.video.filename` with anything between stem and extension, hidden files left out), and
centre_density's placement (identity rotation, translation density centre − model centre,
anchored to the shown frame, `Centred on the model (not fitted).`). MDATK's `_adopt_auto_fit`
came with milestone 6 (section "the density fit in the window"). Deliberate differences:

- **WA-01: job buttons are disabled while a job runs.** MDATK disabled Render, Render still,
  Export PDBs and Re-render (its busy widgets) but left *Run cleaning now* and *Inspect system*
  clickable, to answer `Another job is still running.`; MDBridge disables those too (0.1.1 kept
  MDATK's list). *Open output directory* and *Open video* stay usable during a job, as in MDATK.
  *Tested:* `ActionTests::enableStates` (tests/gui/test_actions.cpp).
- **WA-02: what blocks a job (owner decision D7).** v0.0.4.1's rules: text a field could not take
  blocks every job (MDATK's `collect()` errors); Render, Render still and Export PDBs also need a
  project `validate()` accepts (`collect(validate=True)`), the others do not (`validate=False`).
  The render checks of milestone 4 (RN-11 ... RN-15, `render::panels::renderProblems`), which the
  command line's `check()` refuses anyway, are listed in the same dialog before the job starts
  instead of failing the job (`Rendering failed: Invalid parameters: …`). Re-render from cache
  checks them inside the job, as `render --from-cache` does. 0.1.1's per-output checks ("only what
  is about to run can block it") wait for the post-parity phase (D7). *Tested:*
  `ActionTests::blockingRules`.
- **WA-03: Open video opens the newest video of this output directory.** MDATK preferred the video of
  the last *Render* of the session whenever that file still existed, also after the output directory
  was changed to another one, and a *Re-render from cache* did not count, so Open video played the
  older video. MDBridge remembers the video of a Render or a Re-render and opens it only while it
  is in the directory the settings name; otherwise latest_video. Equal modification times pick the
  last name (MDATK: the directory order), and only files count (not directories named like a video).
  *Tested:* `ActionTests::exportRerenderInspect`, `openFolderAndVideo`, `latestVideo`.
- **WA-04: Inspect system shows its result.** Its result is only in the log, which is folded by
  default: MDBridge unfolds the log when the job ends. A group that selects nothing is logged as
  `  group G: 0 atoms, 0 residues` (MDATK: `ERROR index 0 is out of bounds for axis 0 with size
  0`). *Tested:* `ActionTests::exportRerenderInspect`.
- **WA-05: after Run cleaning the preview shows the cleaned files.** MDATK kept showing the frame it
  had loaded before (until *Load real frame*); MDBridge loads the reference frame again, which
  takes the cleaned files now that they exist (milestone 4's `loadReferenceFrame`). Run cleaning
  cleans a copy of the settings with cleaning on, as MDATK; the project's own setting is not
  changed. *Tested:* `ActionTests::runCleaningWithoutCpptraj` (the failure path; cpptraj is not
  part of the test environment).
- **WA-06: the desktop through Qt.** *Open output directory* and *Open video* use
  `QDesktopServices::openUrl` (Explorer on Windows; the XDG portal or `xdg-open` on Linux) instead
  of MDATK's FileManager1 D-Bus call, `inode/directory` handler and `xdg-open` chain; the log line
  is `Opened <path>` without MDATK's `(<how>)`, the path shown with the platform's separators
  (WN-12: on Windows `\` throughout, also for a video found by listing the directory). The result
  dialogs of Render (`Video:`, `Parameter log:`) and Export PDBs list the files the same way; the
  URL handed to the desktop is made from the resolved directory (`/` form). When nothing can open it:
  `Could not open the directory` / `Could not open the video`. *Tested:* `ActionTests::openFolderAndVideo` (the opener replaced by the test),
  `realFramePreviewAndRender`, `exportRerenderInspect`.
- **WA-07: the still fits the screen (AP-18).** MDATK scaled the still to a fixed 1 200 px width;
  MDBridge shows it at its own size when it fits and otherwise scales it, aspect kept, to 90 % of
  the available screen (less the dialog's frame). The title is `MDBridge preview – <file>`.
  *Tested:* `ActionTests::realFramePreviewAndRender` (the still of frame 5 at 320 x 180),
  `resultDialogScreenshots` (a 4000 x 2250 still scaled down).
- **WA-08: Centre on model without "Load real frame".** The reference frame loads by itself
  (WN-01), so the button is enabled once it is loaded and a map file is chosen; the placement is
  one undo step. Pressed without a structure panel in the layout or before the frame is loaded it
  says `Load the real reference frame first`, explaining that the window loads it from the input
  files. The density centre uses the finite voxels (RN-33's level), as the panel's own map moves.
  *Tested:* `ActionTests::centreOnModel`.
- **WA-09: About and Export citations cite the run (AP-16).** As the `citations` command (CIT-06):
  the settings' references, then those the cached results of the last run record. *Tested:*
  `ActionTests::aboutAndBibtexWithRunKeys`, `citationTextListsProjectResources` (MDATK's
  `test_citation_text_lists_project_resources`).

Also tested: MDATK's `test_real_frame_preview_and_render` (`ActionTests::realFramePreviewAndRender`:
the demo's 24 residues and two chains on the canvas's example data, Render still, Render with one
info dialog and one video, probed), Cancel in the middle of the video and closing the window during
a render leave no video and no temporary file (`cancelMidRender`, `closeDuringRender`, AP-14), and
the smoke test `smokeDemoFromWindow` (Create demo system…, Ctrl+R, the 120-frame 1080p video probed,
charts, PDBs and the params log written). Screenshots of the result dialogs are CI artifacts
(`result-*.png`).

## Interface: the density fit in the window (src/app/gui/actions/window_actions.cpp, gui/pages/structure_page.cpp; milestone 6 W3-A)

MDATK v0.0.4.1's *Global search* and *Refine* (`gui/app.py` fit_density, `_store_density_result`;
0.1.1's are the same apart from 0.1.x's narrower `collect(... density=True)` checks, which wait for
the post-parity phase with D7 of milestone 5) and `_adopt_auto_fit` on the window's JobRunner and the
density pipeline of `mdbridge density fit` (`src/app/commands/density_pipeline.hpp` fitDensity:
the fit frame's atoms, the stored placement anchored to the current reference or the map's density
centre as the start, `chem::fitModel`, progress and Cancel through the job's `core::Reporter`).
Kept: the blocking (`collect()` with `validate()`: `Please fix these parameters first`; no map:
`No density map` / `Choose an MRC / CCP4 map first.`), the job title `Fitting the density map`
and with it MDATK's texts (`Fitting the density map …`, `NN%  <step>`, `Fitting the density map:
done`, `Cancelled`, `Failed`, `ERROR: Fitting the density map failed: <reason>`; the log's `---
Fitting the density map ---`, `Density fit (global search) of frame ref into MAP at 6 Å`, `Density
fit: <fit_info>`), the stored fields (transform, anchor, fit_cc, fit_info) and the status line (the
fit info), the busy buttons (both disabled while any job runs, WA-01), MDATK's tooltips (the shell
note of PG-04 is gone), and after a Render or Render still the placement an automatic fit found
(`Density map placement stored: <fit_info>`, when the map is still the one fitted). Deliberate
differences:

- **WF-01: one undo step; nothing on Cancel.** The placement found is stored as one undo step
  (`Density fit (global search)`, `Density fit (local refinement)`, `Density map placement
  stored`) once the job has succeeded: a cancelled or failed fit leaves the project as it was (no
  undo step, no modified marker). MDATK had no undo. *Tested:* `ActionTests::densityFit` (two fits,
  two steps, undone back to the saved state), `densityFitCancelAndMapChange` (Cancel at the first
  progress step: no placement, no step, not modified).
- **WF-02: a map changed during the fit.** MDATK stored the placement found into the settings
  whatever map file they named by then, so the new map got the old map's placement. MDBridge stores
  it only when the settings still name the map that was fitted; otherwise the log says `WARNING: the
  density map file was changed during the fit; the placement found for <map> was not stored` (as
  MDATK's own `_adopt_auto_fit` compares the map path). *Tested:* `densityFitCancelAndMapChange`.
- **WF-03: the reference frame is loaded again only for new cleaned files.** MDATK's fit job
  replaced the preview data with `structure_preview()` of the fit's pipeline every time; MDBridge's
  window draws the preview again after the placement is stored (the document change) and loads the
  reference frame again only when the fit cleaned the inputs anew (cpptraj wrote new files the
  window has not shown; reused files were already the ones shown, WA-05). *Tested:*
  `densityFit` (the preview draws the map after the fit).

Also tested: the fit part of MDATK's `test_density_map_fit_shadow_and_drag` as the GUI case
`canvas/density_fit` (Global search on `demo_dry_map.mrc`, a drag in map mode, Refine from there,
saved; `tests/parity/make_gui_cases.py`, compared within owner decision D10's tolerance of milestone
6: 0.5° / 0.2 Å, CC 1e-3, printed numbers ± 1 in their last digit, every other byte of the saved
project equal; `tests/data/README.md` "gui"), and `ActionTests::densityFit` (MDATK's test map: the
reference frame placed by quaternion (0.7, 0.1, -0.6, 0.3) and (12, -6, 30) Å, simulated at 6 Å,
padded; CC > 0.9, the pose within 1°, the status shows the CC, the map drawn on the canvas; Refine
logs `local refinement` with its start CC; then Render still with the map shown and no placement
keeps the automatic fit's placement, `Density map placement stored: …`, one undo step). The case's runner waits for a job a click starts, as
the generator waits for MDATK's worker. Screenshot: `actions-density-fit-global.png` (CI artifact).

## Interface: the PDB clean-up and structure builder windows (src/app/gui/tools; milestone 6 W3-B)

MDATK v0.0.4.1's `PDBToolsWindow` and `BuilderWindow` (`mdatk/gui/pdbdialog.py`,
`builderdialog.py`): the same forms, defaults, sensitivity rules, suggested output names
(`<input>_clean.pdb`, `_mut`, `_fit`), messages, reports and step-log entries (MDATK's window titles,
no command line), Watson-Crick helices and mutations built at once, the fitted pairings and the
density fit on a worker thread with the progress bar (the fit with *Cancel fit*). Their work is
`tools/tool_actions.cpp`, the chem library's calls of the command line (`chem::clean`, `annotate`,
`check`, `buildHelix`, `mutate`, `fitToMap`), so a window writes what `mdbridge pdb clean` / `build
helix` / `build mutate` / `build fit` write for the same options, with the chemistry's differences
(CH-xx, CHD-xx, D13) included. Controls are named `<tool>.<key>` after MDATK's attributes and
follow the analysis window's keyboard rules (WN-13: every control named and reachable with Tab, in
the form's order; value widgets ignore the wheel unless focused, as MDATK 0.0.4's); the forms fit
their 520 px column at 100, 150 and 200 % (WN-11). Deliberate differences:

- **TW-01: hosted tools, in RNAdo only (owner decision D1; wave-3 decision 4).** The windows know only a
  small host interface (`tools/host.hpp`: the project document, the project file that logs the steps,
  the log, messages, Save, the questions; milestone 7 adds the jobs, runs and the wizard), MDATK
  0.1.2's `gui/host.py` (0.0.11). Milestone 6 opened them from the analysis window's *Workflow* menu;
  milestone 7 moved them into RNAdo (`rnado/rnado_host.hpp`; header bar and menu, as MDATK 0.0.11),
  and the analysis window no longer opens them (owner, 2026-11-29: "Move it to RNAdo only, I don't
  think it's very useful in the analysis window"). One window of each (shown again when open;
  closing deletes it, as MDATK's destroy handler); their log lines go to RNAdo's output log. The GUI
  cases recorded from MDATK 0.0.4.1, where the analysis window hosted them, host them through a
  test-only host over the analysis window (`tests/gui/gui_harness.cpp`), so their log lines and
  questions stay comparable. *Why:* M6 plan D1 / risk 8: the layout is built once. *Tested:*
  `ToolTests::menuOpensTheTools` (RNAdo's entries; none in the analysis window),
  `hostedWithoutTheAnalysisWindow` (another host, with and without a project file), the GUI cases
  `tests/data/gui/tools/*`
  (`pdb_tools_check_and_clean` is MDATK's `test_pdb_tools_window_checks_and_cleans` as an action
  script), `ToolTests::pdbToolsWindowChecksAndCleans` (that test's counterpart),
  `pdbCleanWritesWhatTheCommandWrites`, `builderHelixWritesWhatTheCommandWrites`,
  `mutateAndFitWriteWhatTheCommandsWrite` (byte-equal files), `everyControlIsNamedAndReachable`,
  `tabOrderFollowsTheForm`, `formsFitTheirColumn` (ctest `gui.tools`, `gui.tools.scale150`,
  `scale200`).
- **TW-02: *Check* reports a file that is not UTF-8 text.** v0.0.4.1's *Check input* and the
  builder's *Check* of the *Mutate* page caught only OSError and PDBError: a Latin-1 file ended in a
  UnicodeDecodeError in the button's handler, and the report kept its previous text. As MDATK 0.1.0
  (`except (OSError, ValueError)`), the report says `ERROR: 'utf-8' codec can't decode byte 0xc8 in
  position 14: invalid continuation byte`. *Tested:* `gui/tools/pdb_tools_errors`,
  `gui/tools/builder_mutate` (MDATK's uncaught error under `mdatk`).
- **TW-03: a cancelled density fit is logged as cancelled.** v0.0.4.1 reported Cancel as `ERROR:
  density fit: cancelled` and logged the step as failed. As MDATK 0.0.13 (0.1.1's `_user_cancel`):
  `Cancelled: the density fit stopped, nothing was written.`, the step logged `cancelled` without
  files; a Cancel pressed while the fit returns also writes nothing. *Tested:*
  `ToolTests::fitCancelIsLoggedAsCancelled`.
- **TW-04: closing the builder during a build asks and waits (JB-01).** MDATK cancelled the worker
  and destroyed the window at once; the worker's result then reached a window that was gone.
  MDBridge asks (*Cancel it and close* / Cancel) and waits for the build to stop, as the analysis
  window does for its jobs. *Tested:* `ToolTests::closingDuringABuildAsks`.
- **TW-05: the annotation engines as MDBridge has them (CH-14).** MDATK's drop-down offered Barnaba
  ("- not installed" when missing) and said "install it with pip"; MDBridge has no Barnaba, so
  *automatic* and *Barnaba* name the builtin detector (Barnaba with its warning in the report) and
  the stacking box says that no STACK records are written. *Tested:* the engines by the CH-14 cases of
  the annotation (`tests/data/chem/annotate_cases.json`) and `gui/tools/pdb_tools_check_and_clean`
  (builtin); the labels in the screenshots (`tools-pdb_tools*.png`).
- **TW-06: a missing reference PDB is named (CH-13).** MDATK read a chain-reference name that is no
  file as PDB text (`no ATOM/HETATM records found (not a PDB file, or the path does not exist)`);
  the window says `ERROR: [Errno 2] No such file or directory: 'nowhere.pdb'`, as the command line.
  *Tested:* `gui/tools/pdb_tools_errors`.
- **TW-07: the other pairings and triplexes are built by the library (W2-A); the kinds RNA does not
  form are greyed out (CH-18).** The window offers them as MDATK does and builds them on its worker
  thread through `chem::buildHelix`, whose fitted builder (CH-16) landed with milestone 6 W2-A; until
  then the library answered `pairing hh is built by the fitted helix builder (not available yet)`.
  Their *Check* messages are MDATK's. The parallel reverse-WC and reverse-Hoogsteen pairings and the
  purine-motif triplex stay in their lists (a project may name them) but are greyed out, their
  tooltip giving `chem::rnaRefusal`'s reason; set anyway (a project, a script), *Check* and *Write*
  report the library's error (`ERROR: pairing reverse-wc: RNA is not known to form ...`) and write
  nothing, as the window reports any build error; so do the sequences a kind cannot pair (CH-19).
  *Cancel* and closing the window stop a fitted build: the job's reporter is the build's (the reference
  fit and the closure poll it after every least-squares iteration), and a build abandoned at its end
  writes nothing (the step logged as cancelled; until the code review of 2026-11-27 the job could only
  be abandoned, the file written and the step logged as succeeded later). The step log cites the RNA
  triple helices (`pdb-triplexes`) for the Hoogsteen duplex and the triplex, as the command line does. *Tested:* `ToolTests::builderGreysOutWhatRnaDoesNotForm`,
  `ToolTests::builderNonWcHelixBuildsInTheBackground` (MDATK's
  `test_builder_non_wc_helix_builds_in_the_background`: the background build, the responsive window,
  the file the command line writes, the step log), `ToolTests::helixCancelStopsTheFittedBuild`, `gui/tools/builder_helix` (the checks of hh,
  reverse Hoogsteen and a triplex).
- **TW-08: paths and files as the platform and the command line have them.** The reports and log
  lines show paths with the platform's separators (WN-12; a path picked with *Browse…* is entered
  with them), the step log keeps the text typed; the files are written as the command line writes
  them (`\n` line ends on every platform; MDATK's text-mode files had `\r\n` on Windows). A chain id
  typed with a comma stays one id (MDATK passes the ids as a tuple: "chain ids must be single
  characters"). The fit case's coordinates are compared within 0.01 Å of MDATK's (D10's fit
  agreement; `fitted` in the case). *Tested:* `ToolTests::builderHelixWritesWhatTheCommandWrites`,
  `gui/tools/builder_fit`.

## Interface: RNAdo, the workflow planner (src/app/rnado; milestone 7 W3-A)

MDATK 0.0.11's RNAdo (`gui/rnado.py`, `logpanel.py`, `launch.py`, `projectui.py`, `jobs.py`, `host.py`)
with the fixes of its release review (CHANGELOG 0.0.11, "Fixes from the release review") and 0.1.2's
code where it fixed them; not MDATK 0.1.x's later RNAdo features (parallel runs and their budgets,
*stop step*, cluster profiles and jobs, the applications-menu item, cat-proof mode, superseded runs:
D10, the post-parity phase). The planner (W3-B, "Interface: the Project Planner") fills RNAdo's
central area and the script wizard (W3-C, "Interface: the script wizard") opens through
`Host::openWizard` (both wired in at the wave-3 integration: `setPlannerWidget`, `setWizardOpener`,
RN-10); the PDB clean-up and the structure builder are RNAdo's only (TW-01). The analysis window has
no planner, wizard or tool window of its own any more: its *RNAdo* menu starts RNAdo (RN-06).

- **RN-01: RNAdo, a program of its own (owner decision D7; wave-3 decisions 1, 3 and 4).** MDATK
  0.0.4.1 has the Project Planner, the wizard and the two tools in the analysis window. RNAdo is MDATK
  0.0.11's window: header bar (*Open* with the recent projects, *Save*, *Script wizard*, *PDB
  clean-up*, *Structure builder*, the menu: *New project*, *Open project…*, *Save*, *Save as…*,
  *Close project*, the tools, *Show the output log*, *Project log…*, *About RNAdo*), the planner above
  the output log panel (RN-03), a status bar with the planner's status line, the progress bar and
  *Cancel*; Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S, Ctrl+Shift+W (wizard), Ctrl+L (log). It opens,
  saves and remembers the same project files as the analysis window and runs without it; closing it
  during a run asks ("Scripts are still running" / "Closing RNAdo stops them.") and stops the
  scripts. Started as `mdbridge rnado [PROJECT] [--open wizard|pdb|builder]` (the window: WM_CLASS
  `rnado` / `RNAdo`, desktop file `rnado`), `mdbridge rnado ACTION …` is `mdbridge workflow ACTION …`
  (the same code and output); the AppImage runs RNAdo for `AppImage rnado …` and for links named
  `rnado*` (packaging/linux/AppRun), its desktop entry has an *RNAdo (workflow planner)* action, and
  `rnado.desktop` and the icons are in the AppDir; on Windows `rnado-gui.exe` (no console; its own
  icon and AppUserModelID `MDBridge.RNAdo`), a Start-menu entry *RNAdo*, an optional desktop
  shortcut and start in the installer. Deviations from 0.0.11: the version and "MDBridge's workflow
  planner" in its texts (D11); the icon and wordmark are W3-F's redrawn art (wave-3 decisions 2 and 6:
  concept B, one turn of MDBridge's own A-form model seen down its axis; `packaging/art/make_rnado_art.py`
  writes `data/icons/rnado*`, `--check` compares them; the About box shows the light-text wordmark on a
  dark palette).
  *Tested:* `RnadoTests::layoutMenuAndShortcuts`, `saveWritesOnlyThePlan`, `newCloseAndSaveAs`,
  `cancelAndClosingDuringARun`, `Process.AppRunRecordsTheQtPlatformAndStartsRnado`, the smoke test's
  `--rnado` (`rnado PROJECT --screenshot`, `rnado tools` equal to `workflow tools`, a link named
  `rnado` to the AppImage; `--rnado-exe rnado-gui.exe`). Milestone 9 changed the launchers: RNAdo's own
  (`rnado.desktop`, the `rnado*` link, `rnado-gui.exe` and its Start-menu entry) went with D15 (MW-01,
  MW-02); `mdbridge rnado` stays on the command line.
- **RN-02: the host and its runs (0.1.2 `host.py` and `rnado.py` `run_scripts`, one script at a
  time).** `runScripts` refuses an empty run ("No scripts to run"), says on Windows where the scripts
  run instead (D12, `workflow::runnerProblem()`'s text with the first 20 scripts) and refuses a second
  run; its confirmation lists every script (`• step NN (title): script`), the scripts marked "run
  separately" and whether the runs are logged; when the steps have separate scripts it offers to run
  them too as a third answer (*Also run the scripts marked 'run separately' here, …*) where MDATK has
  a check box (the questions go through the window's Prompter, which tests answer). The scripts run
  on the job thread through `workflow::runJobs` (each in the project's step log; WG-16, WR-01 ...
  WR-06), Cancel / `stopScripts` stop the running script's process group, `onState` and
  `onFinished` come on the interface thread. `useForAnalysis` saved the plan first (asking) and said
  how to take the files in the analysis window, as 0.1.2; since milestone 9 wave R it opens the
  analysis window in RNAdo's process with the files (MW-03); `withoutEdit` leaves a project without
  unsaved changes without them and adds no undo step (`ProjectDocument::withoutEdit`); `openWizard`
  opens W3-C's script wizard (RN-10). *Tested:*
  `RnadoTests::runScriptsMarksEveryLine`, `aFailedScriptAndTheStepsNotStarted`,
  `confirmationAndRefusals`, `cancelAndClosingDuringARun`, `useForAnalysisOpensTheAnalysisWindow`,
  `withoutEditLeavesNoUnsavedChange`, `ProjectDocument.AdoptMarkSavedAndWithoutEdit`.
- **RN-03: the output log panel (0.0.11 `logpanel.py` with its review fix, 0.1.2's).** Every line of
  the scripts carries its step (`[03] …`); the runner's start lines and RNAdo's *finished*, *failed*,
  *cancelled* and *not started (step NN did not succeed / the run was cancelled)* lines are status
  lines (bold), standard error is red, lines starting with ERROR (and failed steps) bold red, WARNING
  bold amber, messages blue, step marks grey; a failed script adds `[NN] ERROR: <reason>`. *Step*
  filters by step (the plan's steps with their titles, and every step seen), *Last run* shows the
  selected step's stored log from the project's step log, *Follow*, *Copy*, *Save…*, *Clear*; folded
  with Ctrl+L and unfolded for a run. Bounded as 0.0.11's review made it: inserted in batches every
  40 ms, a batch at most 2 000 lines (the newest) with a note per step of how many were not shown,
  5 000 to 6 000 lines kept. MDATK's pause of a flooding thread (1 ms per 2 000 lines, for Python's
  GIL) is not needed in C++: the reader threads only append to a queue under a mutex. *Tested:*
  `RnadoTests::logPanelStepFilterAndLastRun`, `logPanelStaysBounded` (10^6 lines from a thread:
  the longest event-loop stall about 0.1 s, the test allows 0.3 s on loaded machines),
  `aMillionLinesFromAScript` (`seq 1 1000000` run from RNAdo, the same bound; MDATK 0.0.11 before
  its fix: 24 s).
- **RN-04: standard error and step marks from the runner (0.0.11 `run_script(on_stderr)`,
  `run_jobs(step_marks)`).** `workflow::RunnerOptions` has `onStderr` (a script's standard error apart
  from its output, through a pipe of its own: `core::process::RunOptions::onError`, POSIX and Windows)
  and `stepMarks` (`[NN] ` before every script line and the notes about its environment); the step
  log's output holds both streams unmarked, in the order the lines came. The command line sets
  neither: `workflow run` writes what it wrote (merged, unmarked). *Tested:*
  `Runner.StepMarksAndStandardErrorApart`, `WithoutMarksTheOutputIsAsBefore`,
  `AnErrorOfTheStderrCallbackStopsTheScript`; `Commands.MatchMdatk` and the runner's other tests
  unchanged.
- **RN-05: both programs on one project file (0.0.11 "Both programs on one project" and its review
  fixes; 0.1.2 `projectui.py`, `rnado.py`, `app.py`).** RNAdo owns the file's plan: its Save re-reads
  the file, takes newer analysis settings, and writes only `[workflow]` (`core::editProjectWorkflow`)
  and records the file's state, all under the file's lock; when another program saved a different
  plan since RNAdo read the file it asks (*Reload theirs* / *Replace with mine*), and without unsaved
  plan edits it reloads theirs ("Nothing to save"). The analysis window's Save asks its questions
  first ("Another program changed the analysis settings in this project file … Replace them?"),
  then re-reads the file and saves the plan it finds there with its own residue-group renames
  replayed on it, under one lock; without unsaved edits it takes newer analysis settings instead of
  writing the older copy back, and *Save as* gives the copy the newest ones. Each program notices the
  other's save (file watcher, activation), takes the other's part, reloads its own when it has no
  unsaved changes there, otherwise asks in a bar (RNAdo: *Reload it* / *Keep mine*; the analysis
  window: WN-05's bar, *Reload them* / *Keep mine*, after which saving replaces the settings shown
  without asking again). RNAdo follows the analysis window's group renames in its unsaved plan, the
  plan last read and the saved one, so a plan changed only by renames is no conflict. MDBridge
  differences: the lock (`core::ProjectFileLock`) is re-entrant within the process as 0.0.11's
  `locked` (the flock is taken once per process and file: a second flock on another descriptor would
  wait forever); the analysis window works out its renames from the groups it read and the groups it
  has (0.1.2's `group_renames`, which RNAdo uses too) instead of recording each rename, so undoing a
  rename is followed as well; the other program's part is taken into every undo state
  (`ProjectDocument::adopt`), so undo never brings back a plan RNAdo replaced. Since milestone 9 wave R
  the analysis window opened from RNAdo shares RNAdo's document in its process (MW-04); this path stays
  for MDATK's analysis window, or a second MDBridge, on the same file. *Tested:*
  `RnadoTests::aSecondProgramOnTheSameFile` (milestone 7's acceptance: RNAdo and a stand-alone
  analysis window, each with its own document, in one test process on one file keep each other's
  changes through saves, renames and edits at the same time; undo in the analysis window keeps RNAdo's
  plan), `aPlanSavedMeanwhileIsAskedAbout`, `groupRenamesWorkedOut`,
  `WindowTests::externalChange`, `ProjectIo.TheFileLockIsReentrantWithinTheProcess`,
  `ProjectDocument.AdoptMarkSavedAndWithoutEdit`.
- **RN-06: starting RNAdo from the analysis window (0.1.2 `launch.py`, 0.0.11's review fixes).
  Removed in milestone 9 wave R (MW-05):** RNAdo is the main window and opens the analysis window in
  its own process, so the analysis window starts no program any more (`rnado/launch.*` and the tests
  `launchCommands`, `openInRnadoStartsTheProgram` went with it). As it was:
  The analysis window's *RNAdo* menu (header bar) has *Open in RNAdo…* (Ctrl+P), *Script wizard: open
  in RNAdo…* (Ctrl+Shift+W), *PDB clean-up: open in RNAdo…*, *Structure builder: open in RNAdo…*
  (RNAdo started with `--open wizard`, `pdb` or `builder`) and *Use the plan's files* (RN-07). Each
  saves the project first when it has unsaved changes (asks; a project without a
  file can also open RNAdo without it), then starts RNAdo on the file: the AppImage (`$APPIMAGE rnado
  …`) only when MDBridge itself runs from it (its executable in `$APPDIR`), with
  `APPIMAGE_EXTRACT_AND_RUN=1` and `NO_CLEANUP=1` when it runs extracted; otherwise the RNAdo program
  next to this one (Windows `rnado-gui.exe`; elsewhere `mdbridge rnado`). RNAdo gets the user's
  environment (CMD-07, RN-08), a session of its own, standard input from the null device and no
  other descriptor. The start is watched for 3 s: an error status (or signal) then is shown ("RNAdo
  did not start", the command, a status-bar message) instead of "Started RNAdo"; RNAdo is reaped
  when it ends, also after the window that started it has closed. *Tested (until wave R):*
  `RnadoTests::launchCommands`, `openInRnadoStartsTheProgram` (a stand-in RNAdo: arguments, the
  question about unsaved changes, success, an early exit status, a program that cannot start).
- **RN-07: *Use the plan's files* (0.0.11).** The Input & cleaning page's *Use the plan's files* and
  the RNAdo menu's (the main menu's since wave R) *Use the plan's files as inputs* take the topology
  and trajectories that the plan's analysis step (step type `mdatk`, "MDBridge analysis", RF-06) reads,
  from the plan saved in the project file (looked at first; as RNAdo's module, the plan RNAdo has open,
  saved or not); with several such steps the window asks which; cleaning is
  switched on when the step's `clean` setting says so. One undo step. Deviation: paths inside the
  project directory are stored relative, as the file pickers store them (FW-08); MDATK stores absolute
  paths. *Tested:* `RnadoTests::useThePlansFiles`.
- **RN-08: the scripts get the user's own `QT_QPA_PLATFORM`** (the counterpart of 0.0.11's "your
  own PYTHONPATH"). The AppImage's AppRun sets `QT_QPA_PLATFORM=xcb` for its window when it is unset,
  and every program MDBridge started inherited it, so a script that starts a Qt program (or a
  Wayland-only one) got the AppImage's choice. AppRun now records the user's value (empty: unset) in
  `MDBRIDGE_ORIG_QT_QPA_PLATFORM` first, and `core::process::childEnvironment` gives it back (unset
  when it was unset) and leaves the record out, as it leaves out the AppImage's library paths
  (CMD-07, WR-03). *Tested:* `Process.ChildEnvironmentRestoresTheUsersQtPlatform`,
  `Process.AppRunRecordsTheQtPlatformAndStartsRnado` (and, until wave R, `openInRnadoStartsTheProgram`).
- **RN-09: plans that look compounds up are resolved on the job thread (LUA-18, LUA-11; MDBridge's
  own: MDATK 0.0.4.1 ... 0.1.2 write a plan in the window's event loop).** A plan
  whose generators may call `mdb.pubchem` is resolved and written on the host's job thread, never in
  the window's event loop, where the Qt transport refuses; `rnado::planOptions(project, reporter)`
  (`rnado/plan_jobs.hpp`) gives the window's plans the `workflow` commands' options (plan directory,
  groups, the program's generators with PubChem through the program's transport, D6's program) with
  `limits.cancel` the job's Cancel, and `runPlanJob` runs such a plan on the job thread. *Tested:*
  `RnadoTests::planJobsRunOnTheJobThread`.
- **RN-10: the planner, the script wizards and the open project's own step types (wave-3
  integration; MDATK 0.0.11's RNAdo layout, the step types per project MDBridge's own, US-01).** The planner (W3-B) fills RNAdo's central area, its status line in the status bar;
  `Host::openWizard` opens W3-C's wizards (one per step; they close when another project, or none,
  becomes RNAdo's, and with the window). `Host::stepTypes()` is the open project's registry (US-01):
  when a project opens, its plan first resolves with the built-in step types alone, then its user steps
  are loaded (`loadProjectSteps`, their problems in the output log), the paths outside its directory of a
  project opened from another place are asked about (US-04: before any plan resolves with those steps),
  and the planner resolves again; New / Close project and another project drop them; *Save as* into
  another directory reloads them (its `steps/`); *User step types…* (menu) shows US-03's page with
  *Reload*. Closing RNAdo closes the tool windows and wizards but keeps their host, which the planner
  holds until the window goes. *Tested:* `RnadoTests::projectStepTypesAndOutsidePaths`,
  `layoutMenuAndShortcuts`, `cancelAndClosingDuringARun`.

## Interface: the canvas and the Layout & panels page (src/app/gui/preview_widget.cpp, gui/pages/layout_page.cpp; milestone 5 W2-A)

MDATK v0.0.4.1's WYSIWYG canvas (`gui/canvas.py`) and its Layout & panels page (`gui/app.py`
`_tab_layout`, `_slot_editor`, `_read_slots`): the figure with example data at the widget's size
(the video's aspect, `dpi * scale`, panels at 35 % of the example time axis), slot hit areas from each
panel's tight box (its axes and the twin axes of its cell; an empty slot's grid cell), a press that
moves 4 pixels is a drag; in the structure panel below its title strip (12 %) a drag rotates (0.5° per
pixel, `orientation::drag`), in map mode it moves the density map (Shift: rotates it; transform,
anchor, `fit_info` "Placed by hand (not fitted) - 'Refine' fits from here." stored as MDATK's
`_on_map_moved` does, through `render::panels::storeDensityPlacement`, which *Centre on model* uses
too); anywhere else, on the title strip or with Shift it drags the panel (the source tinted, the target
outlined dashed, the panel type at the pointer) and the release swaps (`Swapped panels i and j`); a
double-click opens the slot's editor; the wheel over the structure zooms x 1.15 per notch within 0.05
... 50; cursors grab / all-scroll / move (Qt's open hand, size-all, drag-move). The slot editors as
MDATK's: panel type, data key labelled `<label>   [<key>]`, the residue groups with *(analysis
default)* building the instance key, more keys, a title that follows the data until one is typed (a
new type always gets its own; the default titles count as automatic), options as JSON, MDATK's
default options for new sequence / secondary panels; *Render still* of a frame (W2-B's job). Deliberate
differences:

- **LE-01: the structure panel is the 3D view (owner decision D4 as amended).** Rotation, zoom and map
  moves change the structure panel of the figure already built (`StructurePanel::setRotation`,
  `setZoom` (new), `nudgeDensity`) and recompose only its moving artists over the static background
  (MDATK's blitting), at fast quality while dragging and at full quality on release or 250 ms after
  the last slider change (MDATK's timings). While dragging, its 3D layer is drawn by the Vulkan
  renderer when the machine has a GPU (`GpuStageRenderers`, not a CPU driver such as lavapipe;
  `StructurePanel::setFastRenderer`, new), else by the software renderer; *Graphics…* names the
  renderer the window was started with. *Tested:* `CanvasTests::dragRotatesAndSwapsPanels`,
  `rotationRedrawsOnlyTheStructure`; every canvas case of tests/data/gui/canvas.
- **LE-02 (AP-20): nothing is drawn on the interface thread.** MDATK built and drew the figure in GTK's
  main loop and rebuilt the whole figure for every wheel notch. MDBridge builds and draws on a worker
  (as M4's preview); interactive changes are queued and applied in order on the worker, so no step of
  a drag is lost and the picture keeps up; a zoom shows at once in the structure panel and the full
  figure follows debounced. *Tested:* `rotationRedrawsOnlyTheStructure` (no rebuild for a rotation),
  `canvas/wheel_zoom`.
- **LE-03: one drag is one undo step (D5).** MDATK had no undo. A rotation or map drag is one step of
  the edit model (`beginGroup` / `endGroup`; the step ends once every move of the drag has been drawn
  and stored); Esc during a drag puts the project back as it was before it. *Tested:*
  `CanvasTests::dragIsOneUndoStepAndEscCancels`.
- **LE-04: the canvas keeps MDATK's own angles during a drag.** As MDATK, the angles of a drag are
  accumulated unrounded and stored rounded to 3 decimals (the sliders'); a new figure starts from the
  stored angles. So the saved rotation of a mouse path equals MDATK's. *Tested:* `canvas/drag_rotate_swap`.
- **LE-05 (AP-07, AP-08, AP-09, AP-10 on this page).** Empty slots stay empty until edited or
  dropped onto (filling the empty slots before them with what their editors show); a smaller preset
  keeps the panels beyond its slots, listed with a *Remove* each, and every slot has *Remove this
  panel* (AP-08, MDATK 0.1.2); swaps and preset changes are refused while a slot's options do not
  parse (`Panels not swapped; fix this first: ...`, `Grid preset not changed; fix this first: ...`
  with the preset put back, as MDATK 0.1.0); options that do not parse are a located form error
  (`Layout & panels › Panel 1 (Structure) › Options: '{bad' is not valid JSON: <json's message>`, `...
  is not a JSON object`), the stored options stay, and `Preview not updated: <that>` is logged as
  MDATK's refresh did. *Tested:* `ap/ap07_empty_slots`, `ap/ap08_preset_round_trip`,
  `ap/ap09_swap_bad_options`, `canvas/swap_into_empty_slot`, `pages/layout_page`.
- **LE-06: the data labels name the settings as they are.** MDATK relabelled a slot's Data drop-down
  only when it rebuilt the editors (a group table change, a preset change), so choosing another group
  for an analysis left `Aptamer–Target …` in it; MDBridge's editors refresh their labels after every
  change (selections and titles stay). *Tested:* `pages/groups_page` (improvements_gui.py
  `after_action`).
- **LE-07: automatic titles follow a group rename (MDATK 0.1.1 `_adopt_project`).** Renaming a group
  retitles, in the same undo step, the panels whose title was their data's label (or a default title
  of a panel whose keys the rename changed); typed titles stay. *Tested:*
  `CanvasTests::titlesFollowAGroupRename`.
- **LE-08: the reference frame is not announced in the log.** MDATK logged `--- Loading preview ---`
  and `Reference frame loaded: N residues (raw files).` for its *Load real frame* button; MDBridge loads
  the frame by itself and names it in the status bar (WN-01), so its log has neither line
  (improvements_gui.py). *Tested:* `canvas/drag_rotate_swap`, `canvas/map_move_rotate`.
- **LE-09: the GUI tests replay MDATK's pointer positions.** The canvas cases record MDATK's hit
  rectangles and the positions each action resolved to (`outcome.canvas`); `mdbridge_gui_tests` sends
  its events there (the canvas at the case's size), so a drag is MDATK's mouse path whatever this
  canvas's geometry, and prints where the hit areas differ by more than 3 px. The one such note, the
  heat-map slot of `large_plus_3` 5 px wider on the right (10 px with the DejaVu fonts of milestone
  4), is the unhinted text metrics (above, "Unhinted text metrics and glyphs"), not the tight box:
  the slot's right edge is the end of its left-aligned title, *Aptamer residue contacts with Target*
  (11 pt at the canvas's 120 dpi), which Matplotlib's default hinting measures 317.78 px wide and
  MDBridge 323.55 px, exactly Matplotlib's width with `text.hinting: no_hinting`; Matplotlib's
  `get_tightbbox` of that axes and `Figure::tightBox` otherwise agree (the colour bar is a separate
  axes in both, outside the slot as in MDATK). No effect on what the cases store. A mid-drag frame
  of every drag is saved as a screenshot (CI artifact).
- **LE-10: a burst of wheel notches is one undo step.** MDATK had no undo, and its 0.1.1 wheel
  handler (`canvas.py _on_scroll`) still sets the zoom per notch; one undo step per notch would make
  undoing a zoom take dozens of Ctrl+Z. Notches over the structure panel at most 500 ms apart
  (`MainWindow::kWheelBurstMs`) join one step, *Zoom the structure* (`ProjectDocument::setMerged`,
  new: a change joins the previous one's step while nothing else happened to the document since);
  a pause, any other change, a drag, an undo / redo or a save starts a new step. Each notch is still
  shown and stored at once (LE-02). *Tested:* `ProjectDocument.MergedChangesAreOneStep`,
  `SaveEndsAMergedBurst`, `CanvasTests::wheelBurstIsOneUndoStep`.

## Packaging (packaging/; milestone 5 W3-B)

- **PKG-01 The AppImage supplies only the fallback libraries the host lacks** (`packaging/linux/AppRun`,
  `build_appimage.sh`). The AppImage carries copies of the desktop libraries Qt needs (OpenGL / EGL
  dispatch, X11, xcb, fontconfig, freetype and what they need) for minimal and server installs.
  MDATK 0.0.4.1 (and still 0.1.1, `_internal/fallback`) and MDBridge until now put the whole
  fallback directory first on `LD_LIBRARY_PATH` as soon as the host lacked *one* of them, so the
  bundled fontconfig, freetype, X11 and GL dispatch replaced the host's, although AppRun's own
  comment said the host's copies must win (they belong to its graphics driver and font set-up).
  Now each copy is in a directory of its own (`usr/lib/fallback/<name>/<name>`) and AppRun puts on the
  library path only the directories of the libraries the host lacks (present: in the loader's cache,
  `ldconfig -p`, a standard library directory or a directory of the caller's `LD_LIBRARY_PATH`), so the
  host's copy of every other one still wins; nothing is written at start (the directories are in the
  read-only image). The GL vendor-neutral dispatch libraries (glvnd: libGLdispatch, libGLX, libGL,
  libEGL, libOpenGL, libGLES*; any member linuxdeploy put into `usr/lib` is moved to the fallback
  set) are one unit, as their packages are built and shipped together: when the host lacks any
  member the AppImage carries, the whole bundled set is supplied, else the host's whole set is used,
  never a mix of the two builds. `MDBRIDGE_APPRUN_DEBUG=1` names the glvnd set, whose copy is used,
  and the copies supplied. *Why:* a host with fontconfig and freetype but no GL library (Rocky Linux
  9 with Xvfb lacks libEGL and fontconfig; containers with X11 but no Mesa) drew with the
  AppImage's font stack and X11 instead of its own. *Tested:* reproduced in an Ubuntu 24.04
  container with fontconfig, freetype, X11 and xcb but no GL / EGL: before, `graphics --json`
  loaded fontconfig, freetype, X11, xcb and expat from `usr/lib/fallback`; now only the glvnd set
  (libEGL, libGL, libGLX, libGLdispatch), the rest from `/lib`; with the host's libGL, libGLX and
  libGLdispatch but no libEGL the whole bundled glvnd set is used. The smoke test checks every
  AppImage run: `graphics --json` and the report of `gui --script` list the libraries the program
  loaded (new: `libraries`, Linux); no fallback copy may be loaded for a library the host has,
  except glvnd members, which must all come from the AppImage when the host lacks a member of the
  set AppRun reports and all from the host otherwise; fontconfig, freetype, X11 and xcb must come
  from the host when it has them. CI asserts the copies used (`--expect-fallback`): none on the
  build machine; glvnd, X11, xcb, fontconfig and freetype on the bare Rocky Linux 9; the glvnd set
  and fontconfig on that system once Xvfb is installed (it brings libGL but not libEGL).
- **PKG-02 `gui --script FILE`: the window driven by an action script** (`src/app/gui/script_runner.*`;
  new, MDATK has none). A JSON list of actions (wait, page, set, type, save, copy_project,
  render_still, screenshot of the window or of every page) runs through the window as a user's
  would (values typed into the field widgets, Enter; Save and Render still are the window's own
  actions), questions are answered with their safe default and an error message fails the action;
  a one-line JSON report and exit code 0 / 1. `--script-output DIR` takes the screenshots. *Why:*
  the smoke test of finished builds (AppImage on Ubuntu and on a bare Rocky Linux 9 under Xvfb, the
  installed Windows program) edits a field, saves, renders a still and photographs every page
  (CI artifacts `gui-screenshots-<platform>`), which the GUI tests (offscreen, build tree) cannot
  show for the shipped programs. The report's path fields (`project`, `file`, `files`, `image`) are
  stored paths; its messages (`problem`, the window's `messages` and `questions`) and stderr show
  paths as the interface does (WN-12: `\` throughout on Windows). *Tested:* `ScriptTests`
  (`gui.script`: exactly the edited line changes on save, a screenshot per page, a failing action
  stops the script, malformed scripts are refused, a failing copy names its target as
  `gui::displayPath` shows it) and `packaging/smoke_test.py --gui`.
- **PKG-03 The Windows Start-menu entry is checked, no file association** (`packaging/windows/mdbridge.iss`,
  CI job `windows`). As MDATK's installer (0.0.4.1 and 0.1.1), MDBridge's registers no file type:
  Windows associates by the last extension only, so `*.mdatk.toml` could only be had by taking over
  every `.toml` file. A project opens with *Open with* (or by dropping it on the window or the
  shortcut): the program takes the file as its argument. *Tested:* CI reads the per-user Start-menu
  entry the installer made, checks that it starts `bin\mdbridge-gui.exe` without arguments, starts
  the entry itself (the interface must still run after 15 s), and runs its target with a project
  argument (`smoke_test.py --gui-exe`: the window opens that project).

## Chemistry: PDB tools, annotation, builder, dictionaries, density fit (milestone 6; expected data)

The chem module's expected data (tests/data/chem, `cli/cli_cases.json`'s pending chem cases) records
MDBridge's behaviour where it deliberately differs from MDATK v0.0.4.1 (docs/specs/m6-plan.md section
5, owner decisions D7, D9, D11 ... D13): the generators patch MDATK on the test side
(`tests/parity/improvements_chem.py`, one function per item). Each entry names its C++ tests; the
command-line cases also run in-process (`Commands.MatchMdatk`, tests/cli/test_commands.cpp, every
case that draws nothing). *Tested (expected data):*
`tests/parity/make_pdbtools_cases.py`, `make_annotate_cases.py`, `make_builder_cases.py`,
`make_dict_cases.py`, `make_density_fit_cases.py` and the `pdb_*`, `build_*`, `dict_*`, `density_*`
cases of `cli_parity.py`. The regenerate job's own tolerance: on a CI runner whose pinned kernels do
not reproduce the reference machine's density-fit flips bit for bit (CI run 45898985841: a few ulps),
the results whose path runs through them are compared with their wider tolerances: Powell's
evaluation counts within 5 %, the rebuilt helices of the other pairings and their `build helix` cases
with D10 (every atom within 0.05 Å, the heavy atoms within 0.01 Å RMSD, the notes' numbers within one
unit of their last printed digit; tests/data/README.md, regenerate_all.py `KERNEL_PROBE`). Until W2-A
those helices were compared with their numbers masked, as MDATK's own closure (four passes of at most
40 evaluations, `_CLOSE_PASSES`, also in 0.1.1) moved by up to 2.8 Å under an ulp; CH-16 and CH-17
make them reproducible within D10 on any kernel.

- **CH-01 Residue numbers below -999** (not fixed in MDATK 0.1.1; 0.1.2 refuses them with the same
  message, report item 088). `_id_columns` wrote `A-1002`, which
  shifted every later column and which MDATK's own reader then refused. MDBridge raises "residue number
  -1002 (A) does not fit the PDB columns (-999 to 9999)" before anything is written (`pdb clean
  --renumber --start=-2000`, `build helix --start=-1002,1`); numbers above 9999 keep MDATK's wrap.
  Cases: `clean` input 16, `helices` `start -1002,1`, `pdb_clean_renumber_below_columns`,
  `build_helix_start_below_columns`. The check is in the writer (`io::writePdb`, so every path that
  writes PDB text has it). Reading a line MDATK wrote that way (`A-1234`, the coordinates one column
  to the right) gives "line 1: residue number -1234 does not fit the PDB columns (-999 to 9999); the
  later columns are shifted" instead of MDATK's "line 1: unreadable coordinates" (only when the
  shifted columns hold coordinates). *Tested:* `tests/io/test_pdb.cpp` (`pdb_cases.json`, now
  generated with improvements_chem; `WriteRefusesWhatDoesNotFitTheColumns`), `tests/chem/
  test_pdbtools.cpp`, `test_renumber_residues` in `test_pdbtools_mdatk.cpp`.
- **CH-02 Wrapped numbers of built helices are reported** (not fixed in 0.1.1; 0.1.2 warns too, 093).
  `build helix --start 9998,1`
  wrapped to `B   0` silently; the build notes end with the renumbering's "WARNING: residue numbers
  above 9999 wrap in the PDB columns". *Why:* the wrap gives a residue the number of another without a
  word, while `pdb clean --renumber` warns of the same wrap. Cases: `helices` `start 9998,1`,
  `build_helix_start_wrap`.
  *C++ (builder, W1-D):* `chem::buildHelix` (src/chem/helix.cpp) names and records its residues with
  W1-A's `chem::convertNames` / `chem::setRecords`, gets CH-01's `PDBError` from `io::writePdb` (no
  check of its own) and appends CH-02's warning after the build notes; tests/chem/test_helix.cpp `HelixCases.WatsonCrickHelices`
  (every `helices` case byte for byte), `HelixGeometry.NumbersOutsideThePdbColumns`.
- **CH-03 `--combine-into` takes one character** (not fixed in 0.1.1; 0.1.2 refuses `XY` too, 089). `XY`
  was accepted, the notes said chain
  XY and the file had X; now `PDBError("chain ids must be single characters")`, as `restore_chains`.
  *Tested:* `pdbtools_cases.json` (`combine_chains` into `XY`, `clean` test call;
  `PdbTools.Operations`), `test_split_and_combine_chains`, cli_cases.json
  `pdb_clean_combine_into_two_letters`.
- **CH-04 CONECT records that cannot be remapped are reported** (not fixed in 0.1.1; 0.1.2 has the same
  note, 090). With repeated input
  serials `--keep-conect` dropped every CONECT record while the note said they were kept; the note is
  "WARNING: dropped N CONECT records: the input's atom serials repeat, so they cannot be remapped".
  *Why:* the note said the opposite of what happened. *Tested:* `clean` of input 9 (`PdbTools.Clean`),
  `test_conect_strip_and_remap`, cli_cases.json `pdb_clean_keep_conect_repeated_serials`.
- **CH-05 2'-deoxy residues with RNA names are DNA** (follows MDATK 0.1.0, `pdbtools._nucleotide`).
  CHARMM's ADE / CYT / GUA and pre-2007 A / C / G on a sugar with C2' and no O2' were renamed as RNA
  (`G5`, `A3`); they are DNA and keep their names (`chem::nucleotide`). *Why:* an RNA name on a DNA
  residue describes another molecule. *Tested:* inputs 12 and 13 of `pdbtools_cases.json`
  (`PdbTools.Operations`, `PdbTools.Clean`).
- **CH-06 A chain end bonded to an unknown residue is no end** (follows MDATK 0.1.0, `_terminals` /
  `_bonded_on`, without its LINK records). A nucleotide whose O3' / P is within 2.0 Å of a PSU or
  5'-GTP beside it in the segment keeps its internal name and gets no 5'-phosphate warning; MDATK
  0.0.4.1 named it as a chain end (`C5`) and warned. *Why:* a nucleotide bonded to its neighbour is
  no chain end. *Tested:* input 11 of `pdbtools_cases.json` (`chem::segmentTerminals`;
  `PdbTools.Operations`, `PdbTools.Clean`).
- **CH-07 SEQRES names have three characters** (follows MDATK 0.0.17, `_seqres_names`, its notes).
  MDATK 0.0.4.1 wrote longer names in four columns (`LDA5   C   A   U`), which shifts the record's
  fixed fields. Longer nucleotide names (LDA5 ...) and MDATK's Amber-style L-DNA LDx are written as
  their CCD component (0DA ...), other long names as UNK with a WARNING (the note's wording: TERM-04). The M2 writer
  `io::seqresLines` and io/pdb/pdb_cases.json still recorded 0.0.4.1's four-character SEQRES of the
  crafted `LONG` residue: W1-A changed both: `chem::seqresNames` chooses the names and
  `io::seqresLines` refuses a name of more than three characters (`PdbError`), and make_pdb_cases.py
  applies improvements_chem, so `seqres_chains` holds the three-character names. *Tested:* inputs 14
  and 15 of `pdbtools_cases.json`, `tests/io/test_pdb.cpp`.
- **CH-08 Mutation specs without a chain read the whole number** (follows MDATK 0.1.0,
  `_MUTATION_RE`): `15G` is residue 15 of the blank chain, not residue 5 of chain 1.
  *C++ (W2-B):* `chem::parseMutations` (src/chem/mutate.cpp) matches 0.1.0's expression by hand on
  code points (Python's Unicode `\s` / `\d`, so `é:5G` and `A:5Ag` read as MDATK reads them; bases
  A C G U as in 0.0.4.1, T stays an error). A residue number beyond 64 bits, which Python reads and
  then does not find, is "cannot read mutation ...". *Tested:* every `parse_mutations` case and the
  `blank` mutations of `builder_cases.json` (tests/chem/test_mutate.cpp `MutationCases.*`),
  `Mutations.OptionsAndErrors`.
- **CH-09 Mutated bases get hydrogens when the old base had them** (owner decision D11; beyond 0.1.1;
  MDATK 0.1.2 adopted it, report item 099: hydrogens from the monomer's ideal geometry, one fit).
  MDATK dropped the old base's hydrogens and added a heavy-atom base, a mixed model. The new base's
  hydrogens come from the builder's ideal templates (`_H_RULES` order, after the heavy atoms, the same
  glycosidic-frame fit), with the note "replaced N hydrogen(s) of the old base (...) with M of the new
  base (...) at ideal positions".
  *C++ (W2-B):* `chem::mutate` takes the new base from `chem::helixTemplate(base, true)` (W1-D's
  templates, so guanine's H21 / H22 as CHD-01 names them) and moves its heavy atoms and, when the old
  base had hydrogens, `baseHydrogenNames(base)` with the one Kabsch fit; a model without hydrogens
  gets none. *Tested:* the `helix_h` and `l_ccd_h` mutations of `builder_cases.json` byte for byte,
  `Mutations.KeepTheFrameAndCompensate` (MDATK's test with the hydrogens checked: bond lengths, order
  after the heavy atoms, the same atom set as a helix built with the new sequence),
  `Mutations.HydrogensOnlyWhereThereWereAndUnknownAtomsKept`.
- **CH-10 Unusable resolutions and spacings are refused first** (density.py unchanged in 0.1.1; 0.1.2
  refuses them too, 094). A NaN
  resolution or a negative spacing ended in numpy's `negative dimensions are not allowed`. `build fit`
  and `density fit`: a non-finite `--resolution` gives "the resolution must be a positive number of Å"
  (zero / negative keep MDATK's "enter the map resolution (Å)" and the project check); `density
  simulate`: any resolution that is not a positive finite number gives that message, a negative or
  non-finite `--spacing` "the grid spacing must be positive" (`--spacing 0` stays the default). The
  library refuses it too: `chem::FitProblem` (so `fitModel`) throws FitError "the resolution must be
  a positive number of Å" for a NaN or infinite resolution, MDATK's message for zero and negative
  ones. *Why:* numpy's message names neither the option nor the problem. *Tested:*
  `DensityFit.NonFiniteResolutionIsRefused`, `DensityFit.ErrorsAsMdatk`, cli_cases.json
  `build_fit_resolution_nan`, `density_fit_resolution_nan`, `density_simulate_resolution_nan`,
  `density_simulate_spacing_negative`.
- **CH-11 Non-finite voxels carry no density in a fit** (RN-30's rule; MDATK-BUG-060; not fixed in
  0.1.1; 0.1.2 reads them as no density and counts them too, report item 091). The fit's
  Gaussian smoothing spread one NaN voxel over 9^3 voxels (a 0.0° fit became 0.1°, the CC changed);
  MDBridge fits a copy with them as 0, centres a local start on the finite voxels (RN-33's level) and
  ends the fit message with "; N non-finite map voxel(s) read as no density". In C++ `chem::FitProblem`
  keeps a copy of the map with them as 0 (`nonFiniteVoxels()` counts them) and `chem::fitModel` adds
  the note; `centreTransform` uses `numerics::densityCentroid`, which skips them (*Tested:*
  `DensityFit.NonFiniteVoxelsCarryNoDensity`, and the `fit_nan.mrc` case of
  `Cases/DensityFitProblem.AsMdatk`; on the command line cli_cases.json `build_fit_nan_voxel`).
- **CH-12 `density fit --save` keeps the project's paths** (MDATK-BUG-006 on the command line; ED-02;
  not fixed in 0.1.1; 0.1.2 keeps them too, report item 087).
  MDATK saved every path absolute; the project file is written with its paths as it had them and the
  fit's density settings, a relative `--map` relative to the project directory, and `--save OTHER` rebases
  the relative paths (Save As). Without `--project` (a new file from `--top` / `--traj`) MDATK's save is
  kept. In C++ the command opens the project in the edit model (`core::ProjectDocument`), sets the
  density fields in one edit and saves (`save()`, or `saveAs()` for another file, which rebases), so
  the file is what the analysis window writes. *Why:* absolute paths break a project that is moved or
  shared with its files (MDATK-BUG-006: data loss). *Tested:* cli_cases.json `density_fit_save`,
  `density_fit_save_as`, `density_fit_save_without_project`, `density_fit_then_placed` (MDATK patched
  by improvements_chem.py `_save_as_written`), in-process by `Commands.MatchMdatk`.
- **CH-13 Missing input files are named** (not fixed in 0.1.1; 0.1.2 names them too, 095). A name that is
  not a file was parsed as PDB text ("no ATOM/HETATM records found ...", without the name); the
  commands report "[Errno 2] No such file or directory: 'x.pdb'" (a directory: "[Errno 21] Is a
  directory") for their inputs and `--chain-reference`; PDB text given to the library is unchanged.
  In C++ an input is `chem::PdbSource::text` or `::file` (a file that cannot be opened throws
  `std::filesystem::filesystem_error`, which the commands report as above); text is never taken for
  a path, so `clean` of text without a title names its FASTA entries `structure` (MDATK used the
  text as a file name when it had no newline). *Tested:* `test_models_header_trailer_and_anisou`,
  `test_clean_end_to_end_from_path`; on the command line cli_cases.json `pdb_clean_missing`,
  `pdb_clean_folder`, `pdb_check_missing`, `pdb_annotate_missing`,
  `pdb_clean_chain_reference_missing`, `build_mutate_missing`, `build_fit_missing_model`.
- **CH-14 No Barnaba** (owner decision D9; DIFFERENCES "No Barnaba"; no MDATK version is followed:
  every MDATK uses Barnaba when it is installed). MDATK's `auto` ran Barnaba when it was installed and
  otherwise the builtin engine, whose stacking note said "install barnaba (pip install barnaba) for
  stacking and non-canonical pairs"; `--engine barnaba` without it failed with that hint.
  `pdb annotate`'s `auto` is the builtin engine; `--engine barnaba` runs it with "WARNING: Barnaba is
  not available in MDBridge; using the builtin detector"; the stacking note has no `pip install
  barnaba` hint; no STACK records, no barnaba citation. *Why:* Barnaba is GPL and never bundled or
  run. *Tested:* the `auto` and `barnaba` cases of `annotate_cases.json`
  (`Annotate.EveryCaseOfAnnotateCases`), `AnnotateMdatk.test_barnaba_records`,
  `test_real_barnaba_annotation`, `test_clean_drops_stale_annotation_master_and_missing_barnaba`,
  cli_cases.json `pdb_annotate_barnaba`; the window: TW-05.
- **CH-15 Reversed residue ranges are errors** (not fixed in 0.1.1; an error in 0.1.2 too, 096, which
  lets RNAdo's model maps keep reversed sides: `parse_ranges(reversed_ok=True)`, for milestone 7's port
  of frames.py). `A:4-1` matched nothing ("the L ranges
  match no nucleotide"); now `PDBError("residue range A:4-1 ends before it starts")`. A residue
  number beyond 64 bits in a range (Python reads any size) is "cannot read residue range ...".
  *Tested:* `ranges` of `pdbtools_cases.json`, `test_parse_ranges`.
- **CH-16 The other pairings' strands are closed by continuation** (owner decision D17; 0.1.1 and 0.1.2
  have MDATK's closure). *What:* MDATK's `_close_levels` started from the levels' poses with O3'-P gaps of
  up to 6.8 Å and ran four passes of at most 40 evaluations (LSMR subproblems at 1e-5, contact pairs
  within 3.8 Å refreshed between passes), so it stopped wherever its path had led: 10-11 different
  results per build over 11 BLAS kernel / thread settings and 1e-14 changes of a start, up to 1.56 Å
  heavy-atom RMSD and 5.1 Å for one atom, torsions up to 174° apart (investigation of 2026-11-27,
  plan D17). MDBridge closes a helix whose levels are not all the reference level by continuation:
  every partner nucleoside starts on its strand's reference pose (the uniform helix of `_helix_fit`,
  closed by its torsions) and moves to its `_level_pose` pose along the rigid transform between them
  (rotation vector about the reference C1' and the C1' shift, both scaled by t), t = 0, 1/10, ..., 1;
  a step whose solve stops on its evaluation limit (1000) or whose contact pairs need more than four
  refreshes is retried as two half steps, recursively down to 1/320 of the interval (those smallest
  steps get 20 000 evaluations and are kept as they end). Every solve has MDATK's variables (rigid
  level moves and per-nucleotide chi change, gamma, beta), scales, residuals (with CH-17) and its last
  pass's contact weight 0.01, TRF with the exact subproblem (2-point differences grouped by MDATK's
  level-span sparsity, then dense; NU-03), ftol = xtol = gtol = 1e-10; the contact pairs within 4.5 Å
  (MDATK's filters) are refreshed before every solve, kept once scored, in (p, q) order, and the solve
  repeats while the set grows; a solve's variables are the move from its start, so TRF's first trust
  radius is 1 in `x_scale`'s units instead of the norm of the start (torsions near 100° let the first
  step of reverse-hoogsteen AAGAAGGAAG jump into a kernel-dependent basin, 2.7 Å apart). `_pair_fit`, `_level_pose` and `_helix_fit` are converged (1e-14,
  5000 evaluations) with MDATK's tie rules. *Why:* a result that depends on the CPU and on 1e-14
  changes is not a model (CLAUDE.md "improve, don't copy bugs"); the owner: "Reliable geometry is
  infinitely more important than runtime." For the Hoogsteen duplex and the triplex the closure also
  keeps consecutive levels stacked (CH-18) and starts from their experimental nucleosides and
  reference poses; with D19 its solves also move every partner nucleoside within its level and restrain
  the pairs, the steps and the levels' tilt to the experiment (CH-18, "D19"). *Result:* with CH-17
  every closure of the expected data converges and lands on the same model whatever the kernel: links
  1.61 Å, their angles C3'-O3'-P 119-121°, O3'-P-O5' 104-105°, no close contacts, hydrogens included
  (hh GAGGAUCA, whose intra-residue O5'-O3' was at 2.93 Å, and the triplex GAGGAUCA, whose strand-1
  pyrimidines had their own C2'-O2 at 2.99 Å, are refused since D19, CH-19). *Tested:* the expected data are
  MDATK patched the same way (improvements_chem.py `_patch_closure`; the column groups and finite
  differences written out with numpy's public API, equal to SciPy's `group_columns` /
  `approx_derivative`), checked for reproducibility before they were recorded (Python, the 8 distinct closures of D19 (Hoogsteen AAGAGAAGGA, AAGA / UUUU, AAGAG, GGGGGGGG,
  AGGAAG; triplex AAGAGAAGGA, AAGAG, GGAGGA) under the pinned Nehalem, the Haswell and the default
  (AVX-512) OpenBLAS kernels and with every solve's start perturbed by a relative 1e-8, two seeds:
  largest heavy-atom RMSD between any two runs 0.0002 Å, largest atom deviation 0.0014 Å, the notes
  equal within their printed rounding (one torsion mean −63° / −62°); before the closure's second
  solve (CH-18 "D19") one perturbed run of AGGAAG ended in another minimum, 0.37 Å away; MDATK's own
  closure under such changes: up to 1.56 Å and 5.1 Å; the figure of the W2-A closures before CH-18 and
  D19, 17 closures: 0.0010 Å / 0.0022 Å);
  C++ `FittedCase/WithinD10OfMdatk` (all 26 rebuilt cases of builder_fitted_cases.json, within D10 of
  the patched MDATK's, the notes equal within their printed rounding) and
  the MDATK counterparts of test_builder.py (`BuilderMdatk.*`, below); on CI runners with other
  kernels the regenerate job compares the rebuilt helices and their command-line cases with D10
  (regenerate_all.py `_closure_problem`).
- **CH-17 The closure's backbone torsion term is continuous** (0.1.1 and 0.1.2 have MDATK's term). *What:* MDATK
  scores each O3'-P link torsion (epsilon, zeta, alpha) by (1 + cos 3θ) · 1.5 + wrap(θ − ref) / 120
  (staggered, tilted towards the 4JRD value); wrap jumps from +180 to −180, so the term jumps by 3
  where θ crosses ref + 180° (epsilon 34°, zeta 114°, alpha 118°) and the least-squares cost is
  discontinuous there. MDATK's reference helices sat next to the jump (hoogsteen: strand 2 epsilon
  +26°, alpha 139°; the triplexes' alpha 113° and 121°) and the closures crept against it: with MDATK's
  term, hoogsteen AAGAGAAGGA's first solve used 20 000 evaluations at alpha 118.000°, and from t = 0.7
  every step, halved down to 1/320, still stopped at its limit (45 min of CPU in C++); a 2° C1 ramp in
  place of the jump left a stiff trough in which hoogsteen GAGGAUCA crept as long. In the strand
  closure (CH-16) MDBridge's tilt is smooth and periodic, a sin d + b sin 2d (d = θ − ref; a =
  0.928955, b = −0.225745, from a + 2b = 1.5 / π and a − b = 2 / √3): MDATK's slope at the reference
  (1/120 per degree) and MDATK's values ±1 at the other staggered positions ±120°, so the three
  staggered wells keep MDATK's preference. *Why:* a discontinuous cost has no minimum where a solver
  stops, so neither continuation nor smaller steps make such a closure reproducible. The reference
  helices' fits keep MDATK's term (owner decision D18): W2-A's refit of them with the smooth term is
  dropped, because its reverse-Hoogsteen helix (69.5° / 3.44 Å) had strands that interpenetrate from
  five levels on (CH-18), and the reference geometry of the Hoogsteen duplex and the triplex is
  CH-18's; the hh reference helix is MDATK's fit (from `_HELIX_START`, MDATK's terms) but scores its
  contacts over twelve levels (CH-18), which moved its torsions from MDATK's (chi change 1.004 →
  −3.578°, gamma 53.39 → 52.58°, beta 172.39 → 170.69°; cost 11.34 → 21.60). *Tested:* as CH-16 (the same expected data;
  `improvements_chem.py` `continuous_link_residuals`, `torsion_tilt`).
- **CH-18 Realistic non-Watson-Crick geometry** (owner decision D18; MDATK 0.1.1 and 0.1.2 have
  the same builder for these builds, so no MDATK version is followed: the design is MDBridge's). *What:* measured against
  experimental structures (docs/reports/2026-11-27-non-wc-geometry.md), only hh's reference helix
  (PDB 4JRD) was realistic; MDATK's (0.0.4.1 and 0.1.1) and W2-A's reference helices of the Hoogsteen
  duplex, the reverse-Hoogsteen and parallel reverse-WC duplexes and both triplexes were unstacked
  (levels 4.7-8 Å apart; experiment about 3.3 Å), because their fit has no stacking term and many
  local minima, scores contacts only between levels 0-2, and the rigid C3'-endo 4JRD nucleotide
  cannot form some of them. MDBridge:
  - *Refuses* RNA builds of the kinds RNA is not known to form: the parallel reverse Watson-Crick
    duplex (Pallan et al. 2007; Habibian et al. 2018), the reverse-Hoogsteen duplex and the
    purine-motif (reverse-Hoogsteen) triplex (formed only when all three strands are DNA, Semerad &
    Maher 1994): `BuildError("pairing reverse-wc: RNA is not known to form the parallel reverse
    Watson-Crick (tWW) duplex; DNA and DNA-RNA hybrid builds of it will come with DNA structure
    building")`, likewise `pairing reverse-hoogsteen` (the reverse-Hoogsteen (tHW) duplex) and
    `triplex reverse-hoogsteen` (the purine-motif (reverse-Hoogsteen) triplex), from `build_helix`
    and as `check_helix`'s one error, after MDATK's own request checks (an unknown pairing, a single
    strand, a triplex on another pairing keep MDATK's errors). The names stay valid (project files,
    `--pairing` / `--triplex` choices): they come back for DNA and DNA-RNA hybrids with DNA structure
    building. `chem::rnaRefusal` names them; the builder window greys them out (TW-07); the command
    line's help says so.
  - *Takes the Hoogsteen duplex (`hoogsteen`) and the pyrimidine-motif triplex (`th`) from RNA
    triple helices*, as hh takes its geometry from 4JRD (D16): the stacked U·A-U and C+·G-C triples of
    the X-ray structures PDB 3P22 (KSHV PAN ENE + A9), 4PLX (MALAT1 ENE), 6SVS (an 11-triple U·A-U
    helix) and 7JNH (a double ENE + A28): 61 U·A-U and 5 C+·G-C levels in 53 steps (data/sources/pdb
    `triplex_levels.tsv`, the `*_triplex_atoms.tsv` extracts, wwPDB CC0; modified residues left out).
    tools/gen_chem_tables.py (`triplex_tables`, pure Python) makes src/chem/triplex_tables.inc: the
    mean triple of each type (generalised Procrustes of the nucleosides: C1', base, sugar), the mean
    step (quaternions summed, moved centres averaged, C1' and base atoms as the report measures) whose
    screw defines the helix frame (triplex 30.40° / 3.021 Å; the duplex's purine and Hoogsteen strands
    30.48° / 3.007 Å), the steps' spreads (axis offsets, tilts, twist 1.85° / 3.06°, rise 0.20 / 0.26 Å),
    the base-plane separation of consecutive levels (3.263 ± 0.070 / 3.270 ± 0.078 Å), the inclination,
    the U·A-U pairs' H-bonds and the partners' pose spreads (10.8° / 9.9°, 0.78 / 0.85 Å per component);
    each molecule's copies counted once (CH-20; before CH-20: 60 U·A-U triples, 52 steps, 30.52° / 3.043
    Å and 30.62° / 2.996 Å, pose spreads 7.4° / 6.7° and 0.53 / 0.57 Å). The builder: each
    strand has its own template nucleotide (the 4JRD sugar and backbone superposed on the strand's
    mean sugar, with its mean base; the bases as `_core_template` puts them, so mismatches and other
    bases work as before); the canonical U·A, U·A-U pairs as in the mean triple; the C+·G and C+·G-C
    pairs as in the mean C+·G-C triple refined so that their H-bonds lie within 2.8-3.1 Å (the 5-triple
    mean has a 2.58 Å N2-O2 bond and a 1.6 Å O6-H41); other canonical pairs (strand-1 pyrimidines' WC
    partners in the triplex) MDATK's H-bond fit on these nucleosides. The reference helix is a
    restrained fit: MDATK's link residuals (MDATK's torsion term) and torsion priors, the screw about
    the experimental one over the steps' spreads, the partner poses about the mean pose over the pose
    spreads, the reference pairs' H-bonds about their experimental means, the stacking (base-plane
    separation of consecutive levels) about the experimental mean, and the contacts of a level with
    itself and the twelve levels after it (those within 6 Å scored, refreshed at each solution and the
    solve repeated while the set grows, as CH-16's closure refreshes its pairs); from five torsion
    starts, the lowest cost kept. The CH-16
    closure of mixed sequences scores the same stacking for every step of these kinds (a step's two
    levels). REMARK 951 names `PDB 3P22 4PLX 6SVS 7JNH`, the build note the source.
  - *Scores contacts over the whole helix:* every reference fit (hh too) scores a level's contacts with
    itself and the 12 levels after it (a turn at 30-42° per level; MDATK: levels 0-2), so a reference
    helix whose strands meet several levels on cannot pass (W2-A's reverse-Hoogsteen refit had 145
    close contacts in AAAAAAAA); the closure and the final notes already checked the whole model.
  - *Notes base pairs without a base-base H-bond:* every build with a partner strand (Watson-Crick
    too) adds "WARNING: N base pair(s) without a base-base H-bond (no N/O donor-acceptor pair within
    3.5 Å): A:6 U · B:6 U, ..." before its closing "Built ..." note (MDATK's list style, eight at most),
    for a strand-1 base and each partner at its level: hh's U·U and C·C mismatches (closest polar atoms
    4.9-5.3 Å) had only the mismatch note (hh builds of other bases than A are refused since D19,
    CH-19; the note stays for the mismatches of the other kinds, e.g. a Hoogsteen G·A).
  - *D19: realistic mixed sequences, the reference fits on the experimental screw* (the review of
    2026-11-27: mixed builds strained C3'-O3'-P up to 127.9° (experiment 119.7 ± 1.1°), stacked
    0.2 Å loose, the Hoogsteen duplex's mixed steps alternated 28.3° / 38.8°, the reference fits sat
    2.7° / 0.12 Å off their screw, the triplex's A N1 - U N3 of the next level was 3.00 Å apart, the
    purine strand's epsilon reached −111°). MDBridge, for the experimental kinds (the Hoogsteen duplex
    and the pyrimidine-motif triplex; every closure now is one of them, CH-19):
    - The reference fit is the mean helix: its screw, partner poses, H-bonds and stacking are
      restrained by the standard errors of the experimental means (spread / √independent steps or
      triples, CH-20) instead of the spreads.
    - Contact walls 0.1 Å outside the report's (`kContactFitExp`: heavy 3.1, N/O 2.7, H-H 2.1, polar H
      1.7, H-heavy 2.0 Å; MDATK's fit walls keep a hydrogen 2.4 Å from heavy atoms, which the
      experimental backbones, hydrogens placed by the builder's rules, do not), and two base atoms of
      different levels do not H-bond: an N/O pair of stacked bases is kept 3.1 Å apart (MDATK: 2.7 Å).
    - The closure (CH-16) moves every partner nucleoside within its level too (a pose offset about
      its C1', restrained by the experimental pose spreads), scores the partners' bases against
      each other but for their pairs' H-bonds, restrains the canonical pairs' H-bonds (U·A: the
      experimental mean ± spread; the others: 2.8-3.1 Å, as the refined C+·G-C pair), every step's
      screw (axis offsets, tilts, twist, rise) about the reference screw over the experimental steps'
      spreads, and every level's tilt off the axis over the inclination's spread, and holds every step
      within the experimental steps' extremes: flat-bottomed walls on each step's twist, rise and
      inclination as the report measures them (the rigid fit of the two levels' C1' and the base atoms
      both residues of a strand have; the level's base plane against that fit's axis) and on each
      strand's stacking, at the extremes of the 53 experimental steps (tools/gen_chem_tables.py
      `triplex_tables`, `TriplexScrew::twistRange` ...: triples 26.9-34.9°, 2.78-3.78 Å, 0.7-14.2°,
      stacking ≤ 3.42 / 3.79 / 3.71 Å; purine and Hoogsteen strands 21.6-37.7°, 2.55-3.93 Å, 3.0-17.1°,
      ≤ 3.42 / 3.71 Å); 0.1° of twist or inclination or 0.01 Å of rise or stacking past an extreme weighs
      as one standard deviation of the other terms. A tighter tilt restraint was tried first and does
      not do it: with the inclination's spread halved or at 0.3 of it, the triplex G14's largest
      inclination went from 17.6° to 18.0° / 18.2° (the level's tilt off the helix axis is not the
      measured inclination, the base plane against the step's own axis). The inclination's mean and
      spread are now measured on the atoms both levels have, as the report does (a U·A-U and a C+·G-C
      level differ in O4 / N4, N6 / O6, N2; the earlier superposition paired the two lists in order):
      9.09 ± 2.05° (triples) and 9.84 ± 2.72° (before: 9.19 ± 1.93° and 9.86 ± 2.71°). It ends with a
      second solve from the end of the path with every nucleotide's torsions back on the reference
      helix's and keeps the lower cost (with a margin of 1e-9): the path alone ended hoogsteen AGGAAG in
      a higher minimum of the purine strand's gamma (cost 31.45, gamma 103°) that a 1e-8 change of a
      start avoided (29.32, gamma 116°; 0.37 Å heavy-atom RMSD, 0.99 Å for one atom); with the second
      solve every start ends in the lower one.
    - The notes give the links' bond angles ("O3'-P links: 1.61-1.61 Å over 18 links (ideal 1.61 Å);
      angles C3'-O3'-P 119.4-120.5°, O3'-P-O5' 103.9-104.6°") and warn of a link outside C3'-O3'-P
      115-124°, O3'-P-O5' 99-108° ("WARNING: N O3'-P link(s) with a strained angle ...": none in the
      expected data).
  *Result* (the report's measures, hydrogens included; docs/reports/2026-11-27-non-wc-geometry.md
  "Final geometry"; experiment, the RNA triple helices' steps, in brackets): uniform Hoogsteen duplex
  31.9° / 3.02 Å, base planes 3.29 Å (30.5° / 3.01 Å, 3.27 Å), triplex 31.4° / 3.05 Å, 3.28 Å (30.4° /
  3.02 Å, 3.26 Å); mixed sequences (AAGAGAAGGA, GAGA..., G14, 32 levels): base planes 3.28-3.35 Å
  (3.06-3.49 Å), links 1.61 Å with C3'-O3'-P 117.1-121.9° and O3'-P-O5' 101.7-105.1° (117.1-124.6°,
  100.2-106.4°; before D19 up to 127.9°), epsilon −171 ... −148° (−188 ... −101°), H-bonds 2.78-3.05 Å,
  stacked-base N/O pairs 3.10 Å or more apart (before: 3.00 Å), no close contacts; every step within
  the experimental extremes (Hoogsteen duplexes / triplexes) of twist (27.6-35.5° / 28.4-34.0°), rise
  (2.74-3.20 / 2.84-3.21 Å), inclination (7.2-14.5° / 5.6-14.2°) and every strand's stacking, at most
  0.006° / 0.0004 Å past one (before the walls single steps were not: twist 35.6° in the triplex G14
  (34.9°), rise 2.73 Å in the 32-level mixed triplex (2.78 Å), inclination 14.7-17.6° there, in the
  triplex AAGAGAAGGA and in G14 (14.2°), strand stacking up to 0.06 Å over the strand's maximum in the
  mixed sequences); hh 41.7° / 3.79 Å, strands stacked 3.59 Å
  (4JRD 42.3° / 3.76 Å, 3.50 Å). The table: docs/reports/2026-11-27-non-wc-geometry.md "Final
  geometry". The uniform helices' twist stays 1.0° (triplex) and 1.4° (duplex) above the
  experimental mean (1.5-2.3 standard errors): without the backbone torsion terms the fit sits on the
  mean screw, but the rigid 4JRD backbone then clashes; the geometry is crystal-derived and the
  solution conformation may differ from it by about 1-3° of twist per step anyway (CH-20). *Why:* a model whose
  levels are 5-8 Å apart is no starting model ("Reliable geometry is infinitely more important than
  runtime ... Fast and wrong serves no purpose"); kinds RNA does not form are no RNA models. *Cost:*
  the reference fits take 0.3 s (Hoogsteen) and 0.4 s (triplex) in C++, once per process; a mixed
  closure 50 s (Hoogsteen AAGAGAAGGA), 75 s (triplex AAGAGAAGGA), 5 min (triplex G14), 36 min
  (Hoogsteen) and 104 min (triplex) for 32 levels while other jobs shared the cores (the exact
  subproblem's QR by row-wise Givens rotations from 200 variables on,
  numerics NU-03); minutes to tens of minutes in Python. *Tested:* the expected data are MDATK patched
  the same way (improvements_chem.py `_patch_ch18`, `exp_fit`, `table_pose`, `hbond_note`,
  `_patch_closure`'s offsets, pair, step, tilt and wall terms; reference cases with `x`, `twist`, `rise`,
  `torsions` of one fit); C++ `FittedCase` (every rebuilt case, D10), the MDATK counterparts run on the
  kinds still built with the refusals checked (`BuilderMdatk.*`),
  `BuilderGeometry.ExperimentalKindsMatchTheRnaTripleHelices` (uniform A14 and mixed sequences of
  both kinds, hh A14: every step, link and stacked pair against the experimental ranges, the steps'
  twist, rise, inclination and stacking within 0.05° / 0.005 Å of the tables' extremes, the uniform
  helices against the experimental means; no close contacts), `TriplexGTractMatchesTheRnaTripleHelices`
  (the triplex G14, 5-7 minutes; the 32-level mixed sequences take 35-105 minutes and are checked by
  the report only), `BuilderGeometry.PairsWithoutABaseBaseHbondAreReported`,
  `ToolTests::builderGreysOutWhatRnaDoesNotForm`, the cli cases `build_helix_reverse_wc`,
  `build_helix_reverse_hoogsteen`, `build_helix_purine_triplex` (refused) and `build_helix_hoogsteen`.
- **CH-19 Sequences a built kind cannot pair are refused** (owner decision D19; MDATK 0.1.2 still builds
  them, so no MDATK version is followed). *What:* MDATK builds a Hoogsteen duplex or a pyrimidine-motif
  triplex with U or C on strand 1, whose Hoogsteen edge the partner (the third strand) should pair with,
  placing the partner from the reference pair and noting "a strand-1 pyrimidine has no purine
  Hoogsteen edge" (the review: hoogsteen U14 rises of 0.7-2.6 Å, inclination 36°; triplex U8 base
  planes 3.68 Å), and builds hh (the poly(rA) duplex of 4JRD) of any bases (U·U, C·C levels without a
  base-base H-bond). MDBridge refuses them, naming the positions (eight at most, then " ..."):
  `BuildError("pairing hoogsteen: strand 2 pairs with the Hoogsteen edge of strand 1, which must be a
  purine (A, G); strand 1 has U or C at 3:U, 6:C")`, `"triplex hoogsteen: the third strand pairs with the
  Hoogsteen edge of strand 1, which must be a purine (A, G); strand 1 has U or C at 3:C"`, `"pairing hh:
  the parallel duplex of PDB 4JRD has A·A pairs only; other bases at 2:G·U, 5:C·A"`, from `build_helix`
  and as `check_helix`'s one error, after MDATK's request checks and CH-18's refusals
  (`chem::sequenceRefusal`). Mismatched partners of strand-1 purines are still built and reported.
  The command line's help says which bases each kind takes; the builder window reports the error on
  *Check* and *Write*. Also: the purine-motif triplex's refusal says "DNA builds of it will come" (it
  forms only with three DNA strands; the hybrid wording is the duplexes'). *Why:* a Hoogsteen pair needs
  a purine's Hoogsteen edge; a model of pairs that do not exist is no starting model. *Tested:*
  `BuilderGeometry.SequencesAKindCannotPairAreRefused`, `BuilderMdatk.PairingMismatchesMessagesAndErrors`,
  the error cases of builder_fitted_cases.json (hoogsteen, hh and triplex GAGGAUCA, triplex AAUAG, hh
  AAAA / AACA), builder_cases.json's `check_helix` messages and the cli cases
  `build_helix_hoogsteen_pyrimidines`, `build_helix_hh_not_a` (improvements_chem.py `sequence_refusal`).
- **CH-20 The experimental statistics count each molecule once; crystal and solution** (owner decision
  D19). *What:* the RNA triple helices are crystal structures with several copies of one molecule in
  the asymmetric unit (3P22: four, repeating to 0.1-0.2°; 4PLX: three; 6SVS: two), which CH-18 counted as
  independent steps. tools/gen_chem_tables.py now counts a site (entry, Watson-Crick and Hoogsteen
  residue numbers) once: weighted means, spreads over the sites' means (data/sources/pdb/README.md); 24
  independent steps of 53, 28 U·A-U sites of 61 triples. The selection is reproducible
  (`tools/select_pdb_triplexes.py`, which also found 4PLX C75·C38-C15, missing before: 61 U·A-U and 5
  C+·G-C triples, 53 steps). The means: triplex 30.40° / 3.021 Å (CH-18's 30.52° / 3.043 Å), duplex
  30.48° / 3.007 Å (30.62° / 2.996 Å), base planes 3.263 / 3.270 Å; the spreads: twist 1.85° / 3.06°,
  rise 0.20 / 0.26 Å, pose spreads 10.8° / 0.78 Å and 9.9° / 0.85 Å (CH-18's 7.4° / 0.53 Å and 6.7° /
  0.57 Å, dominated by 3P22's copies). End-of-run and lattice-contact steps were checked: leaving them
  out moves no mean by its spread (at most 0.86° twist, 0.05 Å rise), so all are used. The physical
  checks stay strict (contacts, H-bonds, link lengths and angles, stacking; CH-18 "D19"); twist and
  rise are crystal values: the reference fits keep the crystal means as targets, the closure's steps
  and the tests use the spreads. The notes and docs say that the geometry is crystal-derived: the NMR
  structures differ (2M8K 33.0° / 3.36 Å, base planes 3.48 Å; the hTR pseudoknots 28.7° / 3.72 Å), and
  the solution conformation may differ. No triplex or Hoogsteen duplex has both a crystal and a
  solution structure in the PDB, so the difference was measured on duplexes solved both ways, with one
  method (`tools/crystal_solution/`, docs/reports/2026-11-28-crystal-vs-solution.md). The purine-rich
  RNA·DNA hybrid r(GAAGAGAAGC)·d(GCTTCTCTTC), crystal 404D (Conn et al. 1999) against NMR 1RRD (Gyi
  et al. 1998), is twisted 1.5° less in the crystal (2.6° in the interior), with rise +0.16 Å. The
  Dickerson-Drew dodecamer differs by +0.4° (−1.4° in the interior), and an A-RNA with tandem G·U pairs
  (2G3S against 1EKD) by +1.8°. So the solution conformation may differ by about 1-3° of mean twist
  and up to about 0.2 Å of rise, in either direction. Crystal end steps are 2-4.5° more twisted than
  the crystal's own centre (packing); the NMR ends are not. The 3-5° of Istrate et al. 2019 compares
  HNA·RNA duplexes of different sequences. Step-to-step variation is not smaller in the crystals.
  *Why:* copies of one molecule are not independent measurements (the owner: "Exotic geometry with
  only crystallographic data should be handled while bearing in mind that its native solution
  conformation may differ somewhat from what it adopts under crystallization"). *Tested:*
  regenerate_all.py `chem_tables` (src/chem/triplex_tables.inc, byte for byte) and the builds
  (CH-18).
- **CH-21 The C+ of a G·C+ Hoogsteen pair is the CCD's N3-protonated cytidine CH** (owner decision D19;
  MDATK 0.1.2 still writes plain C). *What:* MDATK writes the cytidine of a G·C+ Hoogsteen pair (the
  Hoogsteen duplex's C opposite G, the triplex's third-strand C in a C+·G-C triple) as plain C, N3
  unprotonated, and notes "the cytosine is written as plain C (N3 unprotonated); protonate N3 (C+) for
  the force field or restrain the pair". MDBridge writes it as the wwPDB CCD's N3-protonated cytidine
  `CH` (code, parent C and the proton's name `HN3` from the CCD entry: data/sources/ccd
  `protonated_cytidine_*.tsv`, tools/gen_chem_tables.py `protonated_cytidine` checks that CH is C and one
  hydrogen on N3, src/chem/component_tables.inc), with hydrogens its HN3 (placed as the builder places
  N-H: on the bisector of N3's ring bonds, 1.01 Å; before the base hydrogens, as the CCD orders it; the
  contact report treats it as the H-bonded hydrogen it is). Without hydrogens the residue is still CH:
  a residue name gives the chemical component, whose hydrogens a heavy-atom file leaves out as it does
  every other residue's; writing C would describe the unprotonated cytidine the pair cannot have. With
  `--scheme pdb` CH is a HETATM residue, as wwPDB files write modified residues; an L build keeps plain
  C (0C; the CCD has no N3-protonated L-cytidine) with MDATK's note and says so. The note: "2 G·C+
  Hoogsteen pair(s): the cytosine is N3-protonated (C+), residue CH (the CCD's N3-protonated cytidine,
  with HN3); at neutral pH the pair is weak: restrain it for the simulation" (without hydrogens "HN3
  comes with the hydrogens"); check_helix's info "... written as CH, the CCD's N3-protonated cytidine
  (HN3 with the hydrogens; L: plain C; ...)". *Why:* the owner: "Use the CCD code for protonated
  cytosine, CH. If a downstream program can't read it, we will address it when that program is used. We
  should start out using CCD standards." Programs that read only A / C / G / U do not take CH for a
  nucleotide (MDATK's name-based recognition among them); MDBridge's own tools read it (CH-22). *Tested:*
  `BuilderGeometry.ProtonatedCytidinesAreTheCcdsCh`, `BuilderMdatk.TriplexThirdStrand`,
  `PairingsBuildTheIntendedPairs`, the rebuilt case hoogsteen AGGAAG with hydrogens (improvements_chem.py
  `plus_note`, `convert_names_ch`, `_residue_atoms`).
- **CH-22 MDBridge's tools read the CH they write** (owner decision of 2026-11-28: "fix the CH recognition now"; MDATK
  0.0.4.1 to 0.1.2 do not know CH). *What:* MDATK's name-based nucleotide recognition
  (`parse_residue_name`) knows A / C / G / U in its naming schemes and aliases only, so a file with the
  builder's C+ (CH, CH-21) read back loses that residue: `pdb check` leaves it out of the chain's
  sequence and chirality count, the base-pair detector, annotation and secondary structure skip it, the
  sequence panels show X and `mutate` refuses it. MDBridge reads the CCD's modified ribonucleotides that
  it writes as their parent: io::parseResidueName gives CH as a D-RNA C and keeps the CCD code
  (`ResidueName::component`). The table is generated from the CCD entry (data/sources/ccd
  `protonated_cytidine_components.tsv`: code, `mon_nstd_parent_comp_id` C, a released RNA-linking
  component; tools/gen_data_tables.py `kIndModifiedRibonucleotides`), never written by hand. Every
  reader of residue names goes through it or that table: `pdb check` (sequence, chirality count, not an
  "other residue"), `pdb clean` / `to_lrna` and the residue-name schemes (a D CH keeps its name in every
  scheme: it is the chemical component, not a scheme's spelling of C; an L one takes 0C's names, as the
  CCD has no L form), annotate and the base-pair detector (CH is a C), `mutate` (CH -> G writes G and
  drops HN3 with the old base), the selection
  macros (`nucleic` and the nucleic atom sets include CH), the molecule renderer's residue classes
  (render::molecule baseLetter) and the sequence panels (render::oneLetter). Decided to leave as they
  are: the energy parameters (CH matches no force-field template, so its atoms take the Amber types of
  AN-26, as other modified nucleotides do; a C template would miss HN3 and the +1 charge) and the
  Amber workflow's tleap preparation helper (MDATK's `prep_pdb.py`, verified by checksum: tleap has no
  C+ template, so renaming CH to C there would silently neutralise it; milestone 7 ports the workflows).
  *Why:* the builder writes CH (CH-21), so its own tools must read it. *Tested:*
  `BuilderGeometry.ProtonatedCytidinesReadBackAsC` (a G·C+ Hoogsteen helix with hydrogens: `pdb check`
  gives the partner sequence UCCU, no other residues and "0 L and 8 D nucleotides"; annotate's SEQ
  record; the amber scheme keeps CH; mutating CH to G drops HN3), `BuilderMdatk.LPairingsAreMirrorImages`
  (the D builds' chirality count includes their CH), `Pdb.ParseResidueName` (CH and its non-names CH5,
  RCH ... in the generated cases, improvements_nucleotides.py `parse_residue_name`),
  `AtomSelection.ProtonatedCytidineIsNucleic`, `MoleculeGeometry.NamesAndLetters`,
  `Shading.OneLetterNeedsABackbone`.
- **CH-23 The sources of a helix are chosen in one place** (follows MDATK 0.1.3, `citations.helix_resources`;
  milestone 8). *What:* the command line and the builder window cited the RNA triple helices of PDB 3P22,
  4PLX, 6SVS and 7JNH (`pdb-triplexes`, D19) for a Hoogsteen duplex or a pyrimidine-motif triplex, but the
  planner's structure-builder step cited only the Arnott A-RNA fibre and PDB 4JRD (its own copy of the rule,
  written before D19). Now all three take the resources from `core::citations::helixResources(pairing,
  triplex)` (Lua `mdb.citations.helix_resources`): `arnott-arna`; with another pairing or a triplex also
  `pdb-4jrd`; with the Hoogsteen duplex or the pyrimidine-motif triplex also `pdb-triplexes`. MDATK 0.1.3
  names its resource `rna-triplex-crystal`; MDBridge keeps `pdb-triplexes` (same four references), which
  project step logs already hold. Its `arna-crystal` resource (the 13 crystal structures of its new
  Watson-Crick unit) came with that unit (CH-26): a Watson-Crick duplex or single strand cites `arnott-arna` and
  `arna-crystal`. *Why:* a step that builds from the triple helices must cite them wherever it runs.
  *Tested:* `Citations.HelixResources`, `AmberMdatkTests.AmberBuildChecksProtonatedCytidines` (the step's
  resources), the workflow cases (`tool:structure-builder:pairing=hoogsteen`; improvements_workflow.py
  `resources_ch23`).
- **CH-24 The Amber path reports the CH it cannot build** (follows MDATK 0.1.3, MDATK-BUG-114; milestone 8).
  *What:* MDBridge writes the C+ of G·C+ Hoogsteen pairs as the CCD's CH (CH-21) and reads it (CH-22), but
  AmberTools' RNA libraries have no CH unit, so tleap fails on such a model or, with a renamed residue,
  builds a neutral cytidine. MDATK 0.1.3 reports it at every step of the Amber path; MDBridge now does too:
  - `pdb clean --scheme amber` (`chem::convertNames`) and `build helix --scheme amber` keep CH and warn:
    "WARNING: 4 N3-protonated cytidine(s) (B:1-4) keep the CCD name CH (C+, with the N3 hydrogen HN3):
    AmberTools' RNA libraries (OL3 and the others) have no CH unit and tleap cannot build one; load a library
    with a CH unit (or map CH onto one with addPdbResMap)". The other schemes say nothing: CH is their own
    name for the component (MDATK 0.1.3 adds an info for them too).
  - `pdb prep` keeps CH (never renamed to C, which would drop the charge unnoticed; WG-25 i) and prints
    after its summary "WARNING: kept 11 N3-protonated cytidine(s) CH (C+): B:1, ... B:8 ...; tleap needs a
    unit named CH (AmberTools' RNA libraries have none)".
  - The amber-build step checks its structure, the input file or the helix the structure-builder step
    plans (its port data now carries `protonated_c`, the count of `chem::protonatedCytidines`, Lua
    `mdb.chem.protonated_cytidines`): an error "model.pdb has 3 N3-protonated cytidine(s) CH (B:1-2, B:4):
    AmberTools' RNA libraries (OL3 and the others) have no CH unit, so tleap cannot build them: list a
    library with a CH unit under Force field (or map CH onto one of your units with addPdbResMap under 'Leap
    commands before loadpdb')" (keys extra_libs, leap_before_load); an info when an own library has a CH
    unit or the leap commands map CH; a warning when a listed library cannot be read yet.
  MDATK 0.1.3 writes CH only with hydrogens and suggests building without them; MDBridge writes CH with and
  without hydrogens (CH-21, the owner's decision), so its messages ask for a library. MDATK 0.1.3's warning
  for L residues named CH does not apply: MDBridge gives an L CH 0C's names (CH-22). *Why:* a model the
  Amber build cannot build should be said so before the script runs. *Tested:*
  `BuilderGeometry.ProtonatedCytidinesAreReportedForAmber`, `PrepPdb.ProtonatedCytidinesAreKeptAndReported`,
  `AmberMdatkTests.AmberBuildChecksProtonatedCytidines` (file, own library, addPdbResMap, unread library,
  the planned helix D and L); the expected data apply the same patches (improvements_chem.py
  `protonated_amber_warning`, improvements_workflow.py `protonated_cytidines`, `_protonated_issues`).
- **CH-25 Strained link angles are reported for every build** (follows MDATK 0.1.3 `_link_angle_notes`,
  MDATK-BUG-111; milestone 8). *What:* D19's warning of O3'-P links with a strained angle (C3'-O3'-P outside
  115-124°, O3'-P-O5' outside 99-108°) was part of the rebuilt helices' geometry notes only; the
  Watson-Crick helices and single strands now get it too, before the closing "Built ..." note
  (`helix_detail::strainedLinkNote`, one function for both). MDBridge keeps its own limits (the RNA crystal
  structures' extremes, D19) where MDATK 0.1.3 warns outside 119.7 ± 5° and 104.0 ± 5°, and its own
  wording. The Watson-Crick helices (the Arnott unit: C3'-O3'-P 119.4°, O3'-P-O5' 102.0°; since CH-26 the
  crystal-derived unit: 120.2°, 104.6°, the G·U wobble's moved links 102.8-106.2°) give none, so no expected data
  change.
  MDATK 0.1.3's other new warning of 111, base pairs without a base-base H-bond, MDBridge has had since
  CH-18 (for every build with a partner; MDATK 0.1.3 adds the closest distance in brackets, MDBridge names
  the pairs only). *Tested:* `BuilderGeometry.StrainedLinkAnglesOfEveryBuild` (the message, the limits,
  Watson-Crick duplex, wobble and single strand without it).
- **CH-26 The Watson-Crick A-RNA unit is derived from crystal structures; the G·U wobble has no contacts**
  (follows MDATK 0.1.3, MDATK-BUG-115, for the unit, its screw, REMARK 951 and the `arna-crystal` resource; the G·U
  wobble is MDBridge's own improvement; owner decision of 2026-12-05 on docs/specs/mdatk-0.1.3-audit.md item 115:
  port the unit and fix its G·U caveat; milestone 8). *What (the unit, as 0.1.3):* every Watson-Crick duplex, single strand and mutation template is
  MDATK 0.1.3's repeat unit, the mean nucleotide of the 95 Watson-Crick paired, stacked steps of 13 RNA duplex
  crystal structures at 0.95-1.2 Å on the screw that fits them best (twist 33.25°, rise 2.655 Å), regularised to
  their mean bond geometry and step / pair distances, with the Arnott C1' and bases moved rigidly onto it, in place
  of the Arnott fibre monomer on its 11-fold screw (32.7°, 2.81 Å), which put C6 / C8 of a nucleotide 0.3 Å too
  close to C2' of the one before (H2'(i)-H6/H8(i+1) 1.57-1.70 Å: 22 close contacts with hydrogens in a 12-bp
  duplex, 11 in a single strand). REMARK 951 reads "CRYSTAL A-RNA MONOMER, TWIST 33.25 DEG, RISE 2.655 A, HELIX
  AXIS Z"; the builder window's hint names the unit (0.1.3's text). The unit is derived, never written by hand:
  `tools/extract_pdb_arna.py` cuts the 13 entries (CC0; atoms, cells, the REMARK 290 operators; 9EN6's from its
  space group) into data/sources/pdb, and `tools/derive_arna_unit.py` (MDATK 0.1.3's tool, ported to read them;
  step `arna_unit` of regenerate_all.py) writes `src/chem/arna_unit_tables.inc`: the unit, the wobble and the
  crystal statistics; with `--native-kernels --json` it writes MDATK 0.1.3's `tools/arna_unit.json` byte for byte.
  Every Watson-Crick build cites `arna-crystal` (the 13 primary citations; `core::citations::helixResources`,
  CH-23). The other pairings and the triplexes keep the Arnott bases on their nucleotides (helix_fit.cpp
  `arnottTemplateAtoms`, as 0.1.3's `_core_template`): their builds do not change. MDATK 0.1.3's chimera segments
  and B-DNA have no counterpart in MDBridge yet. *What (the G·U wobble, MDBridge's):* 0.1.3 turns the bases of a
  G·U pair in their plane about C1' (G -11.8°, U 8.7°), which turns each base against its own sugar: U's C6 comes
  2.87 Å from its own O5' (H6 1.84 Å) wherever the pair is (the audit saw it at a 3' end, where it was the only
  wobble), and beside a stacked purine of the other strand G's minor-groove edge 2.95-2.97 Å from it; all 120
  neighbourhoods of a G·U or U·G pair (the six pair types on either side, both helix ends, 5'-OH and
  5'-phosphate) have a contact. In the crystal G·U pairs (6 in the same 13 structures) the bases keep their
  sugars (U C6-O5' 3.14-3.31 Å, O4'-C1'-N1 106-109°) and the nucleotides move. No pair of in-plane turns clears
  every contact (the best leaves 0.06 Å); turns about the glycosidic bonds too shorten O6-N3 to 2.64 Å (-2.2 SD).
  So MDBridge moves each wobble base by an in-plane turn about C1', a turn about its glycosidic bond and a turn of
  its whole nucleotide about the line from its P to the next P (which keeps both O3'-P links; only the angles at
  the P change), the six turns fitted by the generator (`fit_wobble`) to the crystal pairs' G O6-U N3, G N1-U O2,
  C1'-C1' and glycosidic angles with every atom of the wobble residues, hydrogens included, 0.05 Å outside the
  contact report in all 120 neighbourhoods: G -9.3° / -7.8° / -1.7°, U 4.4° / -0.1° / 2.3°. *Result:*

  | G·U pair (crystal mean ± SD of the 6 pairs) | MDATK 0.1.3 | MDBridge |
  |---|---|---|
  | neighbourhoods with a close contact (of 120) | 120 (least margin -0.131 Å) | 0 (least margin +0.048 Å) |
  | U C6-O5' (crystal 3.14-3.31 Å) | 2.87 Å | 3.05 Å |
  | U H6-O5' (limit 1.9 Å) | 1.84 Å | 2.02 Å |
  | G O6-U N3 (2.80 ± 0.08 Å) | 2.82 Å | 2.78 Å |
  | G N1-U O2 (2.88 ± 0.08 Å) | 2.94 Å | 2.89 Å |
  | C1'-C1' (10.50 ± 0.13 Å) | 10.63 Å | 10.61 Å |
  | lambda G / lambda U (42.8 ± 2.4° / 67.5 ± 3.3°) | 43.0° / 63.4° | 43.5° / 61.6° |
  | U O4'-C1'-N1 (crystal 106-109°) | 100.4° | 104.5° |
  | O3'-P-O5' of the moved links | 104.6° | 102.8-106.2° |

  The wobble note says what is moved: "... approximate wobble geometry (bases turned about C1' and their glycosidic
  bonds, nucleotides about their P-P line; CH-26); minimise before production". *Why:* the Arnott unit is 2-4 SD
  from the crystal structures on the sugar-base contacts, C1'-C1', the sugar amplitude, three of five Watson-Crick
  H-bonds and the stacking, and its H2'...H6/H8 contacts are clashes (docs/specs/mdatk-0.1.3-audit.md, item 115);
  0.1.3's wobble leaves U against its own phosphate. *Tested:* the generator (the wobble fit refuses a contact;
  the unit's constants equal 0.1.3's); `BuilderGeometry.WatsonCrickStepsMatchTheCrystalStructures` (every step
  within one SD of the crystal C2'-C6/C8 and H2'-H6/H8, D and L, no contacts with and without hydrogens),
  `WatsonCrickPairsAndSugarsMatchTheCrystalStructures` (pucker, chi, C1'-C1' within one SD, the Watson-Crick
  H-bonds within two, links 1.60 Å / 120.2° / 104.6°, heavy atoms independent of hydrogens, single strand = strand
  one), `TemplateBasesAreTheArnottBasesMovedRigidly`, `WobblePairsMatchTheCrystalStructuresWithoutContacts` (all
  120 neighbourhoods and the audit's 3'-end case: no contact, U C6-O5' >= 3.0 Å and H6-O5' >= 1.9 Å, the pair
  within two SD of the crystal pairs, links unstrained), `BuilderMdatk.ContactReportIncludesHydrogensAndCloseHeavyAtoms`
  (0.1.3's version), `Citations.HelixResources`; the expected data (builder_cases.json and the `build_*` cases)
  from MDATK 0.0.4.1 patched with the unit and the wobble (improvements_chem.py `_patch_arna_unit`, `wc_template`,
  reading the generated tables; improvements_citations.py, improvements_workflow.py and improvements_gui.py's
  builder window: `arna-crystal`). With the new helix as its model, the density fit case started from the
  identity (start CC -0.03, the model half outside the map) ends on a flat surface at CC 0.1328 against MDATK's
  0.1338: its pose stays within D10's tolerances, its CC is compared within 2e-3 (`DensityFitProblem.AsMdatk`).
- **W1-A: the PDB tools in C++** (`src/chem/pdbtools.cpp`, `chem/pdbtools.hpp`; milestone 6 W1-A).
  Every function of MDATK's `pdbtools.py` (section 1.1 of the plan) with CH-01, CH-03 ... CH-07,
  CH-13 and CH-15; byte for byte with every case of `pdbtools_cases.json`
  (`tests/chem/test_pdbtools.cpp`) and 31 counterparts of MDATK's `tests/test_pdbtools.py`
  (`test_pdbtools_mdatk.cpp`; the embedded-copy test comes with milestone 7; the command-line test's
  commands came with W2-C, cli_cases.json's `pdb_*` cases). The generator's `clean` cases with a
  chain reference now record which input was the reference (one case named input 2 for input 0).
- **W1-B: the base-pair annotation in C++** (`src/chem/annotate.cpp`, `chem/annotate.hpp`; milestone
  6 W1-B). MDATK's `annotate.py` (section 1.2 of the plan) on io's PDB model with the builtin detector
  the `basepairs` analysis uses (`chem::PairDetector`, unchanged; no code moved), D13 and CH-14 (D9):
  `auto` and `barnaba` are the builtin engine (`engine` is always "builtin"), `barnaba` adds
  "WARNING: Barnaba is not available in MDBridge; using the builtin detector" right after the read
  notes, before the engine's notes; no STACK records; the stacking note without the pip hint. A file
  is read through `PdbSource::file` (CH-13; its text through the new `io::readPdbFileText`, the same
  strict UTF-8 as `io::readPdbFile`). Byte for byte with every case of `annotate_cases.json` (216
  option cases and 5 Structure cases, `tests/chem/test_annotate.cpp`) and 8 counterparts of MDATK's
  `tests/test_annotate.py` (the Barnaba tests check the builtin engine with the warning; the
  command-line test checks the library call; the command and its step log came with W2-C,
  cli_cases.json's `pdb_annotate*` cases).
- **W2-B: base mutations and the fit to a map in C++** (`src/chem/mutate.cpp`, `chem/mutate.hpp`,
  `src/chem/fit_to_map.cpp`, `chem/fit_to_map.hpp`; milestone 6 W2-B). MDATK's `parse_mutations`,
  `mutated_name`, `_partners` (W1-B's `chem::PairDetector`), `_swap_base`, `mutate`, `_atom_element`,
  `model_atoms` and `fit_to_map` (section 1.3 of the plan; `transform_pdb_text` is M2's
  `io::transformPdbText`, the fit W1-E's `chem::fitModel`) with CH-08, CH-09, CH-10 and CH-11. The
  Kabsch rotation of `mdatk.spatial.kabsch` (weights 2, 2, 1, 1 on C1' and the glycosidic frame) is
  computed with MDBridge's own `core::svd3x3` where MDATK called LAPACK; the other arithmetic in
  NumPy's order. The text of a fit is the input with only the coordinates changed; an input whose atom
  records lack fixed-column coordinates (ChimeraX lines the reader repairs, columns shifted) is
  rewritten through `chem::writePdb` with CONECT kept and ANISOU dropped, as MDATK does. *Tested:*
  tests/chem/test_mutate.cpp: all 32 `mutate` cases of `builder_cases.json` byte for byte (the test
  accepts a coordinate within 0.0011 Å where Kabsch's last bits would flip a rounded digit, and counts
  such lines: none), the fits of `builder_fitted_cases.json` within D10 (coordinates within 0.002 Å
  of MDATK's, CC within 1e-3, notes equal), and the counterparts of MDATK's
  `test_mutations_keep_the_frame_and_compensate` (with CH-09), `test_l_rna_mutation_keeps_l_names_and_chirality`,
  `test_mutation_options_and_errors`, `test_global_fit_recovers_the_pose`,
  `test_local_fit_and_anisou_rotation` and the DNA-partner and altloc part of
  `test_negative_start_empty_partner_dna_partner_and_altlocs`. `make_builder_cases.py` gained one fit
  case (`shifted`: the fused residue field one column wide, an ANISOU and a CONECT record) for the
  rewrite path, which none of the recorded cases reached.
- **D13 (milestone 6): the program named in written records** (as CMD-08): `REMARK 950 MDBridge
  BASE-PAIR ANNOTATION` and `REMARK 951 MDBridge IDEAL ...`; every other byte as MDATK writes it.
  Messages that name the program say `mdbridge` ('mdbridge pdb clean', 'mdbridge density fit --save').
  *C++:* the Watson-Crick helix header (`chem::buildHelix`, `REMARK 951 MDBridge IDEAL A-FORM RNA`),
  tests/chem/test_helix.cpp.
- **D7 (milestone 6): PubChem**: `dict pubchem` reads the PUG REST root from
  `MDBRIDGE_PUBCHEM_URL` when it is set (default PubChem's); the command-line cases use a stand-in
  server on 127.0.0.1 (cli_parity.py `PubchemStandIn`). In C++ the request logic and MDATK's messages
  are the commands library's (`app::fetchPubchemSmiles`, src/app/commands/pubchem.cpp) and the
  transport is the `mdbridge` program's Qt Network (src/app/pubchem_qt.cpp: the system's proxy
  settings, the loopback never proxied, the timeout for the whole request where urllib's applied to
  each socket operation); `chem` never touches the network, and a program without the transport
  (`mdbridge_commands_cli`) says "PubChem lookups need the mdbridge program". Where MDATK crashed on
  an answer whose `Properties` are no list of objects (a TypeError / AttributeError traceback),
  MDBridge reports "PubChem returned an unreadable answer". The request names MDBridge in its
  User-Agent ("MDBridge dict pubchem"; MDATK: "MDATK dictionaries.py"). *Tested:* the 11
  `dict_pubchem_*` cases of cli_cases.json against the `mdbridge` program and the Python stand-in
  (cli_parity.py), and in-process with tests/cli/test_commands.cpp's own stand-in transport
  (`pubchemStandIn`: the same answers; "Connection refused" for any other root).
- **Automatic density fit before rendering** (milestone 6 W2-C; retires milestone 4's D9): a shown
  map without a placement is fitted before the video (the first tenth of its progress) and the preview
  when `auto_fit` is on, MDATK's `ensure_density_fit` (src/app/commands/density_pipeline.cpp); a failed
  fit is "WARNING: density map not drawn: <reason>" and the figure is drawn without the map. The
  placement is not saved. improvements_render.py no longer patches it (`_d9_no_density_fit` is gone,
  so the render data no longer lists D9). *Tested:* cli_cases.json `render_density_auto_fit`,
  `RenderCommands.FfmpegPathIsNotUsedAndTheDensityMapIsFitted`.
- **W2-A: the other pairings and triplexes in C++** (`src/chem/helix_fit.cpp`, `helix_internal.hpp`;
  milestone 6 W2-A; with CH-18 the experimental kinds and the refusals). MDATK's 4JRD nucleoside
  (`_core_template`, on CHD-02's frame), `_pair_fit`, `_reference_level`, `_contact_pairs` (over 12
  levels, CH-18), `_fit_residuals` and `_helix_fit` (hh's reference helix from `_HELIX_START`; the
  Hoogsteen duplex's and the triplex's CH-18's restrained fits; cached per kind), `_level_pose`,
  `_close_levels` (CH-16, with CH-17's torsion term and CH-18's stacking), `_strand_heavy`,
  `_residue_atoms`, `_turn_terminal_hydroxyls`, `_axis_frame` and the notes (`_model_notes`,
  `_geometry_notes`, `_close_contacts`, `_torsion_note`: circular means, as MDATK's)
  behind `chem::buildHelix`, so `build helix --pairing / --triplex` and the builder window build them
  (TW-07). MDATK's arithmetic where it is plain (in NumPy's order), the fits through
  `numerics::leastSquares` (TRF, exact subproblem; NU-03 for the closure) and `numerics::queryPairs`,
  the 3 x 3 and k x 3 SVDs through `core::svd3x3` / `svdRows3`. `HelixOptions::reporter` gives a
  fitted build progress and cancellation (`core::Cancelled`, checked after every least-squares
  iteration), `HelixOptions::threads` the finite differences' threads (the result does not depend on
  their number). The caches (`_pair_fit`, `_level_pose`, `_helix_fit`) are shared and locked, so
  builds may run on several threads. *Runtime* (C++, four threads, D19's closure): a uniform helix
  0.3-0.5 s (the reference fit, once per process), a mixed one 50-75 s for ten levels, 5 min for the
  triplex G14, 33 min (Hoogsteen) and 87 min (triplex) for 32 levels while other jobs shared the four cores for 32 levels; the exact subproblem dominates (for 200 variables or more
  its QR is row-wise Givens, NU-03), memory grows with the dense Jacobian (rows x variables:
  peaks of 276 MB and 588 MB for those 32-level builds; the scaled Jacobian is no longer copied). A
  64-level build was not run to completion (one was lost to a machine restart); with work about rows
  x band² per iteration and more iterations, expect several hours and about 0.6-1.2 GB for 64 levels:
  the practical limit is a few dozen levels per build); several to tens of minutes for the same continuation in Python (the patched MDATK). *Tested:* tests/chem/test_builder.cpp:
  `Rebuilt/FittedCase.WithinD10OfMdatk` (all 26 rebuilt cases of builder_fitted_cases.json, 13 of them
  errors: 4 kinds refused by CH-18, 5 sequences refused by CH-19, 4 wrong requests; D10: heavy-atom RMSD and every atom within the D10 limits; records,
  names, header and notes equal but for their numbers within one unit of the last printed digit), the
  11 counterparts of MDATK's test_builder.py named in the plan (with CH-18 on the kinds still built)
  (`BuilderMdatk.HhDuplexMatches4jrd` against data/sources/pdb/4jrd_atoms.tsv,
  `PairingsBuildTheIntendedPairs`, `TriplexThirdStrand`, `LPairingsAreMirrorImages`,
  `PairingMismatchesMessagesAndErrors`, `PairingCliBuilds` (the builds of
  `test_pairing_cli_and_planner_step`; its command lines are cli_cases.json's), the four hydrogen and
  contact tests and `ContactReportIncludesHydrogensAndCloseHeavyAtoms`; Barnaba's codes, tleap and the
  planner step excepted), `Builder.FittedBuildIsCancellable`,
  `Builder.FittedBuildDoesNotDependOnTheThreadCount` (the builds and the reference fits fitted afresh),
  `Builder.RotationVectorUpToPi`, CH-18's to CH-21's `BuilderGeometry.*`; the `build helix`
  pairing / triplex cases of cli_cases.json (no longer pending; the refused kinds' as errors);
  `ToolTests::builderNonWcHelixBuildsInTheBackground`.
- **W2-C: the chem commands** (`src/app/commands/chem_commands.cpp`, `density_pipeline.cpp`,
  `pubchem.cpp`; milestone 6 W2-C). `pdb clean / check / to-lrna / annotate`, `build helix / mutate /
  fit`, `dict list / smiles / finish / pubchem` and `density fit / simulate` with MDATK's options,
  defaults, notes (stderr, prefixed `pdbtools:`, `annotate:`, `build:`, `dictionaries:`), output files,
  JSON (`pdb check`, `dict list --json`, `build fit`, `density fit` / `simulate`, printed as
  `json.dumps(indent=2)`: `core::toJsonAscii`) and step-log entries (step, title, the command line as
  `" ".join(sys.argv[1:])`, files, summary, citations: for `build helix` the resources `arnott-arna`
  (key `arnott1972`) and, for the other pairings, `pdb-4jrd` (`safaee2013`), for the Hoogsteen duplex
  and the pyrimidine-motif triplex also `pdb-triplexes` (`mittonfry2010`, `brown2014`,
  `ruszkowska2020`, `torabi2021`; D19); `ccd` (`westbrook2015ccd`) for `dict finish`).
  `Pipeline.density_frame_atoms` / `fit_density` / `ensure_density_fit` are `app::densityFrameAtoms`,
  `fitDensity`, `ensureDensityFit` (for the analysis window's buttons too,
  W3-A). Differences beyond the CH items: a group without its action prints its help and gives 2 (as
  MDATK); numbers read as Python's `float()` / `int()` (`nan`, `1_000`); a map that cannot be written
  names the operating system's reason (`io::writeMap`: "[Errno 2] No such file or directory" for a
  missing directory, where it said "Permission denied" for every failure). The non-Watson-Crick pairings
  and triplexes of `build helix` came with W2-A (their 5 cases were pending in cli_parity.py until
  then).
  *Tested:* every case of cli_cases.json (none pending since W2-A; 423 against the `mdbridge` program with Qt and
  FFmpeg; in-process by `Commands.MatchMdatk` those that draw nothing, with the step log's time masked
  and the fitted cases' numbers within their tolerance), which include the command lines of MDATK's
  `test_cli_and_step_log` tests of test_pdbtools.py, test_annotate.py, test_builder.py,
  test_dictionaries.py and the `density` CLI test of test_density.py. The fitted cases compare their
  texts with the numbers within the tolerance and the white space between them free (a TOML list of
  numbers is written on one line or one per line by its length), and their maps by their headers
  (cli_parity.py `map_summary`).
- **The generators' chem API** (`chem/generator_api.hpp`, milestone 6 W2-C; plan 4.4): the functions
  MDATK's planner steps call (`parseRanges`, `readModel` = read_pdb + assign_chirality + convert_names,
  `readAnnotation` = refine.py's `read_annotation`, `lwKind`, the builder's sequence functions, the
  dictionary components, `checkSmiles`, `parseSmiles`) as value-in / value-out functions for milestone 7's
  Lua binding; `parse_mutations` is `chem::parseMutations` (W2-B), `fetch_pubchem_smiles` the
  program's (D7). *Tested:* tests/chem/test_generator_api.cpp (`check_helix`, `resolve_partner`,
  `pair_types` of builder_cases.json; models and annotations the builder and `annotate` write).

Fitted outputs are compared within tolerances (plan 4.1, D10): the rebuilt helices of the other
pairings and triplexes, the density fits and their transforms; regenerate_all.py compares the chem
JSON files within FITTED's tolerance where their bytes differ (tests/data/README.md).

- **The density fit's sums in double precision, on several threads** (src/chem/density_fit.cpp,
  milestone 6 W1-E; owner decision D2; density.py unchanged in 0.1.1; 0.1.2 adds only CH-11's
  non-finite voxels). `rotationSamples`,
  `FitProblem` (envelope, `cc`, `atResolution`, `flips`, `refine`), `CoarseSearch` (`_CoarseSearch`),
  `globalSearch`, `fitModel`, `fftSize` and `centreTransform` follow MDATK's code step by step, with
  SciPy's pieces from src/numerics (the same FFT, Gaussian filter, `map_coordinates` and Powell). The
  map samples stay float32 as scipy returns them, but MDATK centred them with float32 means and summed
  them with BLAS `sdot`, and Fourier-transformed the coarse map in float32 (`scipy.fft` keeps single
  precision); MDBridge takes every mean, sum and FFT in double precision and in a fixed order. *Why:*
  float32 accumulations lose about 1e-6 of a score and depend on the CPU's BLAS kernel; a fixed order
  makes the result independent of the machine and of the thread count. The global search scores its
  rotations and refines its poses on several threads (`FitControl::threads`, default the hardware's,
  at most 16); candidates are collected and sorted in MDATK's order, so the pose, CC, evaluation
  count and message are those of one thread. Progress and cancellation go through `core::Reporter`
  (MDATK's messages; a cancel throws `core::Cancelled`, which MDATK 0.0.13 logs as *cancelled*).
  *Tested:* `tests/chem/test_density_fit.cpp`: rotations within 1e-13 and their counts and errors,
  `_fft_size` for 1 ... 400, the envelopes (points, values) exactly, scores and coarse-search peaks
  within 1e-5, flips within 1e-9, and every refinement and `fit_model` result of
  `density_fit_cases.json` within D10's tolerance (0.5°, 0.2 Å at the model centre, CC 1e-3) with
  MDATK's messages and candidate counts; `SameResultForAnyThreadCountAndProgress` (1, 3 and 8 threads
  bit for bit), `CancelStopsTheSearch`, and the counterparts of tests/test_density.py's
  `test_rotation_samples_cover_so3`, `test_global_search_recovers_the_pose` and
  `test_global_search_ignores_unrelated_density_and_validates_steps` (their maps' noise from
  `std::mt19937_64`: properties, not parity). On the demo frame's map MDBridge takes 3.1 s on one
  thread and 1.2-1.5 s on four, MDATK 4.8 s (the 551-rotation search of `fit_demo.mrc`).

## Chemistry: restraint dictionaries (src/chem/dictionaries.cpp, smiles.cpp; milestone 6 W1-C)

MDATK's `mdatk/dictionaries.py` (the same file in 0.1.1) ported: the components 0A 0C 0G 0U and their
eight 5' / 3' variants (atoms, bonds, hydrogens, naming rules and L-ribose signs from the CCD extract,
`reference_tables.hpp`; the nucleoside names and the twelve L SMILES are MDATK's own), the SMILES
parser, molecular graphs and the deterministic graph matching (`MAX_MATCHES` 2 000 kept), the SMILES
checks (`smilesMapping`, `checkSmiles`, `identifySmiles`) and `finishDictionary` /
`renameDictionary` on M2's mmCIF reader and writer. Every case of `tests/parity/make_dict_cases.py`
(`tests/data/chem/dict_cases.json`: the component table, 209 SMILES with their errors, 12 matches,
238 checks, 17 identifications, 103 finished dictionaries) is equal: dictionary text byte for byte,
notes, mappings and error messages. CHD-01 holds here too (0G's H22 cis to N1). The header line says
"renamed by 'mdbridge dict finish'" (TERM-04; MDATK: "renamed by MDATK dictionaries.py"). *Tested:* `DictionaryCases.*` and `Dictionaries.*` (tests/chem/test_dictionaries.cpp, the
counterparts of MDATK's tests named after them).

- **MDATK's SMILES checked against the CCD** (W0-B left this to W1-C; not a difference in behaviour).
  With the CCD's graph the twelve SMILES pass `check_smiles` without notes and give their own formula;
  the CCD's own isomeric SMILES of 0A 0C 0G 0U (CACTVS and OpenEye descriptors of components.cif,
  2026-11-14) are accepted for the parent and its 3' variant with the two phosphate-protonation notes
  (the CCD's phosphate is neutral) and identified as exactly those two codes, so MDATK's L
  configurations are the CCD's. RDKit 2026.09.2 (a scratch check, not a dependency): the eight
  SMILES with a phosphate, neutralised, give the CCD's InChI exactly (`/m0/s1`); the four nucleoside
  SMILES (5' variants) give the InChI of the CCD's SMILES with the phosphate cut off; the CIP labels
  are S, S, R, S at C1', C2', C3', C4'. The one disagreement is no error: MDATK's adenine SMILES (0A, 0A3, 0A5) is the other Kekule
  structure of the purine (C5=C6, N1=C2, N3=C4; the CCD has C5=C4, C6=N1, C2=N3), six bond orders
  `_score` counts but that change no mapping (the match is unique up to OP2 / OP3). The SMILES are
  kept, as `dict list` / `dict smiles` print them and acedrg / eLBOW read either form. *Tested:*
  `Dictionaries.SmilesAgreeWithTheCcd`.
- **DIC-01 Charges that are no finite number** (not fixed in MDATK 0.1.1 or 0.1.2).
  `_dictionary_graph` read `_chem_comp_atom.charge` with `int(round(float(q)))`: `inf` (or `1e400`) ended the finish in an
  uncaught `OverflowError: cannot convert float infinity to integer`. MDBridge reads a charge that is
  not a finite number of at most 10^6 as no formal charge, as MDATK already does for NaN, `?` and
  partial charges. *Tested:* `Dictionaries.NonFiniteChargesAreNoFormalCharges`.
- **DIC-02 Unbounded integers and full Unicode upper case** (not fixed in 0.1.1 or 0.1.2). Python
  reads hydrogen counts and charges of any size in SMILES brackets (`[CH99999999999999999999]`) and upper-cases residue
  codes with the full Unicode mapping (`ﬁ1` becomes the code `FI1`). MDBridge refuses a bracket count
  or charge above 10^6 as "SMILES: cannot read the atom [...]" and upper-cases ASCII letters only, so a
  code with other characters is refused as typed ("residue code '0é5': use 1-5 letters / digits";
  MDATK prints '0É5'). *Tested:*
  `Dictionaries.ResidueCodesAreCheckedAfterStrippingAndUpperCasing`.

## Numerics (src/numerics; milestone 6 W0-C)

The SciPy pieces of MDATK's density fit and helix builder (docs/specs/m6-plan.md section 6, owner
decisions D3 and D4), tested against SciPy 1.18.1 on the cases of
`tests/parity/make_numerics_cases.py` (`tests/data/numerics/numerics_cases.json`;
`tests/numerics/test_*.cpp`). `scipy.fft.rfftn` / `irfftn` run SciPy's own FFT (ducc0 0.40.0,
vendored in `third_party/ducc0`; SciPy 1.18.1 uses ducc0, the successor of pocketfft, not pocketfft
itself) and equal SciPy's bit for bit, for any thread count, with glibc: ducc0's twiddle factors come
from the C library's sin / cos, so with MSVC's C library the last bits move (CI run 45882807857), and
the test compares them there within a relative 1e-12 of the largest value (also against a direct DFT,
on every platform). Powell's method and Brent's line search (`src/numerics/powell.cpp`) give SciPy's
iterates bit for bit on the recorded objectives (the test allows 1e-9); on the objectives that call
`exp`, another C library's rounding moves the line searches' stopping points in the flat valley
(MSVC: iterates by 1.6e-8, nfev by 3 %), which the test allows without glibc (1e-6, nfev 5 %). The Gaussian filter (now also mode "reflect" and one sigma per axis) and
`map_coordinates` (now also mode "constant" with a cval) of `src/numerics/ndimage.cpp`, moved from
`src/render/molecule`, give SciPy's float32 values (within an ulp where the kernel's `exp` rounds
differently). `density_centroid` moved from `src/render/panels` unchanged (its finite-voxel rule is
WA-08's). MDATK 0.1.1 uses the same SciPy calls with the same options. The differences:

- **NU-01: pair search order and negative radii.** `cKDTree.query_pairs(r)` returns a Python set
  (or, with `output_type="ndarray"`, an array in an order that depends on the tree), and squares the
  radius internally, so a negative radius found the pairs within |r|. `numerics::queryPairs`
  returns the same pairs sorted by (i, j), and nothing for a negative radius; non-finite points
  raise cKDTree's `data must be finite, check for nan or inf values`. *Why:* callers' results
  (MDATK's closure residuals follow the pair order) should not depend on a tree's layout, and a
  negative radius is no radius. *Tested:* `Pairs.SameSetAsCKDTree` (random points, a unit lattice at
  exactly r = 1 and sqrt(2), duplicates, a sparse spread), `Pairs.BruteForceAgreesAndOddInputs`.
- **NU-02: least_squares without LAPACK.** The trust region reflective method
  (`src/numerics/least_squares.cpp`, `lsmr.cpp`: no bounds, linear loss, 2-point finite differences,
  dense or with `jac_sparsity` and SciPy's column groups, `x_scale` as numbers or "jac", LSMR's
  `tr_options`) follows SciPy's code, but the SVD of tr_solver "exact" is MDBridge's one-sided Jacobi,
  the QR of the LSMR subspace its own Householder reflections, `np.roots` of the subspace's quartic
  its own real-root search (bracketing and Newton steps instead of the companion matrix's
  eigenvalues), and BLAS sums are taken in index order. The iterates therefore agree with SciPy's to
  rounding, not bit for bit, and the finite differences amplify rounding: a step of sqrt(eps) turns
  an ulp in a residual into about 1e-8 relative in the next Jacobian. *Why:* LAPACK and OpenBLAS are
  not dependencies (their kernels differ per CPU anyway). *Tested:* `LeastSquares.IteratesMatchScipy`:
  every iterate, the solution, cost, residuals, gradient, nfev, njev, status and message, within
  1e-9 or four times the spread of SciPy's own iterates when its residuals move by an ulp (recorded
  by the generator; at most 2.4e-8 relative on the smooth cases), with 1 and 3 Jacobian threads; one
  case whose path SciPy itself changes under an ulp (LSMR with tolerances 1e-5) is held to the same
  minimum (cost within 1e-6). `LeastSquares.LsmrMatchesScipy`, `ColumnGroupsAndPermutations`
  (numpy's `RandomState(0).permutation`, ported, and `group_columns` exactly) and
  `RealRootsOfTheSubspaceQuartic` (np.roots' real roots within 1e-12, multiple roots excepted)
  test the pieces.
- **NU-03: an exact subproblem for structured Jacobians.** SciPy refuses tr_solver "exact" with
  `jac_sparsity`; `LeastSquaresOptions::denseFromSparsity` uses the structure only to group the
  finite differences (SciPy's column groups, one evaluation per group, on `jacobianThreads` threads)
  and gives the dense Jacobian to the exact subproblem: SciPy's `least_squares(jac=lambda x:
  approx_derivative(fun, x, sparsity=...).toarray(), tr_solver="exact")`, the form CH-16's closure
  needs. The exact subproblem's SVD leaves out the rows of J that are all zero (inactive one-sided
  terms: they add nothing to Uᵀf) when at least n rows remain, reduces a matrix more than twice as
  tall as wide by Householder QR first (Qᵀ applied to f), and for n >= 16 takes the SVD of the n x n
  triangle by Householder bidiagonalisation and implicit-shift QR sweeps (Golub and Kahan's step with
  Wilkinson's shift; Golub and Van Loan 8.6), forming V and Uᵀf without U, with the one-sided
  Jacobi SVD as before for smaller matrices and as the fallback (a zero on the bidiagonal's diagonal,
  no convergence). The numbers are the same to rounding; the triplex AAGAGAAGGA (150 variables,
  some 4300 rows) closed in 11 s instead of 30 s with the Jacobi SVD of the triangle. From 200
  variables on (D19's closures of long helices, 18 or 27 variables per level) the tall matrix is
  reduced by row-wise Givens rotations instead (the rows in the order of their first non-zero column,
  each rotated into R over the non-zero spans of the row and of R's rows: rows x band² instead of rows
  x n²; the same R up to row signs and rounding; the triplex AAGAGAAGGA of D19, 270 variables: the
  same model within 0.001 Å). *Tested:*
  `LeastSquares.DenseFromSparsityAndTheTallExactSubproblem` (40 variables, zero rows, the solution of
  the normal equations and the dense differences' point), every case of `IteratesMatchScipy` (to
  SciPy within its tolerances, the small fits now through the QR), CH-16's cases.

## Workflow: the Lua host (src/workflow/lua; milestone 7 W0-B)

MDATK's step generators are Python modules run in the program itself; MDBridge's are Lua files run
in a sandboxed Lua 5.4.9 state (`docs/specs/m7-plan.md` 4.4, 4.5, owner decisions D1 and D8). No
MDATK version (0.0.4.1 to 0.1.2) limits a generator or has user-added step files, so LUA-01 ... LUA-21
follow the plan, not an MDATK design; where an entry names MDATK behaviour, that is 0.0.4.1's and
unchanged in 0.1.2 (LUA-09: `fortran_float`, base.py:499-517 of 0.1.2). The tests are in
`tests/workflow/test_lua_host.cpp`, `test_lua_api.cpp` and `test_lua_security.cpp`.

- **LUA-01 A generator that loops or grows without end is stopped and reported.** In MDATK an
  endless loop in a generator hangs the planner and a runaway allocation ends in MemoryError or the
  system's out-of-memory killer. MDBridge gives each generator file a memory cap (256 MiB, through
  Lua's allocator) and each call from the program an instruction budget (100 million Lua
  instructions, counted by a hook every 1 000); reaching either is the step's issue `internal
  error while checking this step: the generator ran out of time` / `... ran out of memory` (MDATK's
  prefix for an exception in a step's check, plan.py:290). `pcall` and `xpcall` cannot catch these
  two errors, `load` cannot swallow a memory error, and `setmetatable` refuses `__gc` (Lua runs
  finalizers with hooks off, where no budget applies). Every other generator error reads `internal
  error while checking this step: <file>:<line>: <message>`, with the file's full name even where
  Lua shortens it. Tested by `tests/workflow/test_lua_host.cpp` (`LuaHostLimits.*`,
  `LuaHostErrors.*`).
- **LUA-02 Output does not depend on hash order.** Python dicts keep insertion order; Lua tables do
  not, and Lua seeds its string hashes from the clock and addresses. MDBridge seeds them from the
  host (a fixed seed by default, `luai_makeseed`, Lua's own configuration hook), starts
  `math.random` from a fixed seed (`math.randomseed()` without a seed is refused), converts Lua
  tables to values with their keys in a fixed order (the order of the value they came from, else
  sorted by bytes), lets `pairs` over the settings visit keys in their order, and checks the
  bundled generators with a lint (`mdbridge_lua_lint`: `pairs`, `tostring`, float formats, `..` of
  floats, libraries outside the sandbox). *Tested:* `LuaHostHashSeed.*` runs a generator under two
  seeds and compares the bytes; `LuaLint.*` tests the lint.

- **LUA-03 A pathological pattern runs out of time instead of hanging.** Lua matches patterns in
  C, where the count hook that enforces LUA-01's budget never runs: its backtracking matcher takes
  exponential time (`("a"):rep(40):find(("a*"):rep(40) .. "b")` does not end) and a plain `find`
  of a long needle in a long subject takes the product of their lengths, so neither the budget nor
  `pcall` could stop a generator stuck there (Python's `re` has the same catastrophic backtracking;
  no MDATK version limits it). MDBridge replaces `string.find`, `match`, `gmatch` and `gsub` by a
  port of Lua 5.4.9's matcher (`src/workflow/lua/patterns.cpp`, under Lua's MIT licence) that
  charges every step (a call of the matcher, a character a repetition or `%b` looks at, a byte a
  plain search compares) to the call's budget: such a call ends with "the generator ran out of
  time" at its line. Results, captures and error messages are Lua's. Character classes (`%a`, `%s`
  ...) are ASCII's, as in the C locale, whatever the process locale is (Lua's own matcher follows
  it for bytes beyond ASCII, and the window's Qt sets the locale from the environment). Tested by
  `LuaSandboxPatterns.*` (`tests/workflow/test_lua_api.cpp`: five pathological calls; a corpus of
  patterns, inits and replacements against Lua's own string library; ASCII classes).
- **LUA-04 An empty table is an empty list or an empty dict by what the API expects.** (confirmed by the owner, 2026-11-28) Lua has one
  `{}`; Python generators return `[]` and `{}`. Where MDATK's generators can return an empty value
  it is a dict for port data (`PortValue` default; the structure builder's `{}` outside helix mode),
  for `output_values` (the restraint dictionaries without codes) and for templates' values and
  `requires`, and a list for issues, their keys, paths, files and resources. The API converts by
  that expectation (`mdb.port`'s data, `output_values`' result, a user step's schema: a dict;
  `check`, `generate`, `resources`, keys, paths: a list); elsewhere an unmarked empty table stays an
  empty list (W0-B's rule), and `mdb.dict()` makes an empty dict. Neither the project file nor the
  step log holds values a generator returns (settings are normalised from the schema, the log is
  written by the runner), and the plan summary shows only paths, so the choice shows only in port
  values (the plan cases of W0-A record `"data": {}`). Tested by `LuaApiRecords.IssueFilePort`,
  `LuaSandboxValues.EmptyTablesAndKeyOrder`, `LuaStep.AUserStepDeclaresItsSchemaAndRuns`.
- **LUA-05 Keys keep MDATK's order where it reaches output; bytes only as the fallback.** (confirmed by the owner, 2026-11-28) Python
  dicts keep insertion order, and MDATK's order reaches files and port values: `embed` writes its
  constants in the dict's order and dicts as their repr (helix.py's `BONDS` in `HBOND_ATOMS` order
  GC, CG, AU, UA, GU, UG; sorted by bytes they would read AU, CG, GC, GU, UA, UG), port data in the
  order it was built (amber-build's `nbfix, hmr, c4, mg_pairs, box, ...`), `output_values` port by
  port. Sorting a plain Lua table's keys by bytes (W0-B) gives MDATK's order only where MDATK's dict
  was sorted already (the Mg²⁺ sets' pair types are). So `mdb.dict` is a Python dict (insertion
  order, a removed key re-added at the end; `mdb.dict{{k, v}, ...}` in the given order); values that
  come from C++ (the settings, `ctx.data`, `mdb.amber`, `mdb.rna.HBOND_ATOMS`) keep their order and
  `mdb.dict(view)` copies it; `mdb.tuple` writes Python tuples; `output_values` is put in the order
  of the step's output ports; plain tables are sorted by bytes. Bundled generators use `mdb.dict`
  wherever MDATK's dict order reaches a file or a port value (the lint already refuses `pairs`).
  Tested by `LuaApiText.TuplesAndDictsInRepr`, `LuaApiText.HelpersAsEmbedWritesThem` (MDATK's
  `embed` output with its constants), `LuaSandboxValues.EmptyTablesAndKeyOrder`,
  `LuaApiTables.AmberTablesAreReadOnlyInMdatksOrder`.
- **LUA-06 The string-hash seed stays fixed; the tests vary it.** The program seeds every state
  with the fixed `kDefaultHashSeed`, so a user step that iterates a map with `pairs` (hash order)
  writes the same bytes in every run and on every machine; a seed that changed per run would turn
  such an accidental order into output that changes. *Tested:* the tests run generators under two
  seeds (`Options::hashSeed`) and compare the bytes, which shows that no bundled output depends on it
  (`LuaSandboxValues.AGeneratorGivesTheSameBytesUnderTwoSeeds`, `LuaHostHashSeed.*`; wave 2 runs
  every generator case twice, plan 4.3). MDATK's dicts do not depend on string hashes (Python
  randomises them per process, but only set order follows them).
- **LUA-07 `print` writes to the log.** (confirmed by the owner, 2026-11-28) MDATK's generators are Python: a stray `print` goes to the
  program's standard output, in the middle of `workflow check`'s JSON. The sandbox's `print` writes
  `<file>:<line>: <text>` (the arguments as Lua's `tostring` gives them, separated by tabs) to
  MDBridge's log as a warning, which the command line prints on stderr and the window in its log;
  it never reaches generated files, issues or standard output, and at most 100 lines per call are
  written (then "... (further output of print left out)"). It is there for user-step authors;
  bundled generators may not print (the lint's `library` rule). Tested by
  `LuaSandboxPrint.PrintGoesToTheLog`; the lint by `LuaLint.*`.
- **LUA-08 `rawset`, `rawget`, `rawlen` and `next` respect read-only views.** (confirmed by the owner, 2026-11-28) W0-B removed `rawset`
  because it bypasses a read-only view's `__newindex`: the value would land in the view's empty
  proxy, visible to the generator and lost to the plan. A user step then lost a common Lua idiom
  (tables of its own with `__index` / `__newindex` that store with `rawset`, memo tables), and
  `rawget`, `rawlen` and `next` saw a view as empty (`next(s) == nil` for any settings). Now all four
  exist: on a read-only view `rawset` raises the assignment's "attempt to modify a read-only table",
  on an `mdb.dict` it assigns (and records the key's order); `rawget`, `rawlen` and `next` read a
  view's or dict's data; plain tables get Lua's functions. Tested by
  `LuaSandboxRaw.RawFunctionsWorkAndKeepViewsReadOnly`, `LuaHostSandbox.OnlyTheSandboxLibrariesExist`.
- **LUA-09 `fortran_float` of NaN or infinity names the problem.** MDATK's `fortran_float`
  (base.py:296-314) ends with "not enough values to unpack (expected 2, got 1)" for NaN and
  infinity. Non-finite settings are refused when they are read (WG-11, D13), but a generator can
  still compute one: `mdb.text.fortran_float` raises "fortran_float: expected a finite number, got
  nan" instead (the step's issue names the generator's line). Tested by
  `WorkflowText.BaseHelpersAsMdatk` and `LuaApiText.BaseHelpersAsMdatk` (`text_cases.json`, MDATK's
  message under `mdatk`).

### The sandbox against a project from someone else (security review, 2026-11-28)

A project can carry its own steps (`steps/*.lua`, owner decision D8), and they run while the
planner checks, previews and writes a plan. A security review of the sandbox (head eaca9e7) found
ways for such a file to write and read files outside the project, to run without end or past the
memory cap, and to confuse the terminal; LUA-10 ... LUA-20, WP-04 and WP-05 close them. MDATK's
generators are trusted Python modules of the program itself, so no MDATK version (0.0.4.1 to 0.1.2)
has any of these defences: they follow the plan's threat model (4.5), not an MDATK design. Built-in
generators are held to the same rules where a rule costs nothing (defence in depth). Every test
below runs the attack the review found (`sandbox-review` probes) and expects it to fail; with the
code before these entries each of them wrote, read, hung, crashed or leaked as described.

- **LUA-10 Work done in C counts against the budget.** LUA-01's hook only sees VM instructions, so
  C loops escaped it: `table.move({}, 1, math.maxinteger - 1, 1)` ran ~9.2e18 steps without
  allocating, and 200 `string.rep("x", 1e8)` took 47 s on 1 600 instructions. Now the allocator
  charges every byte the state allocates (one instruction per 16 bytes, checked by the next hook),
  which bounds `..`, `string.format`, `table.concat`, `gsub`, `rep` and every other function that
  builds data, and the functions whose C loops allocate nothing charge their work before or while
  they do it (`src/workflow/lua/budget.cpp`): `string.rep` its repetitions, `table.move` its range,
  `table.insert` / `table.remove` each element they shift (ports of Lua 5.4.9's, so a lying `__len`
  with C metamethods cannot run them without end), `table.sort` each comparison (a port with the
  same results and messages), `string.byte`, `table.unpack`, `utf8.codepoint`, `select` their
  results, `utf8.len` / `offset`, `string.pack` / `unpack` / `packsize`, `tonumber` and `load`
  their text, the API's C++ functions their string arguments (LUA-12). A generator that stays
  within LUA-01's 100 million instructions is unaffected. *Tested:* test_lua_security.cpp
  (SandboxTime.WorkInCRunsOutOfTime: move, rep, empty rep, insert / remove with a lying `__len`,
  sort, utf8.len, tonumber, load each end with "ran out of time" within seconds).
- **LUA-11 A deadline, a Cancel and a limit per plan.** The budget was per call only (about six
  calls per step, each up to 1e8 instructions), and some VM instructions do work in proportion to
  their data (comparing two long strings). Each call now also has a wall-clock limit
  (`Limits::seconds`, 20 s by default, checked by the hook), and the calls of one plan operation
  (resolving a plan, generating or writing it) share `workflow::GeneratorLimits` (PlanOptions::
  limits: 300 s and 4e9 instructions together, and a Cancel flag the window can set; the plan opens a
  `GeneratorScope` per operation, LuaStep::call applies it through `lua::RunControl`). Past the
  deadline or the pool a call ends with "the generator ran out of time"; after Cancel with
  `internal error while checking this step: the generator was cancelled` (Error::Kind::Cancelled),
  and later calls do not start. *Tested:* test_lua_security.cpp (SandboxTime.AWallClockDeadline,
  ACancelFlagAndAPoolOfInstructions: Cancel from another thread stops a running loop,
  APlanSharesItsLimitsAcrossSteps: six endless checks end within the plan's second).
- **LUA-12 C++ memory counts against the memory cap.** The cap covered Lua's allocator only: a table
  reached many times (`local t = {"x"} for i = 1, 40 do t = {t, t} end`) became a value of 2^40
  parts (22 levels: 787 MB, 30: the out-of-memory killer), `mdb.text.format("1500000000d", 1)`
  allocated 1.97 GB, `mdb.rna.split` built (chains - 1) copies of its separator, one `print` wrote
  4.95 GB, the PubChem cache grew without end and `mdb.read_text` held four copies of a 64 MiB file
  as UTF-32. Host functions now reserve the C++ memory they hold in the same accounting as Lua's
  (`detail::Reservation`): the conversion to a value counts each part it builds (so the table above
  runs out of memory, or time, at the cap; a shared table that fits converts as before),
  `mdb.text.repr` walks a value once and counts its text, `mdb.rna.split` reserves its result,
  `mdb.read_text` decodes in pieces, `mdb.chem.read_model` reads at most 64 MiB and reserves four
  bytes per byte of it, every string argument of an API function is reserved six times (copies,
  UTF-32). Format specs take widths and precisions up to 100 000 (`the format width 1500000000 is
  larger than 100000 (MDBridge's limit)`; Python takes any). `print` writes at most 2 000 bytes per
  line and 32 KiB per call (then `... (further output of print left out)`); the PubChem cache keeps
  the latest 256 answers. *Tested:* test_lua_security.cpp (SandboxMemory.*).
- **LUA-13 No C++ exception crosses the interpreter.** Many mdb functions converted their arguments
  outside `guarded`, so a C++ exception unwound through Lua's frames; `pcall` then returned whatever
  was on the stack, which could be the data table behind a read-only view (the review changed
  `mdb.amber.default_strip` through it). Every mdb function and metamethod now runs inside
  `guarded` (registered through one dispatcher), out-of-memory exceptions mark the state out of
  memory, and an exception that still crossed Lua's frames (a host bug) ends the call with
  `internal error: an exception crossed the Lua interpreter` instead of handing anything to the
  script. *Tested:* test_lua_security.cpp (SandboxErrors.ConversionErrorsCannotLeakTheTablesBehindViews).
- **LUA-14 Text from a generator is made safe to show.** `print`, issue messages, file
  descriptions, `describe`, a user step's labels and tooltips, and error messages reached the
  terminal and the log unchanged: ESC sequences cleared the screen or set the window title, and an
  embedded newline forged a line `fake.lua:1: error: ...`. Control characters, DEL, C1, the
  Unicode line separators and bidirectional controls are now written as escapes (`\x1b`, `\n`,
  `\u{202e}`; `lua::displayText`), `print` writes each line of its text as its own prefixed line,
  a user step's names and keys with control characters are refused, and a chunk loaded with
  `load(text, "@steps/amber.lua")` is named `<file> (load steps/amber.lua)` in errors, so it cannot
  pose as another file. Generated file contents are not changed. *Tested:* test_lua_security.cpp
  (SandboxText.ControlCharactersAreEscapedAtTheSinks), test_lua_host.cpp
  (LuaHostErrors.ErrorsOfLoadedChunksNameTheChunk).
- **LUA-15 Sorting does not depend on the locale or the clock.** Lua compares strings with
  `strcoll`, and the window sets the locale from the environment, so `<` and `table.sort` could
  order names differently on two machines; and `table.sort` takes a "random" pivot from `clock()`
  and `time()` after an unbalanced partition, so ties and inconsistent comparison functions could
  sort differently from run to run. `lvm.c` now compares by bytes (`lua_determinism.hpp`, included
  before it as `lua_seed.hpp` is before `lstate.c`; the vendored files stay unmodified) and the
  sort (budget.cpp's port, and the vendored one) uses Lua's own recommended fixed value `~0`.
  *Tested:* test_lua_security.cpp (SandboxDeterminism.*; the locale test runs where a locale with
  another collation is installed).
- **LUA-16 `pcall` cannot swallow running out of memory.** A `__close` handler that raised while a
  memory error unwound turned it into an ordinary error that `pcall` caught (the review caught it
  three times in a row). The allocator now marks the call out of memory when it refuses a block
  (cleared only when Lua's retry after a full collection succeeds), and `pcall` / `xpcall` pass the
  error on whatever status Lua reports. *Tested:* test_lua_security.cpp
  (SandboxErrors.CloseHandlersCannotSwallowOutOfMemory).
- **LUA-17 `ctx.existing_path` gives handles to files inside the plan directory only.** It took any
  path (`/etc/passwd`, `../id_rsa`, symbolic links), and `mdb.read_text` read what it named. It now
  gives a handle only for a regular file under the plan directory that is not reached through a
  symbolic link (or junction) or `..` out of it, for a user step (built-in steps: LUA-21); otherwise
  nil.
  The step's own inputs come through `ctx.existing(port)` as before. A new `ctx.path_kind(key)`
  says `"file"`, `"folder"` or `"missing"` for one of the step's settings of kind file (or its path
  settings), resolved as hand-picked files are, without a handle (the existing-file step's
  check), and nil for any other key. *Tested:*
  test_lua_security.cpp (SandboxFiles.ExistingPathOnlyInsideThePlanFolder,
  PathKindReportsFileSettingsWithoutAHandle), test_lua_api.cpp (LuaApiContext.FieldsAndMethods).
- **LUA-18 `mdb.pubchem` as the plan specifies it.** It checked only `ctx.preview`: any step could
  make any number of lookups of any text (percent-encoded into the URL, so a file's contents could
  leave through it), with any timeout (up to 24.8 days; NaN was undefined behaviour in the Qt
  transport), and the Qt transport ran a nested event loop that could re-enter the planner on the
  window's thread. Now a step declares the setting that switches lookups on (`pubchem_setting =
  "<key>"` in its table, a setting of kind bool, checked when the file loads) and `mdb.pubchem`
  refuses unless that setting is true and the files are written; an id is digits or a name of up
  to 64 letters, digits, spaces and `- , . ' ( ) [ ] +`; the timeout is clamped to 1-60 s and NaN
  refused; at most 8 lookups per call and `GeneratorLimits::pubchemLookups` (32) per plan
  operation; the Qt transport refuses to run inside a running event loop (the window looks
  compounds up on a worker thread) and waits 1 ms for a NaN timeout. *Tested:*
  test_lua_security.cpp (SandboxPubchem.*), test_lua_api.cpp
  (LuaApiPubchem.OnlyWhenWrittenAndThroughTheProgram).
- **LUA-19 Two small bugs.** A back reference to a position capture (`string.find("aa", "()%1")`)
  charged `(size_t)-2 / 16` steps and ran out of time; it gives no match now, as Lua 5.4.9 does. A
  user step's option `digits` (NaN, 1e300) was cast to int unchecked; it must be a whole number
  from 0 to 15 (`'digits' is not a whole number from 0 to 15`). *Tested:* test_lua_security.cpp
  (SandboxBugs.*).
- **LUA-20 A user step's outputs are files in the plan directory or its own inputs.** A user step's
  `mdb.port({"/home/v/.ssh/id_rsa"}, ...)` became the next step's input, which `ctx.existing`
  then opened. A user step's port paths must follow WP-04's rules for a plan-relative path (no
  absolute path, no `..`) or be one of its own input files passed on; otherwise its
  `output_values` fails (`output_values of step 'x' returned for 'out' the path '...' is absolute
  ...`). Built-in steps keep MDATK's port paths (an existing-file step or amber-md passes a
  hand-picked absolute file on). *Tested:* test_lua_security.cpp
  (SandboxFiles.AUserStepsPortsStayInThePlanFolder).
- **LUA-21 Built-in steps read the files their settings name wherever they are** (owner decision of
  2026-11-29, as recommended). The built-in steps are MDBridge's own code; they only parse such a
  file for their checks (amber-build: an own CP frcmod, extra libraries, `loadOff` files) and send
  nothing anywhere, so they read it as MDATK does, also outside the project. LUA-17's confinement to
  the plan directory holds for user steps. *Tested:* test_lua_security.cpp
  (SandboxFiles.BuiltInStepsReadTheirSettingsFilesAnywhere).
- The limits of LUA-10, LUA-11, LUA-12 and LUA-18 (20 s per call; 300 s and 4e9 instructions per plan
  operation; 1 instruction per 16 allocated bytes; PubChem 8 lookups per call and 32 per plan; format
  widths and precisions up to 100 000) were confirmed by the owner on 2026-11-29.

## Workflow: RNA sequences and secondary structures (src/workflow/rna.cpp; milestone 7 W1-B)

`workflow/rna.hpp` ports MDATK's `mdatk/workflows/rna.py` (unchanged up to MDATK 0.1.2), which the
generators (`mdb.rna`) and `workflow restraints` use. Expected data: `tests/data/lua-api/rna_cases.json`
(`tests/parity/make_lua_api_cases.py`, MDATK v0.0.4.1; the improved result where these entries apply,
MDATK's own under `mdatk`); tests: `tests/workflow/test_rna.cpp`, `LuaApiRna.AsTheCppPort`. No later
MDATK changes these (rna.py is unchanged up to 0.1.2), so RNA-01 ... RNA-03 are MDBridge's own.

- **RNA-01 A sequence with other characters names them as typed.** rna.py upper-cases the text with
  Python's full case mapping before it looks for characters other than A, C, G, U (T read as U), so
  "ACGUé" is refused with "...: É" and "ACGUß" with "...: S", a letter that is not in the text.
  MDBridge upper-cases ASCII letters only (no other character becomes a base either way, checked
  over every code point) and names the others as typed: "...: é", "...: ß". Which sequences are
  accepted does not change. *Tested:* `Rna.ParseSequenceAsMdatk` (the parse_sequence cases).
- **RNA-02 Chains without an id are named A-Z, a-z, 0-9.** rna.py names unlabelled chains with the
  next unused character from "A" on and goes on past "Z" with "[", "\", "]" ... (a 27th strand gets
  chain "["), which neither PDB files, FARFAR2's `A:1-6` ranges nor rna.py's own FASTA headers read
  back. MDBridge continues with a-z and 0-9 (the characters an explicit chain id may have) and
  refuses a 63rd chain: "too many chains: at most 62 (chain ids A-Z, a-z, 0-9)". Up to 26 chains
  nothing changes. *Tested:* `Rna.ParseSequenceAsMdatk`.
- **RNA-03 A residue outside the sequence is an error that says so.** `RNAModel.base` indexes the
  sequence string, so pairs without a sequence (a dot-bracket and no sequence; MDATK's WG-10 case)
  fail with Python's "string index out of range", and residue 0 silently gives the last base.
  MDBridge raises "residue N is not in the sequence (M residues)" (WG-10's planner message comes
  before it in the steps that need it). *Tested:* `Rna.ModelsAsMdatk` (the models cases),
  `Rna.ModelAccessors`.

## Workflow: the plan engine (src/workflow/plan.cpp, context.cpp; milestone 7 W1-A)

MDATK's `mdatk/workflows/plan.py` (resolution, writing, master script, summary, templates, the
stand-alone wizard's plans, graph edits) and the step context of `base.py`, in C++; the generators
of the step types plug in through `workflow::Generator` (Lua files from milestone 7 wave 2). Every
case of `tests/data/workflow` (make_workflow_cases.py: MDATK v0.0.4.1 with
`tests/parity/improvements_workflow.py`) is replayed through the engine with stub generators that
give back what MDATK's generator gave (`tests/workflow/test_plan_cases.cpp`): the order, labels,
inputs, every issue the engine adds and its place, output sources, directories, the files written with
their modes, skipped steps, the master script, the summary and the stamp equal MDATK's with these
fixes. `tests/workflow/test_plan.cpp` holds the counterparts of MDATK's plan tests
(test_workflows.py: naming, connect and order, collisions / loops / unknown step types, write +
master + summary + stamp, plan saved in the project) with C++ stub generators.

- **WG-02: the master script does not call a step that reads from a step with errors.** MDATK
  0.0.4.1 leaves the step with errors out (`#   (not written: the step has errors)`) but still calls
  every step after it, also those that read its files (template `amber` without a structure: `bash
  "03_amber-md/..."` runs on files that were never made). MDBridge writes `#   (not run: reads from
  01 · Amber · system build, which has errors)` instead of the bash and "run separately" lines of a
  step that reads from one or more steps with errors, directly or through other steps (several:
  `..., which have errors`); independent steps are called as before. MDATK 0.1.0 fixed `workflow
  run` (the runner, W1-C) but not the master (0.1.2 plan.py:662-693 still calls them); this extends
  0.1.0's rule to the master. The engine gives the runner the same relation (`Plan::brokenSources`,
  `readersOf`). *Tested:* plan.json (plan:errors-upstream, plan:errors-two-sources), templates.json
  (template:amber ... with dummy inputs); test_plan.cpp (PlanRunner.*).
- **WG-03: two steps that would write the same output file is an error** (MDATK 0.1.2
  `Plan._check_shared_outputs`, ported). Without step directories, steps that share a number write the
  same names (SimRNA and FARFAR2 models at step 02 both promise `<project>_02_model-01_<stamp>.pdb`),
  and MDATK 0.0.4.1 only notes `step number 02 is used by ...`, so a reader of one step's models gets
  the other's. Each such output of the later step is the error `output 'best': <path> is also
  written by <step>; give one of them another file name` (a pair with the same number and tag keeps
  MDATK's own `same folder` error; files a step passes on from its inputs or file settings do not
  count). *Tested:* plan.json (plan:shared-outputs, plan:shared-outputs+step-folders);
  test_plan.cpp (PlanResolve.SharedOutputFilesAreErrors).
- **WG-14: plan files are written as project files are** (PRJ-13). MDATK writes each plan file to
  `<path>.tmp` and replaces the file with one `os.replace` (plan.py:471-478); on Windows a virus
  scanner or the indexer holding the file makes the write fail and leaves the `.tmp` (MDATK-BUG-105;
  MDATK 0.1.2 fixed project files only). MDBridge writes every plan file with PRJ-13's helper (new in
  core: `writeFileAtomically`, which also sets mode 0755 on the temporary file of scripts and
  helpers before the rename, as MDATK does): on Windows the rename is retried for up to 2 s while
  the file is busy, and a write that fails leaves no `.tmp`. Plan files keep LF line ends on every
  platform (MDATK writes them with `newline="\n"`). *Tested:* test_plan.cpp
  (PlanWrite.AtomicFilesWithoutLeftovers: a file that cannot be written gives the error and no
  `.tmp`), the cases (no `.tmp` after any write); the retry itself test_project_io.cpp (PRJ-13).
- **WG-15: a new time stamp never repeats the current one.** The planner's *New stamp* takes the
  time of the click (naming.py:32-33), so a second click within the same minute, or one after the
  clock was set back, gives the current stamp again and the next write overwrites the files its
  tooltip promises to keep. `workflow::newStampAfter(now, current)` gives the stamp of `now`, or the
  minute after `current` when that is not later; the planner window (W3-B) uses it. Not changed in
  MDATK 0.1.2. *Tested:* test_plan.cpp (PlanStamp.NewStampNeverRepeatsTheCurrentOne: the same
  minute, a clock set back, rollovers of hours, days, months, years and leap days, a current value
  that is no stamp).
- **WP-01: a generator that fails fails its own step only.** MDATK turns an exception of a step's
  `check` or `output_values` into the step's error `internal error while checking this step:
  <text>` (plan.py:286-291), but one in its ports (`input_ports` / `output_ports`) ends the planner,
  and one in `generate` ends `Plan.write` half done: the steps before it written, the rest and the
  master and summary not. MDBridge reports a failure of the ports like one of the checks, and a
  failure while generating as the skipped step's reason `internal error while writing this step:
  <text>` (`workflow write` lists it under `skipped`); the other steps, the master (`#   (not
  written: internal error while writing this step)`) and the summary (`- ERROR: internal error while
  writing this step: <text>` under the step's checks) are written. Lua generators report their
  errors with file and line, and running out of time or memory (LUA-01), through the same path.
  MDBridge's own: MDATK 0.1.2 catches a generator's exception in `check` / `output_values` only
  (plan.py:387-402 of 0.1.2), as 0.0.4.1 does.
  *Tested:* test_plan.cpp (PlanResolve.GeneratorErrorsAreTheStepsIssues,
  PlanWrite.GeneratorFailureSkipsOnlyItsStep).
- **WP-02: the summary says which MDBridge the scripts start** (owner decisions D3 and D6). The
  steps whose scripts run MDBridge (`MDBRIDGE="${MDBRIDGE:-mdbridge}"`, D3: the L-RNA naming and the
  dictionaries' renaming, D6: the structure builder) get, after their `Type:` line (which then ends
  with Markdown's two spaces), ``MDBridge: `mdbridge` from PATH (MDBRIDGE in the scripts overrides
  it)``; when MDBridge runs as an AppImage, the scripts and this line name its path instead
  (``MDBridge: `<path>`, the AppImage that wrote the plan (MDBRIDGE in the scripts overrides it)``,
  D6 as WG-18 settles it). MDATK 0.0.4.1's scripts run its embedded copies
  or `python3 -m mdatk` and its summary says nothing. The line is placed per step (the test side's
  patch in improvements_workflow.py finds a step's section by its heading, which two steps with the
  same label would share; the engine never confuses them). *Tested:* plan.json
  (plan:mdbridge-steps), every amber-build / restraint-dicts / structure-builder case's summary;
  test_plan.cpp (PlanSummary.NotesProgramAndChecks).
- **WP-03: on Windows plan paths are written with '/'.** Paths of hand-picked files are made
  absolute with MDBridge's Windows rules (`ntpath.hpp`: generic form) and plan paths (written files,
  the master, the summary, the runner's scripts) are joined in that form, as MDBridge stores every
  path on Windows ("Windows paths"); MDATK's Windows build joins with `\` (0.1.2 too). On Linux nothing
  changes. *Tested:* test_plan.cpp runs on Windows CI with the paths in generic form; the
  cases (POSIX paths) run on Linux.
- **WP-04: generated files stay in their step directory** (MDBridge's own, from the security review of
  2026-11-28; no MDATK version checks the names). MDATK joins a generated file's name to the
  step directory as it comes (plan.py:471), so a name such as `/home/v/.bashrc` (an absolute second
  argument replaces the first), `../../x` or, on Windows, `C:\...` or `\\host\share\...` wrote
  anywhere, and `./x` and `x` slipped past the "also written by" check. A generated name must now be
  a relative POSIX path whose parts are not empty, `.` or `..`, without control characters, `\`,
  `:` and the other characters Windows refuses (`< > " | ? *`), no part a Windows device name
  (`CON`, `PRN`, `AUX`, `NUL`, `COM1`-`COM9`, `LPT1`-`LPT9`, with any extension) or ending in a dot or
  a space, not a project file (`.mdatk.toml`), at most 255 bytes per part
  (`workflow::generatedNameProblem`). LuaStep::generate refuses such a name, the plan checks the
  names of every generator again (C++ ones too) and skips the step with `internal error while
  writing this step: the file name '../x' leaves the step directory ('..')`; names that differ only in
  case count as one file, and a step's file cannot be the master script or the summary. *Tested:*
  test_lua_security.cpp (SandboxNames.*), test_plan_security.cpp (PlanWriteNames.*).
- **WP-05: plan writes never follow a symbolic link** (MDBridge's own, from the security review; no
  MDATK version checks). MDATK (and MDBridge before) wrote
  `<path>.tmp` with an ordinary open, which follows a link, and created the step directories through
  links, so a plan directory unpacked from an archive with `01_x/<name>.sh.tmp -> ~/.bashrc` or `01_x
  -> ~/.config/autostart` overwrote files outside it, even with built-in steps only. The temporary
  file is now `<path>.<16 random hex>.tmp`, created exclusively without following a link (`O_CREAT
  | O_EXCL | O_NOFOLLOW`; on Windows `_O_CREAT | _O_EXCL`), for project saves too; and a plan file is
  written only when neither it nor any directory between the plan directory and it is a symbolic link or
  a junction (`core::writeFileInside`; otherwise the write stops with `refusing to write through a
  symbolic link`). The plan directory itself may be a link. *Tested:* test_plan_security.cpp
  (PlanWriteLinks.*: a linked step directory, a linked script, a planted temporary file, a project
  save), test_plan.cpp (PlanWrite.AtomicFilesWithoutLeftovers).
- **WG-17: a Windows path in a script for Linux is a warning** (plan section 5; MDATK 0.0.4.1 ...
  0.1.2 write such a path into the script silently, plan.py:268-278). On Windows a hand-picked file is a
  drive path (`C:/data/x.pdb`, the plan's generic form, WP-03) or a share (`\\host\share\…`,
  `//host/share/…`), which the step's script, run with bash on Linux or WSL, cannot open. The step
  gets a warning per input, naming the first such path: `Topology (parm7): a Windows path in a script
  for Linux / WSL: C:/data/sys.parm7; copy the file next to the plan or give its Linux path`
  (`workflow::kWindowsPathWarning`, `detail::isWindowsPath`). The scripts are written as before. On
  Linux no hand-picked path is one (a relative `C:/x` or `\\x` is a file below the current
  directory there, and POSIX reads a leading `//` as `/`). The tests that compare with MDATK's cases,
  recorded on Linux, leave the warning out of the comparison on Windows. *Tested:*
  `PlanResolve.AWindowsPathInAScriptForLinuxIsAWarning` (drive and share forms, once per input; on Linux
  none), `PlanResolve.HandPickedFiles` (on Windows the temporary directory is a drive path).

## Workflow: the runner (src/workflow/runner.cpp, src/core/process.cpp; milestone 7 W1-C)

MDATK's `mdatk/workflows/runner.py` in C++ (`workflow::runJobs`, `runScript`, `runnerProblem`;
`plan_jobs` and `separate_scripts` are W1-A's `Plan::jobs` / `Plan::separateScripts`): the main
scripts of the selected steps one after the other with `bash <script>` in the script's directory, the
output (standard output and error merged) passed on line by line as Python's text mode reads it
(universal newlines, nothing else stripped, bytes that are not UTF-8 as U+FFFD), the line `==== step
NN: <title> - bash <script>` before each, one step-log entry per script (step `NN`, the step's title
and citations, command `bash <script>`, directory, output, summary `exit status N`; ok / failed /
cancelled), the first failure stops the run (`<script> (step NN) exited with status N`; a missing
script: `<path> does not exist (write the plan's files first)`, logged `ScriptFailed: ...`), a
cancel ends the script's process group (SIGTERM, SIGKILL after 10 s) and logs the step cancelled
with the output so far, Ctrl-C (core::Cancelled from the output callback) the same, scripts marked
"run separately" are listed and never started. *Tested:* tests/workflow/test_runner.cpp:
`Runner.RunsLogsAndStops` and `Runner.KeyboardInterruptStopsTheScriptAndKeepsOutput` (the
counterparts of test_projectfile.py's two runner tests), fake scripts that fail to start, hang, ignore
SIGTERM, break the output callback and print mixed line ends (`Runner.*`); the `workflow run` cases of
cli_cases.json (W2-E's command, "Workflow: the commands").

- **WG-02 (run): a step with errors is reported, its readers are not started** (MDATK 0.1.0
  `cli._run_plan_scripts`, ported). MDATK 0.0.4.1's `plan_jobs` silently leaves a step with errors
  out and runs the steps that read from it on whatever an earlier run left in its directory.
  `workflow::selectRun` gives, for the selection, the steps with errors (`<label> has errors and was
  not run: <errors joined by '; '>`), the steps that read from them through connections, directly or
  not (`<label>: not started (it reads from a step with errors)`), and the jobs of the others, which
  run; `workflow run` then exits 1 (W2-E, as improvements_workflow.py records it). A step whose
  generator fails while writing (WP-01) counts as a step with errors (`internal error while writing
  this step: <text>`). The planner's *Run…* uses the same selection (W3-B). *Tested:*
  `RunSelection.StepsWithErrorsAndTheirReaders`, `RunSelection.AFailedGeneratorIsAStepWithErrors`;
  cli_cases.json `workflow_run_errors_upstream`.
- **WR-01: a reader of a step with errors outside the selection is not started either.** MDATK 0.1.0
  to 0.1.2 look for steps with errors only among the selected steps, so `workflow run --step 3` (or a
  *Run…* of one box) still runs step 03 when step 01, which it reads from, has errors. MDBridge
  leaves out every selected step with a step with errors upstream (`Plan::brokenSources`), with the
  same line, and `workflow run` exits 1 then too (tests/parity/improvements_workflow.py records the
  same rule for the command; no committed case changes). *Tested:*
  `RunSelection.StepsWithErrorsAndTheirReaders` (the selection `m` alone); the command
  (`run --step 3`, `write --force --run`): `WorkflowCommands.ReadersOfAStepWithErrorsOutsideTheSelectionAreNotStarted`.
- **WG-13: scripts written with other settings are not run** (owner decision D14). MDATK runs
  whatever is on disk (runner.py:88-128), so after a settings change without *Write* the old script
  runs under the new step's title and citations. Before a run every selected step's files are
  generated and compared with the disk, the program's version after its name (`MDBridge 0.7.0`,
  also `MDATK ...`) and dates (20YY-MM-DD) masked as improvements_workflow.mask() does
  (`workflow::maskVersionAndDates`), so files written on another day or by another version still
  count as the same: a step with a file that differs is `step NN: its files on disk were written
  with other settings; write the plan first`, one whose files are only missing is `step NN: its
  files are not written yet; write the plan first`, and nothing runs (`error: nothing was run (use
  --force to run the scripts on disk anyway)`; `--force` runs them, W2-E). Not handled in MDATK
  0.1.2. *Tested:* `RunSelection.FilesWrittenWithOtherSettings`, `RunSelection.MaskVersionAndDates`;
  cli_cases.json `workflow_run_unwritten`, `workflow_run_stale`, `workflow_run_stale_force`.
- **WG-16: a run ends with the last program its script started** (MDATK 0.1.0 for the cancel). MDATK
  0.0.4.1's cancel checks whether the script still runs and does nothing once it has ended, so a
  program the script left running in the background (which keeps the output open, so the run goes
  on) could not be cancelled. MDATK 0.1.0 also signals the group then, but its run returns as soon as
  the output is closed, so a program that redirected its output runs on unseen and outside the run.
  MDBridge's script keeps its process group (Windows: its job object) until no process of it is left
  (`core::process::RunOptions::untilAllEnd`; a zombie no init collects does not count): the run, and
  the next script, wait for such programs, and a cancel ends them, whether they hold the output or
  not. Processes that leave the group (`setsid`, daemons) are not followed. *Tested:*
  `Runner.CancelEndsAProgramTheScriptLeftRunning` (both kinds, the cancel after the script ended),
  `Runner.TheRunWaitsForProgramsTheScriptLeftRunning`.
- **WR-02: scripts run in a session of their own and inherit no descriptor; a cancel always
  reaches the program.** MDATK starts the scripts with `start_new_session=True` and (as every
  subprocess on POSIX) `close_fds=True`; 0.0.12 states it because a script started from the AppImage
  must not inherit the runtime's keepalive pipe or its descriptor on the mount, which kept the AppImage
  mounted while a program the script started ran (CHANGELOG 0.0.12). M5's process runner started its
  programs in a process group only and let every descriptor without close-on-exec through. Now the
  scripts get a session (`RunOptions::newSession`: no controlling terminal, so a program reading the
  terminal cannot stop the run) and no program MDBridge starts (cpptraj and `conda run` included)
  inherits a descriptor beyond 0-2. The process runner also honours a cancel while a program runs on
  with its output closed (it waited for it without a limit), and an exception of the output callback
  ends the program's group before it propagates (it left the program running). *Tested:*
  `RunnerProcess.SessionDescriptorsAndCancelWithoutOutput`,
  `Runner.AnErrorOfTheOutputCallbackStopsTheScript`; `Process.*` and `Cleaning.Cancel` unchanged.
- **WR-03: scripts started from a desktop-menu launch get the shell's set-up** (MDATK 0.0.14,
  `started_without_terminal`, `interactive_shell_env`, `script_environ`, ported). Started from the
  applications menu, the program has the desktop session's environment, which never ran `~/.bashrc`,
  so what is set up there (`source ~/amber.sh` for pmemd.cuda, usually after the "not interactive:
  return" guard) is missing from the scripts. Without a terminal (TERM unset, empty or `dumb` and none
  of standard input, output and error a terminal) the scripts get the environment of `bash -i`, read
  once per starting environment (30 s at most; without PWD, OLDPWD, SHLVL, `_`, PS1, PS2,
  PROMPT_COMMAND), with the line `MDBridge was started without a terminal: the script gets the
  environment of an interactive shell (~/.bashrc), as from a terminal`; when bash cannot give it, a
  warning names the step's *Setup commands*. `MDBRIDGE_SHELL_ENV=1` / `0` (MDATK_SHELL_ENV) forces it
  on or off; callers can also choose (`ShellEnvironment`). The scripts start from the program's own
  environment without the AppImage's additions (CMD-07), which covers MDATK 0.0.11's "your own
  PYTHONPATH" (MDBridge sets none). *Tested:* `RunnerEnvironment.StartedWithoutTerminal`,
  `RunnerEnvironment.InteractiveShellOfADesktopLaunch` (a `~/.bashrc` that exports a variable, one
  that never finishes). `workflow run` and `write / generate --run` use `Automatic` (W2-E); the parity
  harness, whose runs have no terminal, sets `MDBRIDGE_SHELL_ENV=0` (cli_parity.py `WF_ENV`).
- **WR-04: a script that uses conda finds it although conda is not on PATH** (MDATK 0.0.13
  `conda_on_path`, ported). `conda init` puts conda on PATH in `~/.bashrc`, for interactive shells
  only, so a step with a *Conda environment* run from a program started from the menu failed at
  once with "conda: command not found". When the script calls `conda activate`, `conda shell.bash`
  or `conda run` outside a comment and conda is not on its PATH, conda is looked for as the cleaning
  finds it (`$CONDA_EXE`, the usual installation directories, `~/.conda/environments.txt`) and its
  `condabin` directory (else that of `bin/conda`) is put first on the script's PATH, with the line
  `conda is not on PATH here (conda init sets it up for interactive shells only): using <conda>`;
  found nowhere, a warning says how to set CONDA_EXE. The scripts are unchanged. *Tested:*
  `RunnerEnvironment.CondaOnPath`.
- **WR-05: a cancel between two scripts starts no other.** MDATK 0.0.4.1 notices a cancel only
  while a script runs, so a cancel just after one script ended starts the next, ends it within
  0.2 s and logs it cancelled. MDBridge checks before each script and starts none (no entry; the
  jobs left are reported cancelled), as MDATK 0.1.x's scheduler does. The runner also reports each
  job's state (queued, running, ok, failed, cancelled, skipped) for the planner's boxes (W3-B).
  *Tested:* `Runner.MissingScriptStatesAndCancelBetweenScripts`.
- **WR-06: on Windows the message names MDBridge** (owner decision D12: MDATK's behaviour, written
  but not run): `The generated scripts are bash scripts for Linux; MDBridge on Windows writes them
  but cannot run them. Copy the project folder to a Linux machine or cluster, or open it in WSL
  (Windows Subsystem for Linux), and run each script there with: bash <script>` (MDATK: `MDATK on
  Windows ...`), as the error of the run and the summary of its failed step (`ScriptFailed: ...`).
  Without bash on PATH elsewhere: `bash was not found on PATH; the generated scripts need bash
  (Linux, a cluster or WSL)`, as MDATK. *Tested:* `Runner.WindowsDoesNotRunScripts` (Windows CI),
  `RunnerEnvironment.RunnerProblemWithoutBash`.

## Workflow: the Amber step types (src/workflow/lua/steps/amber-*.lua; milestone 7 W2-A)

`amber-build`, `amber-restraints` and `amber-md` are Lua ports of MDATK v0.0.4.1's
`mdatk/workflows/amber.py` (MDATK's own code), with the shared modules `amber_common.lua` (tables
by id, the NBfix19 / 0BPh lines, the MDBRIDGE lines of scripts that run MDBridge) and
`secstruct.lua` (`secondary_structure`, `restraint_pairs`, `restraint_window`, shared with SimRNA and
Phenix; `mdb.require("secstruct")`). The restraint pairs, their window and the DISANG text of an
existing topology are C++ (`workflow/restraints.hpp`: restraint_pairs, restraint_window and
`scripts/helix_dist.py`'s parm7 reading, ported) behind `mdb.restraints`, so the step's plan-time
DISANG file, the helper script and `workflow restraints` write the same text. Every case of
`tests/data/workflow` with an Amber step (amber-build, amber-restraints, amber-md, templates, plan:
MDATK with `tests/parity/improvements_workflow.py`) runs through these generators byte for byte
(files, issues and their order, ports, port values, box text, resources) under two Lua hash seeds,
and every written script passes `bash -n` (`tests/workflow/test_plan_cases.cpp`);
`tests/workflow/test_amber.cpp` holds the counterparts of MDATK's Amber tests (test_workflows.py,
`AmberMdatkTests.*`) and the module and restraint tests. The L-RNA naming through `mdbridge pdb
clean` is D3 (with the restraint dictionaries, W2-D) and the secondary-structure file without a
sequence WG-10 (implemented in `secstruct.lua`).

- **WG-01: hand-picked paths are quoted in shell lines** (MDATK 0.1.0). MDATK 0.0.4.1 writes a
  chosen path with spaces unquoted (`-c /tmp/my dir/sys.rst7 -ref /tmp/my dir/sys.rst7`), so the
  shell splits it. The generators pass every hand-picked input path that is a word of a shell line
  through `shell_quote` (the PDB of the preparation, the topology of the restraint script, the
  starting coordinates of the pmemd lines; ordinary paths keep their text; `TOP="..."` keeps
  MDATK's double quotes). A DISANG file whose path has white space is an error of the MD step,
  since the mdin namelist cannot hold it: `Restraints (DISANG): pmemd reads DISANG= up to the first
  space, and this path has one: <path>; give the file a path without spaces`. *Tested:* the cases
  `tool:amber-*:spaced-paths`, `tool:amber-md:spaced-restraints-only`, `tool:amber-md:quote-in-path`.
- **WG-04: a stage in segments ramps its temperature once** (MDATK 0.1.0). MDATK 0.0.4.1 runs
  segments 2-N of a ramped stage with the ramp again (`temp0=0.0` and the TEMP0 schedule from
  `tempi`). Segments 2-N read `<stage>-cont.in`, the stage without the ramp (`temp0`, no TEMP0
  schedule; written also when the first segment continues velocities but ramps). *Tested:*
  `tool:amber-md:segments:heat=3`, `...:heat=3+ramp`, `...:eq=2+ramp-continued`.
- **WG-05: a stage named like another stage's segment run is an error** (MDATK 0.1.0): `stages eq
  (segment 1) and eq-001 would write the same files (<project>_<NN>_eq-001_…): rename one of them`
  (also for the continuation input `<stage>-cont`), where MDATK 0.0.4.1 accepted both and `finished`
  then skipped the second. *Tested:* `tool:amber-md:segments:eq=2+stage-eq-001`,
  `...:heat=2+stage-heat-cont`, `...:eq=2+eq-001=2`.
- **WG-06: the default restraint mask counts residues as tleap reads them** (MDATK 0.1.0
  `count_solute_residues`). MDATK 0.0.4.1 counts (chain, number) pairs, so a duplex with blank
  chain ids and both strands numbered from 1 gives `:1-4` for 8 residues. A new residue starts
  wherever the name, chain or number changes or a TER intervenes; waters of the preparation's list
  and ions are not counted. *Tested:* `tool:amber-build:fixture:blank_chains`,
  `plan:amber-build+md:blank_chains`, `template:amber:written`.
- **WG-11: non-finite numbers are refused** (owner decision D13; no MDATK version has it).
  MDATK's `Option.coerce` accepts NaN and infinity for float settings (its range checks are false
  for NaN; `inf` fails them only as "must be <= 50"), and the scripts then fail: `workflow generate
  amber-build --set buffer=nan` ends with "not enough values to unpack". `core::Option::coerce`
  refuses them: `buffer: expected a finite number, got nan` (inf, -inf); a project's value falls
  back to the default with that warning (`... - using the default`), the command line reports it.
  *Tested:* `tool:amber-build:buffer=nan / inf / -inf`, `tool:amber-md:stages.3.dt=nan / inf / -inf`
  (no longer pending), `StepTypeCoerce.MatchesMdatk` (coerce_cases.json, recorded with the patch:
  `improvements_workflow.apply_coerce`).
- **WG-12: an integer setting given as infinity is a message, not a traceback** (MDBridge's own; not
  fixed in MDATK 0.1.2). MDATK's `Option.coerce` calls `int(float(value))` (schema.py:89-90), so
  `--set stages.0.maxcyc=1e400` (or `inf`) raises an `OverflowError` that neither the planner nor the
  command line catches (cli.py:1014): the CLI ends with a Python traceback. `core::Option::coerce`
  raises `cannot convert float infinity to integer` (Python's own text, as for NaN: `cannot convert
  float NaN to integer`), which the planner shows as the setting's issue and the command line as an
  `error:` line; a project's value falls back to the default with that warning, as WG-11's. On the
  test side `improvements_workflow.py` (`_patch_coerce`) makes MDATK raise the same ValueError.
  *Tested:* the cases `tool:amber-md:stages.0.maxcyc=inf` and `...=nan` (amber-md.json),
  `StepTypeCoerce.Messages`, `StepTypeCoerce.MatchesMdatk` (coerce_cases.json).
- **WG-22: TIP4P-D water cites the CHARMM22 ions it loads** (MDBridge's own; no MDATK version). With
  TIP4P-D water, AmberTools 26's `leaprc.water.tip4pd` (which `leaprc.RNA.Shaw` of the DESRES force
  field sources too) loads `frcmod.ions_charmm22` ("Ion parameters from CHARMM22. Beglov D & Roux B
  (1994) J. Chem. Phys. 100, 9050-9063": Na⁺, K⁺, Cl⁻, Mg²⁺) and no Joung-Cheatham or Li-Merz
  file (its header comment still names the TIP4P-Ew set; checked in the AmberTools 26 package of
  `data/sources/amber`), but MDATK cites `ions_jc` and `ions_lm126`. With TIP4P-D and ions added the
  step cites the new resource `ions_charmm22` (Beglov & Roux 1994, Crossref-verified, joined to the
  citation table through `tests/parity/improvements_citations.py`, as CIT-04 did) in their place,
  and its water check starts with the info `TIP4P-D: leaprc.water.tip4pd loads the CHARMM22 ion
  parameters (frcmod.ions_charmm22, Beglov & Roux 1994) for Na⁺, K⁺, Cl⁻ and Mg²⁺, not the
  Joung-Cheatham / Li-Merz sets` (with `; Mg²⁺ with the 12-6 model is CHARMM22's (microMg / nanoMg
  replace it)` when Mg²⁺ is added with the 12-6 model). With DESRES and another water model that
  model's leaprc, loaded after `leaprc.RNA.Shaw`, sets the ions again, so the citation follows the
  water. The Correction to Kührová et al. 2019 repeats its DESRES runs with these CHARMM22 ions.
  *Tested:* `tool:amber-build:water=tip4pd`, `AmberMdatkTests.Tip4pdCitesTheCharmm22Ions`.
- **WG-23: helix restraints read DNA and L-DNA topologies** (milestone 8 W0-B; MDATK 0.0.16's
  `helix_dist.base_letter` and `same_base`, unchanged in 0.1.2). The amber-restraints step failed on
  every DNA build: `base_letter` turned `DT` into `T` while the secondary structure reads T as U, so
  each A·T pair was refused (`residue 14 is DT in the topology but the secondary structure expects U`),
  and it stripped one prefix only, so L-DNA's `LDG` (`LDG5`, and 0.1.x's `LDG` at every position) read
  as `DG`. Every R / L / D prefix now goes (`LDG5` -> G) and a topology's T matches the U of the
  secondary structure; RNA names give the letters they gave. The same change is in
  `workflow::restraints` (the plan-time DISANG file, the step's topology check, `workflow restraints`)
  and in the helper text (`tools/extract_workflow_helpers.py` PATCHES, the lines of MDATK 0.0.16: the
  patched body equals later MDATK's `helix_dist.py` body byte for byte; since WG-28 the step runs
  `workflow restraints --pairs` and the text stays for `mdb.helper`, D6). *Tested:*
  restraints/cases.json (`command`: the DNA, L-DNA (both namings), L-RNA and hybrid cases, MDATK
  0.0.4.1's refusal under `mdatk`; `pairs`: the WG-23 helper text run on each fixture);
  `RestraintsWg23.*`; the helper text of every amber-restraints case (workflow cases, lua-api
  embed_cases.json, the GUI planner case).
- **D9: the physics fixes of MDATK 0.0.5-0.0.11 in the Amber build** (owner decision D9). (1)
  *Separate HO and O2 Lennard-Jones types first* (`split_types`) is on by default (MDATK 0.0.5.1):
  tleap gives HO the LJ type of water HW and O2 that of carbonyl O, so NBfix19's HO pairs otherwise
  reach every water hydrogen; without it a solvated NBfix19 build warns (0.0.4.1: an info). The
  default is MDBridge's schema (`tools/gen_step_types.py` applies
  `improvements_workflow.apply_schema_defaults`; step_types.inc and the M5 project goldens of
  `make_workflow_goldens.py` regenerated with it, so a new amber-build node and the wizard's scratch
  record have it on; a project that sets it keeps its value). (2) L-RNA atom types take
  `TYPE[:REFERENCE]`; with microMg / nanoMg every L-RNA type gets the Mg²⁺ pair term of its D-RNA
  twin (`LD` and `LE` as OS, `LH` as OH by default; MDATK 0.0.5), written after the CP lines; a
  type without a reference is an error. (3) The microMg / nanoMg frcmod defines the ion for both
  type names `Mg2+` and `MG` (0.0.5). (4) A two-pass build leaves the Mg²⁺ lines of the extra ParmEd
  commands out of the dry pass (0.0.5.1). (5) The lanthanide trap (0.0.11): with the input PDB
  present and L residues in it, the names written for them must be units of the own libraries or
  mapped with `addPdbResMap`, else an error naming the map lines to add (tleap reads LA / LU as
  lanthanum / lutetium ions). *Tested:* the D9 cases of amber-build.json (`split_types=False`,
  `mg_model=*+lrna_types*`, `lrna_types=bad`, `two_pass+parmed_extra-mg`, `fixture:l_duplex:*`),
  `AmberMdatkTests.AmberBuildWarnings`, `...AmberBuildOptimisedMgFiles`,
  `ProjectIo.*` (the regenerated goldens).
- **AM-01: relative file names of the settings are looked up in the plan.** MDATK's plan-time
  checks of an own CP frcmod and of extra residue libraries look a relative name up in the
  program's working directory and the step directory relative to it (`os.path.isfile(path)`), so the
  result depended on where the program was started. MDBridge looks it up in the plan directory and in
  the step directory there (an absolute name as it is); a name found nowhere is treated as MDATK
  treats it (a library in leap's search path: "cannot check ... until the file can be read"; no
  frcmod check). MDBridge's own: MDATK 0.1.2 adds the step directory under the plan root but still
  looks in the working directory first (amber.py `_lib_paths`). *Tested:* `tool:amber-build:fixture:cp_frcmod-new-types`,
  `tool:amber-build:fixture:l_duplex:libs-unread`.
- **AM-02: NBfix19 cites its own paper.** MDATK cites NBfix19 (resource `nbfix19`) with the gHBfix19
  paper alone (Kührová et al. 2019), whose NBfix set is an earlier attempt; the pair terms MDATK
  writes are those of Mlýnský, Kührová, Bussi, Otyepka, Šponer & Banáš, J. Chem. Theory Comput. 22,
  9154-9166 (2026), doi:10.1021/acs.jctc.6c00924 (its Supporting Information's `parmed_NBfix19.in`;
  `data/sources/nbfix/README.md`), which MDATK's own ParmEd comment names ("for details, see Mlynsky
  V., ... 2026"). The resource now cites both, Kührová et al. 2019 then Mlýnský et al. 2026
  (Crossref-verified; `RESOURCE_KEYS` of `tests/parity/improvements_citations.py`, applied by
  `tools/gen_citation_data.py`), so the "Please cite" block of every NBfix19 build and the project's
  citations name it. MDBridge's own (MDATK 0.1.2's `nbfix19` still cites `kuhrova2019` alone; MDATK 0.1.3
  cites both, the 2026 paper first, which MDBridge follows since AM-06).
  *Tested:* citation_cases.json, the amber-build cases' scripts.
- **AM-03: an own CP frcmod warns that NBfix19 reaches the ribose O4'.** (kept as recommended: owner decision of 2026-11-29) With *CP parameters: Own
  frcmod file* the NBfix19 masks stay `@%O2` / `@%OS` (MDATK), and in Amber's RNA.lib OS types the
  ribose O4' as well as the bridging O3' / O5' (the CP library retypes only O3' / O5' to OR:
  `cp-lib.py`'s RETYPE table). So `changeLJPair @%HO @%OS 3.03 0.01` also changes every HO-O4' pair,
  which the published NBfix19 pairs (bridging OR and non-bridging OP of the CP topology, the SI's
  `parmed_NBfix19.in`) leave out. MDBridge keeps the masks (changing them would need a new LJ type
  for O3' / O5', an owner decision) and warns after the CP checks: `with an own CP frcmod the NBfix19
  pair 'changeLJPair @%HO @%OS' also acts on the ribose O4' (atom type OS, as O3' and O5'), which the
  published pairs (bridging and non-bridging phosphate oxygens, @%OR / @%OP of the CP library) leave
  out; the retyped CP library keeps it to O3' / O5'` (keys cp_source, nbfix19). MDATK 0.1.2 warns
  about O4' only for DNA. *Tested:* `tool:amber-build:cp_source=frcmod`,
  `tool:amber-build:fixture:cp_frcmod-new-types`, `AmberMdatkTests.MgPairsCoverCpTypesAndWarn`.

- **AM-06: NBfix19's paper is cited first and recorded** (follows MDATK 0.1.3; milestone 8). *What:* the
  resource `nbfix19` cites Mlýnský et al. 2026, the paper the pair values come from, before Kührová et al.
  2019 (AM-02 had 2019 first), and its note says which is which ("The pair values are those of Mlýnský et
  al. 2026 (docs/NBFIX19.md); gHBfix19, which they replace, is from Kührová et al. 2019 (correction: ...)");
  so every NBfix19 build script's *Please cite* block and the project's citation list name it first. The
  ParmEd input's comment gives its full reference (MDATK 0.1.3's three lines: "... of Mlynsky V., Kuehrova
  P., Bussi G., Otyepka M., Sponer J., and Banas P., JCTC 2026, 22, / # 9154-9166,
  doi:10.1021/acs.jctc.6c00924; the pair values below are that paper's"), and the option's help names both
  papers and the new docs/NBFIX19.md (the values, the Supporting Information's ParmEd file they were checked
  against, the main text's sentences as MDATK 0.1.3 quotes them, how MDBridge applies the masks). The values
  are unchanged. tools/gen_workflow_tables.py applies the comment (`nbfix19_header`, a DOCUMENTED difference)
  and the expected data the same lines and help (improvements_workflow.py `nbfix19_texts`,
  improvements_citations.py `RESOURCE_KEYS`, `RESOURCE_NOTES`). *Why:* the citation and the record should
  name the source of the numbers MDBridge writes; MDBridge's record checks them against the Supporting
  Information itself, which MDATK 0.1.3 could not read. *Tested:* `AmberTables.Nbfix19IsTheDocumentedSource`
  (the document's table, the written ParmEd pairs with the CP library's names, the comment, the citation
  order: MDATK 0.1.3's tests/test_nbfix19.py), citation_cases.json, the amber-build cases' scripts and
  ParmEd inputs, step_types.json.
## Amber files: the CP library and TIP4P/2005 (src/io/amber_*.cpp, src/app/commands/amber_commands.cpp; milestone 8 W0-D)

amber-build's two helper scripts that read AmberTools' own files, `cp-lib.py` (MDATK's
`scripts/cp_retype.py`; `rna_ff = ol3cp`, `cp_source = lib`, the defaults) and `tip4p2005.py`
(`scripts/tip4p2005.py`; `water = tip4p2005`), are ported to C++ on a small Amber file layer in `io`
(`amber_off.hpp`: OFF libraries as sections and quoted rows; `amber_parm.hpp`: parm*.dat blocks, term
columns and multi-term groups, polarizability rows; `amber_helpers.hpp`: the two helpers, text in and
out, and their runs), and run as `mdbridge amber cp-lib AMBERHOME OUTPUT_DIR` and `mdbridge amber
tip4p2005 AMBERHOME|tip4pewbox.off OUTPUT_DIR` (owner decisions D2 and D7 of docs/specs/m8-plan.md). The
files written, the line on standard error and the exit status (0, 1) are the helpers' byte for byte for
the same input files, except as below; numbers are formatted as Python formats them (correctly rounded
`.4f` / `.6f`, `nan`), the M sites computed in Python's order of operations (no fused multiply-adds;
`sum()` with the Neumaier compensation of Python 3.12 and later). MDATK's own code, ported. Both helpers
are byte-identical in MDATK 0.1.0-1 and 0.1.2 (checked: `diff` empty, no CHANGELOG entry), so the port
follows 0.0.4.1, which is also 0.1.2's design; MDATK never made them commands (0.1.2 still embeds them
under its rule that helpers run "anywhere python3 exists"). MDBridge departs from that rule for the
reasons of m8-plan section 2 (MDBridge ships no Python; the default Amber build already runs MDBridge, D3;
one implementation instead of a C++ one and a frozen text). amber-build's scripts run the commands since
milestone 8 W1-A (WG-29). The published numbers come from
`data/sources/nbfix/cp_types.tsv` and `tip4p2005.tsv` (the latter now also records the gas constant the
helper converts epsilon/k with, `R_KCAL` = 1.987204e-3 kcal/(mol K), which `tools/extract_workflow_helpers.py`
checks too); no AmberTools file is bundled or copied. `amberFiles()` names the AmberTools files each
reads, for the cluster stages of D12 (W1-D). Common to both commands: the arguments are parsed by
MDBridge's command line (a missing argument exits 2 with its message, `-h` prints the help and exits 0,
where the helpers printed their usage line and exited 2), paths join with '/' as posixpath does and
appear in messages as given, a file is read as Python's text mode with a UTF-8 locale reads it (strict
UTF-8 with Python's UnicodeDecodeError message, universal newlines), the OSError texts are Linux's on
every platform (`[Errno 21] Is a directory` for a directory read or written, `[Errno 20] Not a directory`
for an output directory under a file), and the files get LF line ends everywhere (they are read by tleap
on Linux or WSL; the helpers' text mode would write CR LF on Windows). *Tested:* `tests/data/amber`
(`tests/parity/make_amber_cases.py`: MDATK's `main` of both helpers on synthetic AmberTools files, 41
runs, and `pol_table` on 12 texts), replayed by `AmberHelpers.MatchMdatk` (the io functions) and
`AmberCommands.MatchMdatk` (the commands: status, standard error, every file left in the directory);
`AmberConstants.*` (the sources); `AmberToolsFiles.*` with MDATK's test_cp_retype_helper_on_ambertools
assertions when `MDBRIDGE_TEST_AMBERHOME` (or `MDATK_TEST_AMBERHOME`) names an AmberTools installation
(skipped otherwise; run locally on AmberTools 26's files, conda-forge build of
`data/sources/amber/README.md`: all five outputs byte-identical to the Python helpers').

- **AM-04: a parm10.dat without its five blocks is named** (`amber cp-lib`). The helper splits
  parm10.dat at blank lines and takes MASS, BOND (after the hydrophilic line), ANGLE, DIHE and IMPROPER
  as blocks 1 to 5; with fewer it ends with Python's `ERROR: list index out of range`. MDBridge says
  `ERROR: parm10.dat: 3 of the blocks MASS, BOND, ANGLE, DIHE and IMPROPER (separated by blank lines)
  found; not an Amber parm*.dat file` (exit 1, as before). Everything else is MDATK's, also where its
  layout rule is fragile: four blocks and a trailing blank line still give an empty IMPROPER block, a
  dihedral key repeated apart from its group adds no CP variants, and an improper variant whose reverse
  came before is left out (parm10.dat of AmberTools 26 has neither: checked), and lj_1264_pol_cp.dat
  repeats an OP row AmberTools 26's lj_1264_pol.dat already has (the same value, 0.569, as O2's).
  MDBridge's own (MDATK 0.1.2's helper is unchanged). *Tested:* `cp-lib:shortparm` (MDATK's message
  under `mdatk`), `cp-lib:fourblocks`, `AmberParm.BlocksOfAParmFile`.
- **AM-05: a broken TIP4P-Ew box is refused with a message, and its charges are always replaced**
  (`amber tip4p2005`). The helper crashed with a Python traceback on a box without an atoms or positions
  table (KeyError), with an empty line in the atoms table (IndexError) and on a water whose O-H vector or
  H-O-H bisector has zero length (ZeroDivisionError); a position line without three numbers gave
  `ERROR: not enough values to unpack (expected 3, got 2)` (or was accepted silently on an M-site line).
  MDBridge exits 1 with `ERROR: TIP4PEWBOX has no atoms table` (positions), `TIP4PEWBOX atoms table:
  line 3 is empty`, `TIP4PEWBOX positions table: line 2 has 2 numbers, expected x y z` and `TIP4PEWBOX
  water 1: an O-H vector or the H-O-H bisector has zero length, so the M site cannot be placed`. And
  where an atoms line ends in white space, the helper's `re.sub(r"\S+$", ...)` matched nothing and kept
  TIP4P-Ew's charges (0.52422 / -1.04844 in AmberTools) in a box named TIP4P/2005, without a word: a
  wrong water model. MDBridge replaces the last word before the white space (the white space kept).
  MDATK's other refusals keep their messages (not AmberTools' tip4pewbox.off, the atom order, the
  counts, Python's `could not convert string to float: 'x'`). MDBridge's own (MDATK 0.1.2's helper is
  unchanged). *Tested:* `tip4p2005:noatoms`, `...:nopositions`, `...:blankatom`, `...:degenerate`,
  `...:shortpos`, `...:trailing` (each with MDATK's result under `mdatk`), the refusals `...:twounits`,
  `...:wrongunit`, `...:order`, `...:count`, `...:badfloat`.

## Workflow: the modelling step types (src/workflow/lua/steps: farfar2.lua, simrna.lua, rnamake.lua, structure-builder.lua; milestone 7 W2-C)

MDATK v0.0.4.1's `farfar2.py` (farfar2, farfar2-models), `simrna.py`, `rnamake.py` and `buildstep.py`
(structure-builder), MDATK's own code, ported to Lua generators (plan 4.4; the schemas stay core's,
D2). Every case of their groups in tests/data/workflow, and of the templates and plan cases that use
them, runs through the real generator and the plan engine and equals MDATK's with these fixes, byte
for byte (files, issues and their order, ports through the connections, outputs, box text, resources,
master, summary), under two Lua string-hash seeds (`tests/workflow/test_plan_cases.cpp`, which uses
the bundled generator of every step type that has one, replay stubs for the others).
`tests/workflow/test_modelling.cpp` holds the counterparts of MDATK's tests of these steps
(test_workflows.py: FARFAR2 files and flags, FARFAR2 models with a fake Rosetta, SimRNA files,
RNAMake commands, bash -n of every script; test_builder.py: the two planner-step tests) and runs the
scripts with stand-in programs for the fixes below. The test side is `improvements_workflow.py`
(`_patch_modelling`, `_patch_builder`, `_patch_secondary_structure`). The API keeps an
`output_values` result made with `mdb.dict` in its own order (SimRNA's `trajectory, best, models`,
MDATK's dict order, which is not the order of its ports); plain tables still follow the ports.
Hand-picked inputs in these scripts' command lines are written through `shell_quote` (WG-01, MDATK
0.1.0: the RNAMake scaffold, the SimRNA start PDB, the FARFAR2 models' silent files, the builder's
model and map as before); the rna_denovo flags file keeps them as written, as MDATK 0.1.2 does.

- **WG-07: FARFAR2 and SimRNA runs that all fail fail the step** (MDATK 0.1.0, ported). MDATK
  0.0.4.1's run scripts have no `set -e`, report a failed run with an `echo` and end with `xargs`, so
  the step ends with status 0 when every rna_denovo / SimRNA run failed, and the master script goes on
  to the models step with nothing to read. Now a failed run returns 1 and leaves a mark in a temporary
  directory (`$FAILED`), the xargs line ends with `|| true`, and the script ends with `ERROR: every
  rna_denovo run failed (see above)` (SimRNA: `every SimRNA run failed`) and status 1 when every run
  failed, or warns `WARNING: N of M rna_denovo runs failed (see above): their models are missing`
  (SimRNA: `... their trajectories are missing`) and goes on. *Tested:* the cases
  (farfar2:*, simrna:*, the templates); `Farfar2.RunScriptReportsFailedRuns`,
  `SimRna.RunScriptReportsFailedRunsAndWritesTheTrajectory` (stand-in rna_denovo / SimRNA failing
  always or for odd seeds).
- **WG-08: SimRNA's clustering finds the first frame without a silent exit** (MDATK 0.1.0).
  `REF=$(ls runs/r*/*-000001.pdb 2>/dev/null | head -n 1)` under `set -eo pipefail` ends the script
  without a message when `ls` gets SIGPIPE (many runs) or finds nothing; it reads `... | head -n 1 ||
  true` now, so the next line's `ERROR: no first-frame PDB found in runs/` is what a user sees.
  *Tested:* the simrna cases; `SimRna.ClusterScriptRemovesEarlierClusters`.
- **WG-09 (modelling steps): each script removes its own earlier outputs first** (MDATK 0.1.0). The
  SimRNA clustering globs `<all>_thrs*_clust[0-9][0-9].trafl`, so the clusters of an earlier run with
  another threshold were rebuilt as models; the FARFAR2 models and their list and the RNAMake designs
  of an earlier run stayed beside the new ones as outputs. The clustering script now removes
  `<all>_thrs*_clust* <project>_<NN>_model-[0-9]*_<stamp>.pdb` before clustering, the FARFAR2 models
  script `rm -f <models>.txt <project>_<NN>_model-[0-9]*_<stamp>.pdb` before extracting, the RNAMake
  script `rm -f design.*.pdb <project>_<NN>_design-[0-9]*_<stamp>.pdb` before designing (with design
  PDBs on). (The VMD movie frames: W2-B.) *Tested:* the cases; `Farfar2Models.ScriptRunsWithFakeRosetta`,
  `SimRna.ClusterScriptRemovesEarlierClusters`, `Rnamake.ScriptRemovesEarlierDesigns`.
- **WG-10: a secondary-structure file without a sequence is an error that says so** (MDATK 0.1.0).
  MDATK 0.0.4.1 reads a file with the dot-bracket line only and no sequence typed into a model
  without chains and fails later with `internal error while checking this step: string index out of
  range`. The shared reader (`secstruct.lua`, W2-A's module, used by amber-restraints, simrna and
  phenix-rsr) gives `the secondary-structure file has no sequence line: type the sequence` (keys
  `sequence`, `input:<port>`); a typed sequence is used with the file's dot-bracket. *Tested:* the cases
  simrna:fixture:hairpin_no_sequence (and `+typed`), the same fixtures of amber-restraints and
  phenix-rsr; `SimRna.SecondaryStructureFileWithoutSequence`.
- **WG-18 / D6: the structure builder's script runs MDBridge, the same on every machine** (owner
  decision D6; no MDATK version changes it). MDATK writes `python3 -m mdatk build ...`, or the path in
  `$APPIMAGE` when the writing program is a frozen build, so one plan writes different scripts
  depending on how the program was started. The script now starts with
  `# MDBridge structure builder: <what>`, notes `MDBridge must be on PATH, or MDBRIDGE must name the
  program.`, sets MDBRIDGE after its header (`# MDBridge: the mdbridge program on PATH, unless MDBRIDGE
  names another`, `MDBRIDGE="${MDBRIDGE:-mdbridge}"`), runs `"$MDBRIDGE" build helix / mutate / fit
  ...` with MDATK's arguments and checks `ERROR: mdbridge build did not write ...`. When MDBridge runs
  as an AppImage (Linux: the runtime's `APPIMAGE` and `APPDIR`; `workflow::mdbridgeProgram()`, which
  the program passes as `PlanOptions::mdbridge`), the script names that AppImage instead: the note
  `MDBridge is the AppImage that wrote this script, unless MDBRIDGE names another program.`, the
  comment `# MDBridge: the AppImage that wrote this script, unless MDBRIDGE names another` and
  `MDBRIDGE="${MDBRIDGE:-<path>}"` (a path with characters other than letters, digits and
  `@%+=:,./-_` as `[ -n "${MDBRIDGE:-}" ] || MDBRIDGE='<path>'`, since bash reads `'` as a quote even
  inside `"${...:-...}"`); the plan summary says ``MDBridge: `<path>`, the AppImage that wrote the
  plan (MDBRIDGE in the scripts overrides it)`` under the step (WP-02). On Windows the scripts run on
  Linux / WSL, where the .exe means nothing: `mdbridge` from PATH. A Python setting other than
  `python3` keeps MDATK's script (`<python> -m mdatk build ...`, MDATK's title, note and check), so a
  user who runs MDATK's builder can still choose it. Every script that runs MDBridge gets these lines
  from one place (`mdb.text.mdbridge_lines(ctx)`, `text::mdbridgeLines`, which the summary's check
  uses too). *Tested:* the structure-builder cases (python=python3.12 keeps MDATK's text);
  `StructureBuilder.ScriptsRunTheAppImageThatWroteThem` (a path with a space, `'`, `$`, `` ` `` and
  `}`: the script runs that program, MDBRIDGE overrides it, the summary line sits under that step
  only), `StructureBuilder.ProgramIsTheAppImageWhenRunningAsOne`,
  `StructureBuilder.PlannerStepChecksAndScript`, `PlanSummary.NotesProgramAndChecks`.
- **WG-19: the FARFAR2 models script annotates every model** (MDATK 0.1.0). The DSSR loop globbed
  `<project>_<NN>_model-[0-9][0-9]_<stamp>.pdb` while the models are numbered `%02d`, so models 100
  and later were never annotated; it globs `model-[0-9]*` now (the same pattern as WG-09's
  removal). *Tested:* the cases farfar2-models:n_models=105 (and `+json`);
  `Farfar2Models.DssrAnnotatesModelsFrom100On` (101 models, all annotated).
- **WG-20: SimRNA without clustering writes the trajectory it promises** (MDATK 0.1.0). The step's
  output `trajectory` is `<project>_<NN>_simrna-all_<stamp>.trafl`, which only the clustering script
  wrote, so with clustering off a step reading it got nothing. The run script then ends with `# all
  replica trajectories of all runs`, `cat runs/r*/*.trafl > <all>.trafl` and the check that it was
  written. *Tested:* the case simrna:cluster=False;
  `SimRna.RunScriptReportsFailedRunsAndWritesTheTrajectory`.
- **MO-01: FARFAR2's existing FASTA and secstruct files are not read when the plan is checked.** With
  *Write FASTA and secstruct* off, MDATK opens the files named in the settings at plan time relative
  to the program's current directory (`open(path)`), while the flags file gives them to rna_denovo
  relative to the step directory, so a relative name gave the model of another file or none. MDBridge's
  generators read only their own inputs (ctx.existing handles of connected or hand-picked input
  files; the API's file access after the security review), so a named file is treated as MDATK
  treats a file it cannot read: no model in the port data, no length on the box, and *All helix
  residues* asks for a secondary structure (type it, or use *Write FASTA and secstruct*). The flags
  and the runs use the files as before. MDBridge's own (MDATK 0.1.2 still opens them, farfar2.py:252).
  *Tested:* `Farfar2.ExistingFilesAreNotReadAtPlanTime`; the
  case farfar2:make_inputs=False (empty names, as MDATK).
- **MO-02: RNAMake base pairs and SimRNA restraint keywords are read in ASCII.** MDATK matches a base
  pair with Python's `\d`, which also takes other Unicode digits (`A٢٢٢-A251`), and upper-cases a
  restraint keyword with Unicode rules (`ſlope` reads as SLOPE); RNAMake and SimRNA read neither.
  MDBridge takes ASCII digits and compares the keywords in ASCII upper case, so such settings get the
  step's existing error / warning (`'A٢٢٢-A251' is not a base pair like A222-A251`, `restraint line
  not understood: ...`). Settings of ASCII text behave as in MDATK (every case). MDBridge's own (MDATK
  0.1.2 unchanged: rnamake.py `BP_RE`, simrna.py `.upper()`). *Tested:*
  `Rnamake.Commands`, `SimRna.Files` (lower-case keywords pass, `ſlope` is not understood), the
  rnamake and simrna cases.
- **MO-03: the planner step refuses what the builder refuses.** The step's helix checks are the
  builder's (`check_helix`), so milestone 6's refusals reach the planner: a hh duplex of other bases
  than A (CH-19: MDATK 0.0.4.1's planner test expects a "mismatched" warning there), Hoogsteen
  strands with pyrimidines on strand 1 and the kinds RNA does not form (CH-18) are the step's errors
  with the builder's messages, so the plan does not write a script that would fail. *Tested:*
  `StructureBuilder.PairingsAndTriplexesInThePlannerStep` (MDATK's planner part of
  test_pairing_cli_and_planner_step, the hh expectation per CH-19), the structure-builder cases.
- **MO-04: a plan written on Windows keeps its absolute paths absolute** (MDATK 0.1.2 is unchanged).
  The plan writes absolute paths with `/` and, on Windows, the drive first (`D:/data/map.mrc`,
  WP-03). FARFAR2's flags and SimRNA's runs read the step's files from `runs/rNN`, so MDATK prefixes
  every path that does not start with `/` with `../../`, which made `-s ../../D:/data/helices.pdb`
  of a hand-picked file on Windows; refine.lua's check of hand-picked files (`is_abs`) missed them
  the same way. A path that starts with a drive letter and `/` or `\` counts as absolute too; on
  Linux nothing changes. *Tested:* `Farfar2.FilesAndFlags` (on Windows: `-s D:/data/helices.pdb`,
  `-edensity:mapfile D:/data/map.mrc`), the recorded farfar2 / simrna / phenix-rsr cases (Linux,
  unchanged).

## Workflow: the refinement and planning step types (src/workflow/lua/steps/dicts.lua, refine.lua, misc.lua; milestone 7 W2-D)

MDATK v0.0.4.1's `restraint-dicts` (dictstep.py), `phenix-rsr` and `coot-rsr` (refine.py), `note`,
`input-file` and `mdatk` (misc.py) as bundled Lua generators (MDATK's own code, ported; the
dot-bracket rules of phenix-rsr are W2-A's `secstruct.lua`). Every case of their groups in
`tests/data/workflow` and the templates and plans that hold them (`cryoem-refine`,
`plan:mdbridge-steps`, `plan:notes-and-analysis` ...) run through these generators and the plan
engine byte for byte, under two Lua string-hash seeds (tests/workflow/test_plan_cases.cpp: a step
type with a bundled generator runs it, the others are replayed); `tests/workflow/test_refine.cpp`
holds the counterparts of MDATK's `test_refine.py` (21 tests), of the restraint-dicts tests of
`test_dictionaries.py` (with the end-to-end run of the written script, a stand-in acedrg and
`mdbridge dict finish`) and the syntax check of every script these cases write (`bash -n`, Python
files `py_compile`). MDATK's later versions (0.1.1, 0.1.2) changed these step types only by features
of the post-parity phase (L-DNA, directory tags, new step types: D10), so the fixes below are
MDBridge's own unless named.

- **D3 (restraint dictionaries): the script renames with `mdbridge dict finish`.** MDATK 0.0.4.1
  writes a copy of its whole `dictionaries.py` next to the script (`<project>_<NN>_dictionaries_<stamp>.py`,
  role helper) and runs `python3 <copy> finish ...`, so the scripts carry MDATK's dictionary table
  (CHD-01: guanine H21 / H22 against the CCD) and none of milestone 6's fixes. MDBridge writes no
  helper; after the header (and its environment lines) the script sets
  `MDBRIDGE="${MDBRIDGE:-mdbridge}"` (with a comment saying so) and runs `"$MDBRIDGE" dict finish
  <work> --code <code> --group <group> -o <out> [--keep-names]`, MDATK's arguments, checked by
  `ERROR: mdbridge dict finish did not write <out>`; the plan summary names the program (WP-02).
  When MDBridge runs as an AppImage the lines are W2-C's `mdb.text.mdbridge_lines` (D6: the
  AppImage's path, quoted when it needs it). *Tested:* every restraint-dicts case and the `cryoem-refine` template;
  `DictionariesMdatk.test_step_script_contents` (no helper, the `dict finish` lines) and
  `test_generated_step_runs_end_to_end_with_a_fake_acedrg` (the written plan run with a stand-in
  acedrg and the Qt-free commands program: the four finished dictionaries equal what
  `tests/data/chem/dict_cases.json` records for `dict finish` of those inputs). MDATK's check that
  the copied helper runs on its own has no counterpart (there is no copy).
- **RF-01: the SMILES table is MDBridge's** (milestone 6 D13: messages that name the program say
  MDBridge). MDATK names its own table: "SMILES of 0A5 (MDATK table)", "# 0A5: ... - SMILES from the
  MDATK table", "XYZ is not in MDATK's table: ...", "(use the MDATK table for the phosphodiester
  form)". In MDBridge the table is chem/dictionaries' (`mdbridge dict list`: MDATK's twelve SMILES
  with the CCD's atoms, bonds and naming rules, CHD-01), which an MDBridge user knows by MDBridge's
  name, so the texts say "MDBridge table" / "MDBridge's table" (the SMILES are unchanged). MDATK 0.1.2
  unchanged (dictstep.py). *Tested:* the restraint-dicts cases (file
  descriptions and script comments; tests/parity/improvements_workflow.py patches MDATK the same
  way), `DictionariesMdatk.test_step_checks_custom_smiles_and_pubchem_options`,
  `test_step_pubchem_used_or_refused_when_writing`, `test_global_section_lower_case_code_and_wizard_preview`.
- **RF-02: the refinement steps name MDBridge's commands** (milestone 6 D13). MDATK's fixes read
  "convert with 'mdatk pdb clean --scheme ccd' first" (residue names Phenix / Coot do not know, L
  sugars with D names), "rename them to the CCD components (0A ...) with 'mdatk pdb clean --scheme
  ccd'" (a 5'-OH variant with a phosphate) and "annotate it with 'mdatk pdb annotate'" (no REMARK
  950 pairs), commands an MDBridge user does not have; MDBridge names `mdbridge pdb clean --scheme
  ccd` and `mdbridge pdb annotate`, which take the same options. MDATK 0.1.2 unchanged (refine.py).
  *Tested:* the `fixture:annotated`,
  `l_duplex` and `d_duplex` cases of phenix-rsr and coot-rsr,
  `RefineMdatk.test_amber_style_and_cpptraj_names_are_flagged`,
  `test_5prime_variant_with_a_phosphate_is_flagged`, `test_phenix_eff_from_annotation`.
- **RF-03: Phenix's stacking restraints say where STACK records come from.** With *Stacking from
  the annotation* on and no STACK record in the model MDATK says "the annotation has no STACK
  records (they come from the barnaba engine)"; MDBridge's `pdb annotate` has no Barnaba engine and
  writes no STACK records (CH-14), so the info reads "the annotation has no STACK records (they come
  from MDATK's barnaba engine; 'mdbridge pdb annotate' writes none)". MDATK 0.1.2 unchanged. *Tested:*
  `RefineMdatk.test_phenix_eff_from_annotation` (no case reaches it: a model with pairs is needed).
- **RF-05: the refinement checks know the L-DNA names MDBridge reads** (follows MDATK 0.1.2
  `refine.model_report` / `model_issues`, without 0.1.x's builder port data, D10). MDBridge reads the
  CCD's 2'-deoxy-L-ribonucleotides 0DA 0DC 0DG 0DT and MDATK's LDA ... as L-DNA (NA-01), which MDATK
  0.0.4.1's checks did not know: a model with 0DA got "Phenix does not recognise the residue names
  0DA x1 ... (Amber-style names); convert with 'pdb clean --scheme ccd' first", a CCD entry Phenix and
  Coot know, and a fix that cannot work (`pdb clean` renames RNA only, here as in MDATK). As in 0.1.2:
  0DA 0DC 0DG 0DT are CCD entries (the "... are Chemical Component Dictionary entries" info, no
  warning); DNA names the CCD lacks (DA5, LDA ...) get "<program> does not recognise the DNA residue
  names DA5 x1 (Amber-style names); rename them to the CCD components DA, DC, DG, DT (L-DNA: 0DA,
  0DC, 0DG, 0DT; no 5'/3' variants) first: 'mdbridge pdb clean' renames RNA only" and L-DNA sugars
  under D-DNA names "N DNA residues have L sugars but D names and would be restrained as D-DNA: ...";
  0.1.2's pointer to the builder's CCD names is left out (MDBridge's builder of 0.0.4.1 builds RNA).
  *Tested:* `RefineDna.LdnaNamesAreCcdEntriesAndDnaNamesGetTheirOwnFix` (both steps); the same
  messages from MDATK with improvements_workflow.py's port (checked by running it on that model; no
  case of tests/data/workflow has DNA).
- **RF-04: an existing-file step whose path is a directory warns.** MDATK checks the path with
  `os.path.exists`, so a directory passes as an existing file and feeds the next step a directory;
  MDBridge's check asks for a file and warns "file not found (yet): <path>" for a directory as for a
  missing file (the output still names the path, as MDATK's). MDBridge's own (MDATK 0.1.2 misc.py still
  uses `os.path.exists`). *Tested:*
  `PlanningSteps.ExistingFileFollowsItsKindAndPath`.
- **RF-06: the analysis step is labelled "MDBridge analysis"** (owner decision of 2026-11-28: "the
  label should become “MDBridge analysis”"). MDATK's step type `mdatk` is labelled "MDATK analysis"
  (misc.py `AnalysisTool.label`); in MDBridge the step hands its files to MDBridge's own analysis,
  so its label in the planner, the step lists, master scripts and summaries says so. The step type's
  key stays `mdatk`, so projects saved by MDATK and MDBridge keep loading. *Tested:* the label comes
  from `tools/gen_step_types.py` (`src/core/step_types.inc`, `tests/data/step-types`) with MDATK's
  schema patched as the expected data are (improvements_workflow.py `apply_schema_defaults`), so
  every workflow case with the step expects it; `PlanResolve.AmberPlanChainsFileNames`.

## Workflow: the GROMACS and VMD steps (src/workflow/lua/steps/gromacs.lua, vmd.lua; milestone 7 W2-B)

MDATK's `mdatk/workflows/gromacs.py` and `vmd.py` as bundled Lua generators (their schemas stay core's,
owner decision D2), with the helper scripts `convert.py` (amber2gmx) and `posre.py` (gmx_posre) written
from `src/workflow/helpers` (D4). Every gromacs and vmd case of `tests/data/workflow`, and every template
and plan case with such a step, runs through the real generators in `tests/workflow/test_plan_cases.cpp`
under two Lua string-hash seeds: files, issues and their order, ports, output values, box text and
resources equal MDATK's with these fixes. `tests/workflow/test_gromacs_vmd.cpp` holds the counterparts of
MDATK's tests of the two step types (test_workflows.py: GROMACS mdp / checks, Mg pairs reach GROMACS,
`amber2gmx` pairs and `gmx_posre` run with python3 on the helpers as written, VMD and groups, every
script passes `bash -n` and every helper compiles).

- **WG-01 (GROMACS): hand-picked paths with spaces stay one word** (MDATK 0.1.0, which quotes the
  conversion's and grompp's paths with `shell_quote`). MDATK 0.0.4.1 writes `python3 convert.py /my
  inputs/topology.parm7 ...`, `acpype -p ...` and, without a conversion, `grompp -c /my data/sys.gro -r
  ... -p /my data/sys.top` unquoted, so the shell splits them. Every path in a line of the GROMACS
  scripts goes through `shell_quote` (unchanged text for ordinary paths; an empty one stays empty, as
  MDATK writes it); the mdp files and the VMD Tcl script (which brace-quotes its paths) are unchanged.
  *Tested:* gromacs.json (tool:gromacs:spaced-paths), vmd.json (tool:vmd:spaced-paths);
  `Gromacs.HandPickedPathsWithSpacesAreQuoted` (conversion none, ParmEd and acpype, a quote in a name).
- **WG-09 (VMD): a movie is made of this run's frames only** (MDATK 0.1.0's line, unchanged in
  0.1.2). The movie script renders `frames/frame.%05d.tga` and joins every such file, so a run with
  fewer frames than an earlier one ended with the earlier run's last frames. The script removes them
  first: `# the frames of an earlier run go first`, `rm -f frames/frame.*.tga`, before VMD starts.
  *Tested:* vmd.json (tool:vmd:render=movie); `Vmd.MovieRemovesTheFramesOfAnEarlierRun` (the script run
  with stand-ins for vmd and ffmpeg after an earlier run's frame).
- **WG-21: L-DNA residues get GROMACS position restraints** (MDATK 0.1.0's `gmx_posre.is_nucleic`,
  unchanged in 0.1.2). The helper took LDA, LDT3 ... for something other than nucleic acid, so an L-DNA
  strand ran unrestrained in every stage with `-DPOSRES`. An `LD` prefix before the base letter now
  counts like the `R` / `D` / `L` prefixes; every name recognised before is recognised as before. This is
  the helper's only change (D4): `tools/extract_workflow_helpers.py` applies it to MDATK 0.0.4.1's body
  (its `PATCHES`, the text of MDATK 0.1.0) after checking the unpatched body against MDATK's `embed`, and
  `helpers.sha256` holds the patched body's sum. *Tested:* every gromacs case with position restraints
  (the helper's text); lua-api/embed_cases.json (posre); `GromacsHelpers.PosreRestrainsLDna` (old and new
  names through `is_nucleic`, an L-DNA topology through the helper's command line).
- **GV-01: a residue-group colour that is not `#rrggbb` is drawn grey** (MDBridge's own; MDATK 0.1.2
  unchanged). MDATK draws a colour of another length grey (0.5, 0.5, 0.5), but one of six characters
  that are not all hexadecimal digits (`#zz0000`, `#12345g`) raised `ValueError: invalid literal for
  int() with base 16`, so the VMD step wrote no files. Such a colour is grey too, as is one whose pairs
  Python's `int` read with a sign or a space (`#+f+f+f`). *Tested:*
  vmd.json (tool:vmd:group-colours, MDATK's crash recorded under `mdatk`);
  `Vmd.GroupColoursThatAreNotHexAreGrey`.
- **GV-02: a residue group's chain qualifiers reach the VMD selection** (MDATK 0.0.10's
  `residue_selection`, unchanged in 0.1.2). MDATK 0.0.4.1 dropped the chain of `A:30-40` and selected
  `resid 30 to 40`, so a group of one strand of a duplex whose strands are both numbered from 1 coloured
  both strands. Now `A:30-40` (also `A:30:40`) is `chain A and resid 30 to 40`, and a group with items of
  several chains, or with and without one, joins them: `(resid 1 to 12 20) or (chain A and resid 30 to
  40)`; plain ranges give the text as before. An item that is not a number or range still leaves the
  group out. Residue numbers are ASCII digits (Python's `\d` also took the digits of other scripts, which
  VMD cannot read). 0.0.10's translation of chain-group *selections* (`chainID A and resid 1:40`) belongs
  to its chain groups, a later feature, and is not ported. *Tested:* vmd.json (tool:vmd:chain-groups);
  `Vmd.ResidueSelectionsOfGroups`.

## Workflow: the commands (src/app/commands/workflow_commands.cpp; milestone 7 W2-E)

MDATK's `workflow tools / check / write / run / generate / template / restraints` (cli.py:371-417,
574-760, 934-994) on the plan engine, the bundled Lua generators and the runner: options, output texts,
JSON (check with non-ASCII text, the others ASCII-escaped, as MDATK's `json.dumps`), the step-log entries
of `write` ("workflow write", "Generated the plan's files") and of each script, and exit statuses (usage
errors 2, `error: <message>` 1). `run` (and `write --run`, `generate --run`) goes through the runner's
`selectRun` and `runJobs`, so WG-02, WR-01 (exit 1 also for steps left out because they read from a step
with errors outside the selection, or from a step `write --force --run` skipped), WG-13 / D14 (`run
--force`), WG-16, WR-02 ... WR-06 apply; the scripts get the shell environment `Automatic` (WR-03, MDATK
0.0.14; `tests/parity/cli_parity.py` sets `MDBRIDGE_SHELL_ENV=0` in the workflow cases' environment, as
those runs have no terminal). The plans get the per-operation limits of LUA-11 with Ctrl-C as their
Cancel, `mdbridgeProgram()` for the scripts that start MDBridge (D6, WG-18), and the restraint
dictionaries' `mdb.pubchem` the program's PubChem transport (`dict pubchem`'s, M6 D7) within LUA-18's
limits (only while files are generated for writing or `generate --dry-run`, never in the wizard's
preview; `mdbridge_commands_cli` has no transport: the step's script then notes "PubChem lookups need the
mdbridge program"). Every workflow case of `cli_parity.py` (75) gives MDATK's result with these fixes
(`tests/parity/improvements_workflow.py` apply_cli); `tests/cli/test_commands.cpp` (`Commands.MatchMdatk`)
runs them in-process, `tests/cli/test_workflow_commands.cpp` holds the counterpart of test_workflows.py's
`test_cli_workflow` and the tests named below.

- **WC-01: the hint of an unknown `--set` key names MDBridge's command** (owner decision, W1-A's
  question). `workflow generate vmd --set nothing=1`: `error: vmd has no setting 'nothing' (see: mdbridge
  workflow tools vmd)` (MDATK: `see: mdatk workflow tools vmd`, a command MDBridge does not have).
  MDATK 0.1.2 is unchanged. *Tested:* cli_cases.json (workflow_generate_unknown_setting);
  `PlanOverride.ApplyToolOverride`, `WorkflowCommandsMdatk.test_cli_workflow`.
- **WC-02: Ctrl-C stops what runs, as MDATK's KeyboardInterrupt does.** The scripts run in a session
  of their own (WR-02), so the terminal's SIGINT reaches only MDBridge; without a handler it would end
  MDBridge and leave the script running unseen. While a workflow action runs, a SIGINT handler sets a
  flag that cancels the generators of the plan's operations (LUA-11's Cancel: "the generator was
  cancelled") and a running script (the runner ends its process group, logs it `cancelled` with its
  output so far; MDATK 0.0.4.1 the same), and the action ends: `cancelled` and 130 when a script was
  stopped, `interrupted` and 130 otherwise, MDATK's two messages. *Tested:*
  `WorkflowCommands.CtrlCStopsTheRunningScriptAndLogsItCancelled` (a script that waits 30 s, SIGINT
  once it has printed: ended within seconds, the step log entry `cancelled` with the output).
- **WC-03: `workflow template` and the stamp `workflow write` saves edit the project under one lock**
  (MDATK 0.1.2 `projectfile.edit_workflow`). MDATK 0.0.4.1's `_edit_project_workflow` read the file and
  saved it in two steps, so another save (the analysis window, a second command) could slip in between
  and be lost. `core::editProjectWorkflow` refuses a parameter log first (save()'s message), then reads,
  edits and writes the file under the project's lock; relative paths stay as written, the step log is kept
  (the stamp is MDBridge's `mdbridge_version`: PRJ-16). The lock file `.<name>.lock` now exists also when the
  edit fails (an unknown template), as with MDATK 0.1.2. *Tested:* cli_cases.json (workflow_template_*,
  workflow_write_new_stamp*); `WorkflowCommands.TemplateEditsTheProjectUnderItsLockAndRefusesParameterLogs`.
- **WC-04: amber-md's topology path is quoted for the shell** (owner decision of 2026-11-29; MDATK
  0.1.2 still writes `TOP="<path>"`). Inside double quotes the shell expands `$`, a backtick and `\` and
  ends at `"`, so a hand-picked topology such as `/data/$run "b"/sys.parm7` named another file or broke
  the script. A path with one of these characters is written through `shell_quote`,
  `TOP='/data/$run "b"/sys.parm7'` (`'` as `'"'"'`); every other path (spaces and `'` included, which
  double quotes protect) keeps MDATK's `TOP="<path>"` byte for byte, so only the scripts MDATK got
  wrong change. *Tested:* amber-md.json (tool:amber-md:shell-characters-in-topology changes;
  tool:amber-md:spaced-paths and tool:amber-md:quote-in-path keep MDATK's text), cli_cases.json
  (workflow_generate_input_spaces, unchanged); every amber-md script passes `bash -n`.
- **WC-05: `workflow restraints` writes its DISANG file with LF line ends on every platform**, as the
  plan writes the amber-restraints step's file (WG-14). MDATK opens it in text mode, so on Windows it
  gets CR LF, which pmemd on Linux reads into its namelist values. On Linux nothing changes.
  MDBridge's own, as WG-14 (MDATK 0.1.2 unchanged). *Tested:*
  cli_cases.json (workflow_restraints*, Linux).
- **WG-24: `workflow restraints` fails when it has nothing right to write** (milestone 8 W0-B;
  MDBridge's own: MDATK 0.1.2's `cmd_workflow_restraints` is 0.0.4.1's). MDATK printed `ERROR: restraint
  distances must satisfy r1 ≤ r2 ≤ r3 ≤ r4` and wrote the file anyway with status 0, and with no
  restrainable pair it printed a warning and wrote an empty file with status 0, which a script then
  took for success or reported as "did not write". Both now end with status 1 and write nothing (an
  existing file stays as it was); the issues are printed as before, the no-pairs one as `ERROR: the
  secondary structure contains no restrainable base pairs` (the planner makes it an error of the
  amber-restraints step, WG-28). The same holds for a pairs file. *Tested:* cli_cases.json (workflow_restraints_order,
  workflow_restraints_nothing); restraints/cases.json (`r-order`, `nothing-*`, MDATK's under `mdatk`;
  the recorded farfar2-amber helper without pairs); `RestraintsCommand.RefusalsExitWith1AndLeaveTheFileAlone`.
- **D7 (milestone 8): `workflow restraints --pairs FILE`** (owner decision D7; MDBridge's own). The
  amber-restraints step's helper received the plan's pairs, window and offset as constants; the
  command reads the same from a pairs file the step writes next to its `.dist` (WG-28), so the
  script's line stays short and `--pairs` writes what the helper writes, byte for byte. The format is
  line based and documented in `restraints.hpp`: `format 1`, `r R1 R2 R3 R4`, `rk RK2 RK3`, `offset N`,
  one `pair I J TYPE` per base pair (in writing order), `#` comments; numbers are written as Python's
  `repr`, so they read back exactly. `--pairs` replaces `--sequence`, `--dotbracket`, `--wobble`,
  `--r`, `--rk` and `--offset` (giving one of them with it is a usage error, status 2, as is giving
  neither `--pairs` nor both of `--sequence` and `--dotbracket`); a malformed file is `error:
  <file>:<line>: <problem>`, status 1. *Tested:* restraints/cases.json (`pairs`: every fixture case;
  `recorded`: every pairs file of the workflow cases and what MDATK's helper wrote from the same pairs,
  window and offset on a topology made for it); `RestraintsCases.*`, `RestraintsPairsFile.*`,
  `RestraintsCommand.UsageErrorsExitWith2`, `RestraintsCommand.PairsFileProblemsExitWith1`.

## Workflow: user step types (src/workflow/lua/user_steps.cpp, src/workflow/outside_paths.cpp, src/core/step_types.cpp; milestone 7 W3-D)

User step types are `.lua` files a user or a project adds (owner decision D8; plan 4.5; authors'
guide `docs/user-steps.md`, example `docs/user-steps/example-rmsd.lua`). MDATK 0.0.4.1 up to 0.1.2
has nothing to compare: its step types are Python classes registered once in a global `TOOLS` dict
(0.1.2's `user-script` step, a script typed into one step, is another feature, left for later by
D10). The registry's behaviour and messages stay MDATK's (`bad or duplicate tool name 'x'`, `x:
duplicate option keys [...]`, `unknown step type 'x' (known: ...)`, `tools_by_category` with other
categories under *Other*); what follows (US-01 ... US-05) is MDBridge's own design, as no MDATK
version has user step files. Tests:
`tests/workflow/test_user_steps.cpp`, `tests/cli/test_user_step_commands.cpp` (mdbridge_user_steps_tests),
`tests/gui/test_user_steps_gui.cpp` (gui.user_steps), `tests/core/test_step_types.cpp`.

- **US-01 One registry of step types per open project** (security review of 2026-11-28, finding 9).
  `core::registerStepType` appended to the `std::vector` that `findStepType`, `Generator::type()` and
  `ResolvedStep::type` pointed into, so registering a project's steps when it opened left those
  pointers dangling, and nothing unregistered, so one project's step types stayed for the session and
  took the name of a later project's own step. Now core's list holds the built-ins alone, set up once
  and never changed (`registerStepType` is gone); a `core::StepTypeSet` holds further step types by
  `shared_ptr`, so their addresses stay while anyone holds them; a `workflow::Generators` registry
  carries the step types its generators bring (`Generator(shared_ptr<const StepType>)`,
  `Generators::findType / type / types().byCategory()`), and each open project gets its own,
  `workflow::lua::ProjectSteps`: a copy of the program's built-in generators (shared, not reloaded)
  plus its user steps. A project's step type resolves against the built-ins, the user's directories and
  its own directories only; closing the project (destroying its ProjectSteps) drops its steps once no plan
  holds them, and a `Plan` holds the generators its steps use, so a plan outlives its project safely.
  The graph edits take the registry (`addNode`, `nextStep`, `scratchNode`, `stepTitle`: an optional
  last argument; without it the built-ins). *Tested:* `UserStepRegistry.*` (two projects with a step
  `us-same` each run their own; closing while a plan is open, then the step freed with the plan; 64 more
  step types joining without moving the first; run under AddressSanitizer), `StepTypeRegister.*`.
- **US-02 Where user steps come from (D8).** Every `*.lua` directly in: the project's `steps/`; the
  directories the project lists in `[workflow] user_step_dirs` (relative to the project file; written
  only when not empty; the name is the owner's decision of 2026-11-29, docs/specs/m7-plan.md section 7
  item 8, for the key W3-D had provisionally called `user_step_folders`). The plan's text first named
  this list `step_folders`, but MDATK 0.0.4.1 and 0.1.x use that key for the bool whose comment reads `One sub-folder per
  step` (which MDBridge writes as `step_dirs` and reads under both names, TERM-02), so the list has a
  key of its own; then the directories listed in `<config>/settings.toml` `[user_steps] dirs`
  (`<config>` = `~/.config/mdbridge`, `%APPDATA%\MDBridge`: WN-14's directory of
  MDBridge's own settings; relative to it); then the user directory `<config>/steps`. Files load in byte
  order of their names; a directory named twice keeps its first place. A step type defined in more than
  one place is taken from the first and a warning naming every file goes to each of them (plan risk
  5). Errors are per file: a file that cannot be read or is larger than 4 MiB, a syntax or runtime
  error, a declaration that does not fit, a file running past its budget, a built-in's name or a name
  used twice in the file (that step only; the file's other steps load) are reported with the file and
  line and the other files load. A file that declares no step (a module: user steps cannot read
  modules, `mdb.require` reads MDBridge's own) is a warning; a listed directory that does not exist is a
  warning; the project's `steps/` and the user directory may be missing. The path settings of user steps
  are resolved against the project file's directory as core resolves the built-ins' when it loads a
  project (`resolveUserStepPaths`). *Tested:* `UserStepLoading.*`, `UserStepExample.ItsPathSettingsAreRelativeToTheProjectFile`.
- **US-03 The settings page *User step types*** (`app/gui/workflow/user_steps/user_steps_page.hpp`,
  also as `UserStepsDialog`): the directories in their order with where each comes from and how many
  files it has, each file with the step types it gave and its first error or warning (all of them and
  the file's SHA-256 in the tooltip), the directories' problems above, and *Reload*. The `workflow`
  commands print the same problems as `error:` / `warning:` lines on stderr; `workflow tools` lists
  the user's step types, `check`, `write`, `run` and `generate` also the `-p` project's. *Tested:*
  `UserStepsGuiTest::pageListsFoldersFilesAndProblems` (screenshot `user-steps-page.png`),
  `UserStepCommands.*`.
- **US-04 Paths outside the project directory** (owner decision of 2026-11-29). A project shared with its
  steps can name files anywhere: a hand-picked input, a setting of kind file, a built-in step passing
  such a file on, the plan directory itself (to which LUA-17 confines a user step's reads). Before user
  steps get handles to them, `workflow::outsidePaths` names each absolute path (relative ones resolved
  first, so `../x` counts) outside the project file's directory with every place it is used, the plan
  resolved with the built-in generators only so no user step runs; for a project opened from another
  place the window asks (`user_steps::checkPathsAtOpen`: one question naming every path, *Use them as
  written* or *Choose for each…*, then per path *Use as written* or *Choose another location…*; a new
  location is applied as one undo step, relative when inside the project directory), and the `workflow`
  commands print `warning: <path> is outside the project directory <directory> and the plan's steps can
  read it: <where> (...)` for each when user steps are loaded (projects without user steps print what
  MDATK prints). A project counts as opened from another place when the absolute path of its project
  file changes (owner decision of 2026-11-29, docs/specs/m7-plan.md section 7 item 7: "A project should
  count as opened from another place when the absolute path to the project file itself changes."):
  copied, moved, downloaded, cloned or opened on another machine. Every save records the file's
  absolute path ('/' separators) in a comment line after `saved`: `# saved_path = "…"  # where
  MDBridge saved this file; …`; a comment, so that MDATK 0.0.4.1 and 0.1.x read the file without a new
  warning (an unknown key would warn), and MDATK drops the line when it saves. Paths compare in normal
  form, on Windows without case; a recorded path that is a link to the same file counts as the same
  place. A file without the record (MDATK's, or an older MDBridge's) counts as opened from another
  place, the safe default: the question comes at each open until the next save records the path. A
  shared project can carry a forged record that matches the receiver's path and so skips the question;
  the rule cannot prevent that, and the sandbox (LUA-17: a user step reads only inside the plan
  directory) stays the boundary. Comparisons with MDATK's files leave the line out, as they mask
  `saved`. *Tested:* `OutsidePaths.OpenedFromAnotherPlaceByTheRecordedPath` (same path: no question;
  a copy or moved file: asked; a file without the record: asked, then recorded; `editProjectWorkflow`
  records too; a broken or misplaced record counts as none),
  `OutsidePaths.InsideTheFolderAndOpenedFromAnotherPlace`, `RnadoTests::projectStepTypesAndOutsidePaths`,
  `UserStepsGuiTest::promptAcceptsOrChoosesAnotherLocation`,
  `UserStepCommands.CheckLoadsTheProjectsStepsAndWarnsAboutOutsidePaths`,
  `ProjectDocument.EveryMdatkProjectRoundTripsByteForByte`.
- **US-05 The step log names the user steps a write used** (plan 4.5): the `workflow write` entry's
  output has one line per user step type of the plan, `user step 'x' (version 1.0): <file>, SHA-256
  <hex>`, so a run can be reproduced on another machine. Plans of built-in steps alone log what they
  logged. *Tested:* `UserStepExample.AppearsInAddStepWritesFilesAndIsLogged`,
  `UserStepCommands.WriteRecordsTheUserStepsInTheStepLog`.
- The example step (`docs/user-steps/example-rmsd.lua`, an RMSD analysis with cpptraj) is loaded from a
  project's `steps/`, listed under *Analysis* in the planner's step types, and written through the plan
  engine by the tests; it passes the determinism lint (ctest `lua_lint_user_step_example`). A user step
  cannot read files outside the plan directory (LUA-17) or run past its budget (LUA-10): both checked
  for a step that came with a project (`UserStepSandbox.*`).

## Interface: the Project Planner (src/app/gui/workflow/planner; milestone 7 W3-B)

MDATK v0.0.4.1's Project Planner window (`mdatk/gui/planner.py:67-1056`) as `PlannerWidget`, the
widget RNAdo shows in its central area: the same canvas (boxes 236 units wide with their ports, the
connections as curves, the dot grid, a status dot per box, the box text of the step's generator, a
red ring on a required input nothing feeds; drag, rubber-band connect, Delete, Ctrl+wheel zoom 0.4 ...
2.0, double click for the wizard, the context menu), toolbar, naming bar, details pane and status line,
with MDATK's labels, tooltips, messages ("Some steps have errors", "Nothing written yet", "No
topology", "Cannot connect: <reason>", `Wrote N files to <folder> (K steps skipped)`, "Project
Planner: ..." and "Master script: ..." in the log), the step-log entry of a write ("workflow write",
"Generated the plan's files") and its default geometry. The plan work is the workflow library's
(`workflow::Plan`, `connect`, `addNode`, `removeNode`, `applyTemplate`, `newStampAfter`,
`analysisInputs`, `selectRun`), so the files are those of `mdbridge workflow write` with the
workflow items (WG-xx, WP-xx) included. The three planner scenarios recorded from MDATK's GTK planner
(`tests/data/gui/workflow/planner_*`, MDATK's test_workflow_gui.py with `improvements_gui.apply_planner`
and `improvements_workflow.py`) are replayed through the widget with a host that is not RNAdo:
the plan files, the saved project, the log, the questions and every planner snapshot (nodes, edges,
issues, naming bar, status line) agree (`PlannerTests::recordedCases`; the wizard's own snapshot and
fields are W3-C's, set through the document there). Deliberate differences:

- **PL-01: a hosted widget whose plan edits are undoable** (MDATK 0.0.11 / 0.1.2: `PlannerPanel` behind
  `gui/host.py`). The planner knows its window only through `tools::Host` (project document, step-log
  file, log, messages, Save, questions, jobs, runs, Use for analysis, the wizard). MDATK 0.0.4.1 changed
  the plan object in place, without undo; here every change of the plan (add, template, delete, connect,
  move, arrange, duplicate, New stamp, the naming bar, the details' title / step / note, Change…, the
  stamp a first write fixes) is one edit of the project document, so Undo / Redo and the modified marker
  cover it; typing in a field is one step per burst (`setMerged`), and a field being typed in is not
  reset by the refresh (0.1.2's rule for the title). A click on a box selects it and draws it on top
  without changing the project (MDATK moved the step to the end of the plan's list on every click, an
  unsaved change without a step); a box dragged to a new place goes to the end of the list, as in MDATK
  (the order of independent steps can depend on it). The analysis step's menu item says *Use for
  MDBridge analysis* (RF-06). *Tested:* `PlannerTests::everyEditIsUndoable`, `recordedCases`.
- **PL-02: *Delete connection* deletes only the connection** (MDATK 0.0.15, 0.1.2 `delete_edge`). In
  0.0.4.1 the right-click on a connection left a box selected before selected, and *Delete connection*
  deleted that box with all its connections. *Tested:* `PlannerTests::deleteConnectionKeepsTheSelectedBox`.
- **PL-03: *Arrange* gives a box taller than a row the room it needs** (MDATK 0.0.15: each column's rows
  `max(200, ceil((h + 40) / 10) * 10)` units). 0.0.4.1's rows are 200 units apart whatever the boxes'
  heights; that fits all of its own step types (at most 126 units tall), so their layout is unchanged,
  but a step type with more ports (a user step, D8; settings that add ports) overlapped the box below.
  0.0.15's moving of notes is left for later (plan section 2). *Tested:*
  `PlannerTests::arrangeKeepsBoxesApart` (a step with eight outputs; MDATK's own boxes 200 units apart).
- **PL-04: *Open directory* says when no file manager opens the directory** (MDATK 0.1.2: `Could not open the
  folder`); 0.0.4.1 ignored the failure. *Tested:* `PlannerTests::openFolderSaysWhatHappened` (the
  file-manager seam of `plan_support.hpp`).
- **PL-05: the bars wrap, long texts are elided or wrapped** (MDATK 0.0.15's `flow_row`). The toolbar and
  the naming bar move their groups onto a further line when the window is narrower than the row instead
  of making it wider; the plan directory is elided at its start, the status line in its middle (the whole
  text in the tooltip), the details' file list and checks wrap anywhere (long paths) as MDATK's
  character-wrapped labels. Box texts are elided to their room as MDATK's `_text`, at every interface
  scale. *Tested:* `PlannerTests::boxesAndBarsFit` (every title, box text and port label inside its box,
  no two labels on top of each other, every button whole, the details inside their pane; also at 150
  and 200 %: ctest `gui.planner.scale150` / `scale200`), screenshots (`planner-*.png` artifacts).
- **PL-06: keyboard and screen-reader use of the canvas** (WN-13; MDATK's canvas has only Delete). With
  the canvas focused: the arrow keys select the nearest box in that direction (Home / End: first / last
  in plan order), Shift+arrows move the selected box one grid step (Ctrl+Shift: five; a burst of keys at
  most 500 ms apart is one undo step), Page Down / Page Up select the next / previous connection, Enter
  opens the box in the wizard, Delete or Backspace deletes the selection, + and - zoom, Esc clears the
  selection or cancels a drag, the Menu key or Shift+F10 opens the context menu, whose *Connect an
  output* / *Connect an input* submenus offer the connections the plan would accept (the port kinds fit,
  no loop) and *Select a connection* the box's connections. The canvas is named "Plan canvas", its
  description names the keys and follows the selection ("Selected step: 03 · Amber · MD stages
  (info)"); every control is named and reached with Tab, toolbar, naming bar, canvas, details. *Tested:*
  `PlannerTests::keyboardUseOfTheCanvas`, `everyControlIsNamedAndReachable`. MDBridge's own (MDATK 0.1.2's
  canvas adds Backspace and Space, planner.py `_on_key`).
- **PL-07: a plan that looks compounds up on PubChem is written on the host's job thread** (LUA-18; the
  wave-3 plan, W3-A row). When a step to be written has its generator's `pubchem_setting` on, the plan is
  resolved and written in a background job (the window answers, the progress bar shows it), and the
  job's Cancel stops the generators (LUA-11): the lookup in progress ends at its timeout, the step's files
  are not written and the step-log entry says `cancelled`; a Cancel that comes after the files were
  written changes nothing. Every other write stays in the window's thread, as MDATK's. MDBridge's own
  (MDATK 0.1.2 writes every plan in the event loop, planner.py `write`). *Tested:*
  `PlannerTests::pubchemWritesRunOnTheJobThread` (a server that never answers, a 1 s timeout).
- **PL-08: *Run…* starts what `workflow::selectRun` leaves** (WG-02, WG-13, as `mdbridge workflow
  run`). MDATK 0.0.4.1 handed `plan_jobs` of every step written to the window's runner, including steps
  that read from a step with errors. Now the steps the write skipped are named in the log ("<step> was
  not written and is not run: <reason>"), so are the steps that read from a step with errors ("... not
  started (it reads from a step with errors)", WR-01), the rest go to `host.runScripts` (its
  confirmation, the background run and the step log are the host's, W3-A), the "run separately" scripts
  listed and not started; files on disk that differ from the settings (D14) stop the run. The status
  line says how the run ended. *Tested:* `PlannerTests::runStartsTheScriptsOfStepsWithoutErrors`.
- **PL-09: a dragged box keeps a position with a decimal point.** MDATK stored Python's `round()`
  after a drag, an int, so the project file got `x = 700` for a moved box and `x = 40.0` for the
  others; MDBridge's plan model holds positions as numbers with a decimal point and writes `x = 700.0`
  (MDATK reads both). MDBridge's own (MDATK 0.1.2 still snaps to whole grid units with `round()`). The
  recorded case expects it (`improvements_gui.apply_planner`; MDATK's file under
  `mdatk/`). *Tested:* `recordedCases(planner_template_connect_write)`.
- **PL-10: the canvas fills the visible area and the plan directory is stored like other picked paths.**
  MDATK's drawing area always filled its scrolled window; Qt's scroll area shows the widget at its own
  size, so the canvas grows to the visible area. A directory chosen with *Change…* is stored as the file
  fields store a picked path (D8: relative to the project's directory when inside it), where MDATK wrote it
  absolute; `workflow.out_dir` is resolved against the project's directory as before. MDBridge's own (FW-08's
  rule; Qt's scroll area). *Tested:* the
  screenshots; `forms::pickedPathText`'s tests (FW items).
- **PL-11: a plan resolved after an edit has 10 s; user steps are written on the job thread (wave-3
  integration).** The planner resolves the plan on the interface thread after each edit, as MDATK
  does; with user steps (D8) a generator could take up to a write's limit (300 s, LUA-11) and freeze the
  window. The resolution after an edit gets 10 s (`kInteractiveSeconds`; the built-in steps take
  milliseconds; a step over it reports the limit), and *Write* / *Run…* of a selection with a user
  step run on the host's job thread with Cancel, as PubChem writes do (PL-07). User steps' path
  settings are resolved against the project's directory before planning (`withUserStepPaths`, US-02).
  MDBridge's own (no MDATK version has user steps). *Tested:* the planner tests (`PlannerTests::recordedCases`,
  `pubchemWritesRunOnTheJobThread` for the job thread); `UserStepSandbox.*` (the limits).

## Interface: the script wizard (src/app/gui/workflow/wizard; milestone 7 W3-C)

MDATK v0.0.4.1's `WizardWindow`, `OptionForm` and `RecordEditor` (`mdatk/gui/wizard.py:44-910`): the
step types that write files listed by category (stand-alone; the settings of each kept in the project's
`[workflow] scratch`, the one used last last, so the wizard reopens on it), or one planner step (*Edit in
wizard…*: its inputs from the plan's connections); the step type's label and description; the naming row
(project name, step number, title, time stamp with *New*, the directory with *Change…*, the project name,
time stamp and directory only stand-alone); a *Files* page (each input port with the file chosen for it, or
where a connection takes it from, and the files the step produces) and a page per section of the schema
(`core::StepType`: check boxes, radio buttons, combo boxes, number fields, text, multi-line text and file
fields, greyed out by `requires`; a repeated section as a list of records with *Add* from the section's
templates, *Duplicate*, *Remove*, *Move up*, *Move down* and the selected record's form, whose fields that
belong to another kind of stage are hidden); *Checks* (errors, then warnings, then infos; the fields with
an error or warning marked in its colour; clicking one selects its page and record) and *Preview* (every
file the step writes, the last one shown first); the status line (`8 files · 0 errors · 3 warnings`);
*Defaults*, *Write and run…*, *Write files* (blocked while there are errors; the step log entry
"workflow write", "Script wizard: <step type>"; the plan's stamp fixed by the first write), *Open directory*
and *Close*. The texts, labels, tooltips and the log line (`Wizard wrote 8 files to <folder>`) are
0.0.4.1's. MDATK 0.1.2's *Commands* tab is for later (docs/specs/m7-plan.md section 2). The window is
`app::wizard::WizardWindow(tools::Host&, nodeId)`; its option widgets are M5's field widgets
(`forms::CheckField`, `ComboField`, `LineField`, `MultiLineField`, `PathField`; numbers and radio buttons
as `forms::FieldWidget`s of its own on M5's `NumberBox` and `FlowLayout`). Deliberate differences:

- **WZ-01: hosted by RNAdo; every change is an edit of the project (owner decision D7, MDATK 0.0.11).**
  The wizard knows only `tools::Host` (0.1.2's `gui/host.py`). What the user enters (an option, a file, a
  record added, duplicated, removed or moved, *Defaults*, the step's number and title, the naming, *New*,
  *Change…*, the stamp a first write fixes) is one undo step of the host's document, so undo, redo and the
  modified marker cover them; v0.0.4.1 changed the plan in memory with no undo. Opening the wizard and
  choosing a step type fill in the step's defaults (and move its scratch settings last) through
  `Host::withoutEdit`: no change of the plan (0.0.11: "opening a script wizard and choosing a tool no
  longer marks the plan as changed"). The window title ends in " · RNAdo" (0.1.2). *Tested:*
  `WizardTests::openingIsNoEditAndEditsUndo`, `recordEditorOperations` (each operation one undo step,
  undone and redone).
- **WZ-02: numbers keep every digit (MDATK-BUG-002, 0.1.2).** v0.0.4.1 showed an optional number with
  `f"{v:g}"` (six significant digits, so a stored 3.14159265 came back as 3.14159 on the next store) and
  the others in spin buttons rounded to the option's digits; MDBridge shows every number as the project
  file has it (0.1.2's `W.number_text`; FW-02). An optional number left empty is unset (the step's
  default). *Tested:* `optionalNumbersKeepEveryDigit`.
- **WZ-03: text an option cannot take is flagged, never stored.** v0.0.4.1's optional number fields
  turned unreadable text silently into "not set" while still showing it, and its spin buttons clamped
  typed values to the option's range. MDBridge checks typed text with the schema (`Option::coerce`):
  text it refuses stays shown, flagged with the schema's message ("nstlim: expected an integer, got
  '2.5'", "… must be >= 1"), and the setting keeps its value; Esc shows the stored value again (AP-10,
  FW-04). The spin arrows still stop at the option's range. *Tested:* `refusedTextIsFlaggedNotStored`.
- **WZ-04: the live preview off the interface thread, typed text included.** v0.0.4.1 resolved and
  generated the step in the event loop 250 ms after every key (stored at once). MDBridge stores text when
  the field is left (Return, Tab: one undo step, not one per key), and previews 250 ms after the last
  change on a worker thread, with what is typed but not stored yet, so the files and checks follow the
  typing; a newer change cancels a computation still running (the generators' limits, LUA-11), and the
  window stays responsive however long a generator takes. As MDATK, the preview never looks compounds up
  (`StepContext::preview`). *Tested:* `typedTextIsPreviewedBeforeItIsStored`, `previewStaysResponsive`
  (a generator taking 0.8 s: the event loop keeps running; two changes give one preview, of the last).
- **WZ-05: a step that looks compounds up on PubChem is written as a job (LUA-18).** v0.0.4.1 wrote
  every step in the event loop; a restraint-dictionaries step with *Fetch from PubChem* waited for the
  network there. MDBridge writes such a step (a Lua step whose `pubchem_setting` is on) as a job of the
  host (`Host::jobs`: its progress text and Cancel, passed to the generators' limits), the others at once
  as MDATK. *Tested:* `pubchemStepWritesOnTheJobThread` (a PubChem stand-in asked once, off the
  interface thread, and never by the preview).
  A user step (D8) is written as a job too (wave-3 integration), whatever its settings: its generator
  may take up to a write's limit.
- **WZ-06: settings of a later MDATK are kept (PRJ-09).** v0.0.4.1 normalised a step's settings when the
  wizard opened it and dropped the keys its step type does not know; MDBridge keeps them after the
  others, also through *Defaults* (PRJ-09, owner decision D9 of milestone 5; MDATK 0.1.2's wizard
  still normalises them away). *Tested:* `laterSettingsAreKept` (opening the step, an edit, *Defaults*
  and its undo; the project-file tests of PRJ-09 keep unknown keys through load and save).
- **WZ-07: the wizard follows the plan (0.1.2).** v0.0.4.1's wizard showed the step as it was when the
  wizard opened. As 0.1.2 (`_show_naming`, `_port_signature`), the fields show the document's values after
  every change: the planner's title and step number, a connection made or deleted (the *Files* page shows
  the connection or the file field), undo, another program's plan (co-editing); a step that moves in the
  plan (a step before it deleted) is edited at its new place, and the wizard of a step deleted from the
  plan closes with "Script wizard: the step n3 is no longer in the plan". *Tested:*
  `followsThePlannersEdits`.
- **WZ-08: *New* never gives the current stamp (WG-15).** v0.0.4.1's `new_stamp()` within the minute of
  the current stamp returned it again; *New* takes `workflow::newStampAfter`, as the planner's (not
  changed in MDATK 0.1.2). *Tested:* `PlanStamp.NewStampNeverRepeatsTheCurrentOne` (the function).
- **WZ-09: *Open directory* says when it cannot open the directory (0.1.2).** A desktop without a file
  manager left v0.0.4.1's button without effect; MDBridge says "Could not open the directory". *Tested:*
  `openFolder`.
- **WZ-10: layout for Qt and every scale.** Multi-line options are five lines high (0.0.10's taller
  boxes), radio buttons wrap onto further lines when the page is narrow, the step type list is as wide as
  its longest label, and an "&" in a label is shown, not taken as a keyboard shortcut ("Solvent & ions").
  Clicking an issue also puts the focus on its field (v0.0.4.1 only selected the page and the record).
  Every control is named for screen readers and reachable with Tab (WN-13). *Tested:*
  `everyControlIsNamedAndReachable`, `pagesFitTheWindow` (nothing cut off; also at 150 % and 200 %:
  ctest `gui.wizard.scale150`, `scale200`), `checksSelectTheirField`, `screenshots` (artifacts
  `wizard-*.png`).

Parity with MDATK: `WizardTests::standaloneWizardEveryTool` and `wizardStageEditor` replay MDATK's
`test_standalone_wizard_every_tool` and `test_wizard_stage_editor` from their recorded GUI cases
(`tests/data/gui/workflow/wizard_every_tool`, `wizard_stage_editor`): every snapshot (step type, pages,
settings changed, inputs, issues, files, *Write* / *Run* sensitivity, status, step and title, the fields'
sensitivity and visibility, the preview's text), the files written and the project saved compared with
MDATK's. The project files' `saved` and step-log `time` values are left out of the comparison: the
generator's clock advances one second per reading, and MDBridge reads it at other times (a plan per
preview). On Windows the cases' hand-picked `/x/...` inputs are drive-relative (and WG-17 warns about them
on Windows; the warning is left out of the comparison), so the snapshots after them and the files are compared on Linux only. `plannerStepWizard` compares
the wizard of step `n3` of `planner_template_connect_write` (the planner's actions made through the plan
engine). `everyStepTypeBuildsPreviewsAndWrites` builds every step type's form and writes, for each, the
first error-free single-step case of `tests/data/workflow/cases`, byte-equal to the plan engine's
recorded texts (RNAMake, which has no such case, with its start and end base pairs typed).

## Workflow: the PDB preparation, `mdbridge pdb prep` (src/chem/prep.cpp; milestone 8 W0-C)

The amber-build step (option `prep`, on by default) writes MDATK's `prep.py` (`prep_pdb`) and runs
`python3 prep.py IN OUT`. Milestone 8 makes it a command (docs/specs/m8-plan.md section 2, D2, D7):
`mdbridge pdb prep INPUT OUTPUT [--keep-5p] [--no-gap-ter] [--keep-water] [--keep-virtual] [--keep-h]
[--no-rename]`, whose defaults are the step's (MDATK's `main` has `drop_virtual=False`; its step passes
the option, on by default). MDATK 0.1.2 still embeds the helper ("runs anywhere python3 exists"); MDBridge
departs from that because it ships no Python, the default Amber build already runs `mdbridge pdb clean`
(D3) and a frozen text would keep these fixes out (D4). The scripts run the command since W1-A (WG-29).
`chem::prepareForTleap` is a line-based port of `prep_pdb.prepare`, not `chem::pdbtools` (whose reader
and writer give other bytes; m8-plan risk 4): the file is read as `prep.py` reads it (UTF-8 with an
undecodable sequence as one U+FFFD, as CPython replaces its maximal subpart; universal newlines),
columns are Python's characters, names are compared upper-cased with Python's full case mappings and
residue numbers read as `int()` reads them, so the output, its stats and the messages are `prep.py`'s
byte for byte where no point below applies. Its tables are the PDB tools' water names and core's
independent residue tables (`data/sources`). *Tested:* `tests/data/chem/prep_cases.json`
(`tests/parity/make_prep_cases.py`: MDATK 0.0.4.1's `prepare` and `main` with the points below patched
in by `tests/parity/improvements_prep.py`, on the inputs of MDATK's amber-build cases, MDATK's builder
helices with hydrogens and 5'-phosphates, MDATK's `test_prep_pdb_script` PDB, a fixture per point, edge
cases of the reading and fixed-seed random texts; MDATK's own cases must come out as 0.0.4.1 makes them,
the generator stops otherwise) replayed by `PrepPdb.EveryCaseAsMdatkPreparesIt` (every `prepare` case:
text and stats) and `PdbPrepCommand.EveryCaseAsMdatkRunsIt` (every `main` case: status, stderr, the
file written); `PrepPdb.MdatkTestPrepPdbScript` is MDATK's test.

- **WG-25: the PDB preparation for tleap** (each point its own patch, fixture and test):
  - *a, phosphate-only residues keep their atoms* (MDATK 0.0.13, `prep_pdb.nucleotide_keys`).
    0.0.4.1 removed the P / OP1 / OP2 / OP3 / O1P / O2P / O3P atoms of every chain's first residue, so a
    residue made of phosphate atoms alone at a chain start (a chimera's PO2 bridge in its TER segment,
    a phosphate ion) was deleted, and the real first nucleotide then kept its 5'-phosphate (it is not
    the first residue), which tleap's 5' units do not have, so the build failed or the strands came out
    unconnected. Only a residue with sugar atoms (a primed or `*` atom name) loses its 5'-phosphate; a
    phosphate-only residue stays wherever it is, and tleap names it ("now tleap stops at the PO2 until
    a unit is listed", 0.0.13's CHANGELOG). The residue key is taken from the padded line, as
    `prepare` takes it (0.0.13 slices the unpadded line, which differs for a line ending before
    column 27). *Tested:* fixtures `phosphate_bridge`, `phosphate_ion`, `phosphate_residue_first`;
    `PrepPdb.PhosphateOnlyResiduesKeepTheirAtoms`.
  - *b, Rosetta's virtual residues removed* (MDATK 0.0.12, `drop_virtual`, the step option *Remove
    Rosetta virtual residues (VRT/XXX)*, on by default; `--keep-virtual` turns it off). tleap has no
    unit for VRT (the root of a density-scored fold tree, atoms ORIG / X / Y) or XXX, cannot type
    them and fails. They are removed before the chain logic (no TER of their own) and counted: the
    summary ends `, N atoms of Rosetta virtual residues` when N > 0. The step option itself (the
    amber-build schema) comes with W1-A. *Tested:* `vrt_mdatk_test` (0.1.2's
    `test_prep_pdb_drops_virtual_residues`), `vrt_chain_start`; `PrepPdb.RosettaVirtualResidues`.
  - *c, an empty slot named* (MDATK 0.0.12). A model check that passes on fewer models than its slots
    writes `REMARK 951 empty slot k of N: ...` files without atoms; such an input gives `ERROR: X is an
    empty slot of a model check (empty slot 2 of 3: only 1 models passed): no model to build`.
    *Tested:* `empty_slot`, `empty_slot_other_remark`; `PrepPdb.NoAtomsSaysWhy`.
  - *d, other water names* (MDBridge's own; no MDATK version). `prep.py` knew HOH WAT H2O TIP TIP3 SOL
    DOD, so SPC, OPC, T3P and the other models' waters reached tleap. Water is also every name of the
    PDB tools' list (MDATK's `pdbtools._WATER`: T3P, T4P, T4E, SPC, OPC, TIP4, TIP5) and of the
    independent water table (`kIndWaterResidues` from `data/sources`: TP3, SPCE, OP3, FB3, PL3 ...),
    compared with columns 18-20 upper-cased as before. *Tested:* `waters`; `PrepPdb.OtherWaterNames`.
  - *e, an HG ion without an element column is no hydrogen* (MDBridge's own). Without an element
    column, an atom whose name starts with H or D was dropped as a hydrogen, a mercury ion `HG` too.
    Where core's residue-atom table (`kIndResidueAtomElements`, from the CCD's one-atom components and
    the Amber / CHARMM36 ion residues of `data/sources`, as the readers use it) gives the element of
    the (residue, atom) pair, that element decides (HG in HG, HF in HF, HO in HO stay); other atoms
    keep MDATK's rule (cysteine's HG is a hydrogen). *Tested:* `ions_without_element`;
    `PrepPdb.MercuryIonIsNoHydrogen`.
  - *f, the first alternate location* (MDBridge's own, owner decision D5). `prep.py` kept every
    alternate location, so tleap got duplicate atoms; no MDATK version handles them. As
    `chem::modelAtoms` (fit_to_map) and `mutate` do, the atoms of the first location ("", "A" or "1")
    stay, with column 17 blanked (tleap gets one conformer), and the others are removed before the
    chain logic and counted: `, N alternate-location atoms`. A residue present only in another
    location is removed with it. *Tested:* `alternate_locations`, `alternate_residue`;
    `PrepPdb.FirstAlternateLocation`.
  - *g, "no atoms found" only when there were none* (MDBridge's own). `prep.py` said `ERROR: no atoms
    found in X` also when the first model had atoms and all were removed. That message stays for a file
    without ATOM / HETATM records (in the first model); otherwise: `ERROR: no atoms left in X: all N
    atom records were removed (H hydrogens, P 5'-phosphate atoms, W water atoms[, ...])`, status 1 as
    before. *Tested:* `all_hydrogens`, `all_waters`, `all_removed_mixed`; `PrepPdb.NoAtomsSaysWhy`.
  - *h, an output that cannot be written* (MDBridge's own). `prep.py` opened the output outside its
    `try`, so a missing directory or a directory as output gave a traceback; the command prints
    `ERROR: [Errno 2] No such file or directory: 'nodir/out.pdb'` (Python's OSError text) and exits 1,
    as for an unreadable input. *Tested:* main cases `output_missing_directory`, `output_directory`;
    `PdbPrepCommand.UnwritableOutputIsAnError`.
  - *i, the CCD's CH kept and reported* (MDATK 0.1.3 `prep_pdb`, MDATK-BUG-114; CH-24). The N3-protonated
    cytidine CH (the C+ the structure builder writes) is not renamed to C, which would drop its charge
    unnoticed; after the summary: `WARNING: kept N N3-protonated cytidine(s) CH (C+): A:5, ... (eight at
    most, then " ..."); tleap needs a unit named CH (AmberTools' RNA libraries have none)`. *Tested:*
    `PrepPdb.ProtonatedCytidinesAreKeptAndReported`.

## Workflow: the scripts call MDBridge's commands (src/workflow/lua/steps/amber-build.lua, amber-restraints.lua; milestone 8 W1-A)

MDATK writes six small Python helpers into the scripts of its Amber and GROMACS steps and runs them
with the simulation machine's `python3`; MDATK 0.1.2 still does, under its rule that a helper "runs
anywhere python3 exists, no MDATK needed", and never made one a command. MDBridge departs from that rule
for the four helpers whose work it does itself (docs/specs/m8-plan.md section 2, owner decisions D2,
D5, D7): MDBridge ships no Python interpreter; the default Amber build already runs MDBridge (`pdb
clean` for the L-RNA names, D3), so its machine needs `mdbridge` anyway; `helix` existed twice (C++ and
the Python text) and the two could drift; and an embedded text froze its code with the plan, so D4 kept
the later fixes (WG-23, WG-25, AM-04, AM-05) out of it. With the switch no Amber preparation script
needs a `python3` of its own (AmberTools' `parmed` is a Python program of AmberTools'), and the plan
summary names the MDBridge the scripts start (WP-02, after the step's `Type:` line). The GROMACS
conversion (`convert.py`, which needs ParmEd and NumPy anyway) and the position restraints (`posre.py`,
which runs next to it on the node that runs `mdrun`) stay Python texts, with WG-26 and WG-27.
`mdb.helper` and all six texts stay compiled in for user steps written against the Lua API v1 (D6).
The test side wraps MDATK's generators the D3 way (`tests/parity/improvements_workflow.py`
`_patch_subcommands`: the helper file removed, its `python3` line replaced by the `"$MDBRIDGE"` call
and its check, the MDBRIDGE lines inserted), so every recorded case of `tests/data/workflow` (and the
planner GUI case, the project goldens) was regenerated with the scripts as MDBridge writes them.
Scripts may now run a newer or older `mdbridge` than the one that wrote the plan (D3's version skew;
the version check of the scripts is not part of this change).

- **WG-28: amber-restraints runs `workflow restraints --pairs`** (milestone 8 D2 / D7; MDBridge's own:
  MDATK 0.1.2 writes `helix.py`). The step writes `<project>_<NN>_helix_<stamp>.pairs` (role input: the
  restrained pairs in order, the window r1 ... r4, rk2, rk3 and the offset, the `Pairs come from` source
  as a comment; `mdb.restraints.pairs_file`, which is `restraints::pairsFileText`) instead of the helper
  `<project>_<NN>_helix_<stamp>.py`, and its script runs
  `"$MDBRIDGE" workflow restraints --top TOPOLOGY --pairs PAIRS -o DIST` (the topology a hand-picked
  path through `shell_quote` as before, WG-01) and checks `ERROR: mdbridge workflow restraints did not
  write DIST`; the DISANG file is the helper's byte for byte (D7's tests). The *Setup commands*
  placeholder of the step says `export PATH=$HOME/bin:$PATH   (only mdbridge is needed)` instead of
  `module load python   (only python3 is needed)`. Nothing to restrain is now an error of the step,
  since the command refuses it (WG-24) and the script would stop there: `nothing to restrain: the
  secondary structure has no base pairs` when the secondary structure has none, `nothing to restrain:
  the secondary structure contains no restrainable base pairs` when it has pairs that are all skipped
  (the info before it names them and, for G·U pairs, the *Restrain G·U wobble pairs* option); MDATK
  warned and wrote a helper that wrote an empty file. The user learns it when the plan is checked:
  the farfar2-amber template's restraints read the secondary structure typed into the FARFAR2 step,
  which is empty until the user types it, so a fresh template shows this error, and the master script
  does not run the MD step that reads the restraints (WG-02) until there are pairs. A window out of
  order stays the error it was (`restraint distances must satisfy r1 ≤ r2 ≤ r3 ≤ r4`; the recorded
  case `tool:amber-restraints:r-order` writes its pairs file, which the command refuses). *Tested:*
  every amber-restraints, plan and template case of `tests/data/workflow` (the pairs file, the script,
  the issues; `template:farfar2-amber` with the no-pairs error), the planner GUI case
  `planner_template_connect_write`; restraints/cases.json `recorded` (every recorded pairs file:
  `--pairs` writes what MDATK's helper wrote from the same pairs, window and offset, or refuses as
  WG-24 says); `AmberMdatkTests.RestraintsFromTopologyAndGeneratedScript`,
  `AmberMdatkTests.RestraintsWithoutPairsAreAnError`, `AmberRestraintsCore.LuaBinding`.
- **WG-29: amber-build runs `pdb prep`, `amber cp-lib` and `amber tip4p2005`, with 0.0.12's
  `drop_virtual`** (milestone 8 D2 / D5 / D7; the option as MDATK 0.0.12 has it, unchanged in 0.1.2). The
  script runs `"$MDBRIDGE" pdb prep IN OUT` (with `--keep-5p`, `--no-gap-ter`, `--keep-water`,
  `--keep-virtual` for the step's options that are off) and checks `ERROR: mdbridge pdb prep did not
  write OUT`, `"$MDBRIDGE" amber cp-lib "$AMBERHOME" .` and `"$MDBRIDGE" amber tip4p2005 "$AMBERHOME" .`
  with their checks (`... mdbridge amber cp-lib did not write RNA_CP.lib`, `... mdbridge amber
  tip4p2005 did not write tip4p2005box.off`), instead of writing and running `prep.py`, `cp-lib.py` and
  `tip4p2005.py`; the commands are WG-25, AM-04 and AM-05's. The section *Input structure* gets MDATK
  0.0.12's option *Remove Rosetta virtual residues (VRT/XXX)* (`drop_virtual`, on by default, requires
  `prep`; its tooltip is 0.0.12's), added to the schema as D9's default is
  (`improvements_workflow.apply_schema_defaults`, `tools/gen_step_types.py`), so `pdb prep` removes
  them unless it is off (0.0.4.1's `prep.py` kept them and tleap failed); a project without the key
  gets the default. With an existing input PDB the step reports them as 0.0.12 does, after the L-RNA
  checks: `<file>: N Rosetta virtual residue(s) (VRT / XXX) are removed before tleap` (info) or, with
  the option or the preparation off, `<file> has N Rosetta virtual residue(s) (VRT / XXX): tleap cannot
  type their atoms; tick 'Remove Rosetta virtual residues'` (warning). The solute residue count behind
  the default restraint mask (WG-06) leaves out the virtual residues the preparation removes (MDATK
  0.1.0's `count_solute_residues(path, drop_virtual)`) and counts as water every name `pdb prep`
  removes as water (WG-25 d: SPC, OPC, T3P ...; `mdb.chem.is_water`, `chem::isPrepWater`), where it
  counted them as solute residues. With the defaults (`prep`, `lrna`, the cp library) the script needs
  `mdbridge` and no `python3`. *Tested:* every amber-build, amber-md, plan and template case of
  `tests/data/workflow` (scripts, helper files gone, issues, the counts), the step-type cases and
  project goldens with the new option, the planner GUI case; `AmberMdatkTests.AmberBuildFiles`,
  `...CpLibraryAndTip4p2005`, `...AmberBuildPrepAndVirtualResidues`, `AmberRestraintsCore.LuaIsWater`.
- **WG-26: the GROMACS position restraints name MDBridge and restrain the nucleotides it knows**
  (milestone 8; MDBridge's own, MDATK 0.1.2's `gmx_posre` is 0.1.0's). The `.itp` the helper writes
  started with `; position restraints on nucleic-acid heavy atoms (written by MDATK)` on the user's
  machine, against D11; it says `(written by MDBridge)`. `is_nucleic` knew A C G U T with Amber's
  prefixes and suffixes only, so a modified nucleotide got no restraints; it also takes the nucleotides
  of `data/sources/ccd` beyond those (`OTHER_NUCLEOTIDES`: CH, the N3-protonated cytidine of the
  builder's C+; the L-ribonucleotides 0A 0C 0G 0U; the L-deoxyribonucleotides 0DA 0DC 0DG 0DT; with
  terminal digits and N, as the others), written into the helper by `tools/extract_workflow_helpers.py`
  from the extracts (no PSU or other modification has a source extract yet). *Tested:* every gromacs
  case with position restraints (the helper text), lua-api embed_cases.json,
  `GromacsHelpers.PosreRestrainsLDna` (the names, the `.itp`'s first line).
- **WG-27: the GROMACS conversion says how to install ParmEd** (milestone 8; MDBridge's own, MDATK
  0.1.2's `amber2gmx` is 0.0.4.1's). Without an importable ParmEd `convert.py` ended in a
  `ModuleNotFoundError` traceback; it prints `ERROR: the conversion needs ParmEd, which <python3> cannot
  import (<reason>): install it (pip install parmed) or run this script in the AmberTools environment`
  and exits 1 (the script stops there). *Tested:* every gromacs case converting with ParmEd (the helper
  text), lua-api embed_cases.json, `GromacsHelpers.ConvertWithoutParmedGivesAdvice` (ParmEd hidden from
  the import).

## Workflow: the version check and cluster mode (src/workflow/text.cpp, cluster.cpp, plan.cpp, src/io/tarball.cpp; milestone 8 W1-D)

MDBridge's own: MDATK has no counterpart. MDATK 0.1.2 runs its helpers with the run machine's
`python3` and never calls itself from a preparation script, so it has neither a version skew nor a need
to run without itself; its *Cluster job* section, cluster profiles and `mdatk cluster` (0.1.0,
CHANGELOG "Cluster job scripts, cluster profiles and estimated wall times") add queue headers and a
submit script to the MD steps and are a different feature (post-parity). Owner decisions D3 and D12
(docs/specs/m8-plan.md sections 2.3 and 5); the user documentation is `docs/cluster-mode.md`.

- **WG-30: scripts that run MDBridge log its version and warn about another one** (D3, left open by
  W1-A). After `MDBRIDGE=...` every such script runs `MDBRIDGE_VERSION="$("$MDBRIDGE" --version)"`,
  echoes it, and warns `WARNING: this script was written by mdbridge <version>; <program> is <what it
  printed>` on stderr when it is not the writing version (a warning, not a stop: D3); a program that
  cannot run stops the script with `ERROR: MDBridge cannot be run (<program>): install it, or set
  MDBRIDGE to the program` instead of failing at its first command. `text::mdbridgeLines` (and the Lua
  `mdb.text.mdbridge_lines`) carry the lines; the test side's `improvements_workflow.MDBRIDGE_LINES`
  the same with the masked version. *Tested:* every recorded case whose scripts run MDBridge
  (regenerated), `ClusterMode.OffByDefaultTheScriptsCallMdbridgeAndCheckItsVersion` (a stand-in
  `mdbridge` of another version: the warning; none: the error), `StructureBuilder.ProgramIsTheAppImageWhenRunningAsOne`.
- **WG-31: cluster mode, A: MDBridge's part runs when the plan is written** (D12). The plan setting
  `[workflow] cluster_mode` (written only when set; RNAdo's planner: *Cluster mode*; off by default, so
  every existing plan writes what it wrote) removes every `"$MDBRIDGE"` call and the MDBRIDGE lines from
  the scripts. A call whose inputs exist when the plan is written (a hand-picked file, a file the plan
  writes such as the pairs file, the result of an earlier such call, an upstream output already on this
  machine; AmberTools' files when `$AMBERHOME` or `tleap` on PATH finds them here) runs while the plan is
  written, in this process (`app::mdbridgeCommand`, `PlanOptions::mdbridgeCommand`), and the script keeps
  its comment and checks with `sha256sum` instead: each input still present on the cluster against the
  hash of write time (`ERROR: the input changed since the plan was written: write the plan again
  (<path>)`), each result (`ERROR: <file>, written with the plan, is missing or changed: write the plan
  again`), AmberTools' files with a warning only (another AmberTools on the cluster is allowed). A call
  that fails skips the step with `cluster mode: <call> failed when the plan was written: <its messages>`.
  The plan checks get an info per step (`cluster mode: MDBridge's part of this step runs when the plan
  is written; its scripts need no MDBridge`), the summary a plan line and a *Where it runs (cluster
  mode)* list per step; previews show `<SHA-256 when the plan is written>` where the hashes go, and the
  runner's check of the files on disk counts the hashes as those placeholders. Provisional choices
  (marked in `cluster.hpp` / `cluster.cpp`): an input absent on the cluster is not checked (the project
  is often copied without hand-picked files); a directory input is not listed. *Tested:*
  `ClusterMode.WriteTimePartChecksItsInputAndResultOnTheCluster` (the scripts without MDBridge, the
  hashes, the summary and checks, the script run on a stand-in cluster, then stopped by a changed
  input), `ClusterMode.OffByDefault...` (no key written, no change), the planner GUI test
  `PlannerTests::everyEditIsUndoable` (the cluster-mode checkbox).
- **WG-32: cluster mode, D: stages, the return and upload tarballs, `workflow continue`** (D12). A call
  that needs a file only the cluster makes (named by an earlier line of the script or a file the plan
  writes that such a line reads, e.g. a `.leap` file; an upstream output not on this machine; AmberTools'
  files without AmberTools here) splits the step's main script into cluster stages. Stage `k` ends by
  packing its files (AmberTools' under `<step>/amberhome/` with their `$AMBERHOME`-relative paths,
  `io::amber::cp::amberFiles()` / `tip4p2005::amberFiles()`) with a SHA-256 list into
  `<project>_<NN>_stage<k>-return_<stamp>.tar.gz` and says what to do; `mdbridge workflow continue
  TARBALL [-p PROJECT | -o PLAN_DIR]` (RNAdo: *Continue…*) checks every file against the list (and the
  list against the tarball), finds the plan directory (given, else the one above the tarball or the
  current directory that holds the step's `<project>_<NN>_stages_<stamp>.json`), unpacks, runs the
  stage's calls and packs `<project>_<NN>_stage<k+1>-upload_<stamp>.tar.gz` with its list; stage `k+1`
  (`<script>-stage<k+1>_<stamp>.sh`, role run-separate) refuses to start without it, unpacks it into a
  temporary directory, checks it with `sha256sum --strict -c` and only then copies it in. Calls whose
  results no later cluster line reads wait for the end of the stage (a restraint-dictionary step stops
  once, not per residue). The master script and the runner run up to the first stage of the first step
  that stops and end there (`exit 0` with what to do; the later steps listed as comments). The tarball
  names follow `core::fileName` (`stage1-return`, not the plan's `stage1_return`: the tag's `_` is a
  `-` in every file name). Tarballs are read and written by `io::tarball` (ustar, GNU long names and pax
  paths read; links, devices, absolute and `..` names refused). Provisional choices: a run-separate
  script that would need to stop is an error of the step; two scripts of one step that would stop are
  an error; a hand-picked input missing here that only the cluster has is an error (`copy it next to the
  plan or pick a file here`). *Tested:* `ClusterMode.StagesRoundTripThroughContinue` (amber-build
  without AmberTools and amber-restraints on its topology: stage 1 on a stand-in cluster, `continue`
  from a download directory, stage 2; the master script; a later stage without its upload; a changed
  tarball; no plan found; `-o`), `ClusterMode.TarballsRoundTripAndRefuseUnsafeNames`,
  `ClusterMode.ContinueRefusesWhatIsNotAReturnTarball`, the RNAdo test `RnadoTests::continueAction`;
  GNU tar reads MDBridge's upload tarballs and MDBridge reads GNU tar's return tarballs in the round trip.
- **WG-33: amber-build without AMBERHOME and tleap says so** (MDBridge's own; MDATK 0.1.3 and its
  development tree still have MDATK's lines). Where the build reads AmberTools' files (the CP library,
  TIP4P/2005), its script takes `AMBERHOME` from the `tleap` on `PATH` when it is not set:
  `AMBERHOME="${AMBERHOME:-$(dirname "$(dirname "$(readlink -f "$(command -v tleap)")")")}"`. With neither,
  that lookup gives `.` (`dirname` of an empty path), and MDATK stops with `ERROR: AmberTools data not
  found under .; set AMBERHOME`, which names the step directory as if it were the AmberTools tried. The
  script now first stops with `ERROR: AmberTools not found: AMBERHOME is not set and tleap is not on PATH;
  set AMBERHOME or put tleap on PATH` (one line before the lookup: `[ -n "${AMBERHOME:-}" ] || command -v
  tleap > /dev/null || { ...; exit 1; }`); an `AMBERHOME` (or a tleap installation) without
  `dat/leap/lib/RNA.lib` keeps MDATK's message with the directory it looked in. The cluster's scripts carry
  the same lines. *Tested:* `ClusterMode.WriteTimePartChecksItsInputAndResultOnTheCluster` (the cluster
  script with neither: the new message and no `under .`; with an `AMBERHOME` that has no data: MDATK's
  message naming it); the amber-build cases of tests/data/workflow and the GUI cases
  (`tests/parity/improvements_workflow.py` `_patch_wg33` inserts the line into MDATK's script);
  docs/installing.md's troubleshooting rows.
- **WG-34: in cluster mode the CP check says where and when MDBridge makes the CP files** (MDBridge's own,
  with cluster mode, D12). amber-build's info `the CP library and parameters are generated from
  AmberTools' RNA.lib and parm10.dat when the script runs (AMBERHOME or tleap on PATH)` is MDATK's and stays
  in the default mode. In cluster mode no script runs `amber cp-lib`: with AmberTools on this machine
  (`$AMBERHOME`, else the installation of `tleap` on `PATH`, where `dat/leap/lib/RNA.lib` is) the check
  reads `... parm10.dat on this machine when the plan is written (cluster mode; AmberTools found here)`
  (WG-31, A), without it `... parm10.dat on this machine by 'mdbridge workflow continue' (cluster mode;
  AmberTools not found here: the cluster's first stage packs its files, AMBERHOME or tleap on PATH
  there)` (WG-32, D). The plan finds AmberTools before it checks the steps, and the step context carries
  both facts (`StepContext::clusterMode`, `amberToolsHere`; Lua `ctx.cluster_mode`,
  `ctx.ambertools_here`, also for user steps). *Tested:* `ClusterMode.OffByDefaultTheScriptsCallMdbridgeAndCheckItsVersion`
  (MDATK's text), `ClusterMode.WriteTimePartChecksItsInputAndResultOnTheCluster` (A),
  `ClusterMode.StagesRoundTripThroughContinue` (D), each through `workflow check`.

## Terminology: directory, not folder; MDBridge's name (owner decisions of 2026-11-29 and before v0.1)

docs/specs/m7-plan.md section 7, "Later answers", items 8 and 10: every text a person reads says
directory and subdirectory, not folder; names MDATK's file formats store keep loading.

- **TERM-01 Directory, not folder** (owner decision 8). Every text MDBridge shows or writes says
  "directory" / "directories" / "subdirectory" where MDATK 0.0.4.1 says "folder" / "folders" /
  "sub-folder": interface labels and tooltips (*Open directory*, *Open output directory*, *Step
  directories*), messages and log lines (*Could not open the directory*), command-line help and output,
  the comments of project files, the step log and generated scripts, plan summaries. The Lua API's
  `ctx:path_kind` gives "directory". Comments MDBridge keeps from a later MDATK's project file (PRJ-09)
  are said the same way; a comment whose words change is re-wrapped as one paragraph. Names that MDATK's
  formats store stay: the step log's `folder` key, the `{folder}` placeholder, JSON keys, file names,
  the recovery files' `recovery_folder`. The Lua API's step directory is `ctx.dir` (it was `ctx.folder`;
  the owner's answer of 2026-11-29: rename it, MDBridge's own API, no alias). The rule is `core::directoryTerms`
  (src/core/text.cpp) and its parity twin `tests/parity/improvements_terms.py` `directory_terms`; it
  changes prose only: not a name joined to `_ . / \ $ -`, not after `{`, not before `.` and a name
  character, not quoted, not before `=`. Articles need no change. *Tested:*
  `PythonText.DirectoryTermsMatchTheParityRule` (`tests/data/python/directory_terms_cases.json`); the
  expected data of the workflow, command-line, GUI, project-file, model and step-type cases,
  regenerated from MDATK with the rule applied; `ProjectDocument.LaterMdatkCommentsAreKept`.
- **TERM-02 `step_dirs` and `dir_tag`** (owner decision 10). MDBridge writes `[workflow] step_dirs` and a
  step's `dir_tag` in place of MDATK's `step_folders` and MDATK 0.1.x's `folder_tag`, and reads both
  names; a table with both uses the new one and warns (`project.workflow: both 'step_dirs' and
  'step_folders' given; 'step_dirs' is used`); errors name the new key; `--set` takes either name.
  Temporary incompatibility until MDATK reads the new names (the owner will make the same change in
  MDATK): MDATK 0.0.4.1 opening a project MDBridge saved warns `ignoring unknown key 'step_dirs'` and
  uses its default `step_folders = true`, so `step_dirs = false` is lost; MDATK 0.1.x likewise loses
  `dir_tag`, so that step's directory name changes. Once MDATK writes the new names, the parity side's
  TERM-02 renames (`improvements_terms.py`, `make_model_cases.py` `plain_name`, `improvements_gui.py`
  `old_signature`, the test helpers `withRenamedKeys` / `asMdbridgeWritesIt`) go; the alias reading
  stays for old files. *Tested:* `ProjectCompat.RenamedKeysReadBothNamesAndWriteTheNewOnes`,
  `Commands.test_apply_override`, `ProjectCompat.MdatkLatestProjectsSurviveASave`, `ProjectModel.*`.

- **TERM-03 MDBridge's name where MDBridge does the work** (owner decision before v0.1; MDBridge's own,
  MDATK 0.1.3 unchanged). Texts a person reads that said MDATK does what MDBridge
  does, or named an MDATK command an MDBridge user does not have, name MDBridge. Step types
  (`tests/parity/improvements_workflow.py` `SCHEMA_TEXTS`, applied before TERM-01 to MDATK's schema that
  `tools/gen_step_types.py` records): the label *Structure builder (MDATK)* is *Structure builder
  (MDBridge)*; its *Residue names* tooltip `Name scheme of mdatk.pdbtools.` is `Residue names the builder
  writes: the name schemes of 'mdbridge pdb clean --scheme'.`; its *Setup commands* placeholder `conda
  activate mdatk` is amber-restraints' `export PATH=$HOME/bin:$PATH   (only mdbridge is needed)` (WG-28);
  its *Python* tooltip `Interpreter that can import MDATK. From the standalone AppImage / Windows build
  the script calls that program itself instead.` (wrong since WG-18: MDBridge chooses by the setting, not
  by how it was started) states what happens: `python3 (the default): the script runs MDBridge's own
  builder ('mdbridge build'; MDBridge on PATH, or the AppImage that wrote the plan). Any other interpreter
  runs MDATK's builder instead ('<python> -m mdatk build') and must be able to import MDATK.`;
  restraint-dicts' *Program* tooltip `... MDATK then renames the atoms ...` says `MDBridge then renames
  the atoms to the CCD names the model uses ('mdbridge dict finish').`; phenix-rsr's *Explicit base pairs*
  tooltip names `'mdbridge pdb annotate'` (as RF-02 its checks); amber-build's *Name L-nucleotides for
  leap* tooltip `Runs the PDB tools that MDATK copies into the step folder` says `Runs 'mdbridge pdb
  clean --scheme amber'` (D3); VMD's description `(MDATK colours)` is `(in the groups' colours)` and its
  *Colour by residue group* tooltip `One representation per residue group of the project in its colour`.
  Checks: the GROMACS step's acpype error `(MDATK carries them over as [ nonbond_params ])` says
  `(MDBridge's conversion carries them over ...)`; amber-build's L-RNA name error `the names MDATK writes
  for the L residues` says `MDBridge`, and its Mg²⁺ info `... - a choice by MDATK, since ...` says `this
  step's choice`. Project files and parameter logs (`improvements_terms.py` `MDBRIDGE_NAMES`,
  `core::mdbridgeNames`, also applied with TERM-01 to the comments kept from a later MDATK's file):
  `(see 'mdatk list')` and `(see 'mdatk workflow tools')` name `mdbridge`, the header says `Edit with care;
  MDBridge rewrites this`, the step log's comments `generated scripts that MDBridge ran`, the parameter
  log's `Per-run parameter log of MDBridge; ...`. Kept: names of the formats and what users' files rely on
  (`format = "mdatk-project"`, the header's `Molecular Dynamic Analysis Tool Kit (MDATK) project file.`,
  `.mdatk.toml`, the step type `mdatk` and its tag (and, until PRJ-16, `mdatk_version` and its comment), the `mdatk` chart
  style, option keys and values); MDATK named as MDATK: the structure builder's script when its *Python*
  runs MDATK (`# MDATK structure builder: ...`), RF-03's `MDATK's barnaba engine`, the comments of the keys
  only a later MDATK uses (`workflow.parallel`, `cpu_cores`: "the scripts MDATK runs"; `adopted`: "set by
  ... 'mdatk workflow status --adopt'"), the demo's files (CMD-02); the citation names, the analysis
  window's default file name and a few messages followed in TERM-04. *Tested:* `StepTypeRegistry.TextsNameMdbridgeNotMdatk` (no label,
  description, tooltip, placeholder, choice, section, template or port text of a built-in step type names
  MDATK, but the *Python* tooltip); `PythonText.ProjectFileCommentsNameMdbridge`; the expected data of the
  step-type, workflow, project-file, model, command-line and GUI cases, regenerated with the patches
  (`ProjectDocument.LaterMdatkCommentsAreKept` for the kept comments).

- **TERM-04 The rest of MDBridge's name** (owner, before v0.1; MDBridge's own, MDATK
  0.1.3 unchanged). TERM-03 kept a few texts that name MDATK for what MDBridge does; they name MDBridge
  now:
  - the analysis window's default file name for a project whose plan name is the default (`project`):
    *Save* suggests `MDBridge.mdatk.toml` (MDATK: `MDATK.mdatk.toml`; the extension stays), *Export
    citations* without a project name `MDBridge_citations.bib` (MDATK: `MDATK_citations.bib`);
  - the structure builder's citation names (its code is MDBridge's): `Arnott A-RNA fiber model (MDBridge
    helix builder)`, `Parallel poly(A) duplex, PDB 4JRD (MDBridge parallel helices and triplexes)` (MDATK:
    `(MDATK helix builder)`, `(MDATK parallel helices and triplexes)`), as CH-26's `Crystal-derived A-RNA
    unit (MDBridge helix builder)`; resource ids (`arnott-arna`, `pdb-4jrd`) and their references stay
    (`tests/parity/improvements_citations.py` `RESOURCE_NAMES`, so `src/core/citation_data.inc`, the
    citation, command-line and workflow cases follow);
  - `mdbridge project show` and the sidebar: groups or layout not in the file are `(MDBridge's defaults)`
    (MDATK: `(MDATK's defaults)`);
  - the charts' warning for a style MDBridge does not draw ends `using the 'mdatk' style` (MDATK's D5 text:
    `using MDATK chrome`; `improvements_render.py`), and the *Outputs* page's hint `Other names are kept and
    drawn in the 'mdatk' style.`;
  - `pdb clean`'s SEQRES note (CH-07) says where the Amber-style L-DNA names come from: `wrote the CCD
    components of the Amber-style L-DNA names LDA, LDC, LDG, LDT (as MDATK 0.0.13 and later name L-DNA for
    tleap) and of other four-character names ...` (MDATK 0.0.17: `of MDATK's Amber-style L-DNA names and of
    other ...`; MDBridge reads those names, NA-01, but writes the CCD's);
  - the restraint dictionaries' first header line: `# 0A5: restraint dictionary from acedrg, renamed by
    'mdbridge dict finish' to the wwPDB CCD atom names of 0A` (MDATK: `renamed by MDATK dictionaries.py`);
    finishing a dictionary again drops either header line (MDATK's `_OUR_HEADER` reads `renamed by
    MDATK` only, so MDATK finishing a dictionary MDBridge finished keeps MDBridge's line as a comment:
    harmless);
  - the description of the internal command line (`runCoreCommandLine`): `MDBridge: the commands of the
    core and io libraries`.

  Kept: the file formats and output layout (`.mdatk.toml`, `MDATK projects` in the file dialogs, `Type:
  MDATK project` / `MDATK parameter log of one run` and the file's version stamp shown in `project
  show` (labelled `Written by` until TERM-06 and again since PRJ-16), the step log file's `# Step log of the MDATK project ...`, the user settings' header and
  `~/.config/mdatk/settings.toml`, the `MDATK_*` output, cache and temporary file names, cpptraj's
  `MDATKfit`, the cleaning marker's `"project": "MDATK"` (until PRJ-16: `"MDBridge"` with its stamp)), the `mdatk` chart style and the hint `mdatk:
  MDATK's chart look`, MDATK named as the origin (`--version`'s `reads MDATK 0.0.4.1 project files`, the
  About box, the desktop file's `successor of MDATK`, `from a newer MDATK, or misspelt?`), the demo's
  files (CMD-02) and what TERM-03 keeps. *Tested:* `WindowTests::saveAndSaveAs` and
  `WindowTests::citations` (the suggested names), `WindowTests::projectSummaryNamesMdbridge`,
  `Citations.BuilderResourcesNameMdbridge` (no resource name names MDATK),
  `PdbTools.SeqresNoteSaysWhereTheLDnaNamesComeFrom`, `Dictionaries.HeaderNamesMdbridgeDictFinish`; the
  expected data of the citation, chart, PDB-tools, dictionary, command-line and workflow cases,
  regenerated with the patches (`improvements_citations.py`, `improvements_render.py`,
  `improvements_chem.py` `_seqres_names` and `_patch_dictionary_header`).
- **TERM-05 An empty *Python* of the structure builder runs MDBridge's builder** (owner, before v0.1;
  MDBridge's own: MDATK 0.1.3 still refuses it, `give the Python interpreter`, and runs `python3` for it).
  Since WG-18 an empty *Python* already wrote the same script as `python3` (`"$MDBRIDGE" build ...`), but
  the check refused it. It is no error now; the tooltip says `python3 (the default) or empty: the script
  runs MDBridge's own builder ...` (`SCHEMA_TEXTS`), docs/installing.md's step table likewise. *Tested:*
  `StructureBuilder.EmptyPythonRunsMdbridge` (`""` and `"  "`: no error, the script of `python3`, a plan
  without errors), `StepTypeRegistry.TextsNameMdbridgeNotMdatk` (the tooltip); `improvements_workflow.py`
  `_patch_builder` drops MDATK's issue, `tools/gen_step_types.py` records the tooltip.

- **TERM-06 `project show` says `MDATK format`, not `Written by`** (*replaced by PRJ-16*: since D17 the file's stamp
  names the program that wrote it, and the row is `Written by` again) (owner: "Reword it to "MDATK format"."; MDBridge's own:
  MDATK 0.0.4.1 and later, 0.1.2 included, have no `project show`, and their file comment still says `MDATK version that
  wrote this file`). A file's `mdatk_version` is the MDATK version whose file format the file follows: MDBridge
  saves the MDATK version it is compatible with (0.0.4.1; since PRJ-15 the lowest MDATK version that has every key
  the file uses), so `Written by: MDATK 0.0.4.1` misnamed who wrote a file MDBridge saved. The row of `mdbridge project show` (src/app/project_summary.cpp; the
  interface has no other copy of the row) is now `MDATK format  <version>, saved <date>` (a parameter log: `<version>, run finished
  <date>`; no version: `(no version recorded: written by hand?)` as before). Unchanged: the `Type` row (`MDATK
  project (file layout N)`, `MDATK parameter log of one run ...`), the keys and comments in the file, `--json`'s
  `header`, and the plan's own `Written by MDBridge <version> on <date>` line (MDBridge did write the plan).
  *Tested:* `WindowTests::projectSummaryMdatkFormat` (the rows of a saved project, a parameter log and a hand-written
  file; `mdbridge project show` run in-process through `app::cliMain`, on Linux and macOS: the padded `MDATK format`
  line, no `Written by`). No generated data has the row (MDATK has no `project show`; `cli_parity.py` and the
  parity data compare only `--json`), so nothing was regenerated.

## Milestone 9 A2: MDATK 0.1.4's schema, small generator changes and readers (src/core/step_types*, src/workflow, src/io/pdb*.cpp; docs/specs/m9-plan.md 5.1)

Features of MDATK 0.1.4 (and, for PRJ-14, 0.1.2) that MDATK v0.0.4.1 lacks, ported from MDATK's own code
(m9-plan rows 9, 13, 14, 26, 30, 38, 44, 48, 54). The parity data keep v0.0.4.1 as the reference: the test side
applies these items to v0.0.4.1 as patches of MDATK's code (`tests/parity/improvements_workflow.py`
`schema_0141()` and `_patch_a2()`, `improvements_cli.py`, `improvements_readers_pdb.py`), so the recorded cases
hold MDBridge's behaviour; the drift record (`tests/data/mdatk-0.1.4.1/workflow_drift.json`,
`docs/specs/m9-drift.md`) compares them with MDATK 0.1.4.1's own generators on the recorded plans.

- **WG-35: requirements with alternatives (`schema.ANY`, MDATK 0.1.4).** An option's or section's requirements
  are all-of conditions; the key `__any__` (`core::kAnyRequirement`; MDATK's `schema.ANY`) holds a list of
  alternatives, tables of conditions of which one must hold (none, or anything that is not such a list: never
  met). `core::requirementsMet` decides it for the wizard's greying and hiding (`OptionForm`), the step-type
  table carries it (`tools/gen_step_types.py` writes tables), and user steps declare it as
  `requires = {kind = "md", [mdb.ANY] = {{restart = {"auto", "new"}}, {ramp = true}}}` (LUA-22). *Tested:*
  `step-types/requirements_cases.json` (0.1.4's `requirements_met` with ANY: empty, single, nested
  alternatives), `StepTypeSchema.RequirementsMatchMdatk`, `LuaStep.RequirementsWithAlternatives`.
- **WG-36: velocities of the stage templates, tempi greyed while a stage continues them (MDATK 0.1.4).** The
  Amber MD templates *Heating* / *Heating with a ramp* set *Velocities: New*, the equilibration and production
  templates *Continue* (0.0.4.1: every template *Auto*); the default stages therefore write the same mdin
  files as before (Auto gave the same choice), and a list that starts with an equilibration or production stage
  now asks for input velocities, as 0.1.4 does. *Initial temperature (tempi)* requires an MD stage with new
  velocities (Auto or New) or a temperature ramp (`schema.ANY`), so the wizard greys it out where pmemd
  ignores it, with 0.1.4's tooltip; and the planner's info "tempi is ignored when velocities are continued" is
  no longer given for a ramped stage, which starts its ramp at tempi (0.1.1's condition, the rule the greying
  follows; the rest of 0.0.13's ramp checks comes with wave B1). The OpenMM step's part is wave E1. *Tested:*
  `StepTypeSchema.MdatkLaterSchema`, `WizardTests::tempiGreyedWhileAStageContinuesVelocities` (MDATK's
  `test_tempi_is_greyed_out_when_a_stage_continues_the_velocities`), the workflow cases (`stages=[eq]` ...,
  `segments:eq=2+ramp-continued`), the GUI cases of the stage editor (regenerated).
- **WG-37: GB radii (PBRadii) of the Amber build (MDATK 0.1.4).** The option *GB radii (PBRadii)* (solvent
  section, after the Mg²⁺-Cl⁻ pair term; tleap's default, mbondi3, mbondi2, mbondi, bondi, amber6) writes
  `set default PBRadii <set>` into every tleap input after the libraries and before the leap commands before
  loadpdb; *Default* writes nothing, so every existing build writes what it wrote. The outputs' port data carry
  `box_shape` (the box of a solvated build, else "") and `pbradii` (the option's set, tleap's mbondi for the
  default, a `set default PBRadii` line of the step's own leap commands winning), after `four_site_water`, as
  0.1.4's. The tooltip's "MDATK's leaprc files" reads "the leaprc files the build sources" (TERM-03). *Tested:*
  the workflow cases `tool:amber-build:pbradii=*`, `pbradii=mbondi3+leap-lines`, `pbradii=mbondi3+water=none`
  and every amber-build case's port data (regenerated; the drift record holds them against 0.1.4.1).
- **WG-38: 55.4 M (MDATK 0.1.4).** The *Extra salt pairs* tooltip divides by 55.4 (the water molarity OpenMM's
  Modeller and MDATK's OpenMM step use, ≈ water at 20 °C), not 55.5. *Tested:* `step-types/setting_comments.json`,
  `StepTypeSchema.MdatkLaterSchema`.
- **WG-39: the file kinds `dcd` and `state` (MDATK 0.1.4).** `dcd` (DCD trajectory, `.dcd`) and `state` (OpenMM
  state, `.xml`) join the file kinds after `nc` (the *Existing file* step offers them); the analysis step's and
  VMD's trajectory inputs take `dcd` (VMD reads it as `dcd`). 0.1.4's `table` kind comes with the steps that
  use it (wave G). *Tested:* `step-types/registry_cases.json` (`guess_kind` of `.dcd`, `.xml`),
  `StepTypeSchema.MdatkLaterSchema`, the workflow cases `tool:vmd:trajectory=dcd`, `tool:mdatk:trajectory=dcd`.
- **WG-40: the structure builder's port data say hydrogens and 5'-phosphates (MDATK 0.1.4 `model_data`).** A
  helix built with *Hydrogens* or *5'-phosphate* has `hydrogens` / `phosphate5` true in its PDB's port data
  (after `chirality` and `protonated_c`); 0.1.4's other keys (`build`, `rna`, `dna`, `l_rna`, `l_dna`) come with
  the DNA and chimera builds (P18, wave G). *Tested:* the workflow cases `tool:structure-builder:hydrogens=True`,
  `phosphate5=True` (regenerated).
- **WG-41: a step knows the steps its outputs feed (`StepContext.consumers`, MDATK 0.1.4).** The plan gives each
  step's context the steps its outputs feed over valid connections, in the order of the connections: node id,
  label, step type, their input port, the output port, and their settings as normalised (a copy);
  `StepContext::consumers()` / `consumers(port)`, Lua `ctx.consumers([port])` (LUA-22). The stand-alone wizard's
  plan and a context made without a plan have none. The open wizards of the steps that feed a step check again
  when its settings change (0.1.4's planner refreshes the feeding steps' wizards); MDBridge's wizards already
  follow every change of the plan (WZ-07), so this holds without a change of the window (WZ-11 records it).
  *Tested:* `StepConsumers.*` (MDATK's five tests of `tests/test_plan_consumers.py`, on the stub step types),
  `LuaStep.ContextNamesTheStepsItsOutputsFeed`, `WizardTests::feedingStepsCheckAgain`.
- **LUA-22: additions to API version 1 (owner decision D6 of milestone 8 kept).** `mdb.ANY` (the key of a
  requirement's alternatives, WG-35) and `ctx.consumers([port])` (WG-41); files written for version 1 keep
  working, `api = 1` stays. A `requires[mdb.ANY]` that is not a non-empty list of tables is refused when the file
  loads: "'requires' [mdb.ANY] is not a list of alternatives (tables of settings)". *Tested:*
  `LuaStep.RequirementsWithAlternatives`, `LuaStep.ContextNamesTheStepsItsOutputsFeed`; docs/user-steps.md.
- **WZ-11: the wizards of feeding steps check again (MDATK 0.1.4).** See WG-41. *Tested:*
  `WizardTests::feedingStepsCheckAgain`.
- **RD-B14: OpenMM's residue numbers past 9999 (MDATK 0.1.4 `pdbtools.pdb_number`).** Past 9999 residues OpenMM
  writes residue numbers in hexadecimal (10000 is `A000`) and repeats its water-box tiles' ids (`9`, `A`,
  `100A`). Both PDB readers now read such a field as 0.1.4's reader does: a decimal number, else OpenMM's
  hexadecimal when the field is full of upper-case hexadecimal digits starting with A-F, else hybrid-36
  (`A00G` = 10016, lower case after `ZZZZ`), else base 36 for any other id of ASCII letters and digits
  (`io::pdbNumber`). The PDB tools (`read_pdb`'s port, src/io/pdb.cpp) stopped with "unreadable residue
  number 'A000'" (MDATK 0.1.3); the topology reader (src/io/pdb_topology.cpp, MDAnalysis' behaviour) gave every
  such atom resid 1 with a warning, so the waters merged into one residue (MDATK's 21,005 residues read for
  90,345); now each keeps its residue (the resid wrapping rule unchanged), and only a blank or unreadable field
  gets resid 1 with the warning. MDATK accepts non-ASCII letters and digits (Python's `str.isalnum`); MDBridge
  reads ASCII ones only. The helper's renumbering of such PDBs (`fit_pdb_numbers`) comes with the OpenMM step
  (E1). *Tested:* `Pdb.ReadsNumbersPastTheField` (MDATK's `test_the_reader_reads_numbers_past_the_field`),
  `Loader.OpenmmResidueNumbersPastTheField`, `Loader.ReaderWarnings` (`resid_wrap.pdb`: `  x ` is residue 33);
  the expected data through `improvements_readers_pdb.equivalent_pdb_text` (such numbers written in decimal for
  MDAnalysis).
- **PRJ-14: the analysis parameters checked as MDATK 0.1.2 checks them (MDATK-BUG-012).** MDBridge's validate()
  (PRJ-01) already refused NaN, infinite and non-positive cutoffs; it now uses 0.1.2's checks and words, so the
  edit model locates them as 0.1.2 does: a distance, radius or the dielectric constant that is not finite "...
  must be a finite number.", one that is not positive "... must be positive." ("Dielectric constant", not
  "Energy dielectric constant"); the H-bond and stacking angle cutoffs and the Mg angle tolerance must be finite
  and between 0 and 180 degrees (the tolerance was required positive: 0 is now allowed, above 180 refused); the
  time step override "The time step override must be a positive number of ps (not set or 0: the times stored
  in the trajectory)." (LD-04's words before). MDBridge keeps its own refinement: the Mg inner > outer check
  only when both cutoffs are valid. The edit model's parity data are recorded on MDATK 0.1.4.1 now (the step
  `edit_model`, `--mdatk-0141`; on 0.1.1 before), where `problems()` has these checks. *Tested:*
  `ProjectDocument.ProblemsOfEveryValidateCaseAreLocated` (0.1.4.1's problems), `project-model/validate_cases.json`,
  `cli/cli_cases.json` (regenerated), `ProjectModel.ValidateTimeStep`.

## Milestone 9 wave R: RNAdo as the main window, the analysis window its module (src/app, packaging; docs/specs/m9-plan.md section 4)

The owner, 2026-11-29 (m7-plan, wave 3 decisions, item 4): "Eventually, I think the analysis window should
be a minor module more akin to the PDB cleaner and builder, leaving RNAdo as the main window. We can do
this after parity." Decided as option (a) of D5 (docs/specs/m9-plan.md section 6). MDATK, v0.0.4.1 to
0.1.4.1, keeps `mdatk gui` as its analysis window and RNAdo as a program of its own started from it
(0.0.11's *Open in RNAdo…*, 0.1.2's `launch.py`): no MDATK version has this design, which departs from
MDATK's convention by the owner's decision. Not changed: the two windows stay two windows (no docks,
option (b) of D5), MDATK's layout of each, the file formats, and the command line beyond what MW-01 lists.

- **MW-01: what opens (owner decision D5 (a)).** `mdbridge gui [PROJECT]` opens RNAdo, the main window,
  as do the AppImage without a command or with a project file alone, a link named `mdbridge-gui*` to it,
  the desktop entry (`mdbridge.desktop`) and `mdbridge-gui.exe` on Windows: since D15 (owner, 2026-12-09:
  "Remove the extra launchers. Only need one, which launches RNAdo.") the one launcher (MW-02). The
  program has MDBridge's name, icon and desktop file (X11 `mdbridge` / `MDBridge`, Wayland app id
  `mdbridge`, the default AppUserModelID of the MDBridge shortcut), so its window groups with the
  launcher. `mdbridge rnado [PROJECT] [--open wizard|pdb|builder]` stays as the command line's alias of
  `gui` (not a launcher, D15), since D15 under MDBridge's name and icon too, so nothing refers to the
  removed desktop id `rnado` or AppUserModelID `MDBridge.RNAdo` (wave R kept RNAdo's own there, and a
  link named `rnado*` and `rnado-gui.exe` as aliases, which D15 removed); `rnado ACTION …` is still
  `workflow ACTION …`. `mdbridge gui --analysis [PROJECT]` (and `mdbridge-gui.exe
  --analysis`) is the analysis window alone, as `mdbridge gui` was. Options: `gui` takes RNAdo's
  `--open` (not with `--analysis`) and `--screenshot` (RNAdo's window; with `--analysis` the 3D view,
  as before); the analysis window's checks `--preview-screenshot`, `--screenshot-frames`, `--script`
  and `--script-output` need `--analysis` (a usage error, status 2, names it); `--renderer` is the
  analysis window's renderer with or without `--analysis`, and `rnado` takes it too. `--screenshot`'s
  report has `analysis_window` (whether the analysis window opened with RNAdo) and, since D15,
  `application` and `desktop_file` (the name and desktop file the program has). RNAdo offers the
  recovery copies at the start (MW-04). *Tested:* `RnadoTests::launchDispatch` (the program run
  offscreen: `gui PROJECT`, `gui` on a project of analysis settings only, `rnado PROJECT`, `gui
  --analysis PROJECT --script`, the refused `gui --script` without `--analysis` and `gui --analysis
  --open`; MDBridge's name and desktop file for `gui` and `rnado`; on Windows also `mdbridge-gui.exe`),
  `Process.AppRunRecordsTheQtPlatformAndStartsRnado`, the smoke test (`gui PROJECT --screenshot`, `rnado
  PROJECT --screenshot` and `--gui-exe GUI_EXE PROJECT`: RNAdo's window under MDBridge's name; the
  analysis window's checks with `--analysis`).
- **MW-02: packaging, one launcher (owner decision D15, 2026-12-09).** `mdbridge.desktop` (`Exec=mdbridge
  gui %f`) opens RNAdo and is the only desktop entry, without actions; the AppImage (no command, a
  project file, a link named `mdbridge-gui*`) and `mdbridge-gui.exe` with the Start-menu entry
  *MDBridge* (and its optional desktop shortcut) are the other forms of the same launcher. Removed by
  D15: `rnado.desktop` and RNAdo's hicolor icons (no longer installed, so not in the AppDir;
  `build_appimage.sh` checks that), RNAdo's icons compiled into the program and its Windows icon
  resource (its icon files were then deleted, owner decision 2026-12-09: `packaging/art` writes only
  RNAdo's wordmark, which the About box shows), the AppRun case for links named `rnado*` (such a link now works as the AppImage
  itself: a project file opens RNAdo), the desktop action *Analysis window alone* (wave R; before it,
  MDATK's *RNAdo* action), `rnado-gui.exe` with its Start-menu entry *RNAdo*, optional desktop
  shortcut and optional start after installing (milestone 7 W3-A, MDATK 0.0.11's installer), and wave
  R's Start-menu entry *MDBridge analysis window*. Installing over an older MDBridge removes them
  (`[InstallDelete]`: `bin\rnado-gui.exe` and the two Start-menu entries; the desktop shortcut *RNAdo*
  only when it starts that installation's `rnado-gui.exe`, since MDATK's installer makes a desktop
  shortcut of the same name). Not removed: the command line's `mdbridge rnado …` (`AppImage rnado …`,
  `rnado ACTION …`) and `mdbridge gui --analysis` (`mdbridge-gui.exe --analysis`), which are not
  launchers (D15). MDATK (0.0.11 to 0.1.4.1) has two launchers, MDATK and RNAdo, as MDBridge had: no
  MDATK version has this design, which follows the owner's decision. *Tested:*
  `Process.AppRunRecordsTheQtPlatformAndStartsRnado` (a link named `rnado` passes `gui PROJECT` and
  commands through), `RnadoTests::launchDispatch`, the smoke test (`--rnado`, without wave R's
  AppImage link and `--rnado-exe`), CI's Windows job (installing over seeded shortcuts and
  `rnado-gui.exe` of an older MDBridge removes them; another program's desktop shortcut *RNAdo* stays;
  the Start-menu folder has no *RNAdo* or *MDBridge analysis window*; `--gui-exe`) and
  `build_windows.ps1` (no `rnado-gui.exe` in the install).
- **MW-03: the analysis window as RNAdo's module.** It opens from RNAdo's *Analysis…* (header button
  and menu, Ctrl+Shift+A); from a step's trajectory: *Analyse…* in the box's menu and the details pane
  for each output port of a trajectory kind the analysis reads (nc, xtc, dcd: Amber MD's trajectory and
  dry trajectory, GROMACS's, later OpenMM's), with the topology port of the same prefix (`dry_trajectory`
  -> `dry_topology`), else the step's `topology` output, else its first output of a topology kind, else
  the topology it reads; cleaning is switched on for a trajectory that is not a dry one; a step with
  several trajectories has one menu item per port (*Analyse: Dry trajectory…*) and the details pane's
  *Analyse…* asks which; the analysis step keeps *Use for MDBridge analysis* / *Use for analysis*
  (its inputs, its `clean` setting), which now opens the analysis window too
  (`workflow_gui::analysisSources`); and from a project file that holds analysis settings only (a run's
  parameter log, or a plan without steps and an analysis with a topology or trajectory:
  `coedit::holdsAnalysisOnly`), opened at the start or with *Open*. The files go into its inputs as one
  undo step (`applyInputs`, paths inside the project directory relative, FW-08); nothing is saved or
  asked first (0.1.2 saved the plan and told the user to take the files in the other program, RN-02).
  It is a window of its own, owned by RNAdo, closed (and deleted) before RNAdo closes; one at a time.
  *Tested:* `RnadoTests::analysisWindowIsAModule`, `analyseAStepsTrajectory` (Amber MD with and
  without a dry trajectory: the menu items, the question, the inputs), `useForAnalysisOpensTheAnalysisWindow`,
  `analysisOnlyProjectOpensTheAnalysisWindow`.
- **MW-04: one project in one process.** The analysis window edits RNAdo's `ProjectDocument`: one
  project, one undo history (the analysis window's Undo / Redo also step through RNAdo's plan edits; RNAdo has
  no Undo of its own), edits seen in the other window at once, no file
  watching between them (`rnado/co_editing.hpp`'s path stays for MDATK's analysis window or a second
  MDBridge on the same file, RN-05). RNAdo tells the plan's unsaved changes (`planChanged`) from the
  analysis settings' (`settingsChanged`); its title marker, the question before New / Open / Close /
  closing ("Save the changes to the project?" when the settings changed) and Save cover both. Save
  (in either window) writes only `[workflow]` while the analysis settings have no unsaved change, as
  before (so another program's newer settings in the file stay); otherwise the whole project, as the
  analysis window alone saves (0.1.2 `save_project`): the questions first (*Replace them* / *Cancel*
  for analysis settings another program saved meanwhile; the plan's *Reload theirs* / *Replace with
  mine*, or their plan taken when the plan has no unsaved change), then re-read, compared and written
  under the file's lock. With unsaved analysis settings, settings another program saved are offered in
  a bar (*Reload them*: taken into every undo state; *Keep mine*: saving replaces them without asking;
  WN-05's bar in RNAdo), and a plan another program saved is taken into the document instead of the
  document reopened, so the unsaved settings stay. The analysis window's typed text goes into the
  document before RNAdo saves or asks (Save refuses with "Some settings are invalid" as the analysis
  window does). Closing the analysis window asks only about a running job and invalid typed text; the
  project stays open in RNAdo, which asks when it closes. Recovery copies (D6, WN-04) are RNAdo's: of
  any unsaved change, every 2 minutes, dropped by Save or Don't save, offered at RNAdo's start (the
  recovered changes count as unsaved against the file; the analysis window opens when they include
  analysis settings); the analysis window alone keeps its own as before. *Tested:*
  `RnadoTests::analysisWindowIsAModule`, `analysisSettingsSavedMeanwhile`, `closingWithTheAnalysisWindow`,
  `recoveryCopies`, `aSecondProgramOnTheSameFile`, `aPlanSavedMeanwhileIsAskedAbout`,
  `saveWritesOnlyThePlan`.
- **MW-05: one shell.** Recent projects (one list, as before), Open / New / Close / Save, the project
  log, About, the citations and the log are RNAdo's: the analysis window's header *Open* (its recent
  list and *Demo project…*), *Save* and *Save as…*, its *New project* and *Close project* go to RNAdo;
  its main menu drops *Project log…*, *Export citations (BibTeX)…*, *Citations…* and *About*, which RNAdo's
  menu has (*Citations…*, *Export citations (BibTeX)…* new there, with the project's step types, CIT-07);
  its lines (messages and jobs) go to RNAdo's output log, its own log view is hidden, and Ctrl+L shows
  RNAdo's; its questions are RNAdo's (`AnalysisShell`, `gui/analysis_shell.hpp`; RNAdo's side in
  `rnado/rnado_host.hpp`). The analysis window's *RNAdo* menu (*Open in RNAdo…*, *Script wizard / PDB
  clean-up / Structure builder: open in RNAdo…*) went (RN-06, WN-08); *Use the plan's files as inputs*
  moved to its main menu. The PDB clean-up and structure builder windows are RNAdo's as before (TW-01),
  and later windows (PDB hygiene, cluster profiles) attach to RNAdo's menu. MDBridge has no settings
  window of its own to move. Its title says "MDBridge analysis". *Tested:* `RnadoTests::analysisWindowIsAModule`,
  `citations`, `layoutMenuAndShortcuts`, `WindowTests::workflowShells`.

## Milestone 9 D3: the `mdatk_version` MDBridge writes (src/core/key_versions.cpp, project_io.cpp; docs/specs/m9-plan.md section 6)

*Replaced by PRJ-16 (owner decision D17, below): MDBridge writes `mdbridge_version` and no `mdatk_version`;
`core::keyVersions`, `requiredMdatkVersion`, `writtenMdatkVersion`, the key-set records
(`tests/data/key-versions`, `make_key_sets.py`) and `improvements_versions.py` are gone. Kept as the record of
what was done.*

- **PRJ-15: a saved file declares the lowest MDATK version that has every key it uses** (owner decision D3 (a),
  confirmed after wave A2: "Apply D3 as written. I'm the only user so far, so there aren't old copies of 0.0.4.1
  in the wild. No one has any use for old versions."). Until now MDBridge wrote `mdatk_version = "0.0.4.1"` into
  every project file and parameter log it saved (or a later MDATK's version the file had, PRJ-09), also when the
  file held keys MDATK v0.0.4.1 does not have: since A2 every amber-build step saves `pbradii` (MDATK 0.1.4) and
  `drop_virtual` (0.0.12, WG-29), which v0.0.4.1 drops with a warning ("ignoring unknown settings"), losing the
  settings on its next save while the file claimed to be v0.0.4.1's. MDATK itself writes its own `__version__`
  (v0.0.4.1 ... 0.1.1) or, since 0.1.2 (`projectfile.saved_version`), that version or the file's when a newer MDATK
  wrote it ("its version does not go back"). MDBridge, which is no MDATK release, now writes the version of the
  keys: `core::requiredMdatkVersion` raises 0.0.4.1 by each key of `core::keyVersions()` the file holds, the table
  of the keys MDBridge writes that v0.0.4.1 lacks, each with the MDATK release that introduced it and the source
  (MDATK 0.1.4.1's CHANGELOG.md and code): the plan's `parallel` (0.0.7), `adopted` (0.0.10), `supersede_runs`,
  `cpu_cores`, `gpus` (0.0.12), `last_node` and `dir_tag` (0.0.13, MDATK's `folder_tag`), amber-build's
  `drop_virtual` (0.0.12) and `pbradii` (0.1.4), and the input-file kinds `dcd` and `state` (0.1.4: a value of
  a choice setting that v0.0.4.1 would replace by its default counts like a key); MDBridge's own keys
  (`user_step_dirs`, `cluster_mode`) are listed with no version: no MDATK has them, so they raise nothing (as
  TERM-02's `step_dirs`, which stands for MDATK's `step_folders`). So a plain project, or one whose plan has no
  amber-build step, still says 0.0.4.1 and MDATK v0.0.4.1 opens it as before; one with an amber-build step says
  0.1.4, the first MDATK release that keeps all its settings. Every key is written whatever its value (no key
  is left out because it holds its default; the keys of 0.1.x that MDBridge writes only when the file had them,
  PRJ-09, stay so). `core::writtenMdatkVersion` keeps MDATK 0.1.2's rule: the file's own version when it is
  later than the keys need (a file of MDATK 0.1.1 or 0.1.4.1 keeps its version; a 0.1.1 file that gets an
  amber-build step becomes 0.1.4); a version is never lowered, so a file MDBridge saved at 0.1.4 keeps 0.1.4
  after its amber-build step is deleted (it may hold keys of 0.1.4 MDBridge only keeps, PRJ-09).
  Per file type, from MDATK's behaviour: the **project file** (`saveProject`, the window's saves, RNAdo's,
  `workflow` and `project` commands, the recovery copies) as above. The **parameter log** of a run: MDATK writes
  its `__version__` there too, and the log is a project to replay, so it carries the project file's version
  (`writeParamsLog`: 0.0.4.1 for a project with v0.0.4.1's keys, as before). The **cleaning marker**
  (`MDATK_clean.json`, which MDATK v0.0.4.1 also writes and reads for its key only): the version of the
  cleaning parameters' keys, all v0.0.4.1's, so 0.0.4.1 as before. MDBridge's analysis cache files carry
  `mdbridge_version`, not `mdatk_version` (unchanged). The comments of a later MDATK's file (ED-07) are kept when
  its version is later than its keys need, which MDBridge's own saves never are (a file MDBridge saved at 0.1.4
  gets MDBridge's comments again; one of MDATK 0.1.4.1 keeps its own). `mdbridge project show`'s `MDATK format`
  row (TERM-06) reads the version as before; the comment above the key keeps MDATK's words ("version that wrote
  this file", TERM-06). *Tested:* `KeyVersions.EveryWrittenKeyHasAVersion` (every key MDBridge writes: the
  entries about the file, every path of the model (`core::modelPaths`), every setting and choice value of every
  step type, is in MDATK v0.0.4.1's record or has an entry, whose version agrees with the records of 0.1.1 and
  0.1.4.1, MDBridge's own keys in none; no entry for a key MDBridge does not write: `tests/data/key-versions`,
  `tests/parity/make_key_sets.py`, steps `key_set`, `key_set_011`, `key_set_0141`), `RequiredVersionOfAProject`,
  `WrittenVersionIsNeverLowered`, `ProjectFilesAndParameterLogsDeclareIt`, `OnlyALaterMdatksFileKeepsItsComments`;
  the parity data apply the rule to MDATK v0.0.4.1's saves on the test side (`tests/parity/improvements_versions.py`,
  the same table, compared with the C++ one by `regenerate_all.py`; applied with TERM-02 by
  `improvements_terms.apply_mdatk()`), so the recorded projects with an amber-build step say 0.1.4
  (`project-file/workflow/golden_*`, `gui/workflow/*/out`, regenerated).

## Milestone 9 B1: the Amber MD stage model, the waiting exit and separately run scripts (src/workflow/lua/steps/amber-md.lua, gromacs.lua, md_common.lua, src/workflow/runner.cpp, plan.cpp, text.cpp, src/core/step_types.cpp; docs/specs/m9-plan.md 5.1)

MDATK 0.0.10's waiting exit and 0.0.13's stage model (m9-plan rows P14, P17), as MDATK 0.1.4.1 has them, ported
from MDATK's own code (amber.py `AmberMDTool`, `StageRoles`; base.py `separate_check`, `skip_when_done`,
`waiting_file`, `waiting_done`, `env_lines`; gromacs.py; plan.py `master_script`; runner.py `plan_jobs`,
`run_jobs`; cli.py `_run_plan_scripts`). The parity data keep v0.0.4.1 as the reference: the test side applies
these items to v0.0.4.1 as patches of MDATK's code (`tests/parity/improvements_workflow.py` `schema_b1()`,
`_patch_amber_md()`, `_patch_b1_gromacs()`, the master script in `_patch_plan()`, `plan_jobs_b1` /
`run_jobs_b1` in `apply_cli()`), so the recorded cases hold MDBridge's behaviour; the drift record
(`tests/data/mdatk-0.1.4.1/workflow_drift.json`) then finds every Amber MD and GROMACS script of the recorded
plans **converged** with MDATK 0.1.4.1's own generators (0.1.4.1 writes what MDBridge writes), the separate
script's conda comment (WG-45) and WC-04's `TOP='...'` apart. Steps that use none of the new options write the
scripts 0.0.12 wrote, which differ from v0.0.4.1's by the waiting exit of 0.0.10 (below).

- **WG-42: the stage options and what each stage does besides running (MDATK 0.0.13, as 0.1.4.1).** *Production
  stage* is split into four options of an MD stage (a minimisation stage ignores them): *Run in the separate
  script* (`separate`: Auto / Yes / No), *Pass the trajectory on* (`export`: Auto / Yes / No), *Dry trajectory
  label* (`dry`) and *Dry PDB of its last frame* (`dry_pdb`); Auto follows *Production stage* as before. The main
  script runs the stages before the first separately run one, waits for the separate script (WG-44), then runs
  the rest; the separate script is titled *Amber MD stages run separately* (and "runs the separately run stages")
  when it runs stages other than production stages. A dry label makes cpptraj autoimage and strip the stage's
  trajectory into `<project>_<step>_dry-<label>.nc` right after the stage, in its script (stages of one label
  concatenated, in stage order; the label `prod` joins the step's dry production trajectory `dry-prod.nc`; the
  first dry trajectory of each script writes the dry topology); a stage's dry PDB is made from its last restart.
  Stage dry copies are written as `<file>.part` and renamed once complete; those of the main script's stages
  before the separate script are made after that part (which is skipped once the separate script has finished),
  when one of their stages' pmemd runs ran (`STAGES_RAN=1`) or when missing or older than a run's output
  (`dry_out_of_date`). Outputs: *Trajectory* carries the stages passed on (data `stages`; with Auto everywhere
  and no production stage with frames the last MD stage with a trajectory, as before), *Final restart* the
  `temp0` of a last MD stage, one output per label (`dry_<label>`, data `stages` and `label`) and per stage dry PDB
  (`dry_pdb_<stage>`, data `stage`), *Dry trajectory* the stages of `dry-prod.nc` (data `stages`), *Dry final PDB*
  only when a stage runs in the main script, *Dry topology* only when a dry trajectory is written; `cpptraj` is a
  resource when any stage makes a dry copy. The schema: the four stage options (after *Production stage*) and
  0.1.4.1's help of *Production stage*, *Separate production script*, *Dry PDB before production*, *Strip mask*,
  *Dry, imaged production trajectory* and *Strip mask (trajectory)*; the two strip masks are no longer greyed with
  the step's own dry options off (stages use them too). *Tested:* the workflow cases `tool:amber-md:b1:*`
  (annealing cycle with dry labels and dry PDBs, all stages separate or production, held copies, the held dry
  production trajectory, Pass the trajectory on: No) and the variants of every stage option (regenerated);
  `AmberStages.*` and `AmberStagesRun.*` (tests/workflow/test_amber_stages.cpp: MDATK 0.1.4.1's
  tests/test_amber_stages.py, scripts run with stand-in pmemd and cpptraj on POSIX); `StepTypeSchema.*` (the
  step-type table).
- **WG-43: the planner's checks of the stage model (MDATK 0.0.13, as 0.1.4.1).** Errors: a stage of the main script
  between separately run stages ("stage cool runs in the main script between stages of the separate script: stage
  p2 would start from a restart that the main script writes only once the separate script has finished, so neither
  could finish; set 'Run in the separate script' to Yes for it, or move it ..."; also for *Production stage* on
  stages that are not next to each other, which v0.0.4.1 wrote without a word, and GROMACS's production stages:
  "... between production stages: stage md2 would start from a structure ..."), a dry label with other
  characters than letters, digits, `-` and `_`, a reserved one (`pdb`, `topology`, `trajectory`, `pdb_...`) or a
  true/false word (a label the check refuses is no label: no copy, no output), a dry label without trajectory
  frames, two labels that would write one file, a dry copy that would write a stage's own trajectory, *Pass the
  trajectory on: Yes* without frames. Warnings: a production stage without frames names what the output carries
  instead; the last MD stages without frames under Auto. The ramp check compares tempi with the temperature the
  continued run starts at (the previous MD stage's temp0, or the input restart's when an Amber MD step wrote it:
  "stage heat: the ramp starts at tempi = 310 K, but stage eq ended at 300 K"); without it a heating ramp gets
  v0.0.4.1's warning and a cooling ramp none; "MD stages use different temperatures" is not given when every
  change is a ramp from the previous stage's temp0; with the step's separate script on and every production stage
  in the main script, an info says so. *Tested:* the workflow cases `tool:amber-md:b1:between-*`, `b1:dry-label-checks`,
  `b1:dry-prod-clash`, `b1:ramps`, `b1:*ntwx=0`, `plan:b1:ramp-after-an-md-step`, `tool:gromacs:b1:between-production`;
  `AmberStages.*` (MDATK's tests of the checks, the annealing cycle checked without errors).
- **WG-44: the waiting exit (MDATK 0.0.10, with 0.0.13's exit-0 mode, as 0.1.4.1).** The main script of a step
  whose stages run partly in a separate script (Amber MD, GROMACS) no longer reports success before that script has
  finished (v0.0.4.1: the main script of an all-production step held only its preamble and "succeeded"): it
  defines `separate_done` (the separate script's stages finished, `finished` on their outputs, and its dry copies
  made; GROMACS: its production stages' `.gro`), runs the work production starts from only while that fails
  (*"... have finished: the work before them is not run again"*), then stops with exit status 75 (*WAITING*,
  naming the script to run) until it has finished, and runs the stages after it. *While the separate script has
  not finished* (`waiting_exit`, new option of both steps; GROMACS: with *Separate production script*): *Exit status
  75* (default) or *Exit 0 + .waiting file*: the main script then writes its WAITING line into
  `<main script>.waiting` and exits 0 (a Slurm `afterok` chain is not cancelled), removing the file when it starts
  and when it finishes; the plan's master script stops after such a step with exit status 0
  (`if [ -e "<script>.waiting" ]; then echo "WAITING: <script> waits for its separately run script; run that, then
  this script again" >&2; exit 0; fi`). The option's help says MDBridge reports the step (TERM-03). **Cluster mode**
  (WG-31, milestone 8 D12) is not affected: MD steps never call MDBridge, so their scripts are the same in both
  modes; a waiting main script stops the master script there (exit 75 under `set -e`, or the `.waiting` line),
  which, like a cluster-mode stop, leaves the later steps to be run by hand; the master script still ends at the
  first cluster-mode stop, and the steps after it list their run and run-separate scripts as before. *Tested:* the
  workflow cases (every Amber MD and GROMACS case with a separate script; `b1:waiting-file+stages-after`,
  `gromacs:b1:waiting-file+conda`, `gromacs:b1:stage-after-production`, `plan:b1:waiting-file`),
  `AmberStages.WaitingExitOptionOfTheStepsWithASeparateScript`, `AmberStagesRun.WaitingFileModeEndToEnd`,
  `...TheMasterScriptStopsAfterAStepThatWaitsWithExit0`, `...GromacsWaitsWithExit0AndItsFile`,
  `AmberMdatkTests.AmberMdSegmentsAndEngines` (its stages now in the block skipped after production).
- **WG-45: the separately run script activates conda only when run here (MDATK 0.0.13 `MDATK_LOCAL`, as 0.1.4.1).**
  The separate script of an Amber MD or GROMACS step wraps its *Conda environment* lines in
  `if [ -n "${MDATK_LOCAL:-}" ]; then ... fi`: they run when MDBridge (or MDATK) runs the script here and a cluster
  job, where conda is often missing, skips them; *Setup commands* run everywhere, the main script is unchanged.
  New option *Conda in the separate script on a cluster too* (`conda_separate`, Environment) keeps them
  unconditional. The runner sets `MDATK_LOCAL=1` for every script it starts (after the interactive shell's
  environment, before conda on PATH). The variable keeps MDATK's name (a script convention, m9-plan section 3
  item 7); the comment above the lines names the program that sets it: "# conda only when MDBridge runs this script
  on this computer; a cluster job skips it" (0.1.4.1: "MDATK", D11's rule for program names in generated texts),
  and the option's help says MDBridge (TERM-03). 0.1.4.1's `MDATK_JOB` (the cluster job's main script) comes with
  the cluster jobs (wave C2), its *Setup file* with P25. *Tested:* `lua-api/text_cases.json` (`env_lines` and
  `script_header` of separate scripts, regenerated), `WorkflowText.BaseHelpersAsMdatk`, `LuaApiText.BaseHelpersAsMdatk`, the workflow cases
  `b1:waiting-file+stages-after`, `b1:conda-separate`, `gromacs:b1:waiting-file+conda`,
  `AmberStages.ASeparateProductionScriptActivatesCondaOnlyWhenRunHere`,
  `...GromacsSeparateProductionScriptActivatesCondaOnlyWhenRunHere`, `AmberStagesRun.ScriptsRunByMdbridgeHaveMdatkLocal`.
- **WG-46: running a step that waits, and its separately run scripts (MDATK 0.0.10 / 0.0.13, as 0.1.4.1).** A main
  script that exits with 75, or exits 0 leaving its `.waiting` file (when its text names it), or never checks its
  separate scripts (written before the check; it cannot tell) leaves its step **waiting** (`JobState::Waiting`,
  logged `waiting`, "exit status 75: waiting for a separately run script: <names>", the line "==== step NN:
  <title> - waiting for ..."): no failure, but the steps that read from it (and the step's later scripts) are not
  started ("not started (step NN waits for a separately run script)"), while the others go on. With the separate
  scripts asked for (`workflow run --include-separate`, `workflow write --run --include-separate`, RNAdo's and the
  wizard's *Also run the scripts marked 'run separately' here*; `Plan::jobs(ids, true)`, `RunSelection::withSeparate`)
  a step's separate scripts run after its main script and then its main script once more (`ScriptJob::again`), whose
  exit decides; a separate script the main script found finished is not run again, nor the main script then.
  `workflow run` prints "waiting: <step> is complete once its separately run script has finished; run it, then
  this step again (or use --include-separate): <scripts>" and exits with 75; RNAdo ends the run with *Waiting for
  separately run scripts* (MDATK's text) and counts the waiting steps in its log. MDBridge's runner stays
  sequential: the first failed script still stops the run (MDATK 0.1.x carries on with independent steps:
  parallel runs, P2, wave G), and the jobs-at-once setting of D16's *Running* page therefore does not exist yet.
  *Tested:* `AmberStagesRun.*` (MDATK's runner tests of test_amber_stages.py), `RnadoTests::runScriptsWaitingAndTheSeparateScriptsOption`
  (MDATK's `test_run_scripts_waiting_and_the_separate_scripts_option`), the command-line cases
  `workflow_run_waiting`, `workflow_run_include_separate`, `workflow_write_run_include_separate`
  (tests/parity/cli_parity.py with a stand-in pmemd), `Runner.*`.
- **WG-47: the stage options in project files (MDATK 0.0.13, as 0.1.4.1).** Amber MD's stage keys `separate`,
  `export` (`"auto"`, `"yes"`, `"no"`), `dry` and `dry_pdb` and both steps' `waiting_exit` (`"status"`, `"file"`)
  and `conda_separate` are saved with their comments (and were listed in D3's `core::keyVersions`, MDATK 0.0.13,
  until PRJ-16 replaced D3). Written by hand,
  `dry = true` names the label after the stage (`false`: none) and `separate` / `export` = true / false read as
  Yes / No (`StepType::normalise` of amber-md, as 0.1.4.1's `AmberMDTool.normalise`). A step-level setting is
  commented with the step's own option, never a repeated section's option of the same key (MDATK 0.1.4.1
  `projectfile._tool_option`; v0.0.4.1 took the first option of the key, which for amber-md's `dry_pdb` is now
  the stage's). *Tested:* `AmberStages.TrueAndFalseInAProjectFileReadAsTheStageOptions`, the workflow case
  `b1:true-false-in-the-project-file`, `ProjectIo.AStepOptionAndAStageOptionOfOneKeyKeepTheirOwnComments` (MDATK's
  `test_a_step_option_and_a_stage_option_of_one_key_keep_their_own_comments`),
  `step-types/setting_comments.json` (regenerated), `WizardTests::stageEditorOffersTheDryAndScriptOptionsOfMdStages`.
- **LUA-23: `separate` for script headers (an addition to API version 1, owner decision D6 of milestone 8 kept).**
  `mdb.text.script_header(title, ctx, s, script, notes, separate)` and `mdb.text.env_lines(s, separate)` write a
  separately run script's environment block (WG-45; `s.conda_separate` read); files written for version 1 keep
  working. *Tested:* `lua-api/text_cases.json`, `LuaApiText.BaseHelpersAsMdatk`; docs/user-steps.md.

## Milestone 9 D17: `mdbridge_version`, the version stamp of the files MDBridge writes (src/core/project_io.cpp, project_file.cpp, project_document.cpp, src/analysis/cleaning.cpp, src/app/project_summary.cpp; docs/specs/m9-plan.md section 6)

- **PRJ-16: every file MDBridge stamps records `mdbridge_version`, the MDBridge version that wrote it**
  (owner decision D17, replacing D3 / PRJ-15; MDBridge's own: MDATK 0.1.4.1 writes `mdatk_version`). Told that
  under D3 projects with an amber-md or gromacs step declare MDATK 0.0.13, the owner: "Should these just record
  mdbridge_version instead? MDATK can be updated to accept this." Under PRJ-09 / PRJ-15 MDBridge wrote an
  MDATK version it is no release of (0.0.4.1, then the lowest MDATK version that had every key of the file, or
  a later MDATK's version the file had), so a file never said which program wrote it, and keeping D3's table of
  key versions right took a record of three MDATK releases. Now:
  - **Formats.** The project file (`core::projectText`, so `saveProject`, `editProjectWorkflow`, the window's
    and RNAdo's saves, the `workflow` / `project` commands, the recovery copies) and the parameter log
    (`writeParamsLog`) write `mdbridge_version = "<kVersion>"` (what `mdbridge --version` reports) where MDATK
    writes `mdatk_version` (after `format_version`, resp. after `format`), with the comment `MDBridge version
    that wrote this file.`; the cleaning marker `MDATK_clean.json` (which MDATK reads for its `key` only) has
    `"project": "MDBridge", "mdbridge_version"` as the analysis cache files have had since milestone 2 (the
    marker said `"MDATK"` and an MDATK version). MDBridge writes no step-folder identity files or moved-run
    manifests yet; when it does, they record `mdbridge_version` too. No file MDBridge writes has
    `mdatk_version`.
  - **Reading.** `mdatk_version` and `mdbridge_version` are both entries about the file (`projectFromPlain`'s
    and `readProject`'s meta keys): never an unknown-key warning, never kept as a setting, so a file MDATK
    wrote is saved with `mdbridge_version` only, and MDBridge's own files read back without a warning.
    `core::fileWriter(header)` says which program wrote a file: MDATK and its `mdatk_version` when the file has
    one (MDATK wrote it last, also if it kept an `mdbridge_version` it read: MDBridge never writes
    `mdatk_version`), else MDBridge and its `mdbridge_version`, else none (made by hand).
  - **What D3's versions decided.** ED-07 (a later program's file keeps its comments) asks
    `core::writtenByLaterProgram`: an MDATK later than 0.0.4.1 (as before PRJ-15) or an MDBridge later than
    this one (the analogue of "a later MDATK"); MDBridge's own files and MDATK 0.0.4.1's get MDBridge's
    comments. A recovery copy, stamped with this MDBridge's version, says `recovery_comments = true` when it
    holds such kept comments (a copy written before D17 says so by its later `mdatk_version`). RNAdo's
    co-editing compares everything but the plan without the file's version (MDATK 0.1.2's `other_data`), so
    another program's save that changes nothing but the stamp is no change. The version never goes back
    (MDATK 0.1.2's `saved_version`) no longer applies: the stamp is always the writer's.
  - **`project show`** says which program wrote the file: `Written by  MDBridge 0.1.0, saved <date>` or
    `Written by  MDATK 0.1.4.1, saved <date>` (a parameter log: `..., run finished <date>`; no stamp: `(no
    version recorded: written by hand?)`). The row was `MDATK format` (TERM-06) while the version was an MDATK
    version MDBridge wrote; it names the writer now, so it is `Written by` again.
  - **Removed** (D3's machinery): `core::keyVersions`, `requiredMdatkVersion`, `laterMdatkVersion` (now
    `core::laterVersion`), `writtenMdatkVersion`, `Project::mdatkVersion`, `core::modelPaths`, the key-set records
    of MDATK v0.0.4.1, 0.1.1 and 0.1.4.1 (`tests/data/key-versions`, `tests/parity/make_key_sets.py`, steps
    `key_set`, `key_set_011`, `key_set_0141`), `tests/parity/improvements_versions.py` and
    `tests/core/test_key_versions.cpp`.
  - **MDATK's side** (`docs/specs/mdatk-mdbridge-version.md`): MDATK v0.0.4.1 drops `mdbridge_version` with a
    warning (`project: ignoring unknown key 'mdbridge_version'`), 0.1.4.1 keeps it as an unknown key with a
    warning; the note asks MDATK to read it as an entry about the file in each format (config.py
    `Project.from_dict`, projectfile.py `read`, workflows/supersede.py `WRITTEN_BY`) and says what its saves
    should do with it.

  *Tested:* `ProjectCompat.SavesAreStampedMdbridgeVersion` (an MDATK 0.1.1 file read without a warning and
  saved with `mdbridge_version` only, by `saveProject`, `editProjectWorkflow` and `writeParamsLog`; both
  entries are meta entries), `ProjectCompat.FileWriterAndVersions`, `ProjectCompat.MdatkLatestProjectsSurviveASave`,
  `ProjectDocument.EveryMdatkProjectRoundTripsByteForByte` (MDATK's files back byte for byte but for the stamp),
  `ProjectDocument.LaterMdatkCommentsAreKept` (with recovery copies, MDBridge's own file, a later MDBridge's
  file), `PythonText.ProjectFileCommentsNameMdbridge`, `Cleaning.RunsReusesAndForces` (the marker),
  `WindowTests::projectSummaryWrittenBy`. The parity data apply PRJ-16 to MDATK's saves on the test side
  (`tests/parity/improvements_stamp.py`, applied with TERM-02 by `improvements_terms.apply_mdatk()`, off inside
  `raw()` for the files MDATK writes as inputs; the version is CMakeLists.txt's, so a new MDBridge version
  regenerates the files that record it): every recorded project file and parameter log MDBridge must write
  has `mdbridge_version` (`project-file/golden/*`, `project-file/workflow/golden_*`, the `out` project files of
  the GUI cases the window saves, `gui/harness/open_save_default.mdatk.toml`, the command-line cases' written
  files, `project-model/from_dict_cases.json`'s new case `mdbridge_version is a meta key`; regenerated); MDATK's own files (`projects/`, `project-file/mdatk-0.1.1`,
  the `in` / `mdatk` files of the GUI cases) keep `mdatk_version`.

## Milestone 9 C1: cluster profiles, `cluster list / learn` and the Settings window (src/workflow/clusters.cpp, src/app/commands/cluster_commands.cpp, src/app/gui/settings; docs/specs/m9-plan.md 5.1, D9, D16)

MDATK 0.1.0's cluster profiles as MDATK 0.1.4.1 has them (m9-plan rows 10, 15-18, 29, 35, 69, 70, 79, 80), ported
from MDATK's own code (`mdatk/clusters.py`, `cli.py` `cmd_cluster_list` / `cmd_cluster_learn`,
`gui/clusterdialog.py`, `gui/rnado.py` `open_cluster_profiles`): the profile model and `<config>/mdatk/clusters.toml`
shared with MDATK (D9), the module lines per program family, run speeds learnt from pmemd.cuda `.out` files, the
OpenMM step's logs and NAMD's logs by engine, MDATK's wall-time arithmetic (5 minutes, 2 per minimisation, the
cushion, rounded up to 5 minutes, the median of the three nearest runs on the profile's GPU), the wall-time lines,
`mdbridge cluster list / learn`, and the *Cluster profiles…* window as the first page of a Settings window. The
job files and submit scripts that use them are wave C2's. MDATK 0.1.4.1's behaviour is recorded by
`tests/parity/make_cluster_cases.py` (step `clusters_0141`, `tests/data/mdatk-0.1.4.1/clusters`) and replayed byte
for byte (`ClusterRecord.*`, `ClusterCommands.MatchMdatk`): the speeds read from 31 logs, the profiles files MDATK
reads and writes, the estimates, queues, wall-time lines and module lines; where MDBridge departs (below) the
generator applies the departure. MDATK's tests of the profiles are ported as counterparts (`ClusterProfiles.*`,
`ClusterCommands.CliClusterLearnAndList`, `SettingsTests::*`; m9-test-audit.md).

- **CL-01: entries of the profiles file that MDATK does not know are kept (MDBridge's; MDATK 0.1.4.1 drops
  them).** MDATK reads a profile, a queue and a run speed into dataclasses and writes back only their fields,
  so a key written by hand (or by a later MDATK) was lost the next time either program saved the file, through
  `cluster learn` too. MDBridge keeps the other entries of the file, of each profile, queue and run speed, in
  their order after the known ones (`ProfilesFile::extra`, `Profile::extra`, ...); the Clusters page keeps a
  queue's entries with its row. A file without such entries is written exactly as MDATK writes it. Entries of
  `[[profile]]` without a name are left out, as MDATK leaves them out (no profile can be made of them). As
  project files keep unknown keys (MDATK 0.1.2's 086). *Tested:* `ClusterProfiles.Cl01EntriesMdatkDoesNotKnowAreKept`,
  `SettingsTests::entriesMdatkDoesNotKnowAreKept`, `ClusterRecord.ProfilesFilesReadAndWritten` (no entries
  kept for MDATK's files).
- **CL-02: on Windows the profiles are `%APPDATA%\MDBridge\clusters.toml`.** On Linux (and every POSIX system)
  the file is MDATK's, `$XDG_CONFIG_HOME/mdatk/clusters.toml` (else `~/.config/mdatk/clusters.toml`), as D9
  decided, beside the settings file both programs share. On Windows MDBridge's settings are in
  `%APPDATA%\MDBridge` (D16 of milestone 5) and so are its profiles; MDATK's Windows build keeps its file in
  `%USERPROFILE%\.config\mdatk`, so the two do not share profiles there, as they do not share the recent list.
  *Tested:* `ClusterProfiles.ProfilesAreKeptPerUserAndOutsideProjects`.
- **CL-03: the run logs are read without regular expressions; only regular files are read from a folder.**
  MDATK reads the logs with multi-line and dot-all regular expressions; MDBridge scans them by hand with the same
  meaning (each scanner names the pattern it follows), since `std::regex` has no portable multi-line mode and
  recurses per character over a log of megabytes. One difference: Python's `\s` also matches Unicode spaces,
  MDBridge's scanners ASCII white space only (no log writes others). A folder's entries that are no regular
  files (a FIFO named `x.out`, a broken link) are skipped: MDATK opened them, and a FIFO hung `cluster learn`.
  *Tested:* `ClusterRecord.RunLogs` (31 logs: pmemd.cuda with echoed inputs that mention `dt`, CR LF, latin-1,
  two runs in one file; OpenMM on CUDA, OpenCL, HIP and CPU, continued, every system; NAMD with and without its
  benchmark line, a minimisation, CPU only).
- **CL-04: folders are searched in name order.** MDATK's `out_files` walks a folder with `os.walk`, which lists
  a folder's subfolders in the file system's order (so the order of the run speeds, and which 400 a profile
  keeps, could differ between machines); MDBridge sorts them, as MDATK already sorts the files. The generator
  sorts them too. *Tested:* `ClusterProfiles.Cl04FoldersAreSearchedInNameOrder`, `ClusterCommands.MatchMdatk`.
- **CL-05: a profile without queues has the default queue.** MDATK's `queue_for` raised IndexError for a profile
  without queues (one made in code; the window refuses to save one and a file read gets the default queue);
  MDBridge uses the default queue (gpu, 48 h) there too. *Tested:* `ClusterProfiles.Cl05AProfileWithoutQueues`.
- **CL-06: `cluster list` and `cluster learn` stop on a profiles file that cannot be read.** MDATK 0.1.4.1 read
  such a file (not TOML, not UTF-8, `[profile]` for `[[profile]]`) as no profiles: `cluster list` said `no cluster
  profiles yet (<path>)` and `cluster learn` `no cluster profile 'Grace' (there are: none)`, which sent the user
  to make profiles they had. MDBridge says `error: cannot read the cluster profiles <path>: <reason>` and exits
  1, as the profiles window reports the file (MDATK 0.1.0's fix there). *Tested:* `ClusterCommands.MatchMdatk`
  (case `unreadable`).
- **CL-07: every engine is named in the run speeds the commands print; the texts name NAMD's logs.** MDATK
  0.1.4.1's `cluster list -v` and `cluster learn` mark an OpenMM run ` (OpenMM)` and no other engine, so an
  AMOEBA, generalized Born or NAMD run looked like a pmemd.cuda run; MDBridge writes each engine's label as the
  window does (` (OpenMM AMOEBA)`, ` (NAMD)`, ...). The help of `cluster learn` and the window's message after
  learning nothing say "pmemd.cuda, OpenMM and NAMD GPU runs (.out / .log)" (MDATK's said pmemd.cuda and
  OpenMM `.out` files, from before 0.1.4 read NAMD's logs). *Tested:* `ClusterCommands.MatchMdatk`.
- **CL-08: the Cluster profiles window is the Clusters page of a Settings window (owner decision D16).** RNAdo's
  menu has *Settings…* (Ctrl+,), a window with a list of pages (Clusters for now; the plan's Programs, Conda
  environments, User step folders, Running and Appearance follow, each one entry in `makePages()`), and keeps
  MDATK's *Cluster profiles…*, which opens the window on the Clusters page. The page has MDATK 0.1.4.1's
  content, tooltips (MDBridge where they named MDATK) and checks: the profiles with New (Grace's starting
  point), Duplicate and Delete; name, GPU, cushion, wall-time line, submit command; job header, modules and
  queues on tabs; the run speeds with *Learn from runs…* and *Remove*; Save refuses a profile without a name,
  names used twice and a profile without a queue, with the reason on the page; an unreadable file is reported,
  not shown, and kept as `clusters.toml.unreadable` when the page saves; the log gets `Cluster profiles saved:
  <names>`. Differences: Save and Close are the window's (they save every page with edits); closing RNAdo asks
  the Settings window before the question about the unsaved plan (MDATK asked after it, so a plan saved on the
  way out could still leave RNAdo open); a queue's limit must be a finite number above zero (MDATK took `inf`,
  which the file then read back as 48 h); the speeds table's columns fit their numbers. *Tested:*
  tests/gui/test_settings.cpp (`windowAndPages`, `rnadoOpensTheSettings`, MDATK's seven window tests, the kept
  entries, screenshots `settings-clusters-*.png`), `RnadoTests::layoutMenuAndShortcuts`.

## Planned (from the improvement register; add each entry here when it lands)

None: every FIX and ASK item of the improvement register (docs/IMPROVEMENTS.md) has landed
(SEL-16 and SEL-11 are kept and documented under "Selections").
