#pragma once
// What the Project Planner needs of the plan engine besides the host (milestone 7 W3-B): the step
// generators, the PlanOptions of a project (as the `workflow` commands build them,
// src/app/commands/workflow_commands.cpp: the plan directory, the groups, the generators, how the
// scripts start MDBridge (D6), the per-operation limits with a Cancel flag, LUA-11), whether
// writing a selection of steps may look compounds up on PubChem (then it runs on the host's job
// thread, never in the window's event loop: LUA-18), and the seam that opens a directory in the file
// manager (QDesktopServices; tests replace it).
//
// The step types come from the host (tools::Host::stepTypes(): the open project's registry with its
// user steps, W3-D) unless the planner's constructor is given another registry.

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>

#include <QString>

#include "mdbridge/core/project.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace mdbridge::app::workflow_gui {

// The program's built-in generators (tools::programGenerators()).
const workflow::Generators& bundledGenerators();

// The time a plan resolved on the interface thread after an edit may take (PL-11): the built-in
// steps take milliseconds, a user step that loops is stopped after this instead of freezing the
// window for the 300 s of a write (GeneratorLimits::seconds); its step then reports the limit.
inline constexpr double kInteractiveSeconds = 10.0;

// `project` (resolved: its paths absolute, as ProjectDocument::resolvedProject gives it) with the path
// settings of the user steps of `generators` resolved against the directory of `projectFile` as well
// (workflow::lua::resolveUserStepPaths, W3-D; core resolves only the built-in step types' paths).
core::Project withUserStepPaths(core::Project project, const std::filesystem::path& projectFile,
                                const workflow::Generators& generators);

// The options of a plan of `project` (a resolved project: its paths absolute): the plan directory
// core::workflowDir, the groups, `generators`, workflow::mdbridgeProgram(), `cancel` as the limits'
// Cancel flag (nullptr: none).
workflow::PlanOptions planOptions(const core::Project& project, const workflow::Generators& generators,
                                  const std::atomic<bool>* cancel = nullptr);

// Whether writing the steps of `ids` (all steps by default) belongs on the host's job thread: a
// selected step without errors whose generator is a Lua step with a `pubchem_setting` that is on
// in the step's settings (it may look compounds up on PubChem, LUA-18), or a user step (PL-11: its
// generator may take up to the write's time limit).
bool mayUsePubchem(const workflow::Plan& plan, const workflow::Selection& ids = std::nullopt);

// Opens `folder` in the file manager; false when it could not (no file manager). Default:
// QDesktopServices::openUrl. Returns the previous function.
using OpenFolderFunction = std::function<bool(const QString& folder)>;
OpenFolderFunction setOpenFolderFunction(OpenFolderFunction function);
bool openFolderInFileManager(const QString& folder);

}  // namespace mdbridge::app::workflow_gui
