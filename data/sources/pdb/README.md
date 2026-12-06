# PDB entries

| File | Origin | Retrieved | Licence |
|---|---|---|---|
| `4jrd_atoms.tsv` | the ATOM records of `_atom_site` (both RNA strands; waters and ammonium ions left out) of https://files.wwpdb.org/pub/pdb/data/structures/divided/mmCIF/jr/4jrd.cif.gz (Last-Modified 2025-09-25 17:17:49 GMT; latest revision 2024-02-28), as the file writes them | 2026-11-26 | CC0 1.0 (wwPDB data usage policy, https://www.wwpdb.org/about/usage-policies; attribution as a courtesy) |
| `4jrd_entry.tsv` | the entry's id, title, method, resolution, deposition date, latest revision and primary citation | 2026-11-26 | CC0 1.0 |
| `1rna_atoms.tsv` | the ATOM records of `_atom_site` (both RNA strands; the waters left out) of https://files.wwpdb.org/pub/pdb/data/structures/divided/mmCIF/rn/1rna.cif.gz (Last-Modified 2025-09-25 17:38:21 GMT; latest revision 2024-02-14), the fields of `4jrd_atoms.tsv`, as the file writes them | 2026-11-30 | CC0 1.0 |
| `1rna_entry.tsv` | the entry's id, title, method, resolution, deposition date, latest revision and primary citation | 2026-11-30 | CC0 1.0 |
| `triplex_levels.tsv` | the stacked U·A-U and C+·G-C base triples of the four RNA triple helices below (entry, level, triple, purine / Watson-Crick / Hoogsteen residue as author chain and number), chosen as below | 2026-11-27 | facts (a list of residues) |
| `{3p22,4plx,6svs,7jnh}_triplex_atoms.tsv` | the ATOM records of `_atom_site` of the residues of those triples (the fields of `4jrd_atoms.tsv`, as the files write them) of https://files.wwpdb.org/pub/pdb/data/structures/divided/mmCIF/{p2,pl,sv,jn}/{id}.cif.gz | 2026-11-27 | CC0 1.0 |
| `{3p22,4plx,6svs,7jnh}_entry.tsv` | each entry's id, title, method, resolution, deposition date, latest revision and primary citation | 2026-11-27 | CC0 1.0 |
| `{1qcu,2v7r,2vuq,3gvn,3nj6,434d,5ay3,5da6,6xur,7qua,8pfq,9en6,9ydi}_arna_atoms.tsv` | the `_atom_site` records (ATOM and HETATM) of model 1 without hydrogens of every residue whose first such record is A, C, G or U (author names, alternate locations kept) of https://files.wwpdb.org/pub/pdb/data/structures/divided/mmCIF/{qc,v7,vu,gv,nj,34,ay,da,xu,qu,pf,en,yd}/{id}.cif.gz, as the files write them | 2026-12-05 | CC0 1.0 |
| `{1qcu,...,9ydi}_entry.tsv` | each entry's id, title, method, resolution, deposition date, latest revision, primary citation, cell and space group | 2026-12-05 | CC0 1.0 |
| `arna_symmetry.tsv` | the Cartesian symmetry operators (REMARK 290 SMTRY) of the PDB-format files https://files.wwpdb.org/pub/pdb/data/structures/divided/pdb/{..}/pdb{id}.ent.gz of the same entries as they write them; 9EN6, which has no PDB-format file: the eight general positions of its space group C 2 2 21 (International Tables for Crystallography Vol. A, No. 20) on its cell, in the same format | 2026-12-05 | CC0 1.0 (the operators of 9EN6: facts) |

PDB 4JRD: crystal structure of the parallel double-stranded helix of poly(A) RNA, X-ray, 1.00 A;
Safaee, N., Noronha, A.M., Rodionov, D., Kozlov, G., Wilds, C.J., Sheldrick, G.M., Gehring, K.,
*Structure of the parallel duplex of poly(A) RNA: evaluation of a 50 year-old prediction*, Angew. Chem.
Int. Ed. 52 (2013) 10370-10373, doi:10.1002/anie.201303461 (citation key `pdb-4jrd`).

Cut with `python3 -I tools/extract_pdb_entry.py 4jrd.cif.gz`, which checks the file's SHA-256
`fede84f06b2771793f447a598756aaab40c0f35a2611fdf8ede2bb016acbe408` (36 611 bytes). Used by
`tools/gen_chem_tables.py` for the structure builder's 4JRD nucleotide (chain A residue 10) and the
screw of the duplex (docs/DIFFERENCES.md CHD-02).

PDB 1RNA: crystallographic structure of an RNA helix, [U(U-A)6A]2, X-ray, 2.25 A; Dock-Bregeon, A.C.,
Chevrier, B., Podjarny, A., Johnson, J., de Bear, J.S., Gough, G.R., Gilham, P.T., Moras, D.,
*Crystallographic structure of an RNA helix: [U(UA)6A]2*, J. Mol. Biol. 209 (1989) 459-474,
doi:10.1016/0022-2836(89)90010-7. A regular, fully Watson-Crick A-form RNA duplex of 14 base pairs
(chain A residues 1-14 with chain B 15-28). Cut with `python3 -I tools/extract_pdb_entry.py 1rna.cif.gz`,
which checks the file's SHA-256 `4f9aac744b08351a3799820b63b5e46e0e84ec5e20e39093308c73d6a32ab538`
(27 564 bytes). Used only by `tests/chem/test_helix.cpp` (HelixGeometry.PhosphatesMatchAnExperimentalAFormHelix):
the public replacement for the private models of MDATK's
test_backbone_matches_an_experimental_a_form_helix (docs/specs/m8-plan.md D10).

## RNA triple helices (docs/DIFFERENCES.md CH-18)

The reference geometry of the builder's Hoogsteen duplex and pyrimidine-motif triplex
(`tools/gen_chem_tables.py` `triplex_tables` -> `src/chem/triplex_tables.inc`):

| Entry | Structure | Method, resolution | Primary citation (key) |
|---|---|---|---|
| 3P22 | KSHV PAN ENE with A9 RNA | X-ray, 2.50 A | Mitton-Fry et al., *Poly(A) tail recognition by a viral RNA element through assembly of a triple helix*, Science 330 (2010) 1244-1247, doi:10.1126/science.1195858 |
| 4PLX | the MALAT1 ENE + A-rich tract | X-ray, 3.10 A | Brown et al., *Structural insights into the stabilization of MALAT1 noncoding RNA by a bipartite triple helix*, Nat. Struct. Mol. Biol. 21 (2014) 633-640, doi:10.1038/nsmb.2844 |
| 6SVS | a U·A-U-rich triple helix of 11 consecutive triples | X-ray, 2.50 A | Ruszkowska et al., *Molecular structure of a U·A-U-rich RNA triple helix with 11 consecutive base triples*, Nucleic Acids Res. 48 (2020) 3304-3314, doi:10.1093/nar/gkz1222 |
| 7JNH | a double ENE with an A28 RNA | X-ray, 2.89 A | Torabi et al., *RNA stabilization by a poly(A) tail 3'-end binding pocket and other modes of poly(A)-RNA interaction*, Science 371 (2021) eabe6523, doi:10.1126/science.abe6523 |

The triples of `triplex_levels.tsv` are chosen by `python3 -I tools/select_pdb_triplexes.py 3p22.cif.gz
4plx.cif.gz 6svs.cif.gz 7jnh.cif.gz` (the files below, SHA-256 checked; standard library only): a
standard purine with its Watson-Crick partner (A N1-U N3 and A N6-U O4, G N1-C N3 and G O6-C N4) and
a pyrimidine on its Hoogsteen edge (A N7-U N3 and A N6-U O4, G N7-C N3 and G O6-C N4), every one of
these donor-acceptor distances under 3.7 A, per purine the triple whose six distances add up to the
least (a stacked neighbour of a partner can come within the cutoff too); kept are the triples that
take part in a step, two triples whose purine, Watson-Crick and Hoogsteen residues are linked O3'-P
(under 2.0 A) to the next triple's (the Watson-Crick strand antiparallel), with every atom of the
nucleosides the tables use (C1', base, sugar ring with O2', O3', C5'), standard A / G / C / U residues
only (model 1, alternate location `.` or `A`; the modified 3'-terminal residues of 4PLX and 6SVS end
their runs): 61 U·A-U and 5 C+·G-C triples, 53 steps. (The table of 2026-11-27 had been chosen by scratch
code that missed 4PLX C75·C38-C15; the tool reproduces it with that triple added.)
`tools/gen_chem_tables.py` re-checks all four H-bonds of every triple (3.7 A) and finds the steps by
those links.

Statistics (`tools/gen_chem_tables.py` `triplex_tables`; docs/DIFFERENCES.md CH-20): the copies of
one molecule in a crystal (the four ENE·A9 complexes of 3P22, the three MALAT1 molecules of 4PLX, the
two of 6SVS) repeat the same levels to 0.1-0.2°; they are counted once. A level's *site* is its entry
with its Watson-Crick and Hoogsteen residue numbers (the copies share them), a step's site is its first
level's: 66 levels at 30 sites (28 U·A-U, 2 C+·G-C), 53 steps at 24 sites. Means are weighted by 1 / copies of
the site; standard deviations are those of the sites' means (screw parameters, base-plane separation,
inclination, H-bonds), the pose spreads the RMS over the sites. Leaving out the end-of-run steps (a
run's first and last step: 12 of the 24 sites remain) moves the triplex twist from 30.50° to 31.05°,
rise 3.021 to 2.997 A, base planes 3.263 to 3.242 A (spreads 1.84°, 0.17 A, 0.07 A); leaving out the
steps with a lattice contact (any heavy atom of a triple within 4.0 A of another molecule of the
crystal, symmetry mates included: 15 sites remain) moves them to 30.57°, 2.985 A, 3.251 A, both
together (7 sites) to 31.35°, 2.974 A, 3.239 A; the duplex (purine and Hoogsteen strands) likewise
(30.57° / 2.979 A / 3.270 A against 31.52° / 2.954 A / 3.268 A, 30.38° / 2.955 A / 3.267 A, 31.13° /
2.939 A / 3.268 A; spreads 3.21°, 0.22 A, 0.08 A). No mean moves by its spread, so every site is used.
(The lattice contacts were found with gemmi 0.7.5 in a scratch check, not part of the generator.)

Cut with `python3 -I tools/extract_pdb_triplexes.py 3p22.cif.gz 4plx.cif.gz 6svs.cif.gz 7jnh.cif.gz`,
which checks each file's SHA-256 (the files of 2026-11-27; Last-Modified 2025-09-25 for 3P22, 4PLX and
6SVS, 2026-08-16 for 7JNH):

| File | SHA-256 | Bytes |
|---|---|---|
| 3p22.cif.gz | `22aca08798b54da2619dcc588b7b2211f98c23815a2dcd8b376c1b01a8ff885c` | 186 392 |
| 4plx.cif.gz | `ab735099ead9988d39993742e91e24013e1dd283728974b8ae4934f98946d4f3` | 248 808 |
| 6svs.cif.gz | `57b79d3b391209907832d42412fd120f60674429dd10a9a9ec8664fe26d6a65d` | 187 583 |
| 7jnh.cif.gz | `f0494fb55ac4f815d6e8264e0e2b57f651f35d6d9240edc77feadecac4f31abc` | 79 058 |

The NMR structures of the telomerase RNA pseudoknots (PDB 2M8K, 2K96) were used as checks of the
measured geometry (the report), not as sources.

## RNA duplex crystal structures: the Watson-Crick A-RNA unit (docs/DIFFERENCES.md CH-26)

The structure builder's Watson-Crick A-RNA repeat unit (MDATK 0.1.3, MDATK-BUG-115) is derived by
`python3 -I -B tools/derive_arna_unit.py` (a port of MDATK 0.1.3's tool; numpy and SciPy, step `arna_unit` of
`tests/parity/regenerate_all.py`) from these 13 RNA-only crystal structures at 0.95-1.2 A (MDATK 0.1.3's list:
an RCSB search of November 2026, no protein, no DNA; the sarcin-ricin loop entries, the twinned 466D and 4RBQ
and an earlier deposition of the 5DA6 crystal left out): their 95 Watson-Crick paired, stacked steps (symmetry
mates included; no chain-terminal, modified or alternate-conformation nucleotide) and, for MDBridge's G·U
wobble, their 6 G·U wobble pairs (G O6-U N3 and G N1-U O2 within 3.3 A; no alternate conformations), written to
`src/chem/arna_unit_tables.inc`. Its `--json` output equals MDATK 0.1.3's `tools/arna_unit.json` byte for byte.

| Entry | Structure | Resolution | Space group | Primary citation (key) |
|---|---|---|---|---|
| 1QCU | an 18 base pair copy control related RNA duplex | 1.20 A | P 3 | Klosterman et al., Biochemistry 38 (1999) 14784-14792 (`klosterman1999`) |
| 2V7R | a human tRNA(Gly) microhelix | 1.20 A | C 1 2 1 | Foerster et al., Biochem. Biophys. Res. Commun. 368 (2008) 996 (`foerster2008`) |
| 2VUQ | a human tRNA(Gly) acceptor stem microhelix (DG9990) | 1.18 A | C 1 2 1 | Eichert et al., Biochem. Biophys. Res. Commun. 380 (2009) 503 (`eichert2009a`) |
| 3GVN | an E. coli tRNA(Ser) acceptor stem microhelix | 1.2 A | C 1 2 1 | Eichert et al., Biochem. Biophys. Res. Commun. 386 (2009) 368-373 (`eichert2009b`) |
| 3NJ6 | (GGCAGCAGCC)2 | 0.95 A | H 3 2 | Kiliszek et al., Nucleic Acids Res. 38 (2010) 8370-8376 (`kiliszek2010`) |
| 434D | the tRNA(Ala) acceptor stem with its G·U pair | 1.16 A | P 1 | Mueller et al., RNA 5 (1999) 670-677 (`mueller1999`) |
| 5AY3 | an RNA duplex with C-C pairs | 1.20 A | P 1 21 1 | Kondo et al., Angew. Chem. Int. Ed. 54 (2015) 13323-13326 (`kondo2015`) |
| 5DA6 | a 32 base pair RNA duplex | 1.05 A | H 3 2 | Mooers, Acta Crystallogr. D 72 (2016) 477-487 (`mooers2016`) |
| 6XUR | an RNA dodecamer with a 6-hydrazino-2-aminopurine | 1.10 A | C 1 2 1 | Gasser et al., Angew. Chem. Int. Ed. 59 (2020) 6881-6886 (`gasser2020`) |
| 7QUA | duplex RNA with xanthosine-cytosine pairs | 1.00 A | C 1 2 1 | Mair et al., Nucleic Acids Res. 50 (2022) 6038-6051 (`mair2022`) |
| 8PFQ | RNA with 1-methylpseudouridine | 1.01 A | P 1 | Nievergelt et al., ChemMedChem 19 (2024) e202300600 (`nievergelt2024`) |
| 9EN6 | RNA G2C4 repeats | 0.918 A | C 2 2 21 | Blaszczyk et al., Nucleic Acids Res. 52 (2024) 6707-6717 (`blaszczyk2024`) |
| 9YDI | a Dickerson dodecamer RNA duplex with an A/G mismatch | 1.03 A | C 1 2 1 | Madaoui et al., Org. Lett. 28 (2026) 9133-9138 (`madaoui2026`) |

The citations form the resource `arna-crystal` (every Watson-Crick helix cites it; MDATK 0.1.3's resource).
Cut with `python3 -I tools/extract_pdb_arna.py DIRECTORY` from the files below (of 2026-12-05; Last-Modified
2025-09-21 / 22 but 7QUA 2026-06-27 and 9YDI 2026-08-09), which it checks by SHA-256; standard library only.
They are the files MDATK 0.1.3's tool reads (its RCSB downloads have the same mmCIF bytes and REMARK 290
records; the 9EN6 operators equal those its derivation was run with, docs/specs/mdatk-0.1.3-audit.md).

| File | SHA-256 | Bytes |
|---|---|---|
| 1qcu.cif.gz | `5b37722d7003cde6fce470862ad7b678deab619a37f43750aaa583e87dead698` | 75 877 |
| 2v7r.cif.gz | `1ed000df3354b9b47b0fc0cfd6e678656d6c1187c7a39e301f28b7831a334364` | 28 119 |
| 2vuq.cif.gz | `2d310b32f52ad8fa3bb217fb368bc2fe715354205c493e5619ef3591492747d7` | 18 419 |
| 3gvn.cif.gz | `4322316a137c62ce6bacaaca9017d7bdc13fa8b1fdbfe3dca1d969e07bf54430` | 21 710 |
| 3nj6.cif.gz | `de9ee8455a12c166814aae84612282ca5137eba77f4b1a86e169cccaa774647e` | 27 813 |
| 434d.cif.gz | `cf9f464f0c014a35e8545beef76af16461302f0411f0a3c77079181c66a23670` | 49 434 |
| 5ay3.cif.gz | `b5551e27102fe66e1a1c0b8807bb11bd4052acc391558e840b10f63a441c0ff8` | 29 902 |
| 5da6.cif.gz | `65c8001a5fb1c11c76dbdadd124eca017a6549424cf891f759243e173d497a26` | 75 892 |
| 6xur.cif.gz | `8bd553cc1193576dfada75b04c8252dc26f9a8feb2ba894732edc99c707ef501` | 36 704 |
| 7qua.cif.gz | `1380bc6875e83353b6ff753e30191c988acffb7ffe490a5c8ebb9c88a45e4400` | 42 120 |
| 8pfq.cif.gz | `29f923391ed70281ee5c92a2820195352b13cea0506077279fff6ee10b3150d3` | 57 617 |
| 9en6.cif.gz | `e771fba525e3a432792bf2b634757936be3c01263e1eaad5d6d11171410548d2` | 47 257 |
| 9ydi.cif.gz | `a79e1a295e87080d0dbd30c59a9d196c0607f4822107dbfadf681878fec8c4fa` | 34 428 |
| pdb1qcu.ent.gz | `91b69bb3a30d4f0945c964b18f21b92a7997753232ad7fe5a2d77825ba6cb4e4` | 60 437 |
| pdb2v7r.ent.gz | `70ef92498679c3d240e442ae755fa17ee9154c0114b5290ad674c8c41d54868d` | 20 033 |
| pdb2vuq.ent.gz | `79fe4c10d3493758247d844bf543d6f4992e9cad1dc1a75002f1675154532059` | 11 525 |
| pdb3gvn.ent.gz | `db2faa30f9e95662c21ba66295c242534d5a0ea0394326a03303222166e21645` | 13 582 |
| pdb3nj6.ent.gz | `ebfaf01943ac4830ff6d4770f57ac5f1315706d3af7fff74f30ea6657a47537e` | 20 063 |
| pdb434d.ent.gz | `a77a5f7d68e726e7d89c75661904102e491e350c893f6bd515a044008e831d7c` | 35 260 |
| pdb5ay3.ent.gz | `0fc8b8735543dfa8a76e4e43f58b5234dd929e3d97ab50a7bbed47c81889db07` | 18 783 |
| pdb5da6.ent.gz | `4e90a64af7d8e82fc8009513dec751c8bc66d1e61f5e067f2f3321f1e8dde302` | 57 424 |
| pdb6xur.ent.gz | `e571b333c470b9497772aed925d705806e18bda58303f3aa43daafceee97ad2e` | 21 866 |
| pdb7qua.ent.gz | `b42e5534888a42fd6f4b264706c17f8c7a64611668d3735ae41555c4d337db9d` | 24 007 |
| pdb8pfq.ent.gz | `afd5586a0f1e89ec17a2b12d79a952c13a818197a5992d1124c7d51f1f65c6fd` | 34 772 |
| pdb9ydi.ent.gz | `06ca5231e46c14b584f376f48a598153b8974e04ab1a5531c3cd1b7fe258a9e6` | 18 964 |
