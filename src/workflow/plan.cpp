// The plan engine: mdatk/workflows/plan.py of MDATK v0.0.4.1, with MDBridge's fixes (WG-02, WG-03,
// WG-14, WG-15; docs/DIFFERENCES.md "Workflow: the plan engine").
#include "mdbridge/workflow/plan.hpp"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <set>
#include <stdexcept>
#include <map>
#include <memory>
#include <system_error>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "mdbridge/core/citations.hpp"
#include "mdbridge/core/clock.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/naming.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/process.hpp"
#include "mdbridge/core/text.hpp"
#include "mdbridge/version.hpp"
#include "mdbridge/workflow/text.hpp"
#include "path_util.hpp"

namespace mdbridge::workflow {

namespace {

using core::Table;
using core::Value;

const std::string kInternalCheck = "internal error while checking this step: ";

std::string repr(const std::string& text) { return core::pythonStringRepr(text); }

std::string join(const std::vector<std::string>& items, std::string_view sep) {
    std::string out;
    for (std::size_t k = 0; k < items.size(); ++k) {
        if (k) {
            out += sep;
        }
        out += items[k];
    }
    return out;
}

const Value* tableFind(const Table& table, std::string_view key) {
    for (const auto& [k, v] : table) {
        if (k == key) {
            return &v;
        }
    }
    return nullptr;
}

Value* tableFind(Table& table, std::string_view key) {
    for (auto& [k, v] : table) {
        if (k == key) {
            return &v;
        }
    }
    return nullptr;
}

void tableSet(Table& table, std::string_view key, Value value) {
    if (Value* old = tableFind(table, key)) {
        *old = std::move(value);
    } else {
        table.emplace_back(std::string(key), std::move(value));
    }
}

const core::Port* findPortSpec(const std::vector<core::Port>& ports, std::string_view name) {
    for (const core::Port& p : ports) {
        if (p.name == name) {
            return &p;
        }
    }
    return nullptr;
}

bool accepts(const core::Port& port, std::string_view kind) {
    return std::find(port.kinds.begin(), port.kinds.end(), kind) != port.kinds.end();
}

const std::string& portKind(const core::Port& port) {
    static const std::string kText = "text";
    return port.kinds.empty() ? kText : port.kinds.front();
}

std::string isoDate(const core::DateTime& t) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", t.year, t.month, t.day);
    return buf;
}

std::string writtenBy() { return std::string(kName) + " " + kVersion; }

// The generator of a known step type: the registry's, or a schema-only one owned by the plan.
const Generator* generatorFor(const Generators& registry, std::vector<std::unique_ptr<Generator>>& fallbacks,
                              const std::string& name, bool& missing) {
    if (const Generator* g = registry.find(name)) {
        missing = false;
        return g;
    }
    missing = true;
    for (const auto& f : fallbacks) {
        if (f->name() == name) {
            return f.get();
        }
    }
    fallbacks.push_back(std::make_unique<Generator>(name));
    return fallbacks.back().get();
}

// os.path.dirname of a plan-relative (POSIX) path.
std::string posixDirname(std::string_view path) { return core::posixpath::dirname(path); }

// str(value or "").strip()
std::string settingText(const Value* v) {
    if (v == nullptr || v->isNull()) {
        return {};
    }
    if (const std::string* s = v->get<std::string>()) {
        return core::pythonStrip(*s);
    }
    if (const bool* b = v->get<bool>(); b != nullptr && !*b) {
        return {};
    }
    if (const std::int64_t* i = v->get<std::int64_t>(); i != nullptr && *i == 0) {
        return {};
    }
    if (const double* d = v->get<double>(); d != nullptr && *d == 0.0) {
        return {};
    }
    if ((v->isArray() || v->isTable()) && v->size() == 0) {
        return {};
    }
    return core::pythonStrip(core::pythonStr(*v));
}

// The file `rel` (plan-relative) under the plan directory `root`: never through a symbolic link or a
// junction between the two (WP-05).
void writeText(const std::string& root, const std::string& rel, const std::string& text, bool executable) {
    const std::filesystem::path base = core::pathFromUtf8(root);
    if (!text.empty() && text.back() == '\n') {
        core::writeFileInside(base, rel, text, executable);
    } else {
        core::writeFileInside(base, rel, text + "\n", executable);
    }
}

// The key of a plan-relative path for "also written by": ASCII case folded, as Windows
// compares names (WP-04)
std::string pathKey(const std::string& rel) {
    std::string key = rel;
    for (char& c : key) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return key;
}

void setSkipped(std::vector<std::pair<std::string, std::string>>& skipped, const std::string& id, std::string why) {
    for (auto& [k, v] : skipped) {
        if (k == id) {
            v = std::move(why);
            return;
        }
    }
    skipped.emplace_back(id, std::move(why));
}

bool isSkipped(const std::vector<std::pair<std::string, std::string>>& skipped, const std::string& id) {
    return std::any_of(skipped.begin(), skipped.end(), [&](const auto& p) { return p.first == id; });
}

// The MDBRIDGE="${MDBRIDGE:-...}" line that scripts running MDBridge carry (D3, D6).
std::string mdbridgeLine(const std::string& program) { return text::mdbridgeLines(program).at(1); }

bool usesMdbridge(const std::vector<GeneratedFile>& files, const std::string& program) {
    const std::string line = mdbridgeLine(program);
    return std::any_of(files.begin(), files.end(),
                       [&](const GeneratedFile& f) { return f.isScript() && f.content.find(line) != std::string::npos; });
}

std::string mdbridgeSummary(const std::string& program) {
    if (program == text::kMdbridgeOnPath) {
        return "MDBridge: `mdbridge` from PATH (MDBRIDGE in the scripts overrides it)";
    }
    // D6: the AppImage that wrote the plan, by its path
    return "MDBridge: `" + program + "`, the AppImage that wrote the plan (MDBRIDGE in the scripts overrides it)";
}

}  // namespace

// ---- names ---------------------------------------------------------------------------------------

std::string mdbridgeProgram() {
#ifdef _WIN32
    return std::string(text::kMdbridgeOnPath);
#else
    // the AppImage runtime sets APPIMAGE (the image's path) and APPDIR (its mount point)
    const std::string appimage = core::process::environmentVariable("APPIMAGE");
    if (!appimage.empty() && appimage.front() == '/' && !core::process::environmentVariable("APPDIR").empty()) {
        return appimage;
    }
    return std::string(text::kMdbridgeOnPath);
#endif
}

std::string stepTitle(const core::PlanNode& node, const Generators* generators) {
    const core::StepType* type = generators != nullptr ? generators->findType(node.tool) : core::findStepType(node.tool);
    std::string title = !node.title.empty() ? node.title : (type != nullptr ? type->label : node.tool);
    if (type != nullptr && !type->generates) {
        return title;
    }
    return core::stepLabel(node.step) + " · " + title;
}

bool ResolvedStep::ok() const { return !hasErrors(issues); }

std::string_view ResolvedStep::level() const {
    for (std::string_view lvl : {kError, kWarning, kInfo}) {
        for (const Issue& i : issues) {
            if (i.level == lvl) {
                return lvl;
            }
        }
    }
    return "ok";
}

// ---- resolving -----------------------------------------------------------------------------------

Plan::Plan(core::WorkflowParams workflow, PlanOptions options)
    : m_workflow(std::move(workflow)), m_options(std::move(options)) {
    m_generators = m_options.generators != nullptr ? m_options.generators : &generators();
    m_root = m_options.root.empty() ? std::string() : detail::absolutePath(m_options.root);
    if (m_options.stamp) {
        m_stamp = *m_options.stamp;
    } else if (m_workflow.use_stamp) {
        m_stamp = !m_workflow.stamp.empty() ? m_workflow.stamp : core::newStamp(core::clockNow());
    }
    m_project = core::sanitizeProject(m_workflow.project_name);
    m_today = isoDate(core::clockNow());
    const GeneratorScope scope(m_options.limits);
    if (clusterMode()) {  // before resolve(): the checks say where AmberTools' files are read (WG-34)
        m_amberhome = m_options.amberhome ? *m_options.amberhome : cluster::localAmberhome();
    }
    resolve();
    if (clusterMode()) {  // WG-31: the plan checks say what runs where, so the steps are generated now
        for (const std::string& id : m_order) {
            ResolvedStep& step = *find(id);
            if (step.generates() && step.ok() && step.ctx) {
                generateStep(step);
            }
        }
    }
}

ResolvedStep* Plan::find(std::string_view id) {
    auto it = m_index.find(id);
    return it == m_index.end() ? nullptr : &m_steps[it->second];
}

const ResolvedStep* Plan::step(std::string_view id) const {
    auto it = m_index.find(id);
    return it == m_index.end() ? nullptr : &m_steps[it->second];
}

const ResolvedStep& Plan::at(std::string_view id) const {
    const ResolvedStep* s = step(id);
    if (s == nullptr) {
        throw std::out_of_range(std::string(id));
    }
    return *s;
}

std::vector<std::string> Plan::stepIds() const {
    std::vector<std::string> out;
    out.reserve(m_steps.size());
    for (const ResolvedStep& s : m_steps) {
        out.push_back(s.node.id);
    }
    return out;
}

std::vector<std::string> Plan::allStepIds() const {
    std::vector<std::string> out = m_order;
    for (const ResolvedStep& s : m_steps) {
        if (std::find(m_order.begin(), m_order.end(), s.node.id) == m_order.end()) {
            out.push_back(s.node.id);
        }
    }
    return out;
}

void Plan::resolve() {
    for (const core::PlanNode& n : m_workflow.nodes) {
        if (n.id.empty() || m_index.count(n.id) != 0) {
            m_issues.push_back(makeIssue(kError, "duplicate or empty step id " + repr(n.id)));
            continue;
        }
        ResolvedStep step;
        step.node = n;
        step.label = stepTitle(n, m_generators);
        step.type = m_generators->findType(n.tool);
        if (step.type == nullptr) {
            step.issues.push_back(makeIssue(kError, "unknown step type " + repr(n.tool)));
        } else {
            bool missing = false;
            step.generator = generatorFor(*m_generators, m_fallbacks, step.type->name, missing);
            if (!missing) {  // US-01: the plan keeps what it points into
                m_held.push_back(m_generators->findShared(step.type->name));
            }
            step.settings = step.type->normalise(n.settings, &step.issues, [](const std::string&) {});
            if (missing) {
                // PROVISIONAL (W1-A): a step type whose generator is not loaded (built-in ones until
                // milestone 7 wave 2; a user step whose file failed to load)
                step.issues.push_back(makeIssue(
                    kError, "step type " + repr(n.tool) + " is not available: its generator is not loaded"));
            }
        }
        m_index.emplace(n.id, m_steps.size());
        m_steps.push_back(std::move(step));
    }
    // the ports of each step for its settings (a generator that fails here fails the step's check)
    for (ResolvedStep& step : m_steps) {
        if (step.generator == nullptr) {
            continue;
        }
        try {
            step.inputPorts = step.generator->inputPorts(step.settings);
            step.outputPorts = step.generator->outputPorts(step.settings);
        } catch (const std::exception& e) {
            step.inputPorts.clear();
            step.outputPorts.clear();
            step.issues.push_back(makeIssue(kError, kInternalCheck + e.what()));
        }
    }

    const std::vector<core::PlanEdge> edges = validEdges();

    // _toposort: Kahn's algorithm, independent steps by (step, y, x, id)
    std::map<std::string, int, std::less<>> indeg;
    std::map<std::string, std::vector<std::string>, std::less<>> succ;
    for (const ResolvedStep& s : m_steps) {
        indeg[s.node.id] = 0;
        succ[s.node.id];
    }
    for (const core::PlanEdge& e : edges) {
        ++indeg[e.target];
        succ[e.source].push_back(e.target);
    }
    using Key = std::tuple<std::int64_t, double, double, std::string>;
    auto key = [&](const std::string& id) {
        const core::PlanNode& n = m_steps[m_index.find(id)->second].node;
        return Key{n.step, n.y, n.x, id};
    };
    std::set<Key> heap;
    for (const ResolvedStep& s : m_steps) {
        if (indeg[s.node.id] == 0) {
            heap.insert(key(s.node.id));
        }
    }
    while (!heap.empty()) {
        const std::string id = std::get<3>(*heap.begin());
        heap.erase(heap.begin());
        m_order.push_back(id);
        for (const std::string& t : succ[id]) {
            if (--indeg[t] == 0) {
                heap.insert(key(t));
            }
        }
    }
    for (ResolvedStep& s : m_steps) {
        if (indeg[s.node.id] > 0) {
            s.issues.push_back(makeIssue(kError, "this step is part of a loop of connections"));
        }
    }

    // MDATK 0.1.4: the steps each step's outputs feed (StepContext.consumers), with their normalised settings
    std::map<std::string, std::vector<Consumer>, std::less<>> feeds;
    for (const core::PlanEdge& e : edges) {
        const ResolvedStep& dst = *find(e.target);
        feeds[e.source].push_back(Consumer{e.target, dst.label, dst.node.tool, e.input, e.output, dst.settings});
    }
    for (const std::string& id : m_order) {
        std::vector<core::PlanEdge> incoming;
        for (const core::PlanEdge& e : edges) {
            if (e.target == id) {
                incoming.push_back(e);
            }
        }
        const auto fed = feeds.find(id);
        resolveStep(*find(id), incoming, fed != feeds.end() ? std::move(fed->second) : std::vector<Consumer>{});
    }
    checkStepsAndNames();
    checkSharedOutputs();
}

std::vector<core::PlanEdge> Plan::validEdges() {
    std::vector<core::PlanEdge> valid;
    for (const core::PlanEdge& e : m_workflow.edges) {
        ResolvedStep* src = find(e.source);
        ResolvedStep* dst = find(e.target);
        if (src == nullptr || dst == nullptr || !src->known() || !dst->known()) {
            m_issues.push_back(
                makeIssue(kWarning, "ignoring a connection to a missing step (" + e.source + " -> " + e.target + ")"));
            continue;
        }
        if (findPortSpec(src->outputPorts, e.output) == nullptr) {
            dst->issues.push_back(makeIssue(
                kWarning, src->label + " no longer produces '" + e.output + "'; that connection is ignored"));
            continue;
        }
        if (findPortSpec(dst->inputPorts, e.input) == nullptr) {
            dst->issues.push_back(
                makeIssue(kWarning, "this step no longer has an input '" + e.input + "'; that connection is ignored"));
            continue;
        }
        valid.push_back(e);
    }
    return valid;
}

namespace {

// CIT-07: a warning for the resource ids a user step reports that the citation table lacks (keysFor
// drops them, so the step would go uncited without a word); up to five named. A resources function that
// fails is left to the citations (they then cite the pipeline only).
void unknownResources(ResolvedStep& step) {
    std::vector<std::string> unknown;
    try {
        for (const std::string& id : core::citations::unique(step.generator->resources(step.settings))) {
            if (core::citations::findResource(id) == nullptr) {
                unknown.push_back(id);
            }
        }
    } catch (const std::exception&) {
        return;
    }
    if (unknown.empty()) {
        return;
    }
    std::string names;
    for (std::size_t i = 0; i < unknown.size() && i < 5; ++i) {
        names += (i == 0 ? "" : ", ") + repr(unknown[i]);
    }
    if (unknown.size() > 5) {
        names += " and " + std::to_string(unknown.size() - 5) + " more";
    }
    step.issues.push_back(makeIssue(kWarning, std::string(unknown.size() == 1 ? "resource id " : "resource ids ") +
                                                  names + (unknown.size() == 1 ? " is" : " are") +
                                                  " not in the citation table and will not be cited"));
}

}  // namespace

void Plan::resolveStep(ResolvedStep& step, const std::vector<core::PlanEdge>& incoming,
                       std::vector<Consumer> consumers) {
    if (!step.known()) {
        return;
    }
    const core::PlanNode& node = step.node;
    PortValues inputs;
    for (const core::Port& port : step.inputPorts) {
        const std::string key = "input:" + port.name;
        std::vector<const PortValue*> values;
        for (const core::PlanEdge& e : incoming) {
            if (e.input != port.name) {
                continue;
            }
            const ResolvedStep& src = *find(e.source);
            const PortValue* pv = findPort(src.outputs, e.output);
            if (pv == nullptr || pv->paths.empty()) {
                step.issues.push_back(makeIssue(port.optional ? kWarning : kError,
                                                port.label + ": " + src.label +
                                                    " does not produce this file with its current settings",
                                                {key}));
                continue;
            }
            if (!accepts(port, pv->kind)) {
                step.issues.push_back(
                    makeIssue(kError, port.label + " cannot take a " + core::kindLabel(pv->kind), {key}));
                continue;
            }
            values.push_back(pv);
        }
        if (values.size() > 1 && !port.multiple) {
            step.issues.push_back(makeIssue(
                kError, port.label + " takes one file but " + std::to_string(values.size()) + " steps feed it", {key}));
            values.resize(1);
        }
        const Value* chosenValue = tableFind(node.files, port.name);
        const std::string chosen = chosenValue != nullptr ? chosenValue->stringOr() : std::string();
        if (!values.empty()) {
            PortValue merged;
            for (const PortValue* v : values) {
                merged.paths.insert(merged.paths.end(), v->paths.begin(), v->paths.end());
            }
            merged.kind = values.front()->kind;
            merged.data = values.front()->data;
            merged.source = values.front()->source;
            merged.sourceLabel = values.front()->sourceLabel;
            inputs.emplace_back(port.name, std::move(merged));
            if (!chosen.empty()) {
                step.issues.push_back(makeIssue(
                    kInfo, port.label + ": the connected file is used; the hand-picked file is ignored", {key}));
            }
        } else if (!chosen.empty()) {
            PortValue picked;
            std::size_t start = 0;
            while (start <= chosen.size()) {
                std::size_t end = chosen.find(';', start);
                if (end == std::string::npos) {
                    end = chosen.size();
                }
                const std::string piece = core::pythonStrip(std::string_view(chosen).substr(start, end - start));
                if (!piece.empty()) {
                    picked.paths.push_back(detail::handPickedPath(piece));
                }
                start = end + 1;
            }
            std::string kind = !picked.paths.empty() ? core::guessKind(picked.paths.front()) : portKind(port);
            if (!accepts(port, kind)) {
                kind = portKind(port);
            }
            picked.kind = kind;
            picked.sourceLabel = "chosen file";
            for (const std::string& p : picked.paths) {
                if (!detail::pathExists(p)) {
                    step.issues.push_back(makeIssue(kWarning, port.label + ": file not found (yet): " + p, {key}));
                    break;
                }
            }
            // WG-17: on Windows a hand-picked file is a drive or share path, which the script (bash on Linux
            // or WSL) cannot open; on Linux no hand-picked path is one
            for (const std::string& p : picked.paths) {
                if (detail::isWindowsPath(p)) {
                    step.issues.push_back(makeIssue(kWarning,
                                                    port.label + ": " + std::string(kWindowsPathWarning) + ": " + p +
                                                        "; copy the file next to the plan or give its Linux path",
                                                    {key}));
                    break;
                }
            }
            inputs.emplace_back(port.name, std::move(picked));
        } else if (!port.optional) {
            step.issues.push_back(
                makeIssue(kError, port.label + ": connect a step that produces it or choose a file", {key}));
        }
    }
    StepContext ctx(m_project, node.step, m_stamp, step.type->tag, std::move(inputs), m_root,
                    m_workflow.step_dirs, step.label, node.id, m_options.groups);
    ctx.today = m_today;
    ctx.mdbridge = m_options.mdbridge;
    ctx.preview = m_options.preview;
    ctx.clusterMode = clusterMode();
    ctx.amberToolsHere = !m_amberhome.empty();
    ctx.feeds = std::move(consumers);
    step.ctx = std::move(ctx);
    if (step.type->generates && node.step < 1) {
        step.issues.push_back(makeIssue(kError, "step numbers start at 1"));
    }
    try {
        std::vector<Issue> found = step.generator->check(step.settings, *step.ctx);
        step.issues.insert(step.issues.end(), found.begin(), found.end());
        step.outputs = step.generator->outputValues(step.settings, *step.ctx);
    } catch (const std::exception& e) {  // a generator bug must not break the planner
        step.issues.push_back(makeIssue(kError, kInternalCheck + e.what()));
        step.outputs.clear();
    }
    if (step.generator->ownType() != nullptr) {  // a user step (the built-ins' ids are all known: CIT-07)
        unknownResources(step);
    }
    for (auto& [port, value] : step.outputs) {
        value.source = node.id;
        value.sourceLabel = step.label;
    }
}

void Plan::checkStepsAndNames() {
    std::map<std::pair<std::int64_t, std::string>, std::string> seen;
    for (const std::string& id : m_order) {
        ResolvedStep& step = *find(id);
        if (!step.generates()) {
            continue;
        }
        const auto key = std::make_pair(step.node.step, step.type->tag);
        auto it = seen.find(key);
        if (it != seen.end()) {
            const ResolvedStep& other = *find(it->second);
            step.issues.push_back(makeIssue(kError, step.label + " and " + other.label +
                                                        " would write into the same directory with the same names: give "
                                                        "one of them another step number"));
        }
        seen[key] = id;
    }
    std::vector<std::pair<std::int64_t, std::vector<std::string>>> numbers;  // in first-use order
    for (const std::string& id : m_order) {
        const ResolvedStep& step = *find(id);
        if (!step.generates()) {
            continue;
        }
        auto it = std::find_if(numbers.begin(), numbers.end(), [&](const auto& p) { return p.first == step.node.step; });
        if (it == numbers.end()) {
            numbers.push_back({step.node.step, {step.label}});
        } else {
            it->second.push_back(step.label);
        }
    }
    for (const auto& [num, labels] : numbers) {
        if (labels.size() > 1) {
            m_issues.push_back(makeIssue(kInfo, "step number " + core::stepLabel(num) + " is used by " + join(labels, ", ")));
        }
    }
}

// WG-03 (MDATK 0.1.2 Plan._check_shared_outputs): an output file that an earlier step writes too.
void Plan::checkSharedOutputs() {
    std::map<std::string, std::string> claimed;  // plan-relative path -> the first step writing it
    for (const std::string& id : m_order) {
        ResolvedStep& step = *find(id);
        if (!step.generates() || !step.ctx) {
            continue;
        }
        // another step's files, and files chosen by hand that the step passes on
        std::set<std::string> passed;
        for (const auto& [port, value] : step.ctx->inputs) {
            passed.insert(value.paths.begin(), value.paths.end());
        }
        for (const core::Section& section : step.type->sections) {
            if (section.repeat) {
                continue;
            }
            for (const core::Option& opt : section.options) {
                if (opt.kind == core::OptionKind::File) {
                    passed.insert(settingText(tableFind(step.settings, opt.key)));
                }
            }
        }
        for (const auto& [port, value] : step.outputs) {
            for (const std::string& path : value.paths) {
                if (detail::isAbsolutePath(path) || passed.count(path) != 0 || posixDirname(path) != step.ctx->folder) {
                    continue;  // not written by this step
                }
                const std::string& firstId = claimed.emplace(path, id).first->second;
                const ResolvedStep& first = *find(firstId);
                if (&first == &step || (first.node.step == step.node.step && first.type->tag == step.type->tag)) {
                    continue;  // the same step, or a pair already reported as writing the same names
                }
                step.issues.push_back(makeIssue(kError, "output '" + port + "': " + path + " is also written by " +
                                                            first.label + "; give one of them another file name"));
            }
        }
    }
}

// ---- queries ---------------------------------------------------------------------------------------

std::vector<std::pair<std::string, Issue>> Plan::allIssues() const {
    std::vector<std::pair<std::string, Issue>> out;
    for (const Issue& i : m_issues) {
        out.emplace_back("", i);
    }
    for (const std::string& id : allStepIds()) {
        for (const Issue& i : at(id).issues) {
            out.emplace_back(id, i);
        }
    }
    return out;
}

bool Plan::hasErrors(const Selection& ids) const {
    if (workflow::hasErrors(m_issues)) {
        return true;
    }
    for (const ResolvedStep& s : m_steps) {
        if ((!ids || std::find(ids->begin(), ids->end(), s.node.id) != ids->end()) && !s.ok()) {
            return true;
        }
    }
    return false;
}

std::string Plan::nodePath(std::string_view path) const {
    return detail::isAbsolutePath(path) ? std::string(path) : detail::joinPath(m_root, path);
}

bool Plan::selected(const Selection& ids, const std::string& id) const {
    return !ids || std::find(ids->begin(), ids->end(), id) != ids->end();
}

std::vector<std::string> Plan::stepResources(std::string_view id) const {
    const GeneratorScope scope(m_options.limits);
    const ResolvedStep& s = at(id);
    if (s.generator == nullptr) {
        return {};
    }
    const std::vector<std::string> resources = s.generator->resources(s.settings);
    return core::citations::unique(resources);
}

std::vector<std::string> Plan::stepCitations(std::string_view id) const {
    const std::vector<std::string> resources = stepResources(id);
    return core::citations::keysFor(resources);
}

// ---- generating --------------------------------------------------------------------------------------

// generate_step: the generator's files, with a "Please cite" block for the resources the step uses
// inserted after the header comments of its scripts.
void Plan::generateStep(ResolvedStep& step) {
    if (step.generated) {
        return;
    }
    step.generated = true;
    try {
        std::vector<GeneratedFile> files = step.generator->generate(step.settings, *step.ctx);
        for (const GeneratedFile& f : files) {  // WP-04: every generator, C++ ones too
            const std::string problem = generatedNameProblem(f.name);
            if (!problem.empty()) {
                throw std::runtime_error("the file name " + repr(f.name) + " " + problem);
            }
        }
        const std::vector<std::string> cite = core::citations::commentLines(stepResources(step.node.id));
        if (!cite.empty()) {
            for (GeneratedFile& f : files) {
                if (!f.isScript() || f.content.rfind("#!", 0) != 0) {
                    continue;
                }
                std::vector<std::string> lines;
                std::size_t start = 0;
                for (;;) {
                    const std::size_t end = f.content.find('\n', start);
                    lines.push_back(f.content.substr(start, end == std::string::npos ? std::string::npos : end - start));
                    if (end == std::string::npos) {
                        break;
                    }
                    start = end + 1;
                }
                std::size_t k = 1;
                while (k < lines.size() && lines[k].rfind("#", 0) == 0) {
                    ++k;  // after the header comment block
                }
                lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(k), cite.begin(), cite.end());
                f.content = join(lines, "\n");
            }
        }
        if (clusterMode()) {  // D12 (WG-31 / WG-32): no script calls MDBridge
            cluster::Options options;
            options.amberhome = m_amberhome;
            options.mdbridge = m_options.mdbridge;
            auto plan = std::make_shared<cluster::StepPlan>(cluster::transform(std::move(files), *step.ctx, options));
            files = plan->files;
            const std::string text = cluster::checkText(*plan);
            if (!text.empty()) {
                step.issues.push_back(makeIssue(kInfo, text));
            }
            step.cluster = std::move(plan);
        }
        step.files = std::move(files);
    } catch (const std::exception& e) {  // WP-01: the step is skipped, the others are written
        step.files.clear();
        step.generateError = e.what();
    }
}

const std::vector<GeneratedFile>& Plan::files(std::string_view id) {
    const GeneratorScope scope(m_options.limits);
    static const std::vector<GeneratedFile> kNone;
    ResolvedStep* s = find(id);
    if (s == nullptr || !s->generates() || !s->ok() || !s->ctx) {
        return kNone;
    }
    generateStep(*s);
    return s->files;
}

std::vector<std::pair<std::string, std::vector<GeneratedFile>>> Plan::generate(const Selection& ids) {
    const GeneratorScope scope(m_options.limits);
    std::vector<std::pair<std::string, std::vector<GeneratedFile>>> out;
    for (const std::string& id : m_order) {
        if (!selected(ids, id)) {
            continue;
        }
        ResolvedStep& s = *find(id);
        if (!s.generates() || !s.ok()) {
            continue;
        }
        generateStep(s);
        out.emplace_back(id, s.files);
    }
    return out;
}

WriteReport Plan::write(const Selection& ids, bool master) {
    if (m_root.empty()) {
        throw std::invalid_argument("no plan directory set");
    }
    const GeneratorScope scope(m_options.limits);
    WriteReport report;
    report.root = m_root;
    std::vector<std::string> targets;
    for (const std::string& id : m_order) {
        if (selected(ids, id)) {
            targets.push_back(id);
        }
    }
    for (const std::string& id : targets) {
        const ResolvedStep& s = *find(id);
        if (s.generates() && !s.ok()) {
            std::vector<std::string> messages;
            for (const Issue& i : s.issues) {
                if (i.level == kError) {
                    messages.push_back(i.message);
                }
            }
            setSkipped(report.skipped, id, join(messages, "; "));
        }
    }
    const auto generated = generate(targets);
    for (const auto& [id, files] : generated) {
        const ResolvedStep& s = *find(id);
        if (!s.generateError.empty()) {
            setSkipped(report.skipped, id, "internal error while writing this step: " + s.generateError);
        }
    }
    // WP-04: every generator's names (C++ ones too) are checked again here; the plan's own files and
    // a name that differs from another one only in case count as the same file
    const std::string masterRel = core::fileName(m_project, 0, "plan", m_stamp, "sh");
    const std::string summaryRel = core::fileName(m_project, 0, "plan", m_stamp, "md");
    std::map<std::string, std::string> paths;
    for (const auto& [id, files] : generated) {
        const StepContext& ctx = *find(id)->ctx;
        for (const GeneratedFile& f : files) {
            const std::string problem = generatedNameProblem(f.name);
            if (!problem.empty()) {
                setSkipped(report.skipped, id, "internal error while writing this step: the file name " +
                                                   repr(f.name) + " " + problem);
                continue;
            }
            const std::string rel = ctx.fromOwn(f.name);
            const std::string key = pathKey(rel);
            if (key == pathKey(masterRel) || key == pathKey(summaryRel)) {
                setSkipped(report.skipped, id, rel + " is the plan's own master script or summary");
                continue;
            }
            auto it = paths.find(key);
            if (it != paths.end()) {
                setSkipped(report.skipped, id, rel + " is also written by " + find(it->second)->label);
            }
            paths.emplace(key, id);
        }
    }
    for (const auto& [id, files] : generated) {
        if (isSkipped(report.skipped, id)) {
            continue;
        }
        const StepContext& ctx = *find(id)->ctx;
        const ResolvedStep& resolved = *find(id);
        if (resolved.cluster != nullptr && !resolved.cluster->writeTime.empty()) {
            // WG-31 (A): the step's other files first, then MDBridge's part, then the scripts with the hashes
            const std::string stepDir = ctx.folder.empty() ? m_root : detail::joinPath(m_root, ctx.folder);
            for (const GeneratedFile& f : files) {
                if (!f.isScript()) {
                    const std::string rel = ctx.fromOwn(f.name);
                    writeText(m_root, rel, f.content, f.executable());
                    report.written.push_back(detail::joinPath(m_root, rel));
                }
            }
            std::string failure;
            std::vector<std::string> scripts;
            if (!m_options.mdbridgeCommand) {
                failure = "cluster mode needs MDBridge's commands to write this step (its part runs when the plan is written)";
            } else {
                std::error_code ec;
                std::filesystem::create_directories(core::pathFromUtf8(stepDir), ec);
                for (const cluster::Call& call : resolved.cluster->writeTime) {
                    std::string messages;
                    int status = 1;
                    try {
                        status = m_options.mdbridgeCommand(cluster::resolvedWords(call, stepDir, m_amberhome), messages);
                    } catch (const std::exception& e) {
                        messages += e.what();
                    }
                    if (status != 0) {
                        failure = "cluster mode: " + call.label + " failed when the plan was written" +
                                  (core::pythonStrip(messages).empty() ? std::string() : ": " + core::pythonStrip(messages));
                        break;
                    }
                }
            }
            for (const GeneratedFile& f : files) {
                if (!failure.empty()) {
                    break;
                }
                if (f.isScript()) {
                    try {
                        scripts.push_back(cluster::fillHashes(f.content, stepDir, m_amberhome));
                    } catch (const std::exception& e) {
                        failure = e.what();
                    }
                }
            }
            if (!failure.empty()) {
                setSkipped(report.skipped, id, failure);
                continue;
            }
            std::size_t k = 0;
            for (const GeneratedFile& f : files) {
                if (f.isScript()) {
                    const std::string rel = ctx.fromOwn(f.name);
                    writeText(m_root, rel, scripts[k++], f.executable());
                    report.written.push_back(detail::joinPath(m_root, rel));
                }
            }
            continue;
        }
        for (const GeneratedFile& f : files) {
            const std::string rel = ctx.fromOwn(f.name);
            const std::string path = detail::joinPath(m_root, rel);
            writeText(m_root, rel, f.content, f.executable());
            report.written.push_back(path);
        }
    }
    if (m_workflow.use_stamp && m_workflow.stamp.empty()) {
        m_workflow.stamp = m_stamp;
        report.newStamp = m_stamp;
    }
    if (master && !ids) {
        report.master = detail::joinPath(m_root, masterRel);
        writeText(m_root, masterRel, masterScript(), true);
        report.summary = detail::joinPath(m_root, summaryRel);
        writeText(m_root, summaryRel, summaryText(), false);
        report.written.push_back(report.master);
        report.written.push_back(report.summary);
    }
    return report;
}

std::string Plan::masterScript() {
    const GeneratorScope scope(m_options.limits);
    std::vector<std::string> lines{
        "#!/bin/bash",
        "# Master script of plan " + m_project + " - written by " + writtenBy() + " on " + m_today + ".",
        "# Runs the main script of every step in plan order.  Scripts marked 'run separately'",
        "# (e.g. production runs for a cluster) are listed but not started.",
        "",
        "set -eo pipefail",
        "cd \"$(dirname \"$0\")\"",
        ""};
    if (clusterMode()) {  // WG-32
        lines.insert(lines.begin() + 4, "# Cluster mode: it stops after the first cluster stage of a step that needs MDBridge on its");
        lines.insert(lines.begin() + 5, "# own machine (mdbridge workflow continue); the steps after it are run by hand.");
    }
    std::string stoppedAt;  // cluster mode: the step whose first stage ends this script
    for (const std::string& id : m_order) {
        ResolvedStep& step = *find(id);
        if (!step.generates()) {
            continue;
        }
        lines.push_back("# " + step.label);
        if (!stoppedAt.empty()) {
            if (step.ok()) {
                generateStep(step);
            }
            lines.push_back("#   (cluster mode: not run here, after the stop of " + stoppedAt + ")");
            for (const GeneratedFile& f : step.files) {
                if (f.role == kRoleRun || f.role == kRoleRunSeparate) {
                    lines.push_back("#   bash " + step.ctx->fromOwn(f.name));
                }
            }
            lines.push_back("");
            continue;
        }
        if (step.ok()) {
            generateStep(step);
        } else {
            lines.push_back("#   (not written: the step has errors)");
        }
        // WG-02: a step that reads from a step with errors is not called
        const std::vector<std::string> broken = step.ok() ? brokenSources(id) : std::vector<std::string>{};
        if (!broken.empty()) {
            std::vector<std::string> labels;
            for (const std::string& b : broken) {
                labels.push_back(at(b).label);
            }
            lines.push_back("#   (not run: reads from " + join(labels, ", ") + ", which " +
                            (labels.size() == 1 ? "has" : "have") + " errors)");
            lines.push_back("");
            continue;
        }
        if (!step.generateError.empty()) {  // WP-01
            lines.push_back("#   (not written: internal error while writing this step)");
        }
        for (const GeneratedFile& f : step.files) {
            const std::string rel = step.ctx->fromOwn(f.name);
            if (f.role == kRoleRun) {
                lines.push_back("bash \"" + rel + "\"");
                // WG-44 (MDATK 0.0.13): a main script that waits with exit 0 leaves <script>.waiting; the master
                // script stops there (the steps after it need what the separately run script makes)
                if (f.content.find(f.name + std::string(kWaitingExtension)) != std::string::npos) {
                    lines.push_back("if [ -e \"" + rel + std::string(kWaitingExtension) + "\" ]; then echo \"WAITING: " + rel +
                                    " waits for its separately run script; run that, then this script again\" >&2; "
                                    "exit 0; fi");
                }
            } else if (f.role == kRoleRunSeparate) {
                lines.push_back("#   run separately: bash " + rel);
            }
        }
        if (clusterMode() && step.staged()) {
            const cluster::LocalStage& stop = step.cluster->stages.front();
            lines.push_back("echo \"Cluster mode: " + step.label + " stopped after its stage 1. Copy " +
                            step.ctx->fromOwn(stop.returnName) +
                            " to the machine with MDBridge and run 'mdbridge workflow continue' on it; then run the later stages "
                            "and steps by hand (see the summary).\"");
            lines.push_back("exit 0");
            stoppedAt = step.label;
        }
        lines.push_back("");
    }
    return join(lines, "\n");
}

std::string Plan::summaryText() {
    const GeneratorScope scope(m_options.limits);
    for (const std::string& id : m_order) {
        ResolvedStep& step = *find(id);
        if (step.generates() && step.ok()) {
            generateStep(step);
        }
    }
    std::vector<std::string> lines{"# Plan " + m_project, "",
                                   "Written by " + writtenBy() + " on " + m_today +
                                       ". File names follow `<project>_<step>_<tool>_<time>.<ext>`" +
                                       (!m_stamp.empty() ? " with time stamp `" + m_stamp + "`." : " (no time stamp)."),
                                   ""};
    if (clusterMode()) {  // WG-31 / WG-32: what runs where
        lines.push_back("Cluster mode: no script calls MDBridge. Its part of a step runs on this machine, when the plan "
                        "is written where its inputs exist then, else at a stop: the step's cluster stage packs a "
                        "return tarball, `mdbridge workflow continue` (RNAdo: Continue...) runs MDBridge's part here and "
                        "packs an upload tarball for the next cluster stage. Copy the plan directory to the cluster "
                        "after writing it." +
                        std::string(m_amberhome.empty() ? " AmberTools was not found on this machine: steps that read "
                                                          "its files stop once for them."
                                                        : " AmberTools on this machine: `" + m_amberhome + "`."));
        lines.push_back("");
    }
    for (const std::string& id : m_order) {
        const ResolvedStep& step = *find(id);
        if (!step.known()) {
            continue;
        }
        if (step.node.tool == "note") {
            const Value* text = tableFind(step.settings, "text");
            const std::string body = core::pythonStrip(text != nullptr ? text->stringOr() : std::string());
            if (!body.empty()) {
                for (const std::string& line : core::pythonSplitlines(body)) {
                    lines.push_back("> " + line);
                }
                lines.push_back("");
            }
            continue;
        }
        lines.push_back("## " + step.label);
        lines.push_back("");
        if (step.type->generates && step.ctx) {
            lines.push_back("Directory: `" + (step.ctx->folder.empty() ? std::string(".") : step.ctx->folder) + "`  ");
        }
        // D3 / D6: the steps whose scripts run MDBridge say which program
        if (usesMdbridge(step.files, m_options.mdbridge)) {
            lines.push_back("Type: " + step.type->label + "  ");
            lines.push_back(mdbridgeSummary(m_options.mdbridge));
        } else {
            lines.push_back("Type: " + step.type->label);
        }
        lines.push_back("");
        if (step.ctx && !step.ctx->inputs.empty()) {
            lines.push_back("Inputs:");
            for (const auto& [port, value] : step.ctx->inputs) {
                const std::string src = !value.source.empty() ? " (from " + value.sourceLabel + ")" : std::string();
                lines.push_back("- " + port + ": `" + join(value.paths, "`, `") + "`" + src);
            }
            lines.push_back("");
        }
        if (!step.outputs.empty()) {
            lines.push_back("Outputs:");
            for (const auto& [port, value] : step.outputs) {
                lines.push_back("- " + port + ": `" + join(value.paths, "`, `") + "`");
            }
            lines.push_back("");
        }
        if (!step.files.empty()) {
            std::vector<std::string> names;
            for (const GeneratedFile& f : step.files) {
                names.push_back("`" + f.name + "`");
            }
            lines.push_back("Files written: " + join(names, ", "));
            lines.push_back("");
        }
        if (step.cluster != nullptr && step.ctx) {
            const std::vector<std::string> where = cluster::summaryLines(*step.cluster, *step.ctx);
            if (!where.empty()) {
                lines.push_back("Where it runs (cluster mode):");
                lines.insert(lines.end(), where.begin(), where.end());
                lines.push_back("");
            }
        }
        std::vector<std::string> notes;
        for (const Issue& i : step.issues) {
            if (i.level != kInfo) {
                notes.push_back("- " + i.text());
            }
        }
        if (!step.generateError.empty()) {  // WP-01
            notes.push_back("- ERROR: internal error while writing this step: " + step.generateError);
        }
        if (!notes.empty()) {
            lines.push_back("Checks:");
            lines.insert(lines.end(), notes.begin(), notes.end());
            lines.push_back("");
        }
    }
    return join(lines, "\n");
}

// ---- the runner's view -----------------------------------------------------------------------------

std::string ScriptJob::waitingMessage() const {
    std::vector<std::string> names;
    for (const std::string& p : separate) {
        names.push_back(core::pathBasename(p));
    }
    return "waiting for a separately run script: " + (names.empty() ? std::string("a separately run script") : join(names, ", "));
}

std::vector<ScriptJob> Plan::jobs(const Selection& ids, bool includeSeparate) {
    const GeneratorScope scope(m_options.limits);
    // the steps each step reads from, directly or not (MDATK 0.1.4.1 runner.plan_jobs: ancestors)
    std::map<std::string, std::vector<std::string>, std::less<>> parents;
    for (const core::PlanEdge& e : m_workflow.edges) {
        parents[e.target].push_back(e.source);
    }
    const auto ancestors = [&parents](const std::string& id) {
        std::set<std::string, std::less<>> seen;
        std::vector<std::string> todo;
        if (auto it = parents.find(id); it != parents.end()) {
            todo = it->second;
        }
        while (!todo.empty()) {
            const std::string cur = todo.back();
            todo.pop_back();
            if (seen.insert(cur).second) {
                if (auto it = parents.find(cur); it != parents.end()) {
                    todo.insert(todo.end(), it->second.begin(), it->second.end());
                }
            }
        }
        return seen;
    };
    std::vector<std::string> chosen;
    for (const std::string& id : m_order) {
        if (selected(ids, id)) {
            chosen.push_back(id);
        }
    }
    std::vector<ScriptJob> out;
    for (const std::string& id : chosen) {
        ResolvedStep& step = *find(id);
        if (!step.generates() || !step.ok()) {
            continue;
        }
        generateStep(step);
        std::vector<std::string> separate;
        for (const GeneratedFile& f : step.files) {
            if (f.role == kRoleRunSeparate) {
                separate.push_back(detail::joinPath(m_root, step.ctx->fromOwn(f.name)));
            }
        }
        const std::set<std::string, std::less<>> before = ancestors(id);
        std::vector<std::string> after;
        for (const std::string& a : chosen) {
            if (before.count(a) != 0) {
                after.push_back(a);
            }
        }
        std::vector<std::pair<std::string_view, bool>> passes{{kRoleRun, false}};
        if (includeSeparate && !separate.empty()) {  // then its separate scripts, then its main script again
            passes.emplace_back(kRoleRunSeparate, false);
            passes.emplace_back(kRoleRun, true);
        }
        for (const auto& [role, again] : passes) {
            for (const GeneratedFile& f : step.files) {
                if (f.role == role) {
                    ScriptJob job;
                    job.nodeId = id;
                    job.step = step.node.step;
                    job.title = step.label;
                    job.path = detail::joinPath(m_root, step.ctx->fromOwn(f.name));
                    job.citations = stepCitations(id);
                    job.after = after;
                    job.separate = separate;
                    job.role = std::string(role);
                    job.again = again;
                    out.push_back(std::move(job));
                }
            }
        }
        if (step.staged()) {  // WG-32: the run stops at the step's first stop
            break;
        }
    }
    return out;
}

std::vector<std::string> Plan::separateScripts(const Selection& ids) {
    const GeneratorScope scope(m_options.limits);
    std::vector<std::string> out;
    for (const std::string& id : m_order) {
        if (!selected(ids, id) || !find(id)->ctx) {
            continue;
        }
        const ResolvedStep& step = *find(id);
        for (const GeneratedFile& f : files(id)) {
            if (f.role == kRoleRunSeparate) {
                out.push_back(detail::joinPath(m_root, step.ctx->fromOwn(f.name)));
            }
        }
    }
    return out;
}

std::vector<std::string> Plan::brokenSources(std::string_view id) const {
    std::map<std::string, std::vector<std::string>, std::less<>> sources;
    for (const core::PlanEdge& e : m_workflow.edges) {
        sources[e.target].push_back(e.source);
    }
    std::set<std::string, std::less<>> seen;
    std::vector<std::string> todo;
    if (auto it = sources.find(id); it != sources.end()) {
        todo = it->second;
    }
    while (!todo.empty()) {
        const std::string cur = todo.back();
        todo.pop_back();
        if (seen.count(cur) != 0 || step(cur) == nullptr) {
            continue;
        }
        seen.insert(cur);
        if (auto it = sources.find(cur); it != sources.end()) {
            todo.insert(todo.end(), it->second.begin(), it->second.end());
        }
    }
    std::vector<std::string> out;
    for (const std::string& n : allStepIds()) {
        const ResolvedStep& s = at(n);
        if (seen.count(n) != 0 && s.generates() && !s.ok()) {
            out.push_back(n);
        }
    }
    return out;
}

std::vector<std::string> Plan::readersOf(const std::vector<std::string>& ids) const {
    std::map<std::string, std::vector<std::string>, std::less<>> readers;
    for (const core::PlanEdge& e : m_workflow.edges) {
        readers[e.source].push_back(e.target);
    }
    std::set<std::string, std::less<>> after;
    std::vector<std::string> todo = ids;
    while (!todo.empty()) {
        const std::string cur = todo.back();
        todo.pop_back();
        if (auto it = readers.find(cur); it != readers.end()) {
            for (const std::string& t : it->second) {
                if (after.insert(t).second) {
                    todo.push_back(t);
                }
            }
        }
    }
    std::vector<std::string> out;
    for (const std::string& n : allStepIds()) {
        if (after.count(n) != 0) {
            out.push_back(n);
        }
    }
    return out;
}

// ---- the stand-alone wizard and the analysis link ----------------------------------------------

core::PlanNode& scratchNode(core::WorkflowParams& workflow, std::string_view tool, const Generators* generators) {
    for (core::PlanNode& node : workflow.scratch) {
        if (node.tool == tool) {
            return node;
        }
    }
    const core::StepType& type = generators != nullptr ? generators->type(tool) : core::stepType(tool);
    core::PlanNode node;
    node.id = "wizard-" + std::string(tool);
    node.tool = std::string(tool);
    node.step = 1;
    node.settings = type.normalise({}, nullptr, [](const std::string&) {});
    workflow.scratch.push_back(std::move(node));
    return workflow.scratch.back();
}

Plan singleStepPlan(const core::WorkflowParams& workflow, const core::PlanNode& node, PlanOptions options) {
    core::WorkflowParams solo;
    solo.project_name = workflow.project_name;
    solo.stamp = workflow.stamp;
    solo.use_stamp = workflow.use_stamp;
    solo.out_dir = workflow.out_dir;
    solo.step_dirs = workflow.step_dirs;
    solo.nodes = {node};
    options.stamp.reset();
    return Plan(std::move(solo), std::move(options));
}

std::pair<std::string, std::vector<std::string>> analysisInputs(const Plan& plan, std::string_view nodeId) {
    const ResolvedStep& step = plan.at(nodeId);
    if (!step.ctx) {
        return {};
    }
    const PortValue* top = step.ctx->value("topology");
    const PortValue* traj = step.ctx->value("trajectory");
    std::pair<std::string, std::vector<std::string>> out;
    if (top != nullptr && !top->paths.empty()) {
        out.first = plan.nodePath(top->path());
    }
    if (traj != nullptr) {
        for (const std::string& p : traj->paths) {
            out.second.push_back(plan.nodePath(p));
        }
    }
    return out;
}

namespace {

// _parse_value: JSON when the text is JSON, else the text.
Value parseValue(std::string_view raw) {
    try {
        return core::parseJson(raw, "--set");
    } catch (const core::ProjectError&) {
        return Value(std::string(raw));
    }
}

bool textKind(core::OptionKind kind) {
    return kind == core::OptionKind::Text || kind == core::OptionKind::Multiline || kind == core::OptionKind::File;
}

bool isDigits(std::string_view text) {
    const std::u32string codes = core::decodeUtf8(text);
    return !codes.empty() && std::all_of(codes.begin(), codes.end(), [](char32_t c) { return core::isPythonDigit(c); });
}

}  // namespace

void applyToolOverride(const core::StepType& type, Table& settings, std::string_view assignment) {
    const std::size_t eq = assignment.find('=');
    if (eq == std::string_view::npos) {
        throw std::invalid_argument("expected KEY=VALUE, got " + repr(std::string(assignment)));
    }
    const std::string key = core::pythonStrip(assignment.substr(0, eq));
    const std::string_view raw = assignment.substr(eq + 1);
    std::vector<std::string> parts;
    for (std::size_t start = 0;;) {
        const std::size_t dot = key.find('.', start);
        parts.push_back(key.substr(start, dot == std::string::npos ? std::string::npos : dot - start));
        if (dot == std::string::npos) {
            break;
        }
        start = dot + 1;
    }
    if (parts.size() == 1) {
        if (const core::Option* opt = type.flatOption(key)) {
            tableSet(settings, key, opt->coerce(textKind(opt->kind) ? Value(std::string(raw)) : parseValue(raw)));
            return;
        }
    }
    const core::Section* section = type.section(parts[0]);
    if (section != nullptr && section->repeat) {
        if (parts.size() == 1) {
            Value value = parseValue(raw);
            if (!value.isArray()) {
                throw std::invalid_argument(key + ": expected a JSON list of records");
            }
            const Table normalised = type.normalise(Table{{key, std::move(value)}}, nullptr, [](const std::string&) {});
            tableSet(settings, key, *tableFind(normalised, key));
            return;
        }
        if (parts.size() == 3 && isDigits(parts[1])) {
            Value* records = tableFind(settings, section->key);
            if (records == nullptr) {
                tableSet(settings, section->key, section->defaultRecords());
                records = tableFind(settings, section->key);
            }
            core::Array* list = records->get<core::Array>();
            const std::size_t count = list != nullptr ? list->size() : 0;
            const std::optional<std::int64_t> k = core::tryPythonInt(parts[1]);
            if (!k || *k < 0 || static_cast<std::size_t>(*k) >= count) {
                throw std::invalid_argument(key + ": there is no record " + (k ? std::to_string(*k) : parts[1]) + " (0-" +
                                            std::to_string(static_cast<std::int64_t>(count) - 1) + ")");
            }
            const core::Option* opt = section->option(parts[2]);
            if (opt == nullptr) {
                throw std::out_of_range(parts[2]);
            }
            Table* record = (*list)[static_cast<std::size_t>(*k)].get<Table>();
            if (record == nullptr) {
                throw std::invalid_argument(key + ": record " + std::to_string(*k) + " is not a table");
            }
            tableSet(*record, opt->key, opt->coerce(textKind(opt->kind) ? Value(std::string(raw)) : parseValue(raw)));
            return;
        }
    }
    throw std::invalid_argument(type.name + " has no setting " + repr(key) + " (see: mdbridge workflow tools " + type.name +
                                ")");
}

// ---- templates ---------------------------------------------------------------------------------

const std::vector<PlanTemplate>& planTemplates() {
    static const std::vector<PlanTemplate> templates{
        {"amber",
         "Amber RNA protocol: build → helix restraints → MD → analysis",
         {{"build", "amber-build", 0, 0, {}},
          {"restraints", "amber-restraints", 1, 1, {}},
          {"md", "amber-md", 2, 0, {}},
          {"analysis", "mdatk", 3, 0, {}}},
         {{"build", "topology", "restraints", "topology"},
          {"build", "topology", "md", "topology"},
          {"build", "coordinates", "md", "coordinates"},
          {"restraints", "restraints", "md", "restraints"},
          {"md", "topology", "analysis", "topology"},
          {"md", "trajectory", "analysis", "trajectory"}}},
        {"farfar2-amber",
         "Sequence to MD ensemble: FARFAR2 → models → Amber → analysis + VMD",
         {{"fold", "farfar2", 0, 0, {}},
          {"models", "farfar2-models", 1, 0, {}},
          {"build", "amber-build", 2, 0, {}},
          {"restraints", "amber-restraints", 3, 1, {}},
          {"md", "amber-md", 4, 0, {{"dry_traj", true}}},
          {"analysis", "mdatk", 5, 0, {}},
          {"vmd", "vmd", 5, 1, {}}},
         {{"fold", "silent", "models", "silent"},
          {"models", "best", "build", "structure"},
          {"build", "topology", "restraints", "topology"},
          {"fold", "secstruct", "restraints", "secstruct"},
          {"build", "topology", "md", "topology"},
          {"build", "coordinates", "md", "coordinates"},
          {"restraints", "restraints", "md", "restraints"},
          {"md", "topology", "analysis", "topology"},
          {"md", "trajectory", "analysis", "trajectory"},
          {"md", "dry_topology", "vmd", "topology"},
          {"md", "dry_trajectory", "vmd", "trajectory"}}},
        {"builder-amber",
         "Ideal A-form helix → Amber build → helix restraints → MD",
         {{"helix", "structure-builder", 0, 0, {{"mode", "helix"}}},
          {"build", "amber-build", 1, 0, {}},
          {"restraints", "amber-restraints", 2, 1, {}},
          {"md", "amber-md", 3, 0, {}}},
         {{"helix", "pdb", "build", "structure"},
          {"helix", "secstruct", "restraints", "secstruct"},
          {"build", "topology", "restraints", "topology"},
          {"build", "topology", "md", "topology"},
          {"build", "coordinates", "md", "coordinates"},
          {"restraints", "restraints", "md", "restraints"}}},
        {"cryoem-refine",
         "Model + map → restraint dictionaries → Phenix RSR → Coot RSR",
         {{"model", "input-file", 0, 0, {{"kind", "pdb"}}},
          {"map", "input-file", 0, 1, {{"kind", "map"}}},
          {"dicts", "restraint-dicts", 1, 1, {}},
          {"phenix", "phenix-rsr", 2, 0, {}},
          {"coot", "coot-rsr", 3, 0, {}}},
         {{"model", "file", "dicts", "structure"},
          {"model", "file", "phenix", "model"},
          {"map", "file", "phenix", "map"},
          {"dicts", "dictionaries", "phenix", "dictionaries"},
          {"phenix", "refined", "coot", "model"},
          {"map", "file", "coot", "map"},
          {"dicts", "dictionaries", "coot", "dictionaries"}}},
        {"amber-gromacs",
         "Amber topology → GROMACS MD",
         {{"build", "amber-build", 0, 0, {}}, {"gmx", "gromacs", 1, 0, {}}},
         {{"build", "topology", "gmx", "topology"}, {"build", "coordinates", "gmx", "coordinates"}}},
    };
    return templates;
}

std::vector<core::PlanNode> applyTemplate(core::WorkflowParams& workflow, std::string_view name, double x, double y,
                                          const Generators* registry) {
    const auto& all = planTemplates();
    const auto it = std::find_if(all.begin(), all.end(), [&](const PlanTemplate& t) { return t.name == name; });
    if (it == all.end()) {
        std::vector<std::string> names;
        for (const PlanTemplate& t : all) {
            names.push_back(t.name);
        }
        throw std::out_of_range("unknown template " + repr(std::string(name)) + " (known: " + join(names, ", ") + ")");
    }
    std::vector<std::pair<std::string, core::PlanNode>> made;
    for (const TemplateStep& s : it->steps) {
        if (core::findStepType(s.tool) == nullptr) {  // the templates use built-in step types only
            continue;
        }
        made.emplace_back(s.key, addNode(workflow, s.tool, x + s.column * kTemplateColumnDx, y + s.row * kTemplateRowDy,
                                         std::nullopt, {}, s.settings, registry));
    }
    auto madeNode = [&](const std::string& key) -> const core::PlanNode* {
        for (const auto& [k, n] : made) {
            if (k == key) {
                return &n;
            }
        }
        return nullptr;
    };
    for (const TemplateEdge& e : it->edges) {
        const core::PlanNode* src = madeNode(e.source);
        const core::PlanNode* dst = madeNode(e.target);
        if (src == nullptr || dst == nullptr) {
            continue;
        }
        try {
            connect(workflow, src->id, e.output, dst->id, e.input, registry);
        } catch (const std::out_of_range&) {
        } catch (const std::invalid_argument&) {
        }
    }
    std::vector<core::PlanNode> out;
    for (auto& [k, n] : made) {
        out.push_back(std::move(n));
    }
    return out;
}

// ---- graph edits -------------------------------------------------------------------------------

std::string newNodeId(const core::WorkflowParams& workflow) {
    std::set<std::string> used;
    for (const core::PlanNode& n : workflow.nodes) {
        used.insert(n.id);
    }
    std::size_t k = workflow.nodes.size() + 1;
    while (used.count("n" + std::to_string(k)) != 0) {
        ++k;
    }
    return "n" + std::to_string(k);
}

std::int64_t nextStep(const core::WorkflowParams& workflow, const Generators* generators) {
    std::int64_t best = 0;
    bool any = false;
    for (const core::PlanNode& n : workflow.nodes) {
        const core::StepType* type = generators != nullptr ? generators->findType(n.tool) : core::findStepType(n.tool);
        if (type != nullptr && type->generates) {
            best = any ? std::max(best, n.step) : n.step;
            any = true;
        }
    }
    return (any ? best : 0) + 1;
}

core::PlanNode addNode(core::WorkflowParams& workflow, std::string_view tool, double x, double y,
                       std::optional<std::int64_t> step, std::string title, const Table& settings,
                       const Generators* generators) {
    const core::StepType* type = generators != nullptr ? generators->findType(tool) : core::findStepType(tool);
    if (type == nullptr) {
        throw std::out_of_range("unknown step type " + repr(std::string(tool)));
    }
    core::PlanNode node;
    node.id = newNodeId(workflow);
    node.tool = std::string(tool);
    node.step = step ? *step : (type->generates ? nextStep(workflow, generators) : 0);
    node.title = std::move(title);
    node.x = x;
    node.y = y;
    node.settings = type->normalise(settings, nullptr, [](const std::string&) {});
    workflow.nodes.push_back(node);
    return node;
}

void removeNode(core::WorkflowParams& workflow, std::string_view nodeId) {
    std::erase_if(workflow.nodes, [&](const core::PlanNode& n) { return n.id == nodeId; });
    std::erase_if(workflow.edges, [&](const core::PlanEdge& e) { return e.source == nodeId || e.target == nodeId; });
}

namespace {

bool reaches(const core::WorkflowParams& workflow, const std::string& start, const std::string& goal) {
    std::vector<std::string> todo{start};
    std::set<std::string> seen;
    while (!todo.empty()) {
        const std::string cur = todo.back();
        todo.pop_back();
        if (cur == goal) {
            return true;
        }
        if (!seen.insert(cur).second) {
            continue;
        }
        for (const core::PlanEdge& e : workflow.edges) {
            if (e.source == cur) {
                todo.push_back(e.target);
            }
        }
    }
    return false;
}

const core::PlanNode* lastNode(const core::WorkflowParams& workflow, std::string_view id) {
    const core::PlanNode* found = nullptr;
    for (const core::PlanNode& n : workflow.nodes) {
        if (n.id == id) {
            found = &n;  // {n.id: n for n in nodes}: the last one of an id
        }
    }
    return found;
}

}  // namespace

core::PlanEdge connect(core::WorkflowParams& workflow, std::string_view source, std::string_view output,
                       std::string_view target, std::string_view input, const Generators* registry) {
    const core::PlanNode* src = lastNode(workflow, source);
    const core::PlanNode* dst = lastNode(workflow, target);
    if (src == nullptr || dst == nullptr) {
        throw std::out_of_range("unknown step");
    }
    if (source == target) {
        throw std::invalid_argument("a step cannot feed itself");
    }
    const Generators& gens = registry != nullptr ? *registry : generators();
    auto ports = [&](const core::PlanNode& node, bool inputs) {
        const core::StepType* type = gens.findType(node.tool);
        if (type == nullptr) {
            throw std::out_of_range(node.tool);
        }
        const Table s = type->normalise(node.settings, nullptr, [](const std::string&) {});
        if (const Generator* g = gens.find(node.tool)) {
            return inputs ? g->inputPorts(s) : g->outputPorts(s);
        }
        const Generator schemaOnly(node.tool);
        return inputs ? schemaOnly.inputPorts(s) : schemaOnly.outputPorts(s);
    };
    const std::vector<core::Port> outPorts = ports(*src, false);
    const std::vector<core::Port> inPorts = ports(*dst, true);
    const core::Port* outPort = findPortSpec(outPorts, output);
    const core::Port* inPort = findPortSpec(inPorts, input);
    if (outPort == nullptr || inPort == nullptr) {
        throw std::out_of_range("unknown port");
    }
    if (!accepts(*inPort, portKind(*outPort))) {
        std::vector<std::string> labels;
        for (const std::string& k : inPort->kinds) {
            labels.push_back(core::kindLabel(k));
        }
        throw std::invalid_argument(inPort->label + " accepts " + join(labels, ", ") + ", not " +
                                    core::kindLabel(portKind(*outPort)));
    }
    if (reaches(workflow, std::string(target), std::string(source))) {
        throw std::invalid_argument("this connection would create a loop");
    }
    const bool multiple = inPort->multiple;
    if (!multiple) {
        std::erase_if(workflow.edges, [&](const core::PlanEdge& e) { return e.target == target && e.input == input; });
    }
    core::PlanEdge edge;
    edge.source = std::string(source);
    edge.output = std::string(output);
    edge.target = std::string(target);
    edge.input = std::string(input);
    const bool present = std::any_of(workflow.edges.begin(), workflow.edges.end(), [&](const core::PlanEdge& e) {
        return e.source == edge.source && e.output == edge.output && e.target == edge.target && e.input == edge.input;
    });
    if (!present) {
        workflow.edges.push_back(edge);
    }
    return edge;
}

// ---- time stamps -------------------------------------------------------------------------------

namespace {

bool leapYear(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

int daysInMonth(int y, int m) {
    static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m == 2 && leapYear(y) ? 29 : kDays[m - 1];
}

// A stamp YYYYMMDD-HHMM as a local date-time, or nullopt.
std::optional<core::DateTime> parseStamp(std::string_view s) {
    if (s.size() != 13 || s[8] != '-') {
        return std::nullopt;
    }
    for (std::size_t k = 0; k < s.size(); ++k) {
        if (k != 8 && (s[k] < '0' || s[k] > '9')) {
            return std::nullopt;
        }
    }
    auto num = [&](std::size_t from, std::size_t len) {
        int v = 0;
        for (std::size_t k = from; k < from + len; ++k) {
            v = v * 10 + (s[k] - '0');
        }
        return v;
    };
    core::DateTime t;
    t.kind = core::DateTime::Kind::LocalDateTime;
    t.year = num(0, 4);
    t.month = num(4, 2);
    t.day = num(6, 2);
    t.hour = num(9, 2);
    t.minute = num(11, 2);
    if (t.year < 1 || t.month < 1 || t.month > 12 || t.day < 1 || t.day > daysInMonth(t.year, t.month) || t.hour > 23 ||
        t.minute > 59) {
        return std::nullopt;
    }
    return t;
}

core::DateTime nextMinute(core::DateTime t) {
    if (++t.minute < 60) {
        return t;
    }
    t.minute = 0;
    if (++t.hour < 24) {
        return t;
    }
    t.hour = 0;
    if (++t.day <= daysInMonth(t.year, t.month)) {
        return t;
    }
    t.day = 1;
    if (++t.month <= 12) {
        return t;
    }
    t.month = 1;
    ++t.year;
    return t;
}

}  // namespace

std::string newStampAfter(const core::DateTime& now, std::string_view current) {
    const std::string stamp = core::newStamp(now);
    if (current.empty()) {
        return stamp;
    }
    const std::optional<core::DateTime> cur = parseStamp(current);
    if (!cur) {
        return stamp;
    }
    if (stamp <= current) {
        return core::newStamp(nextMinute(*cur));
    }
    return stamp;
}

}  // namespace mdbridge::workflow
