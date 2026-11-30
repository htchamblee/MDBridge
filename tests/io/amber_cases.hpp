#pragma once
// The cases of tests/parity/make_amber_cases.py (tests/data/amber/amber_cases.json): MDATK's cp-lib.py and
// tip4p2005.py run on synthetic AmberTools files, improved where docs/DIFFERENCES.md AM-04 / AM-05 say.
// Shared by tests/io/test_amber_files.cpp (the io functions) and tests/cli/test_amber_commands.cpp (the
// `amber` commands): each case runs in a fresh directory ({TMP}) on the fixtures ({FIXTURES}), and its exit
// status, standard error and every file left in {TMP} are compared byte for byte.

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "mdbridge/core/hash.hpp"
#include "mdbridge/core/value.hpp"
#include "test_support.hpp"

namespace mdbridge::test::amber {

namespace fs = std::filesystem;

inline const fs::path kAmberData = kData / "amber";

struct Case {
    std::string name;
    std::string command;  // cp-lib, tip4p2005
    std::vector<std::string> args;
    std::vector<std::string> setup;  // files made empty in {TMP} first; "x/" a directory
    int status = 0;
    std::string stderrText;
    std::map<std::string, std::string> files;  // path in {TMP} -> sha256
};

inline std::string generic(const fs::path& path) {
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

inline fs::path fromGeneric(const std::string& text) { return fs::path(std::u8string(text.begin(), text.end())); }

inline std::string replaceAll(std::string text, const std::string& from, const std::string& to) {
    for (std::size_t at = text.find(from); !from.empty() && at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

inline const core::Value& cases() {
    static const core::Value value = readJson(kAmberData / "amber_cases.json");
    return value;
}

inline std::vector<Case> amberCases() {
    std::vector<Case> out;
    for (const core::Value& c : *cases().find("cases")->get<core::Array>()) {
        Case k;
        k.name = c.find("name")->stringOr();
        k.command = c.find("command")->stringOr();
        for (const core::Value& a : *c.find("args")->get<core::Array>()) {
            k.args.push_back(a.stringOr());
        }
        for (const core::Value& s : *c.find("setup")->get<core::Array>()) {
            k.setup.push_back(s.stringOr());
        }
        k.status = static_cast<int>(*c.find("status")->get<std::int64_t>());
        k.stderrText = c.find("stderr")->stringOr();
        for (const auto& [path, digest] : *c.find("files")->get<core::Table>()) {
            k.files[path] = digest.stringOr();
        }
        out.push_back(std::move(k));
    }
    return out;
}

// (exit status, standard error) of the command with these arguments
using Runner = std::function<std::pair<int, std::string>(const std::string& command, const std::vector<std::string>& args)>;

// The first line where two texts differ, for the failure message.
inline std::string firstDifference(const std::string& got, const std::string& want) {
    std::size_t line = 1;
    std::size_t start = 0;
    const std::size_t n = std::min(got.size(), want.size());
    for (std::size_t i = 0; i < n; ++i) {
        if (got[i] != want[i]) {
            const std::size_t gotEnd = got.find('\n', start);
            const std::size_t wantEnd = want.find('\n', start);
            return "line " + std::to_string(line) + ": got '" + got.substr(start, gotEnd - start) + "', want '" +
                   want.substr(start, wantEnd - start) + "'";
        }
        if (got[i] == '\n') {
            ++line;
            start = i + 1;
        }
    }
    return "lengths " + std::to_string(got.size()) + " and " + std::to_string(want.size());
}

inline void checkCase(const Case& c, const Runner& run) {
    SCOPED_TRACE(c.name);
    TempDir tmp;
    const std::string fixtures = generic(kAmberData / "fixtures");
    const std::string tmpText = generic(tmp.path());
    for (const std::string& rel : c.setup) {
        const fs::path path = tmp.path() / fromGeneric(rel);
        if (!rel.empty() && rel.back() == '/') {
            fs::create_directories(path);
        } else {
            fs::create_directories(path.parent_path());
            writeFile(path, "");
        }
    }
    std::vector<std::string> args;
    for (const std::string& a : c.args) {
        args.push_back(replaceAll(replaceAll(a, "{FIXTURES}", fixtures), "{TMP}", tmpText));
    }
    const auto [status, err] = run(c.command, args);
    EXPECT_EQ(status, c.status);
    EXPECT_EQ(replaceAll(replaceAll(err, tmpText, "{TMP}"), fixtures, "{FIXTURES}"), c.stderrText);
    std::map<std::string, std::string> files;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(tmp.path())) {
        if (entry.is_regular_file()) {
            const std::string rel = generic(fs::relative(entry.path(), tmp.path()));
            const std::string data = readFile(entry.path());
            files[rel] = core::sha256Hex(data);
            const auto want = c.files.find(rel);
            if (want != c.files.end() && want->second != files[rel]) {
                ADD_FAILURE() << rel << ": " << firstDifference(data, readFile(kAmberData / "outputs" / want->second));
            }
        }
    }
    EXPECT_EQ(files, c.files);
}

}  // namespace mdbridge::test::amber
