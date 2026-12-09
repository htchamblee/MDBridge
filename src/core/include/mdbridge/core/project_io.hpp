#pragma once
// Loading and saving projects (Project.load / Project.save) and writing parameter logs: MDATK's
// mdatk/projectfile.py.
//
// A saved project file is the commented settings text (projectText) followed, when the old file
// had one, by its step log copied byte for byte. The log starts at the marker line that ends complete
// TOML settings, so the marker pasted into the notes is no log (MDATK 0.1.0; DIFFERENCES PRJ-10). Saves are atomic (a temporary file, then rename) and
// exclude each other, and appends to the step log, across threads and processes: a global mutex
// and, on Linux, flock() on the lock file .<name>.lock next to the project (the lock MDATK takes,
// so MDATK and MDBridge can work on the same project).
//
// Text files are UTF-8 with the platform's line ends (LF; CR LF on Windows), as MDATK writes them.

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mdbridge/core/project.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/toml_writer.hpp"
#include "mdbridge/core/value.hpp"

namespace mdbridge::core {

// Project.load: readProject(path) (projects and parameter logs), then projectFromPlain with the
// paths resolved against the file's directory. Throws ProjectError.
Project loadProject(const std::filesystem::path& path, std::vector<std::string>* warnings = nullptr);

// Project.save. Throws ProjectError for a .json path ("<path>: JSON presets are no longer
// supported; MDATK 0.0.4.1 uses TOML project files (.mdatk.toml)") and for a parameter log
// ("<path> is the parameter log of a run; save the project under another name"), and
// std::filesystem::filesystem_error when the file cannot be written. The step log and log_file of
// an existing file are kept.
// `doc` gives the comments (projectDoc when empty; ProjectDocument passes the comments a later
// MDATK wrote into the file it opened).
void saveProject(const std::filesystem::path& path, const Project& project, const TomlDocFunction& doc = {});

// projectfile.edit_workflow (MDATK 0.1.2; 0.0.4.1's cli._edit_project_workflow): re-reads the
// project file under its lock, calls `edit` on its [workflow] and writes it back as saveProject
// does, so the other settings stay as the file has them (relative paths stay relative: no path
// resolution; the step log is kept) and no other save slips in
// between the read and the write (DIFFERENCES WC-03). Throws ProjectError (readProject's, and for a
// .json path or a parameter log, saveProject's messages) and std::filesystem::filesystem_error.
void editProjectWorkflow(const std::filesystem::path& path, const std::function<void(WorkflowParams&)>& edit);

// projectfile.locked (MDATK 0.0.11): holds the project file's lock (the one saves and
// editProjectWorkflow take) while it lives, re-entrant within the process: saves and edits of the
// same file inside it go on (so a program re-reads, merges and writes under one lock), other
// processes and threads wait. Linux: flock() on .<name>.lock (held once per process and file);
// elsewhere the process-wide mutex only.
class ProjectFileLock {
public:
    explicit ProjectFileLock(const std::filesystem::path& path);
    ~ProjectFileLock();
    ProjectFileLock(const ProjectFileLock&) = delete;
    ProjectFileLock& operator=(const ProjectFileLock&) = delete;

private:
    struct State;
    std::unique_ptr<State> m_state;
};

// The settings part of a project file: the 3-line header, format, format_version,
// mdbridge_version (kVersion: D17, PRJ-16, where MDATK writes its mdatk_version), saved
// (clockNow()), log_file, then toPlain(project), every entry with its comment (doc, or projectDoc
// when empty).
std::string projectText(const Project& project, std::string_view logFile = {}, const TomlDocFunction& doc = {});

// config_doc(path, stack): the comment above an entry (or table header) of a project file.
// `path` holds the keys from the root without list indices, `stack` the enclosing tables, root
// first (see TomlDocFunction). Model fields, meta entries, panel options, node files and planner
// settings (from the step types) are commented; anything else is not.
std::optional<std::string> projectDoc(const std::vector<std::string>& path,
                                      const std::vector<const Value*>& stack);

// write_params_log: the per-run parameter log (MDATK_params_log.toml) with `run` (what was run,
// written as given) and the complete settings; stamped with mdbridge_version (kVersion, D17) where
// MDATK writes mdatk_version. Atomic, not locked.
void writeParamsLog(const std::filesystem::path& path, const Project& project, const Value& run);

// Writes `bytes` unchanged (no line-end conversion) to a temporary file next to `path`
// (<path>.<random>.tmp, created exclusively, never through a link: WP-05), gives it mode 0755 when
// `executable` (POSIX), and renames it over `path` as project saves do: on Windows retried for up
// to 2 s while another program holds the file (PRJ-13), the temporary file removed when it fails.
// Throws std::filesystem::filesystem_error.
void writeFileAtomically(const std::filesystem::path& path, std::string_view bytes, bool executable = false);

// writeFileAtomically for the file `relative` ('/'-separated parts, none empty, "." or "..") under
// the directory `root`, creating the directories between; refuses with std::filesystem::filesystem_error
// (operation_not_permitted) when the file or any directory between `root` and it is a symbolic link or
// a junction (WP-05: a plan directory from an archive cannot redirect a write outside it). The
// workflow module writes every plan file so (WG-14).
void writeFileInside(const std::filesystem::path& root, std::string_view relative, std::string_view bytes,
                     bool executable = false);

}  // namespace mdbridge::core
