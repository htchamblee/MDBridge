// OFF libraries as text sections (amber_off.hpp).
#include "mdbridge/io/amber_off.hpp"

#include <string>
#include <vector>

#include "amber_text.hpp"

namespace mdbridge::io::amber {

namespace {
using detail::U32;
using detail::toU32;
using detail::toUtf8;
}  // namespace

std::vector<OffSection> offSections(std::string_view text) {
    std::vector<OffSection> sections;
    for (const U32& line : detail::amber::splitlines(toU32(text))) {
        if (!line.empty() && line.front() == U'!') {
            sections.push_back(OffSection{toUtf8(line), {}});
        } else if (!sections.empty()) {
            sections.back().lines.push_back(toUtf8(line));
        }
    }
    return sections;
}

std::string offText(const std::vector<OffSection>& sections) {
    std::string out;
    for (const OffSection& section : sections) {
        out += section.header;
        out += '\n';
        for (const std::string& line : section.lines) {
            out += line;
            out += '\n';
        }
    }
    return out;
}

std::string offHeaderWord(std::string_view header) {
    const std::vector<U32> words = detail::split(toU32(header));
    return words.empty() ? std::string() : toUtf8(words.front());
}

std::string offField(std::string_view header) {
    const std::string word = offHeaderWord(header);
    const std::size_t dot = word.rfind('.');
    return dot == std::string::npos ? word : word.substr(dot + 1);
}

bool offIsAtomTable(std::string_view header) {
    const std::string word = offHeaderWord(header);
    const auto endsWith = [&word](std::string_view suffix) {
        return word.size() >= suffix.size() && word.compare(word.size() - suffix.size(), suffix.size(), suffix) == 0;
    };
    return endsWith(".atoms") || endsWith(".atomspertinfo");
}

std::vector<std::string> offSplitQuoted(std::string_view line) {
    std::vector<std::string> parts;
    std::size_t first = 0;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '"') {
            parts.emplace_back(line.substr(first, i - first));
            first = i + 1;
        }
    }
    parts.emplace_back(line.substr(first));
    return parts;
}

std::string offJoinQuoted(const std::vector<std::string>& parts) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out += '"';
        }
        out += parts[i];
    }
    return out;
}

}  // namespace mdbridge::io::amber
