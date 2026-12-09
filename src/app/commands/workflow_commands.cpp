// MDATK's `workflow` commands (mdatk/cli.py cmd_workflow_tools, _workflow_project, cmd_workflow_check,
// cmd_workflow_write, cmd_workflow_run, _run_plan_scripts, cmd_workflow_generate, apply_tool_override
// (workflow::applyToolOverride), cmd_workflow_template, _edit_project_workflow, cmd_workflow_restraints,
// _print_issues) on the workflow library: the plan engine (workflow/plan.hpp), the bundled Lua
// generators (workflow/lua/step.hpp), the runner (workflow/runner.hpp) and the restraints core
// (workflow/restraints.hpp).
#include "workflow_commands.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

#include <CLI/CLI.hpp>

#include "command_support.hpp"
#include "mdbridge/core/errors.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/log.hpp"
#include "mdbridge/core/naming.hpp"
#include "mdbridge/core/ntpath.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/step_log.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/cluster.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/lua/user_steps.hpp"
#include "mdbridge/workflow/outside_paths.hpp"
#include "mdbridge/workflow/plan.hpp"
#include "mdbridge/workflow/restraints.hpp"
#include "mdbridge/workflow/rna.hpp"
#include "mdbridge/workflow/runner.hpp"

namespace mdbridge::app::detail {

namespace fs = std::filesystem;
namespace wf = mdbridge::workflow;
using core::Value;

namespace {

// ---- Ctrl-C ------------------------------------------------------------------------------------

// Set by SIGINT while an action runs: the generators of the plan's operations stop ("was
// cancelled", GeneratorLimits::cancel) and so does a running script (RunnerOptions::cancelled; the
// scripts run in a session of their own, so the terminal's SIGINT reaches only MDBridge). MDATK gets
// the same from Python's KeyboardInterrupt (WC-02).
std::atomic<bool> g_interrupted{false};

void onInterrupt(int) { g_interrupted.store(true); }

class InterruptScope {
public:
    InterruptScope() {
        g_interrupted.store(false);
        m_previous = std::signal(SIGINT, onInterrupt);
    }
    ~InterruptScope() {
        if (m_previous != SIG_ERR) {
            std::signal(SIGINT, m_previous);
        }
    }
    InterruptScope(const InterruptScope&) = delete;
    InterruptScope& operator=(const InterruptScope&) = delete;

private:
    void (*m_previous)(int) = SIG_ERR;
};

// After a plan operation: Ctrl-C ends the action ("interrupted", 130, as MDATK's KeyboardInterrupt).
void throwIfInterrupted() {
    if (g_interrupted.load()) {
        throw core::Cancelled("interrupted");
    }
}

// ---- small helpers -----------------------------------------------------------------------------

// os.path.abspath as the plan stores paths (WP-03: generic form on Windows)
std::string planAbsolute(std::string_view path) {
#ifdef _WIN32
    return core::ntpath::abspath(path, core::currentDirectory());
#else
    return core::posixpath::abspath(path, core::currentDirectory());
#endif
}

// format(text, "<width>s"): padded with spaces to `width` code points
std::string padded(const std::string& text, std::size_t width) {
    const std::size_t length = core::decodeUtf8Surrogateescape(text).size();
    return length >= width ? text : text + std::string(width - length, ' ');
}

std::string upper(std::string text) {
    for (char& c : text) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return text;
}

std::string repr(const std::string& text) { return core::pythonRepr(Value(text)); }

core::Array textArray(const std::vector<std::string>& items) {
    core::Array out;
    for (const std::string& s : items) {
        out.emplace_back(s);
    }
    return out;
}

// type=int: int(text); unset until given
CLI::Option* optionalInt(CLI::App& command, const std::string& names, std::optional<std::int64_t>& target,
                         const std::string& description) {
    CLI::Option* option = command.add_option_function<std::string>(
        names, [&target](const std::string& text) { target = core::pythonInt(text); }, description);
    option->check(CLI::Validator(
        [](std::string& text) { return core::tryPythonInt(text) ? std::string() : "invalid int value: " + text; },
        "INT"));
    return lastWins(option);
}

// type=float, nargs=n: the last occurrence's n values
CLI::Option* floats(CLI::App& command, const std::string& names, std::vector<double>& target, int n,
                    const std::string& metavar, const std::string& description) {
    CLI::Option* option = command.add_option_function<std::vector<std::string>>(
        names,
        [&target](const std::vector<std::string>& texts) {
            target.clear();
            for (const std::string& t : texts) {
                target.push_back(core::pythonFloat(t));
            }
        },
        description);
    option->expected(n)->type_name(metavar)->multi_option_policy(CLI::MultiOptionPolicy::TakeLast);
    option->check(CLI::Validator(
        [](std::string& text) { return core::tryPythonFloat(text) ? std::string() : "invalid float value: " + text; },
        "FLOAT"));
    return option;
}

// open(path, "w").write(text): OSError texts name the path as given
void writeText(const std::string& path, const std::string& text) {
    std::ofstream out(core::pathFromUtf8(path), std::ios::binary | std::ios::trunc);
    if (!out) {
        const int error = errno != 0 ? errno : EIO;
        std::error_code code(error, std::generic_category());
        std::error_code ec;
        if (fs::is_directory(core::pathFromUtf8(path), ec)) {
            code = std::make_error_code(std::errc::is_a_directory);
        }
        throw fs::filesystem_error("open", core::pathFromUtf8(path), code);
    }
    out << text;
    out.close();
    if (!out) {
        throw fs::filesystem_error("write", core::pathFromUtf8(path), std::make_error_code(std::errc::io_error));
    }
}

}  // namespace

// ---- the options ---------------------------------------------------------------------------------

// naming(w) of cli.py: the options of check, write, run and generate
struct Naming {
    std::string params, outDir, projectName, stamp;
    bool noStamp = false, quiet = false;
};

struct WorkflowCommands::Arguments {
    const NetworkBackend* network = nullptr;
    std::unique_ptr<wf::Generators> generators;  // the bundled Lua generators, loaded on first use
    // The step types of the command's project: the bundled ones and its user steps (D8, US-01),
    // loaded on first use by projectSteps()
    std::unique_ptr<wf::lua::ProjectSteps> steps;
    Console* console = nullptr;  // where the user steps' problems are reported

    CLI::App* workflow = nullptr;
    CLI::App* tools = nullptr;
    CLI::App* check = nullptr;
    CLI::App* write = nullptr;
    CLI::App* run = nullptr;
    CLI::App* generate = nullptr;
    CLI::App* templates = nullptr;
    CLI::App* restraints = nullptr;
    CLI::App* continueStage = nullptr;

    std::string tool;
    Naming checkNaming, writeNaming, runNaming, generateNaming;
    std::optional<std::int64_t> writeStep, runStep;
    bool writeForce = false, noSave = false, writeRun = false, runForce = false;
    bool writeSeparate = false, runSeparate = false;  // --include-separate (MDATK 0.0.10, WG-46)

    std::string generateTool;
    std::int64_t generateStep = 1;
    std::vector<std::string> set, input;
    bool dryRun = false, generateRun = false;

    std::string templateName, templateProject;

    std::string tarball, continueProject, continueRoot;

    std::string top, sequence, dotbracket, pairs, output = "helix.dist";
    std::int64_t offset = 0;
    bool wobble = false;
    std::vector<double> r{2.3, 2.7, 3.2, 3.7}, rk{10.0, 10.0};

    // The generators' services: mdb.pubchem through the program's PubChem transport (dict
    // pubchem's, M6 D7; LUA-18 limits it to written files of a step whose setting asks for it).
    wf::lua::LoadOptions loadOptions() const {
        wf::lua::LoadOptions options;
        if (network != nullptr && network->get) {
            const HttpGet get = network->get;
            options.services.pubchem = [get](const std::string& id, double timeoutSeconds) {
                return fetchPubchemSmiles(id, timeoutSeconds, get);
            };
        }
        return options;
    }

    // The program's built-in step types: the bundled generators.
    const wf::Generators& registry() {
        if (!generators) {
            auto loaded = std::make_unique<wf::Generators>();
            wf::lua::registerBuiltInSteps(*loaded, loadOptions());
            generators = std::move(loaded);
        }
        return *generators;
    }

    // The step types of `project` (read from `file`; empty for none): the built-in ones and the
    // user steps of the directories of D8, loaded once. Their problems go to stderr, one "error: ..." /
    // "warning: ..." line each; with user steps loaded and the project opened from another place (its
    // file is not where it was last saved: wf::openedFromAnotherPlace), so does a warning for every
    // absolute path outside the project directory that the plan's steps can read (owner decisions of
    // 2026-11-29, US-04).
    const wf::Generators& projectSteps(const fs::path& file, const core::Project& project) {
        if (!steps) {
            steps = wf::lua::loadProjectSteps(registry(), file, project.workflow, loadOptions());
            if (console != nullptr) {
                for (const std::string& line : steps->messages()) {
                    console->err << line << '\n';
                }
                if (!steps->steps().empty() && wf::openedFromAnotherPlace(file)) {
                    for (const wf::OutsidePath& path : wf::outsidePaths(project, file, steps->generators())) {
                        console->err << wf::outsidePathWarning(path, file) << '\n';
                    }
                }
                console->err.flush();
            }
        }
        return steps->generators();
    }

    // What every plan of these commands gets: the plan directory, the groups, the generators (the
    // project's: projectSteps() first), how the scripts start MDBridge (D6) and the per-operation
    // limits with Ctrl-C as their Cancel (LUA-11).
    wf::PlanOptions planOptions(const core::Project& project) {
        wf::PlanOptions options;
        options.root = core::workflowDir(project);
        options.groups = project.groups;
        options.generators = steps ? &steps->generators() : &registry();
        options.mdbridge = wf::mdbridgeProgram();
        options.limits.cancel = &g_interrupted;
        options.mdbridgeCommand = mdbridgeCommand();  // cluster mode (WG-31)
        return options;
    }
};

namespace {

using Arguments = WorkflowCommands::Arguments;

void addNaming(CLI::App& command, Naming& n) {
    lastWins(command.add_option("--project,-p,--params", n.params, "project file holding the plan / wizard settings"));
    lastWins(command.add_option("--out-dir,-o", n.outDir, "plan directory (default <output dir>/<project>_workflow)"));
    lastWins(command.add_option("--project-name", n.projectName, "the <project> part of file names"));
    lastWins(command.add_option("--stamp", n.stamp, "the <time> part of file names (default: the plan's stamp or now)"));
    command.add_flag("--no-stamp", n.noStamp, "names without a time stamp");
    command.add_flag("--quiet,-q", n.quiet, "only print errors");
}

// _workflow_project(args)
core::Project workflowProject(const Naming& n);

// _workflow_project(args), with the project's step types loaded (Arguments::projectSteps)
core::Project workflowProject(Arguments& a, const Naming& n) {
    core::Project project = workflowProject(n);
    const fs::path file = n.params.empty() ? fs::path() : core::pathFromUtf8(n.params);
    const wf::Generators& registry = a.projectSteps(file, project);
    wf::lua::resolveUserStepPaths(project.workflow, file, registry);  // as core resolves the built-ins'
    return project;
}

core::Project workflowProject(const Naming& n) {
    if (!n.params.empty()) {  // Project.load's open(): Python's FileNotFoundError text
        std::error_code ec;
        if (!fs::exists(core::pathFromUtf8(n.params), ec)) {
            throw fs::filesystem_error("open", core::pathFromUtf8(n.params),
                                       std::make_error_code(std::errc::no_such_file_or_directory));
        }
    }
    core::Project project = n.params.empty() ? core::Project{} : core::loadProject(core::pathFromUtf8(n.params));
    if (!n.outDir.empty()) {
        project.workflow.out_dir = planAbsolute(n.outDir);
    }
    if (!n.projectName.empty()) {
        project.workflow.project_name = n.projectName;
    }
    if (n.noStamp) {
        project.workflow.use_stamp = false;
    }
    if (!n.stamp.empty()) {
        project.workflow.stamp = n.stamp;
    }
    return project;
}

// _project_file(args): the project named by --project (core::logged skips parameter logs)
fs::path projectFile(const Naming& n) { return n.params.empty() ? fs::path() : core::pathFromUtf8(n.params); }

// _print_issues(plan, quiet): every issue on stderr ("LEVEL    label: message"), the errors counted
int printIssues(const wf::Plan& plan, bool quiet, Console& console) {
    int errors = 0;
    for (const auto& [id, issue] : plan.allIssues()) {
        const bool error = issue.level == "error";
        errors += error ? 1 : 0;
        if (!quiet || error) {
            const wf::ResolvedStep* step = id.empty() ? nullptr : plan.step(id);
            console.err << padded(upper(issue.level), 8) << ' ' << (step != nullptr ? step->label : std::string("plan"))
                        << ": " << issue.message << '\n';
        }
    }
    console.err.flush();
    return errors;
}

// The node ids of step number `step` (--step), in the workflow's order.
std::vector<std::string> stepIds(const core::Project& project, std::int64_t step) {
    std::vector<std::string> ids;
    for (const core::PlanNode& node : project.workflow.nodes) {
        if (node.step == step) {
            ids.push_back(node.id);
        }
    }
    if (ids.empty()) {
        throw core::ValueError("no step number " + std::to_string(step) + " in the plan");
    }
    return ids;
}

// _run_plan_scripts(plan, ids, project_path) with MDATK 0.1.0's handling of steps with errors
// (WG-02, WR-01) and D14's check of the files on disk (WG-13; --force runs them anyway); with
// includeSeparate also the scripts marked "run separately", and a step that waits for its separately run
// script exits with status 75 (MDATK 0.0.10 / 0.0.13, WG-46)
int runPlanScripts(wf::Plan& plan, const wf::Selection& ids, const fs::path& project, bool force, Console& console,
                   bool includeSeparate = false) {
    const wf::RunSelection selection = wf::selectRun(plan, ids, !force);
    throwIfInterrupted();
    for (const wf::BrokenStep& step : selection.broken) {
        console.err << "error: " << step.message() << '\n';
    }
    for (const wf::NotStartedStep& step : selection.notStarted) {
        console.err << step.message() << '\n';
    }
    const bool leftOut = !selection.broken.empty() || !selection.notStarted.empty();
    if (!force && !selection.stale.empty()) {
        for (const wf::StaleStep& step : selection.stale) {
            console.err << "error: " << step.message() << '\n';
        }
        console.err << "error: " << wf::kNothingRun << '\n';
        console.err.flush();
        return 1;
    }
    if (selection.jobs.empty()) {
        if (!leftOut) {
            console.err << "no scripts to run\n";
        }
        console.err.flush();
        return 1;
    }
    console.err.flush();
    wf::RunnerOptions options;
    options.project = project;
    options.onLine = [&console](const std::string& line) {
        console.out << line << '\n';
        console.out.flush();
    };
    options.cancelled = [] { return g_interrupted.load(); };
    std::vector<wf::ScriptResult> results;
    try {
        results = wf::runJobs(includeSeparate && !selection.withSeparate.empty() ? selection.withSeparate : selection.jobs,
                              options);
    } catch (const wf::ScriptFailed& error) {
        console.out.flush();
        console.err << "error: " << error.what() << '\n';
        return 1;
    }
    if (!includeSeparate) {
        for (const std::string& path : selection.separate) {
            console.out << "not started (run separately): " << path << '\n';
        }
    }
    if (wf::anyWaiting(results)) {
        std::size_t skipped = 0;
        for (const wf::ScriptResult& r : results) {
            if (r.state == wf::JobState::Waiting) {
                std::string names;
                for (const std::string& path : r.job.separate) {
                    names += (names.empty() ? "" : " ") + path;
                }
                console.out << "waiting: " << r.job.title << " is complete once its separately run script has finished; "
                            << "run it, then this step again (or use --include-separate): " << names << '\n';
            }
            skipped += r.state == wf::JobState::Skipped ? 1 : 0;
        }
        if (skipped > 0) {
            console.out << skipped << " script(s) of later steps not started\n";
        }
        console.out.flush();
        return leftOut ? 1 : wf::kWaitingStatus;
    }
    return leftOut ? 1 : 0;
}

// ---- the actions ---------------------------------------------------------------------------------

int toolsRun(Arguments& a, Console& console) {
    const wf::Generators& registry = a.projectSteps({}, core::Project{});  // the user's own steps join
    if (a.tool.empty()) {
        for (const auto& [category, types] : registry.types().byCategory()) {
            console.out << category << '\n';
            for (const core::StepType* t : types) {
                console.out << "  " << padded(t->name, 18) << ' ' << t->label << " - " << t->description << '\n';
            }
        }
        return 0;
    }
    const core::StepType* type = registry.findType(a.tool);
    if (type == nullptr) {
        throw std::out_of_range("unknown step type " + repr(a.tool));
    }
    console.out << type->label << " (" << type->name << ")\n" << type->description << "\n\n";
    const core::Table defaults = type->normalise({}, nullptr, [](const std::string&) {});
    std::vector<core::Port> inputs = type->inputs, outputs = type->outputs;
    if (const wf::Generator* generator = registry.find(type->name)) {  // input_ports(defaults) ...
        wf::GeneratorLimits limits;
        limits.cancel = &g_interrupted;
        const wf::GeneratorScope scope(limits);
        inputs = generator->inputPorts(defaults);
        outputs = generator->outputPorts(defaults);
    }
    throwIfInterrupted();
    for (const core::Port& port : inputs) {
        std::string kinds;
        for (const std::string& k : port.kinds) {
            kinds += (kinds.empty() ? "" : ", ") + core::kindLabel(k);
        }
        console.out << "input  " << padded(port.name, 14) << ' ' << kinds << (port.optional ? " (optional)" : "") << '\n';
    }
    for (const core::Port& port : outputs) {
        console.out << "output " << padded(port.name, 14) << ' ' << core::kindLabel(port.kinds.empty() ? "" : port.kinds.front())
                    << '\n';
    }
    for (const core::Section& section : type->sections) {
        console.out << "\n[" << section.title << ']';
        if (section.repeat) {
            std::string templates;
            for (const core::RecordTemplate& t : section.templates) {
                templates += (templates.empty() ? "" : ", ") + t.id;
            }
            console.out << "  records: " << section.key << ".<n>.<key>, templates: " << templates;
        }
        console.out << '\n';
        for (const core::Option& o : section.options) {
            std::string choices;
            if (!o.choices.empty()) {
                for (const core::Choice& c : o.choices) {
                    choices += (choices.empty() ? " {" : ", ") + c.value;
                }
                choices += "}";
            }
            const Value shown = section.repeat ? Value(std::string()) : o.defaultValue;
            console.out << "  " << padded(o.key, 28) << ' ' << padded(std::string(core::optionKindName(o.kind)), 9)
                        << choices << " default=" << core::pythonRepr(shown) << "\n      " << o.tooltip << '\n';
        }
    }
    return 0;
}

int checkRun(Arguments& a, Console& console) {
    const core::Project project = workflowProject(a, a.checkNaming);
    const wf::Plan plan(project.workflow, a.planOptions(project));
    throwIfInterrupted();
    const int errors = printIssues(plan, false, console);
    core::Array steps;
    for (const std::string& id : plan.order()) {
        steps.emplace_back(plan.at(id).label);
    }
    console.out << core::toJson(Value(core::Table{{"steps", std::move(steps)},
                                                  {"errors", static_cast<std::int64_t>(errors)},
                                                  {"folder", core::workflowDir(project)}}),
                                2)
                << '\n';
    return errors != 0 ? 1 : 0;
}

int writeRun(Arguments& a, Console& console) {
    const Naming& n = a.writeNaming;
    const core::Project project = workflowProject(a, n);
    wf::Plan plan(project.workflow, a.planOptions(project));
    throwIfInterrupted();
    wf::Selection ids;
    if (a.writeStep) {
        ids = stepIds(project, *a.writeStep);
    }
    const int errors = printIssues(plan, n.quiet, console);
    if (errors != 0 && !a.writeForce) {
        console.err << "error: the plan has errors (fix them or use --force to write the other steps)\n";
        return 1;
    }
    const std::string stampWas = project.workflow.stamp;
    wf::WriteReport report;
    core::logged(projectFile(n), "workflow write", "Generated the plan's files", {}, [&](core::LogEntry& entry) {
        report = plan.write(ids);
        throwIfInterrupted();
        // plan 4.5: the user steps' files and SHA-256, so a run can be reproduced elsewhere
        for (const std::string& line : wf::lua::userStepsUsed(plan)) {
            entry.output += line + "\n";
        }
        entry.folder = report.root;
        entry.files = report.written;
        entry.summary = std::to_string(report.written.size()) + " file(s) written, " +
                        std::to_string(report.skipped.size()) + " step(s) skipped";
    });
    if (!n.params.empty() && stampWas.empty() && !report.newStamp.empty() && !a.noSave) {
        // remember it so later writes keep the same names
        const std::string stamp = report.newStamp;
        core::editProjectWorkflow(core::pathFromUtf8(n.params), [&stamp](core::WorkflowParams& w) { w.stamp = stamp; });
    }
    core::Table skipped;
    for (const auto& [id, reason] : report.skipped) {
        skipped.emplace_back(id, reason);
    }
    console.out << jsonForConsole(Value(core::Table{{"folder", report.root},
                                                    {"written", textArray(report.written)},
                                                    {"skipped", std::move(skipped)},
                                                    {"master", report.master},
                                                    {"summary", report.summary}}))
                << '\n';
    console.out.flush();
    if (a.writeRun) {
        std::vector<std::string> written;  // the steps of --step (or the plan's order) that were not skipped
        for (const std::string& id : ids ? *ids : plan.order()) {
            bool wasSkipped = false;
            for (const auto& entry : report.skipped) {
                wasSkipped = wasSkipped || entry.first == id;
            }
            if (!wasSkipped) {
                written.push_back(id);
            }
        }
        return runPlanScripts(plan, written, projectFile(n), false, console, a.writeSeparate);
    }
    return 0;
}

int runRun(Arguments& a, Console& console) {
    const Naming& n = a.runNaming;
    const core::Project project = workflowProject(a, n);
    wf::Plan plan(project.workflow, a.planOptions(project));
    throwIfInterrupted();
    wf::Selection ids;
    if (a.runStep) {
        ids = stepIds(project, *a.runStep);
    }
    return runPlanScripts(plan, ids, projectFile(n), a.runForce, console, a.runSeparate);
}

int generateRun(Arguments& a, Console& console) {
    const Naming& n = a.generateNaming;
    core::Project project = workflowProject(a, n);
    const wf::Generators& registry = *a.planOptions(project).generators;
    const core::StepType& type = registry.type(a.generateTool);  // get_tool
    core::PlanNode& node = wf::scratchNode(project.workflow, type.name, &registry);
    core::Table settings = type.normalise(node.settings, nullptr, [](const std::string& w) { core::logWarning(w); });
    for (const std::string& assignment : a.set) {
        wf::applyToolOverride(type, settings, assignment);
    }
    node.settings = std::move(settings);
    node.step = a.generateStep;
    for (const std::string& item : a.input) {
        const std::size_t eq = item.find('=');
        if (eq == std::string::npos) {
            throw core::ValueError("--input expects PORT=PATH, got " + repr(item));
        }
        std::string joined;
        const std::string paths = item.substr(eq + 1);
        for (std::size_t start = 0; start <= paths.size();) {
            const std::size_t semicolon = std::min(paths.find(';', start), paths.size());
            if (semicolon > start) {
                joined += (joined.empty() ? "" : ";") + planAbsolute(std::string_view(paths).substr(start, semicolon - start));
            }
            start = semicolon + 1;
        }
        const std::string port = item.substr(0, eq);
        bool replaced = false;
        for (auto& [key, value] : node.files) {
            if (key == port) {
                value = joined;
                replaced = true;
            }
        }
        if (!replaced) {
            node.files.emplace_back(port, joined);
        }
    }
    wf::Plan plan = wf::singleStepPlan(project.workflow, node, a.planOptions(project));
    throwIfInterrupted();
    if (printIssues(plan, n.quiet, console) != 0) {
        return 1;
    }
    const std::string id = node.id;
    if (a.dryRun) {
        for (const auto& [stepId, files] : plan.generate(std::vector<std::string>{id})) {
            if (stepId != id) {
                continue;
            }
            for (const wf::GeneratedFile& f : files) {
                console.out << "===== " << f.name << '\n' << f.content << '\n';
            }
        }
        throwIfInterrupted();
        return 0;
    }
    const wf::WriteReport report = plan.write(std::vector<std::string>{id}, false);
    throwIfInterrupted();
    const wf::ResolvedStep& step = plan.at(id);
    const std::string folder = step.ctx ? step.ctx->folder : std::string();
    // os.path.join(report.root, directory)
    const std::string joined = report.root.ends_with('/') ? report.root + folder : report.root + "/" + folder;
    console.out << jsonForConsole(Value(
                       core::Table{{"folder", joined}, {"written", textArray(report.written)}, {"stamp", plan.stamp()}}))
                << '\n';
    console.out.flush();
    if (a.generateRun) {
        return runPlanScripts(plan, std::vector<std::string>{id}, projectFile(n), false, console);
    }
    return 0;
}

int templateRun(Arguments& a, Console& console) {
    if (a.templateName.empty()) {
        for (const wf::PlanTemplate& t : wf::planTemplates()) {
            console.out << padded(t.name, 16) << ' ' << t.label << '\n';
        }
        return 0;
    }
    if (a.templateProject.empty()) {
        throw core::ValueError("give the project to add the template to (--project)");
    }
    std::vector<core::PlanNode> added;
    const wf::Generators& generators = a.registry();
    core::editProjectWorkflow(core::pathFromUtf8(a.templateProject), [&](core::WorkflowParams& w) {
        double y = -180.0;  // max((n.y for n in wf.nodes), default=-180.0) + 220.0
        bool any = false;
        for (const core::PlanNode& node : w.nodes) {
            y = any ? std::max(y, node.y) : node.y;
            any = true;
        }
        added = wf::applyTemplate(w, a.templateName, 40.0, y + 220.0, &generators);
    });
    core::Array names;
    for (const core::PlanNode& node : added) {
        names.emplace_back(core::stepLabel(node.step) + " " + node.tool);
    }
    console.out << jsonForConsole(Value(core::Table{{"added", std::move(names)}, {"project", a.templateProject}}))
                << '\n';
    return 0;
}

// cmd_workflow_restraints. WG-24 (MDBridge's own; MDATK 0.1.2 unchanged): an error issue (r1 <= r2 <= r3
// <= r4 does not hold) or nothing to restrain ends the command with status 1 and no file written, where
// MDATK printed the issue and wrote the file (empty without pairs) with status 0; "the secondary
// structure contains no restrainable base pairs" is then an ERROR line, not a WARNING. --pairs (milestone
// 8 D7): the pairs, window and offset from the file the amber-restraints step writes
// (restraints::parsePairsFile), the same text as the step's helper would write from them.
// workflow continue (WG-32): the local stage of a cluster-mode step
int continueRun(Arguments& a, Console& console) {
    std::string root = a.continueRoot.empty() ? std::string() : planAbsolute(a.continueRoot);
    if (root.empty() && !a.continueProject.empty()) {
        Naming n;
        n.params = a.continueProject;
        root = core::workflowDir(workflowProject(n));
    }
    try {
        const wf::cluster::ContinueResult r = wf::cluster::continueStage(a.tarball, root, mdbridgeCommand());
        console.out << a.tarball << ": checked against its SHA-256 list and unpacked into " << r.root << '\n';
        for (const std::string& label : r.ran) {
            console.out << "ran " << label << '\n';
        }
        console.out << "wrote " << r.upload << '\n';
        console.out << "Next: copy " << core::posixpath::basename(r.upload) << " into the cluster's "
                    << (r.folder.empty() ? std::string("plan directory") : r.folder + "/") << " and run there: bash "
                    << core::posixpath::basename(r.nextScript) << " (stage " << r.stage + 1 << " of " << r.stages << ")\n";
        console.out.flush();
        if (!r.messages.empty()) {
            console.err << r.messages;
            console.err.flush();
        }
        return 0;
    } catch (const std::runtime_error& e) {
        console.out.flush();
        console.err << "error: " << e.what() << '\n';
        return 1;
    }
}

int restraintsRun(Arguments& a, Console& console) {
    std::vector<wf::rna::TypedPair> pairs;
    std::vector<wf::Issue> issues;
    wf::restraints::Settings s;
    if (a.restraints->count("--pairs") > 0) {
        wf::restraints::PairsFile file = wf::restraints::readPairsFile(a.pairs);
        pairs = std::move(file.pairs);
        s = file.settings;
        issues = wf::restraints::restraintIssues(pairs, s);
    } else {
        const wf::rna::Model model = wf::rna::buildModel(a.sequence, a.dotbracket);
        s.wobble = a.wobble;
        s.r1 = a.r.at(0), s.r2 = a.r.at(1), s.r3 = a.r.at(2), s.r4 = a.r.at(3);
        s.rk2 = a.rk.at(0), s.rk3 = a.rk.at(1);
        s.offset = a.offset;
        std::tie(pairs, issues) = wf::restraints::restraintPairs(model, s);
    }
    bool refused = false;
    for (const wf::Issue& issue : issues) {
        const bool nothing = issue.level == wf::kWarning && issue.message == wf::restraints::kNoRestrainablePairs;
        refused = refused || nothing || issue.level == wf::kError;
        console.err << (nothing ? std::string("ERROR") : upper(issue.level)) << ": " << issue.message << '\n';
    }
    console.err.flush();
    if (refused || pairs.empty()) {
        return 1;  // WG-24: nothing written
    }
    const wf::restraints::Parm7Names names = wf::restraints::readParm7Names(a.top);
    const std::string text = wf::restraints::restraintText(names, pairs, wf::restraints::restraintWindow(s), s.offset);
    writeText(a.output, text);
    std::int64_t count = 0;
    for (std::size_t at = text.find("&rst"); at != std::string::npos; at = text.find("&rst", at + 4)) {
        ++count;
    }
    console.out << jsonForConsole(Value(core::Table{{"output", planAbsolute(a.output)},
                                                    {"pairs", static_cast<std::int64_t>(pairs.size())},
                                                    {"restraints", count}}))
                << '\n';
    return 0;
}

}  // namespace

// ---- the command line ------------------------------------------------------------------------------

WorkflowCommands::WorkflowCommands(CLI::App& app, const NetworkBackend* network) : m_args(std::make_unique<Arguments>()) {
    Arguments& a = *m_args;
    a.network = network;
    a.workflow = app.add_subcommand("workflow", "script generators (FARFAR2, SimRNA, RNAMake, Amber, GROMACS, VMD) "
                                                "and the Project Planner");
    a.workflow->require_subcommand(0, 1);

    a.tools = a.workflow->add_subcommand("tools", "list step types, or the options of one");
    a.tools->add_option("tool", a.tool, "step type");

    a.check = a.workflow->add_subcommand("check", "resolve the project's plan and list its problems");
    addNaming(*a.check, a.checkNaming);

    a.write = a.workflow->add_subcommand("write", "write the plan's files, master script and summary");
    addNaming(*a.write, a.writeNaming);
    optionalInt(*a.write, "--step", a.writeStep, "only this step number");
    a.write->add_flag("--force", a.writeForce, "write the steps without errors even if others have errors");
    a.write->add_flag("--no-save", a.noSave, "do not store the new time stamp in the project");
    a.write->add_flag("--run", a.writeRun,
                      "then run the written steps' main scripts in plan order (stops at the first failure)");
    a.write->add_flag("--include-separate", a.writeSeparate,
                      "with --run: also run the scripts marked 'run separately' (e.g. production), each after its "
                      "step's main script, which then runs again for the rest of the step");

    a.run = a.workflow->add_subcommand("run", "run the plan's main scripts (already written) in plan order; each run "
                                              "is logged in the project file. A step whose separately run script has "
                                              "not finished is reported as waiting (exit status 75) and the steps after "
                                              "it are not started");
    addNaming(*a.run, a.runNaming);
    optionalInt(*a.run, "--step", a.runStep, "only this step number");
    // WG-13 (owner decision D14): scripts whose files differ from what the settings write are not run
    a.run->add_flag("--force", a.runForce, "run the scripts on disk even when the settings would write other files");
    a.run->add_flag("--include-separate", a.runSeparate,
                    "also run the scripts marked 'run separately' (e.g. production runs meant for a cluster), each "
                    "after its step's main script, which then runs again for the rest of the step, and before the "
                    "steps that read from it");

    a.generate = a.workflow->add_subcommand("generate", "stand-alone wizard: write one step's files");
    a.generate->add_option("tool", a.generateTool, "step type (see: mdbridge workflow tools)")->required();
    addNaming(*a.generate, a.generateNaming);
    {
        CLI::Option* step = a.generate->add_option_function<std::string>(
            "--step", [&a](const std::string& text) { a.generateStep = core::pythonInt(text); },
            "step number in the file names");
        step->check(CLI::Validator(
            [](std::string& text) { return core::tryPythonInt(text) ? std::string() : "invalid int value: " + text; },
            "INT"));
        lastWins(step);
    }
    a.generate->add_option("--set,-s", a.set, "option value, e.g. engine=pmemd.MPI or stages.5.nstlim=1000 (repeatable)")
        ->type_name("KEY=VALUE")
        ->allow_extra_args(false);
    a.generate->add_option("--input,-i", a.input,
                           "input file, e.g. structure=model.pdb (repeatable; ';' separates several)")
        ->type_name("PORT=PATH")
        ->allow_extra_args(false);
    a.generate->add_flag("--dry-run", a.dryRun, "print the files instead of writing them");
    a.generate->add_flag("--run", a.generateRun, "then run the step's main script");

    a.templates = a.workflow->add_subcommand("template", "list templates, or add one to a project's plan");
    a.templates->add_option("name", a.templateName, "template");
    lastWins(a.templates->add_option("--project,-p,--params", a.templateProject,
                                     "project to add the template to (saved in place)"));

    a.continueStage = a.workflow->add_subcommand(
        "continue", "cluster mode: run MDBridge's part of a step from a cluster stage's return tarball and pack the "
                    "upload tarball for the next cluster stage");
    a.continueStage->add_option("tarball", a.tarball, "the return tarball (<project>_<NN>_stage<k>-return_<time>.tar.gz)")
        ->required();
    lastWins(a.continueStage->add_option("--project,-p,--params", a.continueProject,
                                         "project file of the plan (default: the plan directory above the tarball or "
                                         "the current directory)"));
    lastWins(a.continueStage->add_option("--out-dir,-o", a.continueRoot, "plan directory"));

    a.restraints = a.workflow->add_subcommand("restraints", "write helix-preserving DISANG restraints for an existing "
                                                            "topology");
    lastWins(a.restraints->add_option("--top", a.top, "Amber topology (parm7)"))->required();
    // --sequence and --dotbracket, or --pairs (milestone 8 D7; checked when the command line is read)
    CLI::Option* sequence =
        lastWins(a.restraints->add_option("--sequence", a.sequence, "RNA sequence (chains separated by spaces)"));
    CLI::Option* dotbracket = lastWins(a.restraints->add_option("--dotbracket", a.dotbracket, "secondary structure"));
    CLI::Option* offset = a.restraints->add_option_function<std::string>(
        "--offset", [&a](const std::string& text) { a.offset = core::pythonInt(text); },
        "topology residue = sequence position + offset");
    offset->check(CLI::Validator(
        [](std::string& text) { return core::tryPythonInt(text) ? std::string() : "invalid int value: " + text; }, "INT"));
    lastWins(offset);
    CLI::Option* wobble = a.restraints->add_flag("--wobble", a.wobble, "also restrain G·U pairs");
    CLI::Option* r = floats(*a.restraints, "--r", a.r, 4, "R1 R2 R3 R4", "flat-bottom distances (Å)");
    CLI::Option* rk = floats(*a.restraints, "--rk", a.rk, 2, "RK2 RK3", "force constants (kcal/mol/Å²)");
    CLI::Option* pairs = lastWins(a.restraints->add_option(
        "--pairs", a.pairs,
        "pairs file of an amber-restraints step: the base pairs, window and offset (instead of --sequence, "
        "--dotbracket, --wobble, --r, --rk and --offset)"));
    pairs->type_name("FILE");
    for (CLI::Option* other : {sequence, dotbracket, offset, wobble, r, rk}) {
        pairs->excludes(other);
    }
    lastWins(a.restraints->add_option("--output,-o", a.output, "DISANG file"))->capture_default_str();
    a.restraints->parse_complete_callback([sequence, dotbracket, pairs] {
        if (pairs->count() == 0) {
            for (const CLI::Option* needed : {sequence, dotbracket}) {
                if (needed->count() == 0) {
                    throw CLI::RequiredError(needed->get_name() + " (or --pairs)");
                }
            }
        }
    });
}

WorkflowCommands::~WorkflowCommands() = default;

bool WorkflowCommands::parsed() const { return m_args->workflow->parsed(); }

int WorkflowCommands::run(Console& console) {
    Arguments& a = *m_args;
    if (a.workflow->get_subcommands().empty()) {
        console.out << a.workflow->help();
        return 2;
    }
    const InterruptScope interrupt;
    a.console = &console;
    try {
        if (a.tools->parsed()) {
            return toolsRun(a, console);
        }
        if (a.check->parsed()) {
            return checkRun(a, console);
        }
        if (a.write->parsed()) {
            return writeRun(a, console);
        }
        if (a.run->parsed()) {
            return runRun(a, console);
        }
        if (a.generate->parsed()) {
            return generateRun(a, console);
        }
        if (a.templates->parsed()) {
            return templateRun(a, console);
        }
        if (a.continueStage->parsed()) {
            return continueRun(a, console);
        }
        return restraintsRun(a, console);
    } catch (const wf::ScriptCancelled&) {
        throw;  // a script stopped: "cancelled" (MDATK's ScriptCancelled is a Cancelled)
    } catch (const core::Cancelled&) {
        if (!g_interrupted.load()) {
            throw;
        }
        // Ctrl-C outside a script: MDATK's KeyboardInterrupt
        console.out.flush();
        console.err << "interrupted\n";
        return 130;
    }
}

}  // namespace mdbridge::app::detail
