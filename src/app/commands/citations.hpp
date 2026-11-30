#pragma once
// What a project cites (owner decision D14, AP-16; docs/DIFFERENCES.md CMD-06): the references of
// the resources its settings use, its planner steps' and the pipeline's (projectResourceIds:
// MDATK's project_resources, CIT-07; core::citations::keysFor), followed by the run-time references
// its cached results record (meta "citation_keys" of the entries of the cache manifest's latest run:
// the energy analysis' force fields, the covalent radii of a bond guess; core::citations::withRunKeys,
// CIT-06). Used by the `citations` command, the parameter log of a run and the windows' About and
// Export citations (BibTeX) actions. No Qt.

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "mdbridge/core/citations.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/context.hpp"

namespace mdbridge::workflow::lua {
struct LoadOptions;
}

namespace mdbridge::app {

struct ProjectCitations {
    // the settings' resources with their references, in first-use order (core::citations::grouped)
    std::vector<std::pair<core::citations::Resource, std::vector<core::citations::Reference>>> groups;
    std::vector<std::string> settingsKeys;  // keysFor(the resources)
    // the citation_keys of the analyses of the cache manifest's last run, in its order, before
    // filtering (none when there is no manifest or one of its entries cannot be loaded)
    std::vector<std::string> cacheKeys;
    std::vector<std::string> keys;     // withRunKeys(settingsKeys, cacheKeys): what is cited
    std::vector<std::string> runOnly;  // the keys the cached results add (in keys, not in settingsKeys)
    // US-04: the project's user steps were left out (StepTypeOptions::userStepsLeftOut)
    bool userStepsLeftOut = false;
};

// The line the windows show when a project's user steps are left out of its citations (US-04).
inline constexpr const char* kUserStepsNotCited =
    "User steps not cited: the project was opened from another place and names files outside its directory; "
    "open it in RNAdo to review them.";

// ---- the planner steps' resources (CIT-07) -------------------------------------------------------

// The program's built-in step types for citing a plan: the bundled generators, loaded on first use
// without network services (so mdb.pubchem has no transport), shared and safe to use from several
// threads.
const workflow::Generators& citationStepTypes();

// MDATK's plan_resources(Plan(project.workflow, project.workflow_dir, project.groups)) as its
// project_resources builds it: the plan of `project` (paths resolved) resolved with the step types
// `stepTypes` (a project's registry, with its user steps), then the resources of every step in plan
// order whose step type generates files (ResolvedStep::generates; steps with errors too, steps in a
// loop of connections not: Plan::order), one list per step (Plan::stepResources). Empty when the plan
// has no steps, and when it cannot be resolved or a generator fails ("failure -> pipeline only", as
// MDATK catches ValueError, KeyError and OSError; here any error). Never looks anything up on the
// network: the plan is resolved, never written, and in preview (StepContext::preview), where
// mdb.pubchem refuses (LUA-18); each operation has 10 s (the planner's limit on the interface thread,
// PL-11), as About runs on that thread.
std::vector<std::vector<std::string>> planStepResources(const core::Project& project,
                                                        const workflow::Generators& stepTypes);

// project_resources(project): core::citations::projectResources(project, planStepResources(...)):
// the planner steps' resources, then the pipeline's, each once.
std::vector<std::string> projectResourceIds(const core::Project& project, const workflow::Generators& stepTypes);
// How the project's own step types are loaded for its citations (the overloads with a project file).
struct StepTypeOptions {
    // Where nobody has answered US-04's question (the analysis window, the parameter log): the user
    // steps are used only when the project was not opened from another place or names no path outside
    // its directory (workflow::openedFromAnotherPlace, workflow::outsidePaths: the condition under which
    // RNAdo asks, user_steps::checkPathsAtOpen); otherwise the plan resolves with the built-in step
    // types alone, no user step's function runs and `userStepsLeftOut` is set. False: the `citations`
    // command, which uses them and reports the paths in `messages`, as the workflow commands do.
    bool leaveOutUnreviewedUserSteps = true;
    // When given: the user steps' problems ("error: ...", "warning: ..."), and with
    // leaveOutUnreviewedUserSteps false the paths outside the project directory (US-03, US-04).
    std::vector<std::string>* messages = nullptr;
    // When given: set to whether the user steps were left out.
    bool* userStepsLeftOut = nullptr;
    // How the user step files load (tests: a print sink); default: no services.
    const workflow::lua::LoadOptions* load = nullptr;
};

// The same with the project's own step types: citationStepTypes() and the user steps of the project
// file `projectFile` (W3-D, D8: its steps/ directory, the directories it lists, the user's; "" for a
// project without a file: the user's only), loaded only when the plan has steps; their path settings are
// resolved against the project file's directory (US-02); `options` say when they are left out (US-04).
std::vector<std::string> projectResourceIds(const core::Project& project, const std::filesystem::path& projectFile = {},
                                            const StepTypeOptions& options = {});

// The project's citations (resources: projectResourceIds). The cache is read from
// core::cacheDir(project) (project paths resolved). A window that has the project's registry open
// and checked (RNAdo) passes it; the others name the project file.
ProjectCitations projectCitations(const core::Project& project, const workflow::Generators& stepTypes);
ProjectCitations projectCitations(const core::Project& project, const std::filesystem::path& projectFile = {},
                                  const StepTypeOptions& options = {});

// The text of the About dialog and of `citations` (MDATK's citation_text() for the settings, then
// the run-time part; tests/parity/citations_command.py):
//   Resources this project uses (N references; each generated script lists only its own):
//   <blank>
//   <resource name>[ - <note>]
//       <reference text>
//   <blank>
//   Recorded by the cached results of the last run:
//       <reference text>
//   <blank>
// N counts every key; without any: "This project uses no external resource with a reference yet."
// Then, when the user steps were left out (userStepsLeftOut), a blank line and kUserStepsNotCited.
// Every line ends with "\n".
std::string citationText(const ProjectCitations& citations);

// The --json form: {"keys", "settings_keys", "run_keys" (cacheKeys), "resources": [{"id", "name",
// "note", "keys" (the resource's keys)}]}.
core::Value citationJson(const ProjectCitations& citations);

}  // namespace mdbridge::app
