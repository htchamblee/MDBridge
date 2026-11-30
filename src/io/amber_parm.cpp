// Amber parameter files as text (amber_parm.hpp).
#include "mdbridge/io/amber_parm.hpp"

#include <string>
#include <vector>

#include "amber_text.hpp"
#include "mdbridge/core/errors.hpp"

namespace mdbridge::io::amber {

namespace {
using detail::U32;
using detail::toU32;
using detail::toUtf8;
}  // namespace

std::string_view termSectionName(TermKind kind) {
    switch (kind) {
        case TermKind::Bond:
            return "BOND";
        case TermKind::Angle:
            return "ANGLE";
        case TermKind::Dihedral:
            return "DIHE";
        case TermKind::Improper:
            return "IMPROPER";
    }
    return "";
}

std::size_t termKeyWidth(TermKind kind) {
    switch (kind) {
        case TermKind::Bond:
            return 5;
        case TermKind::Angle:
            return 8;
        case TermKind::Dihedral:
        case TermKind::Improper:
            return 11;
    }
    return 0;
}

std::vector<std::string> termTypes(std::string_view line, TermKind kind) {
    std::vector<std::string> types;
    for (const U32& part : detail::amber::splitOn(detail::slice(toU32(line), 0, termKeyWidth(kind)), U'-')) {
        types.push_back(toUtf8(detail::strip(part)));
    }
    return types;
}

std::string termKey(const std::vector<std::string>& types) {
    std::string out;
    for (std::size_t i = 0; i < types.size(); ++i) {
        if (i > 0) {
            out += '-';
        }
        out += toUtf8(detail::ljust(toU32(types[i]), 2));
    }
    return out;
}

std::vector<TermGroup> groupTerms(std::span<const std::string> lines, TermKind kind) {
    std::vector<TermGroup> groups;
    for (const std::string& line : lines) {
        std::vector<std::string> types = termTypes(line, kind);
        if (!groups.empty() && groups.back().types == types && kind == TermKind::Dihedral) {
            groups.back().lines.push_back(line);
        } else {
            groups.push_back(TermGroup{std::move(types), {line}});
        }
    }
    return groups;
}

const std::vector<std::string>& ParmBlocks::terms(TermKind kind) const {
    switch (kind) {
        case TermKind::Bond:
            return bond;
        case TermKind::Angle:
            return angle;
        case TermKind::Dihedral:
            return dihedral;
        case TermKind::Improper:
            break;
    }
    return improper;
}

ParmBlocks readParmBlocks(std::string_view text, std::string_view name) {
    // cp_retype.py _parm_sections: blocks of non-blank lines; a blank line after a block starts the next
    std::vector<std::vector<std::string>> blocks(1);
    const std::vector<U32> lines = detail::amber::splitlines(toU32(text));
    for (std::size_t i = 1; i < lines.size(); ++i) {
        if (!detail::strip(lines[i]).empty()) {
            blocks.back().push_back(toUtf8(lines[i]));
        } else if (!blocks.back().empty()) {
            blocks.emplace_back();
        }
    }
    if (blocks.size() < 5) {  // MDATK: IndexError, "list index out of range"
        std::size_t found = 0;
        for (const auto& block : blocks) {
            found += block.empty() ? 0 : 1;
        }
        throw core::ValueError(std::string(name) + ": " + std::to_string(found) +
                               " of the blocks MASS, BOND, ANGLE, DIHE and IMPROPER (separated by blank lines) "
                               "found; not an Amber parm*.dat file");
    }
    ParmBlocks out;
    out.mass = blocks[0];
    if (!blocks[1].empty()) {
        out.hydrophilic = blocks[1].front();
        out.bond.assign(blocks[1].begin() + 1, blocks[1].end());
    }
    out.angle = blocks[2];
    out.dihedral = blocks[3];
    out.improper = blocks[4];
    for (std::size_t i = 5; i < blocks.size(); ++i) {
        if (!blocks[i].empty()) {
            out.rest.push_back(blocks[i]);
        }
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> polarizabilityRows(std::string_view text) {
    std::vector<std::pair<std::string, std::string>> rows;
    for (const U32& line : detail::amber::splitlines(toU32(text))) {
        const std::vector<U32> words = detail::split(line);
        if (words.size() >= 2) {
            rows.emplace_back(toUtf8(words[0]), toUtf8(words[1]));
        }
    }
    return rows;
}

}  // namespace mdbridge::io::amber
