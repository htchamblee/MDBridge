#pragma once
// Plans in the interface (milestone 7 W3-A, for the planner W3-B and the script wizard W3-C): how a
// window's plan gets its PlanOptions, the same as the `workflow` commands' (workflow_commands.cpp
// planOptions): the plan directory and residue groups of the project, the program's generators (the
// bundled Lua steps with mdb.pubchem through the program's PubChem transport, LUA-18), how the
// scripts start MDBridge (D6) and the per-operation limits with the job's Cancel (LUA-11).
//
// A plan whose generators may look compounds up (mdb.pubchem: the restraint dictionaries with
// "Fetch from PubChem") must be resolved and written on a job thread, never inside the window's
// event loop: the Qt transport refuses there (pubchem_qt.cpp). So:
//
//     const core::Project project = host.document().resolvedProject();   // a copy for the thread
//     host.jobs().start(tr("Writing the plan"),
//         [project](const core::Reporter& reporter) {
//             workflow::Plan plan(project.workflow, rnado::planOptions(project, reporter));
//             return plan.write();
//         },
//         [](const workflow::WriteReport& report) { ... show it ... });
//
// or runPlanJob() below, which does the same. Checks that never write (the issues of a step, a
// preview) may run on the interface thread with planOptions(project) (no Cancel): a generator's
// mdb.pubchem fails there instead of blocking, as LUA-18 says.

#include <functional>
#include <utility>

#include <QString>

#include "gui/jobs/job_runner.hpp"
#include "gui/tools/host.hpp"
#include "mdbridge/core/progress.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace mdbridge::app::rnado {

// The program's step generators: workflow::lua's bundled steps, their mdb.pubchem through Qt
// Network (the `mdbridge` program's transport, also on a job thread); loaded on first use, shared by
// every window of the process (LuaStep may be called from several threads). User steps (W3-D) are
// added by their loader.
const workflow::Generators& programGenerators();

// workflow_commands.cpp's planOptions for a window's project (`project` with its paths resolved:
// ProjectDocument::resolvedProject()): root core::workflowDir(project), its groups, `generators`,
// mdbridge workflow::mdbridgeProgram(). With `reporter` the limits' Cancel is the job's
// (reporter.cancelFlag()), so Cancel stops a generator (LUA-11); the reporter must outlive the plan.
workflow::PlanOptions planOptions(const core::Project& project, const core::Reporter* reporter = nullptr,
                                  const workflow::Generators& generators = programGenerators());
inline workflow::PlanOptions planOptions(const core::Project& project, const core::Reporter& reporter,
                                         const workflow::Generators& generators = programGenerators()) {
    return planOptions(project, &reporter, generators);
}

// Runs `work(plan, reporter)` on the host's job thread (one job at a time, its progress bar and
// Cancel) with the plan of `project` (a copy, paths resolved) resolved there with planOptions(project,
// reporter); `onSuccess(result)` on the interface thread. False when no job started (another runs).
template <class Work, class Success>
bool runPlanJob(tools::Host& host, const QString& title, core::Project project, Work work, Success onSuccess,
                jobs::JobRunner::FailureHandler onFailure = {}) {
    return host.jobs().start(
        title,
        [project = std::move(project), work = std::move(work)](const core::Reporter& reporter) mutable {
            workflow::Plan plan(project.workflow, planOptions(project, reporter));
            return work(plan, reporter);
        },
        std::move(onSuccess), std::move(onFailure));
}

}  // namespace mdbridge::app::rnado
