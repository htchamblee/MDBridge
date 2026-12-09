#pragma once
// The script wizard's work without widgets (milestone 7 W3-C; MDATK v0.0.4.1 gui/wizard.py
// _resolve, refresh_now, write_files, with the fixes of docs/DIFFERENCES.md "Script wizard"): which
// node of the project's [workflow] the wizard edits, the plan it resolves for that node (the node
// alone with the plan's naming when the wizard stands alone, the whole plan for a planner step),
// the preview of the step's files and its checks, and writing them.
//
// Nothing here touches the interface: the window hands a copy of the project (paths absolute) to
// preview() on a worker thread and shows the result on its own; write() runs where the window
// decides (a job of the host when the step may look compounds up on PubChem, LUA-18).

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mdbridge/core/project.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace mdbridge::app::wizard {

// The node the wizard edits: a planner step (workflow.nodes) or, stand-alone, the settings record of
// one step type (workflow.scratch).
struct NodeLocation {
    bool scratch = false;
    std::size_t index = 0;

    // Its field path: "workflow.nodes.3" / "workflow.scratch.0".
    std::string path() const;
    bool operator==(const NodeLocation&) const = default;
};

// Where node `nodeId` is: in workflow.scratch when `standalone`, else in workflow.nodes; nullopt
// when it is not there.
std::optional<NodeLocation> locateNode(const core::WorkflowParams& workflow, std::string_view nodeId, bool standalone);
const core::PlanNode* findNode(const core::WorkflowParams& workflow, std::string_view nodeId, bool standalone);
core::PlanNode* findNode(core::WorkflowParams& workflow, std::string_view nodeId, bool standalone);

// The stand-alone wizard's node id of step type `tool` (scratch_node: "wizard-<tool>").
std::string scratchId(std::string_view tool);

// Tool.normalise(settings) as the wizard fills in a step's defaults, with the settings the step type
// does not know (a later MDATK's) kept after the others instead of dropped (PRJ-09; DIFFERENCES WZ-06).
// Unusable values become the default with a warning to `warn`.
core::Table normaliseKeeping(const core::StepType& type, const core::Table& settings,
                             const std::function<void(const std::string&)>& warn = {});

// The step types' generators the wizard uses when its host gives none: the bundled Lua generators,
// loaded once, mdb.pubchem through the program's Qt transport (as `workflow generate`).
const workflow::Generators& defaultGenerators();

// Whether generating the files of `tool` with `settings` may look compounds up on PubChem (LUA-18):
// its generator is a Lua step whose pubchem setting is on. Such a step is written on the host's job
// thread, never inside the window's event loop; so is a user step (W3-D), whose generator may take
// up to the write's time limit.
bool mayLookUp(const workflow::Generators& generators, std::string_view tool, const core::Table& settings);

// What a plan of the wizard is made from.
struct PlanRequest {
    core::Project project;  // with absolute paths (core::ProjectDocument::resolvedProject)
    std::string nodeId;
    bool standalone = false;
    const workflow::Generators* generators = nullptr;  // nullptr: defaultGenerators()
    std::string mdbridge = "mdbridge";                 // workflow::mdbridgeProgram() in the program
    workflow::GeneratorLimits limits;
};

// The plan the wizard resolves (MDATK _resolve): stand-alone the node alone with the plan's naming
// (single_step_plan), otherwise the whole plan; its directory workflowDir(project), the project's groups.
// `preview`: StepContext::preview (no network or slow work). Throws what the plan engine throws.
workflow::Plan makePlan(const PlanRequest& request, bool preview);

// A port and the files along it, as the Files page lists them.
struct PortFiles {
    std::string port;
    std::vector<std::string> paths;
    std::string source;       // the producing step's id ("" chosen by hand)
    std::string sourceLabel;  // its label ("chosen file")
};

// What the wizard shows of the step (refresh_now).
struct Preview {
    bool found = false;                // the step is in the plan
    std::string label;                 // the step's label ("01 · Amber · MD stages")
    std::vector<core::Issue> issues;   // the step's checks, then "cannot generate the files: ..."
    std::vector<workflow::GeneratedFile> files;  // the files Write writes (none with errors)
    std::vector<core::Port> inputPorts;          // the step type's input ports for these settings
    std::vector<PortFiles> outputs;              // by output port
    std::vector<PortFiles> inputs;               // the resolved inputs
    std::string stamp;                 // the plan's stamp ("" without one)
    std::string root;                  // the plan directory
    std::string folder;                // os.path.join(root, the step directory)
    std::string error;                 // the plan could not be made (then nothing else is set)
};

// Resolves and previews the step (StepContext::preview: no PubChem lookups). Never throws.
Preview preview(const PlanRequest& request);

// What Write did.
struct WriteResult {
    bool written = false;         // the files were written (report)
    bool hadErrors = false;       // nothing was written: the step has errors now
    std::string error;            // nothing was written: why ("" otherwise)
    workflow::WriteReport report;
    std::string stamp;            // the plan's stamp
    std::vector<workflow::ScriptJob> jobs;  // with `run`: the step's main scripts
    std::vector<std::string> separate;      // and its scripts run separately
    std::vector<workflow::ScriptJob> withSeparate;  // the jobs with those scripts (WG-46; empty without any)
};

// write_files: the step's files (no master script) under the step log entry "workflow write",
// "Script wizard: <step type label>" of `projectFile` (files written, "N file(s) written"); with
// `run` also the scripts a run of the step starts. Never throws (core::Cancelled excepted, when the
// limits' cancel is set).
WriteResult write(const PlanRequest& request, const std::filesystem::path& projectFile, bool run);

// os.path.dirname of a written file ('/' or, on Windows, '\\' separates).
std::string parentFolder(std::string_view path);

}  // namespace mdbridge::app::wizard
