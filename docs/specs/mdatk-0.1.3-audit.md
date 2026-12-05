# MDATK 0.1.3 against MDBridge (milestone 8)

MDATK 0.1.3 (upstream e72c59e, 2026-11-28: "structure-builder geometry (MDATK-BUG-107 to 115) and the NBfix19
source") against MDBridge at 8cad6e2. The baseline is MDATK 0.1.2 (2d93338), whose fixes were audited before
(task #7). The diff `2d93338..e72c59e` also holds the two macOS commits e9bbda4 / 631f613 (the macOS build,
`frozen.py`'s `DYLD_*`, the classifier, `packaging/macos`, the release job): left out (owner rule "Nothing is on
macOS"). MDATK's code is the same owner's and may be ported; nothing here wraps MDAnalysis.

Measurements: `scratchpad/m013-tools/measure.py` (numpy only, written for this audit: steps, links, contacts
with hydrogens, H-bonds, pucker, chi; contact classes and limits of MDATK's `CONTACT_REPORT`: heavy 3.0, N/O
2.6, H-H 2.0, polar H to N/O 1.6, other H-heavy 1.9 Å, 1-2 / 1-3 pairs left out, 1-4 pairs heavy atoms
below 2.4 Å), on builds of the same sequences by MDBridge (`mdbridge build helix`, 8cad6e2) and MDATK 0.1.3
(`builder.build_helix`), hydrogens included. Crystal statistics: MDATK's `tools/derive_arna_unit.py`, rerun
here on the 13 entries (CC0; `tools/arna_unit.json` reproduced exactly; 9EN6 has no PDB-format header, so its
`C 2 2 21` symmetry operators were written from the mmCIF cell), and the same measures run on its 95 steps
(`crystal_wc.py`); for the Hoogsteen kinds MDBridge's own tables (CH-18 / CH-20, `src/chem/triplex_tables.inc`)
and MDATK 0.1.3's `_EXPERIMENT`.

## Summary

| Item | 0.1.3 change | MDBridge | Action |
|---|---|---|---|
| 115 | Watson-Crick A-RNA from a crystal-derived repeat unit (13 RNA duplexes at 0.95-1.2 Å): twist 33.25°, rise 2.655 Å, C2'(i)...C6/C8(i+1) 3.79 / 3.91 Å, H2'...H6/H8 2.18 / 2.33 Å, no close contacts; G·U wobble refitted (-11.8° / 8.7°); `REMARK 951 CRYSTAL A-RNA MONOMER`; every RNA helix, chimera segment and mutation template changes | lacks it: the Arnott fibre monomer (32.7° / 2.81 Å), H2'...H6/H8 1.57-1.70 Å, 22 close contacts with hydrogens in a 12-bp duplex | **owner decision** (measured below: 0.1.3 better on most measures by 2-4 SD, MDBridge better on three by up to 0.7 SD; not ported) |
| 107 | Hoogsteen duplex and pyrimidine-motif triplex from RNA triple-helix crystals (3P22, 4PLX, 6SVS, 7JNH; 67 levels, 47 steps), fits stored | has it differently: CH-18 / D19 / CH-20 (the same four entries, sites counted once: 61 + 5 triples, 53 steps, 24 independent; restrained reference fits; every step within the experimental extremes) | keep MDBridge's (measured below: mixed; MDBridge closer on rise, stacking, link angles; 0.1.3 closer on twist) |
| 109 | reference-helix fits score contacts over 12 levels instead of 3 | has it (CH-18, all fits, hh too) | none |
| 110 | strand closure smooth and solved to convergence, builds within 0.001 Å on every kernel | has it differently (CH-16 continuation, CH-17 continuous torsion term, D19 second solve: 0.0002 Å / 0.0014 Å over kernels and 1e-8 starts) | none; MDBridge's closure is slower (10-mer 75 s against 5-6 s) |
| 108 | RNA `reverse-wc`, `reverse-hoogsteen` and the purine-motif triplex refused: library, CLI (exit 1, nothing written), planner step, greyed out in the window | has it (CH-18, TW-07, MO-03; CLI checked: exit 1, no file) | none |
| 112 | `hh` A·A only | has it (CH-19) | none |
| 113 | Hoogsteen duplex / triplex refuse a pyrimidine on strand 1, naming positions | has it (CH-19) | none |
| 111a | warning: base pairs without a base-base H-bond (N/O pair within 3.5 Å), closest distance in brackets | has it (CH-18, every build with a partner), without the distances | none (wording MDBridge's own) |
| 111b | warning: link angles more than 5° off C3'-O3'-P 119.7° / O3'-P-O5' 104.0°, every build | had it for the rebuilt helices only (D19: outside 115-124° / 99-108°) | **ported**: CH-25, Watson-Crick and single strands too |
| 114a | C+ of G·C+ Hoogsteen pairs and C+·G-C triples written as the CCD's CH (D, with hydrogens; plain C without hydrogens and in L builds) | has it, better by owner decision (CH-21: CH with and without hydrogens, L plain C) | none |
| 114b | PDB tools, topology check, preparation read CH (`parse_residue_name`, `topcheck`, `namd_mdff`) | has it (CH-22); no topcheck / NAMD steps in MDBridge | none |
| 114c | `convert_names` notes CH kept; amber scheme warns (no CH unit in AmberTools); warns for L-named CH | lacked the amber warning; L CH takes 0C's names (CH-22) | **ported** (amber warning): CH-24 |
| 114d | `prep_pdb` keeps CH and warns | lacked the warning (kept CH) | **ported**: WG-25 i / CH-24 |
| 114e | amber-build `_check_protonated` (input file or the planned helix's `protonated_c`) | lacked it | **ported**: CH-24 (fix text asks for a library: MDBridge writes CH also without hydrogens) |
| 114f | structure-builder port data `protonated_c`; `builder.protonated_cytosines` | lacked it | **ported**: CH-24 (`chem::protonatedCytidines`, Lua `mdb.chem.protonated_cytidines`) |
| cit-1 | `citations.helix_resources` / `chimera_resources`: CLI, window and planner step choose a helix's sources in one place | lacked it: three copies, the planner step's without the triple helices | **ported**: CH-23 (`core::citations::helixResources`, Lua `mdb.citations.helix_resources`); the planner step now cites `pdb-triplexes` |
| cit-2 | resource `rna-triplex-crystal` (3P22, 4PLX, 6SVS, 7JNH primary citations) | has it as `pdb-triplexes` (same four keys, D19) | none (id kept: step logs hold it) |
| cit-3 | resource `arna-crystal` (13 primary citations of the A-RNA unit) | lacks it | follows 115 (cite only what is used) |
| nb-1 | NBfix19 cites Mlýnský et al. 2026 first, Kührová et al. 2019 second; new resource note | cited both, 2019 first (AM-02) | **ported**: AM-06 |
| nb-2 | ParmEd comment gives the 2026 paper's full reference | 0.0.4.1's comment | **ported**: AM-06 (tables.inc, `nbfix19_header`) |
| nb-3 | option help names both papers and docs/NBFIX19.md | 0.0.4.1's help | **ported**: AM-06 |
| nb-4 | `docs/NBFIX19.md` (values, quoted sentences, masks, provenance; SI unread) and `tests/test_nbfix19.py` | lacked the document (provenance in data/sources/nbfix/README.md, SI read) | **ported**: docs/NBFIX19.md with MDBridge's SI check; `AmberTables.Nbfix19IsTheDocumentedSource` |
| doc-1 | `modelcheck.py` docstring and README on H2'...H6/H8 of the Arnott helix | no model-check module | none |
| doc-2 | `namd.py` D_IMPROPERS comment (values unchanged) | no NAMD steps | none |
| doc-3 | README "What's new", builder window and planner texts on the crystal unit and refusals | refusal texts have it (CH-18 / CH-19, TW-07); unit texts follow 115 | none |
| ex-1 | `examples/namd_mdff` rebuilt with the new unit (map, model, prepared files) | no NAMD example | none |
| tools-1 | `tools/derive_arna_unit.py`, `tools/arna_unit.json` | lacks them | follows 115 (port with the unit: the inputs as data/sources extracts, as tools/extract_pdb_triplexes.py does for the triplexes) |
| tools-2 | `tools/derive_hoogsteen_geometry.py` | has its own (tools/select_pdb_triplexes.py, extract_pdb_triplexes.py, gen_chem_tables.py `triplex_tables`) | none |
| tests | test_bugreport_builder_{rules,geometry,hydrogens}.py, test_nbfix19.py, test_citations.py additions, golden / test_builder / test_chimera / test_modelcheck updates | rules and geometry covered by `BuilderGeometry.*` (CH-18 ... CH-22) and the new tests below; chimera / modelcheck absent | the new MDBridge tests: `AmberTables.Nbfix19IsTheDocumentedSource`, `Citations.HelixResources`, `BuilderGeometry.ProtonatedCytidinesAreReportedForAmber`, `BuilderGeometry.StrainedLinkAnglesOfEveryBuild`, `PrepPdb.ProtonatedCytidinesAreKeptAndReported`, `AmberMdatkTests.AmberBuildChecksProtonatedCytidines` |
| ver | version 0.1.3 | n/a | none |
| mac | e9bbda4 / 631f613: macOS build | n/a (owner rule) | none |

## 115: the Watson-Crick A-RNA unit, measured

Builds: GGACUAGCUCAG and GCGCAAUUGCGC duplexes, a G·U wobble duplex (GGUAGCUACC / GGUAGCUACU) and a single strand,
hydrogens included; MDBridge's duplex equals MDATK 0.1.2's (Arnott) but for the CHD-01 names. Crystal: the 95
steps (190 nucleotides, 76 pairs) of MDATK's set. The step measures (twist and rise of the rigid fit of C1' and
the common ring atoms of the two levels, base-plane separations) are matched to the crystal's step types (each
crystal step compared with the same dinucleotide built by each tool).

| Measure | Crystal (mean ± SD) | MDBridge (Arnott) | MDATK 0.1.3 | Closer |
|---|---|---|---|---|
| C2'(i)...C6(i+1) | 3.797 ± 0.115 Å | 3.47 (-2.8 SD) | 3.79 (-0.1) | 0.1.3 |
| C2'(i)...C8(i+1) | 3.901 ± 0.186 Å | 3.60 (-1.6) | 3.91 (0.0) | 0.1.3 |
| H2'(i)...H6(i+1) | 2.234 ± 0.147 Å | 1.58 (-4.4) | 2.18 (-0.4) | 0.1.3 |
| H2'(i)...H8(i+1) | 2.303 ± 0.227 Å | 1.69 (-2.7) | 2.34 (+0.1) | 0.1.3 |
| helix screw (fit of the 95 steps) | 33.25° / 2.655 Å | 32.7° / 2.81 Å | 33.25° / 2.655 Å | 0.1.3 |
| step twist, matched | 31.48 ± 5.07° | 31.53 (+0.01 SD), rms per step 1.82° | 31.87 (+0.08), rms 1.74° | equal (mean: MDBridge; per step: 0.1.3) |
| step rise, matched | 2.859 ± 0.417 Å | 2.828 (-0.07 SD), rms per step 0.45 Å | 2.762 (-0.23), rms 0.23 Å | mixed (mean: MDBridge; per step: 0.1.3) |
| base-plane separation of the pair levels, matched | 3.302 ± 0.056 Å | 3.452 (+2.7 SD) | 3.274 (-0.5) | 0.1.3 |
| stacking along a strand, matched | 3.456 ± 0.073 Å | 3.212 (-3.3) | 3.481 (+0.3) | 0.1.3 |
| O3'-P | 1.601 ± 0.013 Å | 1.593 (-0.6) | 1.602 (+0.1) | 0.1.3 |
| C3'-O3'-P | 120.2 ± 0.9° | 119.4 (-0.9) | 120.2 (0.0) | 0.1.3 |
| O3'-P-O5' | 104.6 ± 1.5° | 102.0 (-1.8) | 104.6 (0.0) | 0.1.3 |
| chi | -161.9 ± 3.9° | -165.8 (-1.0) | -159.9 (+0.5) | 0.1.3 |
| pucker phase | 12.0 ± 3.0° | 13.6 (+0.5) | 13.1 (+0.4) | equal |
| pucker amplitude | 43.5 ± 2.2° | 38.3 (-2.4) | 44.3 (+0.4) | 0.1.3 |
| C1'-C1' | 10.60 ± 0.12 Å | 10.86 (+2.1) | 10.63 (+0.2) | 0.1.3 |
| base-pair plane angle (propeller and buckle) | 13.7 ± 4.1° | 13.7 (0.0) | 16.1 (+0.6) | **MDBridge** |
| A N1-U N3 | 2.847 ± 0.042 Å | 2.954 (+2.5) | 2.891 (+1.0) | 0.1.3 |
| A N6-U O4 | 2.959 ± 0.057 Å | 2.833 (-2.2) | 2.991 (+0.6) | 0.1.3 |
| G N1-C N3 | 2.891 ± 0.048 Å | 2.909 (+0.4) | 2.840 (-1.1) | **MDBridge** |
| G N2-C O2 | 2.823 ± 0.096 Å | 3.078 (+2.7) | 2.833 (+0.1) | 0.1.3 |
| G O6-C N4 | 2.901 ± 0.073 Å | 2.724 (-2.4) | 2.873 (-0.4) | 0.1.3 |
| close contacts with hydrogens, 12-bp duplex | none expected | 22 (H2'...H6 1.57 Å at every pyrimidine step) | 0 | 0.1.3 |
| single strand of 12 | | 11 | 0 | 0.1.3 |
| G·U wobble duplex of 10 | | 20 (worst H2'(B9)...H6(B10) 1.40 Å) | 2 (U B10: its own O5'...C6 2.87 Å, O5'...H6 1.84 Å) | 0.1.3 |
| bonds, angles (regularised to the crystal means) | | Arnott's | within 0.08 Å of the mean positions | 0.1.3 |

Verdict: 0.1.3's unit is closer to the crystals on 21 of the 26 rows, most by 2-4 SD (two are equal), and removes every close contact
with hydrogens; MDBridge's Arnott unit is closer on two (G N1-C N3: +0.4 against -1.1 SD; the pair plane angle:
0.0 against +0.6 SD) and on the mean step rise (-0.07 against -0.23 SD, while 0.1.3 agrees better step by step).
Under the standing rule (mixed: do not change the geometry) the unit was **not ported**.

**Owner decision needed (recommendation: port 0.1.3's unit).** Every difference in MDBridge's favour is within
1.1 SD of the crystals for both units; the Arnott unit is 2-4 SD off on the sugar-base contacts, the C1'-C1'
distance, the sugar amplitude, three of five Watson-Crick H-bonds and the stacking, and its H2'...H6/H8 contacts
(1.57-1.70 Å, 1.40 Å in a wobble) are real clashes. What porting means: the unit (`TWIST`, `RISE`,
`_WC_BASE_TURN`, `_WC_BASE_SHIFT`, `_WC_BACKBONE`) and the wobble turns into src/chem/helix_tables.inc,
derived reproducibly (MDATK's `tools/derive_arna_unit.py` reading extracts of the 95 steps under
`data/sources/pdb` with their provenance, CC0, as for the triple helices), the `arna-crystal` citations
(13 primary citations, `helix_resources`), REMARK 951 and the texts; every Watson-Crick helix, mutation
template (CH-09), and their expected data change (improvements_chem.py patching MDATK 0.0.4.1's monomer on the
test side); the 4JRD-based kinds keep the Arnott base tables (0.1.3 does the same). The G·U wobble of 0.1.3
leaves U's C6 2.87 Å from its own O5' at a 3' end (below the 3.0 Å report limit used here; above MDATK's model
check), which a port should check.

## 107 / 109 / 110: the Hoogsteen duplex and the triplex, measured

Builds with hydrogens: A12 (uniform), AAGAGAAGGA and GAGGAGAGGAAG (mixed), as Hoogsteen duplex (`hoogsteen`)
and pyrimidine-motif triplex (`th`). Experiment: MDBridge's tables (sites counted once) / MDATK 0.1.3's
`_EXPERIMENT`: Hoogsteen 30.48° / 3.007 Å, stacking 3.270 Å (MDATK: 30.70 ± 3.02°, 2.94 ± 0.25 Å, 3.28 Å);
triplex 30.40° / 3.021 Å, 3.263 Å (MDATK: 30.65 ± 1.91°, 3.03 ± 0.19 Å, 3.27 Å); links C3'-O3'-P 119.7 ± 1.1°,
O3'-P-O5' 103.1 ± 1.1°.

| Build | Twist (MDBridge / 0.1.3) | Rise | Level stacking | C3'-O3'-P range | O3'-P-O5' mean | Close contacts | Time |
|---|---|---|---|---|---|---|---|
| hoogsteen A12 | 31.9 / 29.8° | 3.02 / 3.17 Å | 3.31 / 3.35 Å | 117.9-121.9 / 119.9-121.3° | 103.7 / 104.3° | 0 / 0 | 0.3 s / 0.3 s |
| hoogsteen AAGAGAAGGA | 32.3 / 30.3° | 2.98 / 3.25 Å | 3.33 / 3.42 Å | 119.4-120.5 / 119.4-122.7° | 104.2 / 104.5° | 0 / 0 | 77 s / 4.9 s |
| hoogsteen GAGGAGAGGAAG | 32.5 / 30.3° | 2.95 / 3.31 Å | 3.32 / 3.44 Å | 119.6-120.6 / 119.4-122.8° | 104.2 / 104.6° | 0 / 0 | 62 s / 5.8 s |
| triplex A12 | 31.4 / 31.0° | 3.05 / 3.27 Å | 3.30 / 3.35 Å | 117.1-121.4 / 119.9-121.1° | 103.6 / 104.4° | 0 / 0 | 0.4 s / 0.1 s |
| triplex AAGAGAAGGA | 31.6 / 31.0° | 3.06 / 3.35 Å | 3.32 / 3.44 Å | 119.6-120.6 / 119.5-123.0° | 104.2 / 104.8° | 0 / 0 | 75 s / 4.3 s |
| triplex GAGGAGAGGAAG | 31.7 / 31.3° | 3.03 / 3.34 Å | 3.32 / 3.45 Å | 119.6-120.6 / 118.8-123.3° | 104.1 / 104.9° | 0 / 0 | 163 s / 6.1 s |

Both are stacked and free of close contacts, with every base-base H-bond (closest N/O pairs 2.79-3.01 Å
MDBridge, 2.84-2.89 Å 0.1.3). 0.1.3 is closer on twist (by about 1-2°); MDBridge is closer on rise (within
0.06 Å of the crystal means, 0.1.3 0.15-0.35 Å above them, up to 1.7 SD), on the base-plane stacking (within
0.06 Å, 0.1.3 0.08-0.18 Å above) and on the link angles (narrower in the mixed builds, O3'-P-O5' nearer 103.1°).
Mixed, so MDBridge's geometry stays (no owner decision needed: MDBridge's is the better on the measures that
fix the stacking, and its twist stays within the experimental step spread). The cost: MDBridge's mixed builds
take 60-165 s against 4-6 s.

## Ported (phase 2)

- **AM-06** NBfix19: `nbfix19` cites mlynsky2026 then kuhrova2019 with 0.1.3's note; the ParmEd comment
  (`tools/gen_workflow_tables.py` `nbfix19_header`, DOCUMENTED); the option's help; docs/NBFIX19.md; the test.
- **CH-23** `core::citations::helixResources` for the CLI, the window and the planner step (the step now cites
  `pdb-triplexes` for the Hoogsteen kinds).
- **CH-24** the Amber path reports CH: `convertNames` (amber scheme) and `build helix --scheme amber`, `pdb prep`
  (WG-25 i), the amber-build check with the structure builder's `protonated_c`.
- **CH-25** the strained-link warning for Watson-Crick helices and single strands.

Not ported: 115 (owner decision above) and with it `arna-crystal`, `tools/derive_arna_unit.py`, the wobble
turns and the unit texts; 0.1.3's Hoogsteen / triplex fits (MDBridge's are kept); chimera, DNA, model check
and NAMD parts (MDBridge has none of them yet).
