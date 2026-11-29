// The plan engine (src/workflow/plan.cpp) against the cases of tests/parity/make_workflow_cases.py
// (tests/data/workflow; MDATK v0.0.4.1 with MDBridge's improvements, tests/data/README.md
// "workflow").
//
// Each step type with a bundled Lua generator (src/workflow/lua/steps, milestone 7 wave 2) runs through
// it, under two string-hash seeds; every other step type is a replay stub: a C++
// Generator registered like a step, which gives back what MDATK's generator gave in that case (its
// ports for the settings, its check issues, its output values, its files without the citation block,
// its box text and resources). Everything the engine adds is computed here and compared with MDATK's:
// the order, the labels, the inputs from connections and hand-picked files (with their kinds and the
// "file not found" warnings), every issue of the engine and its position among the generator's, the
// sources of the output values, the directories, the shared-name checks (WG-03), the citation block in the
// scripts, the files written with their modes, the skipped steps, the master script (WG-02), the
// summary and the stamp. Graph cases replay the planner's edits (add, connect, remove, templates,
// scratch records, single-step plans, analysis inputs).
//
// Cases that need a later package (the real generators or a core change of wave 2) are skipped with
// the reason (kPending); MDBRIDGE_RUN_PENDING=1 runs them too.

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <ostream>
#include <memory>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "../core/test_support.hpp"
#include "mdbridge/core/citations.hpp"
#include "mdbridge/core/naming.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/host.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace {

namespace fs = std::filesystem;
namespace wf = mdbridge::workflow;
namespace lua = mdbridge::workflow::lua;
namespace core = mdbridge::core;
using core::Array;
using core::Table;
using core::Value;
using mdbridge::test::readFile;
using mdbridge::test::TempDir;

const fs::path kWorkflowData = fs::path(MDBRIDGE_TEST_DATA) / "workflow";
const std::string kRootMark = "<ROOT>";

// Cases that cannot pass before a later package lands: name -> why.
const std::map<std::string, std::string>& pendingCases() {
    static const std::map<std::string, std::string> pending{};
    return pending;
}

bool runPending() {
    const char* v = std::getenv("MDBRIDGE_RUN_PENDING");
    return v != nullptr && std::string_view(v) == "1";
}

// ---- small helpers ---------------------------------------------------------------------------------

const std::string& str(const Value& v, std::string_view key) { return mdbridge::test::text(v, key); }

const Value& member(const Value& v, std::string_view key) {
    static const Value kNull;
    const Value* m = v.find(key);
    return m != nullptr ? *m : kNull;
}

const Array& arr(const Value& v) {
    static const Array kEmpty;
    const Array* a = v.get<Array>();
    return a != nullptr ? *a : kEmpty;
}

const Table& tbl(const Value& v) {
    static const Table kEmpty;
    const Table* t = v.get<Table>();
    return t != nullptr ? *t : kEmpty;
}

std::string asString(const Value& v) { return v.stringOr(); }

void replaceAll(std::string& text, const std::string& from, const std::string& to) {
    if (from.empty()) {
        return;
    }
    for (std::size_t pos = 0; (pos = text.find(from, pos)) != std::string::npos; pos += to.size()) {
        text.replace(pos, from.size(), to);
    }
}

// improvements_workflow.mask(): the version after the program's name and dates.
std::string mask(std::string text) {
    static const std::regex version(R"(\b(MDBridge|MDATK|mdatk|mdbridge) \d+\.\d+\.\d+(?:\.\d+)?(?:[-+][0-9A-Za-z.]+)?)");
    static const std::regex date(R"(\b20\d\d-\d\d-\d\d\b)");
    text = std::regex_replace(text, version, "$1 <VERSION>");
    return std::regex_replace(text, date, "<DATE>");
}

struct Rooting {
    std::string root;  // the plan directory of this run
    std::string unroot(std::string text) const {
        replaceAll(text, root, kRootMark);
        return mask(std::move(text));
    }
    std::string deroot(std::string text) const {
        replaceAll(text, kRootMark, root);
        return text;
    }
    Value derootValue(const Value& v) const {
        if (const std::string* s = v.get<std::string>()) {
            return Value(deroot(*s));
        }
        if (const Array* a = v.get<Array>()) {
            Array out;
            for (const Value& x : *a) {
                out.push_back(derootValue(x));
            }
            return Value(std::move(out));
        }
        if (const Table* t = v.get<Table>()) {
            Table out;
            for (const auto& [k, x] : *t) {
                out.emplace_back(k, derootValue(x));
            }
            return Value(std::move(out));
        }
        return v;
    }
    Value unrootValue(const Value& v) const {
        if (const std::string* s = v.get<std::string>()) {
            return Value(unroot(*s));
        }
        if (const Array* a = v.get<Array>()) {
            Array out;
            for (const Value& x : *a) {
                out.push_back(unrootValue(x));
            }
            return Value(std::move(out));
        }
        if (const Table* t = v.get<Table>()) {
            Table out;
            for (const auto& [k, x] : *t) {
                out.emplace_back(k, unrootValue(x));
            }
            return Value(std::move(out));
        }
        return v;
    }
};

// Values compared as their JSON text (readable in a failure; 1 and 1.0 differ, as they should).
std::string json(const Value& v) { return core::toJson(v, -1); }

Value strings(const std::vector<std::string>& items) {
    Array out;
    for (const std::string& s : items) {
        out.emplace_back(s);
    }
    return Value(std::move(out));
}

Value portValueToPlain(const wf::PortValue& pv) {
    return Value(Table{{"paths", strings(pv.paths)},
                       {"kind", pv.kind},
                       {"data", Value(pv.data)},
                       {"source", pv.source},
                       {"source_label", pv.sourceLabel}});
}

Value portValuesToPlain(const wf::PortValues& values, const Rooting& r) {
    Table out;
    for (const auto& [port, value] : values) {
        out.emplace_back(port, r.unrootValue(portValueToPlain(value)));
    }
    return Value(std::move(out));
}

std::vector<std::string> stringList(const Value& v) {
    std::vector<std::string> out;
    for (const Value& x : arr(v)) {
        out.push_back(asString(x));
    }
    return out;
}

bool boolOf(const Value& v) {
    const bool* b = v.get<bool>();
    return b != nullptr && *b;
}

std::vector<core::Port> portsFrom(const Value& list) {
    std::vector<core::Port> out;
    for (const Value& p : arr(list)) {
        const Array& f = arr(p);
        core::Port port;
        port.name = asString(f.at(0));
        port.label = asString(f.at(1));
        port.kinds = stringList(f.at(2));
        port.optional = boolOf(f.at(3));
        port.multiple = boolOf(f.at(4));
        port.tooltip = asString(f.at(5));
        out.push_back(std::move(port));
    }
    return out;
}

// ---- which recorded issues the engine makes -----------------------------------------------------------

bool engineIssue(const std::string& level, const std::string& message, const std::vector<std::string>& keys) {
    static const std::vector<std::regex> patterns = [] {
        std::vector<std::regex> p;
        for (const char* text : {
                 R"(^duplicate or empty step id )", R"(^ignoring a connection to a missing step )",
                 R"(^step number \S+ is used by )", R"(^unknown step type ')", R"( - using the default$)",
                 R"( no longer produces '.*'; that connection is ignored$)",
                 R"(^this step no longer has an input '.*'; that connection is ignored$)",
                 R"(^this step is part of a loop of connections$)", R"(^step numbers start at 1$)",
                 R"(^internal error while checking this step: )",
                 R"( would write into the same directory with the same names: give one of them another step number$)",
                 R"(^output '.*': .* is also written by .*; give one of them another file name$)"}) {
            p.emplace_back(text);
        }
        return p;
    }();
    static const std::vector<std::regex> inputPatterns = [] {
        std::vector<std::regex> p;
        for (const char* text : {R"(: .* does not produce this file with its current settings$)", R"( cannot take a )",
                                 R"( takes one file but \d+ steps feed it$)",
                                 R"(: the connected file is used; the hand-picked file is ignored$)",
                                 R"(: file not found \(yet\): )", R"(: connect a step that produces it or choose a file$)"}) {
            p.emplace_back(text);
        }
        return p;
    }();
    (void)level;
    for (const std::regex& p : patterns) {
        if (std::regex_search(message, p)) {
            return true;
        }
    }
    const bool inputKey = keys.size() == 1 && keys.front().rfind("input:", 0) == 0;
    if (inputKey) {
        for (const std::regex& p : inputPatterns) {
            if (std::regex_search(message, p)) {
                return true;
            }
        }
    }
    return false;
}

// ---- the replay stubs ----------------------------------------------------------------------------------

struct NodeReplay {
    std::vector<wf::Issue> issues;  // the generator's check issues
    wf::PortValues outputs;
    std::vector<wf::GeneratedFile> files;
};

struct SettingsReplay {
    std::vector<core::Port> inputs, outputs;
    std::string describe;
    std::vector<std::string> resources;
};

struct ReplayData {
    Rooting rooting;
    std::map<std::string, NodeReplay> nodes;                     // by node id
    std::map<std::string, SettingsReplay> bySettings;            // by tool + settings
    const std::map<std::string, SettingsReplay>* fallback = nullptr;  // the graph cases' table
    std::set<std::string> missing;                               // settings keys asked for but not recorded
};

std::string settingsKey(const std::string& tool, const Table& normalised, const Rooting& r) {
    return tool + "|" + r.unroot(core::pythonJsonCompact(Value(normalised)));
}

class ReplayGenerator : public wf::Generator {
public:
    ReplayGenerator(std::string name, std::shared_ptr<ReplayData> data) : Generator(std::move(name)), m_data(std::move(data)) {}

    std::vector<core::Port> inputPorts(const Table& s) const override {
        const SettingsReplay* r = lookup(s);
        return r != nullptr ? r->inputs : Generator::inputPorts(s);
    }
    std::vector<core::Port> outputPorts(const Table& s) const override {
        const SettingsReplay* r = lookup(s);
        return r != nullptr ? r->outputs : Generator::outputPorts(s);
    }
    std::vector<wf::Issue> check(const Table&, const wf::StepContext& ctx) const override {
        const NodeReplay* n = node(ctx);
        return n != nullptr ? n->issues : std::vector<wf::Issue>{};
    }
    wf::PortValues outputValues(const Table&, const wf::StepContext& ctx) const override {
        const NodeReplay* n = node(ctx);
        return n != nullptr ? n->outputs : wf::PortValues{};
    }
    std::vector<wf::GeneratedFile> generate(const Table&, const wf::StepContext& ctx) const override {
        const NodeReplay* n = node(ctx);
        return n != nullptr ? n->files : std::vector<wf::GeneratedFile>{};
    }
    std::string describe(const Table& s) const override {
        const SettingsReplay* r = lookup(s);
        return r != nullptr ? r->describe : Generator::describe(s);
    }
    std::vector<std::string> resources(const Table& s) const override {
        const SettingsReplay* r = lookup(s);
        return r != nullptr ? r->resources : std::vector<std::string>{};
    }

private:
    const SettingsReplay* lookup(const Table& s) const {
        const std::string key = settingsKey(name(), s, m_data->rooting);
        if (auto it = m_data->bySettings.find(key); it != m_data->bySettings.end()) {
            return &it->second;
        }
        if (m_data->fallback != nullptr) {
            if (auto it = m_data->fallback->find(key); it != m_data->fallback->end()) {
                return &it->second;
            }
        }
        m_data->missing.insert(key);
        return nullptr;
    }
    const NodeReplay* node(const wf::StepContext& ctx) const {
        auto it = m_data->nodes.find(ctx.nodeId);
        return it == m_data->nodes.end() ? nullptr : &it->second;
    }

    std::shared_ptr<ReplayData> m_data;
};

// The bundled Lua generators (src/workflow/lua/steps, milestone 7 wave 2), loaded once per string-hash
// seed: a step type that has one runs through it, the others through their replay stubs.
const std::vector<std::shared_ptr<lua::LuaStep>>& bundledSteps(unsigned int seed) {
    static std::map<unsigned int, std::vector<std::shared_ptr<lua::LuaStep>>> loaded;
    auto it = loaded.find(seed);
    if (it == loaded.end()) {
        lua::LoadOptions options;
        options.origin = lua::StepOrigin::BuiltIn;
        options.state.hashSeed = seed;
        std::vector<std::shared_ptr<lua::LuaStep>> steps;
        for (const lua::BundledFile& file : lua::bundledFiles()) {
            for (std::shared_ptr<lua::LuaStep>& step : lua::loadStepFile(std::string(file.name), file.text, options)) {
                steps.push_back(std::move(step));
            }
        }
        it = loaded.emplace(seed, std::move(steps)).first;
    }
    return it->second;
}

// Whether `stepType` has a bundled Lua generator (milestone 7 W2-B: its ports, box text and resources
// are compared too)
bool isBundled(std::string_view stepType) {
    const auto& steps = bundledSteps(lua::kDefaultHashSeed);
    return std::any_of(steps.begin(), steps.end(), [&](const auto& s) { return s->name() == stepType; });
}

// The hash seed of the current run of a case (each case runs under two, plan risk 1).
unsigned int& currentSeed() {
    static unsigned int seed = lua::kDefaultHashSeed;
    return seed;
}

wf::Generators replayRegistry(const std::shared_ptr<ReplayData>& data) {
    wf::Generators registry;
    const auto& real = bundledSteps(currentSeed());
    for (const core::StepType& type : core::stepTypes()) {
        const auto found = std::find_if(real.begin(), real.end(), [&](const auto& step) { return step->name() == type.name; });
        if (found != real.end()) {
            registry.add(*found);
        } else {
            registry.add(std::make_shared<ReplayGenerator>(type.name, data));
        }
    }
    return registry;
}

// ---- reading the cases ---------------------------------------------------------------------------------


const std::string& textById(const std::string& id) {
    static std::map<std::string, std::string> cache;
    auto it = cache.find(id);
    if (it == cache.end()) {
        it = cache.emplace(id, readFile(kWorkflowData / "texts" / (id + ".txt"))).first;
    }
    return it->second;
}

const std::vector<std::string>& groupNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> out;
        for (const auto& entry : fs::directory_iterator(kWorkflowData / "cases")) {
            if (entry.path().extension() == ".json") {
                out.push_back(entry.path().stem().string());
            }
        }
        std::sort(out.begin(), out.end());
        return out;
    }();
    return names;
}

const Value& groupCases(const std::string& group) {
    static std::map<std::string, Value> loaded;
    auto it = loaded.find(group);
    if (it == loaded.end()) {
        it = loaded.emplace(group, mdbridge::test::readJson(kWorkflowData / "cases" / (group + ".json"))).first;
    }
    return member(it->second, "cases");
}

const Value* findCase(const std::string& group, const std::string& name) {
    for (const Value& c : arr(groupCases(group))) {
        if (str(c, "name") == name) {
            return &c;
        }
    }
    return nullptr;
}

core::WorkflowParams workflowFrom(const Value& w, const Rooting& r) {
    core::WorkflowParams out;
    out.project_name = str(w, "project_name");
    out.stamp = str(w, "stamp");
    out.use_stamp = boolOf(member(w, "use_stamp"));
    out.step_dirs = boolOf(member(w, "step_dirs"));
    for (const Value& n : arr(member(w, "nodes"))) {
        core::PlanNode node;
        node.id = str(n, "id");
        node.tool = str(n, "tool");
        const Value& step = member(n, "step");
        node.step = step.get<std::int64_t>() != nullptr ? *step.get<std::int64_t>() : 0;
        node.title = str(n, "title");
        const Value& x = member(n, "x");
        const Value& y = member(n, "y");
        node.x = x.get<double>() != nullptr ? *x.get<double>() : 0.0;
        node.y = y.get<double>() != nullptr ? *y.get<double>() : 0.0;
        node.settings = tbl(r.derootValue(member(n, "settings")));
        node.files = tbl(r.derootValue(member(n, "files")));
        out.nodes.push_back(std::move(node));
    }
    for (const Value& e : arr(member(w, "edges"))) {
        const Array& f = arr(e);
        core::PlanEdge edge;
        edge.source = asString(f.at(0));
        edge.output = asString(f.at(1));
        edge.target = asString(f.at(2));
        edge.input = asString(f.at(3));
        out.edges.push_back(std::move(edge));
    }
    return out;
}

std::vector<core::ResidueGroup> groupsFrom(const Value& list) {
    std::vector<core::ResidueGroup> out;
    for (const Value& g : arr(list)) {
        core::ResidueGroup group;
        group.name = str(g, "name");
        group.residues = str(g, "residues");
        group.selection = str(g, "selection");
        group.color = str(g, "color");
        out.push_back(std::move(group));
    }
    return out;
}

wf::PortValues portValuesFrom(const Value& plain, const Rooting& r) {
    wf::PortValues out;
    for (const auto& [port, v] : tbl(plain)) {
        wf::PortValue pv;
        for (const std::string& p : stringList(member(v, "paths"))) {
            pv.paths.push_back(r.deroot(p));
        }
        pv.kind = str(v, "kind");
        pv.data = tbl(r.derootValue(member(v, "data")));
        out.emplace_back(port, std::move(pv));
    }
    return out;
}

// The recorded text of a generated file as the generator gave it: the final newline the writer
// added taken off, the citation block the plan inserted taken out (a script whose block is not where
// the plan puts it fails the test).
std::string generatorText(const Value& file, const std::vector<std::string>& resources, const Rooting& r,
                          std::string& problem) {
    std::string text = r.deroot(textById(str(file, "text")));
    if (boolOf(member(file, "eol_added")) && !text.empty() && text.back() == '\n') {
        text.pop_back();
    }
    const std::string role = str(file, "role");
    if ((role != "run" && role != "run-separate") || text.rfind("#!", 0) != 0) {
        return text;
    }
    const std::vector<std::string> unique = core::citations::unique(resources);
    const std::vector<std::string> cite = core::citations::commentLines(unique);
    if (cite.empty()) {
        return text;
    }
    std::vector<std::string> lines;
    for (std::size_t start = 0;;) {
        const std::size_t end = text.find('\n', start);
        lines.push_back(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    std::size_t k = 1;
    while (k < lines.size() && lines[k].rfind("#", 0) == 0) {
        ++k;
    }
    if (k < 1 + cite.size() || !std::equal(cite.begin(), cite.end(), lines.begin() + static_cast<std::ptrdiff_t>(k - cite.size()))) {
        problem = str(file, "name") + ": the citation block is not at the end of the header comments";
        return text;
    }
    lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(k - cite.size()), lines.begin() + static_cast<std::ptrdiff_t>(k));
    std::string out;
    for (std::size_t j = 0; j < lines.size(); ++j) {
        if (j) {
            out += '\n';
        }
        out += lines[j];
    }
    return out;
}

// The replay of one case's steps (node data and the per-settings table).
void addReplay(ReplayData& data, const Value& workflow, const Value& result, std::vector<std::string>& problems) {
    const Rooting& r = data.rooting;
    std::map<std::string, Table> normalised;  // node id -> settings as the plan normalises them
    for (const Value& n : arr(member(workflow, "nodes"))) {
        const std::string id = str(n, "id");
        if (normalised.count(id) != 0) {
            continue;
        }
        if (const core::StepType* type = core::findStepType(str(n, "tool"))) {
            normalised[id] = type->normalise(tbl(r.derootValue(member(n, "settings"))), nullptr, [](const std::string&) {});
        }
    }
    std::map<std::string, std::vector<wf::Issue>> issues;
    for (const Value& i : arr(member(result, "issues"))) {
        const Array& f = arr(i);
        const std::string nid = asString(f.at(0));
        const std::string level = asString(f.at(1));
        const std::string message = r.deroot(asString(f.at(2)));
        const std::vector<std::string> keys = stringList(f.at(3));
        if (nid.empty() || engineIssue(level, message, keys)) {
            continue;
        }
        issues[nid].push_back(wf::Issue{level, message, keys});
    }
    for (const auto& [nid, rec] : tbl(member(result, "steps"))) {
        const Value* tool = nullptr;
        for (const Value& n : arr(member(workflow, "nodes"))) {
            if (str(n, "id") == nid) {
                tool = n.find("tool");
                break;
            }
        }
        NodeReplay node;
        node.issues = issues[nid];
        node.outputs = portValuesFrom(member(rec, "outputs"), r);
        const std::vector<std::string> resources = stringList(member(rec, "resources"));
        for (const Value& f : arr(member(rec, "files"))) {
            std::string problem;
            wf::GeneratedFile file;
            file.name = str(f, "name");
            file.role = str(f, "role");
            file.description = r.deroot(str(f, "description"));
            file.content = generatorText(f, resources, r, problem);
            if (!problem.empty()) {
                problems.push_back(nid + "/" + problem);
            }
            node.files.push_back(std::move(file));
        }
        data.nodes[nid] = std::move(node);
        if (tool != nullptr && rec.find("ports") != nullptr && normalised.count(nid) != 0) {
            SettingsReplay s;
            s.inputs = portsFrom(member(member(rec, "ports"), "inputs"));
            s.outputs = portsFrom(member(member(rec, "ports"), "outputs"));
            s.describe = r.deroot(str(rec, "describe"));
            s.resources = resources;
            data.bySettings[settingsKey(tool->stringOr(), normalised[nid], r)] = std::move(s);
        }
    }
}

// ---- comparing ----------------------------------------------------------------------------------------

#ifndef _WIN32
std::string octalMode(const fs::path& p) {
    const auto perms = static_cast<unsigned>(fs::status(p).permissions()) & 0777u;
    char buf[8];
    std::snprintf(buf, sizeof buf, "%o", perms);
    return buf;
}
#endif

Value issuesPlain(const wf::Plan& plan, const Rooting& r) {
    Array out;
    for (const auto& [nid, i] : plan.allIssues()) {
        if (i.message.find(wf::kWindowsPathWarning) != std::string::npos) continue;  // WG-17's Windows-only warning: MDATK's cases were recorded on Linux
        out.emplace_back(Array{Value(nid), Value(i.level), Value(r.unroot(i.message)), strings(i.keys)});
    }
    return Value(std::move(out));
}

Value portsPlain(const std::vector<core::Port>& ports) {
    Array out;
    for (const core::Port& p : ports) {
        out.emplace_back(Array{Value(p.name), Value(p.label), strings(p.kinds), Value(p.optional), Value(p.multiple),
                               Value(p.tooltip)});
    }
    return Value(std::move(out));
}

void runPlanCase(const Value& c) {
    TempDir tmp;
    const fs::path root = tmp.path() / "plan";
    fs::create_directories(root);
    const Rooting r{core::pathToUtf8(root)};
    for (const auto& [dest, source] : tbl(member(c, "fixtures"))) {
        const fs::path target = root / core::pathFromUtf8(dest);
        fs::create_directories(target.parent_path());
        fs::copy_file(fs::path(MDBRIDGE_TEST_DATA) / core::pathFromUtf8(asString(source)), target);
    }
    const Value& result = member(c, "result");
    auto data = std::make_shared<ReplayData>();
    data->rooting = r;
    std::vector<std::string> problems;
    addReplay(*data, member(c, "workflow"), result, problems);
    for (const std::string& p : problems) {
        ADD_FAILURE() << p;
    }
    const wf::Generators registry = replayRegistry(data);
    wf::PlanOptions options;
    options.root = r.root;
    options.groups = groupsFrom(member(c, "groups"));
    options.generators = &registry;
    wf::Plan plan(workflowFrom(member(c, "workflow"), r), options);

    EXPECT_EQ(json(issuesPlain(plan, r)), json(member(result, "issues")));
    EXPECT_EQ(plan.order(), stringList(member(result, "order")));
    for (const auto& [nid, rec] : tbl(member(result, "steps"))) {
        SCOPED_TRACE("step " + nid);
        const wf::ResolvedStep* step = plan.step(nid);
        ASSERT_NE(step, nullptr);
        EXPECT_EQ(step->label, str(rec, "label"));
        EXPECT_EQ(step->ok(), boolOf(member(rec, "ok")));
        if (rec.find("folder") != nullptr) {
            ASSERT_TRUE(step->ctx.has_value());
            EXPECT_EQ(step->ctx->folder, str(rec, "folder"));
            EXPECT_EQ(json(portValuesToPlain(step->ctx->inputs, r)), json(member(rec, "inputs")));
        } else {
            EXPECT_FALSE(step->ctx.has_value());
        }
        if (rec.find("outputs") != nullptr) {
            EXPECT_EQ(json(portValuesToPlain(step->outputs, r)), json(member(rec, "outputs")));
        }
        // a bundled generator's ports, box text and resources (the stubs give back the recorded ones)
        if (step->generator != nullptr && isBundled(step->node.tool)) {
            if (const Value* ports = rec.find("ports")) {
                EXPECT_EQ(json(portsPlain(step->inputPorts)), json(member(*ports, "inputs")));
                EXPECT_EQ(json(portsPlain(step->outputPorts)), json(member(*ports, "outputs")));
            }
            if (rec.find("describe") != nullptr) {
                EXPECT_EQ(r.unroot(step->generator->describe(step->settings)), str(rec, "describe"));
            }
            if (rec.find("resources") != nullptr) {
                EXPECT_EQ(json(strings(step->generator->resources(step->settings))), json(member(rec, "resources")));
            }
        }
    }

    const wf::WriteReport report = plan.write();
    for (const auto& [nid, rec] : tbl(member(result, "steps"))) {
        if (rec.find("files") == nullptr || boolOf(member(rec, "forced"))) {
            continue;
        }
        SCOPED_TRACE("files of step " + nid);
        const wf::ResolvedStep& step = plan.at(nid);
        const Array& want = arr(member(rec, "files"));
        ASSERT_EQ(step.files.size(), want.size());
        for (std::size_t k = 0; k < want.size(); ++k) {
            const wf::GeneratedFile& f = step.files[k];
            EXPECT_EQ(f.name, str(want[k], "name"));
            EXPECT_EQ(f.role, str(want[k], "role"));
            EXPECT_EQ(r.unroot(f.description), str(want[k], "description"));
            const std::string content = f.content.empty() || f.content.back() != '\n' ? f.content + "\n" : f.content;
            EXPECT_EQ(r.unroot(content), textById(str(want[k], "text"))) << f.name;
        }
    }
    const Value& write = member(result, "write");
    std::vector<std::string> writtenRel;
    for (const std::string& path : report.written) {
        ASSERT_EQ(path.rfind(r.root + "/", 0), 0u) << path;
        writtenRel.push_back(path.substr(r.root.size() + 1));
    }
    std::vector<std::string> wantRel;
    for (const auto& [rel, info] : tbl(member(write, "written"))) {
        wantRel.push_back(rel);
    }
    EXPECT_EQ(writtenRel, wantRel);
    for (const auto& [rel, info] : tbl(member(write, "written"))) {
        const fs::path p = root / core::pathFromUtf8(rel);
        if (!fs::exists(p)) {
            ADD_FAILURE() << rel << " was not written";
            continue;
        }
        EXPECT_EQ(r.unroot(readFile(p)), textById(str(info, "text"))) << rel;
#ifndef _WIN32
        EXPECT_EQ(octalMode(p), str(info, "mode")) << rel;
#endif
    }
#ifndef _WIN32
    // every written script passes `bash -n` (MDATK's test_all_generated_scripts_pass_bash_syntax_check)
    static const bool haveBash = std::system("bash -c true > /dev/null 2>&1") == 0;
    if (haveBash) {
        for (const std::string& path : report.written) {
            if (path.size() > 3 && path.compare(path.size() - 3, 3, ".sh") == 0) {
                const std::string command = "bash -n '" + path + "' > /dev/null 2>&1";
                EXPECT_EQ(std::system(command.c_str()), 0) << "bash -n " << path;
            }
        }
    }
#endif
    Table skipped;
    for (const auto& [nid, why] : report.skipped) {
        skipped.emplace_back(nid, r.unroot(why));
    }
    EXPECT_EQ(json(Value(skipped)), json(member(write, "skipped")));
    auto relOf = [&](const std::string& p) { return p.empty() ? std::string() : p.substr(r.root.size() + 1); };
    EXPECT_EQ(relOf(report.master), str(write, "master"));
    EXPECT_EQ(relOf(report.summary), str(write, "summary"));
    EXPECT_EQ(plan.workflow().stamp, str(write, "stamp"));
    // no temporary files are left (WG-14)
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        EXPECT_NE(entry.path().extension(), ".tmp") << entry.path();
    }
}

// ---- graph cases ----------------------------------------------------------------------------------------

// The per-settings replay of every step type with its defaults and of the templates' settings.
const std::map<std::string, SettingsReplay>& graphTable() {
    static const std::map<std::string, SettingsReplay> table = [] {
        ReplayData data;
        data.rooting = Rooting{"/golden/plan"};
        std::vector<std::string> problems;
        for (const std::string& group : groupNames()) {
            for (const Value& c : arr(groupCases(group))) {
                const std::string name = str(c, "name");
                const bool defaults = name.size() > 8 && name.compare(name.size() - 8, 8, ":default") == 0;
                if (group == "graph" || (group != "templates" && !defaults)) {
                    continue;
                }
                ReplayData one;
                one.rooting = data.rooting;
                addReplay(one, member(c, "workflow"), member(c, "result"), problems);
                for (auto& [k, v] : one.bySettings) {
                    data.bySettings.emplace(k, std::move(v));
                }
            }
        }
        return data.bySettings;
    }();
    return table;
}

std::string pythonKeyErrorText(const std::string& message) {
    std::string text = core::pythonStringRepr(message);  // str(KeyError(m)) is repr(m)
    while (!text.empty() && text.front() == '\'') {
        text.erase(text.begin());
    }
    while (!text.empty() && text.back() == '\'') {
        text.pop_back();
    }
    return text;
}

Value nodeRow(const core::PlanNode& n) {
    return Value(Array{Value(n.id), Value(n.tool), Value(n.step), Value(n.x), Value(n.y)});
}

void runGraphCase(const Value& c) {
    core::WorkflowParams w;
    w.project_name = "golden";
    w.stamp = "20261015-1432";
    const std::string root = "/golden/plan";
    auto data = std::make_shared<ReplayData>();
    data->rooting = Rooting{root};
    data->fallback = &graphTable();
    // analysis_inputs resolves the amber template's plan: the steps' outputs of template:amber
    if (const Value* t = findCase("templates", "template:amber")) {
        std::vector<std::string> problems;
        addReplay(*data, member(*t, "workflow"), member(*t, "result"), problems);
        data->bySettings.clear();
    }
    const wf::Generators registry = replayRegistry(data);
    const Array& ops = arr(member(c, "ops"));
    const Array& want = arr(member(member(c, "result"), "ops"));
    ASSERT_EQ(ops.size(), want.size());
    for (std::size_t k = 0; k < ops.size(); ++k) {
        const Array& op = arr(ops[k]);
        const std::string name = asString(op.at(0));
        SCOPED_TRACE("op " + std::to_string(k) + " " + name);
        auto num = [&](std::size_t i) {
            const Value& v = op.at(i);
            if (const std::int64_t* n = v.get<std::int64_t>()) {
                return static_cast<double>(*n);
            }
            return *v.get<double>();
        };
        Value got;
        try {
            if (name == "add_node") {
                const core::PlanNode n = wf::addNode(w, asString(op.at(1)), num(2), num(3));
                got = Value(Table{{"id", n.id}, {"step", n.step}});
            } else if (name == "connect") {
                const core::PlanEdge e = wf::connect(w, asString(op.at(1)), asString(op.at(2)), asString(op.at(3)),
                                                     asString(op.at(4)), &registry);
                got = Value(Table{{"edge", strings({e.source, e.output, e.target, e.input})}});
            } else if (name == "remove_node") {
                wf::removeNode(w, asString(op.at(1)));
                got = Value(Table{});
            } else if (name == "next_step") {
                got = Value(Table{{"next_step", wf::nextStep(w)}});
            } else if (name == "new_node_id") {
                got = Value(Table{{"new_node_id", wf::newNodeId(w)}});
            } else if (name == "apply_template") {
                Array added;
                for (const core::PlanNode& n : wf::applyTemplate(w, asString(op.at(1)), num(2), num(3), &registry)) {
                    added.push_back(nodeRow(n));
                }
                got = Value(Table{{"added", Value(std::move(added))}});
            } else if (name == "scratch_node") {
                const core::PlanNode& n = wf::scratchNode(w, asString(op.at(1)));
                std::vector<std::string> ids;
                for (const core::PlanNode& s : w.scratch) {
                    ids.push_back(s.id);
                }
                got = Value(Table{{"id", n.id}, {"step", n.step}, {"scratch", strings(ids)}});
            } else if (name == "single_step_plan") {
                const std::string id = asString(op.at(1));
                const auto it = std::find_if(w.scratch.begin(), w.scratch.end(), [&](const core::PlanNode& s) { return s.id == id; });
                ASSERT_NE(it, w.scratch.end());
                // the generator's issues of this one-step plan: those of the expected result the engine does not make
                NodeReplay node;
                for (const Value& i : arr(member(want[k], "issues"))) {
                    const std::string level = asString(arr(i).at(0));
                    const std::string message = asString(arr(i).at(1));
                    if (!engineIssue(level, message, {}) && message.find(": connect a step that produces it") == std::string::npos) {
                        node.issues.push_back(wf::Issue{level, message, {}});
                    }
                }
                data->nodes[id] = node;
                wf::PlanOptions options;
                options.root = root;
                options.generators = &registry;
                wf::Plan p = wf::singleStepPlan(w, *it, options);
                std::vector<std::string> labels;
                for (const std::string& n : p.order()) {
                    labels.push_back(p.at(n).label);
                }
                Array issues;
                for (const auto& [nid, i] : p.allIssues()) {
                    if (i.message.find(wf::kWindowsPathWarning) != std::string::npos) continue;  // WG-17's Windows-only warning: MDATK's cases were recorded on Linux
                    issues.emplace_back(Array{Value(i.level), Value(i.message)});
                }
                got = Value(Table{{"order", strings(p.order())}, {"labels", strings(labels)}, {"issues", Value(std::move(issues))}});
            } else if (name == "analysis_inputs") {
                wf::PlanOptions options;
                options.root = root;
                options.generators = &registry;
                wf::Plan p(w, options);
                const auto [top, traj] = wf::analysisInputs(p, asString(op.at(1)));
                got = Value(Table{{"topology", top}, {"trajectories", strings(traj)}});
            } else {
                FAIL() << "unknown op " << name;
            }
        } catch (const std::out_of_range& e) {
            got = Value(Table{{"error", "KeyError"}, {"message", pythonKeyErrorText(e.what())}});
        } catch (const std::invalid_argument& e) {
            got = Value(Table{{"error", "ValueError"}, {"message", std::string(e.what())}});
        }
        EXPECT_EQ(json(got), json(want[k]));
    }
    Array nodes;
    for (const core::PlanNode& n : w.nodes) {
        nodes.push_back(nodeRow(n));
    }
    Array edges;
    for (const core::PlanEdge& e : w.edges) {
        edges.push_back(strings({e.source, e.output, e.target, e.input}));
    }
    const Value final(Table{{"nodes", Value(std::move(nodes))}, {"edges", Value(std::move(edges))}});
    EXPECT_EQ(json(final), json(member(member(c, "result"), "final")));
}

// ---- the parameterised test -------------------------------------------------------------------------------

struct CaseId {
    std::string group;
    std::string name;
};

// Not on Windows: the cases hold POSIX paths (hand-picked /golden/... files are not absolute there);
// plans written on Windows are checked on Linux (docs/specs/m7-plan.md risk 9).
std::vector<CaseId> allCases() {
    std::vector<CaseId> out;
#ifndef _WIN32
    for (const std::string& group : groupNames()) {
        for (const Value& c : arr(groupCases(group))) {
            out.push_back({group, str(c, "name")});
        }
    }
#endif
    return out;
}

std::string testName(const testing::TestParamInfo<CaseId>& info) {
    std::string out;
    for (const char ch : info.param.name) {
        out += (std::isalnum(static_cast<unsigned char>(ch)) != 0) ? ch : '_';
    }
    return out + "_" + std::to_string(info.index);
}

void PrintTo(const CaseId& id, std::ostream* os) { *os << id.group << " / " << id.name; }

class WorkflowCases : public testing::TestWithParam<CaseId> {};

TEST_P(WorkflowCases, MatchesMdatk) {
    const CaseId& id = GetParam();
    if (auto it = pendingCases().find(id.name); it != pendingCases().end() && !runPending()) {
        GTEST_SKIP() << "pending: " << it->second;
    }
    const Value* c = findCase(id.group, id.name);
    ASSERT_NE(c, nullptr);
    // twice, under two string-hash seeds of the generators' Lua states: the same bytes (plan risk 1)
    for (const unsigned int seed : {lua::kDefaultHashSeed, 0x9e3779b9u}) {
        SCOPED_TRACE("Lua hash seed " + std::to_string(seed));
        currentSeed() = seed;
        mdbridge::test::FakeClock clock(mdbridge::test::localDateTime(2026, 10, 15, 14, 32, 0));
        if (id.group == "graph") {
            runGraphCase(*c);
        } else {
            runPlanCase(*c);
        }
    }
    currentSeed() = lua::kDefaultHashSeed;
}

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(WorkflowCases);
INSTANTIATE_TEST_SUITE_P(Workflow, WorkflowCases, testing::ValuesIn(allCases()), testName);

}  // namespace
