// The Amber step types of milestone 7 W2-A (src/workflow/lua/steps/amber-*.lua, amber_common.lua,
// secstruct.lua) and what they share in C++ (src/workflow/restraints.cpp, mdb.restraints,
// mdb.require): the counterparts of MDATK v0.0.4.1's Amber tests in tests/test_workflows.py (named
// after them), the shared secondary-structure module, and the helix restraints of an existing
// topology. Every case of tests/data/workflow runs through the generators in test_plan_cases.cpp.

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <gtest/gtest.h>
#include <lauxlib.h>
#include <lua.h>

#include "../core/test_support.hpp"
#include "mdbridge/core/citations.hpp"
#include "mdbridge/core/errors.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/api.hpp"
#include "mdbridge/workflow/lua/convert.hpp"
#include "mdbridge/workflow/lua/host.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/plan.hpp"
#include "mdbridge/workflow/restraints.hpp"
#include "mdbridge/workflow/rna.hpp"
#include "mdbridge/workflow/tables.hpp"

namespace {

namespace fs = std::filesystem;

// A POSIX absolute path as the plan writes it on this platform (WP-03: absolute, with '/'; on Windows
// the current drive comes first), for expectations that name hand-picked files
std::string onDrive(std::string_view posix) {
    return fs::absolute(fs::path(std::string(posix))).generic_string();
}

// `text` with each of `paths` (POSIX absolute) as onDrive gives it
std::string withAbsolute(std::string text, std::initializer_list<std::string_view> paths) {
    for (std::string_view p : paths) {
        const std::string to = onDrive(p);
        for (std::size_t at = text.find(p); at != std::string::npos; at = text.find(p, at + to.size())) {
            text.replace(at, p.size(), to);
        }
    }
    return text;
}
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
    r = api.call(kSecondaryStructure, Table{}, restraintsContext({{"secstruct", chosen(bad.generic_string(), "secstruct")}}));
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
    // pairs_file (WG-28): restraints::pairsFileText of the pairs, window and offset of the settings
    rs::Settings settings;
    settings.r1 = 2.0, settings.r2 = 2.5, settings.r4 = 4.25, settings.rk3 = 7.5, settings.offset = 3;
    const std::vector<wf::rna::TypedPair> pairs{{1, 14, "GC"}, {2, 13, "GU"}};
    EXPECT_EQ(api.eval(R"lua(
        return mdb.restraints.pairs_file({mdb.tuple(1, 14, "GC"), mdb.tuple(2, 13, "GU")},
                                         {r1 = 2.0, r2 = 2.5, r3 = 3.2, r4 = 4.25, rk2 = 10.0, rk3 = 7.5, res_offset = 3},
                                         "typed\nsecondary structure")
    )lua"),
              Value(rs::pairsFileText(pairs, settings, "typed\nsecondary structure")));
    EXPECT_EQ(api.eval("return mdb.restraints.pairs_file({}, {})"), Value(rs::pairsFileText({}, rs::Settings{})));
    EXPECT_EQ(api.eval("local ok, e = pcall(mdb.restraints.pairs_file, {{1, 2, 'GA'}}, {}) return e.type"),
              Value("ValueError"));
}

// is_water (WG-29): the names `pdb prep` removes as water (chem::isPrepWater), after strip / upper
TEST(AmberRestraintsCore, LuaIsWater) {
    Api api;
    for (const char* name : {"HOH", "wat", " SPC ", "T3P", "TIP3", "DOD", "OPC"}) {
        EXPECT_EQ(api.eval(std::string("return mdb.chem.is_water('") + name + "')"), Value(true)) << name;
    }
    for (const char* name : {"G", "MG", "NA", "VRT", ""}) {
        EXPECT_EQ(api.eval(std::string("return mdb.chem.is_water('") + name + "')"), Value(false)) << name;
    }
}


// ---- MDATK's Amber tests (tests/test_workflows.py), through the Lua generators --------------------------------

const wf::Generators& bundled() {
    static const wf::Generators registry = [] {
        wf::Generators out;
        lua::registerBuiltInSteps(out);
        return out;
    }();
    return registry;
}

constexpr const char* kStamp = "20261015-1432";

mdbridge::core::WorkflowParams workflowOf(std::vector<mdbridge::core::PlanNode> nodes,
                                          std::vector<mdbridge::core::PlanEdge> edges = {}) {
    mdbridge::core::WorkflowParams w;
    w.project_name = "apt1";
    w.stamp = kStamp;
    w.nodes = std::move(nodes);
    w.edges = std::move(edges);
    return w;
}

mdbridge::core::PlanNode nodeOf(std::string id, std::string tool, std::int64_t step, Table settings, Table files) {
    mdbridge::core::PlanNode n;
    n.id = std::move(id);
    n.tool = std::move(tool);
    n.step = step;
    n.settings = std::move(settings);
    n.files = std::move(files);
    return n;
}

wf::Plan planOf(mdbridge::core::WorkflowParams w) {
    wf::PlanOptions options;
    options.root = "/tmp/mdbridge-amber-plan";
    options.generators = &bundled();
    return wf::Plan(std::move(w), options);
}

// test_workflows.step: one step "x" with the settings and hand-picked files
wf::Plan step(const std::string& tool, Table settings, Table files, std::int64_t stepNo = 1) {
    return planOf(workflowOf({nodeOf("x", tool, stepNo, std::move(settings), std::move(files))}));
}

std::vector<std::string> messages(const wf::Plan& plan, std::string_view level = {}, const std::string& id = "x") {
    std::vector<std::string> out;
    for (const wf::Issue& i : plan.at(id).issues) {
        if (level.empty() || i.level == level) {
            out.push_back(i.message);
        }
    }
    return out;
}

bool anyContains(const std::vector<std::string>& texts, std::string_view part) {
    return std::any_of(texts.begin(), texts.end(), [&](const std::string& t) { return t.find(part) != std::string::npos; });
}

std::map<std::string, wf::GeneratedFile> generated(wf::Plan& plan, const std::string& id = "x") {
    std::map<std::string, wf::GeneratedFile> out;
    for (const wf::GeneratedFile& f : plan.files(id)) {
        out.emplace(f.name, f);
    }
    return out;
}

const std::string& content(const std::map<std::string, wf::GeneratedFile>& files, const std::string& name) {
    const auto it = files.find(name);
    if (it == files.end()) {
        static const std::string kMissing = "<missing>";
        ADD_FAILURE() << "no file " << name;
        return kMissing;
    }
    return it->second.content;
}

std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            if (start < text.size()) {
                out.push_back(text.substr(start));
            }
            break;
        }
        out.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return out;
}

std::size_t indexOf(const std::vector<std::string>& list, const std::string& item) {
    const auto it = std::find(list.begin(), list.end(), item);
    EXPECT_NE(it, list.end()) << item;
    return static_cast<std::size_t>(it - list.begin());
}

bool contains(const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; }

Array defaultStages() {
    const Value settings(mdbridge::core::stepType("amber-md").normalise(Table{}, nullptr, [](const std::string&) {}));
    return *settings.find("stages")->get<Array>();
}

Value& stageField(Array& stages, std::size_t k, const std::string& key) {
    Table& t = *stages.at(k).get<Table>();
    for (auto& [name, value] : t) {
        if (name == key) {
            return value;
        }
    }
    t.emplace_back(key, Value());
    return t.back().second;
}

const Table kStructure{{"structure", Value("/x.pdb")}};

// USER_HEAT / USER_EQ_FREE / USER_MIN1 of test_amber_stage_files_reproduce_the_reference_protocol, with
// the DISANG file and restraint mask of this plan
TEST(AmberMdatkTests, StageFilesReproduceTheReferenceProtocol) {
    Array stages = defaultStages();
    stageField(stages, 2, "title") = Value("Heat 0 -> 300 K, RNA restrained");
    stageField(stages, 0, "posres_mask") = Value(":1-73");
    wf::Plan plan = step("amber-md", Table{{"stages", Value(stages)}},
                         Table{{"topology", Value("/x.parm7")}, {"coordinates", Value("/x.rst7")},
                               {"restraints", Value("/d/helix.dist")}});
    const auto files = generated(plan);
    EXPECT_EQ(content(files, "apt1_01_heat_20261015-1432.in"),
              withAbsolute("Heat 0 -> 300 K, RNA restrained\n&cntrl\n  imin=0, irest=0, ntx=1,\n  nstlim=25000, dt=0.002,\n"
                           "  ntc=2, ntf=2, tol=1.0e-6,\n  ntb=1, ntp=0, cut=10.0,\n  ntt=3, gamma_ln=1.0, tempi=0.0, temp0=300.0,\n"
                           "  ntr=0,\n  nmropt=1,\n  ntpr=500, ntwx=500, ntwr=5000,\n  ioutfm=1,\n/\n&wt type='END' /\n"
                           "DISANG=/d/helix.dist\n",
                           {"/d/helix.dist"}));
    EXPECT_EQ(content(files, "apt1_01_eq-free_20261015-1432.in"),
              withAbsolute("Unrestrained NPT eq\n&cntrl\n  imin=0, irest=1, ntx=5,\n  nstlim=50000, dt=0.002,\n  ntc=2, ntf=2,\n"
                           "  ntb=2, ntp=1, pres0=1.0, taup=1.0, cut=10.0,\n  ntt=3, gamma_ln=1.0, temp0=300.0,\n  ntr=0,\n"
                           "  nmropt=1,\n  ntpr=500, ntwx=500, ntwr=5000,\n  ioutfm=1,\n/\n&wt type='END' /\nDISANG=/d/helix.dist\n"
                           "LISTOUT=POUT\n",
                           {"/d/helix.dist"}));
    EXPECT_EQ(content(files, "apt1_01_min1_20261015-1432.in"),
              "Minimize water/ions, RNA restrained\n&cntrl\n  imin=1, maxcyc=2000, ncyc=500,\n  ntmin=1,\n"
              "  ntb=1, ntp=0, cut=10.0,\n  ntc=1, ntf=1,\n  ntr=1, restraint_wt=10.0,\n  restraintmask=':1-73',\n"
              "  ntpr=100,\n/\n");
    // a ramp without distance restraints; the Monte Carlo barostat with a seed and extra settings
    Array ramp = defaultStages();
    stageField(ramp, 2, "ramp") = Value(true);
    stageField(ramp, 2, "distres") = Value(false);
    stageField(ramp, 3, "barostat") = Value("mc");
    stageField(ramp, 3, "ig") = Value(42);
    stageField(ramp, 3, "extra_cntrl") = Value("nscm=1000");
    wf::Plan p2 = step("amber-md", Table{{"stages", Value(ramp)}},
                       Table{{"topology", Value("/x.parm7")}, {"coordinates", Value("/x.rst7")},
                             {"restraints", Value("/d/h.dist")}});
    const auto f2 = generated(p2);
    const std::string& heat = content(f2, "apt1_01_heat_20261015-1432.in");
    EXPECT_TRUE(contains(heat, "temp0=0.0") &&
                contains(heat, "&wt type='TEMP0', istep1=0, istep2=20000, value1=0.0, value2=300.0 /"));
    EXPECT_TRUE(contains(heat, "nmropt=1,") && !contains(heat, "DISANG"));
    const std::string& eq = content(f2, "apt1_01_eq_20261015-1432.in");
    EXPECT_TRUE(contains(eq, "barostat=2, mcbarint=100") && !contains(eq, "taup") && contains(eq, "ig=42") &&
                contains(eq, "nscm=1000,"));
}

mdbridge::core::WorkflowParams amberPlan(Table build = {}, Table md = {}) {
    Table restraints{{"sequence", Value("GGGCAC GUGCCC")}, {"dotbracket", Value("(((((( ))))))")}};
    auto w = workflowOf({nodeOf("b", "amber-build", 1, std::move(build), Table{{"structure", Value("/tmp/missing/model.pdb")}}),
                         nodeOf("r", "amber-restraints", 2, restraints, {}), nodeOf("m", "amber-md", 3, std::move(md), {})});
    for (const auto& [src, out, dst, in] : std::vector<std::array<const char*, 4>>{
             {"b", "topology", "r", "topology"}, {"b", "topology", "m", "topology"},
             {"b", "coordinates", "m", "coordinates"}, {"r", "restraints", "m", "restraints"}}) {
        mdbridge::core::PlanEdge e;
        e.source = src;
        e.output = out;
        e.target = dst;
        e.input = in;
        w.edges.push_back(e);
    }
    return w;
}

TEST(AmberMdatkTests, PlanChainsFileNames) {
    wf::Plan plan = planOf(amberPlan());
    const wf::ResolvedStep& md = plan.at("m");
    ASSERT_TRUE(md.ctx.has_value());
    EXPECT_EQ(md.ctx->inp("topology"), "../01_amber-build/apt1_01_parmed_20261015-1432.parm7");
    EXPECT_EQ(md.ctx->inp("coordinates"), "../01_amber-build/apt1_01_tleap_20261015-1432.rst7");
    EXPECT_EQ(md.ctx->inp("restraints"), "../02_amber-restraints/apt1_02_helix_20261015-1432.dist");
    const auto files = generated(plan, "m");
    EXPECT_TRUE(contains(content(files, "apt1_03_heat_20261015-1432.in"),
                         "DISANG=../02_amber-restraints/apt1_02_helix_20261015-1432.dist"));
    const std::string& script = content(files, "apt1_03_amber-md_20261015-1432.sh");
    EXPECT_TRUE(contains(script, "TOP=\"../01_amber-build/apt1_01_parmed_20261015-1432.parm7\""));
    EXPECT_TRUE(contains(script, "-c ../01_amber-build/apt1_01_tleap_20261015-1432.rst7 -ref ../01_amber-build/"));
    EXPECT_TRUE(contains(script, "-c apt1_03_min1_20261015-1432.rst7 -ref apt1_03_min1_20261015-1432.rst7"));
    EXPECT_FALSE(contains(script, "-o apt1_03_prod"));
    const wf::GeneratedFile& prod = files.at("apt1_03_amber-prod_20261015-1432.sh");
    EXPECT_EQ(prod.role, "run-separate");
    EXPECT_TRUE(contains(prod.content, "-c apt1_03_eq-free_20261015-1432.rst7"));
    const wf::PortValue* trajectory = wf::findPort(md.outputs, "trajectory");
    ASSERT_NE(trajectory, nullptr);
    EXPECT_EQ(trajectory->paths, std::vector<std::string>{"03_amber-md/apt1_03_prod_20261015-1432.nc"});
}

TEST(AmberMdatkTests, AmberBuildFiles) {
    wf::Plan plan = step("amber-build",
                         Table{{"mg_count", Value(6)}, {"two_pass", Value(true)}, {"lrna", Value(true)},
                               {"lrna_ranges", Value("A:45-73")}, {"cp_source", Value("frcmod")},
                               {"extra_libs", Value("LRNA.lib")}, {"extra_frcmod", Value("frcmod.LRNA")},
                               {"leap_before_params", Value("addAtomTypes { { \"LD\" \"O\" \"sp3\" } }")},
                               {"hmr", Value(true)}, {"mg_model", Value("1264")}, {"water", Value("opc")}},
                         Table{{"structure", Value("/data/model.pdb")}});
    EXPECT_TRUE(messages(plan, "error").empty());
    const auto files = generated(plan);
    const std::vector<std::string> wet = lines(content(files, "apt1_01_tleap_20261015-1432.leap"));
    ASSERT_GE(wet.size(), 9u);
    EXPECT_EQ(std::vector<std::string>(wet.begin() + 2, wet.begin() + 9),
              (std::vector<std::string>{"source leaprc.RNA.OL3", "source leaprc.water.opc",
                                        "addAtomTypes { { \"LD\" \"O\" \"sp3\" } }",
                                        "loadamberparams frcmod.99bsc0-chiol3-CaseP", "loadamberparams frcmod.LRNA",
                                        "loadamberparams frcmod.ionslm_1264_opc", "loadOff LRNA.lib"}));
    indexOf(wet, "mol = loadpdb \"apt1_01_lrna-dry_20261015-1432.pdb\"");
    indexOf(wet, "solvateoct mol OPCBOX 15.0");
    EXPECT_LT(indexOf(wet, "addIonsRand mol Na+ 0"), indexOf(wet, "addIonsRand mol MG 6"));
    EXPECT_LT(indexOf(wet, "addIonsRand mol MG 6"), indexOf(wet, "addIonsRand mol Cl- 12"));
    const std::string& dry = content(files, "apt1_01_tleap-dry_20261015-1432.leap");
    EXPECT_TRUE(!contains(dry, "solvate") && !contains(dry, "water") &&
                contains(dry, "loadpdb \"apt1_01_lrna_20261015-1432.pdb\""));
    const std::string& pm = content(files, "apt1_01_parmed_20261015-1432.in");
    EXPECT_TRUE(contains(pm, "addLJType @%NB,NC\nchangeLJPair @%NB,NC @%H 2.1 0.63"));
    EXPECT_TRUE(contains(pm, "changeLJPair @%H4 @%OS 2.9308 0.0505") && contains(pm, "add12_6_4 :MG watermodel OPC"));
    EXPECT_TRUE(contains(pm, "HMassRepartition") && contains(pm, "outparm apt1_01_parmed_20261015-1432.parm7\n"));
    EXPECT_FALSE(contains(content(files, "apt1_01_parmed-dry_20261015-1432.in"), "HMassRepartition"));
    // D3: MDBridge's pdb clean instead of the embedded pdbtools.py; WG-29: pdb prep instead of prep.py
    const std::string& sh = content(files, "apt1_01_amber-build_20261015-1432.sh");
    std::vector<std::size_t> order;
    // the input path as the plan writes it: a drive path on Windows (WG-17)
    EXPECT_TRUE(contains(sh, "\"$MDBRIDGE\" pdb prep " + onDrive("/data/model.pdb") + " apt1_01_prep_20261015-1432.pdb\n"));
    for (const char* part : {"\"$MDBRIDGE\" pdb prep ",
                             "ERROR: mdbridge pdb prep did not write apt1_01_prep_20261015-1432.pdb",
                             "\"$MDBRIDGE\" pdb clean apt1_01_prep", "tleap -f apt1_01_tleap-dry",
                             "parmed -O apt1_01_tleap-dry", "ambpdb -p apt1_01_parmed-dry",
                             "\"$MDBRIDGE\" pdb clean apt1_01_ambpdb", "tleap -f apt1_01_tleap_", "parmed -O apt1_01_tleap_"}) {
        order.push_back(sh.find(part));
        EXPECT_NE(order.back(), std::string::npos) << part;
    }
    EXPECT_TRUE(std::is_sorted(order.begin(), order.end()));
    EXPECT_TRUE(contains(sh, "clean apt1_01_ambpdb_20261015-1432.pdb -o apt1_01_lrna-dry_20261015-1432.pdb --scheme amber "
                             "--no-detect"));
    EXPECT_TRUE(contains(sh, "MDBRIDGE=\"${MDBRIDGE:-mdbridge}\""));
    EXPECT_EQ(files.count("apt1_01_pdbtools_20261015-1432.py"), 0u);
    EXPECT_EQ(files.count("apt1_01_prep_20261015-1432.py"), 0u);
    EXPECT_FALSE(contains(sh, "python3"));
    const wf::PortValue* top = wf::findPort(plan.at("x").outputs, "topology");
    ASSERT_NE(top, nullptr);
    const Value data(top->data);
    for (const char* key : {"hmr", "c4", "nbfix"}) {
        EXPECT_EQ(*data.find(key), Value(true)) << key;
    }
    // split_types (on by default, D9): with the own CP frcmod both types are separated
    wf::Plan split = step("amber-build", Table{{"cp_source", Value("frcmod")}}, kStructure);
    EXPECT_TRUE(contains(content(generated(split), "apt1_01_parmed_20261015-1432.in"), "addLJType @%HO\naddLJType @%O2\n#"));
}


TEST(AmberMdatkTests, AmberBuildErrors) {
    const std::vector<std::pair<Table, std::string>> cases{
        {Table{{"rna_ff", Value("ol3")}}, "NBfix19 / 0BPh masks assume the OL3 + CP"},
        {Table{{"water", Value("tip4pd")}, {"mg_model", Value("1264")}, {"mg_count", Value(2)}}, "no 12-6-4 ion parameters"},
        {Table{{"lrna_ranges", Value("45-x")}}, "L ranges: cannot read residue range"},
    };
    for (const auto& [settings, expected] : cases) {
        const wf::Plan plan = step("amber-build", settings, kStructure);
        EXPECT_TRUE(anyContains(messages(plan, "error"), expected)) << expected;
    }
}

TEST(AmberMdatkTests, AmberBuildWarnings) {
    const wf::Plan plan = step("amber-build", Table{{"two_pass", Value(true)}, {"buffer", Value(8.0)}, {"rna_ff", Value("shaw")},
                                                    {"nbfix19", Value(false)}, {"bph0", Value(false)}},
                               kStructure);
    const std::vector<std::string> warn = messages(plan, "warning");
    EXPECT_TRUE(anyContains(warn, "below 10") && anyContains(warn, "TIP4P-D"));
    // D9: without split_types the merged HO / HW types are a warning (MDATK 0.0.5.1), on by default
    EXPECT_FALSE(anyContains(messages(step("amber-build", {}, kStructure)), "HO the same Lennard-Jones type"));
    const wf::Plan merged = step("amber-build", Table{{"split_types", Value(false)}}, kStructure);
    EXPECT_TRUE(anyContains(messages(merged, "warning"), "HO the same Lennard-Jones type as water HW"));
}

// WG-29: the preparation's settings as `pdb prep` flags; MDATK 0.0.12's drop_virtual (on by default) with
// its check of an existing input; the solute residue count without WG-25's waters and the virtual residues
TEST(AmberMdatkTests, AmberBuildPrepAndVirtualResidues) {
    const auto prepLine = [](wf::Plan plan) {
        for (const std::string& line : lines(content(generated(plan), "apt1_01_amber-build_20261015-1432.sh"))) {
            if (line.rfind("\"$MDBRIDGE\" pdb prep ", 0) == 0) {
                return line;
            }
        }
        return std::string("<none>");
    };
    EXPECT_EQ(prepLine(step("amber-build", {}, kStructure)),
              "\"$MDBRIDGE\" pdb prep " + onDrive("/x.pdb") + " apt1_01_prep_20261015-1432.pdb");
    EXPECT_EQ(prepLine(step("amber-build", Table{{"strip_5p", Value(false)}, {"gap_ter", Value(false)},
                                                 {"strip_water", Value(false)}, {"drop_virtual", Value(false)}},
                            kStructure)),
              "\"$MDBRIDGE\" pdb prep " + onDrive("/x.pdb") +
                  " apt1_01_prep_20261015-1432.pdb --keep-5p --no-gap-ter --keep-water --keep-virtual");
    // without the preparation, the cp library and the L-RNA naming the script runs no MDBridge
    wf::Plan barePlan = step("amber-build", Table{{"prep", Value(false)}, {"lrna", Value(false)}, {"cp_source", Value("frcmod")},
                                                  {"cp_frcmod", Value("/x.frcmod")}},
                             kStructure);
    const std::string bare = content(generated(barePlan), "apt1_01_amber-build_20261015-1432.sh");
    EXPECT_FALSE(contains(bare, "MDBRIDGE"));
    EXPECT_FALSE(contains(bare, "python3"));

    TempDir tmp;
    const fs::path pdb = tmp.path() / "model.pdb";
    const auto atom = [](int serial, const char* name, const char* res, char chain, int number) {
        char line[81];
        std::snprintf(line, sizeof line, "ATOM  %5d %-4s %-3s %c%4d    %8.3f%8.3f%8.3f  1.00  0.00\n", serial, name, res,
                      chain, number, 1.0 * serial, 0.0, 0.0);
        return std::string(line);
    };
    mdbridge::test::writeFile(pdb, atom(1, "P", "G", 'A', 1) + atom(2, "C1'", "G", 'A', 1) + atom(3, "C1'", "C", 'A', 2) +
                                       atom(4, "O", "SPC", 'W', 1) + atom(5, "O", "T3P", 'W', 2) +
                                       atom(6, "ORIG", "VRT", 'Z', 1) + atom(7, "X", "VRT", 'Z', 1) +
                                       atom(8, "Y", "XXX", 'Z', 2) + "END\n");
    const Table input{{"structure", Value(fs::absolute(pdb).generic_string())}};
    wf::Plan dropped = step("amber-build", {}, input);
    EXPECT_TRUE(anyContains(messages(dropped, "info"), "model.pdb: 2 Rosetta virtual residue(s) (VRT / XXX) are removed "
                                                       "before tleap"));
    EXPECT_EQ(*Value(wf::findPort(dropped.at("x").outputs, "topology")->data).find("solute_residues"), Value(2));
    wf::Plan kept = step("amber-build", Table{{"drop_virtual", Value(false)}}, input);
    EXPECT_TRUE(anyContains(messages(kept, "warning"), "model.pdb has 2 Rosetta virtual residue(s) (VRT / XXX): tleap "
                                                       "cannot type their atoms; tick 'Remove Rosetta virtual residues'"));
    EXPECT_EQ(*Value(wf::findPort(kept.at("x").outputs, "topology")->data).find("solute_residues"), Value(4));
    wf::Plan raw = step("amber-build", Table{{"prep", Value(false)}}, input);
    EXPECT_TRUE(anyContains(messages(raw, "warning"), "model.pdb has 2 Rosetta virtual residue(s)"));
}

TEST(AmberMdatkTests, AmberBuildOptimisedMgFiles) {
    wf::Plan plan = step("amber-build", Table{{"mg_count", Value(4)}, {"mg_model", Value("nano")}, {"water", Value("tip3p")},
                                              {"split_types", Value(true)}, {"parmed_extra", Value("addLJType @%P")}},
                         kStructure);
    EXPECT_TRUE(messages(plan, "error").empty());
    const Value data(wf::findPort(plan.at("x").outputs, "topology")->data);
    EXPECT_EQ(*data.find("mg_pairs"), Value("nanoMg"));
    EXPECT_EQ(*data.find("c4"), Value(false));
    const auto files = generated(plan);
    const std::string& frc = content(files, "apt1_01_mg_20261015-1432.frcmod");
    // D9 (MDATK 0.0.5): both type names of the ion
    EXPECT_TRUE(contains(frc, "NONB\n  Mg2+     0.57545262  93.16414946\n  MG       0.57545262  93.16414946\n"));
    const std::vector<std::string> leap = lines(content(files, "apt1_01_tleap_20261015-1432.leap"));
    EXPECT_LT(indexOf(leap, "loadamberparams apt1_01_mg_20261015-1432.frcmod"),
              indexOf(leap, "mol = loadpdb \"apt1_01_lrna_20261015-1432.pdb\""));
    EXPECT_LT(indexOf(leap, "source leaprc.water.tip3p"), indexOf(leap, "loadamberparams apt1_01_mg_20261015-1432.frcmod"));
    const std::string& pm = content(files, "apt1_01_parmed_20261015-1432.in");
    const std::vector<std::string> pl = lines(pm);
    std::size_t firstMg = pl.size();
    std::size_t lastAdd = 0;
    std::size_t pairs = 0;
    for (std::size_t k = 0; k < pl.size(); ++k) {
        if (pl[k].rfind("changeLJPair :MG", 0) == 0 && firstMg == pl.size()) {
            firstMg = k;
        }
        if (pl[k].rfind("addLJType", 0) == 0) {
            lastAdd = k;
        }
        if (pl[k].rfind("changeLJPair :MG @%", 0) == 0) {
            ++pairs;
        }
    }
    EXPECT_LT(lastAdd, firstMg);
    EXPECT_TRUE(contains(pm, "changeLJPair :MG @%O2 2.55761105 1.10579359"));
    EXPECT_TRUE(contains(pm, "changeLJPair :MG @%N\\* ") && contains(pm, "changeLJPair :MG :Cl- 5.48171"));
    EXPECT_EQ(pairs, 27u + 2u + 2u);  // + the CP types OP, OR; + the twins of the L-RNA types LD, LH (D9)
    EXPECT_TRUE(contains(pm, "# LD as OS\nchangeLJPair :MG @%LD ") && contains(pm, "# LH as OH\nchangeLJPair :MG @%LH "));
    EXPECT_TRUE(contains(pm, "doi:10.1021/acs.jctc.0c01281"));
    wf::Plan noCl = step("amber-build", Table{{"mg_count", Value(4)}, {"mg_model", Value("micro")}, {"water", Value("spce")},
                                              {"mg_cl_pair", Value(false)}},
                         kStructure);
    EXPECT_FALSE(contains(content(generated(noCl), "apt1_01_parmed_20261015-1432.in"), ":Cl-"));
    wf::Plan plain = step("amber-build", Table{{"mg_count", Value(4)}}, kStructure);
    const auto pf = generated(plain);
    for (const auto& [name, file] : pf) {
        EXPECT_FALSE(name.size() > 7 && name.compare(name.size() - 7, 7, ".frcmod") == 0) << name;
    }
    EXPECT_FALSE(contains(content(pf, "apt1_01_parmed_20261015-1432.in"), ":MG"));
}

TEST(AmberMdatkTests, AmberBuildOptimisedMgChecks) {
    const std::vector<std::tuple<Table, std::string, std::string>> cases{
        {Table{{"mg_model", Value("nano")}, {"water", Value("opc3")}, {"mg_count", Value(2)}}, "error",
         "no published nanoMg parameters for OPC3"},
        {Table{{"mg_model", Value("nano")}, {"mg_count", Value(0)}}, "warning", "no Mg²⁺ is added"},
        {Table{{"mg_model", Value("micro")}, {"mg_count", Value(2)}, {"rna_ff", Value("ljbb")}, {"nbfix19", Value(false)},
               {"bph0", Value(false)}},
         "warning", "fitted with parmBSC0χOL3"},
        {Table{{"mg_model", Value("micro")}, {"mg_count", Value(2)}, {"parmed_extra", Value("changeLJPair :MG @%O2 2.5 1.0")}},
         "warning", "applied after the extra ParmEd commands"},
        {Table{{"mg_model", Value("micro")}, {"mg_count", Value(2)}}, "info", "Smith-Dang"},
    };
    for (const auto& [settings, level, expected] : cases) {
        EXPECT_TRUE(anyContains(messages(step("amber-build", settings, kStructure), level), expected)) << expected;
    }
}

TEST(AmberMdatkTests, AmberMdChecks) {
    Table go{{"name", Value("go")}, {"kind", Value("md")}, {"restart", Value("continue")}, {"dt", Value(0.004)},
             {"temp0", Value(310.0)}};
    Table go2{{"name", Value("go2")}, {"kind", Value("md")}, {"dt", Value(0.002)}, {"temp0", Value(300.0)},
              {"shake", Value(false)}, {"ramp", Value(true)}, {"ramp_steps", Value(std::int64_t{1000000000})}};
    Table md{{"stages", Value(Array{Value(Table{{"name", Value("min")}, {"kind", Value("min")}}), Value(go), Value(go2)})}};
    const wf::Plan plan = planOf(amberPlan({}, md));
    const std::vector<std::string> all = messages(plan, {}, "m");
    for (const char* text : {"cannot continue velocities after a minimisation", "needs hydrogen mass repartitioning",
                             "dt > 0.001 ps needs SHAKE", "the ramp is longer than the stage",
                             "MD stages use different temperatures"}) {
        EXPECT_TRUE(anyContains(all, text)) << text;
    }
    const Table files{{"topology", Value("/x.parm7")}, {"coordinates", Value("/x.rst7")}};
    EXPECT_TRUE(anyContains(messages(step("amber-md", {}, files), "error"),
                            "min2, heat, eq, eq-free, prod use helix distance restraints"));
    Table withDist = files;
    withDist.emplace_back("restraints", Value("/x.dist"));
    EXPECT_TRUE(anyContains(messages(step("amber-md", Table{{"engine", Value("pmemd.MPI")}, {"mpi_launcher", Value("srun")}},
                                          withDist),
                                     "warning"),
                            "does not contain {n}"));
}

TEST(AmberMdatkTests, AmberMdSegmentsAndEngines) {
    Array stages = defaultStages();
    stageField(stages, stages.size() - 1, "segments") = Value(3);
    wf::Plan plan = step("amber-md",
                         Table{{"stages", Value(stages)}, {"engine", Value("pmemd.MPI")}, {"nproc", Value(16)},
                               {"min_engine", Value("pmemd")}, {"resume", Value(false)}},
                         Table{{"topology", Value("/x.parm7")}, {"coordinates", Value("/x.rst7")}, {"restraints", Value("/x.dist")}},
                         4);
    const auto files = generated(plan);
    const std::string& prod = content(files, "apt1_04_amber-prod_20261015-1432.sh");
    EXPECT_TRUE(contains(prod, "PMEMD=\"mpirun -np 16 pmemd.MPI\""));
    EXPECT_TRUE(contains(prod, "-o apt1_04_prod-002_20261015-1432.out") && contains(prod, "-c apt1_04_prod-002_20261015-1432.rst7"));
    EXPECT_FALSE(contains(prod, "finished"));
    const std::string& main = content(files, "apt1_04_amber-md_20261015-1432.sh");
    // inside the block skipped once production has finished (MDATK 0.0.10, WG-44; 0.1.4.1's test says the same)
    EXPECT_TRUE(contains(main, "\n  pmemd -O -i apt1_04_min1") && contains(main, "$PMEMD -O -i apt1_04_heat"));
    std::vector<std::string> want;
    for (int k = 1; k <= 3; ++k) {
        want.push_back("04_amber-md/apt1_04_prod-00" + std::to_string(k) + "_20261015-1432.nc");
    }
    EXPECT_EQ(wf::findPort(plan.at("x").outputs, "trajectory")->paths, want);
}

// test_restraints_from_topology_and_generated_script: the plan-time DISANG file equals what the
// script writes from the topology (WG-28: `workflow restraints --pairs` on the step's pairs file, whose
// reading and writing are restraints.hpp's: tests/cli/test_restraints_command.cpp runs the command)
TEST(AmberMdatkTests, RestraintsFromTopologyAndGeneratedScript) {
    const std::string topology = (kData / "topology" / "demo_dry.parm7").string();
    const Table s{{"sequence", Value("GCAUGGCAUCGA UCGAUGCCAUGC")}, {"dotbracket", Value("(((((((((((( ))))))))))))")}};
    wf::Plan plan = step("amber-restraints", s, Table{{"topology", Value(topology)}});
    EXPECT_TRUE(messages(plan, "error").empty());
    const auto files = generated(plan);
    const std::string& direct = content(files, "apt1_01_helix_20261015-1432.dist");
    std::size_t count = 0;
    for (std::size_t at = direct.find("&rst"); at != std::string::npos; at = direct.find("&rst", at + 1)) {
        ++count;
    }
    EXPECT_EQ(count, 31u);  // 7 G-C pairs x 3 + 5 A-U pairs x 2
    EXPECT_EQ(direct.rfind("# 1 O6 -- 24 N4\n&rst\n iat=", 0), 0u);
    EXPECT_EQ(files.count("apt1_01_helix_20261015-1432.py"), 0u);
    const rs::PairsFile pairs = rs::parsePairsFile(content(files, "apt1_01_helix_20261015-1432.pairs"), "p.pairs");
    EXPECT_EQ(pairs.pairs.size(), 12u);
    EXPECT_EQ(rs::restraintText(rs::readParm7Names(topology), pairs.pairs, rs::restraintWindow(pairs.settings),
                                pairs.settings.offset),
              direct);
    const std::string& sh = content(files, "apt1_01_amber-restraints_20261015-1432.sh");
    EXPECT_TRUE(contains(sh, "\nMDBRIDGE=\"${MDBRIDGE:-mdbridge}\"\n"));
    EXPECT_TRUE(contains(sh, "\n# 12 base pairs from the typed secondary structure\n\"$MDBRIDGE\" workflow restraints --top " +
                                 onDrive(topology) + " --pairs apt1_01_helix_20261015-1432.pairs -o "
                                 "apt1_01_helix_20261015-1432.dist\n[ -s \"apt1_01_helix_20261015-1432.dist\" ] || { echo "
                                 "\"ERROR: mdbridge workflow restraints did not write apt1_01_helix_20261015-1432.dist\""))
        << sh;
    Table shifted = s;
    shifted.emplace_back("res_offset", Value(1));
    const std::vector<std::string> bad = messages(step("amber-restraints", shifted, Table{{"topology", Value(topology)}}), "error");
    EXPECT_TRUE(anyContains(bad, "expects") || anyContains(bad, "does not exist"));
    const wf::Plan wob = step("amber-restraints", Table{{"sequence", Value("GGGG UCCC")}, {"dotbracket", Value("(((( ))))")}},
                              Table{{"topology", Value("/nonexistent.parm7")}});
    EXPECT_TRUE(anyContains(messages(wob, "info"), "G·U"));
}

// WG-28: nothing to restrain is an error of the step (the command refuses it, WG-24), worded by why
TEST(AmberMdatkTests, RestraintsWithoutPairsAreAnError) {
    const Table top{{"topology", Value("/x.parm7")}};
    const wf::Plan none = step("amber-restraints", Table{{"sequence", Value("GGGGAAAACCCC")}, {"dotbracket", Value("............")}},
                               top);
    EXPECT_EQ(messages(none, "error"), std::vector<std::string>{"nothing to restrain: the secondary structure has no base pairs"});
    EXPECT_FALSE(anyContains(messages(none, "warning"), "restrainable"));
    const wf::Plan wobble = step("amber-restraints", Table{{"sequence", Value("GGUU")}, {"dotbracket", Value("(())")}}, top);
    EXPECT_EQ(messages(wobble, "error"),
              std::vector<std::string>{"nothing to restrain: the secondary structure contains no restrainable base pairs"});
    EXPECT_TRUE(anyContains(messages(wobble, "info"), "G·U"));
    const wf::Plan ok = step("amber-restraints", Table{{"sequence", Value("GGUU")}, {"dotbracket", Value("(())")},
                                                       {"wobble", Value(true)}},
                             top);
    EXPECT_TRUE(messages(ok, "error").empty());
}

TEST(AmberMdatkTests, MgPairsCoverCpTypesAndWarn) {
    wf::Plan plan = step("amber-build", Table{{"mg_count", Value(2)}, {"mg_model", Value("micro")}, {"water", Value("spce")}},
                         kStructure);
    const auto files = generated(plan);
    const std::string& pm = content(files, "apt1_01_parmed_20261015-1432.in");
    std::string o2;
    std::string op;
    for (const std::string& ln : lines(pm)) {
        if (ln.rfind("changeLJPair :MG @%O2 ", 0) == 0) {
            o2 = ln.substr(22);
        }
        if (ln.rfind("changeLJPair :MG @%OP ", 0) == 0) {
            op = ln.substr(22);
        }
    }
    EXPECT_FALSE(o2.empty());
    EXPECT_EQ(o2, op);
    EXPECT_TRUE(contains(pm, "changeLJPair :MG @%OR "));
    EXPECT_TRUE(contains(content(files, "apt1_01_amber-build_20261015-1432.sh"), "2>&1 | tee apt1_01_parmed_20261015-1432.log"));
    EXPECT_TRUE(anyContains(messages(step("amber-build", Table{{"mg_count", Value(2)}, {"mg_model", Value("micro")},
                                                               {"extra_libs", Value("LRNA.lib")}},
                                          kStructure),
                                     "warning"),
                            "keep the plain combination rule"));
    EXPECT_TRUE(anyContains(messages(step("amber-build", Table{{"mg_count", Value(2)}, {"mg_model", Value("nano")},
                                                               {"mg_cl_pair", Value(false)}},
                                          kStructure),
                                     "warning"),
                            "not a published combination"));
    // the frcmod lies in the plan directory: generators read only files under the plan root (LUA-17)
    const fs::path root("/tmp/mdbridge-amber-plan");
    fs::create_directories(root);
    const fs::path cp = root / "frcmod.cp";
    std::ofstream(cp, std::ios::binary) << "CP correction\nMASS\nOP 16.00\nOR 16.00\n\nNONB\n  OP   1.7493  0.2100\n"
                                           "  OR   1.7718  0.1700\n";
    const std::vector<std::string> warn = messages(
        step("amber-build", Table{{"cp_source", Value("frcmod")}, {"cp_frcmod", Value("frcmod.cp")}}, kStructure), "warning");
    std::error_code ignored;
    fs::remove(cp, ignored);
    EXPECT_TRUE(anyContains(warn, "OP, OR") && anyContains(warn, "no effect"));
    // AM-03: NBfix19's HO-OS pair with an own CP frcmod reaches the ribose O4'
    EXPECT_TRUE(anyContains(warn, "also acts on the ribose O4'"));
}

TEST(AmberMdatkTests, CpLibraryAndTip4p2005) {
    wf::Plan plan = step("amber-build", Table{{"mg_count", Value(4)}, {"mg_model", Value("nano")}, {"water", Value("tip4p2005")},
                                              {"split_types", Value(true)}},
                         kStructure);
    EXPECT_TRUE(messages(plan, "error").empty());
    EXPECT_TRUE(anyContains(messages(plan, "warning"), "Na+ parameters exist for TIP4P/2005"));
    const auto files = generated(plan);
    const std::vector<std::string> leap = lines(content(files, "apt1_01_tleap_20261015-1432.leap"));
    ASSERT_GE(leap.size(), 12u);
    EXPECT_EQ(std::vector<std::string>(leap.begin() + 2, leap.begin() + 12),
              (std::vector<std::string>{"source leaprc.RNA.OL3", "source leaprc.water.tip4pew", "loadamberparams frcmod.tip4p2005",
                                        "loadOff tip4p2005box.off", "WAT = TIP4P2005", "HOH = TIP4P2005",
                                        "addAtomTypes { { \"LD\" \"O\" \"sp3\" } { \"LH\" \"O\" \"sp3\" } }",
                                        "addAtomTypes { { \"OR\" \"O\" \"sp3\" } }", "loadamberparams frcmod.cp",
                                        "loadOff RNA_CP.lib"}));
    EXPECT_LT(indexOf(leap, "loadOff RNA_CP.lib"), indexOf(leap, "loadamberparams apt1_01_mg_20261015-1432.frcmod"));
    indexOf(leap, "solvateoct mol TIP4P2005BOX 15.0");
    EXPECT_TRUE(contains(content(files, "apt1_01_mg_20261015-1432.frcmod"), "  Cl-      2.82559616  0.01025024"));
    const std::string& pm = content(files, "apt1_01_parmed_20261015-1432.in");
    for (const char* line : {"changeLJPair @%HO @%OP 2.73 0.01", "changeLJPair @%HO @%OR 3.03 0.01",
                             "changeLJPair @%H5 @%OR 2.8808 0.0505", "changeLJPair @%H4 @%OR 2.9308 0.0505"}) {
        EXPECT_TRUE(contains(pm, line)) << line;
    }
    EXPECT_TRUE(!contains(pm, "changeLJPair @%HO @%OS") && !contains(pm, "addLJType @%O2"));
    const std::string& sh = content(files, "apt1_01_amber-build_20261015-1432.sh");
    std::vector<std::size_t> order;
    // WG-29: MDBridge's amber cp-lib / amber tip4p2005 instead of MDATK's helpers (no helper file, no python3)
    for (const char* part : {"\nMDBRIDGE=\"${MDBRIDGE:-mdbridge}\"\n", "AMBERHOME=\"${AMBERHOME:-",
                             "\n\"$MDBRIDGE\" amber cp-lib \"$AMBERHOME\" .\n",
                             "ERROR: mdbridge amber cp-lib did not write RNA_CP.lib",
                             "\n\"$MDBRIDGE\" amber tip4p2005 \"$AMBERHOME\" .\n",
                             "ERROR: mdbridge amber tip4p2005 did not write tip4p2005box.off", "\"$MDBRIDGE\" pdb prep",
                             "tleap -f"}) {
        order.push_back(sh.find(part));
        EXPECT_NE(order.back(), std::string::npos) << part;
    }
    EXPECT_TRUE(std::is_sorted(order.begin(), order.end()));
    EXPECT_FALSE(contains(sh, "python3"));
    for (const char* name : {"apt1_01_cp-lib_20261015-1432.py", "apt1_01_tip4p2005_20261015-1432.py"}) {
        EXPECT_EQ(files.count(name), 0u) << name;
    }
    const std::vector<std::string> warn =
        messages(step("amber-build", Table{{"mg_count", Value(2)}, {"water", Value("tip4p2005")}}, kStructure), "warning");
    EXPECT_TRUE(anyContains(warn, "TIP4P-Ew Li & Merz") && anyContains(warn, "Joung-Cheatham"));
}

TEST(AmberMdatkTests, Amber1264WithCpLibraryAndTwoPassRanges) {
    wf::Plan plan = step("amber-build", Table{{"mg_count", Value(2)}, {"mg_model", Value("1264")}, {"water", Value("tip3p")}},
                         kStructure);
    EXPECT_TRUE(contains(content(generated(plan), "apt1_01_parmed_20261015-1432.in"),
                         "add12_6_4 :MG watermodel TIP3P polfile lj_1264_pol_cp.dat"));
    wf::Plan two = step("amber-build", Table{{"two_pass", Value(true)}, {"lrna_ranges", Value("C:50-52")},
                                             {"extra_libs", Value("LRNA.lib")}},
                        kStructure);
    std::string dry;
    for (const std::string& ln : lines(content(generated(two), "apt1_01_amber-build_20261015-1432.sh"))) {
        if (contains(ln, "clean apt1_01_ambpdb")) {
            dry = ln;
        }
    }
    EXPECT_TRUE(contains(dry, "--no-detect") && !contains(dry, "--l-ranges")) << dry;
    const wf::Generator* md = bundled().find("amber-md");
    ASSERT_NE(md, nullptr);
    const Table settings = mdbridge::core::stepType("amber-md").normalise(
        Table{{"dry_pdb", Value(false)}, {"dry_traj", Value(false)}}, nullptr, [](const std::string&) {});
    const std::vector<std::string> resources = md->resources(settings);
    EXPECT_EQ(std::count(resources.begin(), resources.end(), "cpptraj"), 0);
}

TEST(AmberMdatkTests, LrnaForceFieldFixesAreAutomatic) {
    const auto parmedOf = [](wf::Plan& plan) {
        for (const auto& [name, file] : generated(plan)) {
            if (contains(name, "parmed") && name.size() > 3 && name.compare(name.size() - 3, 3, ".in") == 0) {
                return file.content;
            }
        }
        return std::string();
    };
    const auto leapOf = [](wf::Plan& plan) {
        for (const auto& [name, file] : generated(plan)) {
            if (name.size() > 5 && name.compare(name.size() - 5, 5, ".leap") == 0) {
                return file.content;
            }
        }
        return std::string();
    };
    wf::Plan plan = step("amber-build", Table{{"mg_count", Value(2)}}, kStructure);
    const std::string parmed = parmedOf(plan);
    for (const char* line : {"changeLJPair @%HO @%LD 3.03 0.01", "changeLJPair @%H5 @%LD 2.8808 0.0505",
                             "changeLJPair @%H4 @%LD 2.9308 0.0505"}) {
        EXPECT_TRUE(contains(parmed, line)) << line;
    }
    EXPECT_FALSE(contains(parmed, "are not included"));
    EXPECT_TRUE(contains(leapOf(plan), "addAtomTypes { { \"LD\" \"O\" \"sp3\" } { \"LH\" \"O\" \"sp3\" } }"));
    wf::Plan nb = step("amber-build", Table{{"bph0", Value(false)}}, kStructure);
    const std::string nbParmed = parmedOf(nb);
    EXPECT_TRUE(contains(nbParmed, "@%HO @%LD") && !contains(nbParmed, "@%H5 @%LD"));
    wf::Plan off = step("amber-build", Table{{"lrna_fixes", Value(false)}}, kStructure);
    const std::string offParmed = parmedOf(off);
    EXPECT_TRUE(!contains(offParmed, "\nchangeLJPair @%HO @%LD") && contains(offParmed, "are not included"));
    EXPECT_FALSE(contains(leapOf(off), "LD"));
    EXPECT_TRUE(anyContains(messages(step("amber-build", Table{{"lrna_types", Value("L?D")}}, kStructure), "error"),
                            "L-RNA atom types"));
}

// WG-22: TIP4P-D's ions are CHARMM22's
TEST(AmberMdatkTests, Tip4pdCitesTheCharmm22Ions) {
    const wf::Generator* build = bundled().find("amber-build");
    ASSERT_NE(build, nullptr);
    const auto resourcesOf = [&](Table given) {
        return build->resources(mdbridge::core::stepType("amber-build").normalise(given, nullptr, [](const std::string&) {}));
    };
    const std::vector<std::string> tip4pd = resourcesOf(Table{{"water", Value("tip4pd")}, {"mg_count", Value(2)}});
    EXPECT_EQ(std::count(tip4pd.begin(), tip4pd.end(), "ions_charmm22"), 1);
    EXPECT_EQ(std::count(tip4pd.begin(), tip4pd.end(), "ions_jc") + std::count(tip4pd.begin(), tip4pd.end(), "ions_lm126"), 0);
    const std::vector<std::string> spce = resourcesOf(Table{{"mg_count", Value(2)}});
    EXPECT_EQ(std::count(spce.begin(), spce.end(), "ions_charmm22"), 0);
    EXPECT_EQ(std::count(spce.begin(), spce.end(), "ions_lm126"), 1);
    const std::vector<std::string> info =
        messages(step("amber-build", Table{{"water", Value("tip4pd")}, {"mg_count", Value(2)}}, kStructure), "info");
    EXPECT_TRUE(anyContains(info, "frcmod.ions_charmm22") && anyContains(info, "the 12-6 model is CHARMM22's"));
    // a box without ions cites none
    const std::vector<std::string> none =
        resourcesOf(Table{{"water", Value("tip4pd")}, {"neutralize", Value(false)}});
    EXPECT_EQ(std::count(none.begin(), none.end(), "ions_charmm22"), 0);
}

// CH-24 (MDATK 0.1.3 AmberBuildTool._check_protonated): the CCD's N3-protonated cytidine CH in the input or in the
// helix the structure builder plans (its port data) is an error unless an own library has a CH unit or
// addPdbResMap maps the name; the structure builder cites the RNA triple helices of its Hoogsteen kinds (CH-23)
TEST(AmberMdatkTests, AmberBuildChecksProtonatedCytidines) {
    TempDir tmp;
    const fs::path pdb = tmp.path() / "model.pdb";
    const auto atom = [](int serial, const char* res, char chain, int number) {
        char line[81];
        std::snprintf(line, sizeof line, "ATOM  %5d %-4s %-3s %c%4d    %8.3f%8.3f%8.3f  1.00  0.00\n", serial, "C1'", res,
                      chain, number, 1.5 * serial, 0.0, 0.0);
        return std::string(line);
    };
    mdbridge::test::writeFile(pdb, atom(1, "G", 'A', 1) + atom(2, "CH", 'B', 1) + atom(3, "CH", 'B', 2) +
                                       atom(4, "CH", 'B', 4) + "END\n");
    const Table input{{"structure", Value(fs::absolute(pdb).generic_string())}};
    const std::string where = "model.pdb has 3 N3-protonated cytidine(s) CH (B:1-2, B:4)";
    EXPECT_TRUE(anyContains(messages(step("amber-build", {}, input), "error"),
                            where + ": AmberTools' RNA libraries (OL3 and the others) have no CH unit, so tleap cannot "
                                    "build them: list a library with a CH unit under Force field (or map CH onto one "
                                    "of your units with addPdbResMap under 'Leap commands before loadpdb')"));
    const fs::path lib = tmp.path() / "ch.lib";
    mdbridge::test::writeFile(lib, "!!index array str\n \"CH\"\n!entry.CH.unit.atoms table  str name\n");
    wf::Plan own = step("amber-build", Table{{"extra_libs", Value(fs::absolute(lib).generic_string())}}, input);
    EXPECT_TRUE(anyContains(messages(own, "info"), where + ": built from the CH unit of your own files"));
    EXPECT_FALSE(anyContains(messages(own, "error"), "N3-protonated"));
    wf::Plan mapped = step("amber-build", Table{{"leap_before_load", Value("addPdbResMap { { \"CH\" \"CP\" } }")}}, input);
    EXPECT_TRUE(anyContains(messages(mapped, "info"), where + ": built from the CH unit of your own files"));
    wf::Plan unread = step("amber-build", Table{{"extra_libs", Value("/tmp/missing/ch.lib")}}, input);
    EXPECT_TRUE(anyContains(messages(unread, "warning"), where + ": AmberTools' RNA libraries (OL3 and the others) "
                                                                 "have no CH unit; cannot check /tmp/missing/ch.lib"));
    EXPECT_FALSE(anyContains(messages(step("amber-build", {}, kStructure)), "N3-protonated"));

    // a planned Hoogsteen helix: the structure builder's port data counts its CH (D only)
    const auto planned = [](const std::string& sequence, const std::string& chirality, const std::string& pairing) {
        auto w = workflowOf({nodeOf("s", "structure-builder", 1,
                                    Table{{"sequence", Value(sequence)}, {"pairing", Value(pairing)},
                                          {"chirality", Value(chirality)}},
                                    {}),
                             nodeOf("x", "amber-build", 2, {}, {})});
        mdbridge::core::PlanEdge e;
        e.source = "s";
        e.output = "pdb";
        e.target = "x";
        e.input = "structure";
        w.edges.push_back(e);
        return planOf(std::move(w));
    };
    wf::Plan hoogsteen = planned("GAGG", "D", "hoogsteen");
    EXPECT_EQ(*Value(wf::findPort(hoogsteen.at("s").outputs, "pdb")->data).find("protonated_c"), Value(3));
    EXPECT_TRUE(anyContains(messages(hoogsteen, "error"), "the structure from the earlier step has 3 N3-protonated "
                                                          "cytidine(s) CH (the C+ of G·C+ Hoogsteen pairs): AmberTools'"));
    EXPECT_EQ(hoogsteen.stepResources("s"), (std::vector<std::string>{"arnott-arna", "pdb-4jrd", "pdb-triplexes"}));
    wf::Plan mirror = planned("GAGG", "L", "hoogsteen");
    EXPECT_EQ(Value(wf::findPort(mirror.at("s").outputs, "pdb")->data).find("protonated_c"), nullptr);
    EXPECT_FALSE(anyContains(messages(mirror), "N3-protonated"));
    wf::Plan wc = planned("GAGG", "D", "wc");
    EXPECT_EQ(Value(wf::findPort(wc.at("s").outputs, "pdb")->data).find("protonated_c"), nullptr);
    EXPECT_EQ(wc.stepResources("s"), (std::vector<std::string>{"arnott-arna", "arna-crystal"}));  // CH-26
}

// AM-06 (MDATK 0.1.3 tests/test_nbfix19.py): docs/NBFIX19.md records where the NBfix19 pair values come from
// (Mlynsky et al., JCTC 2026). Its table, the ParmEd lines the Amber build writes (with the CP library's OP /
// OR) and the citations say the same.
TEST(AmberTables, Nbfix19IsTheDocumentedSource) {
    std::ifstream in(fs::path(MDBRIDGE_SOURCE_DIR) / "docs" / "NBFIX19.md", std::ios::binary);
    ASSERT_TRUE(in) << "docs/NBFIX19.md";
    std::stringstream buffer;
    buffer << in.rdbuf();
    const std::string doc = buffer.str();
    // | `H` – `NB`, `NC` | ... | 2.1 | 0.63 | ... (type, partner types joined by ',', Rmin, epsilon)
    std::map<std::pair<std::string, std::string>, std::pair<std::string, std::string>> documented;
    const std::regex row("\\| `(\\w+)` \xE2\x80\x93 `(\\w+)`(?:, `(\\w+)`)?[^|]*\\|[^|]*\\| ([\\d.]+) \\| ([\\d.]+) \\|");
    std::istringstream lines(doc);
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();  // a checkout with CR LF
        std::smatch m;
        if (std::regex_search(line, m, row) && m.position(0) == 0) {
            const std::string partners = m[3].matched ? m[2].str() + "," + m[3].str() : m[2].str();
            documented[{m[1].str(), partners}] = {m[4].str(), m[5].str()};
        }
    }
    ASSERT_EQ(documented.size(), 3U);
    EXPECT_EQ(documented.at({"H", "NB,NC"}), std::make_pair(std::string("2.1"), std::string("0.63")));
    EXPECT_EQ(documented.at({"HO", "OR"}), std::make_pair(std::string("3.03"), std::string("0.01")));
    EXPECT_EQ(documented.at({"HO", "OP"}), std::make_pair(std::string("2.73"), std::string("0.01")));

    // the written lines, with the CP library's names of the phosphate oxygens (O2 -> OP, OS -> OR)
    std::map<std::pair<std::string, std::string>, std::pair<std::string, std::string>> written;
    std::string header;
    bool addLjType = false;
    const std::regex pair("changeLJPair @%(\\S+) @%(\\S+) (\\S+) (\\S+)");
    for (const std::string_view l : wf::tables::nbfix19Lines()) {
        const std::string text(l);
        std::smatch m;
        if (std::regex_match(text, m, pair)) {
            const std::string b = m[2].str() == "O2" ? "OP" : m[2].str() == "OS" ? "OR" : m[2].str();
            // the documented order: hydrogen type first
            const bool hFirst = m[1].str() == "H" || m[1].str() == "HO";
            written[hFirst ? std::make_pair(m[1].str(), b) : std::make_pair(b, m[1].str())] = {m[3].str(), m[4].str()};
        } else if (text == "addLJType @%NB,NC") {
            addLjType = true;
        } else {
            header += text + "\n";
        }
    }
    EXPECT_TRUE(addLjType);
    EXPECT_EQ(written, documented);
    // the comment names the paper of the values, and the document its source and the 2019 paper
    EXPECT_NE(header.find("JCTC 2026, 22,"), std::string::npos) << header;
    EXPECT_NE(header.find("doi:10.1021/acs.jctc.6c00924"), std::string::npos) << header;
    for (const char* text : {"10.1021/acs.jctc.6c00924", "CC-BY 4.0", "10.1021/acs.jctc.8b00955", "parmed_NBfix19.in",
                             "R = 2.1 \xC3\x85 and \xCE\xB5 = 0.63 kcal/mol", "R = 3.03 \xC3\x85", "R = 2.73 \xC3\x85",
                             "0.01 kcal/mol"}) {
        EXPECT_NE(doc.find(text), std::string::npos) << text;
    }
    // the paper the values come from is cited first
    namespace cit = mdbridge::core::citations;
    const cit::Resource* resource = cit::findResource("nbfix19");
    ASSERT_NE(resource, nullptr);
    ASSERT_EQ(resource->keys.size(), 2U);
    EXPECT_EQ(resource->keys[0], "mlynsky2026");
    EXPECT_EQ(resource->keys[1], "kuhrova2019");
    EXPECT_NE(resource->note.find("docs/NBFIX19.md"), std::string_view::npos);
    const cit::Reference* paper = cit::findReference("mlynsky2026");
    ASSERT_NE(paper, nullptr);
    EXPECT_EQ(paper->doi, "10.1021/acs.jctc.6c00924");
    EXPECT_NE(paper->text.find("2026, 22, 9154-9166"), std::string_view::npos);
}

}  // namespace
