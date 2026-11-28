// The embedded helper scripts' bodies (text.hpp helperNames / helperBody), compiled in from
// src/workflow/helpers by cmake/EmbedTexts.cmake.

#include <algorithm>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "mdbridge/workflow/text.hpp"

namespace mdbridge::workflow::text {

namespace {

struct EmbeddedText {
    std::string_view name;
    std::string_view text;
};

#include "helper_texts.inc"

// "helix.py" -> "helix"
std::string_view stem(std::string_view file) {
    return file.substr(0, file.rfind('.'));
}

}  // namespace

std::vector<std::string_view> helperNames() {
    std::vector<std::string_view> names;
    for (const EmbeddedText& entry : std::span<const EmbeddedText>(kHelperTexts)) {
        names.push_back(stem(entry.name));
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string_view helperBody(std::string_view name) {
    for (const EmbeddedText& entry : std::span<const EmbeddedText>(kHelperTexts)) {
        if (stem(entry.name) == name) {
            return entry.text;
        }
    }
    throw std::out_of_range("unknown helper script '" + std::string(name) + "'");
}

}  // namespace mdbridge::workflow::text
