#pragma once
// Both programs on one project file (milestone 7 W3-A; MDATK 0.0.11 "Both programs on one project"
// with its release-review fixes, 0.1.2 gui/projectui.py): RNAdo owns the file's [workflow] (the
// plan) and writes only that part (core::editProjectWorkflow); the analysis window owns the rest and,
// when the file changed on disk since it last read it, saves the plan it finds there with its own
// residue-group renames replayed on it. Each window remembers what it last read (DiskState),
// notices a newer file (the file watcher, activation), takes the other program's part and offers to
// reload its own when both changed. A save asks its questions first, then re-reads, merges and
// writes under the file's lock (core::ProjectFileLock, re-entrant within the process).
//
// Since milestone 9 wave R the analysis window opened from RNAdo is a module in RNAdo's process on
// RNAdo's document (rnado_window.hpp): the two windows share one document and no file watching is
// needed between them. This file-watching path stays for MDATK's analysis window, or a second MDBridge,
// on the same file.
//
// Qt-free; the windows use it on the interface thread.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "mdbridge/core/project.hpp"
#include "mdbridge/core/value.hpp"

namespace mdbridge::app::coedit {

// A save asks again when the file changed while it asked, then gives up (0.1.2 SAVE_ATTEMPTS).
inline constexpr int kSaveAttempts = 5;

// (modification time, size) of a file; nullopt when it does not exist.
using FileStamp = std::optional<std::pair<std::int64_t, std::uintmax_t>>;
FileStamp fileStamp(const std::filesystem::path& path);

// The plan as plain data (to compare two versions; workflow_data).
core::Value workflowData(const core::Project& project);
// Whether two plans as read from `file` (workflowData, paths as written) are the same plan: equal, or
// equal once their paths are resolved against the file's directory as a reader resolves them. Another
// program that reads and saves the file writes its paths resolved and normalised ("a/../b" as "b"; on
// Windows with backslashes), which is no change of the plan (wave R, found on Windows CI).
bool samePlan(const core::Value& a, const core::Value& b, const std::filesystem::path& file);
// Everything but the plan as plain data (other_data).
core::Value otherData(const core::Project& project);

// The project file as a window last read or wrote it (0.1.2 DiskState).
struct DiskState {
    std::filesystem::path path;
    FileStamp stamp;
    core::Value workflow;  // workflowData
    core::Value other;     // otherData

    // The state of `path` holding `project` (paths as written).
    static DiskState of(const std::filesystem::path& path, const core::Project& project, FileStamp stamp);
    // Reads `path` (the stamp first: a write during the read shows as a change next time) with the
    // paths as the file writes them (no resolution), as ProjectDocument holds them; the project's
    // mdatkVersion is the file's. Throws core::ProjectError.
    static std::pair<DiskState, core::Project> read(const std::filesystem::path& path);
    // The file is not the one last read or written (another program saved it, or a run appended to
    // its step log).
    bool changed() const;
};

// A residue-group rename another program made: old name, new name, the group names before it.
struct GroupRename {
    std::string from;
    std::string to;
    std::vector<std::string> names;
    bool operator==(const GroupRename&) const = default;
};

// group_renames: the renames that turned the groups `before` into `after`: a name that is gone
// paired with a new one that has the same residues and selection, else with the new name in its
// row (the analysis window renames in place and adds rows at the end).
std::vector<GroupRename> groupRenames(const std::vector<core::ResidueGroup>& before,
                                      const std::vector<core::ResidueGroup>& after);

// rename_groups_in: the renames applied to `workflow` in place, as core::renameGroup changes every
// reference; a rename that does not fit any more (the group gone, the name taken) is left out.
void renameGroupsIn(core::WorkflowParams& workflow, const std::vector<GroupRename>& renames);
// renamed_workflow / renamed_data: copies with the renames applied.
core::WorkflowParams renamedWorkflow(core::WorkflowParams workflow, const std::vector<GroupRename>& renames);
core::Value renamedData(const core::Value& workflowData, const std::vector<GroupRename>& renames);

// "old → new, …" for the log.
std::string renamesText(const std::vector<GroupRename>& renames);

// A project file that holds analysis settings only (milestone 9 wave R: RNAdo opens the analysis window
// with it): a run's parameter log, or a project whose plan has no step and whose analysis has an input
// (a topology or a trajectory).
bool holdsAnalysisOnly(const core::Project& project, bool paramsLog);

}  // namespace mdbridge::app::coedit
