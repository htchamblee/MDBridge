// The Amber step types of milestone 7 W2-A (src/workflow/lua/steps/amber-*.lua, amber_common.lua,
// secstruct.lua) and what they share in C++ (src/workflow/restraints.cpp, mdb.restraints,
// mdb.require): the counterparts of MDATK v0.0.4.1's Amber tests in tests/test_workflows.py (named
// after them), the shared secondary-structure module, and the helix restraints of an existing
// topology. Every case of tests/data/workflow runs through the generators in test_plan_cases.cpp.

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <lauxlib.h>
#include <lua.h>

#include "../core/test_support.hpp"
#include "mdbridge/core/errors.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/api.hpp"
#include "mdbridge/workflow/lua/convert.hpp"
#include "mdbridge/workflow/lua/host.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/restraints.hpp"
#include "mdbridge/workflow/rna.hpp"

namespace {

namespace fs = std::filesystem;
namespace wf = mdbridge::workflow;
namespace lua = mdbridge::workflow::lua;
namespace rs = mdbridge::workflow::restraints;
using mdbridge::core::Array;
using mdbridge::core::Table;
using mdbridge::core::Value;
using mdbridge::test::TempDir;

const fs::path kData = MDBRIDGE_TEST_DATA;

// A state with the API (as a generator file has it).
struct Api {
    explicit Api(std::string file = "steps/test.lua") : state(std::move(file)) { lua::installApi(state); }
    lua::State state;

    Value eval(std::string_view source) {
        const std::vector<lua::Ref> refs = state.run(source);
        return refs.empty() ? Value() : state.value(refs.front());
    }
    // Runs `source` (a chunk returning function(s, ctx)) with the settings and the step context.
    Value call(std::string_view source, const Table& settings, const wf::StepContext& ctx) {
        const std::vector<lua::Ref> function = state.run(source);
        Value result;
        state.protect([&](lua_State* L) {
            state.push(L, function.at(0));
            lua::valueToLua(L, Value(settings), lua::Access::ReadOnly);
            lua::CallContext context(L, ctx);
            context.push();
            lua_call(L, 2, 1);
            result = lua::luaToValue(L, -1);
        });
        return result;
    }
};

std::string errorText(Api& api, std::string_view source) {
    try {
        api.state.run(source);
    } catch (const lua::Error& e) {
        return e.what();
    }
    return "(no error)";
}

wf::PortValue chosen(const std::string& path, const std::string& kind) {
    wf::PortValue value;
    value.paths = {path};
    value.kind = kind;
    value.sourceLabel = "chosen file";
    return value;
}

wf::StepContext restraintsContext(wf::PortValues inputs) {
    wf::StepContext ctx("golden", 3, "20261015-1432", "amber-restraints", std::move(inputs), "/plan");
    ctx.today = "2026-10-15";
    return ctx;
}

// secstruct.secondary_structure's results as a table: model (or "none"), source, issues
constexpr const char* kSecondaryStructure = R"lua(
    local secstruct = mdb.require("secstruct")
    return function(s, ctx)
        local model, source, issues = secstruct.secondary_structure(s, ctx)
        return {model = model or "none", source = source, issues = issues,
                pairs = model and secstruct.pair_count(model) or 0}
    end
)lua";

std::vector<std::string> issueTexts(const Value& result) {
    std::vector<std::string> out;
    for (const Value& issue : *result.find("issues")->get<Array>()) {
        std::string text = issue.find("level")->stringOr() + ": " + issue.find("message")->stringOr() + " [";
        const Array* keys = issue.find("keys")->get<Array>();
        for (std::size_t k = 0; keys != nullptr && k < keys->size(); ++k) {
            text += (k ? " " : "") + (*keys)[k].stringOr();
        }
        out.push_back(text + "]");
    }
    return out;
}

// ---- mdb.require and the shared modules ----------------------------------------------------------------

TEST(AmberModules, RequireReadsABundledModuleOncePerState) {
    Api api;
    EXPECT_EQ(api.eval("return mdb.require('secstruct') == mdb.require('secstruct')"), Value(true));
    EXPECT_EQ(api.eval("return mdb.require('secstruct').module"), Value("secstruct"));
    EXPECT_EQ(api.eval("return type(mdb.require('secstruct').secondary_structure)"), Value("function"));
    EXPECT_NE(errorText(api, "return mdb.require('no_such_module')").find("no bundled module 'no_such_module'"),
              std::string::npos);
    EXPECT_NE(errorText(api, "return mdb.require('../x')").find("is not a module name"), std::string::npos);
}

TEST(AmberModules, AModuleFileDeclaresNoStep) {
    EXPECT_TRUE(lua::loadStepFile("steps/m.lua", "return {api = 1, version = '1', module = 'm', f = function() end}").empty());
    EXPECT_THROW(lua::loadStepFile("steps/m.lua", "return {api = 1, version = '1', module = 'm', name = 'x'}"),
                 lua::StepFileError);
    EXPECT_THROW(lua::loadStepFile("steps/m.lua", "return {api = 1, version = '1', module = 3}"), lua::StepFileError);
    // every bundled module loads, and registering the bundled files skips them
    bool found = false;
    for (const lua::BundledFile& file : lua::bundledFiles()) {
        if (file.name == "steps/secstruct.lua") {
            found = true;
            EXPECT_TRUE(lua::loadStepFile(std::string(file.name), file.text).empty());
        }
    }
    EXPECT_TRUE(found);
}

// ---- secstruct.secondary_structure (amber.secondary_structure, WG-10) ----------------------------------------

TEST(AmberSecstruct, TypedSecondaryStructure) {
    Api api;
    const wf::StepContext ctx = restraintsContext({});
    Value r = api.call(kSecondaryStructure, Table{{"sequence", Value("GGCUCUUCGGGGUC")}, {"dotbracket", Value("(((((....)))))")}}, ctx);
    EXPECT_EQ(*r.find("source"), Value("typed secondary structure"));
    EXPECT_EQ(*r.find("pairs"), Value(5));
    EXPECT_TRUE(issueTexts(r).empty());
    // no dot-bracket: nothing, no issue (the step says what to enter)
    r = api.call(kSecondaryStructure, Table{{"sequence", Value("GGCU")}, {"dotbracket", Value("  ")}}, ctx);
    EXPECT_EQ(*r.find("model"), Value("none"));
    EXPECT_TRUE(issueTexts(r).empty());
    // no sequence
    r = api.call(kSecondaryStructure, Table{{"sequence", Value("")}, {"dotbracket", Value("((..))")}}, ctx);
    EXPECT_EQ(issueTexts(r), std::vector<std::string>{"error: enter the sequence for the secondary structure [sequence]"});
    // rna.py's ValueError
    r = api.call(kSecondaryStructure, Table{{"sequence", Value("GGCC")}, {"dotbracket", Value("((.))")}}, ctx);
    EXPECT_EQ(issueTexts(r), std::vector<std::string>{
                                 "error: dot-bracket has 5 positions but the sequence has 4 residues [sequence dotbracket]"});
}

TEST(AmberSecstruct, FilesConnectedAndChosen) {
    Api api;
    const std::string fixtures = (kData / "workflow" / "fixtures").string();
    // a file with both lines
    Value r = api.call(kSecondaryStructure, Table{},
                       restraintsContext({{"secstruct", chosen(fixtures + "/hairpin.secstruct", "secstruct")}}));
    EXPECT_EQ(*r.find("source"), Value("hairpin.secstruct"));
    EXPECT_EQ(*r.find("pairs"), Value(5));
    // WG-10: the dot-bracket line only, no sequence typed
    const wf::StepContext only = restraintsContext({{"secstruct", chosen(fixtures + "/hairpin_no_sequence.secstruct", "secstruct")}});
    r = api.call(kSecondaryStructure, Table{}, only);
    EXPECT_EQ(*r.find("model"), Value("none"));
    EXPECT_EQ(issueTexts(r), std::vector<std::string>{"error: the secondary-structure file has no sequence line: type the "
                                                      "sequence [sequence input:secstruct]"});
    // ... and with the sequence typed
    r = api.call(kSecondaryStructure, Table{{"sequence", Value("GGCUCUUCGGGGUC")}}, only);
    EXPECT_EQ(*r.find("pairs"), Value(5));
    // a file that does not exist yet
    r = api.call(kSecondaryStructure, Table{}, restraintsContext({{"secstruct", chosen("/golden/none.secstruct", "secstruct")}}));
    EXPECT_EQ(issueTexts(r), std::vector<std::string>{"error: the secondary-structure file must exist when the files are "
                                                      "written (or connect a step that knows it) [input:secstruct]"});
    // a step that knows the structure (FARFAR2, the builder): its rna_model, labelled with the step
    wf::PortValue given = chosen("02_farfar2/x.secstruct", "secstruct");
    given.data = Table{{"rna_model", wf::rna::buildModel("GGCA UGCC", "((((&))))").toValue()}};
    given.source = "n2";
    given.sourceLabel = "02 · FARFAR2";
    r = api.call(kSecondaryStructure, Table{}, restraintsContext({{"secstruct", given}}));
    EXPECT_EQ(*r.find("source"), Value("02 · FARFAR2"));
    EXPECT_EQ(*r.find("pairs"), Value(4));
    // a file that is not a secondary structure
    TempDir tmp;
    const fs::path bad = tmp.path() / "bad.secstruct";
    std::ofstream(bad) << "((xx))\nGGCC\n";
    r = api.call(kSecondaryStructure, Table{}, restraintsContext({{"secstruct", chosen(bad.string(), "secstruct")}}));
    EXPECT_EQ(issueTexts(r), std::vector<std::string>{
                                 "error: cannot read bad.secstruct: dot-bracket contains unexpected characters: x [input:secstruct]"});
}

// ---- restraints.hpp: restraint_pairs, restraint_window, helix_dist --------------------------------------------

TEST(AmberRestraintsCore, PairsAndTheirIssues) {
    const wf::rna::Model model = wf::rna::buildModel("GGCUCUUCGGGGUC", "(((((....)))))");
    auto [pairs, issues] = rs::restraintPairs(model, rs::Settings{});
    EXPECT_EQ(pairs.size(), 3u);
    ASSERT_EQ(issues.size(), 1u);
    EXPECT_EQ(issues[0].level, "info");
    EXPECT_EQ(issues[0].message, "2 base pair(s) not restrained (GU, UG); tick 'Restrain G·U wobble pairs' to include G·U");
    EXPECT_EQ(issues[0].keys, std::vector<std::string>{"wobble"});
    rs::Settings wobble;
    wobble.wobble = true;
    std::tie(pairs, issues) = rs::restraintPairs(model, wobble);
    EXPECT_EQ(pairs.size(), 5u);
    EXPECT_TRUE(issues.empty());
    rs::Settings disorder;
    disorder.r1 = 3.0;
    disorder.r2 = 2.0;
    std::tie(pairs, issues) = rs::restraintPairs(wf::rna::buildModel("GA", "()"), disorder);
    ASSERT_EQ(issues.size(), 3u);
    EXPECT_EQ(issues[0].message, "1 base pair(s) not restrained (GA)");
    EXPECT_EQ(issues[0].keys, std::vector<std::string>{"dotbracket"});
    EXPECT_EQ(issues[1].message, "the secondary structure contains no restrainable base pairs");
    EXPECT_EQ(issues[2].message, "restraint distances must satisfy r1 ≤ r2 ≤ r3 ≤ r4");
    EXPECT_EQ(rs::restraintWindow(rs::Settings{}), "r1=2.3, r2=2.7, r3=3.2, r4=3.7, rk2=10.0, rk3=10.0,");
}

TEST(AmberRestraintsCore, BaseLetters) {
    for (const auto& [label, letter] : std::vector<std::pair<std::string, std::string>>{
             {"G", "G"}, {"G5", "G"}, {"G3", "G"}, {"RG", "G"}, {"LG", "G"}, {"GN", "G"}, {"DA5", "A"}, {"LU3", "U"},
             {" c ", "C"}, {"N", "N"}, {"WAT", "WAT"}, {"RN", "R"}}) {
        EXPECT_EQ(rs::baseLetter(label), letter) << label;
    }
}

// test_restraints_from_topology_and_helper: the DISANG text of the demo topology
TEST(AmberRestraintsCore, RestraintsFromTopology) {
    const rs::Parm7Names names = rs::readParm7Names((kData / "topology" / "demo_dry.parm7").string());
    ASSERT_FALSE(names.labels.empty());
    EXPECT_EQ(names.labels.size(), names.pointers.size());
    const wf::rna::Model model = wf::rna::buildModel("GCAUGGCAUCGA UCGAUGCCAUGC", "(((((((((((( ))))))))))))");
    const auto [pairs, issues] = rs::restraintPairs(model, rs::Settings{});
    EXPECT_TRUE(issues.empty());
    const std::string text = rs::restraintText(names, pairs, rs::restraintWindow(rs::Settings{}), 0);
    // what MDATK's helix_dist.restraint_text writes (the case fixture:demo-topology of amber-restraints)
    EXPECT_EQ(text, mdbridge::test::readFile(kData / "workflow" / "texts" / "b992ef35165818c2.txt"));
    EXPECT_EQ(text.substr(0, text.find('\n')), "# 1 O6 -- 24 N4");
    // a wrong offset
    try {
        rs::restraintText(names, pairs, "w", 1);
        ADD_FAILURE() << "no error";
    } catch (const mdbridge::core::ValueError& e) {
        EXPECT_STREQ(e.what(), "residue 2 is C in the topology but the secondary structure expects G: check the sequence "
                               "and residue offset");
    }
    // past the topology's residues
    const std::vector<wf::rna::TypedPair> far{{1, 99, "GC"}};
    try {
        rs::restraintText(names, far, "w", 0);
        ADD_FAILURE() << "no error";
    } catch (const mdbridge::core::ValueError& e) {
        EXPECT_EQ(std::string(e.what()).rfind("residue 99 does not exist (the topology has ", 0), 0u) << e.what();
    }
}

TEST(AmberRestraintsCore, NotATopology) {
    try {
        rs::parseParm7Names("%VERSION x\n%FLAG TITLE\n%FORMAT(20a4)\nx\n", "/p/x.parm7");
        ADD_FAILURE() << "no error";
    } catch (const mdbridge::core::ValueError& e) {
        EXPECT_STREQ(e.what(), "/p/x.parm7: not an Amber topology (missing ATOM_NAME, RESIDUE_LABEL, RESIDUE_POINTER)");
    }
    const rs::Parm7Names small = rs::parseParm7Names(
        "%FLAG ATOM_NAME\n%FORMAT(20a4)\nP   OP1 N1  \n%FLAG RESIDUE_LABEL\n%FORMAT(20a4)\nG5  \n"
        "%FLAG RESIDUE_POINTER\n%FORMAT(10I8)\n       1\n",
        "x");
    EXPECT_EQ(small.names, (std::vector<std::string>{"P", "OP1", "N1"}));
    EXPECT_EQ(small.labels, std::vector<std::string>{"G5"});
    EXPECT_EQ(small.pointers, std::vector<std::int64_t>{1});
    EXPECT_THROW(rs::readParm7Names("/no/such/file.parm7"), std::filesystem::filesystem_error);
}

TEST(AmberRestraintsCore, LuaBinding) {
    Api api;
    EXPECT_EQ(api.eval("return mdb.restraints.window({r1 = 1.5, r2 = 2.25, r3 = 3.125, r4 = 4.0, rk2 = 20.0, rk3 = 7.5})"),
              Value("r1=1.5, r2=2.25, r3=3.125, r4=4.0, rk2=20.0, rk3=7.5,"));
    const Value r = api.eval(R"lua(
        local model = mdb.rna.build_model("GGCUCUUCGGGGUC", "(((((....)))))")
        local pairs, issues = mdb.restraints.pairs(model, {wobble = false, r1 = 2.3, r2 = 2.7, r3 = 3.2, r4 = 3.7})
        return {n = #pairs, first = mdb.text.repr(pairs[1]), level = issues[1].level, keys = issues[1].keys}
    )lua");
    EXPECT_EQ(*r.find("n"), Value(3));
    EXPECT_EQ(*r.find("first"), Value("(1, 14, 'GC')"));
    EXPECT_EQ(*r.find("level"), Value("info"));
    EXPECT_EQ(*r.find("keys"), Value(Array{Value("wobble")}));
}

}  // namespace
