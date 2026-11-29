#pragma once
// Step types written in Lua (docs/specs/m7-plan.md 4.4, 4.5): workflow::LuaStep, the Generator of a
// step table a generator file returns, and the loading and registration of generator files.
//
// A generator file returns one table: a step, or several under `steps`. The table declares the Lua
// API version it was written for and its own version, then the step:
//
//   return {
//     api = 1, version = "1.0",
//     name = "my-step", label = "My step", category = "Analysis", tag = "mine",
//     description = "What it does.", generates = true, path_settings = {"input_file"},
//     inputs = {{name = "structure", label = "Structure", kinds = {"pdb"}}},
//     outputs = {...},
//     sections = {{key = "main", title = "Settings", options = {{key = "n", label = "Count", kind = "int",
//                  default = 1}}}},
//     check = function(s, ctx) return {mdb.issue("warning", "...", {"n"})} end,
//     output_values = function(s, ctx) return {out = mdb.port({ctx.own("x", "pdb")}, "pdb")} end,
//     generate = function(s, ctx) return {mdb.file(ctx.name("mine", "sh"), "...", "run")} end,
//     describe = function(s) return "..." end,
//     resources = function(s) return {"amber"} end,
//     pubchem_setting = "pubchem_fetch",  -- a setting of kind bool: mdb.pubchem only while it is on
//     input_ports = function(s) ... end, output_ports = function(s) ... end,
//     references = {...},            -- user steps: their own citations (kept for the citation table)
//   }
//
// A file may instead be a module of functions the generators share (src/workflow/lua/steps/
// secstruct.lua, amber_common.lua): its table declares `api`, `version` and `module = "<name>"`
// and no step; a generator reads a bundled module with mdb.require("<name>") (api.hpp), which runs
// it once per state. Loading a module file gives no steps.
//
// Built-in steps (the files compiled in from src/workflow/lua/steps) take their schema from core
// (step_types.inc, owner decision D2) and declare only `api`, `version`, `name` and the functions;
// user steps declare their schema with core::Option / Section / Port's fields, and a user step
// cannot take the name of a built-in one (MDATK's "bad or duplicate tool name 'x'").
//
// Every call runs with a fresh instruction budget; the generator's errors (also running out of time
// or memory) are thrown as GeneratorError, which the plan reports as the step's issue "internal
// error while checking this step: <what()>" (LUA-01). A LuaStep may be called from several threads:
// the calls of one file's steps are serialised. Inside a workflow::GeneratorScope (the plan opens
// one per operation) the calls share its deadline, instruction pool, Cancel flag and PubChem
// lookups (LUA-11, LUA-18). The texts a step gives the program (issues, descriptions, labels,
// errors) are made safe to show (displayText, LUA-14); a user step's names and keys with control
// characters are refused. generate's file names follow workflow::generatedNameProblem (WP-04) and
// a user step's output port paths stay in the plan directory or are its own inputs (LUA-20).

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/api.hpp"
#include "mdbridge/workflow/lua/host.hpp"

namespace mdbridge::workflow::lua {

// A generator file that does not declare a step properly: "<file>: <message>" (MDATK raised
// ValueError at import for a bad tool).
class StepFileError : public std::invalid_argument {
public:
    using std::invalid_argument::invalid_argument;
};

// An error of a generator's call: what() is lua::Error::issueText() without its "internal error
// while checking this step: " prefix (the plan adds it): "<file>:<line>: <message>", or "the
// generator ran out of time / memory".
class GeneratorError : public std::runtime_error {
public:
    GeneratorError(Error::Kind kind, const std::string& what) : std::runtime_error(what), m_kind(kind) {}
    Error::Kind kind() const noexcept { return m_kind; }

private:
    Error::Kind m_kind;
};

enum class StepOrigin { BuiltIn, User };

struct LoadOptions {
    Options state;           // limits, hash seed, print sink
    ApiServices services;    // PubChem
    StepOrigin origin = StepOrigin::User;
};

class LuaStep final : public Generator {
public:
    struct File;  // the loaded file: its state, source hash, versions (shared by its steps)

    LuaStep(std::shared_ptr<File> file, Ref table, std::string name, std::optional<core::StepType> declared,
            core::Value references, std::string pubchemSetting = {});
    ~LuaStep() override;

    // The generator file's name (a user step's path, or "steps/<name>.lua" for a bundled one), the
    // SHA-256 of its text (hex; the step log records both, plan 4.5), its `api` and `version`.
    const std::string& file() const;
    const std::string& sha256() const;
    std::int64_t api() const;
    const std::string& version() const;
    StepOrigin origin() const;
    // The schema a user step declares (built-in steps: nullptr, theirs is core's); it lives as long
    // as the step (Generator::ownType).
    const core::StepType* declaredType() const { return ownType().get(); }
    // The citations a user step declares (`references`; Null when none), as given.
    const core::Value& references() const { return m_references; }
    // The step table's `pubchem_setting`: the setting of kind bool that lets its calls use
    // mdb.pubchem ("" when none: mdb.pubchem refuses; LUA-18).
    const std::string& pubchemSetting() const { return m_pubchemSetting; }

    std::vector<core::Port> inputPorts(const core::Table& settings) const override;
    std::vector<core::Port> outputPorts(const core::Table& settings) const override;
    std::vector<Issue> check(const core::Table& settings, const StepContext& ctx) const override;
    PortValues outputValues(const core::Table& settings, const StepContext& ctx) const override;
    std::vector<GeneratedFile> generate(const core::Table& settings, const StepContext& ctx) const override;
    std::string describe(const core::Table& settings) const override;
    std::vector<std::string> resources(const core::Table& settings) const override;

private:
    // Calls the step's function `name` with the settings (and ctx); nullopt when the step has none.
    // `isDict` (when given) tells whether the result was an mdb.dict (whose key order is the
    // generator's).
    std::optional<core::Value> call(std::string_view name, const core::Table& settings, const StepContext* ctx,
                                    bool* isDict = nullptr) const;

    std::shared_ptr<File> m_file;
    Ref m_table;
    core::Value m_references;
    std::string m_pubchemSetting;
};

// Runs the generator file `source` named `file` in a new sandboxed state with the API and returns
// its steps. Throws Error (syntax, runtime, limits) and StepFileError (a declaration that does not
// fit: no or a newer `api`, no `version`, a missing name, schema fields of a built-in step, bad
// options ...), each naming the file. A module file gives no steps.
std::vector<std::shared_ptr<LuaStep>> loadStepFile(const std::string& file, std::string_view source,
                                                   const LoadOptions& options = {});

// Whether `name` is a step type MDBridge itself has (the built-ins of core's step_types.inc).
bool isBuiltInStepType(std::string_view name);

// Registers a user step in `registry` (a project's own, ProjectSteps in user_steps.hpp): its
// behaviour and its schema, which only that registry knows (US-01). Throws StepFileError("<file>:
// bad or duplicate tool name 'x'") for the name of a built-in step or of a step registered there
// before, and StepFileError("<file>: x: duplicate option keys [...]") for the schema.
void registerUserStep(const std::shared_ptr<LuaStep>& step, Generators& registry);

// The bundled generator files (src/workflow/lua/steps/*.lua compiled in): their names
// ("steps/amber.lua") and texts.
struct BundledFile {
    std::string_view name;
    std::string_view text;
};
std::span<const BundledFile> bundledFiles();

// Loads every bundled file (origin BuiltIn) and adds its steps to `registry`. Throws as
// loadStepFile, and StepFileError for a bundled step that core has no schema for.
void registerBuiltInSteps(Generators& registry = generators(), LoadOptions options = {});

}  // namespace mdbridge::workflow::lua
