#pragma once
// MDATK's structure builder (mdatk/builder.py): the A-RNA templates (MDATK 0.1.3's crystal-derived
// Watson-Crick unit with the Arnott bases, CH-26) with their ideal
// hydrogens, the sequence functions and the levelled messages the builder window and the planner
// show (check_helix), the Watson-Crick helix (build_helix with pairing "wc", no triplex: a duplex or
// a single strand of either hand, byte for byte as MDATK writes it; helix.cpp) and the other
// pairings and triplexes (hh fitted on the 4JRD nucleotide, the Hoogsteen duplex and the
// pyrimidine-motif triplex on the RNA triple helices of PDB 3P22, 4PLX, 6SVS, 7JNH; helix_fit.cpp),
// with MDBridge's fixes (docs/DIFFERENCES.md CH-01, CH-02, CH-16, CH-17, CH-18, CHD-01, CHD-02, D13
// "REMARK 951 MDBridge IDEAL").
//
// Python's None is std::nullopt where MDATK tells it apart from "" (partner, pairing, triplex,
// third, scheme). Errors are io::BuildError (io::PdbError for the CH-01 column check), with MDATK's
// messages.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "mdbridge/chem/pdbtools.hpp"
#include "mdbridge/io/pdb.hpp"

namespace mdbridge::core {
class Reporter;
}

namespace mdbridge::chem {

using io::BuildError;

// The Watson-Crick A-RNA screw (CH-26, MDATK 0.1.3: the crystal-derived unit, 10.8 residues per turn; the Arnott
// fibre's was 32.7 degrees, 2.81 Angstrom): degrees and Angstrom per residue (reference::wcUnit())
double helixTwist();
double helixRise();

// The pairings (PAIRINGS) and triplex motifs (TRIPLEX_MOTIFS) MDATK knows; RNA builds of
// reverse-wc, reverse-hoogsteen and the reverse-hoogsteen triplex are refused (rnaRefusal, CH-18).
inline constexpr std::array<std::string_view, 5> kPairings = {"wc", "reverse-wc", "hoogsteen", "reverse-hoogsteen",
                                                              "hh"};
inline constexpr std::array<std::string_view, 2> kTriplexMotifs = {"hoogsteen", "reverse-hoogsteen"};
// The residue-name schemes are chem::kSchemes (chem/pdbtools.hpp).

// --- templates -----------------------------------------------------------------------------------

// Vec3: chem::Vec3 (chem/pdbtools.hpp)

struct TemplateAtom {
    std::string name;
    Vec3 xyz;
};

// template(base, hydrogens): the A-form monomer of base A, C, G or U (case ignored) in the helix
// frame (D sugar, strand 1, level 0; the Watson-Crick unit of CH-26): the 12 backbone heavy atoms, the base heavy atoms (CCD order),
// then with `hydrogens` the sugar and base hydrogens (BOND_H lengths; guanine's H21 trans and H22 cis
// to N1 as the CCD names them, CHD-01). Throws BuildError("no template for base 'X' (A, C, G, U)").
std::vector<TemplateAtom> helixTemplate(std::string_view base, bool hydrogens = true);

// BASE_NAMES[base] / the hydrogen names of _H_RULES[base] (empty for another letter) and of the sugar.
std::span<const std::string_view> baseAtomNames(char base);
std::span<const std::string_view> baseHydrogenNames(char base);
std::span<const std::string_view> sugarHydrogenNames();

// --- sequences -----------------------------------------------------------------------------------

struct ParsedSequence {
    std::string sequence;
    std::vector<std::string> notes;
};
// parse_sequence: whitespace, 5'- / -3' and '-' ignored, T read as U (with a note).
ParsedSequence parseSequence(std::string_view text, std::string_view what = "sequence");
// complement: the Watson-Crick complement 5'->3' of a cleaned sequence.
std::string complement(std::string_view sequence);

// check_pairing (None / "" -> "wc") and check_triplex (None / "" / "none" / "no" -> nullopt).
std::string checkPairing(std::optional<std::string_view> pairing);
std::optional<std::string> checkTriplex(std::optional<std::string_view> triplex);
// helix_kind: "A-form", "parallel tWW", "hoogsteen triplex" ...
std::string helixKind(std::optional<std::string_view> pairing = "wc", std::optional<std::string_view> triplex = {});
// auto_partner of a cleaned sequence for a checked pairing.
std::string autoPartner(std::string_view sequence, std::string_view pairing = "wc");

struct ResolvedPartner {
    std::string sequence;
    std::optional<std::string> partner;  // 5'->3'; nullopt: a single strand
    std::vector<std::string> notes;
};
// resolve_partner(sequence, partner, pairing): partner nullopt or "auto", "none", or a sequence.
ResolvedPartner resolvePartner(std::string_view sequence, std::optional<std::string_view> partner = "auto",
                               std::optional<std::string_view> pairing = "wc");

struct ResolvedThird {
    std::string sequence;
    std::vector<std::string> notes;
};
// resolve_third(sequence, third, motif) of a cleaned sequence and a checked motif.
ResolvedThird resolveThird(std::string_view sequence, std::optional<std::string_view> third = "auto",
                           std::string_view motif = "hoogsteen");

// pair_types: "wc", "wobble" or "mismatch" for (seq[i], partner[n-1-i]).
std::vector<std::string> pairTypes(std::string_view sequence, std::string_view partner);

struct PairKind {
    char first;    // strand-1 base
    char partner;  // partner (or third-strand) base
    std::string kind;  // wc / wobble / mismatch (wc), canonical / mismatch (others)
    bool operator==(const PairKind&) const = default;
};
std::vector<PairKind> pairingKinds(std::string_view sequence, std::string_view partner,
                                   std::optional<std::string_view> pairing = "wc");
std::vector<PairKind> triplexKinds(std::string_view sequence, std::string_view third, std::string_view motif);

// One canonical H-bond of a pair (_PAIR_HBONDS): the atom of the strand-1 (duplex) base, the atom of
// the partner, which of them donates (1 or 2), the donor's hydrogen ("H3+": N3 proton of C+). With
// CHD-01 the guanine N2 donor of wc and reverse-wc G·C and of reverse-Hoogsteen G·G is H22.
struct PairHbond {
    std::string_view atom1;
    std::string_view atom2;
    int donor;
    std::string_view hydrogen;
};
// The H-bonds of `rule` (a pairing or triplex motif) between bases a and b; empty: not a canonical pair.
std::span<const PairHbond> pairHbonds(std::string_view rule, char a, char b);

struct HelixMessage {
    std::string level;  // "error", "warning", "info"
    std::string text;
    bool operator==(const HelixMessage&) const = default;
};
// The kinds RNA is not known to form (docs/DIFFERENCES.md CH-18): for a checked pairing and triplex
// motif (nullopt: none) the error that refuses the build ("pairing reverse-wc: RNA is not known to
// form the parallel reverse Watson-Crick (tWW) duplex; DNA and DNA-RNA hybrid builds of it will come
// with DNA structure building"), nullopt for a kind that is built. Refused: the reverse-wc and
// reverse-hoogsteen pairings and the reverse-hoogsteen (purine-motif) triplex.
std::optional<std::string> rnaRefusal(std::string_view pairing, std::optional<std::string_view> motif = {});
// D19 (docs/DIFFERENCES.md CH-19): the sequences a kind that is built cannot pair. The Hoogsteen duplex
// and the pyrimidine-motif triplex pair the Hoogsteen edge of strand 1, which a pyrimidine does not have
// ("pairing hoogsteen: strand 2 pairs with the Hoogsteen edge of strand 1, which must be a purine (A, G);
// strand 1 has U or C at 3:U, 6:C"); hh is the poly(rA) duplex of PDB 4JRD, A·A levels only ("pairing hh:
// the parallel duplex of PDB 4JRD has A·A pairs only; other bases at 2:G·U"); eight positions at most,
// then " ...". sequence and partner are the resolved strands (the partner 5'->3'). nullopt: built.
std::optional<std::string> sequenceRefusal(std::string_view pairing, std::optional<std::string_view> motif,
                                           std::string_view sequence, std::string_view partner);
// check_helix: the sequence-level messages of a build request (every pairing and triplex).
std::vector<HelixMessage> checkHelix(std::string_view sequence, std::optional<std::string_view> partner = "auto",
                                     std::optional<std::string_view> pairing = "wc",
                                     std::optional<std::string_view> triplex = {},
                                     std::optional<std::string_view> third = "auto");

// How many N3-protonated cytidines (CH, docs/DIFFERENCES.md CH-21) buildHelix writes for these settings
// (MDATK 0.1.3 protonated_cytosines; MDBridge writes CH with and without hydrogens): the cytidines of the
// canonical G·C+ Hoogsteen pairs (hoogsteen duplex) and C+·G-C triples (hoogsteen triplex) of a D build;
// 0 for every other build and for settings the build refuses (CH-24: the planner step's port data).
int protonatedCytidines(std::string_view sequence, std::optional<std::string_view> partner = "auto",
                        std::optional<std::string_view> pairing = "wc", std::optional<std::string_view> triplex = {},
                        std::optional<std::string_view> third = "auto", std::string_view chirality = "D");

// _parse_ids(value, count, str / int): "A,B" -> {A, B}, "A" -> {A, A}; a triplex's missing third
// value is the next free chain id (C, D ...) / residue 1. Throws BuildError.
std::vector<std::string> parseChainIds(std::string_view value, int count);
std::vector<std::int64_t> parseStartNumbers(std::string_view value, int count);

// --- Watson-Crick helices ------------------------------------------------------------------------

struct HelixOptions {
    std::optional<std::string> partner = "auto";  // "auto", "none" or the partner 5'->3' (nullopt: auto)
    std::string chirality = "D";                  // D / L (case and spaces ignored; "" -> D)
    std::string chains = "A,B";                   // chain ids of strand 1, 2 (one value: both)
    std::string start = "1,1";                    // first residue numbers of strand 1, 2
    std::optional<std::string> scheme;            // amber / ccd / rosetta / pdb; nullopt or "": A C G U / 0A ...
    bool terminals = true;                        // 5' / 3' names in the schemes that have them
    bool hydrogens = false;
    bool phosphate5 = false;                      // P, OP1, OP2, OP3 on each 5' end (default 5'-OH)
    bool center = true;                           // helix centre at the origin (axis along z)
    std::optional<std::string> pairing;           // nullopt / "" / "wc", reverse-wc, hoogsteen, ...
    std::optional<std::string> triplex;           // nullopt / "" / "none", hoogsteen, reverse-hoogsteen
    std::optional<std::string> third = "auto";    // the third strand of a triplex
    // The fitted builds (other pairings, triplexes): progress and cancellation (core::Cancelled) of
    // the fits, and the threads of their finite differences (0: the machine's; the result does not
    // depend on the count).
    const core::Reporter* reporter = nullptr;
    std::size_t threads = 0;
};

// build_helix: the PDB text; the build notes are appended to `notes` (when given) only on success.
// Watson-Crick duplexes and single strands byte for byte as MDATK builds them (with CH-18's note of
// pairs without a base-base H-bond); the other pairings and triplexes (chem/helix_fit.cpp) from
// converged fits (hh: of the 4JRD nucleotide; hoogsteen and the pyrimidine-motif triplex: restrained
// to the RNA triple helices, CH-18), the strands closed by continuation (docs/DIFFERENCES.md CH-16),
// within docs/specs/m6-plan.md D10 of the patched MDATK's. The kinds rnaRefusal names throw.
// A fitted build of ten levels takes seconds to minutes (reporter: progress, cancellation).
std::string buildHelix(std::string_view sequence, const HelixOptions& options = {},
                       std::vector<std::string>* notes = nullptr);

}  // namespace mdbridge::chem
