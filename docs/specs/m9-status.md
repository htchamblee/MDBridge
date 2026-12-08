# Milestone 9 status

The packages of `docs/specs/m9-plan.md` section 5.1 as they land (owner decisions D1 ... D12 of section 6
decided 2026-12-08 as recommended).

## A1 Reference, audit and specs (2026-12-08)

- **MDATK 0.1.4.1 pinned as the second reference** (D2): `tests/parity/regenerate_all.py --mdatk-0141`
  (`MDATK_0141_COMMIT` f3467382935056cc611578e021259cb1ef15ea6e, tag `v0.1.4.1`). Every step names its
  reference (`Step.reference`: 0.0.4.1, 0.1.1 or 0.1.4.1; `--list` shows it); a step whose reference is not
  given is skipped and its files are not compared, and a checkout of another version is refused for every
  reference (`mdatk.__version__`). CLAUDE.md's "Check later MDATK first" says so. CI's regenerate job checks
  0.1.4.1 out beside v0.0.4.1 and 0.1.1 (`mdatk-0141`).
- **Environment.** 0.1.4.1 needs what v0.0.4.1 needs (MDAnalysis >= 2.4, numpy >= 1.25, scipy >= 1.8,
  matplotlib >= 3.6), so `tests/parity/requirements-regenerate.txt` serves both and no new interpreter
  option was added. Checked in a fresh Python 3.13.18 venv from that file: MDAnalysis 2.11.0, numpy 2.5.5,
  scipy 1.18.1, matplotlib 3.11.2, pytest 9.1.1 (the rest as pinned); 0.1.4.1's whole suite there: 2022
  passed, 108 skipped (OpenMM, GTK, AmberTools), 29 errors (GUI fixtures without `gi`), none failed. CI
  gets it the way it gets v0.0.4.1's: the regenerate job's venv, plus the third checkout.
- **`--mdatk-latest` (0.1.1) not folded**: neither of its steps gives the same bytes on 0.1.4.1.
  `mdatk_latest` records files 0.1.1 writes (`mdatk_version = "0.1.1"`; 0.1.4.1 also writes other comments,
  `restart = "new"` / `"continue"` for the default stages and the cluster options' texts), the round-trip
  fixture of "a later MDATK's file" (D9 of milestone 5); a 0.1.4.1 file would be a further fixture (with
  D3, A2). `edit_model`: renames, references and descriptions are identical, but 0.1.4.1's
  `Project.problems()` also lists 0.1.2's finite / positive checks of the analysis cutoffs and radii
  (MDATK-BUG-012) in 18 validate cases, which the 0.1.1 record and MDBridge's edit model do not (MDBridge
  reports them from `validate()`, PRJ-01); moving the step would change the expected data, a behaviour
  change for A2 to decide, not a fold. (Running it on 0.1.4.1 also needs `improvements_terms`'s
  `_from_plain` wrapper to pass 0.1.4's extra `unknown` argument through.) So CI keeps three checkouts.
- **Drift report**: `docs/specs/m9-drift.md`, from `tests/data/mdatk-0.1.4.1/workflow_drift.json`
  (`tests/parity/make_drift_cases.py`, step `drift_0141`).
- **Section 2.2's audit rows** P11 (lacks), P16, P20, P21 (partly) checked; counts has 3, partly 12,
  lacks 12.
- **Test audit**: `docs/specs/m9-test-audit.md`, 1314 functions of 0.1.4.1 that v0.0.4.1 lacks (none
  confirmed yet: counterparts are planned or named from MDBridge's records).
- **Provenance check of 5.4.3**: `docs/specs/m9-amoeba14-provenance.md`; for the owner: section 4's choice
  and section 5's questions on Table 1.
