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

// base_letter: the nucleotide letter of an Amber residue label (G, G5, G3, RG, LG, GN ... -> G).
std::string baseLetter(std::string_view label);

// restraint_text(names, labels, pointers, pairs, HBOND_ATOMS, window, offset): one &rst block per
// hydrogen bond of every pair ("" without pairs). Throws core::ValueError: "residue N is X in the
// topology but the secondary structure expects G: check the sequence and residue offset",
// "residue N does not exist (the topology has M residues)", "residue N (G) atom O6: found [...]".
std::string restraintText(const Parm7Names& topology, std::span<const rna::TypedPair> pairs, std::string_view window,
                          std::int64_t offset);

}  // namespace mdbridge::workflow::restraints
