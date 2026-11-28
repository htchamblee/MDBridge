#pragma once
// RNA sequences and secondary structures for the script generators: a port of MDATK v0.0.4.1's
// mdatk/workflows/rna.py (MDATK's own code; unchanged up to MDATK 0.1.2). The Lua API (mdb.rna) and
// the `workflow restraints` command use it.
//
// Residues are numbered continuously across chains from 1 (the numbering tleap gives a multi-chain
// PDB, and FARFAR2's -input_res lists such as "A:1-6 B:39-44"). Text is read as Python reads it:
// str.strip / splitlines and the regular expressions' \s, \d and \b are Unicode-aware, positions
// count code points.
//
// Differences from rna.py (docs/DIFFERENCES.md): RNA-01 a sequence with characters other than bases
// names them as typed (rna.py upper-cases first, so "ß" was reported as "S"); RNA-02 chains without
// an id are named A-Z, then a-z and 0-9 (rna.py went on past Z with "[", "\" ...), and more chains
// than that are an error; RNA-03 a residue number outside the sequence is an error that says so
// (rna.py: "string index out of range" or a wrong base from a negative index).

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mdbridge/core/value.hpp"

namespace mdbridge::workflow::rna {

// rna.py's ValueError (and KeyError of chain_of), with its messages.
class RnaError : public std::invalid_argument {
public:
    using std::invalid_argument::invalid_argument;
};

inline constexpr std::string_view kBases = "ACGU";
inline constexpr std::string_view kSpacers = " &+,";  // strand separators in sequences and dot-brackets
inline constexpr std::string_view kOpeners = "([{<";
inline constexpr std::string_view kClosers = ")]}>";

// HBOND_ATOMS: the hydrogen-bonded atom pairs of the helix-preserving restraints, per pair type
// <base of residue i><base of residue j>, in rna.py's order (GC, CG, AU, UA, GU, UG).
struct HbondType {
    std::string_view type;
    std::vector<std::pair<std::string_view, std::string_view>> atoms;
};
const std::vector<HbondType>& hbondAtoms();
// CANONICAL (GC, CG, AU, UA) and WOBBLE (GU, UG).
std::span<const std::string_view> canonical();
std::span<const std::string_view> wobble();

using Pair = std::pair<std::int64_t, std::int64_t>;  // 1-based, first < second

struct Chain {
    std::string id;
    std::string sequence;     // A, C, G, U
    std::int64_t start = 1;   // the global number of the first residue
    std::int64_t end() const { return start + static_cast<std::int64_t>(sequence.size()) - 1; }
    bool operator==(const Chain&) const = default;
};

// RNAModel
struct Model {
    std::vector<Chain> chains;
    std::string dotbracket;   // without strand separators; "" when unknown
    std::vector<Pair> pairs;  // sorted

    std::string sequence() const;
    std::int64_t length() const;
    // The base of residue `number`. RnaError("residue N is not in the sequence (M residues)").
    char base(std::int64_t number) const;
    // base(i) + base(j)
    std::string pairType(std::int64_t i, std::int64_t j) const;
    // The chain holding residue `number`. RnaError("no chain holds residue N") (rna.py: KeyError).
    const Chain& chainOf(std::int64_t number) const;
    std::vector<std::vector<Pair>> stems() const;
    // `text` (one character per residue) with `separator` between the chains' parts.
    std::string split(std::string_view text, std::string_view separator = " ") const;
    // Chain-qualified ranges of the residue numbers ("A:1-6 B:39-44"; "A:3" for one residue).
    std::string ranges(std::span<const std::int64_t> numbers) const;

    // dataclasses.asdict(model): {"chains": [{"id", "sequence", "start"}], "dotbracket", "pairs":
    // [[i, j], ...]} (the form the port data of the plan carries, `rna_model`).
    core::Value toValue() const;
    // The inverse; RnaError for a value of another shape.
    static Model fromValue(const core::Value& value);

    bool operator==(const Model&) const = default;
};

// parse_sequence: one or more chains from a single sequence; several separated by spaces, &, +, ","
// or new lines; lines with chain ids ("A: GGCAC", "A:GGCA B:UGCC"); or FASTA text (">" headers, the
// chain id from an "X:1-12" token of the header). Letters are upper-cased, T read as U. Empty text
// gives no chains. RnaError: "sequence contains characters other than A, C, G, U: <characters>",
// "chain X is defined twice".
std::vector<Chain> parseSequence(std::string_view text, std::string_view firstChain = "A");

// strip_spacers: the text without strand separators and the 0-based positions (in the stripped
// text) before which a separator stood.
struct Stripped {
    std::string text;
    std::vector<std::int64_t> spacers;
};
Stripped stripSpacers(std::string_view text);

// parse_dotbracket of the first non-empty line: the dot-bracket without separators, the 1-based
// pairs (sorted), the separator positions. RnaError: "dot-bracket contains unexpected characters:
// <characters>", "unmatched ')' at position N", "unmatched '(' at position N".
struct DotBracket {
    std::string dotbracket;
    std::vector<Pair> pairs;
    std::vector<std::int64_t> spacers;
};
DotBracket parseDotbracket(std::string_view text);

// build_model: the sequence and, when the dot-bracket text is not blank, its structure. RnaError:
// "dot-bracket has N positions but the sequence has M residues" (when there are chains) and the
// errors of the parsers.
Model buildModel(std::string_view sequenceText, std::string_view dotbracketText = {});

// stems: stacked pairs (i, j), (i+1, j-1) ... grouped into helices, in order of their first pair.
std::vector<std::vector<Pair>> stems(std::span<const Pair> pairs);

// classify_pairs: the model's pairs split into (restrainable, skipped) with their pair types;
// restrainable are the canonical types and, with `wobble`, G-U / U-G.
struct TypedPair {
    std::int64_t i = 0;
    std::int64_t j = 0;
    std::string type;
    bool operator==(const TypedPair&) const = default;
};
std::pair<std::vector<TypedPair>, std::vector<TypedPair>> classifyPairs(const Model& model, bool wobble);

// fasta_text: Rosetta-style FASTA, one lower-case entry per chain with its numbering
// (">name A:1-12").
std::string fastaText(const Model& model, std::string_view name);

// secstruct_text: the dot-bracket on line 1 (strands separated by spaces) and the lower-case
// sequence on line 2.
std::string secstructText(const Model& model);

}  // namespace mdbridge::workflow::rna
