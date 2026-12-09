#pragma once
// The Project Planner's engine: MDATK v0.0.4.1's mdatk/workflows/plan.py with MDBridge's fixes
// (docs/specs/m7-plan.md section 5: WG-02 master, WG-03, WG-14, WG-15; docs/DIFFERENCES.md
// "Workflow: the plan engine").
//
// A plan is the directed graph of core::WorkflowParams (the [workflow] table of a project).
// Resolving it walks the steps in dependency order, hands every step the files its upstream steps
// will produce (or the files chosen by hand), runs the step's checks and collects the files of its
// own outputs. Writing it generates every step's files into <plan directory>/<NN>_<tag>/ plus a master
// script and a Markdown summary named <project>_00_plan_<stamp>.{sh,md}.
//
// The behaviour of each step type comes from its Generator (context.hpp), its schema from core.

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mdbridge/core/project.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/cluster.hpp"
#include "mdbridge/workflow/context.hpp"

namespace mdbridge::workflow {

// Node ids a call is limited to; std::nullopt: every step.
using Selection = std::optional<std::vector<std::string>>;

// step_title: "<NN> · <title or the step type's label>" (the bare title for step types that write
// no files, the tool name itself for an unknown step type). The step type is looked up in
// `generators` (a project's registry, so its user steps have their labels), else among the built-ins.
std::string stepTitle(const core::PlanNode& node, const Generators* generators = nullptr);

// One step of a resolved plan (plan.ResolvedStep).
struct ResolvedStep {
    core::PlanNode node;
    // nullptr: an unknown step type. Both stay valid while the Plan lives (it holds the generators it
    // uses, and a user step's schema belongs to its generator: US-01).
    const core::StepType* type = nullptr;
    const Generator* generator = nullptr;  // set whenever `type` is
    core::Table settings;                  // normalised (StepType::normalise)
    // The step type's ports for these settings (Generator::inputPorts / outputPorts).
    std::vector<core::Port> inputPorts;
    std::vector<core::Port> outputPorts;
    std::optional<StepContext> ctx;        // unset for unknown step types and steps in a loop
    PortValues outputs;                    // with source and source label set
    std::vector<Issue> issues;
    std::string label;                     // stepTitle(node)

    // generate(): the generator's files with the citation block inserted; `generated` once tried.
    std::vector<GeneratedFile> files;
    bool generated = false;
    std::string generateError;  // what() of a generator that threw (the files are then empty)
    // Cluster mode (WG-31 / WG-32): what cluster::transform made of the files (set once generated in a
    // plan with cluster mode on; `files` are then its files).
    std::shared_ptr<const cluster::StepPlan> cluster;

    // Cluster mode: the step stops after its first cluster stage for MDBridge on this machine.
    bool staged() const { return cluster != nullptr && !cluster->stages.empty(); }

    bool known() const { return type != nullptr; }
    // A known step type that writes files (Tool.generates).
    bool generates() const { return type != nullptr && type->generates; }
    // No issue of level "error".
    bool ok() const;
    // The worst level: "error", "warning", "info" or "ok".
    std::string_view level() const;
};

// A script of the plan the runner starts (MDATK's runner.ScriptJob), in plan order.
struct ScriptJob {
    std::string nodeId;
    std::int64_t step = 0;
    std::string title;                   // the step's label
    std::string path;                    // absolute
    std::vector<std::string> citations;  // reference keys of the step's resources (step_citations)
    // MDATK 0.0.10 / 0.0.13 (milestone 9 B1, WG-46): the steps (node ids) of this run it reads from, directly or
    // not (a step that waits, or was not started, keeps them from starting); the step's scripts marked "run
    // separately" (absolute: its main script waits for them); the role, "run" or "run-separate" (one of those,
    // run on request after its step's main script); `again`: the main script once more after its step's separate
    // scripts (plan.jobs with includeSeparate), for its part after them and its end; it runs only when its first
    // run waited for them.
    std::vector<std::string> after = {};
    std::vector<std::string> separate = {};
    std::string role = std::string(kRoleRun);
    bool again = false;

    // "waiting for a separately run script: <names of `separate`>"
    std::string waitingMessage() const;
};

struct WriteReport {
    std::string root;
    std::vector<std::string> written;                          // absolute paths, in writing order
    std::vector<std::pair<std::string, std::string>> skipped;  // node id -> reason, in plan order
    std::string master;   // absolute path ("" when not written)
    std::string summary;
    // The stamp fixed by this write: the workflow had none and uses one (save it into the project, as
    // `workflow write` does); "" otherwise.
    std::string newStamp;
};

// How the scripts of this program start MDBridge (owner decision D6; PlanOptions::mdbridge): the
// AppImage's own path when MDBridge runs as an AppImage (Linux: the runtime's APPIMAGE and APPDIR),
// else "mdbridge" from PATH (also on Windows, whose bash scripts run on Linux / WSL / a cluster,
// where the program's .exe path means nothing).
std::string mdbridgeProgram();

struct PlanOptions {
    // The plan directory (made absolute against the current directory). Needed for writing; without it,
    // paths stay plan-relative.
    std::string root;
    std::vector<core::ResidueGroup> groups;
    // The stamp to use instead of the workflow's (Plan(..., stamp=...)).
    std::optional<std::string> stamp;
    // Where the generators and the step types come from: the open project's registry (its
    // ProjectSteps, with its user steps; default: workflow::generators(), the built-in step types
    // without generators). Read while the plan resolves; the plan keeps the generators it uses.
    const Generators* generators = nullptr;
    // StepContext::mdbridge and the summary's line about it (D3, D6): "mdbridge" from PATH, or the
    // AppImage's own path (mdbridgeProgram() gives the running program's).
    std::string mdbridge = "mdbridge";
    // StepContext::preview for every step (the wizard's live preview).
    bool preview = false;
    // What the generator calls of each operation of the plan may use together, and the window's
    // Cancel (LUA-11).
    GeneratorLimits limits;
    // Cluster mode (WG-31): how write() runs MDBridge's part of the scripts (the program's own commands,
    // in this process; app::mdbridgeCommand()). Unset: a step with such a part is skipped by write()
    // ("cluster mode needs MDBridge's commands").
    cluster::Command mdbridgeCommand;
    // Cluster mode: AmberTools' directory on this machine ("" none); unset: cluster::localAmberhome().
    std::optional<std::string> amberhome;
};

class Plan {
public:
    // Plan(workflow, root, groups, stamp): resolves the plan. The stamp is options.stamp, else the
    // workflow's, else a new one (core::newStamp(core::clockNow())); "" when the workflow uses none.
    explicit Plan(core::WorkflowParams workflow, PlanOptions options = {});

    // The plan's workflow (write() sets its stamp when it had none).
    const core::WorkflowParams& workflow() const { return m_workflow; }
    const std::string& root() const { return m_root; }
    const std::string& stamp() const { return m_stamp; }
    const std::string& project() const { return m_project; }  // sanitised project name
    // [workflow] cluster_mode (D12, WG-31): no script calls MDBridge.
    bool clusterMode() const { return m_workflow.cluster_mode.value_or(false); }
    // Plan-wide problems (duplicate ids, edges to missing steps, shared step numbers).
    const std::vector<Issue>& issues() const { return m_issues; }
    // The resolved steps in dependency order (steps in a loop are left out).
    const std::vector<std::string>& order() const { return m_order; }
    // Every step id in the workflow's order (duplicates and empty ids left out).
    std::vector<std::string> stepIds() const;
    // The order, then the steps outside it (all_issues' order).
    std::vector<std::string> allStepIds() const;
    const ResolvedStep* step(std::string_view id) const;
    // Throws std::out_of_range(id) for an unknown id.
    const ResolvedStep& at(std::string_view id) const;

    // all_issues: (node id or "" for the plan, issue) of the plan, then of each step of allStepIds().
    std::vector<std::pair<std::string, Issue>> allIssues() const;
    // An error in the plan or in any of the steps (of `ids`).
    bool hasErrors(const Selection& ids = std::nullopt) const;
    // `path` joined to the plan directory when relative.
    std::string nodePath(std::string_view path) const;

    // The step's files (generated on first use): nothing for unknown steps, steps that write no
    // files or steps with errors.
    const std::vector<GeneratedFile>& files(std::string_view id);
    // generate(): the files of every step of `ids` in plan order that generates and has no errors.
    std::vector<std::pair<std::string, std::vector<GeneratedFile>>> generate(const Selection& ids = std::nullopt);

    // In cluster mode (WG-31) write() first writes a step's other files, then runs the MDBridge calls
    // its scripts no longer make (PlanOptions::mdbridgeCommand, in the step directory's terms) and puts
    // the SHA-256 of their inputs and results into the scripts; a call that fails skips the step with
    // "cluster mode: <call> failed when the plan was written: <messages>".
    //
    // write(): the files of every step without errors of `ids` (all steps by default); the master
    // script and the summary when `master` and the whole plan is written. Atomic per file (a
    // temporary file renamed over the old one; on Windows retried while another program holds the
    // file, WG-14), executables with mode 0755. A step whose generator gives a name that
    // generatedNameProblem refuses, or the name of the master script or summary, is skipped with
    // the reason; names that differ only in case count as the same file (WP-04). Never writes
    // through a symbolic link or junction below the plan directory (WP-05). Throws
    // std::invalid_argument("no plan directory set") without a root and
    // std::filesystem::filesystem_error when a file cannot be written (or would be written through
    // a link).
    WriteReport write(const Selection& ids = std::nullopt, bool master = true);

    // The master script and the summary (generating the steps' files first where needed).
    std::string masterScript();
    std::string summaryText();

    // ---- what the runner needs (W1-C)
    // plan_jobs: the main scripts ("run" files) of the steps of `ids` without errors, in plan
    // order, whether written or not (MDATK 0.0.4.1; the runner removes the steps that read from a
    // step with errors, WG-02, with brokenSources / readersOf). With `includeSeparate` (MDATK 0.0.10 /
    // 0.0.13, WG-46) each step's scripts marked "run separately" follow its main script, and then its main
    // script once more (ScriptJob::again).
    std::vector<ScriptJob> jobs(const Selection& ids = std::nullopt, bool includeSeparate = false);
    // separate_scripts: the "run-separate" files of the steps of `ids` (absolute): listed, started only with
    // jobs(ids, true).
    std::vector<std::string> separateScripts(const Selection& ids = std::nullopt);
    // WG-02: the steps with errors that step `id` reads from, directly or through other steps (every
    // edge of the workflow counts), in allStepIds() order.
    std::vector<std::string> brokenSources(std::string_view id) const;
    // The steps that read from any of `ids`, directly or not (edges of the workflow), in allStepIds()
    // order, `ids` themselves left out unless they read from another one.
    std::vector<std::string> readersOf(const std::vector<std::string>& ids) const;
    // step_resources / step_citations: the step's resources (unique) and their reference keys.
    std::vector<std::string> stepResources(std::string_view id) const;
    std::vector<std::string> stepCitations(std::string_view id) const;

private:
    ResolvedStep* find(std::string_view id);
    void resolve();
    std::vector<core::PlanEdge> validEdges();
    void resolveStep(ResolvedStep& step, const std::vector<core::PlanEdge>& incoming,
                     std::vector<Consumer> consumers);
    void checkStepsAndNames();
    void checkSharedOutputs();
    void generateStep(ResolvedStep& step);
    bool selected(const Selection& ids, const std::string& id) const;

    core::WorkflowParams m_workflow;
    PlanOptions m_options;
    const Generators* m_generators = nullptr;
    std::vector<std::unique_ptr<Generator>> m_fallbacks;  // schema-only generators (no generator loaded)
    std::vector<std::shared_ptr<const Generator>> m_held;  // the registry's generators the steps use (US-01)
    std::string m_root;
    std::string m_stamp;
    std::string m_project;
    std::string m_today;
    std::vector<Issue> m_issues;
    std::vector<ResolvedStep> m_steps;  // workflow order
    std::map<std::string, std::size_t, std::less<>> m_index;
    std::vector<std::string> m_order;
    std::string m_amberhome;  // cluster mode: AmberTools on this machine
};

// ---- the stand-alone wizard and the analysis link ----------------------------------------------

// scratch_node: the stand-alone wizard's settings record of step type `tool` in workflow.scratch,
// created on first use (id "wizard-<tool>", step 1, the normalised defaults). The reference is valid
// until the next change of workflow.scratch. Throws std::out_of_range for an unknown step type (of
// `generators`, a project's registry; default: the built-ins).
core::PlanNode& scratchNode(core::WorkflowParams& workflow, std::string_view tool,
                            const Generators* generators = nullptr);

// single_step_plan: a plan of `node` alone with the workflow's naming (inputs are hand-picked).
Plan singleStepPlan(const core::WorkflowParams& workflow, const core::PlanNode& node, PlanOptions options = {});

// analysis_inputs: the absolute topology and trajectory paths feeding an analysis step ("" and none
// when it has no context or no such inputs). Throws std::out_of_range for an unknown node id.
std::pair<std::string, std::vector<std::string>> analysisInputs(const Plan& plan, std::string_view nodeId);

// cli.apply_tool_override: KEY=VALUE for a setting of `type` in `settings` (normalised settings);
// records of repeated sections as section.index.key (stages.5.nstlim=1000), a whole section as a
// JSON list (stages=[...]). Values of option kinds other than text / multiline / file are read as
// JSON when they are JSON. Throws std::invalid_argument with MDATK's messages ("expected KEY=VALUE,
// got 'x'", "stages.9.nstlim: there is no record 9 (0-5)", the option's coerce message; for an
// unknown setting "vmd has no setting 'x' (see: mdbridge workflow tools vmd)", MDATK's with the
// command MDBridge has, WC-01), std::out_of_range(key) for an unknown record option.
void applyToolOverride(const core::StepType& type, core::Table& settings, std::string_view assignment);

// ---- templates ---------------------------------------------------------------------------------

struct TemplateStep {
    std::string key;
    std::string tool;
    int column = 0;
    int row = 0;
    core::Table settings;
};

struct TemplateEdge {
    std::string source, output, target, input;  // template keys and ports
};

struct PlanTemplate {
    std::string name;
    std::string label;
    std::vector<TemplateStep> steps;
    std::vector<TemplateEdge> edges;
};

// TEMPLATES of plan.py, in its order: amber, farfar2-amber, builder-amber, cryoem-refine,
// amber-gromacs.
const std::vector<PlanTemplate>& planTemplates();

// Grid of the template layout on the canvas (COLUMN_DX, ROW_DY).
inline constexpr double kTemplateColumnDx = 280.0;
inline constexpr double kTemplateRowDy = 190.0;

// apply_template: adds the template's steps (numbered after the existing ones; step types without
// a schema left out) at x + column * 280, y + row * 190 and connects them (connections that fail
// are left out). Returns the added nodes. Throws std::out_of_range("unknown template 'x' (known:
// amber, ...)").
std::vector<core::PlanNode> applyTemplate(core::WorkflowParams& workflow, std::string_view name, double x = 40.0,
                                          double y = 40.0, const Generators* generators = nullptr);

// ---- graph edits -------------------------------------------------------------------------------

// new_node_id: "n<k>", k from the node count + 1 upwards, the first id not in use.
std::string newNodeId(const core::WorkflowParams& workflow);

// next_step: one more than the highest step number of the steps that write files (1 for none).
// Step types are looked up in `generators` (default: the built-ins).
std::int64_t nextStep(const core::WorkflowParams& workflow, const Generators* generators = nullptr);

// add_node: a new node with the step type's normalised settings, the next step number (0 for step
// types that write no files) unless `step` is given. Returns a copy of the node added. Throws
// std::out_of_range("unknown step type 'x'"). Step types are looked up in `generators` (a project's
// registry, for its user steps; default: the built-ins).
core::PlanNode addNode(core::WorkflowParams& workflow, std::string_view tool, double x = 40.0, double y = 40.0,
                       std::optional<std::int64_t> step = std::nullopt, std::string title = {},
                       const core::Table& settings = {}, const Generators* generators = nullptr);

// remove_node: the node and every connection to or from it.
void removeNode(core::WorkflowParams& workflow, std::string_view nodeId);

// connect: adds a connection, replacing any other one into a single-file input; an identical one is
// not added twice. Throws std::out_of_range("unknown step") / ("unknown port") / (the step type of
// a node whose type is unknown), std::invalid_argument("a step cannot feed itself"),
// ("<input label> accepts <kinds>, not <kind>"), ("this connection would create a loop").
core::PlanEdge connect(core::WorkflowParams& workflow, std::string_view source, std::string_view output,
                       std::string_view target, std::string_view input, const Generators* generators = nullptr);

// ---- time stamps -------------------------------------------------------------------------------

// WG-15: the planner's New stamp: the stamp of `now`, or, when that is not later than `current` (the
// same minute, or a clock set back), the minute after `current`; never `current` itself. A
// `current` that is no stamp is ignored.
std::string newStampAfter(const core::DateTime& now, std::string_view current);

}  // namespace mdbridge::workflow
