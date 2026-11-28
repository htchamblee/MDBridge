// RNA sequences and secondary structures (rna.hpp; a port of MDATK's mdatk/workflows/rna.py).

#include "mdbridge/workflow/rna.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>

#include "mdbridge/core/text.hpp"
#include "mdbridge/workflow/tables.hpp"

namespace mdbridge::workflow::rna {

namespace {

bool isAsciiAlnum(char32_t c) {
    return (c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z') || (c >= U'0' && c <= U'9');
}

bool isSeparatorOrSpace(char32_t c) {  // [\s&+,]
    return core::isPythonSpace(c) || c == U'&' || c == U'+' || c == U',';
}

std::u32string strip(std::u32string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && core::isPythonSpace(text[begin])) {
        ++begin;
    }
    while (end > begin && core::isPythonSpace(text[end - 1])) {
        --end;
    }
    return std::u32string(text.substr(begin, end - begin));
}

std::vector<std::u32string> splitlines(std::u32string_view text) {
    std::vector<std::u32string> lines;
    for (const std::string& line : core::pythonSplitlines(core::encodeUtf8(text))) {
        lines.push_back(core::decodeUtf8(line));
    }
    return lines;
}

// _CHAIN_PREFIX = ^\s*([A-Za-z0-9])\s*:\s*(.*)$ : the chain id and the rest
struct Prefixed {
    char32_t id = 0;
    std::u32string rest;
};

std::optional<Prefixed> chainPrefix(std::u32string_view line) {
    std::size_t at = 0;
    while (at < line.size() && core::isPythonSpace(line[at])) {
        ++at;
    }
    if (at >= line.size() || !isAsciiAlnum(line[at])) {
        return std::nullopt;
    }
    Prefixed out;
    out.id = line[at++];
    while (at < line.size() && core::isPythonSpace(line[at])) {
        ++at;
    }
    if (at >= line.size() || line[at] != U':') {
        return std::nullopt;
    }
    ++at;
    while (at < line.size() && core::isPythonSpace(line[at])) {
        ++at;
    }
    out.rest = std::u32string(line.substr(at));
    return out;
}

// re.split(r"\s+(?=[A-Za-z0-9]\s*:)", text): splits at the runs of white space that are followed by a
// chain id and a colon
std::vector<std::u32string> splitBeforeChainIds(std::u32string_view text) {
    std::vector<std::u32string> tokens;
    std::size_t tokenStart = 0;
    std::size_t at = 0;
    while (at < text.size()) {
        if (!core::isPythonSpace(text[at])) {
            ++at;
            continue;
        }
        std::size_t end = at;
        while (end < text.size() && core::isPythonSpace(text[end])) {
            ++end;
        }
        bool split = false;
        if (end < text.size() && isAsciiAlnum(text[end])) {
            std::size_t look = end + 1;
            while (look < text.size() && core::isPythonSpace(text[look])) {
                ++look;
            }
            split = look < text.size() && text[look] == U':';
        }
        if (split) {
            tokens.emplace_back(text.substr(tokenStart, at - tokenStart));
            tokenStart = end;
        }
        at = end;
    }
    tokens.emplace_back(text.substr(tokenStart));
    return tokens;
}

// re.split(r"[\s&+,]+", text) without the empty pieces
std::vector<std::u32string> splitSeparators(std::u32string_view text) {
    std::vector<std::u32string> tokens;
    std::u32string token;
    for (const char32_t c : text) {
        if (isSeparatorOrSpace(c)) {
            if (!token.empty()) {
                tokens.push_back(std::move(token));
                token.clear();
            }
        } else {
            token += c;
        }
    }
    if (!token.empty()) {
        tokens.push_back(std::move(token));
    }
    return tokens;
}

// re.search(r"\b([A-Za-z0-9]):\d+", line): the chain id of a FASTA header
std::optional<char32_t> headerChain(std::u32string_view line) {
    for (std::size_t k = 0; k + 2 < line.size(); ++k) {
        if (isAsciiAlnum(line[k]) && (k == 0 || !core::isPythonWordCharacter(line[k - 1])) && line[k + 1] == U':' &&
            core::isPythonDigit(line[k + 2])) {
            return line[k];
        }
    }
    return std::nullopt;
}

// The chain ids given to chains without one, in order (RNA-02).
constexpr std::u32string_view kChainIds = U"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";

std::string utf8(char32_t c) {
    std::string out;
    core::appendUtf8(out, c);
    return out;
}

// sorted(set(text) - allowed) joined, by code point
std::string unexpected(std::u32string_view text, std::u32string_view allowed) {
    std::set<char32_t> bad;
    for (const char32_t c : text) {
        if (allowed.find(c) == std::u32string_view::npos) {
            bad.insert(c);
        }
    }
    std::string out;
    for (const char32_t c : bad) {
        core::appendUtf8(out, c);
    }
    return out;
}

std::vector<std::pair<char32_t, std::u32string>> sequencePieces(const std::u32string& text) {
    std::vector<std::pair<char32_t, std::u32string>> pieces;  // id 0: none
    if (!text.empty() && text[0] == U'>') {
        char32_t chainId = 0;
        std::u32string buffer;
        for (const std::u32string& raw : splitlines(text)) {
            const std::u32string line = strip(raw);
            if (!line.empty() && line[0] == U'>') {
                if (!buffer.empty()) {
                    pieces.emplace_back(chainId, buffer);
                    buffer.clear();
                }
                chainId = headerChain(line).value_or(0);
            } else if (!line.empty()) {
                buffer += line;
            }
        }
        if (!buffer.empty()) {
            pieces.emplace_back(chainId, buffer);
        }
        return pieces;
    }
    for (const std::u32string& line : splitlines(text)) {
        if (strip(line).empty()) {
            continue;
        }
        if (chainPrefix(line)) {  // "A: GGCA" or "A:GGCA B:UGCC" on one line
            for (const std::u32string& token : splitBeforeChainIds(strip(line))) {
                if (const std::optional<Prefixed> prefixed = chainPrefix(token)) {
                    pieces.emplace_back(prefixed->id, prefixed->rest);
                } else {
                    pieces.emplace_back(0, token);
                }
            }
        } else {
            for (std::u32string& token : splitSeparators(strip(line))) {
                pieces.emplace_back(0, std::move(token));
            }
        }
    }
    return pieces;
}

}  // namespace

// --- tables --------------------------------------------------------------------------------------

const std::vector<HbondType>& hbondAtoms() {
    static const std::vector<HbondType> table = [] {
        std::vector<HbondType> out;
        for (const tables::HbondAtoms& row : tables::hbondAtoms()) {
            if (out.empty() || out.back().type != row.pair) {
                out.push_back(HbondType{row.pair, {}});
            }
            out.back().atoms.emplace_back(row.atom_i, row.atom_j);
        }
        return out;
    }();
    return table;
}

std::span<const std::string_view> canonical() {
    return tables::canonicalPairs();
}

std::span<const std::string_view> wobble() {
    return tables::wobblePairs();
}

// --- Model ------------------------------------------------------------------------------------------

std::string Model::sequence() const {
    std::string out;
    for (const Chain& chain : chains) {
        out += chain.sequence;
    }
    return out;
}

std::int64_t Model::length() const {
    std::int64_t n = 0;
    for (const Chain& chain : chains) {
        n += static_cast<std::int64_t>(chain.sequence.size());
    }
    return n;
}

char Model::base(std::int64_t number) const {
    const std::int64_t n = length();
    if (number < 1 || number > n) {
        throw RnaError("residue " + std::to_string(number) + " is not in the sequence (" + std::to_string(n) +
                       " residues)");
    }
    std::int64_t offset = number - 1;
    for (const Chain& chain : chains) {
        if (offset < static_cast<std::int64_t>(chain.sequence.size())) {
            return chain.sequence[static_cast<std::size_t>(offset)];
        }
        offset -= static_cast<std::int64_t>(chain.sequence.size());
    }
    throw RnaError("residue " + std::to_string(number) + " is not in the sequence");  // not reached
}

std::string Model::pairType(std::int64_t i, std::int64_t j) const {
    return std::string{base(i), base(j)};
}

const Chain& Model::chainOf(std::int64_t number) const {
    for (const Chain& chain : chains) {
        if (chain.start <= number && number <= chain.end()) {
            return chain;
        }
    }
    throw RnaError("no chain holds residue " + std::to_string(number));
}

std::vector<std::vector<Pair>> Model::stems() const {
    return rna::stems(pairs);
}

std::string Model::split(std::string_view text, std::string_view separator) const {
    const std::u32string codes = core::decodeUtf8(text);
    std::string out;
    bool first = true;
    for (const Chain& chain : chains) {
        if (!first) {
            out += separator;
        }
        first = false;
        // text[start - 1:end] (Python slices clamp)
        const auto n = static_cast<std::int64_t>(codes.size());
        const std::int64_t from = std::clamp<std::int64_t>(chain.start - 1, 0, n);
        const std::int64_t to = std::clamp<std::int64_t>(chain.end(), 0, n);
        if (to > from) {
            out += core::encodeUtf8(std::u32string_view(codes).substr(static_cast<std::size_t>(from),
                                                                      static_cast<std::size_t>(to - from)));
        }
    }
    return out;
}

std::string Model::ranges(std::span<const std::int64_t> numbers) const {
    std::string out;
    const std::set<std::int64_t> unique(numbers.begin(), numbers.end());
    for (const Chain& chain : chains) {
        std::vector<std::pair<std::int64_t, std::int64_t>> runs;
        for (const std::int64_t r : unique) {
            if (r < chain.start || r > chain.end()) {
                continue;
            }
            if (!runs.empty() && r == runs.back().second + 1) {
                runs.back().second = r;
            } else {
                runs.emplace_back(r, r);
            }
        }
        for (const auto& [lo, hi] : runs) {
            if (!out.empty()) {
                out += ' ';
            }
            out += chain.id + ":" + std::to_string(lo);
            if (hi > lo) {
                out += "-" + std::to_string(hi);
            }
        }
    }
    return out;
}

core::Value Model::toValue() const {
    core::Array chainValues;
    for (const Chain& chain : chains) {
        chainValues.emplace_back(core::Table{{"id", core::Value(chain.id)},
                                             {"sequence", core::Value(chain.sequence)},
                                             {"start", core::Value(chain.start)}});
    }
    core::Array pairValues;
    for (const auto& [i, j] : pairs) {
        pairValues.emplace_back(core::Array{core::Value(i), core::Value(j)});
    }
    return core::Value(core::Table{{"chains", core::Value(std::move(chainValues))},
                                   {"dotbracket", core::Value(dotbracket)},
                                   {"pairs", core::Value(std::move(pairValues))}});
}

Model Model::fromValue(const core::Value& value) {
    const auto bad = [](const std::string& what) {
        return RnaError("not an RNA model: " + what);
    };
    if (!value.isTable()) {
        throw bad("expected a table with chains, dotbracket and pairs");
    }
    Model model;
    if (const core::Value* chainValues = value.find("chains")) {
        const core::Array* list = chainValues->get<core::Array>();
        if (list == nullptr) {
            throw bad("chains is not a list");
        }
        for (const core::Value& entry : *list) {
            const core::Value* id = entry.find("id");
            const core::Value* sequence = entry.find("sequence");
            const core::Value* start = entry.find("start");
            if (id == nullptr || !id->isString() || sequence == nullptr || !sequence->isString() || start == nullptr ||
                start->get<std::int64_t>() == nullptr) {
                throw bad("a chain needs a string id and sequence and an integer start");
            }
            model.chains.push_back(Chain{*id->get<std::string>(), *sequence->get<std::string>(),
                                         *start->get<std::int64_t>()});
        }
    }
    if (const core::Value* text = value.find("dotbracket")) {
        if (!text->isString()) {
            throw bad("dotbracket is not a string");
        }
        model.dotbracket = *text->get<std::string>();
    }
    if (const core::Value* pairValues = value.find("pairs")) {
        const core::Array* list = pairValues->get<core::Array>();
        if (list == nullptr) {
            throw bad("pairs is not a list");
        }
        for (const core::Value& entry : *list) {
            const core::Array* pair = entry.get<core::Array>();
            if (pair == nullptr || pair->size() != 2 || (*pair)[0].get<std::int64_t>() == nullptr ||
                (*pair)[1].get<std::int64_t>() == nullptr) {
                throw bad("a pair is two residue numbers");
            }
            model.pairs.emplace_back(*(*pair)[0].get<std::int64_t>(), *(*pair)[1].get<std::int64_t>());
        }
    }
    return model;
}

// --- parsers ---------------------------------------------------------------------------------------

std::vector<Chain> parseSequence(std::string_view text, std::string_view firstChain) {
    const std::u32string stripped = strip(core::decodeUtf8(text));
    if (stripped.empty()) {
        return {};
    }
    const auto pieces = sequencePieces(stripped);
    std::vector<Chain> chains;
    std::set<char32_t> used;
    // ord(first_chain.upper()): the auto ids start there (in the order of kChainIds, RNA-02)
    std::size_t next = 0;
    if (!firstChain.empty()) {
        char32_t first = core::decodeUtf8(firstChain).front();
        if (first >= U'a' && first <= U'z') {
            first = first - U'a' + U'A';
        }
        const std::size_t at = kChainIds.find(first);
        next = at == std::u32string_view::npos ? 0 : at;
    }
    std::int64_t start = 1;
    for (const auto& [givenId, raw] : pieces) {
        std::u32string seq;
        std::u32string typed;  // as typed: the message names these (RNA-01)
        for (const char32_t c : raw) {
            if (isSeparatorOrSpace(c)) {
                continue;
            }
            char32_t upper = c >= U'a' && c <= U'z' ? c - U'a' + U'A' : c;
            if (upper == U'T') {
                upper = U'U';
            }
            seq += upper;
            typed += upper > 0x7f ? c : upper;
        }
        const std::string bad = unexpected(typed, U"ACGU");
        if (!bad.empty()) {
            throw RnaError("sequence contains characters other than A, C, G, U: " + bad);
        }
        if (seq.empty()) {
            continue;
        }
        char32_t id = givenId;
        if (id == 0) {
            while (next < kChainIds.size() && used.count(kChainIds[next]) != 0) {
                ++next;
            }
            if (next >= kChainIds.size()) {
                throw RnaError("too many chains: at most " + std::to_string(kChainIds.size()) +
                               " (chain ids A-Z, a-z, 0-9)");
            }
            id = kChainIds[next];
        }
        if (used.count(id) != 0) {
            throw RnaError("chain " + utf8(id) + " is defined twice");
        }
        used.insert(id);
        chains.push_back(Chain{utf8(id), core::encodeUtf8(seq), start});
        start += static_cast<std::int64_t>(seq.size());
    }
    return chains;
}

Stripped stripSpacers(std::string_view text) {
    Stripped out;
    std::int64_t length = 0;
    const std::u32string codes = core::decodeUtf8(text);
    std::u32string kept;
    for (const char32_t c : codes) {
        if (c < 0x80 && kSpacers.find(static_cast<char>(c)) != std::string_view::npos) {
            if (length > 0 && (out.spacers.empty() || out.spacers.back() != length)) {
                out.spacers.push_back(length);
            }
        } else {
            kept += c;
            ++length;
        }
    }
    out.text = core::encodeUtf8(kept);
    return out;
}

DotBracket parseDotbracket(std::string_view text) {
    std::string line;
    for (const std::string& raw : core::pythonSplitlines(text)) {
        const std::string stripped = core::pythonStrip(raw);
        if (!stripped.empty()) {
            line = stripped;
            break;
        }
    }
    const Stripped stripped = stripSpacers(line);
    const std::u32string db = core::decodeUtf8(stripped.text);
    const std::string bad = unexpected(db, U".([{<)]}>");
    if (!bad.empty()) {
        throw RnaError("dot-bracket contains unexpected characters: " + bad);
    }
    std::map<char, std::vector<std::int64_t>> stacks;
    DotBracket out;
    std::int64_t k = 0;
    for (const char32_t c32 : db) {
        ++k;
        const char c = static_cast<char>(c32);
        if (kOpeners.find(c) != std::string_view::npos) {
            stacks[c].push_back(k);
        } else if (const std::size_t closer = kClosers.find(c); closer != std::string_view::npos) {
            std::vector<std::int64_t>& stack = stacks[kOpeners[closer]];
            if (stack.empty()) {
                throw RnaError(std::string("unmatched '") + c + "' at position " + std::to_string(k));
            }
            out.pairs.emplace_back(stack.back(), k);
            stack.pop_back();
        }
    }
    for (const char opener : kOpeners) {  // in OPENERS order
        const std::vector<std::int64_t>& stack = stacks[opener];
        if (!stack.empty()) {
            throw RnaError(std::string("unmatched '") + opener + "' at position " + std::to_string(stack.back()));
        }
    }
    std::sort(out.pairs.begin(), out.pairs.end());
    out.dotbracket = stripped.text;
    out.spacers = stripped.spacers;
    return out;
}

Model buildModel(std::string_view sequenceText, std::string_view dotbracketText) {
    Model model;
    model.chains = parseSequence(sequenceText);
    if (core::pythonStrip(dotbracketText).empty()) {
        return model;
    }
    DotBracket parsed = parseDotbracket(dotbracketText);
    const auto positions = static_cast<std::int64_t>(core::characterCount(parsed.dotbracket));
    if (!model.chains.empty() && positions != model.length()) {
        throw RnaError("dot-bracket has " + std::to_string(positions) + " positions but the sequence has " +
                       std::to_string(model.length()) + " residues");
    }
    model.dotbracket = std::move(parsed.dotbracket);
    model.pairs = std::move(parsed.pairs);
    return model;
}

std::vector<std::vector<Pair>> stems(std::span<const Pair> pairs) {
    const std::set<Pair> pairSet(pairs.begin(), pairs.end());
    std::set<Pair> seen;
    std::vector<Pair> sorted(pairs.begin(), pairs.end());
    std::sort(sorted.begin(), sorted.end());
    std::vector<std::vector<Pair>> out;
    for (const Pair& pair : sorted) {
        if (seen.count(pair) != 0) {
            continue;
        }
        std::vector<Pair> stem{pair};
        seen.insert(pair);
        std::int64_t a = pair.first + 1;
        std::int64_t b = pair.second - 1;
        while (pairSet.count({a, b}) != 0 && a < b) {
            stem.emplace_back(a, b);
            seen.insert({a, b});
            ++a;
            --b;
        }
        out.push_back(std::move(stem));
    }
    return out;
}

std::pair<std::vector<TypedPair>, std::vector<TypedPair>> classifyPairs(const Model& model, bool wobblePairs) {
    std::pair<std::vector<TypedPair>, std::vector<TypedPair>> out;
    for (const auto& [i, j] : model.pairs) {
        std::string type = model.pairType(i, j);
        const auto allowed = [&](std::span<const std::string_view> kinds) {
            return std::find(kinds.begin(), kinds.end(), type) != kinds.end();
        };
        const bool keep = allowed(canonical()) || (wobblePairs && allowed(wobble()));
        (keep ? out.first : out.second).push_back(TypedPair{i, j, std::move(type)});
    }
    return out;
}

std::string fastaText(const Model& model, std::string_view name) {
    std::string out;
    bool first = true;
    for (const Chain& chain : model.chains) {
        if (!first) {
            out += '\n';
        }
        first = false;
        std::string lower = chain.sequence;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
        out += ">" + std::string(name) + " " + chain.id + ":" + std::to_string(chain.start) + "-" +
               std::to_string(chain.end()) + "\n" + lower;
    }
    return out + "\n";
}

std::string secstructText(const Model& model) {
    std::string lower = model.sequence();
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return model.split(model.dotbracket) + "\n" + model.split(lower) + "\n";
}

}  // namespace mdbridge::workflow::rna
