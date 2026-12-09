#pragma once
// What the plan engine hands a step generator and gets back: MDATK v0.0.4.1's PortValue and
// StepContext (mdatk/workflows/base.py:21-120), GeneratedFile and Issue (schema.py), and the Tool
// interface (base.py:123-243) as workflow::Generator, with the registry of generators by step type.
//
// A step type has two halves (docs/specs/m7-plan.md owner decision D2): its settings schema
// (core::StepType: options, sections, the default ports; generated from MDATK into core) and its
// behaviour, a Generator: the ports for given settings, the checks, the files its outputs will be,
// the files it writes, the box text and the resources it cites. The built-in generators are Lua
// files (workflow::LuaStep), user steps too; C++ generators (tests' stubs) implement the same
// interface. A generator only *writes* files: it never runs the programs it prepares, and it gets
// its inputs through the StepContext.
//
// Paths: a port value's paths are relative to the plan directory (files a step produces) or absolute
// (files chosen by hand). Generated scripts `cd` into their step directory first, so what a generator
// writes into a script is relative to that directory (StepContext::rel / inp / inps).

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mdbridge/core/project.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"

namespace mdbridge::workflow {

// ---- issues ----------------------------------------------------------------------------------

// schema.Issue: level (error, warning, info), message, keys (the settings or "input:<port>" it is
// about); text() is str(issue), "ERROR: <message>".
using Issue = core::Issue;

inline constexpr std::string_view kError = "error";
inline constexpr std::string_view kWarning = "warning";
inline constexpr std::string_view kInfo = "info";

// The start of WG-17's warning (a hand-picked file named by a Windows path, which the plan's scripts for
// Linux / WSL cannot open): "<port label>: a Windows path in a script for Linux / WSL: <path>; copy the
// file next to the plan or give its Linux path".
inline constexpr std::string_view kWindowsPathWarning = "a Windows path in a script for Linux / WSL";

Issue makeIssue(std::string_view level, std::string message, std::vector<std::string> keys = {});

// schema.errors(): the issues of level "error", in order.
std::vector<Issue> errorsOf(const std::vector<Issue>& issues);
bool hasErrors(const std::vector<Issue>& issues);

// ---- files along connections -------------------------------------------------------------------

// The files flowing along a planner connection (base.PortValue).
struct PortValue {
    // Relative to the plan directory (produced by a step) or absolute (chosen by hand).
    std::vector<std::string> paths;
    // A file kind of core::fileKinds() ("parm7", "pdb", ...).
    std::string kind;
    // Facts known when the files are planned, in the generator's order: the secondary structure
    // behind a .secstruct file, whether a topology carries NBfix / 12-6-4 / HMR terms ...
    core::Table data;
    // The producing step's node id ("" = chosen by hand) and label ("chosen file" for those).
    std::string source;
    std::string sourceLabel;

    // The first path, or "".
    const std::string& path() const;

    bool operator==(const PortValue&) const = default;
};

// Port name -> value, in the order of the ports (a Python dict keeps insertion order).
using PortValues = std::vector<std::pair<std::string, PortValue>>;

// The value of `port`, or nullptr.
const PortValue* findPort(const PortValues& values, std::string_view port);
PortValue* findPort(PortValues& values, std::string_view port);

// ---- files a step writes -----------------------------------------------------------------------

// Roles of generated files (schema.GeneratedFile.role).
inline constexpr std::string_view kRoleRun = "run";                 // the step's main script (the master calls it)
inline constexpr std::string_view kRoleRunSeparate = "run-separate";  // started by hand (e.g. on a cluster)

// The waiting exit of a step's main script while its separately run script has not finished (MDATK 0.0.10 /
// 0.0.13 base.WAITING_STATUS, WAITING_EXT; milestone 9 B1, WG-44): exit status 75 (sysexits' EX_TEMPFAIL), or,
// in the step's 'exit 0' mode (waiting_exit "file"), exit 0 leaving <main script>.waiting beside itself.
inline constexpr int kWaitingStatus = 75;
inline constexpr std::string_view kWaitingExtension = ".waiting";
inline constexpr std::string_view kRoleInput = "input";             // a program's control file
inline constexpr std::string_view kRoleHelper = "helper";           // a small helper program

// A file a generator writes (schema.GeneratedFile). `name` is relative to the step directory.
// WP-04: a name is a relative POSIX path that stays in the step directory (generatedNameProblem).
struct GeneratedFile {
    std::string name;
    std::string content;
    std::string role = std::string(kRoleInput);
    std::string description;

    // Written with mode 0755: run, run-separate and helper files.
    bool executable() const;
    // A script the runner or master may start: run and run-separate files.
    bool isScript() const;

    bool operator==(const GeneratedFile&) const = default;
};

// WP-04: what is wrong with `name` as the name of a generated file, or "" when nothing is: it must
// be a relative POSIX path ('/' between parts) whose parts are not empty, "." or "..", without NUL
// and other control characters, '\\', ':' and the other characters Windows refuses (< > " | ? *),
// no part a name Windows reserves (CON, PRN, AUX, NUL, COM1-9, LPT1-9, with any extension) or ending
// in a dot or a space, not a project file (.mdatk.toml), at most 255 bytes per part and 1024 in all.
// The text completes "the file name 'x' ...", e.g. "leaves the step directory ('..')".
std::string generatedNameProblem(std::string_view name);

// ---- limits of the generator calls -------------------------------------------------------------

// What all generator calls of one plan operation (resolving a plan, generating or writing its
// files) may use together (DIFFERENCES LUA-11): the Lua generators stop with "ran out of time" when
// the seconds or instructions are used up, with "was cancelled" once `cancel` is set (the window's
// Cancel), and mdb.pubchem refuses lookups past `pubchemLookups` (LUA-18).
struct GeneratorLimits {
    const std::atomic<bool>* cancel = nullptr;  // not owned
    double seconds = 300.0;
    std::uint64_t instructions = 4'000'000'000;
    int pubchemLookups = 32;
};

// The limits in force for the generator calls this thread makes while the scope lives. The plan
// opens one for each operation; a scope opened inside another one leaves the outer one in force.
class GeneratorScope {
public:
    struct Shared {
        const std::atomic<bool>* cancel = nullptr;
        std::chrono::steady_clock::time_point deadline;
        std::atomic<std::uint64_t> instructionsLeft{0};
        std::atomic<int> pubchemLeft{0};
    };

    explicit GeneratorScope(const GeneratorLimits& limits);
    ~GeneratorScope();
    GeneratorScope(const GeneratorScope&) = delete;
    GeneratorScope& operator=(const GeneratorScope&) = delete;

    // The scope of this thread (nullptr outside any).
    static Shared* current() noexcept;

private:
    std::unique_ptr<Shared> m_shared;  // null for a nested scope
};

// ---- the step context --------------------------------------------------------------------------

// A step that reads one of this step's outputs (MDATK 0.1.4 base.Consumer, StepContext.consumers): a step whose
// output is meant for what comes after it (e.g. a PDB prepared for the program it feeds) reads them when it is
// checked; the plan is resolved again after every change, so they are always current.
struct Consumer {
    std::string nodeId;
    std::string label;   // the consumer's label, "03 · Amber · system build"
    std::string tool;    // its step type
    std::string input;   // its input port the connection enters
    std::string output;  // the output port of this step the connection leaves
    core::Table settings;  // its settings as the plan normalised them (every option present), a copy

    bool operator==(const Consumer&) const = default;
};

// Names and inputs of one step as seen from its own folder (base.StepContext). The plan builds one
// per step after resolving its inputs; generators read it and never change it.
class StepContext {
public:
    StepContext() = default;
    // base.StepContext.__init__: `project` is sanitised (core::sanitizeProject), the folder is
    // core::stepFolder(step, tag) with step folders and "" without.
    StepContext(std::string_view project, std::int64_t step, std::string stamp, std::string tag,
                PortValues inputs = {}, std::string root = {}, bool stepFolders = true, std::string title = {},
                std::string nodeId = {}, std::vector<core::ResidueGroup> groups = {});

    std::string project;  // sanitised project name
    std::int64_t step = 0;
    std::string stamp;    // "" without a time stamp
    std::string tag;      // the step type's tag (folder name and default file tag)
    std::string folder;   // plan-relative step directory, "" without step directories
    PortValues inputs;    // resolved inputs, in the order of the step's input ports
    std::string root;     // the plan directory (absolute; "" when the plan has none)
    std::string title;    // the step's label, "03 · Amber · MD stages"
    std::string nodeId;
    std::vector<core::ResidueGroup> groups;  // the project's residue groups
    // True while the wizard previews the files: no network or slow work.
    bool preview = false;
    // The date for script headers (YYYY-MM-DD): generators never read the clock themselves.
    std::string today;
    // How the scripts start MDBridge (owner decisions D3 and D6): "mdbridge" (on PATH) or the
    // program's own path when it runs as an AppImage; written as MDBRIDGE="${MDBRIDGE:-<this>}".
    std::string mdbridge = "mdbridge";
    // Cluster mode (WG-31; Lua: ctx.cluster_mode): no script of the plan calls MDBridge.
    bool clusterMode = false;
    // Cluster mode: AmberTools was found on this machine (Lua: ctx.ambertools_here), so MDBridge's calls
    // that read its files run when the plan is written; without it they wait for `workflow continue`.
    bool amberToolsHere = false;
    // The steps this step's outputs feed, in the order of the plan's valid connections (none in the stand-alone
    // wizard and for a context made without a plan); read them with consumers().
    std::vector<Consumer> feeds;

    // ---- naming
    // File name of one of this step's own files: <project>_<step>_<tag>[_<stamp>][.<ext>].
    std::string name(std::string_view fileTag, std::string_view ext = {}) const;
    // Plan-relative path of one of this step's own files.
    std::string own(std::string_view fileTag, std::string_view ext = {}) const;
    // Plan-relative path of a file name inside this step's directory.
    std::string fromOwn(std::string_view fileName) const;

    // ---- inputs
    // The port has a value with at least one path.
    bool has(std::string_view port) const;
    // The port's value, or nullptr.
    const PortValue* value(std::string_view port) const;
    // `path` (plan-relative or absolute) as seen from this step's directory (posixpath.relpath);
    // absolute and empty paths unchanged.
    std::string rel(std::string_view path) const;
    // rel() of the port's first path, "" when it has none.
    std::string inp(std::string_view port) const;
    // rel() of each of the port's paths (empty without a value).
    std::vector<std::string> inps(std::string_view port) const;
    // The port value's data (an empty table without a value).
    const core::Table& data(std::string_view port) const;
    // `path` joined to the plan directory when relative (unchanged without a plan directory).
    std::string abspath(std::string_view path) const;
    // Absolute path of the port's first file when it exists now as a regular file, else "".
    std::string existing(std::string_view port) const;
    // The source label of the port's value ("" without a value).
    std::string sourceLabel(std::string_view port) const;

    // ---- outputs
    // MDATK 0.1.4 StepContext.consumers: the steps that read any of this step's outputs, or output `port`
    // (Lua: ctx.consumers([port])).
    std::vector<Consumer> consumers() const { return feeds; }
    std::vector<Consumer> consumers(std::string_view port) const;
};

// ---- generators --------------------------------------------------------------------------------

// The behaviour of a step type (base.Tool without the schema, which is core::StepType). Every call
// gets the normalised settings (StepType::normalise). check, outputValues and generate may throw
// any std::exception: the plan reports it as the step's error "internal error while checking this
// step: <what()>" (check / outputValues) or skips the step's files with that reason (generate).
// Implementations must be usable from several threads at once when the plan is (const calls only).
class Generator {
public:
    // A generator of the built-in step type `stepType` (its schema is core's).
    explicit Generator(std::string stepType);
    // A generator that brings its own schema (a user step, a test's step type): `schema` must be set.
    explicit Generator(std::shared_ptr<const core::StepType> schema);
    // Either of the above: `schema` null for a built-in step type, else its name must be `stepType`.
    Generator(std::string stepType, std::shared_ptr<const core::StepType> schema);
    virtual ~Generator();
    Generator(const Generator&) = delete;
    Generator& operator=(const Generator&) = delete;

    // The step type's name (core::StepType::name) this generator implements.
    const std::string& name() const { return m_name; }
    // The step type's schema: its own, else core::stepType(name()) (throws std::out_of_range when
    // core has none). The reference stays valid as long as the generator lives.
    const core::StepType& type() const;
    // The schema the generator brings (nullptr for a built-in step type).
    const std::shared_ptr<const core::StepType>& ownType() const { return m_ownType; }

    // Tool.input_ports / output_ports: the step type's ports for these settings. Default: the
    // schema's ports.
    virtual std::vector<core::Port> inputPorts(const core::Table& settings) const;
    virtual std::vector<core::Port> outputPorts(const core::Table& settings) const;
    // Tool.check: problems of the settings and inputs. Default: none.
    virtual std::vector<Issue> check(const core::Table& settings, const StepContext& ctx) const;
    // Tool.output_values: the files the step's outputs will be, by output port. Default: none.
    virtual PortValues outputValues(const core::Table& settings, const StepContext& ctx) const;
    // Tool.generate: the step's files. Default: none.
    virtual std::vector<GeneratedFile> generate(const core::Table& settings, const StepContext& ctx) const;
    // Tool.describe: the short text on the planner box. Default: the description up to its first
    // ".", as MDATK's description.split(".")[0].
    virtual std::string describe(const core::Table& settings) const;
    // Tool.resources: ids of the programs, force fields and parameter sets these settings use
    // (core::citations resource ids). Default: none.
    virtual std::vector<std::string> resources(const core::Table& settings) const;

private:
    std::string m_name;
    std::shared_ptr<const core::StepType> m_ownType;
};

// Generators by step type name, and the step types they make known: one registry per open project
// (the built-in generators, shared by every registry, and the project's user steps; DIFFERENCES
// US-01). The plan, the graph edits and the commands look generators and step types up here; tests
// build their own registry of stubs. A registry is not synchronised: build it, then share it const.
// Copying a registry shares its generators. Every pointer it hands out stays valid while the
// registry, a copy of it, or a Plan resolved with it lives (plans hold the generators they use).
class Generators {
public:
    // Adds `generator`. One without a schema of its own replaces a generator of the same name (the
    // step type is core's built-in). One with its own schema (Generator::ownType) adds that step type
    // to this registry alone, and throws std::invalid_argument as core::StepTypeSet::add for the name
    // of a built-in or of a step type added before ("bad or duplicate tool name 'x'") or duplicate
    // option keys.
    void add(std::shared_ptr<const Generator> generator);
    // The generator of step type `name`, or nullptr.
    const Generator* find(std::string_view name) const;
    std::shared_ptr<const Generator> findShared(std::string_view name) const;
    // The names, in the order they were first added.
    std::vector<std::string> names() const;

    // The step types this registry knows: core's built-ins and those its generators bring.
    const core::StepTypeSet& types() const { return m_types; }
    // types().find(name): the step type `name`, or nullptr.
    const core::StepType* findType(std::string_view name) const { return m_types.find(name); }
    // types().at(name): throws std::out_of_range("unknown step type 'x' (known: ...)").
    const core::StepType& type(std::string_view name) const { return m_types.at(name); }

private:
    std::vector<std::shared_ptr<const Generator>> m_generators;
    core::StepTypeSet m_types;
};

// The program's default registry, used where no registry is given (empty unless a program fills
// it at start-up, before any plan is resolved; not synchronised). User steps belong in a project's
// own registry (workflow::lua::ProjectSteps), never here.
Generators& generators();

}  // namespace mdbridge::workflow
