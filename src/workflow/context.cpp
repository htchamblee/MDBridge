// PortValue, StepContext, GeneratedFile and the Generator interface: mdatk/workflows/base.py and
// schema.py of MDATK v0.0.4.1.
#include "mdbridge/workflow/context.hpp"

#include <filesystem>
#include <stdexcept>
#include <system_error>

#include "mdbridge/core/naming.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/python.hpp"
#include "path_util.hpp"

namespace mdbridge::workflow {

Issue makeIssue(std::string_view level, std::string message, std::vector<std::string> keys) {
    return Issue{std::string(level), std::move(message), std::move(keys)};
}

std::vector<Issue> errorsOf(const std::vector<Issue>& issues) {
    std::vector<Issue> out;
    for (const Issue& issue : issues) {
        if (issue.level == kError) {
            out.push_back(issue);
        }
    }
    return out;
}

bool hasErrors(const std::vector<Issue>& issues) {
    for (const Issue& issue : issues) {
        if (issue.level == kError) {
            return true;
        }
    }
    return false;
}

const std::string& PortValue::path() const {
    static const std::string kEmpty;
    return paths.empty() ? kEmpty : paths.front();
}

const PortValue* findPort(const PortValues& values, std::string_view port) {
    for (const auto& [name, value] : values) {
        if (name == port) {
            return &value;
        }
    }
    return nullptr;
}

PortValue* findPort(PortValues& values, std::string_view port) {
    for (auto& [name, value] : values) {
        if (name == port) {
            return &value;
        }
    }
    return nullptr;
}

bool GeneratedFile::executable() const { return role == kRoleRun || role == kRoleRunSeparate || role == kRoleHelper; }

bool GeneratedFile::isScript() const { return role == kRoleRun || role == kRoleRunSeparate; }

// ---- StepContext -------------------------------------------------------------------------------

StepContext::StepContext(std::string_view projectName, std::int64_t stepNumber, std::string stampText,
                         std::string tagText, PortValues inputValues, std::string rootFolder, bool stepFolders,
                         std::string titleText, std::string node, std::vector<core::ResidueGroup> residueGroups)
    : project(core::sanitizeProject(projectName)),
      step(stepNumber),
      stamp(std::move(stampText)),
      tag(std::move(tagText)),
      folder(stepFolders ? core::stepFolder(stepNumber, tag) : std::string()),
      inputs(std::move(inputValues)),
      root(std::move(rootFolder)),
      title(std::move(titleText)),
      nodeId(std::move(node)),
      groups(std::move(residueGroups)) {}

std::string StepContext::name(std::string_view fileTag, std::string_view ext) const {
    return core::fileName(project, step, fileTag, stamp, ext);
}

std::string StepContext::own(std::string_view fileTag, std::string_view ext) const { return fromOwn(name(fileTag, ext)); }

std::string StepContext::fromOwn(std::string_view fileName) const {
    return folder.empty() ? std::string(fileName) : core::posixpath::join(folder, fileName);
}

bool StepContext::has(std::string_view port) const {
    const PortValue* v = value(port);
    return v != nullptr && !v->paths.empty();
}

const PortValue* StepContext::value(std::string_view port) const { return findPort(inputs, port); }

std::string StepContext::rel(std::string_view path) const {
    if (path.empty() || detail::isAbsolutePath(path)) {
        return std::string(path);
    }
    return folder.empty() ? std::string(path) : detail::relativePosixPath(path, folder);
}

std::string StepContext::inp(std::string_view port) const {
    const PortValue* v = value(port);
    return v != nullptr && !v->paths.empty() ? rel(v->path()) : std::string();
}

std::vector<std::string> StepContext::inps(std::string_view port) const {
    std::vector<std::string> out;
    if (const PortValue* v = value(port)) {
        for (const std::string& p : v->paths) {
            out.push_back(rel(p));
        }
    }
    return out;
}

const core::Table& StepContext::data(std::string_view port) const {
    static const core::Table kEmpty;
    const PortValue* v = value(port);
    return v != nullptr ? v->data : kEmpty;
}

std::string StepContext::abspath(std::string_view path) const {
    if (path.empty() || detail::isAbsolutePath(path)) {
        return std::string(path);
    }
    return root.empty() ? std::string(path) : detail::joinPath(root, path);
}

std::string StepContext::existing(std::string_view port) const {
    const PortValue* v = value(port);
    if (v == nullptr || v->paths.empty()) {
        return {};
    }
    std::string path = abspath(v->path());
    std::error_code ec;
    if (path.empty() || !std::filesystem::is_regular_file(core::pathFromUtf8(path), ec)) {
        return {};
    }
    return path;
}

std::string StepContext::sourceLabel(std::string_view port) const {
    const PortValue* v = value(port);
    return v != nullptr ? v->sourceLabel : std::string();
}

// ---- Generator ---------------------------------------------------------------------------------

Generator::Generator(std::string stepType) : m_name(std::move(stepType)) {}

Generator::~Generator() = default;

const core::StepType& Generator::type() const { return core::stepType(m_name); }

std::vector<core::Port> Generator::inputPorts(const core::Table&) const { return type().inputs; }

std::vector<core::Port> Generator::outputPorts(const core::Table&) const { return type().outputs; }

std::vector<Issue> Generator::check(const core::Table&, const StepContext&) const { return {}; }

PortValues Generator::outputValues(const core::Table&, const StepContext&) const { return {}; }

std::vector<GeneratedFile> Generator::generate(const core::Table&, const StepContext&) const { return {}; }

std::string Generator::describe(const core::Table&) const {
    const std::string& text = type().description;
    return text.substr(0, text.find('.'));
}

std::vector<std::string> Generator::resources(const core::Table&) const { return {}; }

// ---- Generators --------------------------------------------------------------------------------

void Generators::add(std::shared_ptr<const Generator> generator) {
    if (!generator) {
        throw std::invalid_argument("no generator given");
    }
    for (auto& existing : m_generators) {
        if (existing->name() == generator->name()) {
            existing = std::move(generator);
            return;
        }
    }
    m_generators.push_back(std::move(generator));
}

const Generator* Generators::find(std::string_view stepType) const {
    for (const auto& g : m_generators) {
        if (g->name() == stepType) {
            return g.get();
        }
    }
    return nullptr;
}

std::vector<std::string> Generators::names() const {
    std::vector<std::string> out;
    out.reserve(m_generators.size());
    for (const auto& g : m_generators) {
        out.push_back(g->name());
    }
    return out;
}

Generators& generators() {
    static Generators registry;
    return registry;
}

}  // namespace mdbridge::workflow
