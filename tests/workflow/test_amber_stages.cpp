// The Amber MD stage model of milestone 9 B1 (MDATK 0.0.13's, as MDATK 0.1.4.1 has it; docs/DIFFERENCES.md
// WG-42 ... WG-47): the counterparts of MDATK 0.1.4.1's tests/test_amber_stages.py (named after them), of
// test_workflows.py's tests of the separate script's conda lines and of the scripts the runner starts
// (MDATK_LOCAL). The generated texts of the recorded plans are compared byte for byte in test_plan_cases.cpp
// (tests/data/workflow, the cases named "b1:"); these tests check the behaviour the texts stand for: which stage
// runs where, the outputs, the planner's checks, and the scripts run with stand-in pmemd and cpptraj programs
// (POSIX only: on Windows the scripts are written, not run, D12 of milestone 7). cpptraj is not installed, so a
// dry trajectory's frames are checked by the cpptraj input the script feeds (its trajin lines).

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "../core/test_support.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/process.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/plan.hpp"
#include "mdbridge/workflow/runner.hpp"

namespace {

namespace fs = std::filesystem;
namespace wf = mdbridge::workflow;
namespace lua = mdbridge::workflow::lua;
namespace core = mdbridge::core;
using core::Array;
using core::Table;
using core::Value;
using mdbridge::test::readFile;
using mdbridge::test::TempDir;
using mdbridge::test::writeFile;

constexpr const char* kStamp = "20261015-1432";

const wf::Generators& bundled() {
    static const wf::Generators registry = [] {
        wf::Generators out;
        lua::registerBuiltInSteps(out);
        return out;
    }();
    return registry;
}

std::string name(std::string_view tag, std::string_view ext, int step = 1) {
    return "apt1_" + std::string(step < 10 ? "0" : "") + std::to_string(step) + "_" + std::string(tag) + "_" + kStamp +
           "." + std::string(ext);
}

bool contains(const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; }

std::size_t count(const std::string& text, std::string_view part) {
    std::size_t n = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) {
        ++n;
    }
    return n;
}

void set(Table& t, const std::string& key, Value value) {
    for (auto& [k, v] : t) {
        if (k == key) {
            v = std::move(value);
            return;
        }
    }
    t.emplace_back(key, std::move(value));
}

// md(name, **kw): an MD stage of 1000 steps with a frame every 500
Table md(const std::string& stage, const Table& more = {}) {
    Table t{{"name", Value(stage)}, {"kind", Value("md")}, {"nstlim", Value(1000)}, {"ntwx", Value(500)}};
    for (const auto& [k, v] : more) {
        set(t, k, v);
    }
    return t;
}

Table minimisation(const std::string& stage, const Table& more = {}) {
    Table t{{"name", Value(stage)}, {"kind", Value("min")}};
    for (const auto& [k, v] : more) {
        set(t, k, v);
    }
    return t;
}

Table ramp(const std::string& stage, double tempi, double temp0, const Table& more = {}) {
    Table t = md(stage, {{"tempi", Value(tempi)}, {"temp0", Value(temp0)}, {"ramp", Value(true)}, {"ramp_steps", Value(1000)}});
    for (const auto& [k, v] : more) {
        set(t, k, v);
    }
    return t;
}

// The request's annealing cycle: heat 300 -> 340 K, hold, cool 340 -> 300 K, relax at 300 K; `per` adds options
Array anneal(const std::map<std::string, Table>& per = {}) {
    std::vector<Table> stages{ramp("heat1", 300.0, 340.0, {{"dt", Value(0.003)}}),
                              md("hold1", {{"tempi", Value(340.0)}, {"temp0", Value(340.0)}, {"dt", Value(0.003)}}),
                              ramp("cool1", 340.0, 300.0, {{"dt", Value(0.003)}}),
                              md("relax1", {{"temp0", Value(300.0)}, {"dt", Value(0.004)}})};
    Array out;
    for (Table& st : stages) {
        if (const auto it = per.find(st.front().second.stringOr()); it != per.end()) {
            for (const auto& [k, v] : it->second) {
                set(st, k, v);
            }
        }
        out.emplace_back(std::move(st));
    }
    return out;
}

Array stagesOf(std::initializer_list<Table> stages) {
    Array out;
    for (const Table& t : stages) {
        out.emplace_back(t);
    }
    return out;
}

core::PlanNode node(std::string id, std::string tool, std::int64_t step, Table settings, Table files = {}) {
    core::PlanNode n;
    n.id = std::move(id);
    n.tool = std::move(tool);
    n.step = step;
    n.settings = std::move(settings);
    n.files = std::move(files);
    return n;
}

core::PlanEdge edge(std::string source, std::string output, std::string target, std::string input) {
    core::PlanEdge e;
    e.source = std::move(source);
    e.output = std::move(output);
    e.target = std::move(target);
    e.input = std::move(input);
    return e;
}

wf::Plan planOf(std::vector<core::PlanNode> nodes, std::vector<core::PlanEdge> edges = {},
                const std::string& root = "/tmp/mdbridge-amber-stages") {
    core::WorkflowParams w;
    w.project_name = "apt1";
    w.stamp = kStamp;
    w.nodes = std::move(nodes);
    w.edges = std::move(edges);
    wf::PlanOptions options;
    options.root = root;
    options.generators = &bundled();
    return wf::Plan(std::move(w), options);
}

// md_step: an amber-md step "md" on hand-picked inputs (engine pmemd, no dry PDB, input velocities)
Table mdSettings(Array stages, const Table& more = {}) {
    Table s{{"engine", Value("pmemd")}, {"stages", Value(std::move(stages))}, {"dry_pdb", Value(false)},
            {"input_velocities", Value(true)}};
    for (const auto& [k, v] : more) {
        set(s, k, v);
    }
    return s;
}

const Table kFiles{{"topology", Value("/data/sys.parm7")}, {"coordinates", Value("/data/sys.rst7")}};

wf::Plan mdStep(Array stages, const Table& more = {}) {
    return planOf({node("md", "amber-md", 1, mdSettings(std::move(stages), more), kFiles)});
}

struct Scripts {
    std::string main;
    std::optional<std::string> separate;
};

Scripts scripts(wf::Plan& plan, const std::string& id = "md", int step = 1) {
    Scripts out;
    for (const wf::GeneratedFile& f : plan.files(id)) {
        if (f.name == name("amber-md", "sh", step)) {
            out.main = f.content;
        } else if (f.name == name("amber-prod", "sh", step)) {
            out.separate = f.content;
        }
    }
    return out;
}

std::vector<std::string> messages(const wf::Plan& plan, std::string_view level = {}, const std::string& id = "md") {
    std::vector<std::string> out;
    for (const wf::Issue& i : plan.at(id).issues) {
        if (level.empty() || i.level == level) {
            out.push_back(i.message);
        }
    }
    return out;
}

std::vector<wf::Issue> issuesWith(const wf::Plan& plan, std::string_view part, std::string_view level = "error") {
    std::vector<wf::Issue> out;
    for (const wf::Issue& i : plan.at("md").issues) {
        if (i.level == level && contains(i.message, part)) {
            out.push_back(i);
        }
    }
    return out;
}

bool anyContains(const std::vector<std::string>& texts, std::string_view part) {
    return std::any_of(texts.begin(), texts.end(), [&](const std::string& t) { return contains(t, part); });
}

bool has(const std::vector<std::string>& texts, const std::string& text) {
    return std::find(texts.begin(), texts.end(), text) != texts.end();
}

// the lines of a script that run pmemd
std::vector<std::string> pmemdLines(const std::string& text) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        end = end == std::string::npos ? text.size() : end;
        std::string line = text.substr(start, end - start);
        const std::size_t first = line.find_first_not_of(' ');
        if (first != std::string::npos && (line.compare(first, 9, "$PMEMD -O") == 0 || line.compare(first, 8, "pmemd -O") == 0)) {
            out.push_back(line.substr(first));
        }
        start = end + 1;
    }
    return out;
}

// the -o file of each pmemd line
std::vector<std::string> outputsOf(const std::vector<std::string>& lines) {
    std::vector<std::string> out;
    for (const std::string& line : lines) {
        const std::size_t at = line.find(" -o ") + 4;
        out.push_back(line.substr(at, line.find(' ', at) - at));
    }
    return out;
}

std::vector<std::string> portNames(const wf::Plan& plan, const std::string& id = "md") {
    std::vector<std::string> out;
    for (const core::Port& p : plan.at(id).outputPorts) {
        out.push_back(p.name);
    }
    return out;
}

std::vector<std::string> outputNames(const wf::Plan& plan, const std::string& id = "md") {
    std::vector<std::string> out;
    for (const auto& [port, value] : plan.at(id).outputs) {
        out.push_back(port);
    }
    return out;
}

const wf::PortValue* output(const wf::Plan& plan, std::string_view port, const std::string& id = "md") {
    return wf::findPort(plan.at(id).outputs, port);
}

// the stage names of a port value's data `stages`
std::vector<std::string> stagesOfPort(const wf::Plan& plan, std::string_view port) {
    std::vector<std::string> out;
    const wf::PortValue* v = output(plan, port);
    if (v == nullptr) {
        ADD_FAILURE() << "no output " << port;
        return out;
    }
    for (const auto& [k, value] : v->data) {
        if (k == "stages") {
            for (const Value& s : *value.get<Array>()) {
                out.push_back(s.stringOr());
            }
        }
    }
    return out;
}

std::vector<std::string> list(std::initializer_list<const char*> items) {
    return std::vector<std::string>(items.begin(), items.end());
}

// ---- the request's acceptance criteria (scripts without running them) ---------------------------------

TEST(AmberStages, Criterion2AllStagesSeparate) {  // test_criterion_2_all_stages_separate
    std::map<std::string, Table> every;
    for (const char* n : {"heat1", "hold1", "cool1", "relax1"}) {
        every[n] = {{"separate", Value("yes")}};
    }
    wf::Plan plan = mdStep(anneal(every), {{"separate_production", Value(false)}});
    const Scripts s = scripts(plan);
    ASSERT_TRUE(s.separate);
    EXPECT_EQ(pmemdLines(s.main).size(), 0u);
    EXPECT_EQ(outputsOf(pmemdLines(*s.separate)),
              (std::vector<std::string>{name("heat1", "out"), name("hold1", "out"), name("cool1", "out"), name("relax1", "out")}));
    EXPECT_TRUE(contains(s.main, "WAITING: the separately run stages have not finished") && contains(s.main, "exit 75"));
    EXPECT_TRUE(contains(*s.separate, "#!/bin/bash\n# Amber MD stages run separately\n"));
    // with 'Production stage' on all four (and the step's separate script) the split is the same
    std::map<std::string, Table> production;
    for (const char* n : {"heat1", "hold1", "cool1", "relax1"}) {
        production[n] = {{"production", Value(true)}};
    }
    wf::Plan plan2 = mdStep(anneal(production));
    const Scripts s2 = scripts(plan2);
    ASSERT_TRUE(s2.separate);
    EXPECT_EQ(pmemdLines(*s2.separate), pmemdLines(*s.separate));
    EXPECT_TRUE(pmemdLines(s2.main).empty());
    EXPECT_TRUE(contains(*s2.separate, "#!/bin/bash\n# Amber production\n"));  // as before
}

// test_criterion_3_dry_traj_without_stage_options_writes_the_scripts_of_0_0_12: MDATK pins 0.0.12's scripts by
// hash; here the stage options at their defaults, given or not, write the same scripts, and the dry production
// trajectory keeps its 0.0.12 lines (no .part, at the end of the separate script)
TEST(AmberStages, Criterion3DryTrajWithoutStageOptionsWritesTheScriptsOf0012) {
    for (const bool separate : {true, false}) {
        std::map<bool, Scripts> got;
        for (const bool explicitDefaults : {false, true}) {
            Table defaults;
            if (explicitDefaults) {
                defaults = {{"separate", Value("auto")}, {"export", Value("auto")}, {"dry", Value("")}, {"dry_pdb", Value(false)}};
            }
            Table prod = md("prod", defaults);
            set(prod, "production", Value(true));
            set(prod, "segments", Value(2));
            wf::Plan plan = planOf({node("md", "amber-md", 1,
                                         Table{{"engine", Value("pmemd")}, {"stages", Value(stagesOf({md("eq", defaults), prod}))},
                                               {"dry_traj", Value(true)}, {"dry_pdb", Value(true)},
                                               {"separate_production", Value(separate)}},
                                         kFiles)});
            got[explicitDefaults] = scripts(plan);
        }
        EXPECT_EQ(got[false].main, got[true].main);
        EXPECT_EQ(got[false].separate, got[true].separate);
        const std::string& last = separate ? *got[false].separate : got[false].main;
        EXPECT_FALSE(contains(got[false].main + got[false].separate.value_or(""), ".part"));
        EXPECT_TRUE(contains(last, "trajout " + name("dry-prod", "nc") + " netcdf\nrun\nEOF\n"));
    }
}

TEST(AmberStages, Criterion5ADryLabelWithoutTrajectoryFramesIsAnError) {  // test_criterion_5_...
    wf::Plan plan = mdStep(anneal({{"relax1", {{"dry", Value("relax1")}, {"ntwx", Value(0)}}}}));
    EXPECT_TRUE(anyContains(messages(plan, "error"), "the dry label 'relax1' needs a trajectory"));
    EXPECT_FALSE(plan.at("md").ok());
    // a stage's dry PDB is made from its restart: no frames needed
    wf::Plan plan2 = mdStep(anneal({{"relax1", {{"dry_pdb", Value(true)}, {"ntwx", Value(0)}}}}));
    EXPECT_TRUE(plan2.at("md").ok());
    EXPECT_NE(output(plan2, "dry_pdb_relax1"), nullptr);
}

// ---- precedence: 'Production stage' and its Auto settings, the step's options ---------------------------------

TEST(AmberStages, SeparateFollowsProductionUnlessSet) {  // test_separate_follows_production_unless_set
    const Table eq = md("eq");
    const Table prod = md("prod", {{"production", Value(true)}});
    // Auto: production stages, with the step's 'Separate production script'
    {
        wf::Plan plan = mdStep(stagesOf({eq, prod}));
        const Scripts s = scripts(plan);
        ASSERT_TRUE(s.separate);
        EXPECT_EQ(outputsOf(pmemdLines(*s.separate)), std::vector<std::string>{name("prod", "out")});
    }
    {
        wf::Plan plan = mdStep(stagesOf({eq, prod}), {{"separate_production", Value(false)}});
        EXPECT_FALSE(scripts(plan).separate);
    }
    // Yes: also without that option and for a stage that is no production stage; No: in the main script
    {
        Table yes = eq;
        set(yes, "separate", Value("yes"));
        wf::Plan plan = mdStep(stagesOf({yes, prod}), {{"separate_production", Value(false)}});
        const Scripts s = scripts(plan);
        ASSERT_TRUE(s.separate);
        EXPECT_EQ(outputsOf(pmemdLines(*s.separate)), std::vector<std::string>{name("eq", "out")});
    }
    {
        Table no = prod;
        set(no, "separate", Value("no"));
        wf::Plan plan = mdStep(stagesOf({eq, no}));
        const Scripts s = scripts(plan);
        EXPECT_FALSE(s.separate);
        EXPECT_EQ(pmemdLines(s.main).size(), 2u);
        EXPECT_TRUE(anyContains(messages(plan, "info"), "every production stage runs in the main script"));
    }
    // minimisation stages have no such option (it is greyed out): theirs is ignored
    {
        wf::Plan plan = mdStep(stagesOf({minimisation("min", {{"separate", Value("yes")}}), eq}),
                               {{"separate_production", Value(false)}});
        EXPECT_FALSE(scripts(plan).separate);
    }
}

TEST(AmberStages, ExportFollowsProductionUnlessSet) {  // test_export_follows_production_unless_set
    const Table eq = md("eq");
    const Table prod = md("prod", {{"production", Value(true)}});
    auto with = [](Table t, const char* key, Value v) {
        set(t, key, std::move(v));
        return t;
    };
    {
        wf::Plan plan = mdStep(stagesOf({eq, prod}));
        EXPECT_EQ(output(plan, "trajectory")->paths, std::vector<std::string>{"01_amber-md/" + name("prod", "nc")});
        EXPECT_EQ(stagesOfPort(plan, "trajectory"), list({"prod"}));
    }
    {
        wf::Plan plan = mdStep(stagesOf({with(eq, "export", Value("yes")), prod}));
        EXPECT_EQ(stagesOfPort(plan, "trajectory"), list({"eq", "prod"}));
    }
    // without a production stage, Auto everywhere: the last MD stage with a trajectory goes out, as before
    {
        wf::Plan plan = mdStep(stagesOf({eq, md("prod")}));
        EXPECT_EQ(stagesOfPort(plan, "trajectory"), list({"prod"}));
    }
    // No on the production stage: no other stage goes out in its place
    for (const Array& stages : {stagesOf({eq, with(prod, "export", Value("no"))}),
                                stagesOf({with(eq, "export", Value("no")), with(prod, "export", Value("no"))})}) {
        wf::Plan plan = mdStep(stages);
        EXPECT_EQ(output(plan, "trajectory"), nullptr);
        EXPECT_FALSE(has(portNames(plan), "trajectory"));
    }
    // the annealing cycle: the relaxation says No, so the cooling ramp before it does not go out instead
    {
        wf::Plan plan = mdStep(anneal({{"relax1", {{"export", Value("no")}}}}));
        EXPECT_EQ(output(plan, "trajectory"), nullptr);
        EXPECT_TRUE(plan.at("md").ok());
    }
    // the trajectory goes out from its script's stage, wherever that runs
    {
        wf::Plan plan = mdStep(stagesOf({eq, with(prod, "separate", Value("no"))}));
        EXPECT_EQ(stagesOfPort(plan, "trajectory"), list({"prod"}));
    }
    // Yes without frames: an error, and no other stage takes its place
    {
        Table eq0 = with(with(eq, "export", Value("yes")), "ntwx", Value(0));
        wf::Plan plan = mdStep(stagesOf({eq0, md("prod")}));
        EXPECT_EQ(output(plan, "trajectory"), nullptr);
        EXPECT_FALSE(plan.at("md").ok());
        EXPECT_TRUE(has(messages(plan, "error"),
                        "stage eq: its trajectory is to be passed on ('Pass the trajectory on': Yes), but it writes none "
                        "(ntwx=0): set ntwx above 0, or 'Pass the trajectory on' to No"));
    }
    // Auto everywhere, the last MD stages without frames: an earlier stage goes out, and is named
    {
        wf::Plan plan = mdStep(anneal({{"relax1", {{"ntwx", Value(0)}}}}));
        EXPECT_EQ(stagesOfPort(plan, "trajectory"), list({"cool1"}));
        EXPECT_TRUE(plan.at("md").ok());
        EXPECT_TRUE(has(messages(plan, "warning"),
                        "stage relax1 writes no trajectory frames (ntwx=0), so the 'Trajectory' output carries stage cool1 "
                        "instead: set ntwx above 0, or say with 'Pass the trajectory on' which stage goes out (No on every "
                        "stage: none)"));
    }
    {
        wf::Plan plan = mdStep(anneal({{"cool1", {{"ntwx", Value(0)}}}, {"relax1", {{"ntwx", Value(0)}}}}));
        EXPECT_EQ(stagesOfPort(plan, "trajectory"), list({"hold1"}));
        EXPECT_TRUE(anyContains(messages(plan, "warning"), "stages cool1, relax1 write no trajectory frames (ntwx=0), so the "
                                                           "'Trajectory' output carries stage hold1 instead"));
    }
    // ... but not when the stage that goes out is the last MD stage
    for (const Array& stages : {stagesOf({eq, md("prod")}), stagesOf({eq, md("prod"), minimisation("min")}), anneal()}) {
        wf::Plan plan = mdStep(stages);
        EXPECT_FALSE(anyContains(messages(plan), "no trajectory frames"));
    }
    // a production stage on Auto without frames: warned, naming what goes out instead
    {
        wf::Plan plan = mdStep(anneal({{"relax1", {{"production", Value(true)}, {"ntwx", Value(0)}}}}));
        EXPECT_EQ(stagesOfPort(plan, "trajectory"), list({"cool1"}));
        EXPECT_TRUE(has(messages(plan, "warning"), "stage relax1: production stage without trajectory output (ntwx=0): the "
                                                   "'Trajectory' output carries stage cool1 instead"));
    }
    {
        wf::Plan plan = mdStep(anneal({{"cool1", {{"export", Value("no")}}}, {"relax1", {{"production", Value(true)}, {"ntwx", Value(0)}}}}));
        EXPECT_EQ(output(plan, "trajectory"), nullptr);
        EXPECT_TRUE(has(messages(plan, "warning"),
                        "stage relax1: production stage without trajectory output (ntwx=0): the step passes no trajectory on"));
    }
    {
        wf::Plan plan = mdStep(stagesOf({with(with(eq, "production", Value(true)), "ntwx", Value(0)), prod}));
        EXPECT_EQ(stagesOfPort(plan, "trajectory"), list({"prod"}));
        EXPECT_TRUE(has(messages(plan, "warning"), "stage eq: production stage without trajectory output (ntwx=0)"));
    }
}

std::vector<wf::Issue> betweenErrors(const wf::Plan& plan, const std::string& id = "md") {
    std::vector<wf::Issue> out;
    for (const wf::Issue& i : plan.at(id).issues) {
        if (i.level == "error" && contains(i.message, "between")) {
            out.push_back(i);
        }
    }
    return out;
}

TEST(AmberStages, AMainStageBetweenSeparatelyRunStagesIsAnError) {  // test_a_main_stage_between_..._is_an_error
    const Table yes{{"separate", Value("yes")}};
    {
        wf::Plan plan = mdStep(stagesOf({md("eq"), md("p1", yes), md("cool"), md("p2", yes)}), {{"separate_production", Value(false)}});
        const std::vector<wf::Issue> errors = betweenErrors(plan);
        ASSERT_EQ(errors.size(), 1u);
        EXPECT_FALSE(plan.at("md").ok());
        EXPECT_EQ(errors[0].keys, list({"stages.2.separate"}));
        EXPECT_EQ(errors[0].message.rfind("stage cool runs in the main script between stages of the separate script: stage p2 "
                                          "would start from a restart that the main script writes only once the separate "
                                          "script has finished",
                                          0),
                  0u);
        EXPECT_TRUE(contains(errors[0].message, "set 'Run in the separate script' to Yes for it, or move it"));
    }
    // 'Production stage' on two stages that are not next to each other: the same
    {
        const Table p{{"production", Value(true)}};
        wf::Plan plan = mdStep(stagesOf({md("eq"), md("p1", p), md("cool"), md("hold"), md("p2", p)}));
        const std::vector<wf::Issue> errors = betweenErrors(plan);
        ASSERT_EQ(errors.size(), 1u);
        EXPECT_EQ(errors[0].message.rfind("stages cool, hold run in the main script", 0), 0u);
        EXPECT_EQ(errors[0].keys, list({"stages.2.separate", "stages.3.separate"}));
    }
    // a minimisation always runs in the main script: it can only move
    {
        wf::Plan plan = mdStep(stagesOf({md("eq"), md("p1", yes), minimisation("min"), md("p2", yes)}),
                               {{"separate_production", Value(false)}});
        const std::vector<wf::Issue> errors = betweenErrors(plan);
        ASSERT_EQ(errors.size(), 1u);
        EXPECT_TRUE(contains(errors[0].message,
                             "move it before or after the separately run stages (a minimisation always runs in the main script)"));
        EXPECT_EQ(errors[0].keys, list({"stages.2.kind"}));
    }
    // stages before and after the separately run ones are fine
    {
        wf::Plan plan = mdStep(stagesOf({md("eq"), md("p1", yes), md("p2", yes), md("cool")}), {{"separate_production", Value(false)}});
        EXPECT_TRUE(plan.at("md").ok());
        EXPECT_TRUE(betweenErrors(plan).empty());
    }
}

TEST(AmberStages, GromacsAStageBetweenProductionStagesIsAnError) {  // test_gromacs_a_stage_between_production_...
    const Value defaults(core::stepType("gromacs").normalise(Table{}, nullptr, [](const std::string&) {}));
    const Array base = *defaults.find("stages")->get<Array>();  // em, nvt, npt, md (production)
    const Table gfiles{{"topology", Value("/data/sys.top")}, {"coordinates", Value("/data/sys.gro")}};
    {
        wf::Plan plan = planOf({node("g", "gromacs", 2, Table{{"convert", Value("none")}, {"stages", Value(base)}}, gfiles)});
        EXPECT_TRUE(betweenErrors(plan, "g").empty());
    }
    Array more = base;
    Table mid = *base[2].get<Table>();
    set(mid, "name", Value("mid"));
    Table md2 = *base[3].get<Table>();
    set(md2, "name", Value("md2"));
    more.emplace_back(mid);
    more.emplace_back(md2);
    wf::Plan plan = planOf({node("g", "gromacs", 2, Table{{"convert", Value("none")}, {"stages", Value(more)}}, gfiles)});
    const std::vector<wf::Issue> errors = betweenErrors(plan, "g");
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(errors[0].message.rfind("stage mid runs in the main script between production stages: stage md2 would start "
                                      "from a structure",
                                      0),
              0u);
    EXPECT_EQ(errors[0].keys, list({"stages.4.production"}));
}

TEST(AmberStages, DryLabelsAndTheDryProductionTrajectory) {  // test_dry_labels_and_the_dry_production_trajectory
    const Table a = md("a", {{"production", Value(true)}});
    const Table b = md("b", {{"production", Value(true)}});
    Table bLabelled = b;
    set(bLabelled, "dry", Value("b"));
    // the step's dry_traj: the production stages without a label of their own
    {
        wf::Plan plan = mdStep(stagesOf({md("eq"), a, bLabelled}), {{"dry_traj", Value(true)}});
        EXPECT_EQ(stagesOfPort(plan, "dry_trajectory"), list({"a"}));
        EXPECT_EQ(output(plan, "dry_b")->paths, std::vector<std::string>{"01_amber-md/" + name("dry-b", "nc")});
        const Scripts s = scripts(plan);
        const std::string block = s.separate->substr(s.separate->find("# Dry, imaged copy of the production"));
        EXPECT_EQ(count(block, "trajin "), 1u);
        EXPECT_TRUE(contains(block, "trajin " + name("a", "nc") + "\n"));
    }
    // 'prod' joins that file (in stage order), also from a stage that is no production stage
    {
        wf::Plan plan = mdStep(stagesOf({md("eq", {{"dry", Value("prod")}}), a, b}), {{"dry_traj", Value(true)}});
        EXPECT_EQ(stagesOfPort(plan, "dry_trajectory"), list({"eq", "a", "b"}));
    }
    // ... and makes it without the step option
    {
        wf::Plan plan = mdStep(stagesOf({md("eq", {{"dry", Value("prod")}}), a, b}));
        EXPECT_EQ(stagesOfPort(plan, "dry_trajectory"), list({"eq"}));
    }
    // without production stages dry_traj has nothing to dry: no dry trajectory output
    {
        wf::Plan plan = mdStep(stagesOf({md("eq"), md("eq2")}), {{"dry_traj", Value(true)}});
        EXPECT_EQ(output(plan, "dry_trajectory"), nullptr);
        EXPECT_EQ(output(plan, "dry_topology"), nullptr);
    }
    // labels are shared by name, in stage order; a stage's dry PDB is independent of the step's
    {
        wf::Plan plan = mdStep(anneal({{"heat1", {{"dry", Value("hot")}, {"dry_pdb", Value(true)}}},
                                       {"hold1", {{"dry", Value("hot")}}},
                                       {"relax1", {{"dry", Value("relax1")}}}}));
        EXPECT_EQ(stagesOfPort(plan, "dry_hot"), list({"heat1", "hold1"}));
        EXPECT_EQ(stagesOfPort(plan, "dry_relax1"), list({"relax1"}));
        const wf::PortValue* hot = output(plan, "dry_hot");
        ASSERT_NE(hot, nullptr);
        EXPECT_EQ(hot->data.back().first, "label");
        EXPECT_EQ(hot->data.back().second, Value("hot"));
        EXPECT_EQ(output(plan, "dry_pdb_heat1")->paths, std::vector<std::string>{"01_amber-md/" + name("dry-heat1", "pdb")});
        EXPECT_EQ(output(plan, "dry_pdb"), nullptr);  // the step's own dry PDB is off here
        EXPECT_TRUE(has(plan.at("md").generator->resources(plan.at("md").settings), "cpptraj"));
    }
}

TEST(AmberStages, DryLabelChecks) {  // test_dry_label_checks
    const auto errors = [](const std::map<std::string, Table>& per) { return messages(mdStep(anneal(per)), "error"); };
    EXPECT_TRUE(anyContains(errors({{"relax1", {{"dry", Value("relax 1")}}}}), "may hold only letters, digits"));
    for (const char* reserved : {"pdb", "topology", "trajectory", "pdb_relax1"}) {
        EXPECT_TRUE(anyContains(errors({{"relax1", {{"dry", Value(reserved)}}}}),
                                "the dry label '" + std::string(reserved) + "' is reserved"))
            << reserved;
    }
    const std::vector<std::string> clash = errors({{"heat1", {{"dry", Value("hot_1")}}}, {"relax1", {{"dry", Value("hot-1")}}}});
    EXPECT_TRUE(std::any_of(clash.begin(), clash.end(), [](const std::string& m) {
        return contains(m, "would write the same file") && contains(m, "dry-hot-1");
    }));
    {
        wf::Plan plan = mdStep(stagesOf({md("a", {{"production", Value(true)}}), md("b", {{"dry", Value("prod_")}})}),
                               {{"dry_traj", Value(true)}});
        EXPECT_TRUE(anyContains(messages(plan, "error"), "'prod', 'prod_' would write the same file"));
    }
    EXPECT_TRUE(errors({{"relax1", {{"dry", Value("relax_1")}}}}).empty());
    EXPECT_TRUE(errors({{"relax1", {{"dry", Value(" relax1 ")}}}}).empty());
    // minimisation stages have no dry label (the option is greyed out): ignored
    {
        wf::Plan plan = mdStep(stagesOf({minimisation("min", {{"dry", Value("x y")}, {"ntwx", Value(0)}}), md("eq")}));
        EXPECT_TRUE(plan.at("md").ok());
        for (const std::string& port : outputNames(plan)) {
            EXPECT_TRUE(port.rfind("dry_", 0) != 0 || port == "dry_pdb") << port;
        }
    }
    // a label that reads as true / false (dry = "false" in a project file) is no name
    EXPECT_TRUE(anyContains(errors({{"relax1", {{"dry", Value("False")}}}}), "the dry label 'False' reads as a true/false value"));
}

TEST(AmberStages, ADryCopyNeverTakesTheNameOfAStagesTrajectory) {  // test_a_dry_copy_never_takes_the_name_...
    const auto errors = [](const Array& stages, const Table& more = {}) {
        std::vector<std::string> out;
        for (const std::string& m : messages(mdStep(stages, more), "error")) {
            if (contains(m, "the trajectory of stage")) {
                out.push_back(m);
            }
        }
        return out;
    };
    EXPECT_EQ(errors(stagesOf({md("dry-relax", {{"dry", Value("relax")}})})),
              std::vector<std::string>{"the dry label 'relax' would write " + name("dry-relax", "nc") +
                                       ", the trajectory of stage dry-relax: rename one of them"});
    EXPECT_EQ(errors(stagesOf({md("relax", {{"dry", Value("relax")}}), md("dry-relax")})).size(), 1u);
    EXPECT_EQ(errors(stagesOf({md("eq"), md("dry-prod", {{"production", Value(true)}})}), {{"dry_traj", Value(true)}}),
              std::vector<std::string>{"the dry production trajectory would write " + name("dry-prod", "nc") +
                                       ", the trajectory of stage dry-prod: rename one of them"});
    EXPECT_EQ(errors(stagesOf({md("dry-hot", {{"segments", Value(2)}}), md("x", {{"dry", Value("hot-001")}})})),
              std::vector<std::string>{"the dry label 'hot-001' would write " + name("dry-hot-001", "nc") +
                                       ", the trajectory of stage dry-hot (segment 1): rename one of them"});
    EXPECT_TRUE(errors(stagesOf({md("dry-hot", {{"ntwx", Value(0)}}), md("heat", {{"dry", Value("hot")}})})).empty());
    wf::Plan plan = mdStep(stagesOf({md("relax", {{"dry", Value("relax")}}), md("dry-relax")}));
    std::vector<std::string> keys;
    for (const wf::Issue& i : issuesWith(plan, "the trajectory of stage")) {
        keys.insert(keys.end(), i.keys.begin(), i.keys.end());
    }
    std::sort(keys.begin(), keys.end());
    EXPECT_EQ(keys, list({"stages.0.dry", "stages.1.name"}));
}

TEST(AmberStages, ALabelTheCheckRefusesIsNoLabel) {  // test_a_label_the_check_refuses_is_no_label
    for (const char* label : {"pdb", "topology", "trajectory", "pdb_prod", "relax 1", "False"}) {
        const Array stages = stagesOf({md("eq"), md("prod", {{"production", Value(true)}, {"dry", Value(label)}})});
        wf::Plan plan = mdStep(stages, {{"dry_pdb", Value(true)}});
        EXPECT_FALSE(plan.at("md").ok()) << label;
        EXPECT_EQ(portNames(plan), outputNames(plan)) << label;
        EXPECT_EQ(outputNames(plan), list({"topology", "restart", "trajectory", "dry_pdb"})) << label;
        EXPECT_EQ(output(plan, "dry_pdb")->paths, std::vector<std::string>{"01_amber-md/" + name("dry", "pdb")});
        EXPECT_EQ(output(plan, "dry_pdb")->kind, "pdb");
        // with the step's dry production trajectory the stage goes there, as without a label
        wf::Plan plan2 = mdStep(stages, {{"dry_traj", Value(true)}});
        EXPECT_EQ(stagesOfPort(plan2, "dry_trajectory"), list({"prod"})) << label;
    }
}

TEST(AmberStages, TwoStagesOfOneNameGiveOnePortPerOutput) {  // test_two_stages_of_one_name_give_one_port_per_output
    wf::Plan plan = mdStep(stagesOf({md("a", {{"dry_pdb", Value(true)}}), md("a", {{"dry_pdb", Value(true)}})}));
    EXPECT_FALSE(plan.at("md").ok());
    EXPECT_EQ(portNames(plan), outputNames(plan));
}

// test_true_and_false_in_a_project_file_read_as_the_stage_options (WG-47): the normalisation, and a project file
TEST(AmberStages, TrueAndFalseInAProjectFileReadAsTheStageOptions) {
    std::vector<core::Issue> issues;
    Array raw = stagesOf({md("heat1", {{"dry", Value(false)}, {"separate", Value(true)}}),
                          md("hold1", {{"dry", Value(false)}, {"export", Value(false)}})});
    raw.emplace_back(Value("not a stage"));
    raw.emplace_back(md("relax1", {{"dry", Value(true)}, {"export", Value(true)}}));
    const Table s = core::stepType("amber-md").normalise(Table{{"stages", Value(raw)}}, &issues);
    ASSERT_EQ(issues.size(), 1u);
    EXPECT_EQ(issues[0].message, "expected an object - using the default");
    EXPECT_EQ(issues[0].keys, list({"stages.2"}));
    const Value settings(s);
    const Array& stages = *settings.find("stages")->get<Array>();
    ASSERT_EQ(stages.size(), 3u);
    const std::vector<std::vector<std::string>> want{{"heat1", "", "yes", "auto"}, {"hold1", "", "auto", "no"},
                                                     {"relax1", "relax1", "auto", "yes"}};
    for (std::size_t k = 0; k < 3; ++k) {
        std::vector<std::string> got;
        for (const char* key : {"name", "dry", "separate", "export"}) {
            got.push_back(stages[k].find(key)->stringOr());
        }
        EXPECT_EQ(got, want[k]);
    }
    // through a project file: written by hand with true / false, read and checked without a warning
    TempDir tmp;
    fs::create_directories(tmp / "in");
    writeFile(tmp / "in" / "sys.parm7", "x\n");
    writeFile(tmp / "in" / "sys.rst7", "x\n");
    core::Project project;
    project.workflow.project_name = "apt1";
    project.workflow.stamp = kStamp;
    project.workflow.nodes.push_back(node(
        "m", "amber-md", 1,
        Table{{"engine", Value("pmemd")}, {"dry_pdb", Value(false)}, {"input_velocities", Value(true)},
              {"separate_production", Value(false)},
              {"stages", Value(stagesOf({md("heat1", {{"dry", Value(false)}, {"separate", Value(true)}}),
                                         md("relax1", {{"dry", Value(true)}, {"separate", Value(true)}})}))}},
        Table{{"topology", Value(core::pathToUtf8(tmp / "in" / "sys.parm7"))},
              {"coordinates", Value(core::pathToUtf8(tmp / "in" / "sys.rst7"))}}));
    const fs::path file = tmp / "flags.mdatk.toml";
    core::saveProject(file, project);
    const std::string text = readFile(file);
    EXPECT_TRUE(contains(text, "dry = false") && contains(text, "dry = true") && contains(text, "separate = true"));
    std::vector<std::string> warnings;
    const core::Project loaded = core::loadProject(file);
    wf::PlanOptions options;
    options.root = core::pathToUtf8(tmp / "plan");
    options.generators = &bundled();
    wf::Plan plan(loaded.workflow, options);
    for (const wf::Issue& i : plan.at("m").issues) {
#ifdef _WIN32
        // the temporary input files have Windows paths, which a script for Linux / WSL cannot open (WG-17):
        // that warning is about where the test keeps its files, not about the stage options
        if (contains(i.message, "a Windows path in a script for Linux")) {
            continue;
        }
#endif
        EXPECT_NE(i.level, "warning") << i.message;
        EXPECT_NE(i.level, "error") << i.message;
    }
    std::vector<std::string> dry;
    for (const std::string& port : outputNames(plan, "m")) {
        if (port.rfind("dry", 0) == 0) {
            dry.push_back(port);
        }
    }
    EXPECT_EQ(dry, list({"dry_topology", "dry_relax1"}));
    const Scripts sc = scripts(plan, "m");
    EXPECT_TRUE(pmemdLines(sc.main).empty());  // both stages separate
}

// ---- ports ---------------------------------------------------------------------------------------------

TEST(AmberStages, OutputPortsAgreeWithOutputValues) {  // test_output_ports_agree_with_output_values
    const Table prod{{"production", Value(true)}};
    std::map<std::string, Table> everySeparate;
    for (const char* n : {"heat1", "hold1", "cool1", "relax1"}) {
        everySeparate[n] = {{"separate", Value("yes")}, {"dry_pdb", Value(true)}};
    }
    const std::vector<std::pair<Array, Table>> cases{
        {stagesOf({md("eq"), md("prod", prod)}), {}},
        {stagesOf({md("eq"), md("prod", prod)}), {{"dry_traj", Value(true)}, {"dry_pdb", Value(true)}}},
        {stagesOf({md("prod", prod)}), {{"dry_pdb", Value(true)}, {"dry_traj", Value(true)}}},  // no main stage: no dry PDB
        {stagesOf({md("eq", {{"ntwx", Value(0)}}), md("prod", {{"production", Value(true)}, {"ntwx", Value(0)}})}),
         {{"dry_traj", Value(true)}}},
        {anneal({{"heat1", {{"dry", Value("hot")}, {"dry_pdb", Value(true)}}}, {"hold1", {{"dry", Value("hot")}}},
                 {"relax1", {{"dry", Value("relax1")}}}}),
         {}},
        {anneal(everySeparate), {{"dry_pdb", Value(true)}}},
        {stagesOf({minimisation("min"), md("eq", {{"dry", Value("prod")}, {"export", Value("no")}})}), {{"dry_pdb", Value(true)}}},
    };
    for (const auto& [stages, more] : cases) {
        wf::Plan plan = mdStep(stages, more);
        EXPECT_EQ(portNames(plan), outputNames(plan));
    }
    // no main stage: no dry PDB
    wf::Plan plan = mdStep(stagesOf({md("prod", prod)}), {{"dry_pdb", Value(true)}});
    EXPECT_FALSE(has(portNames(plan), "dry_pdb"));
}

TEST(AmberStages, ADryLabelFeedsAVisualisationStep) {  // test_a_dry_label_feeds_a_visualisation_step
    wf::Plan plan = planOf({node("m", "amber-md", 1, Table{{"stages", Value(anneal({{"relax1", {{"dry", Value("relax1")}}}}))},
                                                          {"dry_pdb", Value(false)}},
                                 kFiles),
                            node("v", "vmd", 2, Table{})},
                           {edge("m", "dry_topology", "v", "topology"), edge("m", "dry_relax1", "v", "trajectory")});
    const wf::ResolvedStep& m = plan.at("m");
    const auto port = std::find_if(m.outputPorts.begin(), m.outputPorts.end(), [](const core::Port& p) { return p.name == "dry_relax1"; });
    ASSERT_NE(port, m.outputPorts.end());
    EXPECT_EQ(port->label, "Dry trajectory relax1");
    EXPECT_EQ(port->kinds, list({"nc"}));
    const wf::ResolvedStep& v = plan.at("v");
    ASSERT_TRUE(v.ctx);
    EXPECT_EQ(v.ctx->inps("trajectory"), std::vector<std::string>{"../01_amber-md/" + name("dry-relax1", "nc")});
    EXPECT_EQ(v.ctx->inp("topology"), "../01_amber-md/" + name("dry", "parm7"));
    for (const wf::Issue& i : v.issues) {
        EXPECT_FALSE(contains(i.message, "does not produce") || contains(i.message, "no longer produces")) << i.message;
    }
}

// ---- where the dry copies are made -------------------------------------------------------------------------

TEST(AmberStages, EachDryCopyFollowsItsLastStageInThatStagesScript) {  // test_each_dry_copy_follows_its_last_stage_...
    wf::Plan plan = mdStep(stagesOf({md("eq1", {{"dry", Value("eq")}}), md("eq2", {{"dry", Value("eq")}, {"dry_pdb", Value(true)}}),
                                     md("prod", {{"production", Value(true)}, {"dry", Value("p")}}),
                                     md("cool", {{"dry", Value("cool")}})}),
                           {{"dry_traj", Value(true)}});
    const Scripts s = scripts(plan);
    ASSERT_TRUE(s.separate);
    const std::string& main = s.main;
    std::vector<std::size_t> order;
    for (const std::string& part :
         {std::string("  # eq2: eq2"), std::string("    STAGES_RAN=1\n  fi\n  [ -s \"apt1_01_eq2"), std::string("dry_out_of_date() {"),
          "if [ -n \"${STAGES_RAN:-}\" ] || dry_out_of_date " + name("dry-eq", "nc") + " " + name("eq1", "out") + " " +
              name("eq2", "out") + "; then",
          "dry_out_of_date " + name("dry-eq2", "pdb") + " " + name("eq2", "out") + "; then", std::string("if ! separate_done; then"),
          std::string("# cool: cool"), "trajout " + name("dry-cool", "nc") + ".part netcdf"}) {
        const std::size_t at = main.find(part);
        EXPECT_NE(at, std::string::npos) << part;
        order.push_back(at);
    }
    EXPECT_TRUE(std::is_sorted(order.begin(), order.end()));
    // a run marks that it ran right after its pmemd command, not when it is skipped as finished
    EXPECT_EQ(count(main, "STAGES_RAN=1"), 2u);
    EXPECT_EQ(count(main, "-inf " + name("eq1", "mdinfo") + "\n    STAGES_RAN=1\n  fi"), 1u);
    // every stage's dry copy is written as <file>.part and renamed once complete
    for (const std::string& file : {name("dry-eq", "nc"), name("dry-eq2", "pdb"), name("dry-cool", "nc")}) {
        EXPECT_TRUE(contains(main, "[ -s \"" + file + ".part\" ] || { echo \"ERROR: cpptraj did not write " + file +
                                       ".part\" >&2; exit 1; }\nmv -f " + file + ".part " + file + "\n"))
            << file;
    }
    // the first dry trajectory of each script writes the dry topology
    EXPECT_EQ(count(main, "parmout"), 1u);
    EXPECT_LT(main.find("parmout"), main.find("dry-cool"));
    EXPECT_EQ(count(*s.separate, "parmout"), 1u);
    EXPECT_TRUE(contains(*s.separate, "strip :WAT,HOH,Na+,Cl-,K+,MG parmout " + name("dry", "parm7") + "\ntrajout " +
                                          name("dry-p", "nc") + ".part netcdf"));
    // the separate script's dry copies belong to it: the main script waits for them too
    const std::size_t start = main.find("separate_done() {");
    const std::string done = main.substr(start, main.find("}\n", start) - start);
    EXPECT_TRUE(contains(done, "[ -s " + name("dry-p", "nc") + " ]"));
    EXPECT_FALSE(contains(done, "dry-eq") || contains(done, "dry-cool"));
    // dry_traj with the production stage labelled: no dry production trajectory at all
    EXPECT_FALSE(contains(main + *s.separate, "dry-prod"));
    // the dry production trajectory keeps its place (the end of its last stage's script) and its parmout
    wf::Plan plan2 = mdStep(stagesOf({md("eq"), md("prod", {{"production", Value(true)}}),
                                      md("prod2", {{"production", Value(true)}, {"dry", Value("p2")}})}),
                            {{"dry_traj", Value(true)}});
    const Scripts s2 = scripts(plan2);
    ASSERT_TRUE(s2.separate);
    const std::string tail = "[ -s \"" + name("dry-prod", "nc") + "\" ] || { echo \"ERROR: cpptraj did not write " +
                             name("dry-prod", "nc") + "\" >&2; exit 1; }\n";
    EXPECT_EQ(s2.separate->substr(s2.separate->size() - tail.size()), tail);
    EXPECT_EQ(count(*s2.separate, "parmout"), 2u);
}

// ---- the ramp warning ---------------------------------------------------------------------------------------

std::vector<std::string> rampWarnings(const wf::Plan& plan, const std::string& id = "md") {
    std::vector<std::string> out;
    for (const std::string& m : messages(plan, "warning", id)) {
        if (contains(m, "ramp")) {
            out.push_back(m);
        }
    }
    return out;
}

TEST(AmberStages, RampWarningComparesTempiWithThePreviousTemperature) {  // test_ramp_warning_compares_tempi_...
    const Table eq300 = md("eq", {{"temp0", Value(300.0)}});
    EXPECT_TRUE(rampWarnings(mdStep(stagesOf({eq300, ramp("heat", 300.0, 340.0)}))).empty());
    EXPECT_TRUE(mdStep(stagesOf({eq300, ramp("heat", 300.0, 340.0)})).at("md").ok());
    EXPECT_TRUE(rampWarnings(mdStep(stagesOf({md("hold", {{"temp0", Value(340.0)}}), ramp("cool", 340.0, 300.0)}))).empty());
    EXPECT_EQ(rampWarnings(mdStep(stagesOf({eq300, ramp("heat", 310.0, 340.0)}))),
              list({"stage heat: the ramp starts at tempi = 310 K, but stage eq ended at 300 K"}));
    EXPECT_EQ(rampWarnings(mdStep(stagesOf({md("hot", {{"temp0", Value(360.0)}}), ramp("cool", 340.0, 300.0)}))),
              list({"stage cool: the ramp starts at tempi = 340 K, but stage hot ended at 360 K"}));
    EXPECT_EQ(rampWarnings(mdStep(stagesOf({eq300, ramp("cool", 340.0, 300.0)}))),
              list({"stage cool: the ramp starts at tempi = 340 K, but stage eq ended at 300 K"}));
    // the first stage continuing hand-picked coordinates: the temperature is not known, as before
    EXPECT_EQ(rampWarnings(mdStep(stagesOf({ramp("heat", 300.0, 340.0)}))),
              list({"stage heat: a ramp from tempi on a continued run starts below the current temperature"}));
    EXPECT_TRUE(rampWarnings(mdStep(stagesOf({ramp("cool", 340.0, 300.0)}))).empty());
    // new velocities: no continued run
    EXPECT_TRUE(rampWarnings(mdStep(stagesOf({eq300, ramp("heat", 300.0, 340.0, {{"restart", Value("new")}})}))).empty());
    // tempi is the start of a ramp, so it is not 'ignored'; for a plain continued stage it is
    std::vector<std::string> infos;
    for (const std::string& m : messages(mdStep(stagesOf({eq300, ramp("heat", 310.0, 340.0),
                                                          md("x", {{"tempi", Value(200.0)}, {"temp0", Value(340.0)}})})),
                                         "info")) {
        if (contains(m, "tempi is ignored")) {
            infos.push_back(m);
        }
    }
    EXPECT_EQ(infos, list({"stage x: tempi is ignored when velocities are continued"}));
}

// build (HMR) -> equilibration at 300 K -> an annealing cycle continuing it (_anneal_project)
wf::Plan annealPlan(const Array& cycle, const Table& more = {}) {
    Table cycleSettings{{"stages", Value(cycle)}, {"dry_pdb", Value(false)}};
    for (const auto& [k, v] : more) {
        set(cycleSettings, k, v);
    }
    return planOf({node("b", "amber-build", 1, Table{{"hmr", Value(true)}}, Table{{"structure", Value("/data/model.pdb")}}),
                   node("e", "amber-md", 2,
                        Table{{"stages", Value(stagesOf({minimisation("min"),
                                                         md("heat", {{"tempi", Value(0.0)}, {"temp0", Value(300.0)}, {"ensemble", Value("nvt")}}),
                                                         md("eq", {{"temp0", Value(300.0)}, {"ensemble", Value("npt")}, {"ntwx", Value(0)}})}))},
                              {"dry_pdb", Value(false)}}),
                   node("c", "amber-md", 3, cycleSettings)},
                  {edge("b", "topology", "e", "topology"), edge("b", "coordinates", "e", "coordinates"),
                   edge("e", "topology", "c", "topology"), edge("e", "restart", "c", "coordinates")});
}

// test_criterion_4_check_has_no_errors_for_an_annealing_cycle (the plan's check; `workflow check` prints it)
TEST(AmberStages, Criterion4CheckHasNoErrorsForAnAnnealingCycle) {
    wf::Plan plan = annealPlan(anneal({{"relax1", {{"dry", Value("relax1")}, {"export", Value("yes")}}}}),
                               {{"separate_production", Value(false)}});
    for (const auto& [id, issue] : plan.allIssues()) {
        EXPECT_NE(issue.level, "error") << id << ": " << issue.message;
    }
    // stages that differ in temperature and time step are fine; the ramps continue from matching temperatures
    for (const wf::Issue& i : plan.at("c").issues) {
        EXPECT_FALSE(contains(i.message, "ramp") || contains(i.message, "tempi is ignored")) << i.message;
        EXPECT_NE(i.level, "warning") << i.message;
    }
}

TEST(AmberStages, RampWarningKnowsTheTemperatureOfAnUpstreamMdStep) {  // test_ramp_warning_knows_the_temperature_...
    wf::Plan plan = annealPlan(anneal());
    ASSERT_TRUE(plan.at("c").ctx);
    EXPECT_EQ(plan.at("c").ctx->data("coordinates"), (Table{{"velocities", Value(true)}, {"temp0", Value(300.0)}}));
    EXPECT_TRUE(rampWarnings(plan, "c").empty());
    wf::Plan hotter = annealPlan(anneal({{"heat1", {{"tempi", Value(320.0)}, {"temp0", Value(340.0)}}}}));
    EXPECT_EQ(rampWarnings(hotter, "c"),
              list({"stage heat1: the ramp starts at tempi = 320 K, but the input restart ended at 300 K"}));
}

TEST(AmberStages, DifferentTemperaturesAreWarnedUnlessEachChangeIsARampFromTheLast) {  // test_different_temperatures_...
    const auto warned = [](const Array& stages) {
        std::vector<std::string> out;
        for (const std::string& m : messages(mdStep(stages), "warning")) {
            if (contains(m, "different temperatures")) {
                out.push_back(m);
            }
        }
        return out;
    };
    EXPECT_TRUE(warned(anneal()).empty());
    Array withEq = stagesOf({md("eq", {{"temp0", Value(300.0)}})});
    for (const Value& st : anneal()) {
        withEq.push_back(st);
    }
    EXPECT_TRUE(warned(withEq).empty());
    EXPECT_EQ(warned(stagesOf({md("eq", {{"temp0", Value(300.0)}}), md("prod", {{"temp0", Value(310.0)}})})),
              list({"MD stages use different temperatures (eq 300 K, prod 310 K)"}));
    EXPECT_EQ(warned(stagesOf({md("eq", {{"temp0", Value(300.0)}}), ramp("heat", 310.0, 340.0)})).size(), 1u);
    EXPECT_EQ(warned(anneal({{"relax1", {{"temp0", Value(310.0)}}}})).size(), 1u);
    EXPECT_EQ(warned(stagesOf({md("eq", {{"temp0", Value(300.0)}}), minimisation("min"), ramp("heat", 0.0, 340.0)})).size(), 1u);
}

// ---- the waiting exit option, segments --------------------------------------------------------------------

TEST(AmberStages, WaitingExitOptionOfTheStepsWithASeparateScript) {  // test_waiting_exit_option_of_the_steps_...
    for (const char* tool : {"amber-md", "gromacs"}) {
        const core::Option* opt = core::stepType(tool).flatOption("waiting_exit");
        ASSERT_NE(opt, nullptr) << tool;
        EXPECT_EQ(opt->defaultValue, Value("status"));
        ASSERT_EQ(opt->choices.size(), 2u);
        EXPECT_EQ(opt->choices[0].value, "status");
        EXPECT_EQ(opt->choices[1].value, "file");
    }
    const Array two = stagesOf({md("eq"), md("prod", {{"production", Value(true)}})});
    wf::Plan plan = mdStep(two, {{"waiting_exit", Value("file")}});
    const std::string main = scripts(plan).main;
    const std::string flag = name("amber-md", "sh") + ".waiting";
    EXPECT_FALSE(contains(main, "exit 75"));
    EXPECT_EQ(count(main, "rm -f " + flag), 2u);
    EXPECT_EQ(main.substr(main.size() - std::string("rm -f " + flag + "\n").size()), "rm -f " + flag + "\n");
    EXPECT_TRUE(contains(main, "> " + flag + "\n  exit 0\nfi"));
    // without a separate script the option has nothing to do
    wf::Plan one = mdStep(two, {{"waiting_exit", Value("file")}, {"separate_production", Value(false)}});
    EXPECT_FALSE(contains(scripts(one).main, ".waiting"));
    // GROMACS: the same handshake
    wf::Plan g = planOf({node("g", "gromacs", 2, Table{{"convert", Value("none")}, {"waiting_exit", Value("file")}},
                              Table{{"topology", Value("/data/sys.top")}, {"coordinates", Value("/data/sys.gro")}})});
    std::string gmain;
    for (const wf::GeneratedFile& f : g.files("g")) {
        if (f.name == name("gromacs", "sh", 2)) {
            gmain = f.content;
        }
    }
    const std::string gflag = name("gromacs", "sh", 2) + ".waiting";
    EXPECT_FALSE(contains(gmain, "exit 75"));
    EXPECT_TRUE(contains(gmain, "> " + gflag + "\n  exit 0\nfi"));
    EXPECT_EQ(gmain.substr(gmain.size() - std::string("rm -f " + gflag + "\n").size()), "rm -f " + gflag + "\n");
    const core::Option* gopt = core::stepType("gromacs").flatOption("waiting_exit");
    ASSERT_EQ(gopt->requirements.size(), 1u);
    EXPECT_EQ(gopt->requirements[0].first, "separate_production");
    EXPECT_EQ(gopt->requirements[0].second, Value(true));
}

TEST(AmberStages, ARampRunsOnceInAStageSplitIntoSegments) {  // test_a_ramp_runs_once_in_a_stage_split_into_segments
    for (const bool velocities : {false, true}) {
        wf::Plan plan = mdStep(stagesOf({md("heat", {{"tempi", Value(100.0)}, {"temp0", Value(300.0)}, {"ramp", Value(true)},
                                                     {"ramp_steps", Value(500)}, {"segments", Value(3)}})}),
                               {{"input_velocities", Value(velocities)}});
        std::map<std::string, std::string> ins;
        for (const wf::GeneratedFile& f : plan.files("md")) {
            if (f.name.size() > 3 && f.name.substr(f.name.size() - 3) == ".in") {
                ins[f.name] = f.content;
            }
        }
        ASSERT_EQ(ins.size(), 2u);
        const std::string& first = ins[name("heat", "in")];
        const std::string& rest = ins[name("heat-cont", "in")];
        EXPECT_TRUE(contains(first, "&wt type='TEMP0', istep1=0, istep2=500, value1=100.0, value2=300.0 /"));
        EXPECT_TRUE(contains(first, "temp0=100.0") && contains(first, "nmropt=1"));
        EXPECT_EQ(contains(first, "irest=1, ntx=5"), velocities);
        EXPECT_FALSE(contains(rest, "TEMP0") || contains(rest, "nmropt") || contains(rest, "&wt"));
        EXPECT_TRUE(contains(rest, "irest=1, ntx=5") && contains(rest, "temp0=300.0") && !contains(rest, "tempi"));
        std::vector<std::string> inputs;
        for (const std::string& line : pmemdLines(scripts(plan).main)) {
            const std::size_t at = line.find(" -i ") + 4;
            inputs.push_back(line.substr(at, line.find(' ', at) - at));
        }
        EXPECT_EQ(inputs, (std::vector<std::string>{name("heat", "in"), name("heat-cont", "in"), name("heat-cont", "in")}));
    }
}

TEST(AmberStages, StagesWithoutARampKeepTheirInputsWhenSplitIntoSegments) {  // test_stages_without_a_ramp_keep_...
    const auto inputs = [](wf::Plan& plan) {
        std::map<std::string, std::string> ins;
        for (const wf::GeneratedFile& f : plan.files("md")) {
            if (f.name.size() > 3 && f.name.substr(f.name.size() - 3) == ".in") {
                ins[f.name] = f.content;
            }
        }
        return ins;
    };
    wf::Plan continued = mdStep(stagesOf({md("eq", {{"segments", Value(3)}})}), {{"input_velocities", Value(true)}});
    EXPECT_EQ(inputs(continued).size(), 1u);
    wf::Plan fresh = mdStep(stagesOf({md("eq", {{"segments", Value(3)}, {"tempi", Value(300.0)}})}), {{"input_velocities", Value(false)}});
    std::map<std::string, std::string> ins = inputs(fresh);
    ASSERT_EQ(ins.size(), 2u);
    std::string first = ins[name("eq", "in")];
    first.replace(first.find("irest=0, ntx=1"), 14, "irest=1, ntx=5");
    first.erase(first.find(", tempi=300.0"), 13);
    EXPECT_EQ(first, ins[name("eq-cont", "in")]);
}

TEST(AmberStages, AStageNamedLikeAnotherStagesSegmentFilesIsAnError) {  // test_a_stage_named_like_another_stages_...
    const auto clash = [](const wf::Plan& plan) {
        std::vector<std::string> out;
        for (const std::string& m : messages(plan, "error")) {
            if (contains(m, "would write the same files")) {
                out.push_back(m);
            }
        }
        return out;
    };
    EXPECT_EQ(clash(mdStep(stagesOf({md("eq", {{"segments", Value(2)}}), md("eq-001")}))),
              list({"stages eq (segment 1) and eq-001 would write the same files (apt1_01_eq-001_…): rename one of them"}));
    EXPECT_EQ(clash(mdStep(stagesOf({md("eq", {{"segments", Value(2)}, {"tempi", Value(300.0)}}), md("eq-cont")}),
                           {{"input_velocities", Value(false)}})),
              list({"stages eq (its input for segments 2-2) and eq-cont would write the same files (apt1_01_eq-cont_…): rename "
                    "one of them"}));
    for (const auto& [stages, velocities] :
         std::vector<std::pair<Array, bool>>{{stagesOf({md("eq", {{"segments", Value(2)}}), md("eq-cont")}), true},
                                             {stagesOf({md("eq", {{"segments", Value(2)}}), md("eq-003"), md("eq-1")}), true},
                                             {stagesOf({md("eq"), md("eq-001"), md("eq-cont")}), false}}) {
        wf::Plan plan = mdStep(stages, {{"input_velocities", Value(velocities)}});
        EXPECT_TRUE(clash(plan).empty());
        EXPECT_TRUE(plan.at("md").ok());
    }
    wf::Plan twice = mdStep(stagesOf({md("eq"), md("eq")}));
    EXPECT_TRUE(clash(twice).empty());
    EXPECT_TRUE(anyContains(messages(twice, "error"), "is used twice"));
}

// ---- the separate script's conda lines (MDATK_LOCAL, WG-45; test_workflows.py) ------------------------------

// test_a_separate_production_script_activates_conda_only_when_run_here
TEST(AmberStages, ASeparateProductionScriptActivatesCondaOnlyWhenRunHere) {
    const Array two = stagesOf({md("eq"), md("prod", {{"production", Value(true)}})});
    wf::Plan plan = mdStep(two, {{"conda_env", Value("AmberTools26")}, {"env_setup", Value("module load cuda\n")}});
    const Scripts s = scripts(plan);
    ASSERT_TRUE(s.separate);
    EXPECT_TRUE(contains(*s.separate, "# Environment\n# conda only when MDBridge runs this script on this computer; a cluster job "
                                      "skips it\nif [ -n \"${MDATK_LOCAL:-}\" ]; then\n  eval \"$(conda shell.bash hook)\"\n  "
                                      "conda activate AmberTools26\nfi\nmodule load cuda\n"));
    // the main script activates it as before
    EXPECT_TRUE(contains(s.main, "# Environment\neval \"$(conda shell.bash hook)\"\nconda activate AmberTools26\nmodule load cuda\n"));
    // 'Conda in the separate script on a cluster too'
    wf::Plan both = mdStep(two, {{"conda_env", Value("AmberTools26")}, {"conda_separate", Value(true)}});
    EXPECT_TRUE(contains(*scripts(both).separate, "# Environment\neval \"$(conda shell.bash hook)\"\nconda activate AmberTools26\n"));
    EXPECT_FALSE(contains(*scripts(both).separate, "MDATK_LOCAL"));
}

// test_gromacs_separate_production_script_activates_conda_only_when_run_here
TEST(AmberStages, GromacsSeparateProductionScriptActivatesCondaOnlyWhenRunHere) {
    wf::Plan g = planOf({node("g", "gromacs", 2, Table{{"convert", Value("none")}, {"conda_env", Value("gmx")}},
                              Table{{"topology", Value("/data/sys.top")}, {"coordinates", Value("/data/sys.gro")}})});
    std::string main;
    std::string prod;
    for (const wf::GeneratedFile& f : g.files("g")) {
        if (f.name == name("gromacs", "sh", 2)) {
            main = f.content;
        } else if (f.name == name("gromacs-prod", "sh", 2)) {
            prod = f.content;
        }
    }
    EXPECT_TRUE(contains(prod, "if [ -n \"${MDATK_LOCAL:-}\" ]; then\n  eval \"$(conda shell.bash hook)\"\n  conda activate gmx\nfi\n"));
    EXPECT_TRUE(contains(main, "\neval \"$(conda shell.bash hook)\"\nconda activate gmx\n"));
}

#ifndef _WIN32

// ---- scripts run with stand-in programs -------------------------------------------------------------------------

constexpr const char* kFakePmemd = R"sh(#!/bin/bash
# stand-in pmemd: writes the restart, trajectory and an output file with pmemd's closing lines
while [ $# -gt 0 ]; do
  case "$1" in
    -o) out="$2"; shift ;;
    -r) rst="$2"; shift ;;
    -x) nc="$2"; shift ;;
    -c) crd="$2"; shift ;;
  esac
  shift
done
[ -s "$crd" ] || { echo "pmemd: no coordinates $crd" >&2; exit 1; }
echo "pmemd $out" >> "$FAKE_LOG"
echo restart > "$rst"
if [ -n "$nc" ]; then echo "trajectory of $out" > "$nc"; fi
printf '|  Total wall time:           1    seconds\n' > "$out"
)sh";

constexpr const char* kFakeCpptraj = R"sh(#!/bin/bash
# stand-in cpptraj: keeps its input as cpptraj-NNN.in in $FAKE_INPUTS, logs the files it writes (trajout) and
# creates them and the parmout files; every trajin file must exist; with $CUT_OFF it writes part of its trajout
# file and dies (a stopped run, a wall-time limit)
n=$(ls "$FAKE_INPUTS" | wc -l)
input="$FAKE_INPUTS/cpptraj-$(printf %03d $((n + 1))).in"
cat > "$input"
if [ -n "$CUT_OFF" ]; then
  out=$(awk '$1 == "trajout" {print $2}' "$input")
  echo "PARTIAL frames" > "$out"
  rm -f "$input"
  exit 1
fi
echo "cpptraj $(awk '$1 == "trajout" {printf "%s ", $2}' "$input")" | sed 's/ $//' >> "$FAKE_LOG"
while read -r line; do
  set -- $line
  case "$1" in
    trajin) [ -s "$2" ] || { echo "cpptraj: no $2" >&2; exit 1; } ;;
  esac
  while [ $# -gt 0 ]; do
    case "$1" in trajout|parmout) echo "made from $input" > "$2"; shift ;; esac
    shift
  done
done < "$input"
)sh";

constexpr const char* kFakeGmx = R"sh(#!/bin/bash
# stand-in gmx: grompp writes the -o file, mdrun the final -deffnm .gro
echo "gmx $*" >> "$FAKE_LOG"
cmd="$1"
shift
while [ $# -gt 0 ]; do
  case "$1" in
    -o) if [ "$cmd" = grompp ]; then echo x > "$2"; fi; shift ;;
    -deffnm) echo x > "$2.gro"; shift ;;
  esac
  shift
done
)sh";

// The stand-in programs on PATH, their log and the cpptraj inputs they keep (fake_bin)
class Fake {
public:
    Fake() {
        fs::create_directories(m_tmp / "bin");
        fs::create_directories(m_tmp / "cpptraj-inputs");
        for (const auto& [program, body] : {std::pair<const char*, const char*>{"pmemd", kFakePmemd}, {"cpptraj", kFakeCpptraj},
                                            {"gmx", kFakeGmx}}) {
            writeFile(m_tmp / "bin" / program, body);
            fs::permissions(m_tmp / "bin" / program, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec);
        }
        writeFile(m_tmp / "programs.log", "");
        fs::create_directories(m_tmp / "in");
        for (const char* file : {"sys.parm7", "sys.rst7", "sys.top", "sys.gro"}) {
            writeFile(m_tmp / "in" / file, "x\n");
        }
    }

    const fs::path& dir() const { return m_tmp.path(); }

    wf::Environment environment(bool cutOff = false) const {
        wf::Environment env = core::process::childEnvironment();
        bool path = false;
        for (auto& [k, v] : env) {
            if (k == "PATH") {
                v = core::pathToUtf8(m_tmp / "bin") + ":" + v;
                path = true;
            }
        }
        if (!path) {
            env.emplace_back("PATH", core::pathToUtf8(m_tmp / "bin") + ":/usr/bin:/bin");
        }
        env.emplace_back("FAKE_LOG", core::pathToUtf8(m_tmp / "programs.log"));
        env.emplace_back("FAKE_INPUTS", core::pathToUtf8(m_tmp / "cpptraj-inputs"));
        if (cutOff) {
            env.emplace_back("CUT_OFF", "1");
        }
        return env;
    }

    wf::RunnerOptions options(std::vector<std::string>* lines = nullptr, bool cutOff = false) const {
        wf::RunnerOptions o;
        o.shellEnvironment = wf::ShellEnvironment::Never;
        o.terminateGrace = std::chrono::milliseconds(300);
        o.environment = environment(cutOff);
        if (lines != nullptr) {
            o.onLine = [lines](const std::string& line) { lines->push_back(line); };
        }
        return o;
    }

    // bash <script> as the test's own shell would run it (no MDATK_LOCAL: runScript adds it, as MDBridge does)
    int bash(const std::string& script, bool cutOff = false) const {
        return wf::runScript(script, options(nullptr, cutOff)).exitCode;
    }

    std::vector<std::string> calls() const {
        std::vector<std::string> out;
        std::string text = readFile(m_tmp / "programs.log");
        std::size_t start = 0;
        while (start < text.size()) {
            const std::size_t end = text.find('\n', start);
            out.push_back(text.substr(start, end - start));
            start = end == std::string::npos ? text.size() : end + 1;
        }
        return out;
    }

    void clearCalls() const { writeFile(m_tmp / "programs.log", ""); }

    // (trajout file, trajin files) of each cpptraj input, in order
    std::vector<std::pair<std::string, std::vector<std::string>>> cpptrajInputs() const {
        std::vector<fs::path> files;
        for (const auto& entry : fs::directory_iterator(m_tmp / "cpptraj-inputs")) {
            files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
        std::vector<std::pair<std::string, std::vector<std::string>>> out;
        for (const fs::path& f : files) {
            std::pair<std::string, std::vector<std::string>> item;
            std::istringstream in(readFile(f));
            std::string line;
            while (std::getline(in, line)) {
                std::istringstream words(line);
                std::string first;
                std::string second;
                words >> first >> second;
                if (first == "trajout") {
                    item.first = second;
                } else if (first == "trajin") {
                    item.second.push_back(second);
                }
            }
            out.push_back(std::move(item));
        }
        return out;
    }

    std::string input(const std::string& file) const {
        return core::pathToUtf8(m_tmp / "in" / file);
    }

private:
    TempDir m_tmp;
};

std::string copyCall(const std::string& file) { return "cpptraj " + file + ".part"; }

std::vector<std::string> pmemdCalls(std::initializer_list<const char*> stages, int step = 1) {
    std::vector<std::string> out;
    for (const char* s : stages) {
        out.push_back("pmemd " + name(s, "out", step));
    }
    return out;
}

std::vector<std::string> tail(const std::vector<std::string>& items, std::size_t from) {
    return from >= items.size() ? std::vector<std::string>{} : std::vector<std::string>(items.begin() + static_cast<std::ptrdiff_t>(from), items.end());
}

struct Written {
    wf::Plan plan;
    std::string main;
    std::string separate;
    fs::path folder;
};

// written(tmp, stages, **settings): the amber-md step (number 1) on inputs that exist, written
Written written(const Fake& fake, Array stages, const Table& more = {}) {
    Table s = mdSettings(std::move(stages), more);
    wf::Plan plan = planOf({node("md", "amber-md", 1, s,
                                 Table{{"topology", Value(fake.input("sys.parm7"))}, {"coordinates", Value(fake.input("sys.rst7"))}})},
                           {}, core::pathToUtf8(fake.dir() / "plan"));
    EXPECT_TRUE(plan.at("md").ok());
    plan.write();
    const fs::path folder = fake.dir() / "plan" / "01_amber-md";
    return Written{std::move(plan), core::pathToUtf8(folder / name("amber-md", "sh")), core::pathToUtf8(folder / name("amber-prod", "sh")),
                   folder};
}

#define SKIP_WITHOUT_BASH()                                                   \
    do {                                                                      \
        if (const auto problem = wf::runnerProblem()) GTEST_SKIP() << *problem; \
    } while (false)

TEST(AmberStagesRun, Criterion1ADryLabelOnTheLastStageDriesThatStageOnly) {  // test_criterion_1_...
    SKIP_WITHOUT_BASH();
    Fake fake;
    Written w = written(fake, anneal({{"relax1", {{"dry", Value("relax1")}}}}));
    std::vector<std::string> dry;
    for (const std::string& port : outputNames(w.plan)) {
        if (port.rfind("dry", 0) == 0) {
            dry.push_back(port);
        }
    }
    EXPECT_EQ(dry, list({"dry_topology", "dry_relax1"}));
    EXPECT_EQ(output(w.plan, "dry_relax1")->paths, std::vector<std::string>{"01_amber-md/" + name("dry-relax1", "nc")});
    EXPECT_EQ(fake.bash(w.main), 0);
    std::vector<std::string> cpptraj;
    for (const std::string& c : fake.calls()) {
        if (c.rfind("cpptraj", 0) == 0) {
            cpptraj.push_back(c);
        }
    }
    EXPECT_EQ(cpptraj, std::vector<std::string>{copyCall(name("dry-relax1", "nc"))});
    const auto inputs = fake.cpptrajInputs();
    ASSERT_EQ(inputs.size(), 1u);
    EXPECT_EQ(inputs[0].first, name("dry-relax1", "nc") + ".part");
    EXPECT_EQ(inputs[0].second, std::vector<std::string>{name("relax1", "nc")});
    std::vector<std::string> made;
    for (const auto& entry : fs::directory_iterator(w.folder)) {
        const std::string file = entry.path().filename().string();
        if (contains(file, "_dry")) {
            made.push_back(file);
        }
    }
    std::sort(made.begin(), made.end());
    EXPECT_EQ(made, (std::vector<std::string>{name("dry-relax1", "nc"), name("dry", "parm7")}));  // no .part left
}

TEST(AmberStagesRun, ResumeNeverKeepsADryCopyOfAStageThatRanAgain) {  // test_resume_never_keeps_a_dry_copy_...
    SKIP_WITHOUT_BASH();
    Fake fake;
    Written w = written(fake, stagesOf({md("eq", {{"dry", Value("eq")}, {"dry_pdb", Value(true)}}),
                                        md("s1", {{"separate", Value("yes")}, {"dry", Value("s")}}),
                                        md("s2", {{"separate", Value("yes")}, {"dry", Value("s")}})}));
    const std::vector<std::string> eqCopies{copyCall(name("dry-eq", "nc")), copyCall(name("dry-eq", "pdb"))};
    EXPECT_EQ(fake.bash(w.main), 75);
    std::vector<std::string> want = pmemdCalls({"eq"});
    want.insert(want.end(), eqCopies.begin(), eqCopies.end());
    EXPECT_EQ(fake.calls(), want);
    // run again before the separate script: the finished stage is skipped, and so are its dry copies
    EXPECT_EQ(fake.bash(w.main), 75);
    EXPECT_EQ(fake.calls().size(), 3u);
    // ... but when it has to run again (its output is gone), they are made again after it
    fs::remove(w.folder / name("eq", "out"));
    EXPECT_EQ(fake.bash(w.main), 75);
    EXPECT_EQ(tail(fake.calls(), 3), want);
    EXPECT_EQ(fake.bash(w.separate), 0);
    EXPECT_EQ(tail(fake.calls(), 6), (std::vector<std::string>{"pmemd " + name("s1", "out"), "pmemd " + name("s2", "out"),
                                                              copyCall(name("dry-s", "nc"))}));
    // s1 has to run again: the dry copy is made again after it, from both stages
    fs::remove(w.folder / name("s1", "out"));
    EXPECT_EQ(fake.bash(w.separate), 0);
    EXPECT_EQ(tail(fake.calls(), 9), (std::vector<std::string>{"pmemd " + name("s1", "out"), copyCall(name("dry-s", "nc"))}));
    const auto inputs = fake.cpptrajInputs();
    EXPECT_EQ(inputs.back().first, name("dry-s", "nc") + ".part");
    EXPECT_EQ(inputs.back().second, (std::vector<std::string>{name("s1", "nc"), name("s2", "nc")}));
    // the separate script has finished: the main script's earlier stages and their dry copies are not redone ...
    std::size_t n = fake.calls().size();
    EXPECT_EQ(fake.bash(w.main), 0);
    EXPECT_EQ(fake.calls().size(), n);
    // ... unless a dry copy is missing: only that one is made
    fs::remove(w.folder / name("dry-eq", "nc"));
    EXPECT_EQ(fake.bash(w.main), 0);
    EXPECT_EQ(tail(fake.calls(), n), std::vector<std::string>{copyCall(name("dry-eq", "nc"))});
    // ... or older than its stage's output
    const fs::path out = w.folder / name("eq", "out");
    fs::last_write_time(out, fs::last_write_time(w.folder / name("dry-eq", "nc")) + std::chrono::seconds(10));
    n = fake.calls().size();
    EXPECT_EQ(fake.bash(w.main), 0);
    EXPECT_EQ(tail(fake.calls(), n), eqCopies);
}

// test_a_waiting_main_script_does_not_redo_the_held_copies_of_skipped_stages
TEST(AmberStagesRun, AWaitingMainScriptDoesNotRedoTheHeldCopiesOfSkippedStages) {
    SKIP_WITHOUT_BASH();
    Fake fake;
    Written w = written(fake, stagesOf({md("eq", {{"dry", Value("eq")}}), md("p", {{"separate", Value("yes")}})}),
                        {{"separate_production", Value(false)}, {"waiting_exit", Value("file")}});
    const fs::path flag = w.main + ".waiting";
    EXPECT_EQ(fake.bash(w.main), 0);
    EXPECT_TRUE(fs::exists(flag));
    EXPECT_EQ(fake.calls(), (std::vector<std::string>{"pmemd " + name("eq", "out"), copyCall(name("dry-eq", "nc"))}));
    const wf::ScriptRun again = wf::runScript(w.main, fake.options());
    EXPECT_EQ(again.exitCode, 0);
    EXPECT_TRUE(fs::exists(flag));
    EXPECT_TRUE(contains(again.output, "eq: already finished - skipping"));
    EXPECT_EQ(fake.calls().size(), 2u);
    fs::remove(w.folder / name("eq", "nc"));  // the raw trajectory, once its dry copy exists
    EXPECT_EQ(fake.bash(w.main), 0);
    EXPECT_TRUE(fs::exists(flag));
    EXPECT_EQ(fake.calls().size(), 2u);
    EXPECT_EQ(fake.bash(w.separate), 0);
    EXPECT_EQ(fake.bash(w.main), 0);
    EXPECT_FALSE(fs::exists(flag));
    EXPECT_EQ(tail(fake.calls(), 2), std::vector<std::string>{"pmemd " + name("p", "out")});
}

// test_the_dry_production_trajectory_of_stages_before_the_separate_script_is_held
TEST(AmberStagesRun, TheDryProductionTrajectoryOfStagesBeforeTheSeparateScriptIsHeld) {
    SKIP_WITHOUT_BASH();
    Fake fake;
    Written w = written(fake, stagesOf({md("eq", {{"production", Value(true)}, {"separate", Value("no")}}),
                                        md("p", {{"separate", Value("yes")}})}),
                        {{"dry_traj", Value(true)}});
    EXPECT_EQ(stagesOfPort(w.plan, "dry_trajectory"), list({"eq"}));
    const std::string text = readFile(w.main);
    const std::string guard = "if [ -n \"${STAGES_RAN:-}\" ] || dry_out_of_date " + name("dry-prod", "nc") + " " + name("eq", "out") +
                              "; then\n# Dry, imaged copy of the production trajectory (and its topology)\n";
    ASSERT_TRUE(contains(text, guard));
    EXPECT_LT(text.find(guard), text.find("if ! separate_done; then"));
    EXPECT_EQ(count(text, "cpptraj << EOF"), 1u);
    EXPECT_TRUE(contains(text, "mv -f " + name("dry-prod", "nc") + ".part " + name("dry-prod", "nc")));
    EXPECT_EQ(fake.bash(w.main), 75);
    EXPECT_EQ(fake.calls(), (std::vector<std::string>{"pmemd " + name("eq", "out"), copyCall(name("dry-prod", "nc"))}));
    EXPECT_EQ(fake.bash(w.separate), 0);
    EXPECT_EQ(fake.bash(w.main), 0);
    const std::size_t n = fake.calls().size();
    EXPECT_EQ(fake.bash(w.main), 0);  // complete: nothing is made again
    EXPECT_EQ(fake.calls().size(), n);
    fs::remove(w.folder / name("eq", "nc"));
    EXPECT_EQ(fake.bash(w.main), 0);
    EXPECT_EQ(fake.calls().size(), n);
}

// test_a_dry_copy_cut_off_while_written_never_counts_as_made
TEST(AmberStagesRun, ADryCopyCutOffWhileWrittenNeverCountsAsMade) {
    SKIP_WITHOUT_BASH();
    Fake fake;
    {  // a held copy: dry label hot on the stages before the separate script
        Written w = written(fake, stagesOf({md("heat1", {{"dry", Value("hot")}}), md("hold1", {{"dry", Value("hot")}}),
                                            md("relax1", {{"production", Value(true)}})}),
                            {{"waiting_exit", Value("file")}});
        const fs::path hot = w.folder / name("dry-hot", "nc");
        EXPECT_EQ(fake.bash(w.main, true), 1);
        EXPECT_FALSE(fs::exists(hot));
        EXPECT_EQ(readFile(w.folder / (name("dry-hot", "nc") + ".part")), "PARTIAL frames\n");
        EXPECT_EQ(fake.bash(w.separate), 0);
        const std::size_t n = fake.calls().size();
        EXPECT_EQ(fake.bash(w.main), 0);
        EXPECT_EQ(tail(fake.calls(), n), std::vector<std::string>{copyCall(name("dry-hot", "nc"))});
        EXPECT_EQ(readFile(hot).rfind("made from ", 0), 0u);
        EXPECT_FALSE(fs::exists(w.folder / (name("dry-hot", "nc") + ".part")));
    }
    fs::remove_all(fake.dir() / "plan");
    {  // a copy the separate script makes
        Written w = written(fake, stagesOf({md("eq"), md("heat1", {{"separate", Value("yes")}}),
                                            md("relax1", {{"separate", Value("yes")}, {"export", Value("yes")}, {"dry", Value("relax1")}})}),
                            {{"waiting_exit", Value("file")}, {"separate_production", Value(false)}});
        const fs::path pool = w.folder / name("dry-relax1", "nc");
        EXPECT_EQ(fake.bash(w.main), 0);
        EXPECT_EQ(fake.bash(w.separate, true), 1);
        EXPECT_FALSE(fs::exists(pool));
        EXPECT_EQ(fake.bash(w.main), 0);  // the separate script has not finished: still waiting
        EXPECT_TRUE(fs::exists(w.main + ".waiting"));
        std::vector<std::string> lines;
        const std::vector<wf::ScriptResult> results = wf::runJobs(w.plan.jobs(std::nullopt, true), fake.options(&lines));
        ASSERT_EQ(results.size(), 3u);
        EXPECT_EQ(results[0].job.role, "run");
        EXPECT_EQ(results[1].job.role, "run-separate");
        EXPECT_EQ(results[2].job.role, "run");
        for (const wf::ScriptResult& r : results) {
            EXPECT_EQ(r.state, wf::JobState::Ok);
        }
        EXPECT_EQ(readFile(pool).rfind("made from ", 0), 0u);
        EXPECT_FALSE(fs::exists(w.main + ".waiting"));
    }
}

// ---- the waiting exit: exit status 75, or exit 0 and <main script>.waiting ----------------------------------

wf::ScriptJob scriptJob(std::int64_t step, const std::string& title, const fs::path& path, const std::string& id,
                        std::vector<std::string> separate = {}, std::string role = "run", bool again = false,
                        std::vector<std::string> after = {}) {
    wf::ScriptJob job;
    job.nodeId = id;
    job.step = step;
    job.title = title;
    job.path = core::pathToUtf8(path);
    job.separate = std::move(separate);
    job.role = std::move(role);
    job.again = again;
    job.after = std::move(after);
    return job;
}

std::vector<wf::JobState> states(const std::vector<wf::ScriptResult>& results) {
    std::vector<wf::JobState> out;
    for (const wf::ScriptResult& r : results) {
        out.push_back(r.state);
    }
    return out;
}

TEST(AmberStagesRun, WaitingFileModeEndToEnd) {  // test_waiting_file_mode_end_to_end
    SKIP_WITHOUT_BASH();
    Fake fake;
    Written w = written(fake, anneal({{"cool1", {{"separate", Value("yes")}}}, {"relax1", {{"separate", Value("yes")}, {"dry", Value("relax1")}}}}),
                        {{"waiting_exit", Value("file")}});
    const fs::path flag = w.main + ".waiting";
    const wf::ScriptRun first = wf::runScript(w.main, fake.options());
    EXPECT_EQ(first.exitCode, 0);
    EXPECT_TRUE(fs::exists(flag));
    EXPECT_TRUE(contains(first.output, "WAITING: the separately run stages have not finished"));
    EXPECT_TRUE(contains(readFile(flag), "bash " + name("amber-prod", "sh")));
    EXPECT_EQ(fake.calls(), pmemdCalls({"heat1", "hold1"}));
    // the runner: exit 0 with the file present is waiting, like 75, and the steps after it do not start
    std::vector<wf::ScriptJob> jobs = w.plan.jobs();
    ASSERT_EQ(jobs.size(), 1u);
    writeFile(fake.dir() / "after.sh", "cd \"$(dirname \"$0\")\"\ntouch ran-after\n");
    jobs.push_back(scriptJob(2, "after", fake.dir() / "after.sh", "after", {}, "run", false, {"md"}));
    std::vector<std::string> lines;
    std::vector<wf::ScriptResult> results = wf::runJobs(jobs, fake.options(&lines));
    EXPECT_EQ(states(results), (std::vector<wf::JobState>{wf::JobState::Waiting, wf::JobState::Skipped}));
    EXPECT_EQ(results[0].message, "waiting for a separately run script: " + name("amber-prod", "sh"));
    EXPECT_TRUE(fs::exists(flag));
    EXPECT_FALSE(fs::exists(fake.dir() / "ran-after"));
    EXPECT_TRUE(wf::anyWaiting(results));
    // with the separate script asked for, it runs next, then the main script again: complete, it removes the file
    const std::vector<wf::ScriptJob> all = w.plan.jobs(std::nullopt, true);
    ASSERT_EQ(all.size(), 3u);
    EXPECT_EQ(std::make_pair(all[0].role, all[0].again), std::make_pair(std::string("run"), false));
    EXPECT_EQ(std::make_pair(all[1].role, all[1].again), std::make_pair(std::string("run-separate"), false));
    EXPECT_EQ(std::make_pair(all[2].role, all[2].again), std::make_pair(std::string("run"), true));
    results = wf::runJobs(all, fake.options());
    EXPECT_EQ(states(results), (std::vector<wf::JobState>(3, wf::JobState::Ok)));
    for (const wf::ScriptResult& r : results) {
        EXPECT_EQ(r.returnCode, std::optional<int>(0));
    }
    EXPECT_TRUE(fs::exists(w.folder / name("dry-relax1", "nc")));
    EXPECT_FALSE(fs::exists(flag));
    // the main script again by hand: complete, it exits 0 without the file; the runner says ok
    EXPECT_EQ(fake.bash(w.main), 0);
    EXPECT_FALSE(fs::exists(flag));
    results = wf::runJobs(w.plan.jobs(), fake.options());
    EXPECT_EQ(states(results), std::vector<wf::JobState>{wf::JobState::Ok});
}

// test_a_run_with_the_separate_scripts_runs_the_main_script_again (both waiting modes)
TEST(AmberStagesRun, ARunWithTheSeparateScriptsRunsTheMainScriptAgain) {
    SKIP_WITHOUT_BASH();
    for (const char* mode : {"status", "file"}) {
        Fake fake;
        wf::Plan plan = planOf({node("a", "amber-md", 1,
                                     Table{{"engine", Value("pmemd")}, {"dry_pdb", Value(false)}, {"waiting_exit", Value(mode)},
                                           {"stages", Value(stagesOf({md("eq"), md("prod", {{"production", Value(true)}}), md("post")}))}},
                                     Table{{"topology", Value(fake.input("sys.parm7"))}, {"coordinates", Value(fake.input("sys.rst7"))}}),
                                node("b", "amber-md", 2,
                                     Table{{"engine", Value("pmemd")}, {"dry_pdb", Value(false)}, {"stages", Value(stagesOf({minimisation("min")}))}})},
                               {edge("a", "topology", "b", "topology"), edge("a", "restart", "b", "coordinates")},
                               core::pathToUtf8(fake.dir() / "plan"));
        plan.write();
        const std::string main = core::pathToUtf8(fake.dir() / "plan" / "01_amber-md" / name("amber-md", "sh"));
        const std::vector<wf::ScriptJob> jobs = plan.jobs(std::nullopt, true);
        ASSERT_EQ(jobs.size(), 4u);
        const std::vector<std::tuple<std::string, std::string, bool>> want{
            {"a", "run", false}, {"a", "run-separate", false}, {"a", "run", true}, {"b", "run", false}};
        for (std::size_t k = 0; k < 4; ++k) {
            EXPECT_EQ(std::make_tuple(jobs[k].nodeId, jobs[k].role, jobs[k].again), want[k]) << mode;
        }
        EXPECT_EQ(jobs[3].after, list({"a"}));
        std::vector<std::string> lines;
        std::vector<wf::ScriptResult> results = wf::runJobs(jobs, fake.options(&lines));
        EXPECT_EQ(states(results), std::vector<wf::JobState>(4, wf::JobState::Ok)) << mode;
        std::vector<std::string> want2 = pmemdCalls({"eq", "prod", "post"});
        want2.push_back("pmemd " + name("min", "out", 2));
        EXPECT_EQ(fake.calls(), want2) << mode;
        EXPECT_FALSE(fs::exists(main + ".waiting"));
        EXPECT_TRUE(std::any_of(lines.begin(), lines.end(), [](const std::string& l) {
            return contains(l, "the work before them is not run again");
        }));
        // complete: neither the separate script nor the main script is run a second time
        lines.clear();
        results = wf::runJobs(plan.jobs(std::nullopt, true), fake.options(&lines));
        EXPECT_EQ(states(results), std::vector<wf::JobState>(4, wf::JobState::Ok));
        EXPECT_EQ(fake.calls().size(), 4u);
        EXPECT_TRUE(std::any_of(lines.begin(), lines.end(), [](const std::string& l) { return contains(l, "has already finished"); }));
        EXPECT_TRUE(std::any_of(lines.begin(), lines.end(), [](const std::string& l) {
            return contains(l, "not run again (it found its separately run scripts finished and ran to its end)");
        }));
    }
}

TEST(AmberStagesRun, TheMainScriptRunAgainDecidesWhetherItsStepWaits) {  // test_the_main_script_run_again_decides_...
    SKIP_WITHOUT_BASH();
    TempDir tmp;
    const fs::path sep = tmp / "a-prod.sh";
    writeFile(sep, "cd \"$(dirname \"$0\")\"\necho prod >> ran.txt\n");  // does not make what the main script waits for
    writeFile(tmp / "a.sh", "cd \"$(dirname \"$0\")\"\necho main >> ran.txt\nif [ ! -f prod.done ]; then exit 75; fi\n");
    writeFile(tmp / "b.sh", "cd \"$(dirname \"$0\")\"\necho b >> ran.txt\n");
    const std::vector<std::string> separate{core::pathToUtf8(sep)};
    wf::RunnerOptions options;
    options.shellEnvironment = wf::ShellEnvironment::Never;
    std::vector<wf::ScriptResult> results = wf::runJobs(
        {scriptJob(1, "a", tmp / "a.sh", "a", separate), scriptJob(1, "a", sep, "a", separate, "run-separate"),
         scriptJob(1, "a", tmp / "a.sh", "a", separate, "run", true), scriptJob(2, "b", tmp / "b.sh", "b", {}, "run", false, {"a"})},
        options);
    EXPECT_EQ(states(results), (std::vector<wf::JobState>{wf::JobState::Ok, wf::JobState::Ok, wf::JobState::Waiting, wf::JobState::Skipped}));
    EXPECT_EQ(readFile(tmp / "ran.txt"), "main\nprod\nmain\n");
    // a main script written before the waiting check (it cannot tell): not run a second time, as before
    writeFile(tmp / "old.sh", "cd \"$(dirname \"$0\")\"\necho old >> ran.txt\n");
    std::vector<std::string> lines;
    options.onLine = [&lines](const std::string& line) { lines.push_back(line); };
    results = wf::runJobs({scriptJob(1, "a", tmp / "old.sh", "a", separate), scriptJob(1, "a", sep, "a", separate, "run-separate"),
                           scriptJob(1, "a", tmp / "old.sh", "a", separate, "run", true)},
                          options);
    EXPECT_EQ(states(results), std::vector<wf::JobState>(3, wf::JobState::Ok));
    const std::string ran = readFile(tmp / "ran.txt");
    EXPECT_EQ(ran.substr(ran.size() - 14), "main\nold\nprod\n");
    EXPECT_TRUE(std::any_of(lines.begin(), lines.end(), [](const std::string& l) { return contains(l, "written by an older MDBridge"); }));
}

// test_the_master_script_stops_after_a_step_that_waits_with_exit_0
TEST(AmberStagesRun, TheMasterScriptStopsAfterAStepThatWaitsWithExit0) {
    SKIP_WITHOUT_BASH();
    Fake fake;
    const auto planWith = [&fake](const char* mode, const std::string& root) {
        return planOf({node("a", "amber-md", 1,
                            Table{{"engine", Value("pmemd")}, {"dry_pdb", Value(false)}, {"waiting_exit", Value(mode)},
                                  {"stages", Value(stagesOf({md("eq"), md("prod", {{"production", Value(true)}})}))}},
                            Table{{"topology", Value(fake.input("sys.parm7"))}, {"coordinates", Value(fake.input("sys.rst7"))}}),
                       node("b", "amber-md", 2,
                            Table{{"engine", Value("pmemd")}, {"dry_pdb", Value(false)}, {"stages", Value(stagesOf({minimisation("min")}))}})},
                      {edge("a", "topology", "b", "topology"), edge("a", "restart", "b", "coordinates")}, root);
    };
    wf::Plan plan = planWith("file", core::pathToUtf8(fake.dir() / "plan"));
    const wf::WriteReport report = plan.write();
    const wf::ScriptRun run = wf::runScript(report.master, fake.options());
    EXPECT_EQ(run.exitCode, 0);
    EXPECT_TRUE(contains(run.output, "WAITING: 01_amber-md/" + name("amber-md", "sh") + " waits for its separately run script"));
    EXPECT_EQ(fake.calls(), pmemdCalls({"eq"}));  // step 02 did not start
    EXPECT_EQ(count(readFile(report.master), ".waiting"), 1u);  // only step 01 waits that way
    // the status mode (the default) leaves the master script as it was
    wf::Plan plan2 = planWith("status", core::pathToUtf8(fake.dir() / "plan2"));
    EXPECT_FALSE(contains(readFile(plan2.write().master), ".waiting"));
}

TEST(AmberStagesRun, RunnerTreatsExit0WithTheWaitingFileAsWaiting) {  // test_runner_treats_exit_0_with_the_waiting_file_...
    SKIP_WITHOUT_BASH();
    TempDir tmp;
    const fs::path sep = tmp / "a-prod.sh";
    writeFile(sep, "cd \"$(dirname \"$0\")\"\ntouch prod.done\n");
    writeFile(tmp / "a.sh", "cd \"$(dirname \"$0\")\"\nrm -f a.sh.waiting\n"
                            "if [ ! -f prod.done ]; then echo waiting > a.sh.waiting; exit 0; fi\nrm -f a.sh.waiting\n");
    writeFile(tmp / "b.sh", "cd \"$(dirname \"$0\")\"\ntouch b.ran\n");
    const std::vector<std::string> separate{core::pathToUtf8(sep)};
    const wf::ScriptJob a = scriptJob(1, "a", tmp / "a.sh", "a", separate);
    const wf::ScriptJob b = scriptJob(2, "b", tmp / "b.sh", "b", {}, "run", false, {"a"});
    std::vector<std::string> lines;
    wf::RunnerOptions options;
    options.shellEnvironment = wf::ShellEnvironment::Never;
    options.onLine = [&lines](const std::string& line) { lines.push_back(line); };
    std::vector<wf::ScriptResult> results = wf::runJobs({a, b}, options);
    EXPECT_EQ(states(results), (std::vector<wf::JobState>{wf::JobState::Waiting, wf::JobState::Skipped}));
    EXPECT_TRUE(std::any_of(lines.begin(), lines.end(), [](const std::string& l) {
        return contains(l, "not started (step 01 waits for a separately run script)");
    }));
    EXPECT_FALSE(fs::exists(tmp / "b.ran"));
    results = wf::runJobs({a, scriptJob(1, "a", sep, "a", separate, "run-separate"), b}, options);
    EXPECT_EQ(states(results), std::vector<wf::JobState>(3, wf::JobState::Ok));
    EXPECT_TRUE(fs::exists(tmp / "b.ran"));
    results = wf::runJobs({a, b}, options);  // finished: the script removes its file
    EXPECT_EQ(states(results), std::vector<wf::JobState>(2, wf::JobState::Ok));
    EXPECT_FALSE(fs::exists(tmp / "a.sh.waiting"));
    // a stale file beside a script that exits 75 instead (written again in that mode) does not make it wait
    writeFile(tmp / "c.sh", "cd \"$(dirname \"$0\")\"\nif [ ! -f prod.done ]; then exit 75; fi\n");
    writeFile(tmp / "c.sh.waiting", "old\n");
    results = wf::runJobs({scriptJob(1, "c", tmp / "c.sh", "c", separate)}, options);
    EXPECT_EQ(states(results), std::vector<wf::JobState>{wf::JobState::Ok});
}

TEST(AmberStagesRun, GromacsWaitsWithExit0AndItsFile) {  // test_gromacs_waits_with_exit_0_and_its_file
    SKIP_WITHOUT_BASH();
    Fake fake;
    wf::Plan plan = planOf({node("g", "gromacs", 2, Table{{"convert", Value("none")}, {"gpu", Value(false)}, {"waiting_exit", Value("file")}},
                                 Table{{"topology", Value(fake.input("sys.top"))}, {"coordinates", Value(fake.input("sys.gro"))}})},
                           {}, core::pathToUtf8(fake.dir() / "plan"));
    plan.write();
    const fs::path folder = fake.dir() / "plan" / "02_gromacs";
    const std::string main = core::pathToUtf8(folder / name("gromacs", "sh", 2));
    const std::string prod = core::pathToUtf8(folder / name("gromacs-prod", "sh", 2));
    EXPECT_EQ(fake.bash(main), 0);
    EXPECT_TRUE(fs::exists(main + ".waiting"));
    EXPECT_EQ(states(wf::runJobs(plan.jobs(), fake.options())), std::vector<wf::JobState>{wf::JobState::Waiting});
    EXPECT_EQ(fake.bash(prod), 0);
    EXPECT_EQ(fake.bash(main), 0);
    EXPECT_FALSE(fs::exists(main + ".waiting"));
    EXPECT_EQ(states(wf::runJobs(plan.jobs(), fake.options())), std::vector<wf::JobState>{wf::JobState::Ok});
}

TEST(AmberStagesRun, StartingFilesInAFolderWithSpacesRun) {  // test_starting_files_in_a_folder_with_spaces_run
    SKIP_WITHOUT_BASH();
    Fake fake;
    const fs::path folder = fake.dir() / "my system";
    fs::create_directories(folder);
    writeFile(folder / "sys 1.parm7", "x\n");
    writeFile(folder / "sys 1.rst7", "x\n");
    for (const char* ref : {"previous", "initial"}) {
        fake.clearCalls();
        const std::string root = core::pathToUtf8(fake.dir() / ("plan " + std::string(ref)));
        wf::Plan plan = planOf({node("md", "amber-md", 1,
                                     Table{{"engine", Value("pmemd")}, {"dry_pdb", Value(false)}, {"restraint_ref", Value(ref)},
                                           {"stages", Value(stagesOf({minimisation("min", {{"posres", Value(true)}}), md("eq")}))}},
                                     Table{{"topology", Value(core::pathToUtf8(folder / "sys 1.parm7"))},
                                           {"coordinates", Value(core::pathToUtf8(folder / "sys 1.rst7"))}})},
                               {}, root);
        ASSERT_TRUE(plan.at("md").ok());
        plan.write();
        EXPECT_EQ(fake.bash(root + "/01_amber-md/" + name("amber-md", "sh")), 0) << ref;
        EXPECT_EQ(fake.calls(), pmemdCalls({"min", "eq"})) << ref;
    }
}

// test_scripts_run_by_mdatk_have_mdatk_local (test_workflows.py): every script the runner starts gets MDATK_LOCAL=1
TEST(AmberStagesRun, ScriptsRunByMdbridgeHaveMdatkLocal) {
    SKIP_WITHOUT_BASH();
    TempDir tmp;
    writeFile(tmp / "env.sh", "echo \"local=${MDATK_LOCAL:-unset}\"\n");
    wf::RunnerOptions options;
    options.shellEnvironment = wf::ShellEnvironment::Never;
    options.environment = wf::Environment{{"PATH", "/usr/bin:/bin"}};
    EXPECT_EQ(wf::runScript(core::pathToUtf8(tmp / "env.sh"), options).output, "local=1");
    // the separate script's conda lines run only with MDATK_LOCAL: run by MDBridge they stop the script (no such
    // environment) before its first stage; run without it (a cluster job) the script reaches pmemd, which stops
    // as the main script has not made its starting restart
    Fake fake;
    Written w = written(fake, stagesOf({md("eq"), md("prod", {{"production", Value(true)}})}),
                        {{"conda_env", Value("nosuchenv")}});
    const wf::ScriptRun local = wf::runScript(w.separate, fake.options());
    EXPECT_NE(local.exitCode, 0);
    EXPECT_FALSE(contains(local.output, "pmemd: no coordinates")) << local.output;
    const std::optional<std::string> bash = core::process::which("bash");
    ASSERT_TRUE(bash);
    core::process::RunOptions plainOptions;
    plainOptions.environment = fake.environment();
    plainOptions.workingDirectory = w.folder;
    std::string output;
    plainOptions.onOutput = [&output](std::string_view chunk) { output.append(chunk); };
    plainOptions.onError = [&output](std::string_view chunk) { output.append(chunk); };
    const core::process::Result plain = core::process::run({*bash, w.separate}, plainOptions);
    EXPECT_NE(plain.exitCode, 0);
    EXPECT_TRUE(contains(output, "pmemd: no coordinates")) << output;
    EXPECT_FALSE(contains(output, "conda")) << output;
}

#endif  // _WIN32

}  // namespace
