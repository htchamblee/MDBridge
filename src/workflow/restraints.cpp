// Helix-preserving DISANG restraints (restraints.hpp): MDATK v0.0.4.1's restraint_pairs,
// restraint_window and scripts/helix_dist.py, ported.

#include "mdbridge/workflow/restraints.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>

#include "mdbridge/core/errors.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/text.hpp"
#include "mdbridge/workflow/text.hpp"

namespace mdbridge::workflow::restraints {

namespace {

bool isWobble(std::string_view type) {
    const std::span<const std::string_view> wobble = rna::wobble();
    return std::find(wobble.begin(), wobble.end(), type) != wobble.end();
}

// Python's int(text) for the decimal integers of a parm7 (surrounding white space, a sign, digits
// with single underscores between them); ValueError with Python's message otherwise.
std::int64_t pythonInt(const std::string& text) {
    const std::string body = core::pythonStrip(text);
    std::size_t k = 0;
    bool negative = false;
    if (k < body.size() && (body[k] == '+' || body[k] == '-')) {
        negative = body[k] == '-';
        ++k;
    }
    std::int64_t value = 0;
    bool digits = false;
    bool ok = k < body.size();
    for (; ok && k < body.size(); ++k) {
        const char c = body[k];
        if (c >= '0' && c <= '9') {
            if (value > (INT64_MAX - (c - '0')) / 10) {
                ok = false;  // beyond what a residue pointer can be
                break;
            }
            value = value * 10 + (c - '0');
            digits = true;
        } else if (c == '_' && digits && k + 1 < body.size() && body[k + 1] >= '0' && body[k + 1] <= '9') {
            continue;
        } else {
            ok = false;
        }
    }
    if (!ok || !digits) {
        throw core::ValueError("invalid literal for int() with base 10: " + core::pythonStringRepr(text));
    }
    return negative ? -value : value;
}

constexpr std::string_view kSections[] = {"ATOM_NAME", "RESIDUE_LABEL", "RESIDUE_POINTER"};

std::string atomIndexError(std::int64_t resnum, const std::string& label, const std::string& atom,
                           const std::vector<std::int64_t>& hits) {
    std::string list = "[";
    for (std::size_t k = 0; k < hits.size(); ++k) {
        list += (k ? ", " : "") + std::to_string(hits[k]);
    }
    return "residue " + std::to_string(resnum) + " (" + label + ") atom " + atom + ": found " + list + "]";
}

// helix_dist.atom_index: the 1-based index of the one atom `atom` of residue `resnum`
std::int64_t atomIndex(const Parm7Names& t, std::int64_t resnum, const std::string& atom) {
    const auto count = static_cast<std::int64_t>(t.pointers.size());
    if (resnum < 1 || resnum > count) {
        throw core::ValueError("residue " + std::to_string(resnum) + " does not exist (the topology has " +
                               std::to_string(count) + " residues)");
    }
    const std::int64_t start = t.pointers[static_cast<std::size_t>(resnum - 1)] - 1;
    const std::int64_t end = resnum < count ? t.pointers[static_cast<std::size_t>(resnum)] - 1
                                            : static_cast<std::int64_t>(t.names.size());
    std::vector<std::int64_t> hits;
    // range(start, end) over names[i]: a negative start counts from the end as Python's indexing does
    const auto n = static_cast<std::int64_t>(t.names.size());
    for (std::int64_t i = start; i < end; ++i) {
        const std::int64_t at = i < 0 ? i + n : i;
        if (at < 0 || at >= n) {
            throw core::ValueError("list index out of range");
        }
        if (t.names[static_cast<std::size_t>(at)] == atom) {
            hits.push_back(i + 1);
        }
    }
    if (hits.size() != 1) {
        if (resnum > static_cast<std::int64_t>(t.labels.size())) {
            throw core::ValueError("list index out of range");  // labels[resnum - 1] of MDATK's message
        }
        throw core::ValueError(atomIndexError(resnum, t.labels[static_cast<std::size_t>(resnum - 1)], atom, hits));
    }
    return hits.front();
}

}  // namespace

std::pair<std::vector<rna::TypedPair>, std::vector<Issue>> restraintPairs(const rna::Model& model, const Settings& s) {
    auto [keep, skip] = rna::classifyPairs(model, s.wobble);
    std::vector<Issue> issues;
    if (!skip.empty()) {
        std::set<std::string> kinds;
        bool wobble = false;
        for (const rna::TypedPair& p : skip) {
            kinds.insert(p.type);
            wobble = wobble || isWobble(p.type);
        }
        std::string message = std::to_string(skip.size()) + " base pair(s) not restrained (";
        bool first = true;
        for (const std::string& kind : kinds) {
            message += (first ? "" : ", ") + kind;
            first = false;
        }
        message += ")";
        if (wobble && !s.wobble) {
            message += "; tick 'Restrain G·U wobble pairs' to include G·U";
        }
        issues.push_back(makeIssue(kInfo, message, {wobble ? "wobble" : "dotbracket"}));
    }
    if (keep.empty()) {
        issues.push_back(makeIssue(kWarning, "the secondary structure contains no restrainable base pairs", {"dotbracket"}));
    }
    if (s.r1 > s.r2 || s.r2 > s.r3 || s.r3 > s.r4) {
        issues.push_back(makeIssue(kError, "restraint distances must satisfy r1 ≤ r2 ≤ r3 ≤ r4",
                                   {"r1", "r2", "r3", "r4"}));
    }
    return {std::move(keep), std::move(issues)};
}

std::string restraintWindow(const Settings& s) {
    return "r1=" + text::fortranFloat(s.r1) + ", r2=" + text::fortranFloat(s.r2) + ", r3=" + text::fortranFloat(s.r3) +
           ", r4=" + text::fortranFloat(s.r4) + ", rk2=" + text::fortranFloat(s.rk2) +
           ", rk3=" + text::fortranFloat(s.rk3) + ",";
}

Parm7Names parseParm7Names(std::string_view text, std::string_view path) {
    // the sections by name, in the order MDATK's dict would hold them (only presence matters)
    std::vector<std::pair<std::string, std::vector<std::string>>> data;
    std::string current;
    std::size_t width = 4;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        const std::string_view line = text.substr(start, end == std::string_view::npos ? std::string_view::npos
                                                                                       : end + 1 - start);
        start = end == std::string_view::npos ? text.size() : end + 1;
        if (line.rfind("%FLAG", 0) == 0) {
            const std::string name = core::pythonStrip(line.substr(5));
            current = std::find(std::begin(kSections), std::end(kSections), name) != std::end(kSections) ? name : "";
            if (!current.empty()) {
                auto found = std::find_if(data.begin(), data.end(), [&](const auto& d) { return d.first == current; });
                if (found == data.end()) {
                    data.emplace_back(current, std::vector<std::string>{});
                } else {
                    found->second.clear();
                }
            }
            continue;
        }
        if (line.rfind("%FORMAT", 0) == 0) {
            const std::size_t open = line.find('(');
            const std::size_t close = line.find(')');
            if (open == std::string_view::npos || close == std::string_view::npos) {
                throw core::ValueError("substring not found");
            }
            const std::string_view fmt = close > open ? line.substr(open + 1, close - open - 1) : std::string_view();
            std::size_t pos = 0;
            while (pos < fmt.size() && !((fmt[pos] >= 'A' && fmt[pos] <= 'Z') || (fmt[pos] >= 'a' && fmt[pos] <= 'z'))) {
                ++pos;
            }
            if (pos == fmt.size()) {  // MDATK: StopIteration (an internal error of the step)
                throw core::ValueError(std::string(path) + ": a %FORMAT line without a field type: " +
                                       core::pythonRstrip(line));
            }
            const std::string_view rest = fmt.substr(pos + 1);
            const std::int64_t parsed = pythonInt(std::string(rest.substr(0, rest.find('.'))));
            if (parsed == 0) {
                throw core::ValueError("range() arg 3 must not be zero");
            }
            if (parsed < 0) {  // range(0, n, negative) is empty: MDATK reads no cells
                width = 0;
            } else {
                width = static_cast<std::size_t>(parsed);
            }
            continue;
        }
        if (current.empty() || line.rfind('%', 0) == 0) {
            continue;
        }
        std::string_view body = line;
        if (!body.empty() && body.back() == '\n') {
            body.remove_suffix(1);
        }
        auto& cells = std::find_if(data.begin(), data.end(), [&](const auto& d) { return d.first == current; })->second;
        if (width == 0) {
            continue;
        }
        const std::u32string codes = core::decodeUtf8(body);
        for (std::size_t k = 0; k < codes.size(); k += width) {
            cells.push_back(core::encodeUtf8(std::u32string_view(codes).substr(k, width)));
        }
    }
    std::vector<std::string> missing;
    for (const std::string_view section : kSections) {
        if (std::none_of(data.begin(), data.end(), [&](const auto& d) { return d.first == section; })) {
            missing.emplace_back(section);
        }
    }
    if (!missing.empty()) {
        std::string list;
        for (std::size_t k = 0; k < missing.size(); ++k) {
            list += (k ? ", " : "") + missing[k];
        }
        throw core::ValueError(std::string(path) + ": not an Amber topology (missing " + list + ")");
    }
    const auto cellsOf = [&](std::string_view section) -> const std::vector<std::string>& {
        return std::find_if(data.begin(), data.end(), [&](const auto& d) { return d.first == section; })->second;
    };
    Parm7Names out;
    for (const std::string& cell : cellsOf("ATOM_NAME")) {
        out.names.push_back(core::pythonStrip(cell));
    }
    for (const std::string& cell : cellsOf("RESIDUE_LABEL")) {
        std::string label = core::pythonStrip(cell);
        if (!label.empty()) {
            out.labels.push_back(std::move(label));
        }
    }
    for (const std::string& cell : cellsOf("RESIDUE_POINTER")) {
        if (!core::pythonStrip(cell).empty()) {
            out.pointers.push_back(pythonInt(cell));
        }
    }
    return out;
}

Parm7Names readParm7Names(const std::string& path) {
    const std::filesystem::path file = core::pathFromUtf8(path);
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        std::error_code error;
        const bool exists = std::filesystem::exists(file, error);
        throw std::filesystem::filesystem_error(
            "open", file, std::make_error_code(exists ? std::errc::permission_denied : std::errc::no_such_file_or_directory));
    }
    std::ostringstream bytes;
    bytes << in.rdbuf();
    // universal newlines: \r\n and \r read as \n
    const std::string raw = bytes.str();
    std::string text;
    text.reserve(raw.size());
    for (std::size_t k = 0; k < raw.size(); ++k) {
        if (raw[k] == '\r') {
            text += '\n';
            if (k + 1 < raw.size() && raw[k + 1] == '\n') {
                ++k;
            }
        } else {
            text += raw[k];
        }
    }
    return parseParm7Names(text, path);
}

std::string baseLetter(std::string_view label) {
    std::string letter = core::pythonStrip(label);
    for (char& c : letter) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    while (!letter.empty() && letter.back() >= '0' && letter.back() <= '9') {
        letter.pop_back();
    }
    if (letter.size() > 1 && letter.back() == 'N') {
        letter.pop_back();
    }
    if (letter.size() > 1 && (letter.front() == 'R' || letter.front() == 'L' || letter.front() == 'D')) {
        letter.erase(letter.begin());
    }
    return letter;
}

std::string restraintText(const Parm7Names& topology, std::span<const rna::TypedPair> pairs, std::string_view window,
                          std::int64_t offset) {
    std::vector<std::string> lines;
    const auto labelCount = static_cast<std::int64_t>(topology.labels.size());
    for (const rna::TypedPair& pair : pairs) {
        const std::int64_t ra = pair.i + offset;
        const std::int64_t rb = pair.j + offset;
        if (pair.type.size() < 2) {
            throw core::ValueError("string index out of range");
        }
        for (const auto& [res, letter] : {std::pair{ra, pair.type[0]}, std::pair{rb, pair.type[1]}}) {
            if (1 <= res && res <= labelCount &&
                baseLetter(topology.labels[static_cast<std::size_t>(res - 1)]) != std::string(1, letter)) {
                throw core::ValueError("residue " + std::to_string(res) + " is " +
                                       topology.labels[static_cast<std::size_t>(res - 1)] +
                                       " in the topology but the secondary structure expects " + std::string(1, letter) +
                                       ": check the sequence and residue offset");
            }
        }
        const auto& types = rna::hbondAtoms();
        const auto bonds = std::find_if(types.begin(), types.end(), [&](const rna::HbondType& t) { return t.type == pair.type; });
        if (bonds == types.end()) {
            throw std::out_of_range(core::pythonStringRepr(pair.type));  // bonds[kind]: KeyError
        }
        for (const auto& [an, bn] : bonds->atoms) {
            const std::int64_t ia = atomIndex(topology, ra, std::string(an));
            const std::int64_t ib = atomIndex(topology, rb, std::string(bn));
            lines.push_back("# " + std::to_string(ra) + " " + std::string(an) + " -- " + std::to_string(rb) + " " +
                            std::string(bn));
            lines.emplace_back("&rst");
            lines.push_back(" iat=" + std::to_string(ia) + "," + std::to_string(ib) + ",");
            lines.push_back(" " + std::string(window));
            lines.emplace_back("&end");
        }
    }
    std::string out;
    for (std::size_t k = 0; k < lines.size(); ++k) {
        out += (k ? "\n" : "") + lines[k];
    }
    return lines.empty() ? out : out + "\n";
}

}  // namespace mdbridge::workflow::restraints
