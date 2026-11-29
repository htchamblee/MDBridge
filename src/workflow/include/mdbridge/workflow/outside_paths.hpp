#pragma once
// Absolute paths outside the project folder in a project opened from another place (owner decision
// of 2026-11-29, docs/specs/m7-plan.md W3-D; DIFFERENCES US-04).
//
// A project shared with its user steps (D8) can name files anywhere: a hand-picked input
// ("/home/v/.ssh/id_rsa"), a setting of kind file, the plan folder itself. The steps of the plan get
// handles to those files (ctx.existing, and LUA-17 confines a user step's reads to the plan folder,
// which the project names too). So before user steps get handles to them, the program names each
// such path and lets the user accept it as written or choose another location: the GUI asks
// (app/gui/workflow/user_steps/outside_paths_prompt.hpp), the `workflow` commands print a warning
// line. This file is the Qt-free part: finding the paths, deciding whether a project was opened from
// another place, replacing a path.

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "mdbridge/core/project.hpp"
#include "mdbridge/workflow/context.hpp"

namespace mdbridge::workflow {

enum class OutsideKind {
    PlanFolder,   // workflow.out_dir (or output.out_dir, which the plan folder is made from)
    HandPicked,   // a step's hand-picked input (files.<port>)
    FileSetting,  // a step's setting of kind file or one of its step type's path settings
    PortPath,     // a path a built-in step passes on through one of its outputs
};

// One place a path is used.
struct OutsideUse {
    OutsideKind kind = OutsideKind::HandPicked;
    std::string nodeId;  // "" for the plan folder
    // The project file's key: "workflow.out_dir", "workflow.nodes.2.files.structure",
    // "workflow.scratch.0.settings.runs.1.file"; for a port path "workflow.nodes.2" + " output 'top'".
    std::string key;
    // What a person reads: "the plan folder", "02 · Amber build: the hand-picked input 'Structure'",
    // "the script wizard's Amber build: the setting 'Own frcmod file'".
    std::string label;
};

struct OutsidePath {
    std::string path;              // as the project holds it (where first found)
    std::string absolute;          // resolved against the project folder, as loadProject does
    std::vector<OutsideUse> uses;  // every place, in the order found
    // Some use is a value of the project (not only a port path a built-in step computed), so
    // replaceOutsidePath can change it.
    bool replaceable = false;
};

// Whether `path` lies inside `folder` (the folder itself included), comparing the normal forms of
// both lexically (names without case on Windows). A relative path counts as inside (it is relative to
// the project). Links are not followed: what a user step can read through a link is LUA-17's.
bool insideFolder(std::string_view path, const std::filesystem::path& folder);

// The paths outside the folder of `projectFile` that the plan of `project` uses (its paths as written,
// ProjectDocument::project(), or resolved, loadProject(): relative ones are resolved against the
// folder first, so "../x" counts as well): the plan folder when the project sets it
// (workflow.out_dir, else the output folder output.out_dir that holds it), then for every step
// (workflow.nodes, then the script wizard's workflow.scratch) its hand-picked inputs (each path of a
// ";" list), its settings of kind file (records of repeated sections too) and its step type's path
// settings, then the paths the built-in steps pass on through their outputs (the plan resolved with
// the built-in generators of `generators` only, in preview: no user step runs here). Each path once,
// in the order first found, with all its uses. Step types are those of `generators` (the project's
// registry, so a user step's settings of kind file count). Empty for a project without a file.
std::vector<OutsidePath> outsidePaths(const core::Project& project, const std::filesystem::path& projectFile,
                                      const Generators& generators);

// A project "opened from another place": its file is none of `recent` (core::recentProjects() read
// before the project joins the list), so this user has not opened it from here before: copied from
// another machine, downloaded, cloned, or moved. PROVISIONAL (owner question W3-D-1): the recent list
// is the only record MDBridge keeps of where projects were opened. False for a project without a file.
bool openedFromAnotherPlace(const std::filesystem::path& projectFile, const std::vector<std::filesystem::path>& recent);

// "Choose another location": every value of the project that names `path` once both are resolved
// against the folder of `projectFile` (the plan folder or output folder, each piece of a hand-picked
// ";" list, settings of kind file and path settings, scratch steps too) becomes `replacement`
// (written as given). Returns the keys changed (OutsideUse::key), in order.
std::vector<std::string> replaceOutsidePath(core::Project& project, std::string_view path, const std::string& replacement,
                                            const Generators& generators, const std::filesystem::path& projectFile);

// The `workflow` commands' line for one path: "warning: <absolute path> is outside the project folder <folder>
// and the plan's steps can read it: <label>[; <label> ...] (keep it if you trust it, or choose another
// location in the planner)".
std::string outsidePathWarning(const OutsidePath& path, const std::filesystem::path& projectFile);

}  // namespace mdbridge::workflow
