#pragma once
// Amber force-field parameter files as text (milestone 8 W0-D): parm*.dat (AmberTools' dat/leap/parm/
// parm10.dat), frcmod files and the 12-6-4 polarizability table lj_1264_pol.dat, the way MDATK's Amber
// helpers read them (mdatk/workflows/scripts/cp_retype.py; later MDATK's lrna_lib.py `read_dat` /
// `_grouped` work on the same blocks and keys).
//
// A parm*.dat file is a title line, then blocks separated by blank lines: MASS; the hydrophilic atom
// types (one line) followed by BOND; ANGLE; DIHE; IMPROPER; then the hydrogen-bond terms, the
// equivalences, the non-bonded terms (MOD4 RE) and END. A term line starts with its atom types in fixed
// columns, separated by '-' ("OS-P ", "CT-OS-CT", "X -CT-OS-X "); a dihedral with several Fourier terms is
// several consecutive lines with the same types.
//
// Text in and out is UTF-8 with LF line ends; lines are split as str.splitlines() and their columns
// counted in characters (code points), as Python counts them.

#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mdbridge::io::amber {

enum class TermKind { Bond, Angle, Dihedral, Improper };

// "BOND", "ANGLE", "DIHE", "IMPROPER" (the section names MDATK's frcmod files carry)
std::string_view termSectionName(TermKind kind);
// The width of the atom-type columns: 5, 8, 11, 11
std::size_t termKeyWidth(TermKind kind);
// The atom types of a term line: its first termKeyWidth characters split at '-', each stripped.
std::vector<std::string> termTypes(std::string_view line, TermKind kind);
// The atom-type columns written for `types`: each padded to two characters, joined by '-' ("OR-P ").
std::string termKey(const std::vector<std::string>& types);

// Term lines grouped by their atom types: consecutive dihedral lines with the same types form one group
// (the terms of a multi-term dihedral); every other line is a group of its own.
struct TermGroup {
    std::vector<std::string> types;
    std::vector<std::string> lines;
};
std::vector<TermGroup> groupTerms(std::span<const std::string> lines, TermKind kind);

// The blocks of a parm*.dat text (the title line skipped; consecutive blank lines, also lines of white
// space only, separate blocks once).
struct ParmBlocks {
    std::vector<std::string> mass;
    std::string hydrophilic;  // the first line of the BOND block (empty when the block is)
    std::vector<std::string> bond, angle, dihedral, improper;
    std::vector<std::vector<std::string>> rest;  // the blocks after IMPROPER

    const std::vector<std::string>& terms(TermKind kind) const;
};
// Throws core::ValueError when the text has fewer than the five blocks MASS ... IMPROPER: "<name>: 3 of the
// blocks MASS, BOND, ANGLE, DIHE and IMPROPER (separated by blank lines) found; not an Amber parm*.dat file"
// (DIFFERENCES AM-04; MDATK: "list index out of range"). As MDATK, a text whose last block is followed by a
// blank line counts that empty block: four blocks and a blank line give an empty IMPROPER block.
ParmBlocks readParmBlocks(std::string_view text, std::string_view name = "parm10.dat");

// The rows of a polarizability table such as lj_1264_pol.dat: (first word, second word) of every line with
// at least two words, in file order (a later row of a type replaces an earlier one where they are looked up).
std::vector<std::pair<std::string, std::string>> polarizabilityRows(std::string_view text);

}  // namespace mdbridge::io::amber
