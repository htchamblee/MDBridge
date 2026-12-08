// Step types written in Lua (step.hpp).

#include "mdbridge/workflow/lua/step.hpp"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <set>
#include <string>
#include <utility>

#include <lauxlib.h>
#include <lua.h>

#include "host_internal.hpp"
#include "mdbridge/core/hash.hpp"
#include "mdbridge/core/naming.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/workflow/lua/convert.hpp"

namespace mdbridge::workflow::lua {

namespace {

using core::Array;
using core::Table;
using core::Value;

struct EmbeddedText {
    std::string_view name;
    std::string_view text;
};

#include "bundled_steps.inc"

// The fields of a step table that make up a schema (a built-in step takes them from core).
constexpr std::string_view kSchemaFields[] = {"label",  "category",      "tag",    "description", "generates",
                                              "inputs", "outputs",       "sections", "path_settings"};
constexpr std::string_view kFunctions[] = {"check",    "output_values", "generate",   "describe",
                                           "resources", "input_ports",  "output_ports"};

std::string repr(std::string_view text) {
    return core::pythonRepr(Value(std::string(text)));
}

[[noreturn]] void bad(const std::string& file, const std::string& message) {
    throw StepFileError(file + ": " + message);
}

// --- the schema of a user step, from its Lua table ---------------------------------------------------

struct Reader {
    const std::string& file;
    std::string where;  // "step 'x'", "option 'n' of step 'x'" ...

    [[noreturn]] void fail(const std::string& message) const { bad(file, where + ": " + message); }

    const Value* field(const Value& table, std::string_view key) const {
        const Value* value = table.find(key);
        return value != nullptr && !value->isNull() ? value : nullptr;
    }
    // A text the program shows (a label, a tooltip ...): made safe to show (LUA-14).
    std::string text(const Value& table, std::string_view key, std::string_view fallback = {}) const {
        const Value* value = field(table, key);
        if (value == nullptr) {
            return std::string(fallback);
        }
        if (!value->isString()) {
            fail("'" + std::string(key) + "' is not a string");
        }
        return displayText(*value->get<std::string>());
    }
    // A name (a key, a port's name): refused with control characters (LUA-14).
    std::string required(const Value& table, std::string_view key) const {
        if (field(table, key) == nullptr) {
            fail("'" + std::string(key) + "' is missing");
        }
        const Value* value = field(table, key);
        if (!value->isString()) {
            fail("'" + std::string(key) + "' is not a string");
        }
        const std::string& name = *value->get<std::string>();
        if (displayText(name, name.size() + 16) != name) {
            fail("'" + std::string(key) + "' " + repr(displayText(name, 80)) + " holds control characters");
        }
        return name;
    }
    bool flag(const Value& table, std::string_view key, bool fallback) const {
        const Value* value = field(table, key);
        if (value == nullptr) {
            return fallback;
        }
        if (value->get<bool>() == nullptr) {
            fail("'" + std::string(key) + "' is not true or false");
        }
        return *value->get<bool>();
    }
    std::optional<double> number(const Value& table, std::string_view key) const {
        const Value* value = field(table, key);
        if (value == nullptr) {
            return std::nullopt;
        }
        if (const std::int64_t* n = value->get<std::int64_t>()) {
            return static_cast<double>(*n);
        }
        if (const double* x = value->get<double>()) {
            return *x;
        }
        fail("'" + std::string(key) + "' is not a number");
    }
    const Array& list(const Value& table, std::string_view key) const {
        static const Array empty;
        const Value* value = field(table, key);
        if (value == nullptr || (value->isTable() && value->size() == 0)) {
            return empty;
        }
        if (!value->isArray()) {
            fail("'" + std::string(key) + "' is not a list");
        }
        return *value->get<Array>();
    }
    std::vector<std::string> strings(const Value& table, std::string_view key) const {
        std::vector<std::string> out;
        for (const Value& item : list(table, key)) {
            if (!item.isString()) {
                fail("'" + std::string(key) + "' holds something other than strings");
            }
            out.push_back(*item.get<std::string>());
        }
        return out;
    }
    core::Requirements requirements(const Value& table) const {
        core::Requirements out;
        const Value* value = field(table, "requires");
        if (value == nullptr || (value->isArray() && value->size() == 0)) {
            return out;
        }
        if (!value->isTable()) {
            fail("'requires' is not a table of settings");
        }
        for (const auto& [key, wanted] : *value->get<Table>()) {
            if (key == core::kAnyRequirement) {  // mdb.ANY: a non-empty list of tables of settings
                const Array* alternatives = wanted.get<Array>();
                const bool ok = alternatives != nullptr && !alternatives->empty() &&
                                std::all_of(alternatives->begin(), alternatives->end(), [](const Value& alt) {
                                    return alt.isTable() || (alt.isArray() && alt.size() == 0);
                                });
                if (!ok) {
                    fail("'requires' [mdb.ANY] is not a list of alternatives (tables of settings)");
                }
                Array checked;
                for (const Value& alt : *alternatives) {
                    checked.push_back(alt.isTable() ? alt : Value(Table{}));
                }
                out.emplace_back(key, Value(std::move(checked)));
                continue;
            }
            out.emplace_back(key, wanted);
        }
        return out;
    }
};

core::Option readOption(const std::string& file, const std::string& step, const Value& value) {
    Reader r{file, "an option of step " + repr(step)};
    if (!value.isTable()) {
        r.fail("expected a table");
    }
    core::Option option;
    option.key = r.required(value, "key");
    r.where = "option " + repr(option.key) + " of step " + repr(step);
    option.label = r.text(value, "label", option.key);
    const std::string kind = r.text(value, "kind", "text");
    bool known = false;
    for (const core::OptionKind candidate : {core::OptionKind::Bool, core::OptionKind::Choice, core::OptionKind::Radio,
                                             core::OptionKind::Int, core::OptionKind::Float, core::OptionKind::Text,
                                             core::OptionKind::Multiline, core::OptionKind::File}) {
        if (core::optionKindName(candidate) == kind) {
            option.kind = candidate;
            known = true;
        }
    }
    if (!known) {
        r.fail("unknown kind " + repr(kind));  // schema.py: "option x: unknown kind 'y'"
    }
    if (const Value* fallback = value.find("default")) {
        option.defaultValue = *fallback;
    }
    option.tooltip = r.text(value, "tooltip");
    for (const Value& choice : r.list(value, "choices")) {
        if (choice.isString()) {
            option.choices.push_back({*choice.get<std::string>(), *choice.get<std::string>()});
        } else if (const Array* pair = choice.get<Array>(); pair != nullptr && pair->size() == 2 &&
                                                            (*pair)[0].isString() && (*pair)[1].isString()) {
            option.choices.push_back({*(*pair)[0].get<std::string>(), *(*pair)[1].get<std::string>()});
        } else {
            r.fail("a choice is a value or a {value, label} pair of strings");
        }
    }
    if ((option.kind == core::OptionKind::Choice || option.kind == core::OptionKind::Radio) && option.choices.empty()) {
        r.fail(kind + " needs choices");
    }
    option.minimum = r.number(value, "minimum");
    option.maximum = r.number(value, "maximum");
    option.step = r.number(value, "step");
    // LUA-19: a whole number of decimals the window can show (a NaN or 1e300 cast to int is undefined)
    const double digits = r.number(value, "digits").value_or(0.0);
    if (!(digits >= 0.0 && digits <= 15.0) || digits != std::floor(digits)) {
        r.fail("'digits' is not a whole number from 0 to 15");
    }
    option.digits = static_cast<int>(digits);
    option.optional = r.flag(value, "optional", false);
    option.placeholder = r.text(value, "placeholder");
    option.unit = r.text(value, "unit");
    option.requirements = r.requirements(value);
    return option;
}

core::Section readSection(const std::string& file, const std::string& step, const Value& value) {
    Reader r{file, "a section of step " + repr(step)};
    if (!value.isTable()) {
        r.fail("expected a table");
    }
    core::Section section;
    section.key = r.required(value, "key");
    r.where = "section " + repr(section.key) + " of step " + repr(step);
    section.title = r.text(value, "title", section.key);
    section.tooltip = r.text(value, "tooltip");
    section.repeat = r.flag(value, "repeat", false);
    section.itemLabel = r.text(value, "item_label", "name");
    for (const Value& option : r.list(value, "options")) {
        section.options.push_back(readOption(file, step, option));
    }
    for (const Value& entry : r.list(value, "templates")) {
        if (!entry.isTable()) {
            r.fail("a template is a table {id, label, values}");
        }
        core::RecordTemplate record;
        record.id = r.required(entry, "id");
        record.label = r.text(entry, "label", record.id);
        if (const Value* values = r.field(entry, "values")) {
            if (const Table* table = values->get<Table>()) {
                record.values = *table;
            } else if (values->size() != 0) {
                r.fail("a template's values are a table of settings");
            }
        }
        section.templates.push_back(std::move(record));
    }
    section.defaultItems = r.strings(value, "default_items");
    section.requirements = r.requirements(value);
    return section;
}

core::Port readPort(const std::string& file, const std::string& where, const Value& value) {
    Reader r{file, where};
    if (!value.isTable()) {
        r.fail("a port is a table {name, label, kinds}");
    }
    core::Port port;
    port.name = r.required(value, "name");
    r.where = "port " + repr(port.name) + " (" + where + ")";
    port.label = r.text(value, "label", port.name);
    if (r.field(value, "kind") != nullptr) {
        port.kinds.push_back(r.text(value, "kind"));
    }
    for (std::string& kind : r.strings(value, "kinds")) {
        port.kinds.push_back(std::move(kind));
    }
    if (port.kinds.empty()) {
        r.fail("no file kind (kinds = {...})");
    }
    port.optional = r.flag(value, "optional", false);
    port.multiple = r.flag(value, "multiple", false);
    port.tooltip = r.text(value, "tooltip");
    return port;
}

std::vector<core::Port> readPorts(const std::string& file, const std::string& where, const Value& list) {
    std::vector<core::Port> out;
    if (list.isNull() || (list.isTable() && list.size() == 0)) {
        return out;
    }
    const Array* items = list.get<Array>();
    if (items == nullptr) {
        bad(file, where + ": expected a list of ports");
    }
    for (const Value& item : *items) {
        out.push_back(readPort(file, where, item));
    }
    return out;
}

core::StepType readSchema(const std::string& file, const std::string& name, const Value& fields) {
    Reader r{file, "step " + repr(name)};
    core::StepType type;
    type.name = name;
    type.label = r.text(fields, "label", name);
    type.category = r.text(fields, "category");
    type.tag = r.text(fields, "tag", name);
    type.description = r.text(fields, "description");
    type.generates = r.flag(fields, "generates", true);
    type.pathSettings = r.strings(fields, "path_settings");
    const Value none;
    const Value* inputs = fields.find("inputs");
    const Value* outputs = fields.find("outputs");
    type.inputs = readPorts(file, "the inputs of step " + repr(name), inputs != nullptr ? *inputs : none);
    type.outputs = readPorts(file, "the outputs of step " + repr(name), outputs != nullptr ? *outputs : none);
    for (const Value& section : r.list(fields, "sections")) {
        type.sections.push_back(readSection(file, name, section));
    }
    return type;
}

// --- results ------------------------------------------------------------------------------------------

[[noreturn]] void badResult(const std::string& file, const std::string& step, std::string_view function,
                            const std::string& message) {
    throw GeneratorError(Error::Kind::Conversion,
                         file + ": " + std::string(function) + " of step " + repr(step) + " returned " + message);
}

const Array& resultList(const std::string& file, const std::string& step, std::string_view function,
                        const Value& value, const char* what) {
    static const Array empty;
    if (value.isNull() || (value.isTable() && value.size() == 0)) {
        return empty;
    }
    const Array* list = value.get<Array>();
    if (list == nullptr) {
        badResult(file, step, function, std::string("something other than a list of ") + what);
    }
    return *list;
}

std::string resultText(const std::string& file, const std::string& step, std::string_view function,
                       const Value& record, std::string_view key, bool required) {
    const Value* value = record.find(key);
    if (value == nullptr || value->isNull()) {
        if (required) {
            badResult(file, step, function, "a record without '" + std::string(key) + "'");
        }
        return {};
    }
    if (!value->isString()) {
        badResult(file, step, function, "a record whose '" + std::string(key) + "' is not a string");
    }
    return *value->get<std::string>();
}

std::vector<std::string> resultStrings(const std::string& file, const std::string& step, std::string_view function,
                                       const Value& value, const char* what) {
    std::vector<std::string> out;
    for (const Value& item : resultList(file, step, function, value, what)) {
        if (!item.isString()) {
            badResult(file, step, function, std::string("something other than a list of ") + what);
        }
        out.push_back(*item.get<std::string>());
    }
    return out;
}

// LUA-20 (user steps): a port path is a plain plan-relative path that stays in the plan directory
// (generatedNameProblem's rules), or one of the step's own input files passed on as it is.
std::string portPathProblem(const std::string& path, const StepContext& ctx) {
    for (const auto& [port, value] : ctx.inputs) {
        (void)port;
        if (std::find(value.paths.begin(), value.paths.end(), path) != value.paths.end()) {
            return {};
        }
    }
    const std::string problem = generatedNameProblem(path);
    return problem.empty() ? std::string() : "the path " + repr(displayText(path, 200)) + " " + problem +
                                                 " (a user step's outputs are files in the plan directory, or its "
                                                 "own inputs)";
}

// The keys of the step type's settings of kind file (ctx.path_kind, ctx.existing_path) and its
// path settings.
std::vector<std::string> fileSettingKeys(const core::StepType& type) {
    std::vector<std::string> keys = type.pathSettings;
    for (const core::Section& section : type.sections) {
        if (section.repeat) {
            continue;
        }
        for (const core::Option& option : section.options) {
            if (option.kind == core::OptionKind::File &&
                std::find(keys.begin(), keys.end(), option.key) == keys.end()) {
                keys.push_back(option.key);
            }
        }
    }
    return keys;
}

}  // namespace

// --- LuaStep ------------------------------------------------------------------------------------------

struct LuaStep::File {
    File(const std::string& name, const Options& options) : state(name, options) {}
    State state;
    std::mutex mutex;
    std::string sha256;
    std::int64_t api = 0;
    std::string version;
    StepOrigin origin = StepOrigin::User;
};

LuaStep::LuaStep(std::shared_ptr<File> file, Ref table, std::string name, std::optional<core::StepType> declared,
                 core::Value references, std::string pubchemSetting)
    : Generator(std::move(name),
                declared ? std::make_shared<const core::StepType>(std::move(*declared)) : nullptr),
      m_file(std::move(file)),
      m_table(std::move(table)),
      m_references(std::move(references)),
      m_pubchemSetting(std::move(pubchemSetting)) {}

LuaStep::~LuaStep() {
    // the reference belongs to the file's state: release it while holding the file's lock
    const std::lock_guard<std::mutex> lock(m_file->mutex);
    m_table = Ref();
}

const std::string& LuaStep::file() const {
    return m_file->state.file();
}

const std::string& LuaStep::sha256() const {
    return m_file->sha256;
}

std::int64_t LuaStep::api() const {
    return m_file->api;
}

const std::string& LuaStep::version() const {
    return m_file->version;
}

StepOrigin LuaStep::origin() const {
    return m_file->origin;
}

std::optional<core::Value> LuaStep::call(std::string_view function, const core::Table& settings,
                                         const StepContext* ctx, bool* isDict) const {
    // LUA-11: the limits of the plan operation this call is part of
    GeneratorScope::Shared* scope = GeneratorScope::current();
    RunControl run;
    if (scope != nullptr) {
        run.cancel = scope->cancel;
        run.deadline = scope->deadline;
        run.instructionsLeft = &scope->instructionsLeft;
    }
    CallOptions options;
    options.builtIn = origin() == StepOrigin::BuiltIn;  // LUA-21
    if (ctx != nullptr) {
        options.settings = &settings;
        const core::StepType* type = ownType() ? ownType().get() : core::findStepType(name());
        if (type != nullptr) {
            options.fileSettings = fileSettingKeys(*type);
        }
        // LUA-18: lookups only when the step's own setting of kind bool asks
        if (!m_pubchemSetting.empty()) {
            for (const auto& [key, value] : settings) {
                if (key == m_pubchemSetting && value.get<bool>() != nullptr && *value.get<bool>()) {
                    options.pubchem = true;
                }
            }
        }
        options.pubchemLeft = scope != nullptr ? &scope->pubchemLeft : nullptr;
    }
    const std::lock_guard<std::mutex> lock(m_file->mutex);
    struct RunScope {
        State& state;
        ~RunScope() { state.setRunControl(nullptr); }
    } runScope{m_file->state};
    m_file->state.setRunControl(scope != nullptr ? &run : nullptr);
    std::optional<core::Value> result;
    try {
        m_file->state.protect([&](lua_State* L) {
            m_file->state.push(L, m_table);
            lua_pushlstring(L, function.data(), function.size());
            lua_rawget(L, -2);
            if (lua_isnil(L, -1)) {
                return;
            }
            valueToLua(L, Value(settings), Access::ReadOnly);
            if (ctx != nullptr) {
                CallContext context(L, *ctx, std::move(options));
                context.push();
                lua_call(L, 2, 1);
            } else {
                lua_call(L, 1, 1);
            }
            if (isDict != nullptr) {
                *isDict = detail::proxyKind(L, -1) == detail::Proxy::Dict;
            }
            result = luaToValue(L, -1, std::string(function) + "'s result");
        });
    } catch (const Error& error) {
        // LUA-14: the generator's text, made safe to show
        throw GeneratorError(error.kind(), displayText(error.issueText().substr(kIssuePrefix.size())));
    }
    return result;
}

std::vector<core::Port> LuaStep::inputPorts(const core::Table& settings) const {
    const std::optional<Value> result = call("input_ports", settings, nullptr);
    if (!result) {
        return Generator::inputPorts(settings);
    }
    try {
        return readPorts(file(), "input_ports of step " + repr(name()), *result);
    } catch (const StepFileError& error) {
        throw GeneratorError(Error::Kind::Conversion, error.what());
    }
}

std::vector<core::Port> LuaStep::outputPorts(const core::Table& settings) const {
    const std::optional<Value> result = call("output_ports", settings, nullptr);
    if (!result) {
        return Generator::outputPorts(settings);
    }
    try {
        return readPorts(file(), "output_ports of step " + repr(name()), *result);
    } catch (const StepFileError& error) {
        throw GeneratorError(Error::Kind::Conversion, error.what());
    }
}

std::vector<Issue> LuaStep::check(const core::Table& settings, const StepContext& ctx) const {
    const std::optional<Value> result = call("check", settings, &ctx);
    std::vector<Issue> out;
    if (!result) {
        return out;
    }
    for (const Value& record : resultList(file(), name(), "check", *result, "mdb.issue records")) {
        if (!record.isTable()) {
            badResult(file(), name(), "check", "something other than a list of mdb.issue records");
        }
        Issue issue;
        issue.level = resultText(file(), name(), "check", record, "level", true);
        issue.message = resultText(file(), name(), "check", record, "message", true);
        const Value* keys = record.find("keys");
        issue.keys = resultStrings(file(), name(), "check", keys != nullptr ? *keys : Value(), "keys");
        issue.message = displayText(issue.message);  // LUA-14
        for (std::string& key : issue.keys) {
            key = displayText(key, 200);
        }
        if (issue.level != kError && issue.level != kWarning && issue.level != kInfo) {
            badResult(file(), name(), "check", "an issue of unknown level " + repr(issue.level));
        }
        out.push_back(std::move(issue));
    }
    return out;
}

PortValues LuaStep::outputValues(const core::Table& settings, const StepContext& ctx) const {
    bool isDict = false;
    const std::optional<Value> result = call("output_values", settings, &ctx, &isDict);
    PortValues values;
    if (!result || result->isNull() || (result->isArray() && result->size() == 0)) {
        return values;  // an empty Lua table: no outputs (LUA-04)
    }
    const Table* table = result->get<Table>();
    if (table == nullptr) {
        badResult(file(), name(), "output_values", "something other than a table of mdb.port values by port");
    }
    for (const auto& [port, record] : *table) {
        if (!record.isTable()) {
            badResult(file(), name(), "output_values", "something other than an mdb.port value for " + repr(port));
        }
        PortValue value;
        const Value* paths = record.find("paths");
        value.paths = resultStrings(file(), name(), "output_values", paths != nullptr ? *paths : Value(), "paths");
        value.kind = resultText(file(), name(), "output_values", record, "kind", true);
        if (origin() == StepOrigin::User) {
            for (const std::string& path : value.paths) {
                const std::string problem = portPathProblem(path, ctx);
                if (!problem.empty()) {
                    badResult(file(), name(), "output_values", "for " + repr(port) + " " + problem);
                }
            }
        }
        if (const Value* data = record.find("data"); data != nullptr && !data->isNull()) {
            if (const Table* facts = data->get<Table>()) {
                value.data = *facts;
            } else if (data->size() != 0) {  // an empty Lua table: no facts (LUA-04)
                badResult(file(), name(), "output_values", "data that is not a table for " + repr(port));
            }
        }
        values.emplace_back(port, std::move(value));
    }
    // an mdb.dict in its own order (MDATK's dict where it was not built port by port: simrna's
    // trajectory, best, models); a plain table in the order of the output ports, as a Python dict
    // built port by port has them, others after
    if (isDict) {
        return values;
    }
    const std::vector<core::Port> ports = outputPorts(settings);
    std::stable_sort(values.begin(), values.end(), [&ports](const auto& a, const auto& b) {
        const auto rank = [&ports](const std::string& port) {
            const auto found = std::find_if(ports.begin(), ports.end(), [&](const core::Port& p) { return p.name == port; });
            return static_cast<std::size_t>(found - ports.begin());
        };
        return rank(a.first) < rank(b.first);
    });
    return values;
}

std::vector<GeneratedFile> LuaStep::generate(const core::Table& settings, const StepContext& ctx) const {
    const std::optional<Value> result = call("generate", settings, &ctx);
    std::vector<GeneratedFile> out;
    if (!result) {
        return out;
    }
    for (const Value& record : resultList(file(), name(), "generate", *result, "mdb.file records")) {
        if (!record.isTable()) {
            badResult(file(), name(), "generate", "something other than a list of mdb.file records");
        }
        GeneratedFile generated;
        generated.name = resultText(file(), name(), "generate", record, "name", true);
        generated.content = resultText(file(), name(), "generate", record, "content", true);
        const std::string role = resultText(file(), name(), "generate", record, "role", false);
        generated.role = role.empty() ? std::string(kRoleInput) : role;
        generated.description = displayText(resultText(file(), name(), "generate", record, "description", false));
        // WP-04: a name that stays in the step directory, for every generator (the plan checks again)
        const std::string problem = generatedNameProblem(generated.name);
        if (!problem.empty()) {
            badResult(file(), name(), "generate", "the file name " + repr(displayText(generated.name, 200)) + ", which " + problem);
        }
        out.push_back(std::move(generated));
    }
    return out;
}

std::string LuaStep::describe(const core::Table& settings) const {
    const std::optional<Value> result = call("describe", settings, nullptr);
    if (!result) {
        return Generator::describe(settings);
    }
    if (!result->isString()) {
        badResult(file(), name(), "describe", "something other than a string");
    }
    return displayText(*result->get<std::string>());  // LUA-14
}

std::vector<std::string> LuaStep::resources(const core::Table& settings) const {
    const std::optional<Value> result = call("resources", settings, nullptr);
    if (!result) {
        return {};
    }
    return resultStrings(file(), name(), "resources", *result, "resource ids");
}

// --- loading -------------------------------------------------------------------------------------------

std::vector<std::shared_ptr<LuaStep>> loadStepFile(const std::string& file, std::string_view source,
                                                   const LoadOptions& options) {
    auto loaded = std::make_shared<LuaStep::File>(file, options.state);
    loaded->sha256 = core::sha256Hex(source);
    loaded->origin = options.origin;
    installApi(loaded->state, options.services);
    std::vector<Ref> results = loaded->state.run(source);
    if (results.size() != 1 || loaded->state.typeName(results.front()) != "table") {
        bad(file, "a generator file returns one table (a step, or steps = {...})");
    }
    struct Declared {
        Ref table;
        std::string name;
        std::optional<core::StepType> schema;
        Value references;
        std::string pubchemSetting;
    };
    std::vector<Declared> declared;
    bool isModule = false;
    loaded->state.protect([&](lua_State* L) {
        loaded->state.push(L, results.front());
        const int top = lua_gettop(L);
        lua_getfield(L, top, "api");
        if (lua_isnil(L, -1)) {
            bad(file, "the file declares no 'api' (the version of the Lua API it was written for: api = " +
                          std::to_string(kApiVersion) + ")");
        }
        if (!lua_isinteger(L, -1)) {
            bad(file, "'api' is not an integer");
        }
        loaded->api = static_cast<std::int64_t>(lua_tointeger(L, -1));
        if (loaded->api > kApiVersion || loaded->api < 1) {
            bad(file, "the file needs version " + std::to_string(loaded->api) + " of the Lua API; this MDBridge has "
                      "version " + std::to_string(kApiVersion));
        }
        lua_getfield(L, top, "version");
        if (lua_type(L, -1) != LUA_TSTRING) {
            bad(file, "the file declares no 'version' (a string, e.g. version = \"1.0\")");
        }
        loaded->version = lua_tostring(L, -1);
        lua_settop(L, top);
        // a module (module = "<name>", read by mdb.require) declares no steps
        lua_getfield(L, top, "module");
        const int moduleType = lua_type(L, -1);
        lua_settop(L, top);
        if (moduleType != LUA_TNIL) {
            lua_getfield(L, top, "name");
            const bool named = !lua_isnil(L, -1);
            lua_getfield(L, top, "steps");
            const bool stepped = !lua_isnil(L, -1);
            lua_settop(L, top);
            if (moduleType != LUA_TSTRING) {
                bad(file, "'module' is not a string (the name mdb.require reads the module by)");
            }
            if (named || stepped) {
                bad(file, "a module (module = ...) declares no step: remove 'name' / 'steps' or 'module'");
            }
            isModule = true;
            return;
        }
        // the steps: the table itself, or its `steps`
        lua_getfield(L, top, "steps");
        const bool several = !lua_isnil(L, -1);
        if (several && lua_type(L, -1) != LUA_TTABLE) {
            bad(file, "'steps' is not a list of step tables");
        }
        const int list = lua_gettop(L);
        const auto count = several ? static_cast<lua_Integer>(luaL_len(L, list)) : 1;
        for (lua_Integer k = 1; k <= count; ++k) {
            if (several) {
                lua_geti(L, list, k);
            } else {
                lua_pushvalue(L, top);
            }
            const int step = lua_gettop(L);
            if (lua_type(L, step) != LUA_TTABLE) {
                bad(file, "step " + std::to_string(k) + " is not a table");
            }
            lua_getfield(L, step, "name");
            if (lua_type(L, -1) != LUA_TSTRING || lua_rawlen(L, -1) == 0) {
                bad(file, "a step without a 'name'");
            }
            Declared d;
            d.name = lua_tostring(L, -1);
            lua_pop(L, 1);
            if (displayText(d.name, d.name.size() + 16) != d.name) {  // LUA-14
                bad(file, "the step name " + repr(displayText(d.name, 80)) + " holds control characters");
            }
            for (const std::string_view function : kFunctions) {
                lua_pushlstring(L, function.data(), function.size());
                const int type = lua_rawget(L, step);
                lua_pop(L, 1);
                if (type != LUA_TNIL && type != LUA_TFUNCTION) {
                    bad(file, "'" + std::string(function) + "' of step " + repr(d.name) + " is not a function");
                }
            }
            // the declared fields as a Value, without the functions
            Table fields;
            for (const std::string_view key : kSchemaFields) {
                lua_pushlstring(L, key.data(), key.size());
                if (lua_rawget(L, step) != LUA_TNIL) {
                    fields.emplace_back(std::string(key), luaToValue(L, -1, "the step's " + std::string(key)));
                }
                lua_pop(L, 1);
            }
            lua_getfield(L, step, "references");
            d.references = luaToValue(L, -1, "the step's references");
            lua_pop(L, 1);
            // LUA-18: the setting (of kind bool) that switches mdb.pubchem on
            lua_pushliteral(L, "pubchem_setting");
            const int pubchemType = lua_rawget(L, step);
            if (pubchemType == LUA_TSTRING) {
                d.pubchemSetting = lua_tostring(L, -1);
            } else if (pubchemType != LUA_TNIL) {
                bad(file, "'pubchem_setting' of step " + repr(d.name) + " is not the name of a setting");
            }
            lua_pop(L, 1);
            if (options.origin == StepOrigin::BuiltIn) {
                if (!fields.empty()) {
                    bad(file, "the built-in step " + repr(d.name) + " takes its schema from MDBridge (D2): remove '" +
                                  fields.front().first + "'");
                }
            } else {
                d.schema = readSchema(file, d.name, Value(fields));
            }
            d.table = loaded->state.makeRef(L, step);
            declared.push_back(std::move(d));
            lua_settop(L, list);
        }
    });
    std::vector<std::shared_ptr<LuaStep>> steps;
    if (isModule) {
        return steps;
    }
    for (Declared& d : declared) {
        if (!d.pubchemSetting.empty()) {
            const core::StepType* type = d.schema ? &*d.schema : core::findStepType(d.name);
            bool isBool = false;
            if (type != nullptr) {
                for (const core::Section& section : type->sections) {
                    for (const core::Option& candidate : section.options) {
                        if (!section.repeat && candidate.key == d.pubchemSetting) {
                            isBool = candidate.kind == core::OptionKind::Bool;
                        }
                    }
                }
            }
            if (type != nullptr && !isBool) {
                bad(file, "'pubchem_setting' of step " + repr(d.name) + " names no setting of kind bool (" +
                              repr(d.pubchemSetting) + ")");
            }
        }
        steps.push_back(std::make_shared<LuaStep>(loaded, std::move(d.table), std::move(d.name), std::move(d.schema),
                                                  std::move(d.references), std::move(d.pubchemSetting)));
    }
    return steps;
}

bool isBuiltInStepType(std::string_view name) {
    return core::findStepType(name) != nullptr;  // core knows the built-ins alone (US-01)
}

void registerUserStep(const std::shared_ptr<LuaStep>& step, Generators& registry) {
    if (!step) {
        throw std::invalid_argument("registerUserStep: no step");
    }
    if (!step->declaredType()) {
        throw StepFileError(step->file() + ": step " + repr(step->name()) + " is a built-in step, not a user step");
    }
    if (isBuiltInStepType(step->name()) || registry.find(step->name()) != nullptr) {
        // registry.register: "bad or duplicate tool name 'x'"
        throw StepFileError(step->file() + ": bad or duplicate tool name " + repr(step->name()));
    }
    try {
        registry.add(step);  // the schema joins this registry alone (US-01)
    } catch (const std::invalid_argument& e) {
        throw StepFileError(step->file() + ": " + e.what());
    }
}

std::span<const BundledFile> bundledFiles() {
    static const std::vector<BundledFile> files = [] {
        std::vector<BundledFile> out;
        for (const EmbeddedText& entry : std::span<const EmbeddedText>(kBundledSteps)) {
            out.push_back(BundledFile{entry.name, entry.text});
        }
        return out;
    }();
    return files;
}

void registerBuiltInSteps(Generators& registry, LoadOptions options) {
    options.origin = StepOrigin::BuiltIn;
    for (const BundledFile& bundled : bundledFiles()) {
        const std::string name(bundled.name);
        for (const std::shared_ptr<LuaStep>& step : loadStepFile(name, bundled.text, options)) {
            if (core::findStepType(step->name()) == nullptr) {
                throw StepFileError(name + ": the built-in step " + repr(step->name()) +
                                    " has no schema in MDBridge (core's step types)");
            }
            registry.add(step);
        }
    }
}

}  // namespace mdbridge::workflow::lua
