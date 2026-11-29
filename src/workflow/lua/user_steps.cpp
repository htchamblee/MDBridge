// User step types: finding and loading them (D8), one registry per project (US-01). See
// user_steps.hpp.
#include "mdbridge/workflow/lua/user_steps.hpp"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <new>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

#include "mdbridge/core/hash.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/settings.hpp"
#include "mdbridge/core/text.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/lua/host.hpp"

namespace mdbridge::workflow::lua {

namespace fs = std::filesystem;

namespace {

std::string repr(std::string_view text) { return core::pythonRepr(core::Value(std::string(text))); }

std::string utf8(const fs::path& path) { return core::pathToUtf8(path); }

// The directory `entry` names (as written) against `base`: "~" expanded, relative ones joined to `base`,
// normalised. Empty when `entry` is relative and there is no base.
fs::path resolveFolder(const std::string& entry, const fs::path& base) {
    const std::string stripped = core::pythonStrip(entry);
    if (stripped.empty()) {
        return {};
    }
    if (base.empty()) {
        const fs::path given = core::pathFromUtf8(stripped);
        if (!given.is_absolute() && stripped.front() != '~') {
            return {};
        }
        return core::pathFromUtf8(core::resolvePath(stripped, std::string())).lexically_normal();
    }
    return core::pathFromUtf8(core::resolvePath(stripped, utf8(base))).lexically_normal();
}

// A key for "the same directory": the normal form, case-folded where names ignore case
std::string folderKey(const fs::path& path) {
    std::string key = path.lexically_normal().generic_string();
    while (key.size() > 1 && key.back() == '/') {
        key.pop_back();
    }
#ifdef _WIN32
    for (char& c : key) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
#endif
    return key;
}

bool isLuaFile(const fs::path& path) {
    std::string ext = path.extension().generic_string();
    for (char& c : ext) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return ext == ".lua";
}

// The file's bytes, or the reason it cannot be read
bool readFile(const fs::path& path, std::string& text, std::string& problem) {
    std::error_code error;
    const std::uintmax_t size = fs::file_size(path, error);
    if (error) {
        problem = "cannot be read (" + error.message() + ")";
        return false;
    }
    if (size > kMaxStepFileBytes) {
        problem = "is larger than " + std::to_string(kMaxStepFileBytes / (1024u * 1024u)) +
                  " MiB, the most a generator file may be";
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        problem = "cannot be read";
        return false;
    }
    text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (in.bad()) {
        problem = "cannot be read";
        return false;
    }
    return true;
}

std::string joined(const std::vector<std::string>& items, std::string_view separator) {
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        out += (i ? std::string(separator) : std::string()) + items[i];
    }
    return out;
}

}  // namespace

std::string_view stepSourceLabel(StepSource source) {
    switch (source) {
    case StepSource::ProjectSteps:
        return "the project's steps directory";
    case StepSource::ProjectDir:
        return "a directory the project lists";
    case StepSource::SettingsDir:
        return "a directory the settings list";
    case StepSource::UserDir:
        break;
    }
    return "the user directory";
}

UserStepSettings userStepSettings() {
    try {
        return userStepSettings(core::mdbridgeConfigDir());
    } catch (const std::exception& e) {  // no home directory, ...
        UserStepSettings out;
        out.problems.push_back(std::string("the settings directory cannot be found: ") + e.what());
        return out;
    }
}

UserStepSettings userStepSettings(const fs::path& configDir) {
    UserStepSettings out;
    out.userDir = (configDir / "steps").lexically_normal();
    const fs::path file = configDir / "settings.toml";
    std::error_code error;
    if (!fs::exists(file, error)) {
        return out;
    }
    std::string text, problem;
    if (!readFile(file, text, problem)) {
        out.problems.push_back(utf8(file) + " " + problem + ": the directories of user steps it lists are not read");
        return out;
    }
    core::Value data;
    try {
        data = core::parseToml(text, utf8(file));
    } catch (const std::exception& e) {
        out.problems.push_back(displayText(std::string(e.what())) + ": the directories of user steps it lists are not read");
        return out;
    }
    const core::Value* section = data.find("user_steps");
    const core::Value* folders = section != nullptr ? section->find("dirs") : nullptr;
    if (folders == nullptr) {
        return out;
    }
    const core::Array* items = folders->get<core::Array>();
    if (items == nullptr) {
        out.problems.push_back(utf8(file) + ": [user_steps] dirs is not a list of directories");
        return out;
    }
    for (const core::Value& item : *items) {
        const std::string* entry = item.get<std::string>();
        if (entry == nullptr) {
            out.problems.push_back(utf8(file) + ": [user_steps] dirs holds " + core::pythonRepr(item) +
                                   ", which is not a directory");
            continue;
        }
        const fs::path path = resolveFolder(*entry, configDir);
        if (!path.empty()) {
            out.folders.push_back(StepDir{path, StepSource::SettingsDir, *entry});
        }
    }
    return out;
}

std::vector<StepDir> stepDirs(const fs::path& projectFile, const core::WorkflowParams& workflow,
                                    const UserStepSettings& user) {
    std::vector<StepDir> candidates;
    fs::path projectDir;
    if (!projectFile.empty()) {
        std::error_code error;
        const fs::path absolute = fs::absolute(projectFile, error);
        projectDir = (error ? projectFile : absolute).lexically_normal().parent_path();
        candidates.push_back(StepDir{(projectDir / "steps").lexically_normal(), StepSource::ProjectSteps, {}});
    }
    for (const std::string& entry : workflow.user_step_dirs) {
        const fs::path path = resolveFolder(entry, projectDir);
        if (!path.empty()) {
            candidates.push_back(StepDir{path, StepSource::ProjectDir, entry});
        }
    }
    for (const StepDir& folder : user.folders) {
        candidates.push_back(folder);
    }
    if (!user.userDir.empty()) {
        candidates.push_back(StepDir{user.userDir.lexically_normal(), StepSource::UserDir, {}});
    }
    std::vector<StepDir> out;
    std::set<std::string> seen;
    for (StepDir& folder : candidates) {
        if (seen.insert(folderKey(folder.path)).second) {
            out.push_back(std::move(folder));
        }
    }
    return out;
}

// --- ProjectSteps ------------------------------------------------------------------------------------

ProjectSteps::ProjectSteps(const Generators& builtIns, std::vector<StepDir> folders, LoadOptions options,
                           std::vector<std::string> settingsProblems)
    : m_generators(std::make_shared<Generators>(builtIns)),
      m_folders(std::move(folders)),
      m_dirProblems(std::move(settingsProblems)) {
    options.origin = StepOrigin::User;
    // step type name -> the files defining it, the first one being the one used
    std::map<std::string, std::vector<std::size_t>, std::less<>> definedIn;
    for (const StepDir& folder : m_folders) {
        const std::string where = folder.listed.empty() ? std::string(stepSourceLabel(folder.source))
                                                        : std::string(stepSourceLabel(folder.source)) + ": " +
                                                              repr(folder.listed);
        std::error_code error;
        const fs::file_status status = fs::status(folder.path, error);
        if (!fs::exists(status)) {
            if (folder.source == StepSource::ProjectDir || folder.source == StepSource::SettingsDir) {
                m_dirProblems.push_back("the directory of user steps " + utf8(folder.path) + " (" + where +
                                           ") does not exist");
            }
            continue;
        }
        if (!fs::is_directory(status)) {
            m_dirProblems.push_back(utf8(folder.path) + " (" + where + ") is not a directory");
            continue;
        }
        std::vector<fs::path> found;
        fs::directory_iterator it(folder.path, error), end;
        for (; !error && it != end; it.increment(error)) {
            std::error_code fileError;
            if (isLuaFile(it->path()) && fs::is_regular_file(it->path(), fileError)) {
                found.push_back(it->path());
            }
        }
        if (error) {
            m_dirProblems.push_back("the directory of user steps " + utf8(folder.path) + " (" + where +
                                       ") cannot be read (" + error.message() + ")");
        }
        std::sort(found.begin(), found.end(), [](const fs::path& a, const fs::path& b) {
            return utf8(a.filename()) < utf8(b.filename());
        });
        for (const fs::path& path : found) {
            UserStepFile file;
            file.path = path;
            file.source = folder.source;
            const std::string name = utf8(path);
            std::string text, problem;
            if (!readFile(path, text, problem)) {
                file.errors.push_back(name + ": " + problem);
                m_files.push_back(std::move(file));
                continue;
            }
            std::vector<std::shared_ptr<LuaStep>> loaded;
            try {
                loaded = loadStepFile(name, text, options);
            } catch (const std::bad_alloc&) {
                file.errors.push_back(name + ": " + std::string(kOutOfMemory));
            } catch (const std::exception& e) {  // lua::Error, StepFileError: they name the file
                file.errors.push_back(displayText(std::string(e.what())));
            }
            file.sha256 = core::sha256Hex(text);
            if (file.errors.empty() && loaded.empty()) {
                file.warnings.push_back(name + ": defines no step type (a module, or an empty list of steps; user "
                                               "steps cannot read modules: mdb.require reads MDBridge's own)");
            }
            const std::size_t index = m_files.size();
            std::set<std::string> inThisFile;
            for (const std::shared_ptr<LuaStep>& step : loaded) {
                const std::string& stepName = step->name();
                if (!inThisFile.insert(stepName).second || isBuiltInStepType(stepName)) {
                    file.errors.push_back(name + ": bad or duplicate tool name " + repr(stepName));
                    continue;
                }
                auto defined = definedIn.find(stepName);
                if (defined != definedIn.end()) {  // taken from an earlier file (D8)
                    defined->second.push_back(index);
                    continue;
                }
                try {
                    registerUserStep(step, *m_generators);
                } catch (const std::exception& e) {
                    file.errors.push_back(displayText(std::string(e.what())));
                    continue;
                }
                definedIn.emplace(stepName, std::vector<std::size_t>{index});
                file.steps.push_back(stepName);
                m_steps.push_back(step);
            }
            m_files.push_back(std::move(file));
        }
    }
    // plan risk 5: a step type defined in more than one place, named in each of the files
    for (const auto& [stepName, files] : definedIn) {
        if (files.size() < 2) {
            continue;
        }
        std::vector<std::string> others;
        for (std::size_t k = 1; k < files.size(); ++k) {
            others.push_back(utf8(m_files[files[k]].path));
        }
        const std::string text = "the step type " + repr(stepName) + " is defined in more than one place: it is taken from " +
                                 utf8(m_files[files[0]].path) + "; also defined in " + joined(others, ", ");
        std::set<std::size_t> once(files.begin(), files.end());
        for (const std::size_t k : once) {
            m_files[k].warnings.push_back(text);
        }
    }
}

ProjectSteps::~ProjectSteps() = default;

const LuaStep* ProjectSteps::step(std::string_view name) const {
    for (const auto& s : m_steps) {
        if (s->name() == name) {
            return s.get();
        }
    }
    return nullptr;
}

const UserStepFile* ProjectSteps::fileOf(std::string_view name) const {
    for (const UserStepFile& file : m_files) {
        for (const std::string& s : file.steps) {
            if (s == name) {
                return &file;
            }
        }
    }
    return nullptr;
}

std::vector<std::string> ProjectSteps::messages() const {
    std::vector<std::string> out;
    std::set<std::string> seen;
    const auto add = [&](const std::string& line) {
        if (seen.insert(line).second) {
            out.push_back(line);
        }
    };
    for (const std::string& problem : m_dirProblems) {
        add("warning: " + problem);
    }
    for (const UserStepFile& file : m_files) {
        for (const std::string& e : file.errors) {
            add("error: " + e);
        }
        for (const std::string& w : file.warnings) {
            add("warning: " + w);
        }
    }
    return out;
}

std::unique_ptr<ProjectSteps> loadProjectSteps(const Generators& builtIns, const fs::path& projectFile,
                                               const core::WorkflowParams& workflow, const LoadOptions& options) {
    const UserStepSettings user = userStepSettings();
    return std::make_unique<ProjectSteps>(builtIns, stepDirs(projectFile, workflow, user), options, user.problems);
}

std::vector<std::string> resolveUserStepPaths(core::WorkflowParams& workflow, const fs::path& projectFile,
                                              const Generators& generators) {
    std::vector<std::string> changed;
    if (projectFile.empty()) {
        return changed;
    }
    std::error_code error;
    const fs::path absolute = fs::absolute(projectFile, error);
    const std::string base = utf8((error ? projectFile : absolute).lexically_normal().parent_path());
    const auto nodes = [&](std::vector<core::PlanNode>& list, const std::string& where) {
        for (std::size_t i = 0; i < list.size(); ++i) {
            const Generator* generator = generators.find(list[i].tool);
            if (generator == nullptr || !generator->ownType()) {
                continue;
            }
            for (const std::string& key : generator->ownType()->pathSettings) {
                for (auto& [name, value] : list[i].settings) {
                    std::string* text = name == key ? value.get<std::string>() : nullptr;
                    if (text != nullptr && !text->empty()) {
                        std::string resolved = core::resolvePath(*text, base);
                        if (resolved != *text) {
                            *text = std::move(resolved);
                            changed.push_back(where + "." + std::to_string(i) + ".settings." + key);
                        }
                    }
                }
            }
        }
    };
    nodes(workflow.nodes, "workflow.nodes");
    nodes(workflow.scratch, "workflow.scratch");
    return changed;
}

std::vector<std::string> userStepsUsed(const Plan& plan) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    for (const std::string& id : plan.allStepIds()) {
        const ResolvedStep* step = plan.step(id);
        const auto* lua = step != nullptr ? dynamic_cast<const LuaStep*>(step->generator) : nullptr;
        if (lua == nullptr || lua->origin() != StepOrigin::User || !seen.insert(lua->name()).second) {
            continue;
        }
        out.push_back("user step " + repr(lua->name()) + " (version " + lua->version() + "): " + lua->file() +
                      ", SHA-256 " + lua->sha256());
    }
    return out;
}

}  // namespace mdbridge::workflow::lua
