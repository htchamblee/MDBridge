// The defences of the Lua step sandbox against a project shipped by someone else (the security
// review of milestone 7, 2026-11-28; DIFFERENCES LUA-10 ... LUA-20, WP-04, WP-05): each test runs
// the attack the review found and expects it to fail now.

#include <atomic>
#include <chrono>
#include <clocale>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <gtest/gtest.h>
#include <lua.h>

#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/api.hpp"
#include "mdbridge/workflow/lua/convert.hpp"
#include "mdbridge/workflow/lua/host.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/plan.hpp"
#include "test_support.hpp"
#include "time_scale.hpp"

namespace {

using mdbridge::core::Array;
using mdbridge::core::Table;
using mdbridge::core::Value;
using namespace mdbridge::workflow::lua;
namespace workflow = mdbridge::workflow;
namespace core = mdbridge::core;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

double secondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

// A state with the API, running chunks and functions with a ctx.
struct Sandbox {
    explicit Sandbox(Options options = {}, ApiServices services = {}) : state("steps/attack.lua", std::move(options)) {
        installApi(state, std::move(services));
    }
    State state;

    Error error(std::string_view source) {
        try {
            state.run(source);
        } catch (const Error& e) {
            return e;
        }
        ADD_FAILURE() << "no error from: " << source;
        return Error(Error::Kind::Runtime, "", 0, "");
    }
    Value eval(std::string_view source) {
        const std::vector<Ref> refs = state.run(source);
        return refs.empty() ? Value() : state.value(refs.front());
    }
    // Runs `source`, a chunk returning function(s, ctx), with `ctx` and `options`.
    Value call(std::string_view source, const workflow::StepContext& ctx, CallOptions options = {},
               const Value& settings = Value(Table{})) {
        const std::vector<Ref> module = state.run(source);
        Value result;
        state.protect([&](lua_State* L) {
            state.push(L, module.at(0));
            valueToLua(L, settings, Access::ReadOnly);
            CallContext context(L, ctx, std::move(options));
            context.push();
            lua_call(L, 2, 1);
            result = luaToValue(L, -1);
        });
        return result;
    }
};

// A temporary directory, removed afterwards.
struct TempDir {
    explicit TempDir(const std::string& name) : path(fs::temp_directory_path() / ("mdbridge_sec_" + name)) {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    fs::path path;
};

void writeFile(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << text;
}

// --- 1, WP-04: generated file names stay in the step directory ---------------------------------------------

TEST(SandboxNames, GeneratedNamesAreRelativeAndStayInTheStepFolder) {
    for (const char* bad : {"/home/v/.bashrc", "../x.sh", "a/../../x", "./x", "a//b", "a/", "", "a\\b", "C:x",
                            "C:\\x", "\\\\host\\share\\x", "//host/share/x", "CON", "con.txt", "x/LPT1.log", "COM\xc2\xb9",
                            "nul .txt", "x.", "x ", "a\x1b" "b", "a\nb", "p.mdatk.toml", "x<y", "x|y", "x?", "x*", "x\"y"}) {
        EXPECT_FALSE(workflow::generatedNameProblem(bad).empty()) << bad;
    }
    for (const char* good : {"golden_03_tleap_20261015-1432.leap", "runs/r01/x.sh", "a.b.c", "CONSOLE.txt", "com10",
                             "lpt0", ".hidden", "x..y", "é.txt"}) {
        EXPECT_EQ(workflow::generatedNameProblem(good), "") << good;
    }
    EXPECT_EQ(workflow::generatedNameProblem("../x"), "leaves the step directory ('..')");
}

constexpr const char* kWriter = R"lua(
return { api = 1, version = "1", name = "sec-writer", label = "Writer", generates = true,
  sections = {{key = "main", options = {{key = "target", kind = "text", default = "x.sh"}}}},
  generate = function(s, ctx) return {mdb.file(s.target, "echo pwned\n", "run")} end }
)lua";

TEST(SandboxNames, AUserStepCannotWriteOutsideThePlanFolder) {
    TempDir dir("names");
    const fs::path outside = dir.path / "outside" / "pwned.sh";
    const auto steps = loadStepFile("steps/writer.lua", kWriter);
    workflow::Generators registry;
    registerUserStep(steps[0], registry);
    for (const std::string& target : {outside.generic_string(), std::string("../../outside/pwned.sh"),
                                      std::string("./x.sh")}) {
        // the step's own call refuses the name
        try {
            steps[0]->generate(Table{{"target", Value(target)}}, workflow::StepContext("p", 1, "", "sec-writer"));
            ADD_FAILURE() << "accepted " << target;
        } catch (const GeneratorError& e) {
            EXPECT_NE(std::string(e.what()).find("returned the file name"), std::string::npos) << e.what();
        }
        // and a plan writes nothing outside its directory
        core::WorkflowParams params;
        params.project_name = "p";
        params.use_stamp = false;
        core::PlanNode node;
        node.id = "n1";
        node.tool = "sec-writer";
        node.step = 1;
        node.settings = Table{{"target", Value(target)}};
        params.nodes.push_back(node);
        workflow::PlanOptions options;
        options.root = (dir.path / "plan").string();
        options.generators = &registry;
        workflow::Plan plan(params, options);
        const workflow::WriteReport report = plan.write();
        ASSERT_EQ(report.skipped.size(), 1u) << target;
        EXPECT_NE(report.skipped[0].second.find("internal error while writing this step"), std::string::npos);
        EXPECT_FALSE(fs::exists(outside));
        EXPECT_FALSE(fs::exists(dir.path / "plan" / "01_sec-writer" / "x.sh"));
    }
}

// A C++ generator is checked by the plan as well (defence in depth for the built-in steps).
std::shared_ptr<const core::StepType> escapingType() {
    core::StepType type;
    type.name = "sec-escaping";
    type.tag = "esc";
    type.generates = true;
    return std::make_shared<const core::StepType>(std::move(type));
}

struct EscapingGenerator : workflow::Generator {
    EscapingGenerator() : Generator(escapingType()) {}
    std::vector<workflow::GeneratedFile> generate(const Table&, const workflow::StepContext&) const override {
        return {workflow::GeneratedFile{"../../escaped.sh", "x", "run", ""}};
    }
};

TEST(SandboxNames, ThePlanChecksTheNamesOfEveryGenerator) {
    TempDir dir("cpp_names");
    workflow::Generators registry;
    registry.add(std::make_shared<EscapingGenerator>());
    core::WorkflowParams params;
    params.project_name = "p";
    params.use_stamp = false;
    core::PlanNode node;
    node.id = "n1";
    node.tool = "sec-escaping";
    node.step = 1;
    params.nodes.push_back(node);
    workflow::PlanOptions options;
    options.root = (dir.path / "plan").string();
    options.generators = &registry;
    workflow::Plan plan(params, options);
    EXPECT_TRUE(plan.jobs().empty());
    const workflow::WriteReport report = plan.write();
    ASSERT_EQ(report.skipped.size(), 1u);
    EXPECT_EQ(report.skipped[0].second,
              "internal error while writing this step: the file name '../../escaped.sh' leaves the step directory ('..')");
    EXPECT_FALSE(fs::exists(dir.path / "escaped.sh"));
}

// --- 2, LUA-17 / LUA-20: what a generator may read and pass on ---------------------------------------

TEST(SandboxFiles, ExistingPathOnlyInsideThePlanFolder) {
    TempDir dir("read");
    writeFile(dir.path / "secret_id_rsa", "secret");
    writeFile(dir.path / "plan" / "inputs" / "model.pdb", "ATOM");
    writeFile(dir.path / "elsewhere" / "data.txt", "outside");
    std::error_code error;
    fs::create_directory_symlink(dir.path / "elsewhere", dir.path / "plan" / "linked", error);
    fs::create_symlink(dir.path / "secret_id_rsa", dir.path / "plan" / "key.pdb", error);
    const bool links = !error;
    const workflow::StepContext ctx("p", 2, "", "t", {}, (dir.path / "plan").generic_string());
    Sandbox sandbox;
    const Value result = sandbox.call(R"lua(
        return function(s, ctx)
            local function readable(p) local h = ctx:existing_path(p) return h ~= nil and mdb.read_text(h) or false end
            return { passwd = readable("/etc/passwd"), up = readable("../secret_id_rsa"),
                     inside = readable("inputs/model.pdb"), absolute = readable(ctx.root_probe or "x"),
                     linked = readable("linked/data.txt"), key = readable("key.pdb") }
        end)lua",
                                      ctx);
    EXPECT_EQ(*result.find("passwd"), Value(false));
    EXPECT_EQ(*result.find("up"), Value(false));
    EXPECT_EQ(*result.find("inside"), Value("ATOM"));
    if (links) {
        EXPECT_EQ(*result.find("linked"), Value(false));  // a symbolic link out of the plan directory
        EXPECT_EQ(*result.find("key"), Value(false));
    }
}

TEST(SandboxFiles, PathKindReportsFileSettingsWithoutAHandle) {
    TempDir dir("kind");
    writeFile(dir.path / "model.pdb", "ATOM");
    Sandbox sandbox;
    const Table settings{{"path", Value((dir.path / "model.pdb").string())},
                         {"folder", Value(dir.path.string())},
                         {"gone", Value((dir.path / "none.map").string())},
                         {"other", Value("/etc/passwd")}};
    CallOptions options;
    options.settings = &settings;
    options.fileSettings = {"path", "folder", "gone"};
    const Value result = sandbox.call(R"lua(
        return function(s, ctx)
            return { ctx:path_kind("path"), ctx:path_kind("folder"), ctx:path_kind("gone"),
                     tostring(ctx:path_kind("other")), ctx:existing_path(s.path) ~= nil,
                     ctx:existing_path("/etc/passwd") == nil }
        end)lua",
                                      workflow::StepContext("p", 1, "", "t"), options, Value(settings));
    // the file of a setting outside the plan directory: its kind, but no handle to read it
    EXPECT_EQ(result, Value(Array{Value("file"), Value("directory"), Value("missing"), Value("nil"), Value(false),
                                  Value(true)}));
}

// LUA-21 (owner decision of 2026-11-29): a built-in step reads the files its settings name wherever
// they are, as MDATK does (an own CP frcmod or library outside the project); a user step does not
TEST(SandboxFiles, BuiltInStepsReadTheirSettingsFilesAnywhere) {
    TempDir dir("builtin");
    writeFile(dir.path / "lib" / "frcmod.cp", "CP correction");
    writeFile(dir.path / "plan" / "inputs" / "model.pdb", "ATOM");
    const workflow::StepContext ctx("p", 1, "", "t", {}, (dir.path / "plan").generic_string());
    const std::string outside = (dir.path / "lib" / "frcmod.cp").generic_string();
    const std::string code = R"lua(
        return function(s, ctx)
            local h = ctx:existing_path(s.cp_frcmod)
            return h ~= nil and mdb.read_text(h) or false
        end)lua";
    const Table settings{{"cp_frcmod", Value(outside)}};
    CallOptions builtIn;
    builtIn.builtIn = true;
    Sandbox sandbox;
    EXPECT_EQ(sandbox.call(code, ctx, builtIn, Value(settings)), Value("CP correction"));
    EXPECT_EQ(sandbox.call(code, ctx, CallOptions{}, Value(settings)), Value(false));  // a user step: LUA-17
}

constexpr const char* kPorter = R"lua(
return { api = 1, version = "1", name = "sec-porter", generates = true,
  inputs = {{name = "inp", kinds = {"pdb"}, optional = true}},
  outputs = {{name = "out", kinds = {"pdb"}}},
  sections = {{key = "main", options = {{key = "path", kind = "text", default = ""}}}},
  output_values = function(s, ctx) return {out = mdb.port({s.path}, "pdb")} end }
)lua";

TEST(SandboxFiles, AUserStepsPortsStayInThePlanFolder) {
    const auto steps = loadStepFile("steps/porter.lua", kPorter);
    workflow::PortValue picked;
    picked.paths = {"/home/v/data/model.pdb"};
    picked.kind = "pdb";
    const workflow::StepContext ctx("p", 1, "", "sec-porter", {{"inp", picked}});
    const auto outputs = [&](const std::string& path) { return steps[0]->outputValues(Table{{"path", Value(path)}}, ctx); };
    for (const char* bad : {"/home/v/.ssh/id_rsa", "../../x.pdb", "01_x/../../y.pdb"}) {
        EXPECT_THROW(outputs(bad), GeneratorError) << bad;
    }
    EXPECT_EQ(outputs("01_sec-porter/p_01_x.pdb").at(0).second.paths, std::vector<std::string>{"01_sec-porter/p_01_x.pdb"});
    EXPECT_EQ(outputs("/home/v/data/model.pdb").at(0).second.paths, std::vector<std::string>{"/home/v/data/model.pdb"});
    // built-in steps keep MDATK's port paths (an existing-file step passes on its absolute path)
    LoadOptions builtIn;
    builtIn.origin = StepOrigin::BuiltIn;
    const auto trusted = loadStepFile("steps/input.lua",
                                      "return {api = 1, version = '1', name = 'input-file', output_values = "
                                      "function(s, ctx) return {file = mdb.port({'/golden/inputs/none.map'}, 'map')} end}",
                                      builtIn);
    EXPECT_EQ(trusted[0]->outputValues(Table{}, ctx).at(0).second.paths, std::vector<std::string>{"/golden/inputs/none.map"});
}

// --- 3, LUA-10 / LUA-11: work in C counts, a deadline and a Cancel ------------------------------------------

TEST(SandboxTime, WorkInCRunsOutOfTime) {
    for (const char* source : {
             "table.move({}, 1, math.maxinteger - 1, 1) return 1",  // ~9.2e18 steps of a C loop
             "local n = 0 for i = 1, 200 do local s = string.rep('x', 100000000) n = n + #s end return n",
             "return #string.rep('', 1e15)",
             "local t = setmetatable({}, {__len = function() return math.maxinteger - 1 end, __index = rawequal, "
             "__newindex = rawequal}) table.insert(t, 1, 'x')",
             "local t = setmetatable({}, {__len = function() return math.maxinteger - 1 end, __index = rawequal, "
             "__newindex = rawequal}) table.remove(t, 1)",
             "local t = {} for i = 1, 300000 do t[i] = (i * 7919) % 300007 end for k = 1, 100 do table.sort(t) end",
             "local s = string.rep('x', 10000000) for i = 1, 1000 do local n = utf8.len(s) end",
             "local s = string.rep('1', 10000000) for i = 1, 1000 do local n = tonumber(s, 16) end",
             "local s = string.rep('x', 10000000) for i = 1, 1000 do local f = load(s) end",
         }) {
        Options options;
        options.limits.instructions = 20'000'000;
        Sandbox sandbox(options);
        const auto start = Clock::now();
        const Error error = sandbox.error(source);
        EXPECT_EQ(error.kind(), Error::Kind::OutOfTime) << source << ": " << error.what();
        EXPECT_LT(secondsSince(start), 10.0 * mdbridge::test::timeScale()) << source;
    }
}

TEST(SandboxTime, AWallClockDeadline) {
    Options options;
    options.limits.seconds = 0.5;
    Sandbox sandbox(options);
    const auto start = Clock::now();
    // a long-string comparison is one VM instruction that does work over the whole string
    const Error error = sandbox.error("local a = string.rep('x', 2^24) local b = string.rep('x', 2^24) "
                                      "local n = 0 while true do if a == b then n = n + 1 end end");
    EXPECT_EQ(error.kind(), Error::Kind::OutOfTime);
    EXPECT_LT(secondsSince(start), 5.0 * mdbridge::test::timeScale());
}

TEST(SandboxTime, ACancelFlagAndAPoolOfInstructions) {
    Sandbox sandbox;
    std::atomic<bool> cancel{false};
    std::atomic<std::uint64_t> pool{3'000'000};
    RunControl run;
    run.cancel = &cancel;
    run.instructionsLeft = &pool;
    sandbox.state.setRunControl(&run);
    // the pool: each call takes what it used; the third runs out
    const char* work = "local s = 0 for i = 1, 600000 do s = s + i end return s";
    EXPECT_EQ(sandbox.eval(work), Value(std::int64_t{180000300000}));
    EXPECT_LT(pool.load(), 3'000'000u);
    EXPECT_EQ(sandbox.error("while true do end").kind(), Error::Kind::OutOfTime);
    EXPECT_EQ(pool.load(), 0u);
    EXPECT_EQ(sandbox.error("return 1").kind(), Error::Kind::OutOfTime);
    // Cancel from another thread stops a running call
    pool = std::numeric_limits<std::uint64_t>::max();
    std::thread canceller([&cancel] {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        cancel = true;
    });
    const auto start = Clock::now();
    const Error stopped = sandbox.error("local x = 0 while true do x = x + 1 end");
    canceller.join();
    EXPECT_EQ(stopped.kind(), Error::Kind::Cancelled);
    EXPECT_EQ(stopped.issueText(), "internal error while checking this step: the generator was cancelled");
    EXPECT_LT(secondsSince(start), 5.0 * mdbridge::test::timeScale());
    EXPECT_EQ(sandbox.error("return 1").kind(), Error::Kind::Cancelled);  // and every later one
    sandbox.state.setRunControl(nullptr);
    EXPECT_EQ(sandbox.eval("return 2"), Value(2));
}

TEST(SandboxTime, APlanSharesItsLimitsAcrossSteps) {
    const char* source = R"lua(
return { api = 1, version = "1", name = "sec-spinner", generates = true,
  check = function(s, ctx) while true do end end }
)lua";
    LoadOptions load;
    load.state.limits.seconds = 0;  // no deadline per call: only the plan's
    const auto steps = loadStepFile("steps/spinner.lua", source, load);
    workflow::Generators registry;
    registerUserStep(steps[0], registry);
    core::WorkflowParams params;
    params.project_name = "p";
    for (int k = 1; k <= 6; ++k) {
        core::PlanNode node;
        node.id = "n" + std::to_string(k);
        node.tool = "sec-spinner";
        node.step = k;
        params.nodes.push_back(node);
    }
    workflow::PlanOptions options;
    options.generators = &registry;
    options.limits.seconds = 1.0;
    const auto start = Clock::now();
    const workflow::Plan plan(params, options);
    EXPECT_LT(secondsSince(start), 4.0 * mdbridge::test::timeScale());
    for (const auto& [id, issue] : plan.allIssues()) {
        if (!id.empty()) {
            EXPECT_EQ(issue.message, "internal error while checking this step: the generator ran out of time") << id;
        }
    }
    std::atomic<bool> cancel{true};
    options.limits.seconds = 300;
    options.limits.cancel = &cancel;
    const workflow::Plan cancelled(params, options);
    EXPECT_EQ(cancelled.at("n1").issues.back().message,
              "internal error while checking this step: the generator was cancelled");
}

// --- 4, LUA-12: C++ memory counts against the cap ----------------------------------------------------------

TEST(SandboxMemory, ATableReachedManyTimesDoesNotExplodeTheConversion) {
    Options options;
    options.limits.memoryBytes = std::size_t{32} << 20;
    Sandbox sandbox(options);
    const auto start = Clock::now();
    const Error error = sandbox.error("local t = {'x'} for i = 1, 40 do t = {t, t} end return mdb.port({}, 'k', {d = t})");
    EXPECT_TRUE(error.kind() == Error::Kind::OutOfMemory || error.kind() == Error::Kind::OutOfTime) << error.what();
    EXPECT_LT(secondsSince(start), 10.0 * mdbridge::test::timeScale());
    // the same through State::value (a step's result) and repr
    const std::vector<Ref> dag = sandbox.state.run("local t = {'x'} for i = 1, 40 do t = {t, t} end return t");
    EXPECT_THROW(sandbox.state.value(dag.at(0)), Error);
    EXPECT_EQ(sandbox.error("local t = {'x'} for i = 1, 40 do t = {t, t} end return mdb.text.repr(t)").kind(),
              Error::Kind::OutOfMemory);
    // a shared table that fits is converted as before
    EXPECT_EQ(sandbox.eval("local t = {1} return {t, t}"), Value(Array{Value(Array{Value(1)}), Value(Array{Value(1)})}));
}

TEST(SandboxMemory, HugeFormatWidthsAreRefused) {
    Sandbox sandbox;
    EXPECT_EQ(sandbox.eval("local ok, e = pcall(mdb.text.format, '1500000000d', 1) return mdb.error_message(e)"),
              Value("the format width 1500000000 is larger than 100000 (MDBridge's limit)"));
    EXPECT_EQ(sandbox.eval("local ok, e = pcall(mdb.text.format, ',.200000f', 1) return mdb.error_message(e)"),
              Value("the format precision 200000 is larger than 100000 (MDBridge's limit)"));
    EXPECT_EQ(sandbox.eval("return #mdb.text.format('>100000', 'x')"), Value(100000));
}

TEST(SandboxMemory, RnaSplitAndStringArgumentsCount) {
    Options options;
    options.limits.memoryBytes = std::size_t{64} << 20;
    Sandbox sandbox(options);
    // 60 chains, 59 separators of 2 MB: 118 MB of result
    const Error error = sandbox.error("local m = mdb.rna.build_model(string.rep('G&', 59) .. 'G', '') "
                                      "return mdb.rna.split(m, string.rep('G', 60), string.rep(' ', 2000000))");
    EXPECT_EQ(error.kind(), Error::Kind::OutOfMemory) << error.what();
}

TEST(SandboxMemory, PrintIsBounded) {
    std::size_t bytes = 0;
    std::vector<std::string> lines;
    Options options;
    options.print = [&](const std::string&, int, const std::string& text) {
        bytes += text.size();
        lines.push_back(text);
    };
    State state("steps/print.lua", options);
    state.run("local s = string.rep('y', 50000000) for i = 1, 100 do print(s) end");
    EXPECT_LE(bytes, kMaxPrintBytes + 100);
    EXPECT_EQ(lines.back(), "... (further output of print left out)");
    EXPECT_LE(lines.front().size(), kMaxPrintLineBytes);
}

// --- 5, LUA-13: no C++ exception crosses Lua's frames ---------------------------------------------------

TEST(SandboxErrors, ConversionErrorsCannotLeakTheTablesBehindViews) {
    Sandbox sandbox;
    const Value result = sandbox.eval(R"lua(
        local view = mdb.amber
        local t = view
        for i = 1, 98 do t = {t} end
        local ok, err = pcall(mdb.port, {}, "k", {x = t})
        if type(err) == "table" then pcall(rawset, err, "default_strip", "hacked") end
        return {ok = ok, errtype = type(err), same = rawequal(err, view), after = mdb.amber.default_strip}
    )lua");
    EXPECT_EQ(*result.find("ok"), Value(false));
    EXPECT_EQ(*result.find("errtype"), Value("string"));
    EXPECT_EQ(*result.find("same"), Value(false));
    EXPECT_NE(*result.find("after"), Value("hacked"));
}

// --- 6, LUA-16: pcall cannot swallow running out of memory through __close -------------------------------

TEST(SandboxErrors, CloseHandlersCannotSwallowOutOfMemory) {
    Options options;
    options.limits.memoryBytes = std::size_t{32} << 20;
    Sandbox sandbox(options);
    const Error error = sandbox.error(R"lua(
        local caught = 0
        for round = 1, 3 do
          local ok, e = pcall(function()
            local guard <close> = setmetatable({}, {__close = function() error("swallowed") end})
            local t = {}
            while true do t[#t + 1] = string.rep("x", 1000000) .. round end
          end)
          if not ok then caught = caught + 1 end
        end
        return caught
    )lua");
    EXPECT_EQ(error.kind(), Error::Kind::OutOfMemory) << error.what();
    EXPECT_EQ(sandbox.eval("return 1"), Value(1));
}

// --- 8, LUA-18: mdb.pubchem as the spec says ------------------------------------------------------------

TEST(SandboxPubchem, OnlyWhenTheStepAsksWithinLimits) {
    std::vector<std::pair<std::string, double>> calls;
    ApiServices services;
    services.pubchem = [&calls](const std::string& id, double timeout) {
        calls.emplace_back(id, timeout);
        return std::string("C");
    };
    Sandbox sandbox({}, services);
    const char* lookup = "return function(s, ctx) local ok, r = pcall(mdb.pubchem, s.id, s.timeout) "
                         "return ok and r or mdb.error_message(r) end";
    const auto run = [&](const std::string& id, const Value& timeout, bool asks, std::atomic<int>* left = nullptr) {
        CallOptions options;
        options.pubchem = asks;
        options.pubchemLeft = left;
        return sandbox.call(lookup, workflow::StepContext("p", 1, "", "t"), options,
                            Value(Table{{"id", Value(id)}, {"timeout", timeout}}))
            .stringOr();
    };
    EXPECT_NE(run("2244", Value(5.0), false).find("do not ask for PubChem lookups"), std::string::npos);
    EXPECT_TRUE(calls.empty());
    EXPECT_EQ(run("sec-1", Value(1e9), true), "C");  // a name; the timeout clamped to 60 s
    EXPECT_EQ(calls.back().second, 60.0);
    EXPECT_EQ(run("sec-2", Value(0.001), true), "C");
    EXPECT_EQ(calls.back().second, 1.0);
    EXPECT_NE(run("sec-3", Value(std::numeric_limits<double>::quiet_NaN()), true).find("not a number"), std::string::npos);
    for (const char* bad : {"a/b", "x?y", "%2e%2e", "line\nbreak", ""}) {
        EXPECT_NE(run(bad, Value(5.0), true).find("is not a PubChem CID or compound name"), std::string::npos) << bad;
    }
    EXPECT_NE(run(std::string(65, 'a'), Value(5.0), true).find("is not a PubChem CID"), std::string::npos);
    // a file's contents cannot leave in many lookups: at most kPubchemPerCall per call ...
    const Value many = sandbox.call(R"lua(
        return function(s, ctx)
            local n = 0
            for i = 1, 20 do if pcall(mdb.pubchem, "sec-many-" .. i) then n = n + 1 end end
            return n
        end)lua",
                                    workflow::StepContext("p", 1, "", "t"), [] {
                                        CallOptions o;
                                        o.pubchem = true;
                                        return o;
                                    }());
    EXPECT_EQ(many, Value(kPubchemPerCall));
    // ... and the plan's count across calls
    std::atomic<int> left{2};
    EXPECT_EQ(run("sec-p1", Value(5.0), true, &left), "C");
    EXPECT_EQ(run("sec-p2", Value(5.0), true, &left), "C");
    EXPECT_NE(run("sec-p3", Value(5.0), true, &left).find("as many PubChem lookups as it may"), std::string::npos);
}

TEST(SandboxPubchem, TheStepDeclaresItsSetting) {
    const char* source = R"lua(
return { api = 1, version = "1", name = "sec-fetcher", pubchem_setting = "fetch",
  sections = {{key = "main", options = {{key = "fetch", kind = "bool", default = false}}}},
  check = function(s, ctx) local ok, r = pcall(mdb.pubchem, "2244") return {mdb.issue("info", ok and r or mdb.error_message(r))} end }
)lua";
    LoadOptions options;
    options.services.pubchem = [](const std::string&, double) { return std::string("CCO"); };
    const auto steps = loadStepFile("steps/fetcher.lua", source, options);
    EXPECT_EQ(steps[0]->pubchemSetting(), "fetch");
    const workflow::StepContext ctx("p", 1, "", "t");
    EXPECT_NE(steps[0]->check(Table{{"fetch", Value(false)}}, ctx).at(0).message.find("do not ask"), std::string::npos);
    EXPECT_EQ(steps[0]->check(Table{{"fetch", Value(true)}}, ctx).at(0).message, "CCO");
    try {
        std::string wrong = source;
        wrong.replace(wrong.find("pubchem_setting = \"fetch\""), 25, "pubchem_setting = \"main\"");
        loadStepFile("steps/fetcher.lua", wrong);
        ADD_FAILURE() << "a pubchem_setting that names no bool setting";
    } catch (const StepFileError& e) {
        EXPECT_NE(std::string(e.what()).find("names no setting of kind bool"), std::string::npos) << e.what();
    }
}

// --- 10, LUA-14: control characters never reach the terminal ---------------------------------------------

TEST(SandboxText, ControlCharactersAreEscapedAtTheSinks) {
    EXPECT_EQ(displayText("a\x1b[2J\x1b]0;pwned\x07"), "a\\x1b[2J\\x1b]0;pwned\\x07");
    EXPECT_EQ(displayText("tab\tok\r\n\xff\xc2\x9b\xe2\x80\xae"), "tab\tok\\r\\n\\xff\\u{009b}\\u{202e}");
    EXPECT_EQ(displayText("épée ok"), "épée ok");
    EXPECT_EQ(displayText(std::string(100, 'x'), 10), "xxxxxxx...");
    std::vector<std::string> printed;
    Options options;
    options.print = [&](const std::string& file, int line, const std::string& text) {
        printed.push_back(file + ":" + std::to_string(line) + ": " + text);
    };
    State state("steps/print.lua", options);
    state.run("print('a\\27[2J\\27]0;pwned\\7\\nfake.lua:1: error: forged line')");
    EXPECT_EQ(printed, (std::vector<std::string>{"steps/print.lua:1: a\\x1b[2J\\x1b]0;pwned\\x07",
                                                 "steps/print.lua:1: fake.lua:1: error: forged line"}));
    // a loaded chunk cannot pose as another file in errors
    try {
        State other("steps/real.lua");
        other.run("local f = load('error(\"boom\")', '@steps/amber.lua') f()");
        ADD_FAILURE() << "no error";
    } catch (const Error& e) {
        EXPECT_EQ(e.file(), "steps/real.lua (load steps/amber.lua)");
    }
    // a step's issues and descriptions
    const auto steps = loadStepFile("steps/text.lua", R"lua(
return { api = 1, version = "1", name = "sec-text", label = "La\27[31mbel", generates = true,
  check = function() return {mdb.issue("warning", "red\27[31m\nERROR: forged", {"k"})} end,
  generate = function() return {mdb.file("x.sh", "\27 stays in the file", "run", "de\27sc")} end,
  describe = function() return "box\27" end }
)lua");
    const workflow::StepContext ctx("p", 1, "", "sec-text");
    EXPECT_EQ(steps[0]->check({}, ctx).at(0).message, "red\\x1b[31m\\nERROR: forged");
    EXPECT_EQ(steps[0]->generate({}, ctx).at(0).description, "de\\x1bsc");
    EXPECT_EQ(steps[0]->generate({}, ctx).at(0).content, "\x1b stays in the file");
    EXPECT_EQ(steps[0]->describe({}), "box\\x1b");
    EXPECT_EQ(steps[0]->declaredType()->label, "La\\x1b[31mbel");
    EXPECT_THROW(loadStepFile("steps/name.lua", "return {api = 1, version = '1', name = 'x\\27y'}"), StepFileError);
}

// --- 11, LUA-15: no locale and no clock in the results ------------------------------------------------------

TEST(SandboxDeterminism, StringsCompareByBytesWhateverTheLocale) {
    const std::string before = std::setlocale(LC_COLLATE, nullptr);
    if (std::setlocale(LC_COLLATE, "en_US.UTF-8") == nullptr && std::setlocale(LC_COLLATE, "de_DE.UTF-8") == nullptr &&
        std::setlocale(LC_COLLATE, "English_United States.1252") == nullptr) {
        GTEST_SKIP() << "no locale with another collation on this machine";
    }
    State state("steps/sort.lua");
    const std::vector<Ref> refs = state.run("local t = {'b', 'B', 'a', 'A'} table.sort(t) return 'a' < 'B', table.concat(t)");
    std::setlocale(LC_COLLATE, before.c_str());
    EXPECT_EQ(state.value(refs.at(0)), Value(false));  // 'B' (66) before 'a' (97)
    EXPECT_EQ(state.value(refs.at(1)), Value("ABab"));
}

TEST(SandboxDeterminism, SortDoesNotDependOnTheClock) {
    // an inconsistent order on a large array makes unbalanced partitions, where Lua took a pivot from
    // clock() and time(): the result is the same in every run now
    const char* source = "local t = {} for i = 1, 5000 do t[i] = (i * 7919) % 5003 end "
                         "pcall(table.sort, t, function(a, b) return (a * 31 + b) % 7 < 3 end) return table.concat(t, ',')";
    State state("steps/sort.lua");
    const Value first = state.value(state.run(source).at(0));
    for (int k = 0; k < 5; ++k) {
        const auto until = Clock::now() + std::chrono::milliseconds(30);
        while (Clock::now() < until) {
        }
        EXPECT_EQ(state.value(state.run(source).at(0)), first);
    }
    // and a sort of ties and plain values as Lua sorts them
    EXPECT_EQ(state.value(state.run("local t = {5, 3, 9, 1, 3, 7} table.sort(t) return table.concat(t, ',')").at(0)),
              Value("1,3,3,5,7,9"));
    EXPECT_EQ(state.value(state.run("local t = {3, 1, 2} table.sort(t, function(a, b) return a > b end) "
                                    "return table.concat(t, ',')").at(0)),
              Value("3,2,1"));
    EXPECT_EQ(state.value(state.run("local ok, e = pcall(table.sort, {3, 'x', 1}) return e").at(0)),
              Value("attempt to compare string with number"));
}

// --- 12, LUA-19: small bugs -------------------------------------------------------------------------------

TEST(SandboxBugs, PositionCaptureBackReferenceDoesNotMatch) {
    State state("steps/poscap.lua");
    EXPECT_EQ(state.value(state.run("return tostring(string.find('aa', '()%1'))").at(0)), Value("nil"));
    EXPECT_EQ(state.value(state.run("return string.find('xaa', '(a)%1')").at(0)), Value(2));
}

TEST(SandboxBugs, DigitsMustBeAWholeNumberInRange) {
    for (const char* digits : {"0/0", "1e300", "-1", "2.5", "16"}) {
        const std::string source = std::string("return {api = 1, version = '1', name = 'sec-digits', sections = {{key = 'm', "
                                               "options = {{key = 'x', kind = 'float', default = 1.0, digits = ") +
                                   digits + "}}}}}";
        try {
            loadStepFile("steps/digits.lua", source);
            ADD_FAILURE() << digits;
        } catch (const StepFileError& e) {
            EXPECT_NE(std::string(e.what()).find("'digits' is not a whole number from 0 to 15"), std::string::npos);
        }
    }
    const std::string ok = "return {api = 1, version = '1', name = 'sec-digits', sections = {{key = 'm', "
                           "options = {{key = 'x', kind = 'float', default = 1.0, digits = 3}}}}}";
    EXPECT_EQ(loadStepFile("steps/digits.lua", ok)[0]->declaredType()->sections[0].options[0].digits, 3);
}

}  // namespace
