#pragma once
// MDATK's `workflow` commands on the workflow library (milestone 7, docs/specs/m7-plan.md 1.8):
//   workflow tools [TOOL]       the step types by category, or one step type's ports and options
//   workflow check              resolve the project's plan and list its problems
//   workflow write              write the plan's files, master script and summary (--step, --force,
//                               --no-save, --run)
//   workflow run                run the plan's main scripts (--step, --force)
//   workflow generate TOOL      the stand-alone wizard: one step's files (--set, --input, --dry-run,
//                               --run)
//   workflow template [NAME]    list the templates, or add one to a project's plan
//   workflow restraints         helix-preserving DISANG restraints for an existing topology
//   workflow continue TARBALL   cluster mode (MDBridge's own, D12, WG-32): the local stage of a step
//                               from a cluster stage's return tarball, packing the upload tarball
// with MDATK v0.0.4.1's options, output texts, JSON, step-log entries and exit statuses (cli.py
// cmd_workflow_*, _run_plan_scripts, apply_tool_override, _print_issues, _edit_project_workflow).
// MDBridge's differences are those of the workflow library (WG-xx, WP-xx, WR-xx, LUA-xx, the step
// types' entries) and of the commands (docs/DIFFERENCES.md "Workflow: the commands", WC-xx). Internal to
// mdbridge::commands.

#include <memory>
#include <string>
#include <vector>

#include "commands.hpp"
#include "pubchem.hpp"

namespace CLI {
class App;
}

namespace mdbridge::app::detail {

class WorkflowCommands {
public:
    // Adds `workflow` and its actions to `app`. `network` (may be null: no lookups) is the PubChem
    // transport the restraint-dictionary step's mdb.pubchem uses while files are written (LUA-18,
    // M6 D7); it must outlive the commands.
    WorkflowCommands(CLI::App& app, const NetworkBackend* network);
    ~WorkflowCommands();
    WorkflowCommands(const WorkflowCommands&) = delete;
    WorkflowCommands& operator=(const WorkflowCommands&) = delete;

    // `workflow` (or one of its actions) was given.
    bool parsed() const;
    // Runs the action given: its exit status (0, 1; a group without its action prints its help and
    // gives 2). Errors propagate (CoreCommands::run reports them as "error: <message>"). Ctrl-C
    // (SIGINT, caught while the action runs, WC-02) cancels the generators and a running script: a
    // stopped script ends the action with workflow::ScriptCancelled ("cancelled", 130), Ctrl-C
    // elsewhere prints "interrupted" and gives 130, as MDATK's KeyboardInterrupt.
    int run(Console& console);

    struct Arguments;

private:
    std::unique_ptr<Arguments> m_args;
};

}  // namespace mdbridge::app::detail
