#include "mdbridge/chem/prep.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mdbridge/chem/pdbtools.hpp"
#include "mdbridge/chem/reference_tables.hpp"
#include "mdbridge/core/detail/data_tables.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/text.hpp"
#include "mdbridge/io/pdb.hpp"

namespace mdbridge::chem {

namespace {

using U32 = std::u32string;
using U32View = std::u32string_view;

constexpr std::array<std::string_view, 7> kPhosphate = {"P", "OP1", "OP2", "OP3", "O1P", "O2P", "O3P"};
// prep_pdb.WATERS (d: also the PDB tools' water names and the independent table, below)
constexpr std::array<std::string_view, 7> kPrepWaters = {"HOH", "WAT", "H2O", "TIP", "TIP3", "SOL", "DOD"};
// b: VIRTUAL (MDATK 0.0.12): the root of a density-scored Rosetta fold tree (ORIG / X / Y) and XXX
constexpr std::array<std::string_view, 2> kVirtual = {"VRT", "XXX"};
struct Rename {
    std::string_view from;
    char32_t to;
};
constexpr std::array<Rename, 17> kResnames = {{
    {"RA", U'A'}, {"RC", U'C'}, {"RG", U'G'}, {"RU", U'U'}, {"ADE", U'A'}, {"CYT", U'C'}, {"GUA", U'G'},
    {"URA", U'U'}, {"URI", U'U'}, {"A5", U'A'}, {"C5", U'C'}, {"G5", U'G'}, {"U5", U'U'}, {"A3", U'A'},
    {"C3", U'C'}, {"G3", U'G'}, {"U3", U'U'},
}};

template <std::size_t N>
bool contains(const std::array<std::string_view, N>& table, std::string_view key) {
    for (const std::string_view entry : table) {
        if (entry == key) return true;
    }
    return false;
}

bool isWater(std::string_view upperName) {
    return contains(kPrepWaters, upperName) || isWaterName(upperName) ||
           core::detail::tables::contains(core::detail::tables::kIndWaterResidues, upperName);
}

// bytes.decode("utf-8", errors="replace"): an invalid sequence's maximal subpart (a start byte and
// the continuation bytes that may follow it) becomes one U+FFFD, as CPython's decoder replaces it
U32 decodeReplace(std::string_view bytes) {
    U32 out;
    out.reserve(bytes.size());
    const std::size_t n = bytes.size();
    std::size_t i = 0;
    while (i < n) {
        const auto b0 = static_cast<unsigned char>(bytes[i]);
        if (b0 < 0x80) {
            out.push_back(b0);
            ++i;
            continue;
        }
        int need = 0;
        char32_t code = 0;
        unsigned lo = 0x80;
        unsigned hi = 0xBF;
        if (b0 >= 0xC2 && b0 <= 0xDF) {
            need = 1;
            code = b0 & 0x1Fu;
        } else if (b0 >= 0xE0 && b0 <= 0xEF) {
            need = 2;
            code = b0 & 0x0Fu;
            if (b0 == 0xE0) lo = 0xA0;
            if (b0 == 0xED) hi = 0x9F;
        } else if (b0 >= 0xF0 && b0 <= 0xF4) {
            need = 3;
            code = b0 & 0x07u;
            if (b0 == 0xF0) lo = 0x90;
            if (b0 == 0xF4) hi = 0x8F;
        } else {
            out.push_back(0xFFFD);
            ++i;
            continue;
        }
        std::size_t j = i + 1;
        bool complete = true;
        for (int k = 0; k < need; ++k) {
            const unsigned low = k == 0 ? lo : 0x80u;
            const unsigned high = k == 0 ? hi : 0xBFu;
            if (j >= n || static_cast<unsigned char>(bytes[j]) < low || static_cast<unsigned char>(bytes[j]) > high) {
                complete = false;
                break;
            }
            code = (code << 6) | (static_cast<unsigned char>(bytes[j]) & 0x3Fu);
            ++j;
        }
        out.push_back(complete ? code : char32_t{0xFFFD});
        i = j;
    }
    return out;
}

// for raw in open(...): line = raw.rstrip("\n") with universal newlines (\r\n, \r and \n end a line)
std::vector<U32> readLines(std::string_view bytes) {
    const U32 text = decodeReplace(bytes);
    std::vector<U32> lines;
    U32 current;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char32_t c = text[i];
        if (c == U'\n' || c == U'\r') {
            lines.push_back(std::move(current));
            current.clear();
            if (c == U'\r' && i + 1 < text.size() && text[i + 1] == U'\n') ++i;
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) lines.push_back(std::move(current));
    return lines;
}

std::string utf8(U32View text) { return core::encodeUtf8(text); }

// line[a:b] (clamped, as Python slices)
U32View slice(U32View line, std::size_t a, std::size_t b) {
    if (a >= line.size()) return {};
    return line.substr(a, b - a);
}

std::string stripped(U32View text) { return core::pythonStrip(utf8(text)); }
std::string upper(std::string_view text) { return io::pythonUpper(text); }

bool startsWith(U32View text, U32View prefix) { return text.substr(0, prefix.size()) == prefix; }
bool startsWith(std::string_view text, std::string_view prefix) { return text.substr(0, prefix.size()) == prefix; }

bool isAtomRecord(U32View rec) { return rec == U"ATOM  " || rec == U"HETATM"; }

// line.ljust(54)
void pad(U32& line) {
    if (line.size() < 54) line.resize(54, U' ');
}

// (line[21], line[22:27]) of a padded line
U32 residueKey(U32View line) { return U32(line.substr(21, 6)); }

// a (MDATK 0.0.13 nucleotide_keys): the residues with sugar atoms (a primed or '*' name), first model
std::set<U32> nucleotideKeys(const std::vector<U32>& lines) {
    std::set<U32> keys;
    for (const U32& raw : lines) {
        if (startsWith(raw, U"ENDMDL")) break;
        if (!isAtomRecord(slice(raw, 0, 6))) continue;
        const U32View name = slice(raw, 12, 16);
        if (name.find(U'\'') != U32View::npos || name.find(U'*') != U32View::npos) {
            U32 line = raw;
            pad(line);  // prepare()'s key, also for a line that ends before column 27
            keys.insert(residueKey(line));
        }
    }
    return keys;
}

// is_hydrogen(line) of a padded line; e: without an element column, the residue may decide
bool isHydrogen(U32View line, std::string_view upperResname) {
    const std::string element = line.size() >= 78 ? stripped(line.substr(76, 2)) : std::string();
    if (!element.empty()) {
        const std::string e = upper(element);
        return e == "H" || e == "D";
    }
    const std::string name = stripped(line.substr(12, 4));
    if (const auto* entry = core::detail::tables::residueAtomElement(upperResname, upper(name))) {
        return entry->element == "H" || entry->element == "D";
    }
    const std::size_t digits = name.find_first_not_of("0123456789");
    const std::string first = upper(digits == std::string::npos ? std::string() : name.substr(digits));
    return startsWith(first, "H") || startsWith(first, "D");
}

}  // namespace

bool isPrepWater(std::string_view upperName) { return isWater(upperName); }

PrepResult prepareForTleap(std::string_view bytes, const PrepOptions& options) {
    const std::vector<U32> lines = readLines(bytes);
    const std::set<U32> nucleotides = nucleotideKeys(lines);
    PrepResult result;
    PrepStats& stats = result.stats;
    std::vector<std::string>& out = result.lines;
    for (const U32& raw : lines) {  // c: the note of an empty slot (MDATK 0.0.12), anywhere in the file
        if (startsWith(raw, U"REMARK 951") && raw.find(U"empty slot") != U32::npos) {
            result.emptySlot = stripped(slice(raw, 11, raw.size()));
            break;
        }
    }
    std::optional<U32> prevKey;
    char32_t prevChain = 0;
    std::optional<std::int64_t> prevNum;
    bool pendingTer = false;
    bool firstResidue = false;
    const auto endsWithTer = [&out] { return !out.empty() && startsWith(std::string_view(out.back()), "TER"); };
    for (const U32& raw : lines) {
        const U32View rec = slice(raw, 0, 6);
        if (startsWith(rec, U"ENDMDL")) break;
        if (startsWith(rec, U"TER")) {
            pendingTer = true;
            continue;
        }
        if (!isAtomRecord(rec)) continue;
        U32 line = raw;
        pad(line);
        ++stats.records;
        const std::string resname = stripped(line.substr(17, 3));
        const std::string upperResname = upper(resname);
        if (options.stripWater && isWater(upperResname)) {
            ++stats.waters;
            continue;
        }
        if (options.dropVirtual && contains(kVirtual, upperResname)) {  // b: before the chain logic, no TER
            ++stats.virtualAtoms;
            continue;
        }
        const char32_t alt = line[16];  // f: the first location ("", "A" or "1") stays
        const bool blankAlt = core::isPythonSpace(alt);
        if (!blankAlt && alt != U'A' && alt != U'1') {
            ++stats.altlocs;
            continue;
        }
        const char32_t chain = line[21];
        std::optional<std::int64_t> num = core::tryPythonInt(utf8(line.substr(22, 4)));
        if (!num) num = prevNum;
        U32 key = residueKey(line);
        if (!prevKey || key != *prevKey) {
            const bool gap = options.gapTer && prevNum && num && *num != *prevNum && *num != *prevNum + 1;
            const bool newChain = !prevKey || chain != prevChain || pendingTer || gap;
            if (newChain) {
                if (!out.empty() && !endsWithTer()) out.emplace_back("TER");
                ++stats.chains;
            }
            firstResidue = newChain;
            pendingTer = false;
            prevKey = std::move(key);
            prevChain = chain;
            prevNum = num;
        }
        if (options.stripH && isHydrogen(line, upperResname)) {
            ++stats.hydrogens;
            continue;
        }
        const std::string name = upper(stripped(line.substr(12, 4)));
        if (options.strip5p && firstResidue && contains(kPhosphate, name) &&
            nucleotides.count(residueKey(line)) > 0) {  // a
            ++stats.phosphates;
            continue;
        }
        if (options.rename) {
            for (const Rename& r : kResnames) {
                if (r.from == upperResname) {
                    line.replace(17, 3, U32{U' ', U' ', r.to});
                    break;
                }
            }
        }
        if (!blankAlt) line[16] = U' ';  // f
        if (upperResname == reference::protonatedCytidine().code) {  // i: kept as CH, reported
            const std::string chainText = stripped(line.substr(21, 1));
            const std::string where = (chainText.empty() ? "_" : chainText) + ":" + stripped(line.substr(22, 5));
            if (std::find(result.protonated.begin(), result.protonated.end(), where) == result.protonated.end()) {
                result.protonated.push_back(where);
            }
        }
        out.push_back(core::pythonRstrip(utf8(line)));
        ++stats.atoms;
    }
    if (!out.empty() && !endsWithTer()) out.emplace_back("TER");
    out.emplace_back("END");
    return result;
}

std::string prepText(const PrepResult& result) {
    std::string text;
    for (std::size_t i = 0; i < result.lines.size(); ++i) {
        if (i) text += '\n';
        text += result.lines[i];
    }
    return text + '\n';
}

namespace {

std::string removedCounts(const PrepStats& s) {
    std::string text = std::to_string(s.hydrogens) + " hydrogens, " + std::to_string(s.phosphates) +
                       " 5'-phosphate atoms, " + std::to_string(s.waters) + " water atoms";
    if (s.virtualAtoms) text += ", " + std::to_string(s.virtualAtoms) + " atoms of Rosetta virtual residues";
    if (s.altlocs) text += ", " + std::to_string(s.altlocs) + " alternate-location atoms";
    return text;
}

}  // namespace

std::string prepSummary(std::string_view output, const PrepStats& stats) {
    return std::string(output) + ": " + std::to_string(stats.atoms) + " atoms in " + std::to_string(stats.chains) +
           " chain(s); removed " + removedCounts(stats);
}

std::optional<std::string> prepProtonatedWarning(const PrepResult& result) {
    if (result.protonated.empty()) return std::nullopt;
    const std::string code(reference::protonatedCytidine().code);
    std::string where;
    for (std::size_t k = 0; k < result.protonated.size() && k < 8; ++k) {
        where += (k ? ", " : "") + result.protonated[k];
    }
    return "WARNING: kept " + std::to_string(result.protonated.size()) + " N3-protonated cytidine(s) " + code +
           " (C+): " + where + (result.protonated.size() > 8 ? " ..." : "") + "; tleap needs a unit named " + code +
           " (AmberTools' RNA libraries have none)";
}

std::optional<std::string> prepError(std::string_view input, const PrepResult& result) {
    if (result.stats.atoms) return std::nullopt;
    const std::string path(input);
    if (!result.emptySlot.empty()) {
        return path + " is an empty slot of a model check (" + result.emptySlot + "): no model to build";
    }
    if (!result.stats.records) return "no atoms found in " + path;
    return "no atoms left in " + path + ": all " + std::to_string(result.stats.records) +
           " atom records were removed (" + removedCounts(result.stats) + ")";
}

}  // namespace mdbridge::chem
