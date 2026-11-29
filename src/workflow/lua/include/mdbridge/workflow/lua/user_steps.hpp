#pragma once
// User step types: the .lua files a user or a project adds (owner decision D8; docs/specs/m7-plan.md
// 4.5 and W3-D; DIFFERENCES US-01 ... US-05; docs/user-steps.md for authors).
//
// Where they come from, in this order of precedence (D8, "from the project down"):
//   1. the project's own steps/ directory, beside the project file;
//   2. the directories the project lists ([workflow] user_step_dirs, relative to the project file);
//   3. the directories the settings list ([user_steps] dirs in <config>/settings.toml, where <config>
//      is core::mdbridgeConfigDir(): ~/.config/mdbridge, %APPDATA%\MDBridge; relative to <config>);
//   4. the user directory, <config>/steps.
// Every *.lua file directly in a directory is read (no subdirectories), in byte order of the names, without
// an opt-in. A step type defined in more than one place is taken from the first and a warning names
// every file (plan risk 5); a file that fails (it cannot be read, a syntax error, a bad declaration,
// a built-in's name) is reported with its error and the other files load as usual.
//
// One ProjectSteps per open project (security review finding 9, US-01): its step types join a
// registry of its own, which starts as a copy of the program's built-in generators, so two projects
// with a step type of the same name never see each other's, and closing the project (destroying its
// ProjectSteps, once no plan holds its generators) drops its user steps.

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "mdbridge/core/project.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace mdbridge::workflow::lua {

enum class StepSource { ProjectSteps, ProjectDir, SettingsDir, UserDir };

// "the project's steps directory", "a directory the project lists", "a directory the settings list", "the
// user directory" (the settings page and the messages).
std::string_view stepSourceLabel(StepSource source);

struct StepDir {
    std::filesystem::path path;  // absolute, lexically normal
    StepSource source = StepSource::UserDir;
    std::string listed;          // the entry as written in the project or the settings ("" for 1 and 4)
};

// The user's own part of the directories: <config>/steps and the settings' list.
struct UserStepSettings {
    std::filesystem::path userDir;
    std::vector<StepDir> folders;     // the settings' directories, in their order
    std::vector<std::string> problems;   // a settings file that cannot be read, entries that are no text
};

// Reads <configDir>/settings.toml ([user_steps] dirs = ["...", ...]: absolute, relative to
// configDir, or starting with "~"). A missing file is no problem. Never throws. The first form reads
// core::mdbridgeConfigDir().
UserStepSettings userStepSettings();
UserStepSettings userStepSettings(const std::filesystem::path& configDir);

// The directories of D8 in their order of precedence for the project file `projectFile` (empty: a project
// without a file, which has only the user's directories) and its plan. A directory named twice keeps its
// first place.
std::vector<StepDir> stepDirs(const std::filesystem::path& projectFile, const core::WorkflowParams& workflow,
                                    const UserStepSettings& user);

// One .lua file found in a directory.
struct UserStepFile {
    std::filesystem::path path;   // absolute
    StepSource source = StepSource::UserDir;
    std::string sha256;           // of its text ("" when it could not be read)
    std::vector<std::string> steps;     // the step types registered from it, in its order
    std::vector<std::string> errors;    // "<file>: <message>" (the file, or one of its steps, is not loaded)
    std::vector<std::string> warnings;  // a step type it defines that is taken from another file, ...
};

// The largest generator file read (bigger ones are an error of that file).
inline constexpr std::uintmax_t kMaxStepFileBytes = 4u * 1024u * 1024u;

class ProjectSteps {
public:
    // Loads the user steps of `folders` (in that order of precedence) into a registry of its own that
    // starts as a copy of `builtIns` (the program's built-in generators, which the copy shares).
    // `options` are the files' limits and services; their origin is always StepOrigin::User. Never
    // throws for a file: each file's problems are in files(). `settingsProblems` (UserStepSettings::
    // problems) start dirProblems().
    ProjectSteps(const Generators& builtIns, std::vector<StepDir> folders, LoadOptions options = {},
                 std::vector<std::string> settingsProblems = {});
    ~ProjectSteps();
    ProjectSteps(const ProjectSteps&) = delete;
    ProjectSteps& operator=(const ProjectSteps&) = delete;

    // The project's registry: the built-in generators and its user steps (PlanOptions::generators,
    // the planner's Add step list: generators().types().byCategory()).
    const Generators& generators() const { return *m_generators; }
    // The same registry, shared (a background job can hold it after the project closed).
    std::shared_ptr<const Generators> sharedGenerators() const { return m_generators; }

    const std::vector<StepDir>& folders() const { return m_folders; }
    // Every file found, directory by directory in precedence order.
    const std::vector<UserStepFile>& files() const { return m_files; }
    // Problems of the settings and of a directory itself (a listed directory that does not exist or cannot
    // be read).
    const std::vector<std::string>& dirProblems() const { return m_dirProblems; }
    // The user steps registered, in precedence order.
    const std::vector<std::shared_ptr<const LuaStep>>& steps() const { return m_steps; }
    // The user step `name` and the file it came from; nullptr / nullptr when there is none.
    const LuaStep* step(std::string_view name) const;
    const UserStepFile* fileOf(std::string_view name) const;
    // Every problem as a line for a terminal or log, in order: "warning: <directory problem>", then each
    // file's "error: <...>" and "warning: <...>" lines (a warning naming several files once).
    std::vector<std::string> messages() const;

private:
    std::shared_ptr<Generators> m_generators;
    std::vector<StepDir> m_folders;
    std::vector<UserStepFile> m_files;
    std::vector<std::string> m_dirProblems;
    std::vector<std::shared_ptr<const LuaStep>> m_steps;
};

// The steps of the project file `projectFile` (empty for none) with its plan `workflow`, from the
// directories of stepDirs() with the user's settings (userStepSettings()).
std::unique_ptr<ProjectSteps> loadProjectSteps(const Generators& builtIns, const std::filesystem::path& projectFile,
                                               const core::WorkflowParams& workflow, const LoadOptions& options = {});

// resolve_node_paths for user steps (US-02): core resolves the path settings of the built-in step
// types when it loads a project, before the project's user steps are known; this resolves those of
// the user step types of `generators` the same way (core::resolvePath against the directory of
// `projectFile`; nodes and scratch nodes). Returns the keys changed ("workflow.nodes.2.settings.x").
// Nothing without a project file.
std::vector<std::string> resolveUserStepPaths(core::WorkflowParams& workflow, const std::filesystem::path& projectFile,
                                              const Generators& generators);

// The step log's lines about the user steps a plan uses (plan 4.5: a run can be reproduced on another
// machine): "user step 'x' (version 1.0): <file>, SHA-256 <hex>", one per step type, in plan order.
std::vector<std::string> userStepsUsed(const Plan& plan);

}  // namespace mdbridge::workflow::lua
