# NBfix19: the source of the Lennard-Jones pair values

The Amber build's *NBfix19* option (on by default, OL3 + CP only) changes three Lennard-Jones pairs of the
parm7 topology with ParmEd. This document records where the values come from. It follows MDATK 0.1.3's
`docs/NBFIX19.md` (docs/DIFFERENCES.md AM-06). `AmberTables.Nbfix19IsTheDocumentedSource`
(tests/workflow/test_amber.cpp) keeps the table below, the ParmEd lines MDBridge writes (the table
`kNbfix19Lines` of src/workflow/tables.inc, which tools/gen_workflow_tables.py makes from
`data/sources/nbfix/nbfix_pairs.tsv`) and the citations identical.

## The values

| Pair (Amber atom types) | Interaction | Rmin (Å) | ε (kcal/mol) | OL3 value replaced |
|---|---|---|---|---|
| `H` – `NB`, `NC` | –NH···N– (amino / imino H to acceptor N) | 2.1 | 0.63 | 2.424 Å, 0.0517 kcal/mol |
| `HO` – `OR` (bridging phosphate O) | –OH···bO– | 3.03 | 0.01 | none: OL3 gives 2′-OH hydrogens no Lennard-Jones term |
| `HO` – `OP` (non-bridging phosphate O) | –OH···nbO– | 2.73 | 0.01 | none, as above |

Rmin is the pre-combined pair distance and ε the pair depth, as ParmEd's `changeLJPair` takes them.

## Source

Mlýnský V., Kührová P., Bussi G., Otyepka M., Šponer J., Banáš P. "From gHBfix to NBfix: Reweighting-Driven
Refinement of Hydrogen-Bond Interactions in RNA Force Fields". *J. Chem. Theory Comput.* 2026, 22(17),
9154–9166. doi:[10.1021/acs.jctc.6c00924](https://doi.org/10.1021/acs.jctc.6c00924). CC-BY 4.0.

- **Supporting Information**, p. 2, "ParmEd input file for the NBfix19 modification of the OL3CP FF"
  (`parmed_NBfix19.in`; supplied by the project's owner and read on 2026-11-28, `data/sources/nbfix/README.md`):
  `addLJType @%NB,NC`, `changeLJPair @%NB,NC @%H 2.1 0.63`, `changeLJPair @%HO @%OP 2.73 0.01`,
  `changeLJPair @%HO @%OR 3.03 0.01`. These are the numbers of `data/sources/nbfix/nbfix_pairs.tsv`.
- **Main text**, section *Results and Discussion › Reweighting-Driven Reparameterization of gHBfix19 into NBfix
  Terms*, as MDATK 0.1.3's `docs/NBFIX19.md` quotes it (read verbatim in the PubMed Central copy,
  [PMC13564359](https://pmc.ncbi.nlm.nih.gov/articles/PMC13564359), on 2026-11-28):
  - "The best-performing parameters were found at R = 2.1 Å and ε = 0.63 kcal/mol, compared to the default
    OL3 values of R = 2.424 Å and ε = 0.0517 kcal/mol." The pair is that "between H atoms of amino or imino
    groups (AMBER atom type H) and N acceptors capable of forming H-bonds (AMBER atom types NB and NC ...)".
  - "R = 3.03 Å for the hydrogen/oxygen pair of –OH···bO– interaction" and "R = 2.73 Å for the
    hydrogen/oxygen pair of –OH···nbO– interaction", with "ε at a small but finite value of 0.01 kcal/mol".

So the lines are checked against the Supporting Information's ParmEd file itself, and the main text says the
same (MDATK 0.1.3 could check the main text only: its copy of the Supporting Information could not be read).

These values replace the gHBfix19 potential of Kührová P., Mlýnský V., Zgarbová M., Krepl M., Bussi G., Best
R. B., Otyepka M., Šponer J., Banáš P., *J. Chem. Theory Comput.* 2019, 15, 3288–3305,
doi:[10.1021/acs.jctc.8b00955](https://doi.org/10.1021/acs.jctc.8b00955) (correction: *J. Chem. Theory
Comput.* 2020, 16, 818–819). That paper is the origin of gHBfix19 (+1.0 kcal/mol for –NH···N–, −0.5 kcal/mol
for –OH···bO– and –OH···nbO–), but not of these numbers. The NBfix values in its Supporting Information
(Table S4: H…NB/NC 1.8740 Å / 0.0517 kcal/mol, NA/N2…NB/NC 3.5980 / 0.1700, HO…OR 2.2578 / 0.1304, HO…OP
2.0693 / 0.1449; read by the project's owner) are an earlier attempt and differ from these on every pair. The
2026 paper calls the direct mapping of the original gHBfix work "only a proof of concept" and obtains the
values above by reweighting scans over R and ε.

## How MDBridge applies them

- `addLJType @%NB,NC` first gives the acceptor nitrogens their own Lennard-Jones type, because NB / NC
  share theirs with other nitrogen types. The amino and imino hydrogens of A, C, G and U are type `H`, and
  the 2′-, 3′- and 5′-OH hydrogens are type `HO`. With *Separate HO and O2 Lennard-Jones types first* (on
  by default, docs/DIFFERENCES.md D9) `addLJType @%HO` comes first, so that the pairs do not also reach the
  atom types tleap merged with HO (water HW).
- The phosphate oxygens are `OR` / `OP` with *CP parameters: Retyped library* (the default), which writes
  the CP library and `frcmod.cp` (Steinbrecher, Latzer & Case, JCTC 2012). The table's lines name `@%O2` /
  `@%OS` (MDATK's spelling) and are written as `@%OP` / `@%OR`. With *Own frcmod file* they stay `@%O2` /
  `@%OS`; OS then also types the ribose O4′, and the build warns (docs/DIFFERENCES.md AM-03).
- L-RNA: the bridging oxygens of the L-RNA library have their own type (`LD` by default), so
  `changeLJPair @%HO @%LD 3.03 0.01` is added. The base types are shared with D-RNA.
- 0BPh (`H5` / `H4` – bridging O) is a separate modification (Mlýnský et al., JCTC 2023, 19, 8423–8433) and
  is not part of this table.

## Citations

The resource `nbfix19` cites Mlýnský et al. 2026 first and Kührová et al. 2019 second (MDATK 0.1.3's order;
before, MDBridge cited 2019 then 2026, docs/DIFFERENCES.md AM-02, and MDATK up to 0.1.2 the 2019 paper alone).
Every NBfix19 build script's *Please cite* block and the project's citation list follow that order. The
ParmEd input's comment gives the 2026 paper's full reference, and the option's help names both papers.

## History

- MDATK 0.0.2b: the three pairs and `addLJType @%NB,NC` were added with the values above. Their comment
  pointed to "Mlynsky V., Kuehrova P., Bussi G., Otyepka M., Sponer J., and Banas P., 2026", but the
  citation list named only Kührová et al. 2019.
- MDBridge milestone 7: the citations name the 2026 paper too (AM-02); `data/sources/nbfix` records the
  Supporting Information's ParmEd file.
- MDATK 0.1.3 / MDBridge milestone 8 (AM-06): the values are unchanged; the 2026 paper is cited first, the
  ParmEd comment gives its full reference, and this document records the source.
