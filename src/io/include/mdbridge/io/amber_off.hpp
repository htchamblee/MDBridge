#pragma once
// tleap's object file format (OFF: residue libraries such as AmberTools' dat/leap/lib/RNA.lib and the
// solvent boxes of tip4pewbox.off) as text, the way MDATK's Amber helpers read and rewrite it (milestone
// 8 W0-D; mdatk/workflows/scripts/cp_retype.py, tip4p2005.py; later MDATK's lrna_lib.py `_entries` works
// on the same sections). A library is a sequence of sections, each a header line starting with '!'
// ("!!index array str", "!entry.A.unit.atoms table  str name  str type ...") and its lines; a table row
// quotes its strings (' "OP1" "O2" 0 1 131072 2 8 -0.776000').
//
// Text in and out is UTF-8 with LF line ends (as a Python text-mode read leaves it); lines are split as
// str.splitlines() splits them and counted in characters (code points), as Python counts them.

#include <string>
#include <string_view>
#include <vector>

namespace mdbridge::io::amber {

struct OffSection {
    std::string header;              // the '!' line
    std::vector<std::string> lines;  // the lines up to the next header
};

// The '!' sections of an OFF text in order; lines before the first header are dropped (tip4p2005.py
// `_sections`, lrna_lib.py `_entries`).
std::vector<OffSection> offSections(std::string_view text);

// The text of the sections: each header and its lines, joined by LF, with a final LF.
std::string offText(const std::vector<OffSection>& sections);

// The first word of a header ("!entry.A.unit.atoms"), and the part of it after its last '.' ("atoms"; the
// whole word without a '.'). Words split at Unicode white space, as str.split().
std::string offHeaderWord(std::string_view header);
std::string offField(std::string_view header);

// Whether a header starts an atom table whose rows name an atom and its type in quotes: its first word
// ends in ".atoms" or ".atomspertinfo" (cp_retype.py `retype_lib`).
bool offIsAtomTable(std::string_view header);

// A row split at its double quotes, as str.split('"'): ' "OP1" "O2" 0 1' -> {"", "OP1", " ", "O2", " 0 1"};
// a row with at least five parts names an atom (part 1) and its type (part 3). offJoinQuoted joins them
// again ('"'.join).
std::vector<std::string> offSplitQuoted(std::string_view line);
std::string offJoinQuoted(const std::vector<std::string>& parts);

}  // namespace mdbridge::io::amber
