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
