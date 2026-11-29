#pragma once
// What the Project Planner needs of the plan engine besides the host (milestone 7 W3-B): the step
// generators, the PlanOptions of a project (as the `workflow` commands build them,
// src/app/commands/workflow_commands.cpp: the plan folder, the groups, the generators, how the
// scripts start MDBridge (D6), the per-operation limits with a Cancel flag, LUA-11), whether
// writing a selection of steps may look compounds up on PubChem (then it runs on the host's job
// thread, never in the window's event loop: LUA-18), and the seam that opens a folder in the file
// manager (QDesktopServices; tests replace it).
//
// Provisional (W3-B, for the coordinator): tools::Host has no step-type registry yet. Until W3-D's
// per-project registry reaches the host, the planner uses the bundled Lua generators
// (bundledGenerators()) unless its constructor is given another registry.

#include <atomic>
#include <functional>
#include <string>

#include <QString>

#include "mdbridge/core/project.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace mdbridge::app::workflow_gui {

// The bundled Lua generators (workflow::lua::registerBuiltInSteps), loaded on first use on the
// calling thread, their mdb.pubchem through the program's Qt Network transport (which refuses
// inside a running event loop: LUA-18). Throws what registerBuiltInSteps throws.
const workflow::Generators& bundledGenerators();

// The options of a plan of `project` (a resolved project: its paths absolute): the plan folder
// core::workflowDir, the groups, `generators`, workflow::mdbridgeProgram(), `cancel` as the limits'
// Cancel flag (nullptr: none).
workflow::PlanOptions planOptions(const core::Project& project, const workflow::Generators& generators,
                                  const std::atomic<bool>* cancel = nullptr);

// Whether writing the steps of `ids` (all steps by default) may look compounds up on PubChem: a
// selected step without errors whose generator is a Lua step with a `pubchem_setting` that is on
// in the step's settings (LUA-18).
bool mayUsePubchem(const workflow::Plan& plan, const workflow::Selection& ids = std::nullopt);

// Opens `folder` in the file manager; false when it could not (no file manager). Default:
// QDesktopServices::openUrl. Returns the previous function.
using OpenFolderFunction = std::function<bool(const QString& folder)>;
OpenFolderFunction setOpenFolderFunction(OpenFolderFunction function);
bool openFolderInFileManager(const QString& folder);

}  // namespace mdbridge::app::workflow_gui
