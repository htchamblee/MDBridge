#pragma once
// What the workflow tools need from the window that hosts them: MDATK 0.1.2's gui/host.py `Host`
// (milestone 6 W3-B: the PDB clean-up and the structure builder; milestone 7: the planner and the
// script wizard). The tools use nothing else of their window, so RNAdo (milestone 7 W3-A, owner
// decision D7) hosts them, and a test can host them with any object that implements this.
//
// Everything here is called on the interface thread; callbacks are called there too.
//
// Not here (MDATK 0.1.2, later than this milestone): parallel runs and their CPU / GPU budgets,
// and stop_step (stopping one step of a run while the others go on), which need them.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <QString>

#include "mdbridge/workflow/plan.hpp"
#include "mdbridge/workflow/runner.hpp"

class QWidget;

namespace mdbridge::core {
class ProjectDocument;
}

namespace mdbridge::app {

class Prompter;

namespace jobs {
class JobRunner;
}

namespace tools {

// The program's built-in step types' generators (the bundled Lua steps, mdb.pubchem through the
// program's Qt transport): one registry for the process, made on first use. A project's own
// registry (W3-D: workflow::lua::ProjectSteps) starts from it.
const workflow::Generators& programGenerators();

// What runScripts runs (0.1.2 run_scripts: jobs, separate, with_separate).
struct ScriptRunRequest {
    // The main scripts, in the order they run (workflow::selectRun's jobs).
    std::vector<workflow::ScriptJob> jobs;
    // The scripts the steps run separately (production): listed in the confirmation, not started.
    std::vector<std::string> separate;
    // When not empty: the jobs with those separate scripts included, each right after its step's
    // main script; the confirmation then offers to run them too.
    std::vector<workflow::ScriptJob> withSeparate;
};

// The end of a run started by runScripts.
enum class RunOutcome { Succeeded, Failed, Cancelled };

class Host {
public:
    Host() = default;
    virtual ~Host() = default;
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    // ---- the window, the project, messages (milestone 6) ----

    // The window the tools stay above (Qt's transient parent); null for none.
    virtual QWidget* window() = 0;
    // The open project (0.1.2: `project`; the planner and the wizard edit its [workflow] through
    // the document's edits, so undo and the modified marker cover them).
    virtual core::ProjectDocument& document() = 0;
    // The project file whose step log records what the tools run (0.1.2: `project_path`); empty
    // for an unsaved project or an opened parameter log, whose steps are not logged.
    virtual std::filesystem::path projectPath() const = 0;
    // A message for the window's log ("PDB clean-up: wrote out.pdb"; in RNAdo the output log panel).
    virtual void appendLog(const QString& text) = 0;
    // A problem / a result: logged and shown.
    virtual void error(const QString& text, const QString& detail = QString()) = 0;
    virtual void info(const QString& text, const QString& detail = QString()) = 0;
    // Saves the project (asks for a file without one, or always with `saveAs`); false when it was
    // not saved. In RNAdo this saves only the plan into the file (co-editing, W3-A).
    virtual bool saveProject(bool saveAs = false) = 0;
    // The questions and messages of the host (tests answer them).
    virtual Prompter& prompter() = 0;

    // ---- milestone 7 ----

    // Background work of the tools (writing a plan whose generators look compounds up on PubChem
    // runs there, never inside the window's event loop: LUA-18; one job at a time, with the
    // window's progress bar and Cancel). A job's Reporter says when Cancel was pressed; tools pass
    // that on to PlanOptions::limits.cancel (LUA-11).
    virtual jobs::JobRunner& jobs() = 0;

    // 0.1.2 without_edit: runs `change`, which adjusts the plan without the user's edit (a script
    // wizard opening a step fills in its defaults); a project without unsaved changes has none
    // afterwards, and the change is no undo step of its own.
    virtual void withoutEdit(const std::function<void()>& change) = 0;

    // 0.1.2 run_scripts: after a confirmation that lists the scripts (and the separate ones), runs
    // them in the background through workflow::runJobs: one at a time, each logged in the
    // project's step log, every line in the log marked with its step. `onState(job, state)` as the
    // runner reports each job's state; `onFinished(outcome)` once the run has ended. False when no
    // run started (nothing to run, the user declined, a run or another job is still going, or
    // scripts cannot run here: on Windows the host says where to run them, D12).
    virtual bool runScripts(const ScriptRunRequest& request, QWidget* parent,
                            std::function<void(const workflow::ScriptJob& job, workflow::JobState state)> onState = {},
                            std::function<void(RunOutcome outcome)> onFinished = {}) = 0;
    // A run started by runScripts is going.
    virtual bool scriptsRunning() const = 0;
    // 0.1.2 stop_scripts: stops the running script (its process group, WG-16) and the run.
    virtual void stopScripts() = 0;

    // 0.1.2 use_for_analysis: the files the plan's analysis step reads, for the analysis window
    // (its *Use the plan's files* reads them from the saved plan, so RNAdo saves the plan first,
    // asking, and says where to take them).
    virtual void useForAnalysis(const std::string& topology, const std::vector<std::string>& trajectories,
                                bool clean = true) = 0;

    // The step types of the open project (W3-D, one registry per open project: the built-ins and the
    // project's user steps): what the planner's Add step lists, what plans resolve with
    // (PlanOptions::generators), where schemas are looked up. Default: programGenerators().
    virtual const workflow::Generators& stepTypes();

    // The script wizard on the plan's step `nodeId` (*Edit in wizard…*), or stand-alone with its
    // scratch settings when `nodeId` is empty; one wizard per step, shown again when it is open.
    virtual void openWizard(const std::string& nodeId = {}) = 0;
};

}  // namespace tools
}  // namespace mdbridge::app
