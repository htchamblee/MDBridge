#pragma once
// Helix-preserving distance restraints (Amber DISANG) for the `amber-restraints` step type and the
// `workflow restraints` command: a port of MDATK v0.0.4.1's restraint_pairs / restraint_window
// (mdatk/workflows/amber.py) and of read_parm7_names / base_letter / atom_index / restraint_text of
// its helper scripts/helix_dist.py (MDATK's own code; the helper itself is written into the scripts
// byte for byte, src/workflow/helpers/helix.py). The texts and messages are MDATK's.
//
// The Lua API reaches these as mdb.restraints (pairs, window, disang); the step type's plan-time
// DISANG file (written when the topology already exists) and the command use the same functions,
// so both write what the helper writes when the script runs.
//
// WG-23 (MDATK 0.0.16's helix_dist, unchanged in 0.1.2; docs/DIFFERENCES.md): base_letter reads DNA
// and L-DNA names (DG, DT5, LDG, LDA3 ... -> G, T, G, A) and a topology's T matches the U of the
// secondary structure (same_base), in the C++ and in the helper text (tools/extract_workflow_helpers.py
// PATCHES). The pairs file of `workflow restraints --pairs` (milestone 8 D7) is MDBridge's own.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/rna.hpp"

namespace mdbridge::workflow::restraints {

// The settings of restraint_options() the restraints read (amber.py; the step type's defaults).
struct Settings {
    bool wobble = false;
    double r1 = 2.3, r2 = 2.7, r3 = 3.2, r4 = 3.7;  // Angstrom
    double rk2 = 10.0, rk3 = 10.0;                   // kcal/mol/Angstrom^2
    std::int64_t offset = 0;                         // res_offset
};

// restraint_pairs(model, s): the restrainable pairs (i, j, type) of rna::classifyPairs and the
// issues: an info naming the skipped pairs ("N base pair(s) not restrained (GA, UU)"; with G-U
// pairs skipped because wobble is off, the hint to tick 'Restrain G·U wobble pairs'), a warning
// when nothing is restrainable, an error when r1 <= r2 <= r3 <= r4 does not hold.
std::pair<std::vector<rna::TypedPair>, std::vector<Issue>> restraintPairs(const rna::Model& model,
                                                                          const Settings& s);

// restraint_window(s): "r1=2.3, r2=2.7, r3=3.2, r4=3.7, rk2=10.0, rk3=10.0," (fortran_float).
std::string restraintWindow(const Settings& s);

// read_parm7_names: the atom names, residue labels and 1-based residue pointers of an Amber parm7
// (the ATOM_NAME, RESIDUE_LABEL and RESIDUE_POINTER sections, cut at their %FORMAT widths).
struct Parm7Names {
    std::vector<std::string> names;
    std::vector<std::string> labels;
    std::vector<std::int64_t> pointers;
};
// The text of a parm7 (`path` names it in messages). Throws core::ValueError with MDATK's messages:
// "<path>: not an Amber topology (missing ATOM_NAME, ...)", Python's int() and str.index() texts
// for malformed numbers and %FORMAT lines.
Parm7Names parseParm7Names(std::string_view text, std::string_view path);
// Reads `path` as MDATK does (UTF-8 with invalid bytes replaced, universal newlines). Throws
// std::filesystem::filesystem_error (OSError) and core::ValueError.
Parm7Names readParm7Names(const std::string& path);

// base_letter: the nucleotide letter of an Amber residue label: RNA G, G5, G3, RG, LG, GN ..., DNA
// DG, DG5, DGN and L-DNA LDG, LDG5, LDGN ... -> G; DNA's T stays T (WG-23: MDATK 0.0.16 strips every
// R / L / D prefix, 0.0.4.1 only one).
std::string baseLetter(std::string_view label);

// same_base (MDATK 0.0.16, WG-23): whether two base letters name the same base, T and U alike (the
// secondary structure reads T as U).
bool sameBase(std::string_view a, std::string_view b);

// restraint_text(names, labels, pointers, pairs, HBOND_ATOMS, window, offset): one &rst block per
// hydrogen bond of every pair ("" without pairs). Throws core::ValueError: "residue N is X in the
// topology but the secondary structure expects G: check the sequence and residue offset",
// "residue N does not exist (the topology has M residues)", "residue N (G) atom O6: found [...]".
std::string restraintText(const Parm7Names& topology, std::span<const rna::TypedPair> pairs, std::string_view window,
                          std::int64_t offset);

// ---- the pairs file of `workflow restraints --pairs` (milestone 8, owner decision D7) ----------------
//
// What the amber-restraints step's helper script receives as constants (PAIRS, the WINDOW of r1 ... rk3,
// OFFSET), as a small text file the step writes next to its .dist, so the script's command line stays
// short and the restraint file is the helper's byte for byte. UTF-8 text, one record per line, the
// fields separated by spaces or tabs; blank lines and lines whose first non-blank character is '#' are
// comments; LF or CR LF line ends. Records:
//
//   format 1              the first record: the format's version (only 1 exists)
//   r R1 R2 R3 R4         the flat-bottom distances (Angstrom), as `--r`
//   rk RK2 RK3            the force constants (kcal/mol/Angstrom^2), as `--rk`
//   offset N              topology residue = sequence position + N, as `--offset`
//   pair I J TYPE         a base pair: sequence positions I and J (1-based, I != J) and its type, one of
//                         rna::hbondAtoms() (GC CG AU UA GU UG); in the order the restraints are written
//
// format, r, rk and offset each once (in any order after format), any number of pair records. Numbers
// are Python's float() / decimal integers; the writer gives Python's repr(), which reads back as the
// same number, so the window text (restraintWindow) is the one the plan computed. A file that lists no
// pair is valid here; the command refuses it (WG-24). Example:
//
//   # helix restraint pairs (mdbridge workflow restraints --pairs); pairs from: typed secondary structure
//   format 1
//   r 2.3 2.7 3.2 3.7
//   rk 10.0 10.0
//   offset 0
//   pair 1 24 GC
//   pair 2 23 CG

struct PairsFile {
    std::vector<rna::TypedPair> pairs;
    Settings settings;  // r1 ... r4, rk2, rk3 and offset; wobble unused (the pairs are already chosen)
};

// The file's text for these pairs and settings (the writer the step uses; `source`, when not empty, is
// named in the comment line, its line breaks as spaces). Throws core::ValueError for a non-finite
// number or a pair type outside rna::hbondAtoms() (the file would not read back).
std::string pairsFileText(std::span<const rna::TypedPair> pairs, const Settings& settings,
                          std::string_view source = {});
// Reads the text (`path` names it in messages: "<path>:<line>: <problem>"). Throws core::ValueError.
PairsFile parsePairsFile(std::string_view text, std::string_view path);
// Reads `path` (UTF-8). Throws std::filesystem::filesystem_error and core::ValueError.
PairsFile readPairsFile(const std::string& path);

// The issues of restraintPairs that do not name skipped pairs: the warning kNoRestrainablePairs when
// `pairs` is empty and the error when r1 <= r2 <= r3 <= r4 does not hold. `workflow restraints` reports
// them for a pairs file as for a sequence, and refuses to write a file on either (WG-24: the warning
// is an error there, since nothing could be written).
inline constexpr std::string_view kNoRestrainablePairs = "the secondary structure contains no restrainable base pairs";
std::vector<Issue> restraintIssues(std::span<const rna::TypedPair> pairs, const Settings& s);

}  // namespace mdbridge::workflow::restraints
