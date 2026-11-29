// User step types (milestone 7 W3-D; owner decision D8; DIFFERENCES US-01 ... US-05): the registry of
// one project (two projects with the same step name do not see each other's, closing drops them, no
// dangling pointers: security review finding 9), loading from the four kinds of directory with their
// precedence and errors per file, the example step of docs/user-steps.md through the plan engine (it
// appears in Add step's list, writes files, cannot read outside the plan directory or run past its
// budget), and the absolute paths outside the project directory (owner decision of 2026-11-29).
#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/core/project_document.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/settings.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/lua/user_steps.hpp"
#include "mdbridge/workflow/outside_paths.hpp"
#include "mdbridge/workflow/plan.hpp"
#include "test_support.hpp"

namespace {

namespace fs = std::filesystem;
namespace core = mdbridge::core;
namespace wf = mdbridge::workflow;
namespace lua = mdbridge::workflow::lua;
using core::Table;
using core::Value;
using mdbridge::test::readFile;
using mdbridge::test::TempDir;

// test::writeFile, with the directories made first
void writeFile(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    mdbridge::test::writeFile(path, text);
}

// The text of the entry `key` of a table ("" when none)
std::string entry(const Table& table, const std::string& key) {
    for (const auto& [k, v] : table) {
        if (k == key && v.get<std::string>() != nullptr) {
            return *v.get<std::string>();
        }
    }
    return {};
}

const fs::path kExample = fs::path(MDBRIDGE_SOURCE_DIR) / "docs" / "user-steps" / "example-rmsd.lua";

std::string utf8(const fs::path& path) { return core::pathToUtf8(path); }
std::string generic(const fs::path& path) { return fs::absolute(path).lexically_normal().generic_string(); }

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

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

// The settings directory (core::mdbridgeConfigDir) in a temporary directory for the test.
class ScopedConfig {
public:
    explicit ScopedConfig(const fs::path& root) {
        save("XDG_CONFIG_HOME", utf8(root));
        save("APPDATA", utf8(root));
    }
    ~ScopedConfig() {
        for (const auto& [name, value] : m_saved) {
            setEnvironment(name, value);
        }
    }
    ScopedConfig(const ScopedConfig&) = delete;
    ScopedConfig& operator=(const ScopedConfig&) = delete;

private:
    void save(const char* name, const std::string& value) {
        const char* old = std::getenv(name);
        m_saved.emplace_back(name, old != nullptr ? old : "");
        setEnvironment(name, value);
    }
    std::vector<std::pair<const char*, std::string>> m_saved;
};

// The program's built-in generators (loaded once)
const wf::Generators& builtIns() {
    static const std::unique_ptr<wf::Generators> loaded = [] {
        auto g = std::make_unique<wf::Generators>();
        lua::registerBuiltInSteps(*g);
        return g;
    }();
    return *loaded;
}

// A user step file declaring step `name` with `label` (and the rest of a step: one input, one output,
// a setting n, a script)
std::string stepFile(const std::string& name, const std::string& label, const std::string& extra = {}) {
    return "return { api = 1, version = '1.0', name = '" + name + "', label = '" + label +
           "', category = 'Analysis', tag = 'u',\n"
           "  sections = {{key = 'main', title = 'Main', options = {{key = 'n', label = 'N', kind = 'int', default = 3}}}},\n"
           "  outputs = {{name = 'out', label = 'Out', kind = 'text'}},\n"
           "  output_values = function(s, ctx) return {out = mdb.port({ctx.own('u', 'txt')}, 'text')} end,\n"
           "  generate = function(s, ctx) return {mdb.file(ctx.name('u', 'sh'), 'echo " + label +
           " ' .. mdb.text.format('d', s.n) .. '\\n', 'run')} end,\n" +
           extra + "}\n";
}

core::PlanNode node(const std::string& id, const std::string& tool, std::int64_t step, Table settings = {}) {
    core::PlanNode n;
    n.id = id;
    n.tool = tool;
    n.step = step;
    n.settings = std::move(settings);
    return n;
}

// A project file at <dir>/<name>.mdatk.toml whose steps/ holds `files` (name -> text)
fs::path project(const fs::path& dir, const std::vector<std::pair<std::string, std::string>>& files,
                 const std::string& extra = {}) {
    fs::create_directories(dir / "steps");
    for (const auto& [name, text] : files) {
        writeFile(dir / "steps" / name, text);
    }
    const fs::path file = dir / "p.mdatk.toml";
    writeFile(file, "format = \"mdatk-project\"\n\n[workflow]\nproject_name = \"p\"\nuse_stamp = false\n" + extra);
    return file;
}

wf::Plan planOf(const core::WorkflowParams& w, const wf::Generators& generators, const fs::path& root) {
    wf::PlanOptions options;
    options.root = utf8(root);
    options.generators = &generators;
    return wf::Plan(w, options);
}

}  // namespace

// ---- the registry of a project (finding 9, US-01) ---------------------------------------------------

TEST(UserStepRegistry, TwoProjectsWithTheSameStepNameDoNotSeeEachOthers) {
    TempDir dir;
    const ScopedConfig config(dir / "config");
    const fs::path a = project(dir / "a", {{"same.lua", stepFile("us-same", "From A")}});
    const fs::path b = project(dir / "b", {{"same.lua", stepFile("us-same", "From B")}});
    const auto stepsA = lua::loadProjectSteps(builtIns(), a, core::loadProject(a).workflow);
    const auto stepsB = lua::loadProjectSteps(builtIns(), b, core::loadProject(b).workflow);
    EXPECT_TRUE(stepsA->messages().empty()) << stepsA->messages().front();
    ASSERT_NE(stepsA->generators().findType("us-same"), nullptr);
    EXPECT_EQ(stepsA->generators().findType("us-same")->label, "From A");
    EXPECT_EQ(stepsB->generators().findType("us-same")->label, "From B");
    // nothing reaches the program's step types or the built-in registry
    EXPECT_EQ(core::findStepType("us-same"), nullptr);
    EXPECT_EQ(builtIns().find("us-same"), nullptr);
    EXPECT_EQ(core::stepTypes().size(), 16u);
    // each project's plan runs its own step
    core::WorkflowParams w;
    w.project_name = "p";
    w.use_stamp = false;
    w.nodes.push_back(node("n1", "us-same", 1));
    wf::Plan planA = planOf(w, stepsA->generators(), dir / "a" / "plan");
    wf::Plan planB = planOf(w, stepsB->generators(), dir / "b" / "plan");
    EXPECT_EQ(planA.at("n1").label, "01 · From A");
    EXPECT_EQ(planB.at("n1").label, "01 · From B");
    EXPECT_EQ(planA.files("n1").at(0).content, "echo From A 3\n");
    EXPECT_EQ(planB.files("n1").at(0).content, "echo From B 3\n");
    // the built-ins are the same objects in both (shared, never copied)
    EXPECT_EQ(stepsA->generators().find("vmd"), stepsB->generators().find("vmd"));
    EXPECT_EQ(stepsA->generators().findType("vmd"), core::findStepType("vmd"));
}

TEST(UserStepRegistry, ClosingAProjectDropsItsStepsAndPlansKeepWhatTheyUse) {
    TempDir dir;
    const ScopedConfig config(dir / "config");
    const fs::path file = project(dir / "a", {{"one.lua", stepFile("us-closing", "Closing")}});
    auto steps = lua::loadProjectSteps(builtIns(), file, core::loadProject(file).workflow);
    std::weak_ptr<const lua::LuaStep> watch = steps->steps().at(0);
    core::WorkflowParams w;
    w.project_name = "p";
    w.use_stamp = false;
    w.nodes.push_back(node("n1", "us-closing", 1));
    auto plan = std::make_unique<wf::Plan>(planOf(w, steps->generators(), dir / "a" / "plan"));
    const wf::ResolvedStep& resolved = plan->at("n1");
    steps.reset();  // the project closes while a plan of it is still open (a background job)
    ASSERT_FALSE(watch.expired());
    EXPECT_EQ(resolved.type->label, "Closing");  // no dangling pointer: the plan holds the step
    EXPECT_EQ(plan->files("n1").at(0).content, "echo Closing 3\n");
    EXPECT_EQ(plan->write().written.size(), 3u);  // the script, the master and the summary
    plan.reset();
    EXPECT_TRUE(watch.expired());  // dropped with the last holder
    // a project opened later has none of them
    const fs::path other = project(dir / "b", {});
    const auto later = lua::loadProjectSteps(builtIns(), other, core::loadProject(other).workflow);
    EXPECT_EQ(later->generators().findType("us-closing"), nullptr);
}

TEST(UserStepRegistry, AddressesStayWhileMoreStepTypesJoin) {
    wf::Generators registry = builtIns();
    const auto first = lua::loadStepFile("first.lua", stepFile("us-first", "First"));
    lua::registerUserStep(first[0], registry);
    const core::StepType* type = registry.findType("us-first");
    const wf::Generator* generator = registry.find("us-first");
    core::WorkflowParams w;
    w.project_name = "p";
    w.nodes.push_back(node("n1", "us-first", 1));
    const wf::Plan plan = planOf(w, registry, "plan");
    for (int i = 0; i < 64; ++i) {  // finding 9: a std::vector that grew moved every step type
        const std::string name = "us-more-" + std::to_string(i);
        lua::registerUserStep(lua::loadStepFile(name + ".lua", stepFile(name, name))[0], registry);
    }
    EXPECT_EQ(registry.findType("us-first"), type);
    EXPECT_EQ(registry.find("us-first"), generator);
    EXPECT_EQ(plan.at("n1").type, type);
    EXPECT_EQ(plan.at("n1").type->label, "First");
    EXPECT_EQ(registry.types().added().size(), 65u);
    // the graph edits and the wizard's scratch steps know the project's step types
    core::WorkflowParams edits;
    const core::PlanNode added = wf::addNode(edits, "us-more-7", 40, 40, std::nullopt, {}, {}, &registry);
    EXPECT_EQ(added.step, 1);
    EXPECT_EQ(added.settings, (Table{{"n", Value(3)}}));
    EXPECT_THROW(wf::addNode(edits, "us-more-7"), std::out_of_range);  // the built-ins alone
    EXPECT_EQ(wf::stepTitle(added, &registry), "01 · us-more-7");
    EXPECT_EQ(wf::scratchNode(edits, "us-first", &registry).id, "wizard-us-first");
    EXPECT_EQ(wf::nextStep(edits, &registry), 2);
    // a user step cannot take a built-in's name or one registered before
    const auto vmd = lua::loadStepFile("vmd.lua", stepFile("vmd", "Mine"));
    EXPECT_THROW(lua::registerUserStep(vmd[0], registry), lua::StepFileError);
    EXPECT_THROW(lua::registerUserStep(first[0], registry), lua::StepFileError);
}

// ---- loading (D8) -------------------------------------------------------------------------------------

TEST(UserStepLoading, FoldersInTheirOrderOfPrecedence) {
    TempDir dir;
    const fs::path config = dir / "config";
    fs::create_directories(config);
    writeFile(config / "settings.toml",
              "recent = []\n[user_steps]\ndirs = [\"lab\", \"" + generic(dir / "abs") + "\", \"~/home-steps\", 7]\n");
    const lua::UserStepSettings user = lua::userStepSettings(config);
    ASSERT_EQ(user.folders.size(), 3u);
    EXPECT_EQ(generic(user.folders[0].path), generic(config / "lab"));
    EXPECT_EQ(user.folders[0].listed, "lab");
    EXPECT_EQ(generic(user.folders[1].path), generic(dir / "abs"));
    EXPECT_TRUE(user.folders[2].path.is_absolute());
    ASSERT_EQ(user.problems.size(), 1u);
    EXPECT_TRUE(contains(user.problems[0], "holds 7, which is not a directory")) << user.problems[0];
    EXPECT_EQ(generic(user.userDir), generic(config / "steps"));

    core::WorkflowParams w;
    w.user_step_dirs = {"shared", "../other", "steps", generic(dir / "abs")};
    const fs::path file = dir / "proj" / "p.mdatk.toml";
    const std::vector<lua::StepDir> folders = lua::stepDirs(file, w, user);
    std::vector<std::string> paths;
    std::vector<lua::StepSource> sources;
    for (const lua::StepDir& f : folders) {
        paths.push_back(generic(f.path));
        sources.push_back(f.source);
    }
    // steps/ first; a directory named twice keeps its first place (the project's "steps", the settings'
    // absolute one)
    EXPECT_EQ(paths, (std::vector<std::string>{generic(dir / "proj" / "steps"), generic(dir / "proj" / "shared"),
                                                generic(dir / "other"), generic(dir / "abs"), generic(config / "lab"),
                                                generic(user.folders[2].path), generic(config / "steps")}));
    EXPECT_EQ(sources, (std::vector<lua::StepSource>{lua::StepSource::ProjectSteps, lua::StepSource::ProjectDir,
                                                      lua::StepSource::ProjectDir, lua::StepSource::ProjectDir,
                                                      lua::StepSource::SettingsDir, lua::StepSource::SettingsDir,
                                                      lua::StepSource::UserDir}));
    // without a project file: the user's directories alone
    EXPECT_EQ(lua::stepDirs({}, core::WorkflowParams{}, user).size(), 4u);
    // a settings file that is no TOML: a problem, no directories
    writeFile(config / "settings.toml", "[user_steps\n");
    const lua::UserStepSettings broken = lua::userStepSettings(config);
    EXPECT_TRUE(broken.folders.empty());
    ASSERT_EQ(broken.problems.size(), 1u);
    EXPECT_TRUE(contains(broken.problems[0], "the directories of user steps it lists are not read"));
    EXPECT_TRUE(lua::userStepSettings(dir / "nowhere").problems.empty());
}

TEST(UserStepLoading, ADuplicateIsTakenFromTheFirstPlaceAndNamedEverywhere) {
    TempDir dir;
    const fs::path configRoot = dir / "config";
    const ScopedConfig scoped(configRoot);
    const fs::path config = core::mdbridgeConfigDir();
    fs::create_directories(config / "steps");
    fs::create_directories(dir / "settings-folder");
    fs::create_directories(dir / "listed");
    writeFile(config / "settings.toml", "[user_steps]\ndirs = [\"" + generic(dir / "settings-folder") + "\"]\n");
    writeFile(config / "steps" / "dup.lua",
              "return {api = 1, version = '1', steps = {{name = 'us-dup', label = 'User'}, {name = 'us-u', label = 'U'}}}\n");
    writeFile(dir / "settings-folder" / "dup.lua", stepFile("us-dup", "Settings"));
    writeFile(dir / "listed" / "z.lua", stepFile("us-dup", "Listed"));
    writeFile(dir / "listed" / "a.lua", stepFile("us-l", "L"));
    const fs::path file = project(dir / "proj", {{"dup.lua", stepFile("us-dup", "Project")}},
                                  "user_step_dirs = [\"../listed\"]\n");
    const auto steps = lua::loadProjectSteps(builtIns(), file, core::loadProject(file).workflow);
    EXPECT_EQ(steps->generators().findType("us-dup")->label, "Project");
    EXPECT_EQ(steps->generators().findType("us-l")->label, "L");
    EXPECT_EQ(steps->generators().findType("us-u")->label, "U");
    ASSERT_EQ(steps->files().size(), 5u);
    // in precedence order, files in name order within a directory
    EXPECT_EQ(steps->files()[0].source, lua::StepSource::ProjectSteps);
    EXPECT_EQ(steps->files()[1].path.filename(), "a.lua");
    EXPECT_EQ(steps->files()[2].path.filename(), "z.lua");
    EXPECT_EQ(steps->files()[3].source, lua::StepSource::SettingsDir);
    EXPECT_EQ(steps->files()[4].source, lua::StepSource::UserDir);
    EXPECT_EQ(steps->files()[4].steps, std::vector<std::string>{"us-u"});
    EXPECT_EQ(steps->fileOf("us-dup"), &steps->files()[0]);
    // the warning names every file, in each of them, once in the messages
    const std::string warning = "the step type 'us-dup' is defined in more than one place: it is taken from " +
                                utf8(steps->files()[0].path) + "; also defined in " + utf8(steps->files()[2].path) +
                                ", " + utf8(steps->files()[3].path) + ", " + utf8(steps->files()[4].path);
    for (const std::size_t k : {0u, 2u, 3u, 4u}) {
        ASSERT_EQ(steps->files()[k].warnings.size(), 1u) << k;
        EXPECT_EQ(steps->files()[k].warnings[0], warning);
    }
    EXPECT_TRUE(steps->files()[1].warnings.empty());
    EXPECT_EQ(steps->messages(), std::vector<std::string>{"warning: " + warning});
    EXPECT_EQ(steps->steps().size(), 3u);
}

TEST(UserStepLoading, ABadFileDoesNotStopTheOthers) {
    TempDir dir;
    const ScopedConfig scoped(dir / "config");
    const fs::path file = project(
        dir / "proj",
        {{"a-good.lua", stepFile("us-good", "Good")},
         {"b-syntax.lua", "return {"},
         {"c-builtin.lua", stepFile("vmd", "Not VMD")},
         {"d-noapi.lua", "return {version = '1', name = 'us-noapi'}"},
         {"e-newer.lua", "return {api = 99, version = '1', name = 'us-newer'}"},
         {"f-two.lua", "return {api = 1, version = '1', steps = {{name = 'us-second'}, {name = 'amber-md'}, "
                       "{name = 'us-second'}}}"},
         {"g-module.lua", "return {api = 1, version = '1', module = 'mine'}"},
         {"h-runtime.lua", "error('broken on purpose')"},
         {"i-spin.lua", "while true do end"},
         {"notes.txt", "not a step"}},
        "user_step_dirs = [\"missing-folder\"]\n");
    fs::create_directories(dir / "proj" / "steps" / "sub");
    writeFile(dir / "proj" / "steps" / "sub" / "deeper.lua", stepFile("us-deeper", "Deeper"));
    writeFile(dir / "proj" / "steps" / "j-huge.lua", std::string(lua::kMaxStepFileBytes + 1, ' '));
    lua::LoadOptions options;
    options.state.limits.instructions = 200'000;
    const auto steps = lua::loadProjectSteps(builtIns(), file, core::loadProject(file).workflow, options);
    std::vector<std::string> loaded;
    for (const auto& s : steps->steps()) {
        loaded.push_back(s->name());
    }
    EXPECT_EQ(loaded, (std::vector<std::string>{"us-good", "us-second"}));
    EXPECT_EQ(steps->generators().findType("vmd"), core::findStepType("vmd"));  // the built-in stays
    ASSERT_EQ(steps->files().size(), 10u);
    const auto errorOf = [&](std::size_t k) {
        return steps->files()[k].errors.empty() ? std::string("(none)") : steps->files()[k].errors.front();
    };
    const std::string at = utf8(dir / "proj" / "steps") + "/";
    EXPECT_EQ(errorOf(0), "(none)");
    EXPECT_TRUE(contains(errorOf(1), utf8(dir / "proj" / "steps" / "b-syntax.lua") + ":1:")) << errorOf(1);
    EXPECT_EQ(errorOf(2), utf8(steps->files()[2].path) + ": bad or duplicate tool name 'vmd'");
    EXPECT_TRUE(contains(errorOf(3), "declares no 'api'")) << errorOf(3);
    EXPECT_TRUE(contains(errorOf(4), "needs version 99 of the Lua API")) << errorOf(4);
    ASSERT_EQ(steps->files()[5].errors.size(), 2u);
    EXPECT_TRUE(contains(steps->files()[5].errors[0], "bad or duplicate tool name 'amber-md'"));
    EXPECT_TRUE(contains(steps->files()[5].errors[1], "bad or duplicate tool name 'us-second'"));
    EXPECT_EQ(steps->files()[5].steps, std::vector<std::string>{"us-second"});
    EXPECT_EQ(errorOf(6), "(none)");
    ASSERT_EQ(steps->files()[6].warnings.size(), 1u);
    EXPECT_TRUE(contains(steps->files()[6].warnings[0], "defines no step type"));
    EXPECT_TRUE(contains(errorOf(7), "h-runtime.lua:1: broken on purpose")) << errorOf(7);
    EXPECT_TRUE(contains(errorOf(8), "ran out of time")) << errorOf(8);
    EXPECT_TRUE(contains(errorOf(9), "is larger than 4 MiB")) << errorOf(9);
    for (const lua::UserStepFile& f : steps->files()) {
        EXPECT_NE(f.path.filename(), "deeper.lua");  // no subfolders
        EXPECT_NE(f.path.filename(), "notes.txt");
    }
    ASSERT_EQ(steps->dirProblems().size(), 1u);
    EXPECT_TRUE(contains(steps->dirProblems()[0], "missing-folder")) << steps->dirProblems()[0];
    EXPECT_TRUE(contains(steps->dirProblems()[0], "does not exist"));
    const std::vector<std::string> lines = steps->messages();
    ASSERT_GE(lines.size(), 10u);
    EXPECT_EQ(lines[0].substr(0, 9), "warning: ");
    EXPECT_EQ(lines[1].substr(0, 7), "error: ");
}

// ---- the example step through the plan engine (the plan's acceptance) -------------------------------

TEST(UserStepExample, AppearsInAddStepWritesFilesAndIsLogged) {
    TempDir dir;
    const ScopedConfig scoped(dir / "config");
    const fs::path proj = dir / "proj";
    const fs::path file = project(proj, {{"example-rmsd.lua", readFile(kExample)}});
    writeFile(proj / "inputs" / "sys.parm7", "%VERSION\n");
    writeFile(proj / "inputs" / "md.nc", "CDF");
    const auto steps = lua::loadProjectSteps(builtIns(), file, core::loadProject(file).workflow);
    ASSERT_TRUE(steps->messages().empty()) << steps->messages().front();
    // Add step's list: the planner's categories with the project's step types
    bool listed = false;
    for (const auto& [category, types] : steps->generators().types().byCategory()) {
        for (const core::StepType* t : types) {
            if (t->name == "example-rmsd") {
                listed = category == "Analysis";
                EXPECT_EQ(t->label, "RMSD (cpptraj, example)");
            }
        }
    }
    EXPECT_TRUE(listed);
    core::Project p = core::loadProject(file);
    const core::PlanNode added = wf::addNode(p.workflow, "example-rmsd", 40, 40, std::nullopt, {}, {}, &steps->generators());
    p.workflow.nodes.back().files = Table{{"topology", Value(generic(proj / "inputs" / "sys.parm7"))},
                                          {"trajectory", Value(generic(proj / "inputs" / "md.nc"))}};
    wf::Plan plan = planOf(p.workflow, steps->generators(), proj / "plan");
    EXPECT_FALSE(plan.hasErrors());
    EXPECT_EQ(plan.at(added.id).label, "01 · RMSD (cpptraj, example)");
    const wf::WriteReport report = plan.write();
    ASSERT_TRUE(report.skipped.empty());
    const fs::path folder = proj / "plan" / "01_rmsd";
    const std::string input = readFile(folder / "p_01_rmsd.in");
    EXPECT_TRUE(contains(input, "parm " + generic(proj / "inputs" / "sys.parm7") + "\n")) << input;
    EXPECT_TRUE(contains(input, "trajin " + generic(proj / "inputs" / "md.nc") + "\n")) << input;
    EXPECT_TRUE(contains(input, "rms first @P out p_01_rmsd.dat\nrun\n")) << input;
    const std::string script = readFile(folder / "p_01_rmsd.sh");
    EXPECT_TRUE(contains(script, "\ncpptraj -i p_01_rmsd.in\n")) << script;
    EXPECT_TRUE(contains(readFile(report.master), "01_rmsd"));
    ASSERT_EQ(plan.jobs().size(), 1u);
    EXPECT_EQ(plan.stepCitations(added.id).empty(), false);
    // the step log's record of it (plan 4.5)
    const std::vector<std::string> used = lua::userStepsUsed(plan);
    ASSERT_EQ(used.size(), 1u);
    EXPECT_EQ(used[0], "user step 'example-rmsd' (version 1.0): " + utf8(proj / "steps" / "example-rmsd.lua") +
                           ", SHA-256 " + steps->files()[0].sha256);
    // its checks: no inputs, an empty mask
    core::WorkflowParams bare;
    bare.project_name = "p";
    bare.nodes.push_back(node("n1", "example-rmsd", 1, Table{{"mask", Value(" ")}}));
    const wf::Plan empty = planOf(bare, steps->generators(), proj / "plan");
    std::vector<std::string> messages;
    for (const auto& issue : empty.at("n1").issues) {
        messages.push_back(issue.level + ": " + issue.message);
    }
    EXPECT_EQ(messages, (std::vector<std::string>{"error: Topology: connect a step that produces it or choose a file",
                                                   "error: Trajectory: connect a step that produces it or choose a file",
                                                   "error: give the atoms to measure"}));
}

TEST(UserStepExample, ItsPathSettingsAreRelativeToTheProjectFile) {
    TempDir dir;
    const ScopedConfig scoped(dir / "config");
    const fs::path proj = dir / "proj";
    const fs::path file = project(proj, {{"example-rmsd.lua", readFile(kExample)}},
                                  "\n[[workflow.nodes]]\nid = \"n1\"\ntool = \"example-rmsd\"\nstep = 1\n"
                                  "[workflow.nodes.settings]\nreference = \"file\"\nreference_file = \"ref/r.pdb\"\n");
    core::Project p = core::loadProject(file);
    EXPECT_EQ(entry(p.workflow.nodes[0].settings, "reference_file"), "ref/r.pdb");  // core does not know it
    const auto steps = lua::loadProjectSteps(builtIns(), file, p.workflow);
    const std::vector<std::string> changed = lua::resolveUserStepPaths(p.workflow, file, steps->generators());
    EXPECT_EQ(changed, std::vector<std::string>{"workflow.nodes.0.settings.reference_file"});
    EXPECT_EQ(entry(p.workflow.nodes[0].settings, "reference_file"), generic(proj / "ref" / "r.pdb"));
}

// ---- the sandbox, for a step that came with a project ----------------------------------------------

TEST(UserStepSandbox, AProjectsStepCannotReadOutsideThePlanFolderOrRunPastItsBudget) {
    TempDir dir;
    const ScopedConfig scoped(dir / "config");
    writeFile(dir / "secret.txt", "secret");
    const std::string secret = generic(dir / "secret.txt");
    const std::string reader =
        "return {api = 1, version = '1', name = 'us-reader', generates = false,\n"
        "  check = function(s, ctx)\n"
        "    local a = ctx.existing_path('" + secret + "')\n"
        "    local b = ctx.existing_path('../../secret.txt')\n"
        "    local c = ctx.existing_path('inside.txt')\n"
        "    local text = c and mdb.read_text(c) or 'none'\n"
        "    return {mdb.issue('info', tostring(a) .. ' ' .. tostring(b) .. ' ' .. text)}\n"
        "  end}\n";
    const std::string spinner = "return {api = 1, version = '1', name = 'us-spinner', generates = false,\n"
                                "  check = function(s, ctx) while true do end end}\n";
    const fs::path file = project(dir / "proj", {{"reader.lua", reader}, {"spinner.lua", spinner}});
    writeFile(dir / "proj" / "plan" / "inside.txt", "inside");
    lua::LoadOptions options;
    options.state.limits.instructions = 1'000'000;
    const auto steps = lua::loadProjectSteps(builtIns(), file, core::loadProject(file).workflow, options);
    ASSERT_TRUE(steps->messages().empty()) << steps->messages().front();
    core::WorkflowParams w;
    w.project_name = "p";
    w.nodes.push_back(node("r", "us-reader", 0));
    w.nodes.push_back(node("s", "us-spinner", 0));
    const wf::Plan plan = planOf(w, steps->generators(), dir / "proj" / "plan");
    ASSERT_EQ(plan.at("r").issues.size(), 1u);
    EXPECT_EQ(plan.at("r").issues[0].message, "nil nil inside");
    ASSERT_EQ(plan.at("s").issues.size(), 1u);
    EXPECT_EQ(plan.at("s").issues[0].message, "internal error while checking this step: the generator ran out of time");
}

// ---- absolute paths outside the project directory (owner decision of 2026-11-29, US-04) ---------------

TEST(OutsidePaths, NamesEachPathOutsideTheProjectFolder) {
    TempDir dir;
    const ScopedConfig scoped(dir / "config");
    const fs::path proj = dir / "proj";
    const std::string elsewhere = generic(dir / "elsewhere");
    const fs::path file = project(
        proj, {{"example-rmsd.lua", readFile(kExample)}},
        "out_dir = \"" + elsewhere + "/plan\"\n"
        "\n[[workflow.nodes]]\nid = \"in\"\ntool = \"input-file\"\nstep = 0\n"
        "[workflow.nodes.settings]\npath = \"" + elsewhere + "/top.parm7\"\nkind = \"parm7\"\n"
        "\n[[workflow.nodes]]\nid = \"r\"\ntool = \"example-rmsd\"\nstep = 1\n"
        "[workflow.nodes.settings]\nreference = \"file\"\nreference_file = \"../elsewhere/ref.pdb\"\n"
        "[workflow.nodes.files]\ntrajectory = \"inputs/md.nc; " + elsewhere + "/md2.nc\"\n"
        "\n[[workflow.edges]]\nsource = \"in\"\noutput = \"file\"\ntarget = \"r\"\ninput = \"topology\"\n");
    core::Project p = core::loadProject(file);
    const auto steps = lua::loadProjectSteps(builtIns(), file, p.workflow);
    lua::resolveUserStepPaths(p.workflow, file, steps->generators());
    const std::vector<wf::OutsidePath> paths = wf::outsidePaths(p, file, steps->generators());
    std::vector<std::string> found;
    for (const wf::OutsidePath& path : paths) {
        found.push_back(path.absolute);
    }
    EXPECT_EQ(found, (std::vector<std::string>{elsewhere + "/plan", elsewhere + "/top.parm7", elsewhere + "/md2.nc",
                                               elsewhere + "/ref.pdb"}));
    ASSERT_EQ(paths.size(), 4u);
    EXPECT_EQ(paths[0].uses.at(0).kind, wf::OutsideKind::PlanFolder);
    EXPECT_EQ(paths[0].uses.at(0).key, "workflow.out_dir");
    // the input-file step's setting, and the same file passed on through its output
    ASSERT_EQ(paths[1].uses.size(), 2u);
    EXPECT_EQ(paths[1].uses[0].kind, wf::OutsideKind::FileSetting);
    EXPECT_EQ(paths[1].uses[0].key, "workflow.nodes.0.settings.path");
    EXPECT_EQ(paths[1].uses[1].kind, wf::OutsideKind::PortPath);
    EXPECT_EQ(paths[1].uses[1].label, "Existing file: the output 'Amber topology'");
    EXPECT_TRUE(paths[1].replaceable);
    // a user step's setting of kind file (its path setting, resolved from "../elsewhere/ref.pdb")
    EXPECT_EQ(paths[3].uses.at(0).label, "01 · RMSD (cpptraj, example): the setting 'Reference structure'");
    EXPECT_EQ(paths[3].uses.at(0).kind, wf::OutsideKind::FileSetting);
    // one piece of a hand-picked list; the piece inside the project directory is not named
    EXPECT_EQ(paths[2].uses.at(0).kind, wf::OutsideKind::HandPicked);
    EXPECT_EQ(paths[2].uses.at(0).key, "workflow.nodes.1.files.trajectory");
    EXPECT_EQ(paths[2].uses.at(0).label, "01 · RMSD (cpptraj, example): the hand-picked input 'Trajectory'");
    EXPECT_EQ(wf::outsidePathWarning(paths[2], file),
              "warning: " + elsewhere + "/md2.nc is outside the project directory " + utf8(proj) +
                  " and the plan's steps can read it: 01 · RMSD (cpptraj, example): the hand-picked input 'Trajectory' "
                  "(keep it if you trust the project, or choose another location in the planner)");
    // the paths as written (a document's project) give the same paths
    core::ProjectDocument document;
    document.open(file);
    EXPECT_EQ(document.project().workflow.nodes[0].settings, p.workflow.nodes[0].settings);
    EXPECT_EQ(wf::outsidePaths(document.project(), file, steps->generators()).size(), 4u);
    // no project file: nothing to compare with
    EXPECT_TRUE(wf::outsidePaths(p, {}, steps->generators()).empty());

    // choose another location: every value naming the path
    core::Project changed = p;
    const std::vector<std::string> keys =
        wf::replaceOutsidePath(changed, paths[2].path, "inputs/md2.nc", steps->generators(), file);
    EXPECT_EQ(keys, std::vector<std::string>{"workflow.nodes.1.files.trajectory"});
    EXPECT_EQ(entry(changed.workflow.nodes[1].files, "trajectory"), generic(proj / "inputs" / "md.nc") + ";inputs/md2.nc");
    EXPECT_EQ(wf::replaceOutsidePath(changed, elsewhere + "/plan", "plan", steps->generators(), file),
              std::vector<std::string>{"workflow.out_dir"});
    EXPECT_EQ(changed.workflow.out_dir, "plan");
    EXPECT_EQ(wf::outsidePaths(changed, file, steps->generators()).size(), 2u);
}

TEST(OutsidePaths, InsideTheFolderAndOpenedFromAnotherPlace) {
    TempDir dir;
    const fs::path folder = dir / "proj";
    EXPECT_TRUE(wf::insideFolder(generic(folder / "a" / "b.pdb"), folder));
    EXPECT_TRUE(wf::insideFolder(generic(folder), folder));
    EXPECT_TRUE(wf::insideFolder("relative/x.pdb", folder));
    EXPECT_FALSE(wf::insideFolder(generic(dir / "proj2" / "x.pdb"), folder));  // not a prefix of the name
    EXPECT_FALSE(wf::insideFolder(generic(folder) + "/../x.pdb", folder));
    EXPECT_FALSE(wf::insideFolder(generic(dir / "x.pdb"), folder));
    // US-04 (owner decision 7): the path the file recorded when it was last saved against its own
    const fs::path file = folder / "p.mdatk.toml";
    EXPECT_TRUE(wf::openedFromAnotherPlace(file, std::nullopt));  // no record: MDATK or an older MDBridge
    EXPECT_TRUE(wf::openedFromAnotherPlace(file, std::string()));
    EXPECT_TRUE(wf::openedFromAnotherPlace(file, generic(dir / "other.mdatk.toml")));
    EXPECT_TRUE(wf::openedFromAnotherPlace(file, generic(dir / "old" / "proj" / "p.mdatk.toml")));  // moved
    EXPECT_FALSE(wf::openedFromAnotherPlace(file, generic(file)));
    EXPECT_FALSE(wf::openedFromAnotherPlace(file, generic(folder) + "/./sub/../p.mdatk.toml"));  // normal forms
    EXPECT_FALSE(wf::openedFromAnotherPlace({}, std::nullopt));
#ifdef _WIN32
    std::string upper = generic(file);
    for (char& c : upper) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    EXPECT_FALSE(wf::openedFromAnotherPlace(file, upper));  // names without case
#endif
}

// US-04: the record a save writes, read back from the file: the same path is no other place, a moved
// or copied file is; a file without the record (MDATK's) counts as moved until the next save records it.
TEST(OutsidePaths, OpenedFromAnotherPlaceByTheRecordedPath) {
    TempDir dir;
    const fs::path file = dir / "proj" / "p.mdatk.toml";
    core::Project p;
    p.notes = "saved_path = \"/elsewhere/p.mdatk.toml\"";  // the user's notes are no record
    core::saveProject(file, p);
    const std::string text = readFile(file);
    const std::string line = core::savedPathLine(file);
    EXPECT_EQ(line.rfind("# saved_path = \"" + generic(fs::absolute(file).lexically_normal()) + "\"  # ", 0), 0u) << line;
    EXPECT_NE(text.find("\nsaved = "), std::string::npos);
    // the line without its line end: a project file has the platform's (CR LF on Windows)
    const std::string bare = line.substr(0, line.find_last_not_of("\r\n") + 1);
    EXPECT_NE(text.find(bare), std::string::npos) << text;
    EXPECT_EQ(text.find(bare), text.find('\n', text.find("\nsaved = ") + 1) + 1) << text;  // right after `saved`
    EXPECT_EQ(core::recordedSavedPath(file), generic(fs::absolute(file).lexically_normal()));
    EXPECT_FALSE(wf::openedFromAnotherPlace(file));
    EXPECT_EQ(core::loadProject(file).notes, p.notes);  // a comment: the project reads as before

    // copied and moved: the record names the old place
    const fs::path copy = dir / "copy" / "p.mdatk.toml";
    fs::create_directories(copy.parent_path());
    fs::copy_file(file, copy);
    EXPECT_TRUE(wf::openedFromAnotherPlace(copy));
    const fs::path moved = dir / "moved.mdatk.toml";
    fs::rename(file, moved);
    EXPECT_TRUE(wf::openedFromAnotherPlace(moved));
    // the next save records the new place (one record, not two)
    core::saveProject(moved, core::loadProject(moved));
    EXPECT_FALSE(wf::openedFromAnotherPlace(moved));
    const std::string again = readFile(moved);
    EXPECT_EQ(again.find("# saved_path = "), again.rfind("# saved_path = "));
    // editProjectWorkflow (the `workflow` commands' saves) records it too
    core::editProjectWorkflow(copy, [](core::WorkflowParams& w) { w.project_name = "c"; });
    EXPECT_FALSE(wf::openedFromAnotherPlace(copy));

    // a file MDATK wrote: no record; asked once, then recorded
    const fs::path mdatk = dir / "mdatk.mdatk.toml";
    writeFile(mdatk, "format = \"mdatk-project\"\nformat_version = 1\nmdatk_version = \"0.0.4.1\"\n"
                     "# When the settings were last saved.\nsaved = 2026-10-15T14:32:00\nlog_file = \"\"\n");
    EXPECT_EQ(core::recordedSavedPath(mdatk), std::nullopt);
    EXPECT_TRUE(wf::openedFromAnotherPlace(mdatk));
    core::saveProject(mdatk, core::loadProject(mdatk));
    EXPECT_FALSE(wf::openedFromAnotherPlace(mdatk));
    // only the comment lines right after the top-level `saved` count; a broken record is none
    writeFile(mdatk, "saved = 2026-10-15T14:32:00\nlog_file = \"\"\n# saved_path = \"" + generic(mdatk) + "\"\n");
    EXPECT_EQ(core::recordedSavedPath(mdatk), std::nullopt);
    writeFile(mdatk, "saved = 2026-10-15T14:32:00\n# saved_path = \"unterminated\n");
    EXPECT_EQ(core::recordedSavedPath(mdatk), std::nullopt);
    EXPECT_EQ(core::recordedSavedPath(dir / "missing.mdatk.toml"), std::nullopt);
}
