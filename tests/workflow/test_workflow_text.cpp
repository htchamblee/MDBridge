// Python's text in C++ (src/workflow/text.cpp, tables.cpp, helpers.cpp): format() and the f-string
// conversions over tests/data/lua-api/format_cases.json (Python 3.13's own behaviour), the base.py shell
// helpers, the Mg2+ texts of mg_params.py and the helper scripts as embed writes them (MDATK v0.0.4.1 with
// D11; tests/parity/make_lua_api_cases.py). The Lua API (mdb.text) calls these functions.

#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "mdbridge/core/json.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/version.hpp"
#include "mdbridge/workflow/tables.hpp"
#include "mdbridge/workflow/text.hpp"
#include "test_support.hpp"

namespace {

using mdbridge::core::Array;
using mdbridge::core::Table;
using mdbridge::core::Value;
namespace text = mdbridge::workflow::text;
namespace tables = mdbridge::workflow::tables;
namespace test = mdbridge::test;


namespace text_cases {

const Value& data(const char* file) {
    static std::map<std::string, Value> loaded;
    auto it = loaded.find(file);
    if (it == loaded.end()) {
        it = loaded.emplace(file, test::readJson(test::kData / "lua-api" / file)).first;
    }
    return it->second;
}

const Array& group(const char* file, const char* name) {
    return *data(file).find(name)->get<Array>();
}

// A tagged value of make_lua_api_cases.py: {"float": hex}, {"tuple": [...]} (as an array), {"dict":
// [[k, v], ...]}.
Value untag(const Value& tagged) {
    if (const Array* list = tagged.get<Array>()) {
        Array out;
        for (const Value& v : *list) {
            out.push_back(untag(v));
        }
        return Value(out);
    }
    if (const Value* f = tagged.find("float")) {
        return Value(std::strtod(f->stringOr().c_str(), nullptr));
    }
    if (const Value* t = tagged.find("tuple")) {
        return untag(*t);
    }
    if (const Value* d = tagged.find("dict")) {
        Table out;
        for (const Value& entry : *d->get<Array>()) {
            out.emplace_back((*entry.get<Array>())[0].stringOr(), untag((*entry.get<Array>())[1]));
        }
        return Value(out);
    }
    return tagged;
}

std::string outcome(const std::function<std::string()>& body) {
    try {
        return body();
    } catch (const std::exception& e) {
        return std::string("error: ") + e.what();
    }
}

std::string expected(const Value& v) {
    if (const Value* error = v.find("error")) {
        return "error: " + error->stringOr();
    }
    if (const Value* result = v.find("result")) {
        return result->stringOr();
    }
    return v.stringOr();
}

std::vector<std::string> strings(const Value& v) {
    std::vector<std::string> out;
    for (const Value& s : *v.get<Array>()) {
        out.push_back(s.stringOr());
    }
    return out;
}

// "MDBridge 0.1.0" -> "MDBridge <VERSION>", YYYY-MM-DD -> <DATE> (improvements_workflow.mask)
std::string masked(std::string text) {
    const std::string version = std::string(mdbridge::kName) + " " + mdbridge::kVersion;
    for (std::size_t at = text.find(version); at != std::string::npos; at = text.find(version, at)) {
        text.replace(at, version.size(), std::string(mdbridge::kName) + " <VERSION>");
    }
    return text;
}

}  // namespace text_cases

TEST(WorkflowText, FormatAsPython) {
    using namespace text_cases;
    const Array& rows = group("format_cases.json", "format");
    const std::vector<std::string> specs = strings(*rows[0].find("specs"));
    const std::vector<std::string> fields = strings(*rows[0].find("fields"));
    int checked = 0;
    for (std::size_t r = 1; r < rows.size(); ++r) {
        const Value value = untag(*rows[r].find("value"));
        const Array& formats = *rows[r].find("format")->get<Array>();
        for (std::size_t k = 0; k < specs.size(); ++k) {
            EXPECT_EQ(outcome([&] { return text::format(value, specs[k]); }), expected(formats[k]))
                << mdbridge::core::pythonRepr(value) << " with '" << specs[k] << "'";
            ++checked;
        }
        const Array& converted = *rows[r].find("field")->get<Array>();
        for (std::size_t k = 0; k < fields.size(); ++k) {
            EXPECT_EQ(outcome([&] { return text::formatField(value, fields[k]); }), expected(converted[k]))
                << mdbridge::core::pythonRepr(value) << " with '" << fields[k] << "'";
            ++checked;
        }
    }
    EXPECT_GT(checked, 6000);
}

TEST(WorkflowText, FormatFieldWithoutConversion) {
    EXPECT_EQ(text::formatField(Value(7), ":03d"), "007");
    EXPECT_EQ(text::formatField(Value(7), "03d"), "007");
    EXPECT_EQ(text::formatField(Value("a"), ""), "a");
    EXPECT_EQ(text::str(Value(1.0)), "1.0");
    EXPECT_EQ(text::repr(Value("it's")), "\"it's\"");
}

TEST(WorkflowText, BaseHelpersAsMdatk) {
    using namespace text_cases;
    for (const Value& c : group("text_cases.json", "fortran_float")) {
        const double x = *untag(*c.find("x")).get<double>();
        EXPECT_EQ(outcome([&] { return text::fortranFloat(x); }), expected(c)) << x;
    }
    for (const Value& c : group("text_cases.json", "shell_quote")) {
        EXPECT_EQ(text::shellQuote(c.find("text")->stringOr()), c.find("result")->stringOr());
    }
    for (const Value& c : group("text_cases.json", "extra")) {
        const std::string t = c.find("text")->stringOr();
        EXPECT_EQ(text::extraLines(t), strings(*c.find("lines"))) << t;
        EXPECT_EQ(text::extraFlags(t), strings(*c.find("flags"))) << t;
    }
    for (const Value& c : group("text_cases.json", "env_lines")) {
        EXPECT_EQ(text::envLines(c.find("conda_env")->stringOr(), c.find("env_setup")->stringOr()),
                  strings(*c.find("lines")));
    }
    for (const Value& c : group("text_cases.json", "script_header")) {
        text::HeaderNames names{c.find("project")->stringOr(), *c.find("step")->get<std::int64_t>(), "<DATE>"};
        const std::vector<std::string> notes = strings(*c.find("notes"));
        std::vector<std::string> lines =
            text::scriptHeader(c.find("title")->stringOr(), names, c.find("conda_env")->stringOr(),
                               c.find("env_setup")->stringOr(), c.find("script")->stringOr(), notes);
        for (std::string& line : lines) {
            line = masked(line);
        }
        EXPECT_EQ(lines, strings(*c.find("lines")));
    }
    for (const Value& c : group("text_cases.json", "require_file")) {
        EXPECT_EQ(text::requireFile(c.find("path")->stringOr(), c.find("what")->stringOr()),
                  c.find("line")->stringOr());
    }
}

TEST(WorkflowText, CodePoints) {
    EXPECT_EQ(text::length("H\xc3\xa9lix"), 5u);
    EXPECT_EQ(text::slice("H\xc3\xa9lix", 1, true, 3, true), "\xc3\xa9l");
    EXPECT_EQ(text::slice("H\xc3\xa9lix", -2, true, 0, false), "ix");
    EXPECT_EQ(text::slice("abc", 2, true, 1, true), "");
    EXPECT_EQ(text::slice("ab\xffz", 2, true, 3, true), "\xff");  // an undecodable byte stays itself
    EXPECT_EQ(text::lstrip(" \xe3\x80\x80 a b "), "a b ");
    EXPECT_EQ(text::split(" a\tb\xe3\x80\x80" "c  "), (std::vector<std::string>{"a", "b", "c"}));
}

TEST(WorkflowText, MgTextsAsMdatk) {
    using namespace text_cases;
    int sets = 0;
    for (const Value& c : group("mg_cases.json", "sets")) {
        const std::string model = c.find("model")->stringOr();
        const std::string water = c.find("water")->stringOr();
        const std::string label = c.find("water_label")->stringOr();
        const bool chloride = *c.find("chloride")->get<bool>();
        SCOPED_TRACE(model + " / " + water);
        EXPECT_EQ(tables::mgFrcmodText(model, water, label, chloride), c.find("frcmod")->stringOr());
        EXPECT_EQ(tables::mgParmedLines(model, water, label, "demo_01_" + model + "Mg.frcmod", chloride),
                  strings(*c.find("parmed")));
        ++sets;
    }
    EXPECT_EQ(sets, 28);
    EXPECT_THROW(tables::mgFrcmodText("micro", "none", "none"), std::out_of_range);
}

TEST(WorkflowText, HelpersAsEmbedWritesThem) {
    using namespace text_cases;
    EXPECT_EQ(text::helperNames(),
              (std::vector<std::string_view>{"convert", "cp-lib", "helix", "posre", "prep", "tip4p2005"}));
    EXPECT_THROW(text::helperBody("pdbtools"), std::out_of_range);
    for (const Value& c : group("embed_cases.json", "embed")) {
        SCOPED_TRACE(c.find("helper")->stringOr());
        const std::string body(text::helperBody(c.find("helper")->stringOr()));
        EXPECT_EQ(text::embed(body, strings(*c.find("constant_lines")), c.find("call")->stringOr(),
                              c.find("doc")->stringOr(), strings(*c.find("imports"))),
                  c.find("text")->stringOr());
    }
}

}  // namespace
