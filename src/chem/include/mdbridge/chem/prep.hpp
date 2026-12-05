#pragma once
// The PDB preparation of the Amber build (`mdbridge pdb prep INPUT OUTPUT`): a line-based port of
// MDATK v0.0.4.1's prep_pdb (mdatk/workflows/scripts/prep_pdb.py, the prep.py the amber-build step
// writes; MDATK's own code, ported). Line by line, first model only (it stops at ENDMDL), ATOM /
// HETATM records only: waters and hydrogens are removed, a TER is written at every TER record, chain
// id change and (gapTer) residue-number gap, the 5'-phosphate atoms (P OP1 OP2 OP3 O1P O2P O3P) of
// each chain's first residue are removed (strip5p), RA / ADE / A5 / A3 ... are renamed A C G U, and
// the text ends with TER and END. The file is read as prep.py reads it (UTF-8 with undecodable bytes
// as U+FFFD, universal newlines) and the columns are Python's characters, so the output is prep.py's
// byte for byte where no MDBridge difference applies (tests/chem/test_prep.cpp replays
// tests/data/chem/prep_cases.json of tests/parity/make_prep_cases.py).
//
// Differences (docs/DIFFERENCES.md WG-25; the expected data applies them on the test side,
// tests/parity/improvements_prep.py):
//   a (MDATK 0.0.13) only a nucleotide loses its 5'-phosphate: a residue without a sugar atom (a
//     primed or '*' name: a PO2 bridge, a phosphate ion) keeps its phosphate atoms, also at a chain
//     start, so tleap names the residue instead of building the strands it joins unconnected
//   b (MDATK 0.0.12) Rosetta's virtual residues VRT / XXX are removed (dropVirtual, on as the step's
//     option is), before the chain logic (no TER of their own), and counted in the summary
//   c (MDATK 0.0.12) an empty slot of a model check (REMARK 951 ... empty slot ...) is named as one
//   d (MDBridge) water: the PDB tools' water names and the independent table's (SPC, OPC, T3P, TP3 ...)
//   e (MDBridge) without an element column, an atom whose residue decides its element (an HG
//     mercury ion, HF hafnium: core's residue-atom table from data/sources) is no hydrogen
//   f (MDBridge) alternate locations: the first location ("", "A" or "1") is kept, with its
//     column 17 blanked, the others removed and counted
//   g (MDBridge) "no atoms found" only when the first model has no atom records; when all were
//     removed, the error says so and counts them
//   h (MDBridge) an output that cannot be written is an error message (prep.py: a traceback)
//   i (MDATK 0.1.3, docs/DIFFERENCES.md CH-24) the CCD's N3-protonated cytidine CH (the C+ the structure
//     builder writes) is kept as it is, not renamed to C (which would drop its charge unnoticed), and
//     reported (prepProtonatedWarning): AmberTools' RNA libraries have no CH unit

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mdbridge::chem {

struct PrepOptions {
    bool stripH = true;       // hydrogens (element H / D, or a name starting with H / D)
    bool strip5p = true;      // the first nucleotide's 5'-phosphate atoms in every chain
    bool gapTer = true;       // a TER at a residue-number gap
    bool stripWater = true;   // waters
    bool rename = true;       // RA / ADE / A5 / A3 ... -> A C G U
    bool dropVirtual = true;  // b: Rosetta's VRT / XXX (MDATK 0.0.12's step option, on by default)
};

struct PrepStats {
    std::int64_t atoms = 0;         // atoms written
    std::int64_t hydrogens = 0;     // removed
    std::int64_t phosphates = 0;    // 5'-phosphate atoms removed
    std::int64_t waters = 0;        // water atoms removed
    std::int64_t chains = 0;        // chains started (TER segments)
    std::int64_t virtualAtoms = 0;  // b: atoms of Rosetta virtual residues removed
    std::int64_t altlocs = 0;       // f: atoms of other alternate locations removed
    std::int64_t records = 0;       // g: ATOM / HETATM records of the first model
};

struct PrepResult {
    std::vector<std::string> lines;  // UTF-8, no newlines; the last two are TER and END
    PrepStats stats;
    std::string emptySlot;  // c: the note of the first "REMARK 951 ... empty slot" line, "" if none
    std::vector<std::string> protonated;  // i: "A:5" ("_:5" without a chain) of each CH residue written
};

// Whether the preparation removes a residue of this name (upper case, columns 18-20 stripped) as
// water: prep_pdb.WATERS and (d) the PDB tools' and the independent table's water names. The
// amber-build step's solute-residue count (WG-06) skips the same names (mdb.chem.is_water).
bool isPrepWater(std::string_view upperName);

// prepare(open(path, encoding="utf-8", errors="replace"), ...) of a file's bytes.
PrepResult prepareForTleap(std::string_view bytes, const PrepOptions& options = {});

// "\n".join(lines) + "\n": what is written
std::string prepText(const PrepResult& result);

// The summary prep.py prints on stderr after writing `output` (as given), without a newline:
// "OUT: 5 atoms in 3 chain(s); removed 1 hydrogens, 3 5'-phosphate atoms, 1 water atoms" (b and f
// append ", N atoms of Rosetta virtual residues" / ", N alternate-location atoms" when not zero).
std::string prepSummary(std::string_view output, const PrepStats& stats);

// i: "WARNING: kept N N3-protonated cytidine(s) CH (C+): A:5, B:3 ...; tleap needs a unit named CH
// (AmberTools' RNA libraries have none)" (eight residues at most), printed after the summary; nullopt
// without CH residues
std::optional<std::string> prepProtonatedWarning(const PrepResult& result);

// The error of a result with no atoms, without "ERROR: " (nullopt when there are atoms): "INPUT is
// an empty slot of a model check (NOTE): no model to build" (c), "no atoms found in INPUT", or (g)
// "no atoms left in INPUT: all N atom records were removed (...)".
std::optional<std::string> prepError(std::string_view input, const PrepResult& result);

}  // namespace mdbridge::chem
