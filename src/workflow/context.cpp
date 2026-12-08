// PortValue, StepContext, GeneratedFile and the Generator interface: mdatk/workflows/base.py and
// schema.py of MDATK v0.0.4.1.
#include "mdbridge/workflow/context.hpp"

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <system_error>

#include "mdbridge/core/naming.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_file.hpp"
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

// ---- generated names (WP-04) -----------------------------------------------------------------------

namespace {

char lowerAscii(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool endsWithIgnoringCase(std::string_view text, std::string_view suffix) {
    if (text.size() < suffix.size()) {
        return false;
    }
    for (std::size_t k = 0; k < suffix.size(); ++k) {
        if (lowerAscii(text[text.size() - suffix.size() + k]) != lowerAscii(suffix[k])) {
            return false;
        }
    }
    return true;
}

// CON, PRN, AUX, NUL, COM1-9 and LPT1-9 (also with the superscript digits ¹ ² ³), as the part's
// name before its first dot (and trailing spaces): Windows opens the device instead of a file.
bool isReservedOnWindows(std::string_view part) {
    std::string stem(part.substr(0, part.find('.')));
    while (!stem.empty() && stem.back() == ' ') {
        stem.pop_back();
    }
    for (char& c : stem) {
        c = lowerAscii(c);
    }
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") {
        return true;
    }
    if (stem.size() >= 4 && (stem.compare(0, 3, "com") == 0 || stem.compare(0, 3, "lpt") == 0)) {
        const std::string digit = stem.substr(3);
        return (digit.size() == 1 && digit[0] >= '1' && digit[0] <= '9') || digit == "\xc2\xb9" ||
               digit == "\xc2\xb2" || digit == "\xc2\xb3";
    }
    return false;
}

}  // namespace

std::string generatedNameProblem(std::string_view name) {
    if (name.empty()) {
        return "is empty";
    }
    if (name.size() > 1024) {
        return "is longer than 1024 bytes";
    }
    if (name.front() == '/') {
        return "is absolute";
    }
    for (const char c : name) {
        const auto b = static_cast<unsigned char>(c);
        if (b < 0x20 || b == 0x7f) {
            return "holds a control character";
        }
        if (c == '\\' || c == ':' || c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*') {
            return std::string("holds the character '") + c + "', which Windows does not take in file names";
        }
    }
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = name.find('/', start);
        const std::string_view part = name.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (part == "..") {
            return "leaves the step directory ('..')";
        }
        if (part.empty() || part == ".") {
            return "has an empty or '.' part";
        }
        if (part.size() > 255) {
            return "has a part longer than 255 bytes";
        }
        if (part.back() == '.' || part.back() == ' ') {
            return "has a part that ends in a dot or a space (Windows drops them)";
        }
        if (isReservedOnWindows(part)) {
            return "names a device on Windows ('" + std::string(part.substr(0, part.find('.'))) + "')";
        }
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    if (endsWithIgnoringCase(name, core::kProjectSuffix)) {
        return "is a project file (" + std::string(core::kProjectSuffix) + ")";
    }
    return {};
}

// ---- generator limits (LUA-11) -----------------------------------------------------------------------

namespace {

thread_local GeneratorScope::Shared* t_scope = nullptr;

}  // namespace

GeneratorScope::GeneratorScope(const GeneratorLimits& limits) {
    if (t_scope != nullptr) {
        return;
    }
    m_shared = std::make_unique<Shared>();
    m_shared->cancel = limits.cancel;
    const double seconds = limits.seconds > 0 ? std::min(limits.seconds, 1.0e7) : 1.0e7;
    m_shared->deadline = std::chrono::steady_clock::now() +
                         std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(seconds));
    m_shared->instructionsLeft.store(limits.instructions);
    m_shared->pubchemLeft.store(limits.pubchemLookups);
    t_scope = m_shared.get();
}

GeneratorScope::~GeneratorScope() {
    if (m_shared != nullptr) {
        t_scope = nullptr;
    }
}

GeneratorScope::Shared* GeneratorScope::current() noexcept { return t_scope; }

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

std::vector<Consumer> StepContext::consumers(std::string_view port) const {
    std::vector<Consumer> out;
    for (const Consumer& c : feeds) {
        if (c.output == port) {
            out.push_back(c);
        }
    }
    return out;
}

// ---- Generator ---------------------------------------------------------------------------------

Generator::Generator(std::string stepType) : m_name(std::move(stepType)) {}

Generator::Generator(std::shared_ptr<const core::StepType> schema)
    : m_name(schema ? schema->name : std::string()), m_ownType(std::move(schema)) {
    if (!m_ownType) {
        throw std::invalid_argument("a generator with its own schema needs one");
    }
}

Generator::Generator(std::string stepType, std::shared_ptr<const core::StepType> schema)
    : m_name(std::move(stepType)), m_ownType(std::move(schema)) {
    if (m_ownType && m_ownType->name != m_name) {
        throw std::invalid_argument("the schema of step type '" + m_name + "' is named '" + m_ownType->name + "'");
    }
}

Generator::~Generator() = default;

const core::StepType& Generator::type() const { return m_ownType ? *m_ownType : core::stepType(m_name); }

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
    if (generator->ownType()) {
        if (find(generator->name()) != nullptr) {  // also a stub of that name: registry.register
            throw std::invalid_argument("bad or duplicate tool name " +
                                        core::pythonRepr(core::Value(generator->name())));
        }
        m_types.add(generator->ownType());
        m_generators.push_back(std::move(generator));
        return;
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

std::shared_ptr<const Generator> Generators::findShared(std::string_view stepType) const {
    for (const auto& g : m_generators) {
        if (g->name() == stepType) {
            return g;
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
