# Milestone 9: provenance of the AMOEBA14 water lines (review point 5.4.3)

Wave A1 of `docs/specs/m9-plan.md`, 2026-12-08. What MDATK 0.1.4.1's OpenMM helper embeds for AMOEBA14
water, where it comes from, under which licence, and what the owner has to check against the paper before
wave E4 ports it. Nothing here judges Laury et al.'s Table 1: that needs the paper, which this check did
not read.

## 1. The embedded lines

`mdatk/workflows/scripts/openmm_md.py` (f346738), lines 1763-1787: `WATER14_PRM`, 19 parameter lines in
Tinker's format (2 `atom`, 2 `vdw`, `bond`, `angle`, `ureybrad`, 2 `multipole` records of five lines each, 2
`polarize`; m9-plan 5.4.3 says 18). The helper reads them with `tinker_water` and converts them with
`water_parameters` (the conversion OpenMM applied to amoeba2018.xml's AMOEBA03 water) when *Water model* is
AMOEBA14; it changes only the water's own parameters and keeps amoeba2018's global settings.

## 2. Source: Tinker's `params/water14.prm`

Fetched 2026-12-08 from `github.com/TinkerTools/tinker`, branches `release` and `master` (identical,
4373 bytes, SHA-256 `434809e08230b13e64a4b03a536baaa9347427d8c2adb4a2e8775b97669c7e56`; the commit could
not be read, the GitHub API refused the request). Findings:

- **The 19 lines are Tinker's, byte for byte**: each embedded line occurs verbatim in water14.prm, and the
  file has no other water parameters.
- **The global settings equal amoebabio18's.** Every keyword line before the atom types (bond and angle
  anharmonicity, `opbendtype`, `torsionunit`, `vdwtype BUFFERED-14-7`, `radiusrule CUBIC-MEAN`, `radiustype
  R-MIN`, `radiussize DIAMETER`, `epsilonrule HHG`, `polarization MUTUAL`, every 1-n scale factor) is the
  same in water14.prm and in `params/amoebabio18.prm` (same branch, SHA-256
  `bd7a0d78eac90b63157378e37df7221a719dfe769c9d64098688eec301925a12`), apart from the `forcefield` name and
  the literature lines. So the helper's assumption (only the water's own lines change) holds for the files;
  whether OpenMM's amoeba2018.xml encodes those settings as amoebabio18 states them is for E4's run test
  (MDATK's checks the AMOEBA03 conversion against amoeba2018.xml).
- **The file's own reference** is "parameters determined by Marie Laury and Lee-Ping Wang, August 2014, using
  the ForceBalance parameter optimization package"; it names no paper. The helper and MDATK cite Laury, Wang,
  Pande, Head-Gordon and Ponder, J. Phys. Chem. B 2015, 119, 9423.
- **The masses differ from amoebabio18's water** (O 15.995 in water14.prm, 15.999 in amoebabio18.prm; H
  1.008 in both); the helper sets water14's masses.
- **MDATK's test is a transcription check.** `tests/test_openmm_amoeba.py:582-597` (`LAURY_TABLE_1`) holds
  numbers equal to the prm's, including the oxygen's reduction factor 0.0, which water14.prm writes as an
  absent field; its comment says they are Table 1 as the step's owner read it. It confirms that the helper
  reads its text as intended, not that the text is the paper's.

## 3. Licence

Tinker's licence (`LICENSE.pdf` in the same repository, "Version 26.2 April 2026", SHA-256
`e9522e0fa3aa8d6431fa0c9479e7c9bad3b4278b3e03932734f567a219c9dce6`) grants "a non-exclusive,
non-sublicensable, non-transferable, revocable, non-commercial license to use the object and source code
versions of the software known as “Tinker Software” (the "Software"), for internal academic purposes
only" (section 1);
the licensee "may not sublicense the use of the Software, or make it available to third parties, without
the prior written consent of at least one TCDC-Member" (section 2) and agrees "not to disclose the Software
to any third party" (section 6); commercial use needs a commercial licence (section 9). It covers "the source
codes and executables comprising the three Tinker codes"; it does not say whether the parameter files in
`params/` are part of the Software.

So the lines cannot be assumed redistributable: neither in MDATK's GPL helper (the same owner) nor in
MDBridge, which has no licence chosen yet and whose bundled dependencies must allow proprietary use
(`LICENSING.md`). This is not a legal opinion; it is why the plan's fallback applies until the owner decides.

## 4. Options for wave E4 (owner decision, with D11)

1. **Numbers from the paper (the plan's fallback).** `data/sources/forcefields/amoeba14_water.tsv` with the
   published values (facts) and their provenance (paper, table, row; the units and conventions in section 5
   settled), as `data/sources/mg` holds the Mg²⁺ sets; MDBridge's helper text gets its `WATER14_PRM` block
   generated from the extract, and a test keeps the helper's text equal to the extract. Needs the paper's
   values to agree with the prm's once the conventions are applied (section 5); where they do not, the
   owner chooses which to use.
2. **Written consent** from a TCDC member to redistribute water14.prm's lines (would also cover MDATK).
3. **No bundled lines**: the helper reads `water14.prm` from the user's Tinker installation (a setting), and
   AMOEBA14 is unavailable without it. Safe, but users without Tinker lose the option.

Recommendation: 1, falling back to 3 if the paper and the prm disagree in a way the owner cannot settle.
OpenMM's own amoeba2018.xml (MIT) is converted from Tinker's amoebabio18.prm by OpenMM; that is OpenMM's
arrangement with Tinker's authors and does not extend to water14.prm.

## 5. What the owner checks against Laury et al. 2015, Table 1

The owner holds the paper (D11). Read with these questions; each answer either confirms the prm's number
as the paper's or names the conversion:

1. **Quadrupoles**: does the table list the values Tinker's prm holds (three times those the energy uses,
   traceless) or the energy's values (the prm's / 3)? In which units (e·bohr², e·Å²)?
2. **Dipoles and the local frames**: units (e·bohr?), and the frames: bisector on O (`multipole 1 -2 -2`),
   z-then-x on H (`multipole 2 1 2`).
3. **R0**: is the table's R0 the R-min diameter (water14.prm: 3.5791 Å for O, 2.1176 Å for H, `radiussize
   DIAMETER`) or a radius? epsilon in kcal/mol (0.1512, 0.0105)?
4. **H van der Waals reduction**: 0.8028 (water14.prm) against AMOEBA03's 0.91; is it in the table?
5. **Angle**: k = 48.98 in kcal/mol/rad² with Tinker's `angleunit` (π/180)², θ0 = 107.91°; and the
   anharmonic angle terms (cubic ... sextic): does the paper use amoebabio18's?
6. **Bond**: k = 556.82 kcal/mol/Å², r0 = 0.9565 Å; the cubic / quartic bond terms as amoebabio18's?
7. **Urey-Bradley**: k = **-8.62** kcal/mol/Å² (negative) at 1.5467 Å: is the sign the paper's?
8. **Polarisabilities and damping**: 0.920 / 0.539 Å³, Thole 0.39 for both.
9. **Masses**: O 15.995 (water14.prm) against 15.999 (amoebabio18): the paper's, or the file's choice?
10. **Version**: is Table 1 the parameter set of water14.prm (August 2014), or was it revised for the
    publication?
