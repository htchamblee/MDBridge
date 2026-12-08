// The plan engine (src/workflow/plan.cpp, context.cpp) with C++ stub generators: the step context,
// graph edits, resolution, writing, the master script and summary, templates, the stand-alone
// wizard's plans, tool overrides, the runner's view of a plan, and MDBridge's fixes WG-02, WG-03,
// WG-14, WG-15 and WP-01 ... WP-03 (docs/DIFFERENCES.md "Workflow: the plan engine"). The tests named
// after MDATK's are the counterparts of tests/test_workflows.py (v0.0.4.1) that the engine alone
// decides; the generator cases are test_plan_cases.cpp.

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "../core/test_support.hpp"
#include "mdbridge/core/citations.hpp"
#include "mdbridge/core/naming.hpp"
#include "mdbridge/core/ntpath.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace {

namespace fs = std::filesystem;
namespace wf = mdbridge::workflow;
namespace core = mdbridge::core;
using core::Table;
using core::Value;
using mdbridge::test::readFile;
using mdbridge::test::TempDir;

constexpr const char* kStamp = "20261015-1432";

// A path as the plan writes it: UTF-8 with '/' (generic form on Windows).
std::string generic(const fs::path& path) {
    std::string text = core::pathToUtf8(path);
    std::replace(text.begin(), text.end(), '\\', '/');
    return text;
}

core::Port port(std::string name, std::string label, std::vector<std::string> kinds, bool optional = false,
                bool multiple = false) {
    core::Port p;
    p.name = std::move(name);
    p.label = std::move(label);
    p.kinds = std::move(kinds);
    p.optional = optional;
    p.multiple = multiple;
    return p;
}

wf::PortValue value(std::vector<std::string> paths, std::string kind) {
    wf::PortValue v;
    v.paths = std::move(paths);
    v.kind = std::move(kind);
    return v;
}

std::string script(const wf::StepContext& ctx, std::string_view title, const std::vector<std::string>& body) {
    std::string text = "#!/bin/bash\n# " + std::string(title) + "\n# Project " + ctx.project + ", step " +
                       core::stepLabel(ctx.step) + " - written by MDBridge test on " + ctx.today + ".\n\nset -eo pipefail\n" +
                       "cd \"$(dirname \"$0\")\"\n";
    for (const std::string& line : body) {
        text += line + "\n";
    }
    return text;
}

const Value* setting(const Table& s, std::string_view key) {
    for (const auto& [k, v] : s) {
        if (k == key) {
            return &v;
        }
    }
    return nullptr;
}

// ---- stub generators (the amber template's step types, with MDATK's ports) ----------------------------

class StubBuild : public wf::Generator {
public:
    StubBuild() : Generator("amber-build") {}
    std::vector<core::Port> inputPorts(const Table&) const override {
        return {port("structure", "Starting structure (PDB)", {"pdb"})};
    }
    std::vector<core::Port> outputPorts(const Table&) const override {
        return {port("topology", "Topology (parm7)", {"parm7"}), port("coordinates", "Coordinates (rst7)", {"rst7"}),
                port("pdb", "Solvated PDB", {"pdb"})};
    }
    wf::PortValues outputValues(const Table&, const wf::StepContext& ctx) const override {
        return {{"topology", value({ctx.own("parmed", "parm7")}, "parm7")},
                {"coordinates", value({ctx.own("tleap", "rst7")}, "rst7")},
                {"pdb", value({ctx.own("tleap", "pdb")}, "pdb")}};
    }
    std::vector<wf::GeneratedFile> generate(const Table&, const wf::StepContext& ctx) const override {
        return {{ctx.name("tleap", "leap"), "source leaprc.RNA.OL3\nmol = loadpdb " + ctx.inp("structure"), "input", "tleap input"},
                {ctx.name("amber-build", "sh"), script(ctx, "Amber system build", {"tleap -f " + ctx.name("tleap", "leap")}),
                 "run", "runs tleap"}};
    }
    std::vector<std::string> resources(const Table&) const override { return {"ambertools", "ambertools"}; }
};

class StubRestraints : public wf::Generator {
public:
    StubRestraints() : Generator("amber-restraints") {}
    wf::PortValues outputValues(const Table&, const wf::StepContext& ctx) const override {
        return {{"restraints", value({ctx.own("helix", "dist")}, "dist")}};
    }
    std::vector<wf::GeneratedFile> generate(const Table&, const wf::StepContext& ctx) const override {
        return {{ctx.name("helix", "py"), "print('helix')\n", "helper", ""},
                {ctx.name("amber-restraints", "sh"), script(ctx, "Helix restraints", {"python3 " + ctx.name("helix", "py")}),
                 "run", ""}};
    }
};

class StubMd : public wf::Generator {
public:
    StubMd() : Generator("amber-md") {}
    std::vector<core::Port> outputPorts(const Table&) const override {
        return {port("topology", "Topology", {"parm7"}), port("restart", "Restart", {"rst7"}),
                port("trajectory", "Trajectory", {"nc"}, false, true)};
    }
    std::vector<wf::Issue> check(const Table&, const wf::StepContext&) const override {
        return {wf::makeIssue(wf::kInfo, "no environment setup", {"env_setup"})};
    }
    wf::PortValues outputValues(const Table&, const wf::StepContext& ctx) const override {
        wf::PortValues out;
        if (const wf::PortValue* top = ctx.value("topology")) {
            out.emplace_back("topology", value(top->paths, "parm7"));
        }
        out.emplace_back("restart", value({ctx.own("prod", "rst7")}, "rst7"));
        out.emplace_back("trajectory", value({ctx.own("prod", "nc")}, "nc"));
        return out;
    }
    std::vector<wf::GeneratedFile> generate(const Table&, const wf::StepContext& ctx) const override {
        return {{ctx.name("min1", "in"), "minimisation\n", "input", ""},
                {ctx.name("amber-md", "sh"),
                 script(ctx, "Amber MD", {"TOP=\"" + ctx.inp("topology") + "\"", "pmemd -c " + ctx.inp("coordinates")}), "run", ""},
                {ctx.name("amber-prod", "sh"), script(ctx, "Amber production", {"pmemd -c prod.rst7"}), "run-separate", ""}};
    }
    std::vector<std::string> resources(const Table&) const override { return {"ambertools"}; }
};

class StubAnalysis : public wf::Generator {
public:
    StubAnalysis() : Generator("mdatk") {}
};

std::shared_ptr<wf::Generators> stubRegistry() {
    auto registry = std::make_shared<wf::Generators>();
    registry->add(std::make_shared<StubBuild>());
    registry->add(std::make_shared<StubRestraints>());
    registry->add(std::make_shared<StubMd>());
    registry->add(std::make_shared<StubAnalysis>());
    registry->add(std::make_shared<wf::Generator>("note"));
    registry->add(std::make_shared<wf::Generator>("vmd"));
    return registry;
}

wf::PlanOptions options(const wf::Generators& registry, std::string root = {}) {
    wf::PlanOptions o;
    o.root = std::move(root);
    o.generators = &registry;
    return o;
}

std::vector<std::string> messages(const wf::ResolvedStep& step, std::string_view level = {}) {
    std::vector<std::string> out;
    for (const wf::Issue& i : step.issues) {
        if (level.empty() || i.level == level) {
            out.push_back(i.message);
        }
    }
    return out;
}

bool anyContains(const std::vector<std::string>& items, std::string_view part) {
    return std::any_of(items.begin(), items.end(), [&](const std::string& s) { return s.find(part) != std::string::npos; });
}

std::size_t indexOf(const std::vector<std::string>& items, const std::string& item) {
    return static_cast<std::size_t>(std::find(items.begin(), items.end(), item) - items.begin());
}

core::PlanNode planNode(std::string id, std::string tool, std::int64_t step, Table files = {}) {
    core::PlanNode n;
    n.id = std::move(id);
    n.tool = std::move(tool);
    n.step = step;
    n.files = std::move(files);
    return n;
}

core::PlanEdge edge(std::string s, std::string o, std::string t, std::string i) {
    core::PlanEdge e;
    e.source = std::move(s);
    e.output = std::move(o);
    e.target = std::move(t);
    e.input = std::move(i);
    return e;
}

// The amber template with a structure file chosen for the build (MDATK's test plans).
core::WorkflowParams amberPlan(const wf::Generators& registry, const std::string& structure = "/data/model.pdb") {
    core::WorkflowParams w;
    w.project_name = "apt1";
    w.stamp = kStamp;
    wf::applyTemplate(w, "amber", 40.0, 40.0, &registry);
    w.nodes[0].files = Table{{"structure", structure}};
    return w;
}

// ---- the step context ----------------------------------------------------------------------------------

TEST(StepContext, NamingConvention) {  // test_naming_convention (the context's part)
    const wf::StepContext ctx("my apt 1", 3, kStamp, "amber-build");
    EXPECT_EQ(ctx.project, "my-apt-1");
    EXPECT_EQ(ctx.folder, "03_amber-build");
    EXPECT_EQ(ctx.name("tleap", "parm7"), "my-apt-1_03_tleap_20261015-1432.parm7");
    EXPECT_EQ(ctx.own("tleap", "parm7"), "03_amber-build/my-apt-1_03_tleap_20261015-1432.parm7");
    EXPECT_EQ(ctx.fromOwn("x.in"), "03_amber-build/x.in");
    const wf::StepContext flat("apt1", 3, "", "amber-build", {}, "", false);
    EXPECT_EQ(flat.folder, "");
    EXPECT_EQ(flat.own("tleap", "parm7"), "apt1_03_tleap.parm7");
    EXPECT_EQ(flat.fromOwn("x.in"), "x.in");
}

TEST(StepContext, InputsAsSeenFromTheStepFolder) {
    TempDir tmp;
    mdbridge::test::writeFile(tmp / "real.parm7", "x");
    wf::PortValues inputs{{"topology", value({"01_amber-build/a.parm7"}, "parm7")},
                          {"coordinates", value({"/abs/c.rst7"}, "rst7")},
                          {"trajectory", value({"03_amber-md/a.nc", "03_amber-md/b.nc"}, "nc")},
                          {"empty", value({}, "pdb")},
                          {"real", value({generic(tmp / "real.parm7")}, "parm7")},
                          {"real_rel", value({"real.parm7"}, "parm7")}};
    inputs[0].second.data = Table{{"nbfix", true}};
    inputs[0].second.sourceLabel = "01 · Amber · system build";
    const wf::StepContext ctx("apt1", 3, kStamp, "amber-md", inputs, generic(tmp.path()));
    EXPECT_EQ(ctx.inp("topology"), "../01_amber-build/a.parm7");
    EXPECT_EQ(ctx.inp("coordinates"), "/abs/c.rst7");
    EXPECT_EQ(ctx.inps("trajectory"), (std::vector<std::string>{"a.nc", "b.nc"}));
    EXPECT_EQ(ctx.inp("nothing"), "");
    EXPECT_TRUE(ctx.inps("nothing").empty());
    EXPECT_TRUE(ctx.has("topology"));
    EXPECT_FALSE(ctx.has("empty"));
    EXPECT_NE(ctx.value("empty"), nullptr);
    EXPECT_EQ(ctx.data("topology"), (Table{{"nbfix", true}}));
    EXPECT_TRUE(ctx.data("nothing").empty());
    EXPECT_EQ(ctx.sourceLabel("topology"), "01 · Amber · system build");
    EXPECT_EQ(ctx.abspath("01_amber-build/a.parm7"), generic(tmp.path()) + "/01_amber-build/a.parm7");
    EXPECT_EQ(ctx.existing("topology"), "");  // not on disk
    EXPECT_EQ(ctx.existing("real"), generic(tmp / "real.parm7"));
    EXPECT_EQ(ctx.existing("real_rel"), generic(tmp.path()) + "/real.parm7");
    EXPECT_EQ(ctx.rel(""), "");
    EXPECT_EQ(ctx.rel("03_amber-md/x"), "x");
    EXPECT_EQ(ctx.rel("x"), "../x");
    const wf::StepContext flat("apt1", 3, kStamp, "amber-md", inputs, "", false);
    EXPECT_EQ(flat.inp("topology"), "01_amber-build/a.parm7");
}

TEST(Generators, RegistryAddsAndReplaces) {
    wf::Generators registry;
    EXPECT_EQ(registry.find("vmd"), nullptr);
    auto first = std::make_shared<wf::Generator>("vmd");
    registry.add(first);
    registry.add(std::make_shared<StubMd>());
    EXPECT_EQ(registry.find("vmd"), first.get());
    auto second = std::make_shared<wf::Generator>("vmd");
    registry.add(second);
    EXPECT_EQ(registry.find("vmd"), second.get());
    EXPECT_EQ(registry.names(), (std::vector<std::string>{"vmd", "amber-md"}));
    EXPECT_THROW(registry.add(nullptr), std::invalid_argument);
    // the base generator: the schema's ports and the description's first sentence
    EXPECT_EQ(second->inputPorts({}).size(), core::stepType("vmd").inputs.size());
    const std::string& description = core::stepType("vmd").description;
    EXPECT_EQ(second->describe({}), description.substr(0, description.find('.')));
}

// ---- graph edits ----------------------------------------------------------------------------------------

TEST(PlanGraph, ConnectValidationAndOrder) {  // test_connect_validation_and_order
    auto registry = stubRegistry();
    core::WorkflowParams w;
    const core::PlanNode md = wf::addNode(w, "amber-md");
    const core::PlanNode b = wf::addNode(w, "amber-build");
    const core::PlanNode vmd = wf::addNode(w, "vmd");
    try {
        wf::connect(w, b.id, "coordinates", md.id, "topology", registry.get());
        FAIL() << "connected coordinates to a topology";
    } catch (const std::invalid_argument& e) {
        EXPECT_EQ(std::string(e.what()), "Topology (parm7) accepts Amber topology, not Amber coordinates / restart");
    }
    wf::connect(w, b.id, "topology", md.id, "topology", registry.get());
    wf::connect(w, b.id, "topology", md.id, "topology", registry.get());  // replaces, no duplicate
    EXPECT_EQ(w.edges.size(), 1u);
    wf::connect(w, md.id, "trajectory", vmd.id, "trajectory", registry.get());
    const core::PlanNode md2 = wf::addNode(w, "amber-md");
    wf::connect(w, md.id, "restart", md2.id, "coordinates", registry.get());
    EXPECT_THROW(
        {
            try {
                wf::connect(w, md2.id, "restart", md.id, "coordinates", registry.get());
            } catch (const std::invalid_argument& e) {
                EXPECT_EQ(std::string(e.what()), "this connection would create a loop");
                throw;
            }
        },
        std::invalid_argument);
    EXPECT_THROW(wf::connect(w, md.id, "restart", md.id, "coordinates", registry.get()), std::invalid_argument);
    EXPECT_THROW(wf::connect(w, md.id, "nothing", md2.id, "coordinates", registry.get()), std::out_of_range);
    EXPECT_THROW(wf::connect(w, "zz", "restart", md2.id, "coordinates", registry.get()), std::out_of_range);
    const wf::Plan plan(w, options(*registry));
    const auto& order = plan.order();
    EXPECT_LT(indexOf(order, b.id), indexOf(order, md.id));
    EXPECT_LT(indexOf(order, md.id), indexOf(order, vmd.id));
    EXPECT_LT(indexOf(order, md.id), indexOf(order, md2.id));
}

TEST(PlanGraph, NodeIdsStepNumbersAndRemoval) {
    core::WorkflowParams w;
    EXPECT_EQ(wf::nextStep(w), 1);
    EXPECT_EQ(wf::newNodeId(w), "n1");
    const core::PlanNode a = wf::addNode(w, "amber-build", 10.0, 20.0);
    const core::PlanNode note = wf::addNode(w, "note");
    const core::PlanNode c = wf::addNode(w, "amber-md", 40.0, 40.0, 7, "MD");
    EXPECT_EQ(a.step, 1);
    EXPECT_EQ(note.step, 0);  // no files: no number
    EXPECT_EQ(c.step, 7);
    EXPECT_EQ(c.title, "MD");
    EXPECT_EQ(wf::nextStep(w), 8);
    EXPECT_EQ(w.nodes[0].settings, core::stepType("amber-build").normalise({}));
    w.edges.push_back(edge(a.id, "topology", c.id, "topology"));
    wf::removeNode(w, a.id);
    EXPECT_TRUE(w.edges.empty());
    EXPECT_EQ(wf::newNodeId(w), "n4");  // len(nodes) + 1 = 3 is taken
    EXPECT_THROW(wf::addNode(w, "nothing"), std::out_of_range);
}

TEST(PlanGraph, Templates) {
    const auto& templates = wf::planTemplates();
    std::vector<std::string> names;
    for (const auto& t : templates) {
        names.push_back(t.name);
    }
    EXPECT_EQ(names, (std::vector<std::string>{"amber", "farfar2-amber", "builder-amber", "cryoem-refine", "amber-gromacs"}));
    EXPECT_EQ(templates[0].label, "Amber RNA protocol: build → helix restraints → MD → analysis");
    auto registry = stubRegistry();
    core::WorkflowParams w;
    const auto added = wf::applyTemplate(w, "amber", 100.0, 200.0, registry.get());
    ASSERT_EQ(added.size(), 4u);
    EXPECT_EQ(added[1].x, 100.0 + 280.0);
    EXPECT_EQ(added[1].y, 200.0 + 190.0);
    EXPECT_EQ(added[3].step, 0);
    EXPECT_EQ(w.edges.size(), 6u);
    try {
        wf::applyTemplate(w, "nothing");
        FAIL();
    } catch (const std::out_of_range& e) {
        EXPECT_EQ(std::string(e.what()),
                  "unknown template 'nothing' (known: amber, farfar2-amber, builder-amber, cryoem-refine, amber-gromacs)");
    }
}

TEST(PlanGraph, WorkflowSavedInProject) {  // test_workflow_saved_in_project
    TempDir tmp;
    core::Project project;
    project.workflow.project_name = "apt1";
    const core::PlanNode b = wf::addNode(project.workflow, "amber-build", 40, 40, std::nullopt, {}, Table{{"mg_count", 4}});
    project.workflow.nodes.back().files = Table{{"structure", "inputs/model.pdb"}};
    const core::PlanNode f =
        wf::addNode(project.workflow, "input-file", 40, 40, std::nullopt, {}, Table{{"path", "maps/map.mrc"}, {"kind", "map"}});
    auto registry = stubRegistry();
    const core::PlanNode md = wf::addNode(project.workflow, "amber-md");
    wf::connect(project.workflow, b.id, "topology", md.id, "topology", registry.get());
    core::Table& vmd = wf::scratchNode(project.workflow, "vmd").settings;
    for (auto& [k, v] : vmd) {
        if (k == "rna_style") {
            v = Value("Tube");
        }
    }
    const fs::path path = tmp / "plan.mdatk.toml";
    core::saveProject(path, project);
    const core::Project loaded = core::loadProject(path);
    const Value* mg = setting(loaded.workflow.nodes[0].settings, "mg_count");
    ASSERT_NE(mg, nullptr);
    EXPECT_EQ(*mg->get<std::int64_t>(), 4);
    EXPECT_EQ(setting(loaded.workflow.nodes[1].settings, "path")->stringOr(), generic(tmp.path()) + "/maps/map.mrc");
    EXPECT_EQ(loaded.workflow.nodes[0].files.front().second.stringOr(), generic(tmp.path()) + "/inputs/model.pdb");
    ASSERT_EQ(loaded.workflow.edges.size(), 1u);
    ASSERT_EQ(loaded.workflow.scratch.size(), 1u);
    EXPECT_EQ(loaded.workflow.nodes[1].id, f.id);
    bool tube = false;
    for (const auto& [k, v] : loaded.workflow.scratch[0].settings) {
        tube = tube || (k == "rna_style" && v.stringOr() == "Tube");
    }
    EXPECT_TRUE(tube);
}

// ---- resolution -----------------------------------------------------------------------------------------

TEST(PlanResolve, CollisionsCyclesAndUnknownTools) {  // test_plan_collisions_cycles_and_unknown_tools
    auto registry = stubRegistry();
    core::WorkflowParams w;
    const core::PlanNode a = wf::addNode(w, "amber-md", 40, 40, 3);
    wf::addNode(w, "amber-md", 40, 40, 3);
    w.nodes.push_back(planNode("zz", "does-not-exist", 9));
    const wf::Plan plan(w, options(*registry));
    EXPECT_TRUE(anyContains(messages(plan.at(w.nodes[1].id), wf::kError), "same directory"));
    EXPECT_TRUE(anyContains(messages(plan.at("zz"), wf::kError), "unknown step type"));
    EXPECT_EQ(plan.at("zz").label, "09 · does-not-exist");
    core::WorkflowParams w2;
    const core::PlanNode x = wf::addNode(w2, "amber-md");
    const core::PlanNode y = wf::addNode(w2, "amber-md");
    w2.edges = {edge(x.id, "restart", y.id, "coordinates"), edge(y.id, "restart", x.id, "coordinates")};
    const wf::Plan plan2(w2, options(*registry));
    for (const std::string& id : {x.id, y.id}) {
        EXPECT_TRUE(anyContains(messages(plan2.at(id), wf::kError), "loop"));
        EXPECT_FALSE(plan2.at(id).ctx.has_value());
    }
    EXPECT_TRUE(plan2.order().empty());
    EXPECT_EQ(a.step, 3);
}

TEST(PlanResolve, AmberPlanChainsFileNames) {  // test_amber_plan_chains_file_names (the engine's part)
    mdbridge::test::FakeClock clock(mdbridge::test::localDateTime(2026, 10, 15, 14, 32, 0));
    auto registry = stubRegistry();
    core::WorkflowParams w = amberPlan(*registry);
    const wf::Plan plan(w, options(*registry, "/tmp/mdbridge-plan"));
    const wf::ResolvedStep& md = plan.at("n3");
    EXPECT_EQ(md.ctx->inp("topology"), "../01_amber-build/apt1_01_parmed_20261015-1432.parm7");
    EXPECT_EQ(md.ctx->inp("coordinates"), "../01_amber-build/apt1_01_tleap_20261015-1432.rst7");
    EXPECT_EQ(md.ctx->inp("restraints"), "../02_amber-restraints/apt1_02_helix_20261015-1432.dist");
    EXPECT_EQ(md.ctx->value("topology")->source, "n1");
    EXPECT_EQ(md.ctx->value("topology")->sourceLabel, "01 · Amber · system build");
    const wf::PortValue* traj = wf::findPort(md.outputs, "trajectory");
    ASSERT_NE(traj, nullptr);
    EXPECT_EQ(traj->paths, (std::vector<std::string>{"03_amber-md/apt1_03_prod_20261015-1432.nc"}));
    EXPECT_EQ(traj->source, "n3");
    EXPECT_EQ(plan.at("n4").label, "MDBridge analysis");  // RF-06
    // the root as the engine keeps it: absolute, with '/' (WP-03; on Windows the current drive comes first)
    EXPECT_EQ(plan.at("n1").ctx->root, fs::absolute("/tmp/mdbridge-plan").generic_string());
    EXPECT_EQ(plan.at("n1").ctx->today, "2026-10-15");
    EXPECT_EQ(plan.at("n1").ctx->mdbridge, "mdbridge");
    EXPECT_FALSE(plan.at("n1").ctx->preview);
}

// WG-17: a hand-picked file named by a Windows path (a drive or a share) cannot be opened by the
// step's script, which runs with bash on Linux or WSL: a warning names it, once per input. On Linux a
// hand-picked path is never one (a relative "C:/x" is a file in the current directory there).
TEST(PlanResolve, AWindowsPathInAScriptForLinuxIsAWarning) {
    auto registry = stubRegistry();
    core::WorkflowParams w;
    w.stamp = kStamp;
#ifdef _WIN32
    const std::vector<std::string> windowsPaths{"C:/data/sys.parm7", "\\\\server\\share\\sys.parm7", "//server/share/sys.parm7"};
#else
    const std::vector<std::string> windowsPaths;  // the plan reads every one of them as a relative path here
#endif
    int k = 0;
    for (const std::string& path : windowsPaths) {
        const std::string id = "r" + std::to_string(k++);
        w.nodes.push_back(planNode(id, "amber-restraints", k, Table{{"topology", path + ";" + path}}));
    }
    w.nodes.push_back(planNode("posix", "amber-restraints", 9, Table{{"topology", "/data/sys.parm7"}}));
    w.nodes.push_back(planNode("rel", "amber-restraints", 10, Table{{"topology", "C:/data/sys.parm7"}}));
    const wf::Plan plan(w, options(*registry));
    for (int n = 0; n < k; ++n) {
        const wf::ResolvedStep& step = plan.at("r" + std::to_string(n));
        int count = 0;
        for (const std::string& m : messages(step, wf::kWarning)) {
            if (m.find(wf::kWindowsPathWarning) == std::string::npos) continue;
            ++count;
            EXPECT_EQ(m.rfind("Topology", 0), 0u) << m;  // the port's label first
            EXPECT_TRUE(m.find("; copy the file next to the plan or give its Linux path") != std::string::npos) << m;
        }
        EXPECT_EQ(count, 1) << windowsPaths[static_cast<std::size_t>(n)];  // once per input
    }
#ifdef _WIN32
    // "/data/sys.parm7" is drive-relative on Windows: the plan makes it "D:/data/sys.parm7", a drive path
    EXPECT_TRUE(anyContains(messages(plan.at("posix"), wf::kWarning), std::string(wf::kWindowsPathWarning)));
#else
    EXPECT_FALSE(anyContains(messages(plan.at("posix"), wf::kWarning), std::string(wf::kWindowsPathWarning)));
    // relative on Linux: a file "C:/data/sys.parm7" below the current directory
    EXPECT_FALSE(anyContains(messages(plan.at("rel"), wf::kWarning), std::string(wf::kWindowsPathWarning)));
#endif
}

TEST(PlanResolve, HandPickedFiles) {
    TempDir tmp;
    mdbridge::test::writeFile(tmp / "a.pdb", "x");
    auto registry = stubRegistry();
    core::WorkflowParams w;
    w.stamp = kStamp;
    const std::string a = generic(tmp / "a.pdb");
    const std::string b = generic(tmp / "missing.pdb");
    w.nodes.push_back(planNode("b", "amber-build", 1, Table{{"structure", " " + a + " ;; " + b + "; "}}));
    w.nodes.push_back(planNode("r", "amber-restraints", 2, Table{{"topology", generic(tmp / "x.unknownext")}}));
    w.nodes.push_back(planNode("m", "amber-md", 3, Table{{"topology", "/x/t.parm7"}, {"coordinates", " "}}));
    w.edges.push_back(edge("b", "topology", "m", "topology"));
    const wf::Plan plan(w, options(*registry));
    const wf::PortValue* s = plan.at("b").ctx->value("structure");
    ASSERT_NE(s, nullptr);
    EXPECT_EQ(s->paths, (std::vector<std::string>{a, b}));
    EXPECT_EQ(s->kind, "pdb");
    EXPECT_EQ(s->source, "");
    EXPECT_EQ(s->sourceLabel, "chosen file");
    std::vector<std::string> warnings{"Starting structure (PDB): file not found (yet): " + b};
#ifdef _WIN32
    // WG-17: the temporary directory is a drive path on Windows
    warnings.push_back("Starting structure (PDB): " + std::string(wf::kWindowsPathWarning) + ": " + a +
                       "; copy the file next to the plan or give its Linux path");
#endif
    EXPECT_EQ(messages(plan.at("b"), wf::kWarning), warnings);
    // a kind the port does not take becomes the port's kind
    EXPECT_EQ(plan.at("r").ctx->value("topology")->kind, "parm7");
    // a connection wins over a chosen file; blank text is a value without paths
    const wf::ResolvedStep& m = plan.at("m");
    EXPECT_EQ(m.ctx->value("topology")->source, "b");
    EXPECT_TRUE(anyContains(messages(m, wf::kInfo), "the connected file is used; the hand-picked file is ignored"));
    ASSERT_NE(m.ctx->value("coordinates"), nullptr);
    EXPECT_TRUE(m.ctx->value("coordinates")->paths.empty());
    EXPECT_FALSE(m.ctx->has("coordinates"));
    // relative paths are taken against the current directory (MDATK: os.path.abspath)
    core::WorkflowParams w2;
    w2.nodes.push_back(planNode("b", "amber-build", 1, Table{{"structure", "rel/x.pdb"}}));
    const wf::Plan plan2(w2, options(*registry));
#ifdef _WIN32
    EXPECT_EQ(plan2.at("b").ctx->inp("structure"), core::ntpath::abspath("rel/x.pdb", core::currentDirectory()));
#else
    EXPECT_EQ(plan2.at("b").ctx->inp("structure"), core::posixpath::join(core::currentDirectory(), "rel/x.pdb"));
#endif
}

TEST(PlanResolve, StepTypeWithoutGenerator) {
    wf::Generators empty;
    core::WorkflowParams w;
    w.nodes.push_back(planNode("v", "vmd", 1));
    const wf::Plan plan(w, options(empty));
    EXPECT_TRUE(anyContains(messages(plan.at("v"), wf::kError),
                            "step type 'vmd' is not available: its generator is not loaded"));
    EXPECT_EQ(plan.at("v").inputPorts.size(), core::stepType("vmd").inputs.size());
}

// ---- generator failures (WP-01) ----------------------------------------------------------------------

class Throwing : public wf::Generator {
public:
    enum class Where { Ports, Check, Outputs, Generate };
    Throwing(std::string name, Where where) : Generator(std::move(name)), m_where(where) {}
    std::vector<core::Port> inputPorts(const Table& s) const override {
        if (m_where == Where::Ports) {
            throw std::runtime_error("gen.lua:3: ports broke");
        }
        return Generator::inputPorts(s);
    }
    std::vector<wf::Issue> check(const Table&, const wf::StepContext&) const override {
        if (m_where == Where::Check) {
            throw std::runtime_error("gen.lua:7: attempt to index a nil value");
        }
        return {wf::makeIssue(wf::kInfo, "checked")};
    }
    wf::PortValues outputValues(const Table&, const wf::StepContext& ctx) const override {
        if (m_where == Where::Outputs) {
            throw std::runtime_error("the generator ran out of time");
        }
        return {{"image", value({ctx.own("vmd", "png")}, "image")}};
    }
    std::vector<wf::GeneratedFile> generate(const Table&, const wf::StepContext& ctx) const override {
        if (m_where == Where::Generate) {
            throw std::runtime_error("gen.lua:12: bad file");
        }
        return {{ctx.name("vmd", "sh"), "#!/bin/bash\necho\n", "run", ""}};
    }

private:
    Where m_where;
};

TEST(PlanResolve, GeneratorErrorsAreTheStepsIssues) {
    for (const auto where : {Throwing::Where::Ports, Throwing::Where::Check, Throwing::Where::Outputs}) {
        wf::Generators registry;
        registry.add(std::make_shared<Throwing>("vmd", where));
        core::WorkflowParams w;
        w.nodes.push_back(planNode("v", "vmd", 1, Table{{"topology", "/x/t.parm7"}}));
        const wf::Plan plan(w, options(registry));
        const wf::ResolvedStep& v = plan.at("v");
        const std::vector<std::string> errors = messages(v, wf::kError);
        ASSERT_FALSE(errors.empty());
        EXPECT_EQ(errors.back().rfind("internal error while checking this step: ", 0), 0u) << errors.back();
        EXPECT_EQ(v.outputs.empty(), where != Throwing::Where::Ports);
        if (where == Throwing::Where::Outputs) {
            EXPECT_TRUE(anyContains(messages(v, wf::kInfo), "checked"));  // the check's issues stay
            EXPECT_EQ(errors.back(), "internal error while checking this step: the generator ran out of time");
        }
    }
}

TEST(PlanWrite, GeneratorFailureSkipsOnlyItsStep) {  // WP-01
    TempDir tmp;
    auto registry = stubRegistry();
    registry->add(std::make_shared<Throwing>("vmd", Throwing::Where::Generate));
    core::WorkflowParams w = amberPlan(*registry);
    w.nodes.push_back(planNode("v", "vmd", 5, Table{{"topology", "/x/t.parm7"}}));
    wf::Plan plan(w, options(*registry, generic(tmp.path())));
    const wf::WriteReport report = plan.write();
    ASSERT_EQ(report.skipped.size(), 1u);
    EXPECT_EQ(report.skipped[0].first, "v");
    EXPECT_EQ(report.skipped[0].second, "internal error while writing this step: gen.lua:12: bad file");
    EXPECT_TRUE(fs::exists(tmp / "01_amber-build/apt1_01_amber-build_20261015-1432.sh"));
    const std::string master = readFile(report.master);
    EXPECT_NE(master.find("# 05 · VMD · visualisation\n#   (not written: internal error while writing this step)\n"),
              std::string::npos)
        << master;
    const std::string summary = readFile(report.summary);
    EXPECT_NE(summary.find("- ERROR: internal error while writing this step: gen.lua:12: bad file"), std::string::npos);
    EXPECT_TRUE(plan.jobs(std::vector<std::string>{"v"}).empty());
}

// ---- writing ------------------------------------------------------------------------------------------

TEST(PlanWrite, MasterSummaryAndStamp) {  // test_plan_write_master_summary_and_stamp
    TempDir tmp;
    mdbridge::test::FakeClock clock(mdbridge::test::localDateTime(2026, 10, 15, 14, 32, 0));
    auto registry = stubRegistry();
    core::WorkflowParams w = amberPlan(*registry, generic(tmp / "model.pdb"));
    w.stamp.clear();
    const std::string root = generic(tmp / "plan");
    wf::Plan plan(w, options(*registry, root));
    EXPECT_EQ(plan.stamp(), kStamp);  // a new stamp from the clock
    const wf::WriteReport report = plan.write();
    EXPECT_EQ(report.newStamp, kStamp);
    EXPECT_EQ(plan.workflow().stamp, kStamp);
    const std::string master = readFile(report.master);
    std::vector<std::string> bash;
    for (const std::string& line : core::pythonSplitlines(master)) {
        if (line.rfind("bash ", 0) == 0) {
            bash.push_back(line);
        }
    }
    EXPECT_EQ(bash, (std::vector<std::string>{"bash \"01_amber-build/apt1_01_amber-build_20261015-1432.sh\"",
                                              "bash \"02_amber-restraints/apt1_02_amber-restraints_20261015-1432.sh\"",
                                              "bash \"03_amber-md/apt1_03_amber-md_20261015-1432.sh\""}));
    EXPECT_NE(master.find("#   run separately: bash 03_amber-md/apt1_03_amber-prod_20261015-1432.sh"), std::string::npos);
    EXPECT_NE(master.find("# Master script of plan apt1 - written by MDBridge "), std::string::npos);
    EXPECT_NE(master.find(" on 2026-10-15.\n"), std::string::npos);
    const std::string summary = readFile(report.summary);
    EXPECT_NE(summary.find("## 03 · Amber · MD stages"), std::string::npos);
    EXPECT_NE(summary.find("from 01 · Amber · system build"), std::string::npos);
    EXPECT_NE(summary.find("with time stamp `20261015-1432`."), std::string::npos);
    for (const std::string& p : report.written) {
        EXPECT_TRUE(fs::exists(core::pathFromUtf8(p))) << p;
    }
    EXPECT_EQ(report.master, root + "/apt1_00_plan_20261015-1432.sh");
    EXPECT_EQ(report.written.back(), report.summary);
#ifndef _WIN32
    const fs::path sh = tmp / "plan/03_amber-md/apt1_03_amber-md_20261015-1432.sh";
    const auto perms = fs::status(sh).permissions();
    EXPECT_EQ(perms & fs::perms::all, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                                          fs::perms::others_read | fs::perms::others_exec);
    EXPECT_EQ(fs::status(tmp / "plan/03_amber-md/apt1_03_min1_20261015-1432.in").permissions() & fs::perms::owner_exec,
              fs::perms::none);
    if (std::system("bash -c true > /dev/null 2>&1") == 0) {
        EXPECT_EQ(std::system(("bash -n '" + generic(sh) + "'").c_str()), 0);
        EXPECT_EQ(std::system(("bash -n '" + report.master + "'").c_str()), 0);
    }
#endif
    const auto [top, trajs] = wf::analysisInputs(plan, "n4");
    EXPECT_EQ(top, root + "/01_amber-build/apt1_01_parmed_20261015-1432.parm7");
    EXPECT_EQ(trajs, (std::vector<std::string>{root + "/03_amber-md/apt1_03_prod_20261015-1432.nc"}));
    const wf::Plan again(plan.workflow(), options(*registry, root));
    EXPECT_EQ(again.stamp(), plan.workflow().stamp);  // stable names on re-generation
    // the citation block after the header comments of the scripts, once per resource
    const std::string build = readFile(tmp / "plan/01_amber-build/apt1_01_amber-build_20261015-1432.sh");
    const std::vector<std::string> cite = core::citations::commentLines(std::vector<std::string>{"ambertools"});
    ASSERT_FALSE(cite.empty());
    EXPECT_NE(build.find(" on 2026-10-15.\n" + cite.front() + "\n"), std::string::npos) << build;
    EXPECT_EQ(build.find(cite.front()), build.rfind(cite.front()));
    const std::string leap = readFile(tmp / "plan/01_amber-build/apt1_01_tleap_20261015-1432.leap");
    EXPECT_EQ(leap.find("Please cite"), std::string::npos);
    EXPECT_EQ(leap.back(), '\n');  // a final newline added
}

TEST(PlanWrite, SelectedStepsAndErrors) {
    TempDir tmp;
    auto registry = stubRegistry();
    core::WorkflowParams w = amberPlan(*registry);
    w.nodes[0].files.clear();  // the build has an error now
    wf::Plan plan(w, options(*registry, generic(tmp.path())));
    EXPECT_TRUE(plan.hasErrors());
    EXPECT_FALSE(plan.hasErrors(std::vector<std::string>{"n2"}));
    const wf::WriteReport report = plan.write(std::vector<std::string>{"n1", "n2"});
    ASSERT_EQ(report.skipped.size(), 1u);
    EXPECT_EQ(report.skipped[0].second, "Starting structure (PDB): connect a step that produces it or choose a file");
    EXPECT_TRUE(report.master.empty());  // only for the whole plan
    EXPECT_EQ(report.written.size(), 2u);
    EXPECT_FALSE(fs::exists(tmp / "03_amber-md"));
    EXPECT_THROW(wf::Plan(w, options(*registry)).write(), std::invalid_argument);  // no directory
}

TEST(PlanWrite, AtomicFilesWithoutLeftovers) {  // WG-14
    TempDir tmp;
    auto registry = stubRegistry();
    const core::WorkflowParams w = amberPlan(*registry);
    const std::string root = generic(tmp / "plan");
    wf::Plan(w, options(*registry, root)).write();
    const fs::path sh = tmp / "plan/01_amber-build/apt1_01_amber-build_20261015-1432.sh";
    mdbridge::test::writeFile(sh, "old");
    wf::Plan(w, options(*registry, root)).write();  // replaces the file
    EXPECT_NE(readFile(sh), "old");
    for (const auto& entry : fs::recursive_directory_iterator(tmp.path())) {
        EXPECT_NE(entry.path().extension(), ".tmp") << entry.path();
    }
    // a file that cannot be written: the error, and no temporary file left behind
    const fs::path blocked = tmp / "plan/02_amber-restraints/apt1_02_helix_20261015-1432.py";
    fs::remove(blocked);
    fs::create_directories(blocked / "sub");  // a directory where the file goes
    EXPECT_THROW(wf::Plan(w, options(*registry, root)).write(), fs::filesystem_error);
    EXPECT_FALSE(fs::exists(generic(blocked) + ".tmp"));
    // the plan files are written with LF line ends on every platform
    const std::string master = readFile(tmp / "plan/apt1_00_plan_20261015-1432.sh");
    EXPECT_EQ(master.find('\r'), std::string::npos);
}

TEST(PlanWrite, SameFileFromTwoStepsSkipsTheSecond) {
    TempDir tmp;
    auto registry = stubRegistry();
    core::WorkflowParams w;
    w.project_name = "apt1";
    w.stamp = kStamp;
    w.step_dirs = false;
    w.nodes.push_back(planNode("r1", "amber-restraints", 2, Table{{"topology", "/x/a.parm7"}}));
    core::PlanNode r2 = planNode("r2", "amber-restraints", 2, Table{{"topology", "/x/b.parm7"}});
    r2.x = 500;
    w.nodes.push_back(r2);
    wf::Plan plan(w, options(*registry, generic(tmp.path())));
    // the same number and tag: MDATK's error for the later step
    EXPECT_TRUE(anyContains(messages(plan.at("r2"), wf::kError), "would write into the same directory with the same names"));
    EXPECT_TRUE(plan.at("r1").ok());
}

// ---- WG-03: shared output files ---------------------------------------------------------------------------

class NamedOutput : public wf::Generator {
public:
    NamedOutput(std::string tool, std::string fileName) : Generator(std::move(tool)), m_file(std::move(fileName)) {}
    std::vector<core::Port> inputPorts(const Table&) const override { return {}; }
    std::vector<core::Port> outputPorts(const Table&) const override { return {port("best", "Best model", {"pdb"})}; }
    wf::PortValues outputValues(const Table&, const wf::StepContext& ctx) const override {
        return {{"best", value({ctx.fromOwn(m_file), "/abs/elsewhere.pdb"}, "pdb")}};
    }

private:
    std::string m_file;
};

TEST(PlanResolve, SharedOutputFilesAreErrors) {  // WG-03 (MDATK 0.1.2 _check_shared_outputs)
    wf::Generators registry;
    registry.add(std::make_shared<NamedOutput>("simrna", "model.pdb"));
    registry.add(std::make_shared<NamedOutput>("rnamake", "model.pdb"));
    for (const bool folders : {false, true}) {
        core::WorkflowParams w;
        w.step_dirs = folders;
        w.nodes = {planNode("s", "simrna", 2), planNode("r", "rnamake", 2)};
        w.nodes[1].x = 500;
        const wf::Plan plan(w, options(registry));
        if (folders) {
            EXPECT_TRUE(plan.at("r").ok());  // other directories, other files
        } else {
            EXPECT_EQ(messages(plan.at("r"), wf::kError),
                      (std::vector<std::string>{"output 'best': model.pdb is also written by " + plan.at("s").label +
                                                "; give one of them another file name"}))
                << plan.at("s").label;
            EXPECT_TRUE(plan.at("s").ok());
        }
    }
}

// ---- WG-02: the master script and the runner's view ------------------------------------------------------

TEST(PlanRunner, StepsReadingFromBrokenStepsAreNotRun) {
    TempDir tmp;
    auto registry = stubRegistry();
    core::WorkflowParams w = amberPlan(*registry);
    w.nodes[0].files.clear();  // n1 has errors; n2 and n3 read from it
    w.nodes.push_back(planNode("i", "amber-restraints", 5, Table{{"topology", "/x/t.parm7"}}));
    wf::Plan plan(w, options(*registry, generic(tmp.path())));
    EXPECT_EQ(plan.brokenSources("n3"), (std::vector<std::string>{"n1"}));
    EXPECT_EQ(plan.brokenSources("i"), std::vector<std::string>{});
    EXPECT_EQ(plan.readersOf({"n1"}), (std::vector<std::string>{"n2", "n3", "n4"}));
    const std::string master = plan.masterScript();
    EXPECT_NE(master.find("# 01 · Amber · system build\n#   (not written: the step has errors)\n"), std::string::npos);
    EXPECT_NE(master.find("# 03 · Amber · MD stages\n#   (not run: reads from 01 · Amber · system build, which has errors)\n"),
              std::string::npos)
        << master;
    EXPECT_NE(master.find("bash \"05_amber-restraints/apt1_05_amber-restraints_20261015-1432.sh\""), std::string::npos);
    EXPECT_EQ(master.find("bash \"03_amber-md"), std::string::npos);
    EXPECT_EQ(master.find("#   run separately"), std::string::npos);
    // plan_jobs (MDATK 0.0.4.1) lists every main script of the steps without errors; W1-C leaves out readers
    const std::vector<wf::ScriptJob> jobs = plan.jobs();
    std::vector<std::string> ids;
    for (const wf::ScriptJob& j : jobs) {
        ids.push_back(j.nodeId);
    }
    EXPECT_EQ(ids, (std::vector<std::string>{"n2", "n3", "i"}));
    EXPECT_EQ(jobs[1].step, 3);
    EXPECT_EQ(jobs[1].title, "03 · Amber · MD stages");
    EXPECT_EQ(jobs[1].path, generic(tmp.path()) + "/03_amber-md/apt1_03_amber-md_20261015-1432.sh");
    EXPECT_EQ(jobs[1].citations, core::citations::keysFor(std::vector<std::string>{"ambertools"}));
    EXPECT_TRUE(jobs[0].citations.empty());
    EXPECT_EQ(plan.separateScripts(),
              (std::vector<std::string>{generic(tmp.path()) + "/03_amber-md/apt1_03_amber-prod_20261015-1432.sh"}));
    EXPECT_TRUE(plan.separateScripts(std::vector<std::string>{"n2"}).empty());
    EXPECT_EQ(plan.stepResources("n1"), (std::vector<std::string>{"ambertools"}));  // unique
    // two broken sources
    core::WorkflowParams w2 = amberPlan(*registry);
    w2.nodes[0].files.clear();
    w2.nodes[2].step = 0;  // n3: "step numbers start at 1"
    wf::Plan plan2(w2, options(*registry));
    EXPECT_EQ(plan2.brokenSources("n4"), (std::vector<std::string>{"n1", "n3"}));
}

TEST(PlanRunner, BrokenSourcesTwoLabels) {
    auto registry = stubRegistry();
    core::WorkflowParams w;
    w.stamp = kStamp;
    w.nodes = {planNode("a", "amber-build", 1), planNode("r", "amber-restraints", 2),
               planNode("m", "amber-md", 3, Table{{"coordinates", "/x/c.rst7"}}), planNode("v", "vmd", 4)};
    w.edges = {edge("a", "topology", "m", "topology"), edge("r", "restraints", "m", "restraints"),
               edge("m", "trajectory", "v", "trajectory"), edge("m", "topology", "v", "topology")};
    wf::Plan plan(w, options(*registry));
    // r has no topology: an error; a has no structure: an error
    const std::string master = plan.masterScript();
    EXPECT_NE(master.find("# 04 · VMD · visualisation\n#   (not run: reads from 01 · Amber · system build, 02 · Amber · "
                          "helix restraints, which have errors)\n"),
              std::string::npos)
        << master;
}

// ---- the stand-alone wizard --------------------------------------------------------------------------------

TEST(PlanWizard, ScratchNodesAndSingleStepPlans) {
    auto registry = stubRegistry();
    core::WorkflowParams w;
    w.project_name = "apt1";
    w.stamp = kStamp;
    w.step_dirs = false;
    core::PlanNode& md = wf::scratchNode(w, "amber-md");
    EXPECT_EQ(md.id, "wizard-amber-md");
    EXPECT_EQ(md.step, 1);
    EXPECT_EQ(md.settings, core::stepType("amber-md").normalise({}));
    md.step = 4;
    EXPECT_EQ(wf::scratchNode(w, "amber-md").step, 4);  // the same record
    EXPECT_EQ(w.scratch.size(), 1u);
    EXPECT_THROW(wf::scratchNode(w, "nothing"), std::out_of_range);
    core::PlanNode node = w.scratch[0];
    node.files = Table{{"topology", "/x/t.parm7"}, {"coordinates", "/x/c.rst7"}};
    wf::Plan plan = wf::singleStepPlan(w, node, options(*registry, "/tmp/p"));
    EXPECT_EQ(plan.order(), (std::vector<std::string>{"wizard-amber-md"}));
    EXPECT_EQ(plan.stamp(), kStamp);
    EXPECT_EQ(plan.at("wizard-amber-md").ctx->folder, "");
    EXPECT_EQ(plan.generate(std::vector<std::string>{"wizard-amber-md"}).at(0).second.size(), 3u);
}

// ---- StepContext.consumers (MDATK 0.1.4 tests/test_plan_consumers.py; WG-41) --------------------------------------

// MDATK's plan with the stub step types: a build whose topology feeds the MD step and VMD, and whose coordinates feed
// the MD step (MDATK's: a builder whose PDB feeds an Amber build and a model check, its secondary structure the check)
struct ConsumerPlan {
    std::shared_ptr<wf::Generators> registry = stubRegistry();
    core::WorkflowParams w;
    core::PlanNode build, md, vmd;
    ConsumerPlan() {
        w.project_name = "p";
        build = wf::addNode(w, "amber-build", 40, 40, std::nullopt, {}, {}, registry.get());
        md = wf::addNode(w, "amber-md", 300, 40, std::nullopt, {}, {}, registry.get());
        vmd = wf::addNode(w, "vmd", 300, 240, std::nullopt, {}, {}, registry.get());
        wf::connect(w, build.id, "topology", md.id, "topology", registry.get());
        wf::connect(w, build.id, "topology", vmd.id, "topology", registry.get());
        wf::connect(w, build.id, "coordinates", md.id, "coordinates", registry.get());
    }
    core::PlanNode& node(const std::string& id) {
        return *std::find_if(w.nodes.begin(), w.nodes.end(), [&](const core::PlanNode& n) { return n.id == id; });
    }
};

std::vector<std::string> consumerTools(const std::vector<wf::Consumer>& consumers) {
    std::vector<std::string> out;
    for (const wf::Consumer& c : consumers) out.push_back(c.tool);
    return out;
}

TEST(StepConsumers, NameEachStepItsPortAndSettings) {  // test_consumers_name_each_step_its_port_and_settings
    ConsumerPlan p;
    const wf::Plan plan(p.w, options(*p.registry));
    const wf::StepContext& ctx = *plan.at(p.build.id).ctx;
    const std::vector<wf::Consumer> got = ctx.consumers("topology");
    ASSERT_EQ(got.size(), 2u);
    EXPECT_EQ((std::vector<std::string>{got[0].nodeId, got[0].tool, got[0].input, got[0].output}),
              (std::vector<std::string>{p.md.id, "amber-md", "topology", "topology"}));
    EXPECT_EQ((std::vector<std::string>{got[1].nodeId, got[1].tool, got[1].input, got[1].output}),
              (std::vector<std::string>{p.vmd.id, "vmd", "topology", "topology"}));
    // normalised settings: every option of the consumer, defaults filled in
    EXPECT_EQ(got[0].settings, core::stepType("amber-md").normalise({}));
    EXPECT_EQ(*setting(got[0].settings, "engine"), Value("pmemd.cuda"));
    EXPECT_EQ(got[0].label, plan.at(p.md.id).label);
    std::vector<std::string> outputs;
    for (const wf::Consumer& c : ctx.consumers()) outputs.push_back(c.output);
    EXPECT_EQ(outputs, (std::vector<std::string>{"topology", "topology", "coordinates"}));
    EXPECT_EQ(ctx.consumers("coordinates").at(0).input, "coordinates");
    // steps without consumers, and the steps at the end of the plan
    EXPECT_TRUE(plan.at(p.md.id).ctx->consumers().empty());
    EXPECT_TRUE(plan.at(p.vmd.id).ctx->consumers("image").empty());
    EXPECT_TRUE(ctx.consumers("pdb").empty());
}

TEST(StepConsumers, FollowChangesOfThePlan) {  // test_consumers_follow_changes_of_the_plan
    ConsumerPlan p;
    EXPECT_EQ(*setting(wf::Plan(p.w, options(*p.registry)).at(p.build.id).ctx->consumers("topology")[0].settings,
                       "engine"),
              Value("pmemd.cuda"));
    for (auto& [key, value] : p.node(p.md.id).settings) {  // a setting of the step downstream changes
        if (key == "engine") value = Value("pmemd");
    }
    EXPECT_EQ(*setting(wf::Plan(p.w, options(*p.registry)).at(p.build.id).ctx->consumers("topology")[0].settings,
                       "engine"),
              Value("pmemd"));
    wf::removeNode(p.w, p.vmd.id);  // a consumer goes
    EXPECT_EQ(consumerTools(wf::Plan(p.w, options(*p.registry)).at(p.build.id).ctx->consumers()),
              (std::vector<std::string>{"amber-md", "amber-md"}));
    p.w.edges.clear();  // its connections go
    EXPECT_TRUE(wf::Plan(p.w, options(*p.registry)).at(p.build.id).ctx->consumers().empty());
}

TEST(StepConsumers, SettingsAreACopy) {  // test_consumer_settings_are_a_copy
    ConsumerPlan p;
    const wf::Plan plan(p.w, options(*p.registry));
    std::vector<wf::Consumer> got = plan.at(p.build.id).ctx->consumers("topology");
    got[0].settings.clear();
    EXPECT_EQ(*setting(plan.at(p.md.id).settings, "engine"), Value("pmemd.cuda"));
    EXPECT_EQ(plan.at(p.build.id).ctx->consumers("topology")[0].settings, plan.at(p.md.id).settings);
}

TEST(StepConsumers, NoneWithoutAPlan) {  // test_no_consumers_without_a_plan
    EXPECT_TRUE(wf::StepContext("p", 1, "s", "build").consumers().empty());
    ConsumerPlan p;
    const wf::Plan solo = wf::singleStepPlan(p.w, p.build, options(*p.registry));
    EXPECT_TRUE(solo.at(p.build.id).ctx->consumers().empty());
    // a copy of a context keeps them (MDATK: with_stamp)
    wf::StepContext ctx("p", 1, "s", "build");
    ctx.feeds.push_back(wf::Consumer{"n2", "02 · x", "amber-build", "structure", "pdb", {}});
    wf::StepContext other = ctx;
    other.stamp = "t";
    EXPECT_EQ(other.consumers().at(0).nodeId, "n2");
}

TEST(StepConsumers, InvalidConnectionsFeedNothing) {  // test_invalid_connections_feed_nothing
    ConsumerPlan p;
    p.w.edges[0].output = "no-such-port";  // an edge the plan ignores (with a warning on the consumer)
    const wf::Plan plan(p.w, options(*p.registry));
    EXPECT_EQ(consumerTools(plan.at(p.build.id).ctx->consumers()), (std::vector<std::string>{"vmd", "amber-md"}));
    EXPECT_TRUE(anyContains(messages(plan.at(p.md.id), wf::kWarning), "no longer produces 'no-such-port'"));
}

// ---- --set KEY=VALUE --------------------------------------------------------------------------------------

std::string overrideError(const core::StepType& type, Table& s, std::string_view assignment) {
    try {
        wf::applyToolOverride(type, s, assignment);
    } catch (const std::invalid_argument& e) {
        return std::string("ValueError: ") + e.what();
    } catch (const std::out_of_range& e) {
        return std::string("KeyError: ") + e.what();
    }
    return {};
}

TEST(PlanOverride, ApplyToolOverride) {  // cli.apply_tool_override
    const core::StepType& md = core::stepType("amber-md");
    Table s = md.normalise({});
    wf::applyToolOverride(md, s, "engine=pmemd.MPI");
    EXPECT_EQ(setting(s, "engine")->stringOr(), "pmemd.MPI");
    wf::applyToolOverride(md, s, " nproc =16");
    EXPECT_EQ(*setting(s, "nproc")->get<std::int64_t>(), 16);
    wf::applyToolOverride(md, s, "stages.5.nstlim=1000");
    const Table& prod = *setting(s, "stages")->get<core::Array>()->at(5).get<Table>();
    EXPECT_EQ(*setting(prod, "nstlim")->get<std::int64_t>(), 1000);
    wf::applyToolOverride(md, s, "stages.0.name=min 1");  // text: as given
    EXPECT_EQ(setting(*setting(s, "stages")->get<core::Array>()->at(0).get<Table>(), "name")->stringOr(), "min 1");
    EXPECT_EQ(overrideError(md, s, "stages.9.nstlim=1"), "ValueError: stages.9.nstlim: there is no record 9 (0-5)");
    EXPECT_EQ(overrideError(md, s, "stages.0.nothing=1"), "KeyError: nothing");
    EXPECT_EQ(overrideError(md, s, "engine"), "ValueError: expected KEY=VALUE, got 'engine'");
    EXPECT_EQ(overrideError(md, s, "engine=x"), "ValueError: engine: 'x' is not one of pmemd.cuda, pmemd, pmemd.MPI");
    EXPECT_EQ(overrideError(md, s, "stages=3"), "ValueError: stages: expected a JSON list of records");
    wf::applyToolOverride(md, s, R"(stages=[{"name": "min", "nstlim": 5}])");
    ASSERT_EQ(setting(s, "stages")->size(), 1u);
    const Table& only = *setting(s, "stages")->get<core::Array>()->at(0).get<Table>();
    EXPECT_EQ(only.size(), md.section("stages")->recordDefaults().size());  // normalised: every record option
    EXPECT_EQ(*setting(only, "nstlim")->get<std::int64_t>(), 5);
    const core::StepType& vmd = core::stepType("vmd");
    Table v = vmd.normalise({});
    EXPECT_EQ(overrideError(vmd, v, "nothing=1"), "ValueError: vmd has no setting 'nothing' (see: mdbridge workflow tools vmd)");
}

// ---- WG-15: New stamp ----------------------------------------------------------------------------------

TEST(PlanStamp, NewStampNeverRepeatsTheCurrentOne) {
    using mdbridge::test::localDateTime;
    EXPECT_EQ(wf::newStampAfter(localDateTime(2026, 10, 15, 14, 32, 59), ""), "20261015-1432");
    EXPECT_EQ(wf::newStampAfter(localDateTime(2026, 10, 15, 14, 32, 59), "20261015-1432"), "20261015-1433");
    EXPECT_EQ(wf::newStampAfter(localDateTime(2026, 10, 15, 14, 40, 0), "20261015-1432"), "20261015-1440");
    // a clock set back, or a stamp pressed again within the minute after the last new one
    EXPECT_EQ(wf::newStampAfter(localDateTime(2026, 10, 15, 14, 33, 5), "20261015-1433"), "20261015-1434");
    EXPECT_EQ(wf::newStampAfter(localDateTime(2025, 1, 1, 0, 0, 0), "20261015-1432"), "20261015-1433");
    // the minute after rolls over hours, days, months, years and leap days
    EXPECT_EQ(wf::newStampAfter(localDateTime(2026, 12, 31, 23, 59, 0), "20261231-2359"), "20270101-0000");
    EXPECT_EQ(wf::newStampAfter(localDateTime(2028, 2, 28, 23, 59, 0), "20280228-2359"), "20280229-0000");
    EXPECT_EQ(wf::newStampAfter(localDateTime(2026, 2, 28, 23, 59, 0), "20260228-2359"), "20260301-0000");
    // a current value that is no stamp is ignored
    EXPECT_EQ(wf::newStampAfter(localDateTime(2026, 10, 15, 14, 32, 0), "v2"), "20261015-1432");
    EXPECT_EQ(wf::newStampAfter(localDateTime(2026, 10, 15, 14, 32, 0), "20261315-1432"), "20261015-1432");
}

// ---- the summary --------------------------------------------------------------------------------------

class UsesMdbridge : public wf::Generator {
public:
    UsesMdbridge() : Generator("restraint-dicts") {}
    std::vector<core::Port> inputPorts(const Table&) const override { return {}; }
    std::vector<wf::GeneratedFile> generate(const Table&, const wf::StepContext& ctx) const override {
        return {{ctx.name("dicts", "sh"), "#!/bin/bash\n# x\nMDBRIDGE=\"${MDBRIDGE:-" + ctx.mdbridge + "}\"\n", "run", ""}};
    }
};

TEST(PlanSummary, NotesProgramAndChecks) {
    wf::Generators registry;
    registry.add(std::make_shared<UsesMdbridge>());
    registry.add(std::make_shared<wf::Generator>("note"));
    core::WorkflowParams w;
    w.project_name = "apt1";
    w.use_stamp = false;
    core::PlanNode note = planNode("n", "note", 0);
    note.settings = Table{{"text", "  Aim: compare\n\nthree runs \n"}};
    w.nodes = {note, planNode("d", "restraint-dicts", 1)};
    for (const std::string program : {"mdbridge", "/opt/MDBridge.AppImage"}) {
        wf::PlanOptions o = options(registry, "/tmp/p");
        o.mdbridge = program;
        wf::Plan plan(w, o);
        const std::string summary = plan.summaryText();
        EXPECT_NE(summary.find("(no time stamp)."), std::string::npos);
        EXPECT_NE(summary.find("> Aim: compare\n> \n> three runs\n\n## 01 · "), std::string::npos) << summary;
        const std::string line = program == "mdbridge"
                                     ? "MDBridge: `mdbridge` from PATH (MDBRIDGE in the scripts overrides it)"
                                     : "MDBridge: `/opt/MDBridge.AppImage`, the AppImage that wrote the plan (MDBRIDGE in "
                                       "the scripts overrides it)";
        EXPECT_NE(summary.find("Type: " + core::stepType("restraint-dicts").label + "  \n" + line + "\n"), std::string::npos)
            << summary;
    }
}

}  // namespace
