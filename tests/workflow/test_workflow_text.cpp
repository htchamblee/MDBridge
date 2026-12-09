// Python's text in C++ (src/workflow/text.cpp, tables.cpp, helpers.cpp): format() and the f-string
// conversions over tests/data/lua-api/format_cases.json (Python 3.13's own behaviour), the base.py shell
// helpers, the Mg2+ texts of mg_params.py and the helper scripts as embed writes them (MDATK v0.0.4.1 with
// D11; tests/parity/make_lua_api_cases.py). The Lua API (mdb.text) calls these functions.

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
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
    const auto flag = [](const Value& c, const char* key) {  // milestone 9 B1 (WG-45): a separately run script
        const Value* v = c.find(key);
        return v != nullptr && v->get<bool>() != nullptr && *v->get<bool>();
    };
    for (const Value& c : group("text_cases.json", "env_lines")) {
        EXPECT_EQ(text::envLines(c.find("conda_env")->stringOr(), c.find("env_setup")->stringOr(), flag(c, "separate"),
                                 flag(c, "conda_separate")),
                  strings(*c.find("lines")));
    }
    for (const Value& c : group("text_cases.json", "script_header")) {
        text::HeaderNames names{c.find("project")->stringOr(), *c.find("step")->get<std::int64_t>(), "<DATE>"};
        const std::vector<std::string> notes = strings(*c.find("notes"));
        std::vector<std::string> lines =
            text::scriptHeader(c.find("title")->stringOr(), names, c.find("conda_env")->stringOr(),
                               c.find("env_setup")->stringOr(), c.find("script")->stringOr(), notes, flag(c, "separate"),
                               flag(c, "conda_separate"));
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

// test_mg_parameter_table_is_internally_consistent, recomputed on MDBridge's own table (built from
// data/sources/mg): each set scales the Lorentz-Berthelot pair of every RNA type by one (lambda_sigma,
// lambda_eps), so a transcription error in any number breaks it. OL3_LJ: the parmbsc0chiOL3 types as the
// authors' ff_Mg*.itp files list them (sigma nm, epsilon kJ/mol; MDATK's test constants).
TEST(WorkflowText, MgParameterTableIsInternallyConsistent) {
    const std::map<std::string, std::pair<double, double>> ol3{
        {"C", {0.339967, 0.359824}},  {"C4", {0.339967, 0.359824}}, {"C5", {0.339967, 0.359824}},
        {"CA", {0.339967, 0.359824}}, {"CB", {0.339967, 0.359824}}, {"CI", {0.339967, 0.45773}},
        {"CP", {0.339967, 0.359824}}, {"CQ", {0.339967, 0.359824}}, {"CS", {0.339967, 0.359824}},
        {"CT", {0.339967, 0.45773}},  {"H", {0.106908, 0.0656888}}, {"H1", {0.247135, 0.0656888}},
        {"H2", {0.229317, 0.0656888}}, {"H4", {0.251055, 0.06276}}, {"H5", {0.242146, 0.06276}},
        {"HA", {0.259964, 0.06276}},  {"HO", {0.0, 0.0}},           {"N*", {0.325, 0.71128}},
        {"N2", {0.325, 0.71128}},     {"NA", {0.325, 0.71128}},     {"NB", {0.325, 0.71128}},
        {"NC", {0.325, 0.71128}},     {"O", {0.295992, 0.87864}},   {"O2", {0.295992, 0.87864}},
        {"OH", {0.306647, 0.880314}}, {"OS", {0.300001, 0.71128}},  {"P", {0.374177, 0.8368}}};
    const auto round4 = [](double x) { return std::round(x * 1e4) / 1e4; };
    const auto rna = [](const tables::MgSet& s) {
        std::map<std::string, std::pair<double, double>> out;
        for (const tables::MgPair& p : tables::mgRnaPairs(s)) {
            out[std::string(p.rna_type)] = {p.sigma_nm, p.epsilon_kj};
        }
        return out;
    };
    const auto mgSet = [](std::string_view model, std::string_view water) -> const tables::MgSet& {
        const tables::MgSet* s = tables::findMgSet(model, water);
        if (s == nullptr) {
            throw std::out_of_range("no set");
        }
        return *s;
    };
    std::set<std::pair<std::string, std::string>> keys;
    for (const tables::MgSet& s : tables::mgSets()) {
        keys.emplace(std::string(s.model), std::string(s.water));
    }
    std::set<std::pair<std::string, std::string>> expected;
    for (const char* m : {"micro", "nano"}) {
        for (const char* w : {"tip3p", "spce", "opc", "fb3", "tip4pew", "tip4pd", "tip4p2005"}) {
            expected.emplace(m, w);
        }
    }
    EXPECT_EQ(keys, expected);
    // the values confirmed by the authors (the papers' tables differ)
    EXPECT_EQ(round4(rna(mgSet("micro", "tip4pd")).at("O2").first), 0.2598);
    EXPECT_EQ(round4(rna(mgSet("nano", "tip3p")).at("O2").first), 0.2279);
    EXPECT_EQ(round4(mgSet("micro", "opc").mg_cl_sigma_nm), 0.4318);
    for (const tables::MgSet& s : tables::mgSets()) {
        SCOPED_TRACE(std::string(s.model) + " / " + std::string(s.water));
        const auto pairs = rna(s);
        std::set<std::string> types;
        for (const auto& kv : pairs) {
            types.insert(kv.first);
        }
        std::set<std::string> ol3Types;
        for (const auto& kv : ol3) {
            ol3Types.insert(kv.first);
        }
        EXPECT_EQ(types, ol3Types);
        std::set<double> lamS, lamE;
        for (const auto& [ty, se] : pairs) {
            const auto [s0, e0] = ol3.at(ty);
            lamS.insert(round4(se.first / ((s.ion_sigma_nm + s0) / 2)));
            if (e0 != 0.0) {
                lamE.insert(round4(se.second / std::sqrt(s.ion_epsilon_kj * e0)));
            } else {
                EXPECT_EQ(se.second, 0.0);
            }
        }
        ASSERT_EQ(lamS.size(), 1u);
        ASSERT_EQ(lamE.size(), 1u);
        EXPECT_GT(*lamS.begin(), 1.09);
        EXPECT_LT(*lamS.begin(), 1.33);  // 1.3255: TIP4P-D microMg
        EXPECT_GT(*lamE.begin(), 0.2);
        EXPECT_LT(*lamE.begin(), 0.5);
    }
    // published scalings quoted in the papers (TIP4P-D microMg: lambda_sigma 1.3255, confirmed by N. Schwierz)
    const tables::MgSet& td = mgSet("micro", "tip4pd");
    EXPECT_NEAR(rna(td).at("O2").first / ((td.ion_sigma_nm + 0.295992) / 2), 1.3255, 1e-4);
    const tables::MgSet& t3 = mgSet("micro", "tip3p");
    EXPECT_NEAR(rna(t3).at("O2").first / ((t3.ion_sigma_nm + 0.295992) / 2), 1.1375, 1e-4);
    // micro OPC is micro SPC/E but for its source
    const tables::MgSet& opc = mgSet("micro", "opc");
    const tables::MgSet& spce = mgSet("micro", "spce");
    EXPECT_EQ(opc.ion_sigma_nm, spce.ion_sigma_nm);
    EXPECT_EQ(opc.ion_epsilon_kj, spce.ion_epsilon_kj);
    EXPECT_EQ(opc.chloride, spce.chloride);
    EXPECT_EQ(opc.chloride_sigma_nm, spce.chloride_sigma_nm);
    EXPECT_EQ(opc.chloride_epsilon_kj, spce.chloride_epsilon_kj);
    EXPECT_EQ(opc.mg_cl_sigma_nm, spce.mg_cl_sigma_nm);
    EXPECT_EQ(opc.mg_cl_epsilon_kj, spce.mg_cl_epsilon_kj);
    EXPECT_EQ(rna(opc), rna(spce));
    EXPECT_NE(opc.source, spce.source);
    EXPECT_NEAR(tables::mgRminHalf(t3), 0.572085, 1e-6);
    EXPECT_NEAR(tables::mgEpsKcal(t3), 56.35856, 1e-5);
    // TIP4P/2005 (Grotz & Schwierz 2022, Table 1): lambda_RNA 1.1484 / 0.2648 (micro), 1.1345 / 0.2923 (nano);
    // the table's nanoMg Mg-OP pair repeats the microMg value, the lambdas and the authors' file do not
    for (const auto& [model, lam] : std::vector<std::pair<std::string, std::pair<double, double>>>{
             {"micro", {1.1484, 0.2648}}, {"nano", {1.1345, 0.2923}}}) {
        const tables::MgSet& p = mgSet(model, "tip4p2005");
        const auto [s0, e0] = ol3.at("O2");
        const auto o2 = rna(p).at("O2");
        EXPECT_NEAR(o2.first / ((p.ion_sigma_nm + s0) / 2), lam.first, 1e-4) << model;
        EXPECT_NEAR(o2.second / std::sqrt(p.ion_epsilon_kj * e0), lam.second, 1e-4) << model;
    }
    EXPECT_EQ(rna(mgSet("nano", "tip4p2005")).at("O2"), (std::pair<double, double>{0.2196970595, 7.62567188774}));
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
