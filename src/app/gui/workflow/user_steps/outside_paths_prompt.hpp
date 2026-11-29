#pragma once
// The prompt about absolute paths outside the project folder in a project opened from another place
// (owner decision of 2026-11-29, docs/specs/m7-plan.md W3-D; DIFFERENCES US-04): a warning naming
// each path, and for each the choice to accept it as written or choose another location, before the
// project's user steps get handles to them. The detection is workflow::outsidePaths (Qt-free).
//
// How RNAdo / the planner call it when a project opens (the coordinator wires this):
//
//   const auto recent = core::recentProjects();      // before the project joins the list (addRecent)
//   document.open(file);
//   auto steps = workflow::lua::loadProjectSteps(builtIns, file, document.project().workflow, options);
//   user_steps::checkPathsAtOpen(window, host.prompter(), document, steps->generators(), recent);
//   ... only now resolve plans with steps->generators() (PlanOptions::generators)
//
// The questions go through the Prompter (tests answer them: kinds "outside-paths" and
// "outside-path"); "choose another location" through forms::runFileDialog.

#include <filesystem>
#include <string>
#include <vector>

#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/outside_paths.hpp"

class QWidget;

namespace mdbridge::core {
class ProjectDocument;
}

namespace mdbridge::app {

class Prompter;

namespace user_steps {

struct PathChoice {
    std::string path;         // workflow::OutsidePath::path
    std::string replacement;  // the new location as chosen (absolute); "" = accepted as written
};

// Asks about `paths` (of the project file `projectFile`): first one question (kind "outside-paths")
// naming every path and where the plan uses it, with the choices "accept" (*Use them as written*)
// and "review" (*Choose for each…*, the default); after "review", one question per path (kind
// "outside-path", its path) with "accept" (*Use as written*) and, where the project holds the path
// (OutsidePath::replaceable), "choose" (*Choose another location…*), which opens a file dialog (a
// folder dialog for the plan folder); cancelling the dialog keeps the path as written. Nothing is
// asked for no paths. Returns one choice per path, in order.
std::vector<PathChoice> askAboutOutsidePaths(QWidget* parent, Prompter& prompter,
                                             const std::vector<workflow::OutsidePath>& paths,
                                             const std::filesystem::path& projectFile);

// At project open: when the document's file is none of `recent` (workflow::openedFromAnotherPlace),
// asks about its outside paths (workflow::outsidePaths with `generators`, the project's registry) and
// applies the new locations to `document` in one undo step "Choose other locations" (a location inside
// the project folder written relative to it, forms::pickedPathText). Returns the choices (empty when
// nothing was asked).
std::vector<PathChoice> checkPathsAtOpen(QWidget* parent, Prompter& prompter, core::ProjectDocument& document,
                                         const workflow::Generators& generators,
                                         const std::vector<std::filesystem::path>& recent);

}  // namespace user_steps
}  // namespace mdbridge::app
