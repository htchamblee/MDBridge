#pragma once
// Step types of the Project Planner and script wizard: their settings schemas, as MDATK declares
// them in mdatk/workflows (registry.py, schema.py, base.py).
//
// The schemas are data of the project file: every entry of [workflow.nodes.settings] is commented
// with the option text of its step type, and settings that hold file paths are resolved against
// the project's directory. They therefore live in core, generated from MDATK v0.0.4.1
// (tools/gen_step_types.py -> step_types.inc); the workflow module adds checks and script
// generators for the same step types, and each open project's user steps join a StepTypeSet of its
// own (workflow::Generators).

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mdbridge/core/value.hpp"

namespace mdbridge::core {

// KINDS of schema.py, in that order.
enum class OptionKind { Bool, Choice, Radio, Int, Float, Text, Multiline, File };
std::string_view optionKindName(OptionKind kind);

// A condition on other settings (schema.py requirements_met), checked in order:
// a value of true: the setting must be truthy; false: it must not be; an array: the setting must
// equal one of its items (Python ==, so 1 == true == 1.0); anything else: it must equal the value.
// The key kAnyRequirement (MDATK 0.1.4's schema.ANY, "__any__") holds alternatives: an array of
// tables of such conditions, of which at least one must hold (none, or a value that is not such an
// array: never met), e.g. {"kind": "md", "__any__": [{"restart": ["auto", "new"]}, {"ramp": true}]}.
inline constexpr std::string_view kAnyRequirement = "__any__";
using Requirements = std::vector<std::pair<std::string, Value>>;
bool requirementsMet(const Requirements& requirements, const Table& values);

struct Choice {
    std::string value;
    std::string label;
};

struct Option {
    std::string key;
    std::string label;
    OptionKind kind = OptionKind::Text;
    Value defaultValue;  // with MDATK's Python type: Null, Bool, Int, Float or String
    std::string tooltip;
    std::vector<Choice> choices;  // choice and radio options only
    std::optional<double> minimum, maximum, step;
    int digits = 0;
    bool optional = false;  // int / float: an empty value means "not set"
    std::string placeholder;
    std::string unit;
    Requirements requirements;  // "requires" in MDATK

    // Option.coerce: the value converted to the option's type. Throws std::invalid_argument with
    // MDATK's message, e.g. "engine: 'x' is not one of pmemd.cuda, pmemd, pmemd.MPI".
    Value coerce(const Value& value) const;
};

struct RecordTemplate {
    std::string id;
    std::string label;
    Table values;  // overrides of the record defaults
};

struct Section {
    std::string key;
    std::string title;
    std::string tooltip;
    bool repeat = false;  // a list of records stored under `key`
    std::string itemLabel = "name";
    std::vector<Option> options;
    std::vector<RecordTemplate> templates;
    std::vector<std::string> defaultItems;  // template ids of the default records
    Requirements requirements;  // "requires" in MDATK

    const Option* option(std::string_view key) const;
    Table recordDefaults() const;
    // Throws std::out_of_range("<key>: unknown template '<id>'").
    Table recordTemplate(std::string_view id) const;
    Array defaultRecords() const;
};

struct Port {
    std::string name;
    std::string label;
    std::vector<std::string> kinds;  // file kinds (FILE_KINDS ids); the first is the port's kind
    bool optional = false;
    bool multiple = false;
    std::string tooltip;
};

// A warning or error about settings (schema.Issue). str(issue) = "WARNING: <message>".
struct Issue {
    std::string level;  // error, warning, info
    std::string message;
    std::vector<std::string> keys;
    std::string text() const;
};

struct StepType {
    std::string name;
    std::string label;
    std::string category;
    std::string tag;  // step directory name and default file tag
    std::string description;
    bool generates = true;  // false for planner helpers (note, input-file, mdatk)
    std::vector<std::string> pathSettings;  // settings holding paths relative to the project file
    std::vector<Port> inputs;
    std::vector<Port> outputs;
    std::vector<Section> sections;

    const Section* section(std::string_view key) const;
    // The option of a non-repeated section with this key (Tool.flat_options).
    const Option* flatOption(std::string_view key) const;
    // Tool.defaults(): options of plain sections, default records of repeated ones, in order.
    Table defaults() const;
    // Tool.normalise: defaults overlaid with the coerced given settings. A value that cannot be
    // used becomes "<message> - using the default": an Issue in `issues`, or, without a list, a
    // warning "<key>: <message> - using the default" to `warn`. Unknown keys always go to `warn`
    // as "<name>: ignoring unknown settings a, b" (sorted).
    Table normalise(const Table& settings, std::vector<Issue>* issues = nullptr,
                    const std::function<void(const std::string&)>& warn = {}) const;
};

// The built-in step types, in MDATK's registration order (its TOOLS). They are set up on first use
// (thread-safe) and never change, so pointers and references to them stay valid for the life of the
// program. Step types loaded at run time (user steps) are never added here: each open project has
// its own set (StepTypeSet below; security review finding 9, DIFFERENCES US-01).
const std::vector<StepType>& stepTypes();

// The built-in step type `name`, or nullptr.
const StepType* findStepType(std::string_view name);

// get_tool(name) over the built-ins: throws std::out_of_range("unknown step type 'x' (known: a, b,
// ...)").
const StepType& stepType(std::string_view name);

// registry.register's checks of a step type joining `taken` names (a set's own; the built-ins are
// always taken): throws std::invalid_argument for an empty or taken name ("bad or duplicate tool name
// 'x'") and for option keys used twice ("x: duplicate option keys ['a', 'b']").
void checkNewStepType(const StepType& type, const std::function<bool(std::string_view)>& taken = {});

// The step types one project sees: the built-in ones and the ones added to this set alone (the
// project's user steps). Each added step type is held by a shared_ptr, so its address stays valid
// while the set, a copy of it or anyone holding the pointer lives; adding more never moves the others
// (MDATK's registry was one global list; MDBridge 0.x before US-01 appended to a std::vector that
// pointers pointed into, so registering when a project opened left them dangling). Sets are not
// synchronised: build one, then share it const.
class StepTypeSet {
public:
    // registry.register: throws as checkNewStepType for the name of a built-in or of a step type
    // added before.
    std::shared_ptr<const StepType> add(StepType type);
    void add(std::shared_ptr<const StepType> type);
    // A built-in step type `name` or one added here; nullptr.
    const StepType* find(std::string_view name) const;
    // get_tool: throws std::out_of_range("unknown step type 'x' (known: a, b, ...)"), the names of
    // the built-ins and of the added ones, sorted.
    const StepType& at(std::string_view name) const;
    // The added step types, in the order they were added.
    const std::vector<std::shared_ptr<const StepType>>& added() const { return m_added; }
    // The built-ins, then the added ones.
    std::vector<const StepType*> all() const;
    // tools_by_category over all(): CATEGORIES in order, step types of other categories last under
    // "Other".
    std::vector<std::pair<std::string, std::vector<const StepType*>>> byCategory() const;
    // settingComment (below) for a step type of this set.
    std::optional<std::string> settingComment(std::string_view tool, std::string_view key) const;

private:
    std::vector<std::shared_ptr<const StepType>> m_added;
};

// CATEGORIES of registry.py, and the step types grouped by them (tools_by_category; step types of
// other categories last, under "Other").
const std::vector<std::string>& stepCategories();
std::vector<std::pair<std::string, std::vector<const StepType*>>> stepTypesByCategory();
std::vector<std::pair<std::string, std::vector<const StepType*>>> stepTypesByCategory(
    const std::vector<const StepType*>& types);

// The comment MDATK writes above setting `key` of a step of type `tool` (projectfile._tool_option
// and _option_text): the option's "label: tooltip[ Choices: a, b.]", or a repeated section's
// tooltip. std::nullopt for an unknown step type or setting. The first form knows the built-ins only.
std::optional<std::string> settingComment(std::string_view tool, std::string_view key);
std::optional<std::string> settingComment(const StepType& type, std::string_view key);

// FILE_KINDS of schema.py, in order.
struct FileKindInfo {
    std::string id;
    std::string label;
    std::vector<std::string> extensions;
};
const std::vector<FileKindInfo>& fileKinds();
std::string kindLabel(std::string_view kind);    // the label, or `kind` itself when unknown
std::string guessKind(std::string_view path);    // by extension (case-insensitive), else "text"

}  // namespace mdbridge::core
