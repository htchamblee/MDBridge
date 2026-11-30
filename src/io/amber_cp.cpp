// cp_retype.py of MDATK 0.0.4.1 (MDATK's own code, ported; unchanged to 0.1.2): the CP phosphate library
// and frcmod (amber_helpers.hpp).
#include <array>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "amber_text.hpp"
#include "mdbridge/core/errors.hpp"
#include "mdbridge/io/amber_helpers.hpp"
#include "mdbridge/io/amber_off.hpp"
#include "mdbridge/io/amber_parm.hpp"

namespace mdbridge::io::amber::cp {

namespace {

using detail::U32;
using detail::toU32;
using detail::toUtf8;
namespace text = detail::amber;

// data/sources/nbfix/cp_types.tsv (Steinbrecher, Latzer & Case, J. Chem. Theory Comput. 8, 4405 (2012),
// Table 1; the masses and polarizabilities of O2 / OS), checked by tests/io/test_amber_files.cpp
constexpr std::array<CpType, 2> kTypes{{
    {"OP", "O2", 1.7493, 0.2100, "16.00", "0.434"},
    {"OR", "OS", 1.7718, 0.1700, "16.00", "0.465"},
}};

// RETYPE: the atoms that take a CP type, by name and their parm10 type
struct Retype {
    std::string_view name;
    std::string_view type;
    std::string_view cp;
};
constexpr std::array<Retype, 4> kRetype{{
    {"OP1", "O2", "OP"},
    {"OP2", "O2", "OP"},
    {"O5'", "OS", "OR"},
    {"O3'", "OS", "OR"},
}};

const CpType* substitute(std::string_view type) {
    for (const CpType& t : kTypes) {
        if (t.replaces == type) {
            return &t;
        }
    }
    return nullptr;
}

// _variants: the types with every non-empty choice of their O2 / OS replaced, choices of fewer first,
// each size in itertools.combinations order
std::vector<std::vector<std::string>> variants(const std::vector<std::string>& types) {
    std::vector<std::size_t> idx;
    for (std::size_t i = 0; i < types.size(); ++i) {
        if (substitute(types[i])) {
            idx.push_back(i);
        }
    }
    std::vector<std::vector<std::string>> out;
    for (std::size_t k = 1; k <= idx.size(); ++k) {
        std::vector<std::size_t> pick(k);
        for (std::size_t j = 0; j < k; ++j) {
            pick[j] = j;
        }
        for (;;) {
            std::vector<std::string> var = types;
            for (const std::size_t j : pick) {
                var[idx[j]] = std::string(substitute(types[idx[j]])->type);
            }
            out.push_back(std::move(var));
            // the next combination of k of idx.size() positions
            std::size_t j = k;
            while (j > 0 && pick[j - 1] == idx.size() - k + (j - 1)) {
                --j;
            }
            if (j == 0) {
                break;
            }
            ++pick[j - 1];
            for (std::size_t m = j; m < k; ++m) {
                pick[m] = pick[m - 1] + 1;
            }
        }
    }
    return out;
}

std::string fixed4(double x) { return detail::fixed(x, 0, 4); }

}  // namespace

std::span<const CpType> cpTypes() { return kTypes; }

Retyped retypeLibrary(std::string_view libraryText) {
    Retyped out;
    std::vector<U32> lines;
    bool inAtoms = false;
    for (U32& line : text::splitlines(toU32(libraryText))) {
        if (!line.empty() && line.front() == U'!') {
            inAtoms = offIsAtomTable(toUtf8(line));
            lines.push_back(std::move(line));
            continue;
        }
        if (inAtoms) {
            std::vector<std::string> parts = offSplitQuoted(toUtf8(line));
            if (parts.size() >= 5) {
                for (const Retype& r : kRetype) {
                    if (parts[1] == r.name && parts[3] == r.type) {
                        parts[3] = std::string(r.cp);
                        ++(r.cp == "OP" ? out.op : out.or_);
                        line = toU32(offJoinQuoted(parts));
                        break;
                    }
                }
            }
        }
        lines.push_back(std::move(line));
    }
    out.text = toUtf8(text::join(lines, U"\n")) + "\n";
    return out;
}

CpTerms cpTerms(std::string_view parmText) {
    const ParmBlocks blocks = readParmBlocks(parmText);
    CpTerms out;
    for (const TermKind kind : {TermKind::Bond, TermKind::Angle, TermKind::Dihedral, TermKind::Improper}) {
        const std::size_t width = termKeyWidth(kind);
        std::set<std::vector<std::string>> seen;
        std::vector<std::string>& lines = kind == TermKind::Bond       ? out.bond
                                          : kind == TermKind::Angle    ? out.angle
                                          : kind == TermKind::Dihedral ? out.dihedral
                                                                       : out.improper;
        for (const TermGroup& group : groupTerms(blocks.terms(kind), kind)) {
            for (const std::vector<std::string>& var : variants(group.types)) {
                const std::vector<std::string> reversed(var.rbegin(), var.rend());
                if (seen.count(var) != 0 || seen.count(reversed) != 0) {
                    continue;
                }
                seen.insert(var);
                const std::string head = termKey(var);
                for (const std::string& line : group.lines) {
                    lines.push_back(head + toUtf8(detail::slice(toU32(line), width)));
                }
            }
        }
    }
    return out;
}

std::string frcmodText(std::string_view parmText) {
    const CpTerms terms = cpTerms(parmText);
    std::vector<std::string> lines{"CP phosphate oxygen types OP / OR (Steinbrecher, Latzer & Case, JCTC 8, 4405 "
                                   "(2012)) with the parm10.dat bonded terms of O2 / OS",
                                   "MASS"};
    for (const CpType& t : kTypes) {
        lines.push_back(std::string(t.type) + "  " + std::string(t.mass) + "         " + std::string(t.polarizability));
    }
    lines.emplace_back();
    const std::pair<std::string_view, const std::vector<std::string>*> sections[] = {
        {"BOND", &terms.bond}, {"ANGLE", &terms.angle}, {"DIHE", &terms.dihedral}, {"IMPROPER", &terms.improper}};
    for (const auto& [name, body] : sections) {
        lines.emplace_back(name);
        lines.insert(lines.end(), body->begin(), body->end());
        lines.emplace_back();
    }
    lines.emplace_back("NONB");
    for (const CpType& t : kTypes) {
        lines.push_back("  " + std::string(t.type) + "       " + fixed4(t.rminHalf) + "  " + fixed4(t.epsilon));
    }
    lines.emplace_back();
    lines.emplace_back();
    std::string out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        out += (i > 0 ? "\n" : "") + lines[i];
    }
    return out;
}

std::string polTable(std::string_view polText) {
    const std::vector<std::pair<std::string, std::string>> rows = polarizabilityRows(polText);
    std::vector<std::string> extra;
    for (const CpType& t : kTypes) {
        const std::string* value = nullptr;  // the dict of the rows: the last row of a type
        for (const auto& [type, v] : rows) {
            if (type == t.replaces) {
                value = &v;
            }
        }
        if (value) {
            extra.push_back(toUtf8(detail::ljust(toU32(t.type), 6)) + *value + "    CP type, value of " +
                            std::string(t.replaces));
        }
    }
    std::string_view head = polText;
    while (!head.empty() && head.back() == '\n') {
        head.remove_suffix(1);
    }
    std::string out(head);
    out += '\n';
    for (std::size_t i = 0; i < extra.size(); ++i) {
        out += (i > 0 ? "\n" : "") + extra[i];
    }
    out += '\n';
    return out;
}

std::vector<std::string> amberFiles() {
    return {"dat/leap/lib/RNA.lib", "dat/leap/parm/parm10.dat", "dat/leap/parm/lj_1264_pol.dat"};
}

HelperRun run(std::string_view amberhome, std::string_view outputDir) {
    HelperRun result;
    const std::string out(outputDir);
    const std::string leap = text::joinPath(text::joinPath(amberhome, "dat"), "leap");
    Retyped lib;
    try {
        lib = retypeLibrary(toUtf8(text::readText(text::joinPath(text::joinPath(leap, "lib"), "RNA.lib"))));
        const std::string frcmod =
            frcmodText(toUtf8(text::readText(text::joinPath(text::joinPath(leap, "parm"), "parm10.dat"))));
        if (lib.op == 0 || lib.or_ == 0) {
            throw core::ValueError("RNA.lib has no O2 / OS phosphate oxygens to retype ({'OP': " +
                                   std::to_string(lib.op) + ", 'OR': " + std::to_string(lib.or_) + "})");
        }
        text::makedirs(out);
        for (const auto& [name, body] : {std::pair<std::string, const std::string*>{"RNA_CP.lib", &lib.text},
                                         std::pair<std::string, const std::string*>{"frcmod.cp", &frcmod}}) {
            const std::string path = text::joinPath(out, name);
            text::writeText(path, *body);
            result.written.push_back(path);
        }
        const std::string pol = text::joinPath(text::joinPath(leap, "parm"), "lj_1264_pol.dat");
        if (text::isFile(pol)) {
            const std::string table = polTable(toUtf8(text::readText(pol)));
            const std::string path = text::joinPath(out, "lj_1264_pol_cp.dat");
            text::writeText(path, table);
            result.written.push_back(path);
        }
    } catch (const text::FileError& error) {
        result.status = 1;
        result.messages = std::string("ERROR: ") + error.what() + "\n";
        return result;
    } catch (const core::ValueError& error) {
        result.status = 1;
        result.messages = std::string("ERROR: ") + error.what() + "\n";
        return result;
    }
    result.messages = out + ": RNA_CP.lib (" + std::to_string(lib.op) + " OP, " + std::to_string(lib.or_) +
                      " OR atoms) and frcmod.cp written\n";
    return result;
}

}  // namespace mdbridge::io::amber::cp
