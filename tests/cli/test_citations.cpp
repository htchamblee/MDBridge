// A project's citations with its plan (CIT-07; MDATK's tests/test_citations.py): the planner steps'
// resources come first, as MDATK's project_resources resolves the plan (app::planStepResources), with
// the project's user steps (W3-D); a plan that cannot be resolved cites the pipeline only; listing
// citations never looks anything up on PubChem; every resource id a bundled step type or the pipeline
// can report is in the citation table, which keeps its invariants (core tests: Citations.TableInvariants).
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "citations.hpp"
#include "commands.hpp"
#include "mdbridge/analysis/pipeline.hpp"
#include "mdbridge/core/citations.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/lua/user_steps.hpp"
#include "mdbridge/workflow/plan.hpp"
#include "mdbridge/workflow/tables.hpp"
#include "render_pipeline.hpp"
#include "test_support.hpp"

namespace mdbridge {
namespace {

namespace fs = std::filesystem;
namespace cit = core::citations;
namespace wf = workflow;
using Ids = std::vector<std::string>;
using core::Table;
using core::Value;

bool has(const Ids& items, const std::string& item) { return std::find(items.begin(), items.end(), item) != items.end(); }

std::string joined(const Ids& items) {
    std::string out;
    for (const std::string& item : items) {
        out += (out.empty() ? "" : ", ") + item;
    }
    return "[" + out + "]";
}

core::PlanNode node(const std::string& id, const std::string& tool, std::int64_t step, Table settings = {},
                    Table files = {}) {
    core::PlanNode n;
    n.id = id;
    n.tool = tool;
    n.step = step;
    n.x = 40.0 + 280.0 * static_cast<double>(step);
    n.settings = std::move(settings);
    n.files = std::move(files);
    return n;
}

core::PlanEdge edge(const std::string& source, const std::string& output, const std::string& target,
                    const std::string& input) {
    core::PlanEdge e;
    e.source = source;
    e.output = output;
    e.target = target;
    e.input = input;
    return e;
}

// The resources of `tool` for `settings` (normalised as the plan normalises them).
Ids resourcesOf(const std::string& tool, const Table& settings = {}) {
    const wf::Generator* generator = app::citationStepTypes().find(tool);
    if (generator == nullptr) {
        ADD_FAILURE() << "no generator " << tool;
        return {};
    }
    return generator->resources(generator->type().normalise(settings));
}

Ids uniqueOf(std::initializer_list<Ids> parts) {
    Ids all;
    for (const Ids& part : parts) {
        all.insert(all.end(), part.begin(), part.end());
    }
    return cit::unique(all);
}

// MDATK's test_script_header_cites_its_own_step_only: amber-build (TIP4P/2005) and gromacs
core::Project amberGromacs(const fs::path& dir) {
    core::Project p;
    p.output.out_dir = core::pathToUtf8(dir / "out");
    p.workflow.nodes = {node("b", "amber-build", 1, Table{{"water", Value("tip4p2005")}},
                             Table{{"structure", Value("/x.pdb")}}),
                        node("g", "gromacs", 2)};
    return p;
}

void put(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    test::writeFile(path, text);
}

void setEnvironment(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    if (value.empty()) {
        unsetenv(name);
    } else {
        setenv(name, value.c_str(), 1);
    }
#endif
}

// The user's configuration directory (and so the user's step directories) inside the test's directory.
class ScopedConfig {
public:
    explicit ScopedConfig(const fs::path& root) {
        for (const char* name : {"XDG_CONFIG_HOME", "APPDATA"}) {
            const char* old = std::getenv(name);
            m_saved.emplace_back(name, old != nullptr ? old : "");
            setEnvironment(name, core::pathToUtf8(root));
        }
    }
    ~ScopedConfig() {
        for (const auto& [name, value] : m_saved) {
            setEnvironment(name, value);
        }
    }
    ScopedConfig(const ScopedConfig&) = delete;
    ScopedConfig& operator=(const ScopedConfig&) = delete;

private:
    std::vector<std::pair<const char*, std::string>> m_saved;
};

struct CommandRun {
    int exit = 0;
    std::string out, err;
};

CommandRun runIn(const fs::path& folder, const std::vector<std::string>& args) {
    std::vector<const char*> argv{"mdbridge"};
    for (const std::string& a : args) {
        argv.push_back(a.c_str());
    }
    std::ostringstream out, err;
    app::Console console{out, err, false};
    const fs::path previous = fs::current_path();
    fs::current_path(folder);
    CommandRun r;
    try {
        r.exit = app::runCoreCommandLine(static_cast<int>(argv.size()), argv.data(), console);
    } catch (...) {
        fs::current_path(previous);
        throw;
    }
    fs::current_path(previous);
    r.out = out.str();
    r.err = err.str();
    return r;
}

// A user step type citing AmberTools; `extra` goes into its table (e.g. a failing resources function).
std::string userStep(const std::string& name, const std::string& extra = "",
                     const std::string& resources = "return {\"ambertools\"}") {
    return "return { api = 1, version = \"1\", name = \"" + name + "\", label = \"" + name +
           "\", category = \"Analysis\", tag = \"" + name + "\", description = \"A test step.\",\n"
           "  resources = function(s) " + resources + " end,\n"
           "  generate = function(s, ctx) return {} end,\n" +
           extra + "}\n";
}

}  // namespace

// MDATK test_every_resource_a_tool_can_report_is_known, extended: every step type that writes files,
// with its defaults and with each choice of each of its options and each of its switches flipped (one
// at a time); amber-build over every water model and Mg2+ model with HMR and L-RNA (MDATK's grid),
// each of its options varied on top of every point of the grid; the Mg2+ sets' resources; the
// pipeline's resources. keysFor / grouped drop an unknown id without a word, so a step reporting one
// would go uncited: every id must be in the table.
TEST(ProjectCitations, EveryResourceAToolCanReportIsKnown) {
    std::set<std::string> ids;
    std::set<std::string> unknown;
    const auto collect = [&](const std::string& what, const Ids& found) {
        for (const std::string& id : found) {
            ids.insert(id);
            if (cit::findResource(id) == nullptr) {
                unknown.insert(id + " (" + what + ")");
            }
        }
    };
    // each option of the plain sections varied on top of `base`
    const auto variations = [](const core::StepType& type, const Table& base) {
        std::vector<Table> out{base};
        for (const core::Section& section : type.sections) {
            if (section.repeat) {
                continue;
            }
            for (const core::Option& option : section.options) {
                std::vector<Value> values;
                if (option.kind == core::OptionKind::Bool) {
                    const bool* current = option.defaultValue.get<bool>();
                    values.emplace_back(!(current != nullptr && *current));
                } else if (option.kind == core::OptionKind::Choice || option.kind == core::OptionKind::Radio) {
                    for (const core::Choice& choice : option.choices) {
                        values.emplace_back(choice.value);
                    }
                }
                for (Value& value : values) {
                    Table settings = base;
                    settings.emplace_back(option.key, std::move(value));
                    out.push_back(std::move(settings));
                }
            }
        }
        return out;
    };
    const wf::Generators& registry = app::citationStepTypes();
    std::size_t tools = 0;
    for (const std::string& name : registry.names()) {
        const wf::Generator* generator = registry.find(name);
        ASSERT_NE(generator, nullptr) << name;
        const core::StepType& type = generator->type();
        if (!type.generates) {
            continue;
        }
        ++tools;
        for (const Table& settings : variations(type, {})) {
            collect(name, generator->resources(type.normalise(settings)));
        }
    }
    EXPECT_GE(tools, 13u);  // the bundled step types that write files

    const wf::Generator* amber = registry.find("amber-build");
    ASSERT_NE(amber, nullptr);
    const core::Option* water = amber->type().flatOption("water");
    const core::Option* mg = amber->type().flatOption("mg_model");
    ASSERT_NE(water, nullptr);
    ASSERT_NE(mg, nullptr);
    EXPECT_GE(water->choices.size(), 8u);  // MDATK's tip3p spce opc opc3 tip4pew fb3 tip4pd tip4p2005
    EXPECT_GE(mg->choices.size(), 4u);     // 126 1264 micro nano
    for (const core::Choice& w : water->choices) {
        for (const core::Choice& m : mg->choices) {
            const Table grid{{"water", Value(w.value)}, {"mg_model", Value(m.value)}, {"mg_count", Value(std::int64_t{2})},
                             {"hmr", Value(true)}, {"lrna_ranges", Value("C:1-3")}};
            for (const Table& settings : variations(amber->type(), grid)) {
                collect("amber-build " + w.value + " " + m.value, amber->resources(amber->type().normalise(settings)));
            }
        }
    }
    for (const wf::tables::MgResource& r : wf::tables::mgResources()) {
        collect("mg_params", Ids{std::string(r.resource)});
    }

    core::Project p;
    p.cleaning.enabled = true;
    collect("pipeline", cit::pipelineResources(p));
    p.analyses.rmsd.targets.at(0).fit_selection = "name P";
    collect("pipeline", cit::pipelineResources(p));

    std::string list;
    for (const std::string& u : unknown) {
        list += "\n  " + u;
    }
    EXPECT_TRUE(unknown.empty()) << "resource ids not in the citation table:" << list;
    // the families the steps report are all seen
    for (const char* id : {"ambertools", "gromacs", "water_tip4p2005", "water_opc", "ions_jc", "ions_lm1264",
                           "mg_tip4p_family", "mg_micro_tip3p", "mg_nano_tip3p", "mg_opc", "hmr", "lrna", "cpptraj",
                           "qcp", "kabsch", "ffmpeg"}) {
        EXPECT_EQ(ids.count(id), 1u) << id;
    }
}

// MDATK test_script_header_cites_its_own_step_only: each script cites its own step, the project every
// step and the pipeline (amber-build's TIP4P/2005 by Abascal and Vega, GROMACS by Abraham et al.).
TEST(ProjectCitations, TheProjectCitesEveryPlannerStep) {
    test::TempDir work;
    const ScopedConfig config(work / "config");
    const core::Project p = amberGromacs(work.path());

    // the scripts: each cites its own step only
    wf::PlanOptions options;
    options.root = core::workflowDir(p);
    options.generators = &app::citationStepTypes();
    wf::Plan plan(p.workflow, options);
    std::string head;
    for (const wf::GeneratedFile& f : plan.files("b")) {
        if (f.role == "run") {
            head = f.content.substr(0, f.content.find("set -eo pipefail"));
        }
    }
    EXPECT_TRUE(head.starts_with("#!/bin/bash")) << head;
    EXPECT_NE(head.find("Please cite"), std::string::npos) << head;
    EXPECT_NE(head.find("Abascal"), std::string::npos) << head;
    EXPECT_EQ(head.find("Abraham"), std::string::npos) << head;  // GROMACS belongs to the other step
    EXPECT_TRUE(has(plan.stepCitations("g"), "abraham2015"));

    // the project: the steps in plan order, then the pipeline
    const Ids amber = resourcesOf("amber-build", Table{{"water", Value("tip4p2005")}});
    const Ids gromacs = resourcesOf("gromacs");
    const std::vector<Ids> steps = app::planStepResources(p, app::citationStepTypes());
    ASSERT_EQ(steps.size(), 2u);
    EXPECT_EQ(steps[0], cit::unique(amber));
    EXPECT_EQ(steps[1], cit::unique(gromacs));
    const Ids expected = uniqueOf({amber, gromacs, cit::pipelineResources(p)});
    EXPECT_EQ(app::projectResourceIds(p, app::citationStepTypes()), expected);
    EXPECT_EQ(app::projectResourceIds(p), expected);  // the project's own step types: none beyond the built-ins
    const Ids keys = cit::keysFor(expected);
    for (const char* key : {"abascal2005", "abraham2015", "case2023"}) {
        EXPECT_TRUE(has(keys, key)) << key << " in " << joined(keys);
    }
    EXPECT_FALSE(has(keys, "michaudagrawal2011"));  // CIT-01: MDATK's own software is not cited

    const app::ProjectCitations c = app::projectCitations(p);
    EXPECT_EQ(c.settingsKeys, keys);
    const std::string text = app::citationText(c);
    EXPECT_NE(text.find("\nGROMACS\n    Abraham"), std::string::npos) << text;
    EXPECT_NE(text.find("TIP4P/2005"), std::string::npos) << text;
    EXPECT_LT(text.find("AmberTools"), text.find("GROMACS")) << text;  // plan order

    // the parameter log of a run cites the same
    fs::create_directories(work / "out");
    const app::RenderBackend backend;
    analysis::Pipeline analyses(p);
    app::RenderPipeline render(analyses, backend);
    const std::string log = render.writeParamsLog({});
    const Value parsed = core::parseToml(test::readFile(core::pathFromUtf8(log)), log);
    Ids logged;
    for (const Value& k : *parsed.find("run")->find("citation_keys")->get<core::Array>()) {
        logged.push_back(k.stringOr());
    }
    EXPECT_EQ(logged, keys);
}

// project_resources: steps that write no files (note, input-file, mdatk) and unknown step types report
// nothing, steps in a loop of connections are not in the plan's order, steps with errors still count
// (MDATK cites what the plan uses, written or not); a plan that cannot be resolved, here a user step
// whose resources fail, cites the pipeline only ("failure -> pipeline only").
TEST(ProjectCitations, StepsThatAreNotPlannedOrCannotBeResolved) {
    test::TempDir work;
    const ScopedConfig config(work / "config");
    core::Project p;
    p.output.out_dir = core::pathToUtf8(work / "out");
    p.output.video.enabled = false;
    p.workflow.nodes = {node("n", "note", 0), node("u", "no-such-step", 1), node("v", "vmd", 2),
                        node("x", "amber-md", 3), node("y", "amber-md", 4)};
    // x and y feed each other: a loop, so neither is planned
    p.workflow.edges = {edge("x", "topology", "y", "topology"), edge("y", "topology", "x", "topology")};
    const wf::Plan plan(p.workflow, [&] {
        wf::PlanOptions o;
        o.generators = &app::citationStepTypes();
        return o;
    }());
    const Ids vmd = resourcesOf("vmd");
    ASSERT_FALSE(vmd.empty());
    const Ids pipeline = cit::pipelineResources(p);
    EXPECT_FALSE(plan.at("v").ok());  // no inputs: an error, still cited
    EXPECT_EQ(app::planStepResources(p, app::citationStepTypes()), std::vector<Ids>{cit::unique(vmd)});
    EXPECT_EQ(app::projectResourceIds(p, app::citationStepTypes()), uniqueOf({vmd, pipeline}));

    // no plan: the pipeline
    core::Project none = p;
    none.workflow.nodes.clear();
    none.workflow.edges.clear();
    EXPECT_TRUE(app::planStepResources(none, app::citationStepTypes()).empty());
    EXPECT_EQ(app::projectResourceIds(none), pipeline);

    // a project's user steps count (its steps/ directory), and one whose resources fail leaves the
    // pipeline alone
    const fs::path file = work / "proj" / "p.mdatk.toml";
    put(work / "proj" / "steps" / "good.lua", userStep("cit-good"));
    put(work / "proj" / "steps" / "bad.lua",
        userStep("cit-bad", "", "error(\"no resources today\")"));
    core::Project user = p;
    user.workflow.nodes = {node("g", "cit-good", 1)};
    user.workflow.edges.clear();
    // as the `citations` command uses them: the user steps, the paths outside the project directory warned
    // about (the project file has no record of where it was saved, so it was opened from another place,
    // and its output directory is outside its directory: US-04)
    std::vector<std::string> messages;
    app::StepTypeOptions command;
    command.leaveOutUnreviewedUserSteps = false;
    command.messages = &messages;
    EXPECT_EQ(app::projectResourceIds(user, file, command), uniqueOf({Ids{"ambertools"}, pipeline}));
    ASSERT_EQ(messages.size(), 1u) << joined(messages);
    EXPECT_TRUE(messages[0].starts_with("warning: ")) << messages[0];
    EXPECT_NE(messages[0].find("is outside the project directory"), std::string::npos) << messages[0];
    EXPECT_EQ(app::projectResourceIds(user), pipeline);  // without the project file its steps are unknown
    user.workflow.nodes.push_back(node("b", "cit-bad", 2));
    messages.clear();
    EXPECT_EQ(app::projectResourceIds(user, file, command), pipeline);
}

// US-04 where nobody was asked (the analysis window, the parameter log): the user steps of a project
// opened from another place that names files outside its directory are left out of its citations, and
// none of their functions runs; the text says so. Cited once the paths are inside, or once the project
// was saved where it is (as RNAdo does after asking); the `citations` command cites them with warnings.
TEST(ProjectCitations, UnreviewedUserStepsAreLeftOut) {
    test::TempDir work;
    const ScopedConfig config(work / "config");
    const fs::path proj = work / "proj";
    const fs::path file = proj / "p.mdatk.toml";
    put(proj / "steps" / "rec.lua",
        userStep("cit-rec", "  check = function(s, ctx) print(\"check ran\") return {} end,\n",
                 "print(\"resources ran\") return {\"ambertools\"}"));
    // with '/': a Windows path's backslashes would be escapes in the TOML string below
    std::string outside = core::pathToUtf8(work / "elsewhere");
    std::replace(outside.begin(), outside.end(), '\\', '/');
    const std::string outsideNative = core::pathToUtf8(core::pathFromUtf8(outside).make_preferred());
    const auto writeProject = [&](const std::string& outDir) {
        put(file, "format = \"mdatk-project\"\n\n[output]\nout_dir = \"" + outDir +
                      "\"\n\n[workflow]\nproject_name = \"p\"\n\n[[workflow.nodes]]\nid = \"r\"\ntool = \"cit-rec\"\n"
                      "step = 1\n");
    };
    std::vector<std::string> printed;
    wf::lua::LoadOptions load;
    load.state.print = [&printed](const std::string&, int, const std::string& text) { printed.push_back(text); };
    app::StepTypeOptions window;
    window.load = &load;

    writeProject(outside);  // written by hand: no record of where it was saved, so opened from another place
    core::Project p = core::loadProject(file);
    const Ids pipeline = cit::pipelineResources(p);
    app::ProjectCitations c = app::projectCitations(p, file, window);
    EXPECT_TRUE(c.userStepsLeftOut);
    EXPECT_EQ(c.settingsKeys, cit::keysFor(pipeline));
    EXPECT_TRUE(printed.empty()) << joined(printed);  // no function of the step ran
    const std::string text = app::citationText(c);
    EXPECT_TRUE(text.ends_with("\n\n" + std::string(app::kUserStepsNotCited) + "\n")) << text;
    bool leftOut = false;
    window.userStepsLeftOut = &leftOut;
    EXPECT_EQ(app::projectResourceIds(p, file, window), pipeline);  // the parameter log's
    EXPECT_TRUE(leftOut);
    EXPECT_TRUE(printed.empty()) << joined(printed);

    // the `citations` command: cited, with the warning
    std::vector<std::string> messages;
    app::StepTypeOptions command = window;
    command.leaveOutUnreviewedUserSteps = false;
    command.messages = &messages;
    EXPECT_EQ(app::projectResourceIds(p, file, command), uniqueOf({Ids{"ambertools"}, pipeline}));
    EXPECT_FALSE(leftOut);
    ASSERT_EQ(messages.size(), 1u) << joined(messages);
    EXPECT_TRUE(messages[0].find(outside) != std::string::npos ||
                messages[0].find(outsideNative) != std::string::npos) << messages[0];
    EXPECT_FALSE(printed.empty());

    // the paths inside the project directory: cited
    printed.clear();
    writeProject("results");
    p = core::loadProject(file);
    c = app::projectCitations(p, file, window);
    EXPECT_FALSE(c.userStepsLeftOut);
    EXPECT_EQ(c.settingsKeys, cit::keysFor(uniqueOf({Ids{"ambertools"}, pipeline})));
    EXPECT_EQ(app::citationText(c).find(app::kUserStepsNotCited), std::string::npos);
    EXPECT_FALSE(printed.empty());

    // outside again, but saved where it is (the record names this file): not opened from another place
    writeProject(outside);
    p = core::loadProject(file);
    core::saveProject(file, p);
    ASSERT_TRUE(core::recordedSavedPath(file).has_value());
    c = app::projectCitations(core::loadProject(file), file, window);
    EXPECT_FALSE(c.userStepsLeftOut);
    EXPECT_TRUE(has(c.settingsKeys, "case2023"));
}

// CIT-07: a user step reporting a resource id the citation table lacks gets a warning in the plan (it
// would go uncited without a word); the built-in step types' ids are all known
// (EveryResourceAToolCanReportIsKnown).
TEST(ProjectCitations, UnknownResourceIdsOfAUserStepAreWarned) {
    test::TempDir work;
    put(work / "steps" / "odd.lua", userStep("cit-odd", "", "return {\"ambertools\", \"my-program\", \"my-ff\"}"));
    wf::lua::StepDir dir;
    dir.path = work / "steps";
    dir.source = wf::lua::StepSource::ProjectSteps;
    const wf::lua::ProjectSteps steps(app::citationStepTypes(), {dir});
    core::WorkflowParams workflow;
    workflow.nodes = {node("o", "cit-odd", 1), node("v", "vmd", 2)};
    wf::PlanOptions options;
    options.generators = &steps.generators();
    const wf::Plan plan(workflow, options);
    std::vector<std::string> warnings;
    for (const auto& issue : plan.at("o").issues) {
        if (issue.level == "warning") {
            warnings.push_back(issue.message);
        }
    }
    EXPECT_EQ(warnings, (Ids{"resource ids 'my-program', 'my-ff' are not in the citation table and will not be cited"}));
    for (const auto& issue : plan.at("v").issues) {
        EXPECT_EQ(issue.message.find("citation table"), std::string::npos) << issue.message;
    }
}

// Listing citations never looks anything up on PubChem, even with step types whose PubChem transport
// is there (an open project's registry): the plan is resolved in preview and never written. MDATK
// 0.0.4.1 resolves without fetching too (it fetches only while writing).
TEST(ProjectCitations, ListingLooksNothingUp) {
    test::TempDir work;
    std::atomic<int> lookups{0};
    wf::lua::LoadOptions options;
    options.services.pubchem = [&lookups](const std::string&, double) {
        ++lookups;
        return std::string("CCO");
    };
    wf::Generators registry;
    wf::lua::registerBuiltInSteps(registry, options);
    put(work / "steps" / "fetcher.lua",
        userStep("cit-fetcher",
                 "  pubchem_setting = \"fetch\",\n"
                 "  sections = {{key = \"main\", options = {{key = \"fetch\", kind = \"bool\", default = true}}}},\n"
                 "  check = function(s, ctx) local ok, r = pcall(mdb.pubchem, \"2244\")\n"
                 "    return {mdb.issue(\"info\", ok and r or mdb.error_message(r))} end,\n"));
    wf::lua::StepDir dir;
    dir.path = work / "steps";
    dir.source = wf::lua::StepSource::ProjectSteps;
    const wf::lua::ProjectSteps steps(registry, {dir}, options);
    ASSERT_NE(steps.step("cit-fetcher"), nullptr) << joined(steps.messages());

    core::Project p;
    p.output.out_dir = core::pathToUtf8(work / "out");
    p.workflow.nodes = {node("d", "restraint-dicts", 1,
                             Table{{"pubchem_fetch", Value(true)}, {"pubchem_ids", Value("ATP = 5957")}}),
                        node("f", "cit-fetcher", 2)};
    const Ids ids = app::projectResourceIds(p, steps.generators());
    EXPECT_TRUE(has(ids, "pubchem")) << joined(ids);  // the dictionaries' SMILES from PubChem are cited
    EXPECT_TRUE(has(ids, "ambertools")) << joined(ids);
    EXPECT_EQ(lookups.load(), 0);
}

// `mdbridge citations -p FILE` cites the plan with the project's user steps and prints their problems
// as the workflow commands do.
TEST(ProjectCitations, CommandCitesThePlan) {
    test::TempDir work;
    const ScopedConfig config(work / "config");
    put(work / "steps" / "good.lua", userStep("cit-good"));
    put(work / "steps" / "broken.lua", "return {");
    put(work / "p.mdatk.toml",
        "format = \"mdatk-project\"\n\n[output]\nout_dir = \"results\"\n\n[workflow]\nproject_name = \"p\"\n\n"
        "[[workflow.nodes]]\nid = \"g\"\ntool = \"gromacs\"\nstep = 2\n\n"
        "[[workflow.nodes]]\nid = \"u\"\ntool = \"cit-good\"\nstep = 1\n");
    const CommandRun r = runIn(work.path(), {"citations", "-p", "p.mdatk.toml", "--json"});
    ASSERT_EQ(r.exit, 0) << r.err;
    EXPECT_NE(r.err.find("error: "), std::string::npos) << r.err;  // broken.lua
    EXPECT_NE(r.err.find("broken.lua"), std::string::npos) << r.err;
    const Value json = core::parseJson(r.out, "stdout");
    Ids resources;
    for (const Value& res : *json.find("resources")->get<core::Array>()) {
        resources.push_back(res.find("id")->stringOr());
    }
    // the user step (step 1) before GROMACS (step 2), then the pipeline
    EXPECT_EQ(resources, uniqueOf({Ids{"ambertools"}, resourcesOf("gromacs"),
                                   cit::pipelineResources(core::loadProject(work / "p.mdatk.toml"))}));
    const CommandRun text = runIn(work.path(), {"citations", "-p", "p.mdatk.toml"});
    EXPECT_NE(text.out.find("\nGROMACS\n    Abraham"), std::string::npos) << text.out;
}

}  // namespace mdbridge
