// The `workflow` commands beyond the recorded cases of cli_cases.json (Commands.MatchMdatk runs those):
// the counterpart of MDATK's test_workflows.py test_cli_workflow, the restraint dictionaries' PubChem
// lookups through the program's transport (LUA-18), the readers of a step with errors outside the
// selection (WR-01), Ctrl-C during a script (WC-02), the locked edit of `workflow template` (WC-03) and
// Windows, which writes the scripts but does not run them (D12).
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "commands.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/runner.hpp"
#include "pubchem.hpp"
#include "test_support.hpp"

namespace mdbridge {
namespace {

namespace fs = std::filesystem;
using core::Value;
using test::kData;

struct CommandRun {
    int exit = 0;
    std::string out;
    std::string err;
};

// The command line in `folder` (the working directory meanwhile).
CommandRun runIn(const fs::path& folder, const std::vector<std::string>& args, const app::NetworkBackend* network = nullptr) {
    std::vector<const char*> argv{"mdbridge"};
    for (const std::string& a : args) {
        argv.push_back(a.c_str());
    }
    std::ostringstream out;
    std::ostringstream err;
    app::Console console{out, err, false};
    const fs::path previous = fs::current_path();
    fs::current_path(folder);
    CommandRun run;
    try {
        run.exit = app::runCoreCommandLine(static_cast<int>(argv.size()), argv.data(), console, nullptr, network);
    } catch (...) {
        fs::current_path(previous);
        throw;
    }
    fs::current_path(previous);
    run.out = out.str();
    run.err = err.str();
    return run;
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::string generic(const fs::path& p) { return fs::absolute(p).lexically_normal().generic_string(); }

// A project with a plan (cli_parity.py wf_project): nodes (id, tool, step, settings as TOML lines,
// files as TOML lines) and edges (source, output, target, input).
struct Node {
    std::string id, tool;
    int step;
    std::vector<std::string> settings, files;
};
std::string planProject(const std::vector<Node>& nodes, const std::vector<std::vector<std::string>>& edges = {},
                        const std::string& stamp = "20261015-1432") {
    std::string text = "format = \"mdatk-project\"\n\n[workflow]\nproject_name = \"apt1\"\nstamp = \"" + stamp +
                       "\"\nout_dir = \"plan\"\n";
    double x = 40.0;
    for (const Node& n : nodes) {
        text += "\n[[workflow.nodes]]\nid = \"" + n.id + "\"\ntool = \"" + n.tool + "\"\nstep = " + std::to_string(n.step) +
                "\nx = " + std::to_string(x) + "\ny = 40.0\n";
        x += 280.0;
        if (!n.settings.empty()) {
            text += "\n[workflow.nodes.settings]\n";
            for (const std::string& line : n.settings) text += line + "\n";
        }
        if (!n.files.empty()) {
            text += "\n[workflow.nodes.files]\n";
            for (const std::string& line : n.files) text += line + "\n";
        }
    }
    for (const auto& e : edges) {
        text += "\n[[workflow.edges]]\nsource = \"" + e[0] + "\"\noutput = \"" + e[1] + "\"\ntarget = \"" + e[2] +
                "\"\ninput = \"" + e[3] + "\"\n";
    }
    return text;
}

#ifndef _WIN32
// Environment variables set for a while (POSIX: the tests that run scripts).
class ScopedVariable {
public:
    ScopedVariable(const char* name, const std::string& value) : m_name(name) {
        if (const char* old = std::getenv(name)) {
            m_old = old;
        }
        setenv(name, value.c_str(), 1);
    }
    ~ScopedVariable() {
        if (m_old) {
            setenv(m_name.c_str(), m_old->c_str(), 1);
        } else {
            unsetenv(m_name.c_str());
        }
    }
    ScopedVariable(const ScopedVariable&) = delete;
    ScopedVariable& operator=(const ScopedVariable&) = delete;

private:
    std::string m_name;
    std::optional<std::string> m_old;
};
#endif

// ---- MDATK's test_workflows.py ---------------------------------------------------------------------

TEST(WorkflowCommandsMdatk, test_cli_workflow) {
    test::TempDir tmp;
    const fs::path preset = tmp.path() / "p.mdatk.toml";
    ASSERT_EQ(runIn(tmp.path(), {"init", "p.mdatk.toml"}).exit, 0);
    const Value before = core::readProject(preset).settings;
    ASSERT_EQ(runIn(tmp.path(), {"workflow", "template", "amber", "-p", "p.mdatk.toml"}).exit, 0);
    const Value data = core::readProject(preset).settings;
    std::vector<std::string> tools;
    for (const Value& node : *data.find("workflow")->find("nodes")->get<core::Array>()) {
        tools.push_back(node.find("tool")->stringOr());
    }
    EXPECT_EQ(tools, (std::vector<std::string>{"amber-build", "amber-restraints", "amber-md", "mdatk"}));
    EXPECT_EQ(*data.find("inputs"), *before.find("inputs"));  // only the workflow part changed
    EXPECT_EQ(runIn(tmp.path(), {"workflow", "check", "-p", "p.mdatk.toml"}).exit, 1);
    const CommandRun tools_ = runIn(tmp.path(), {"workflow", "tools", "amber-md"});
    EXPECT_EQ(tools_.exit, 0);
    EXPECT_TRUE(contains(tools_.out, "stages.<n>.<key>") && contains(tools_.out, "pmemd.MPI")) << tools_.out;
    const CommandRun gen = runIn(
        tmp.path(), {"workflow", "generate", "amber-md", "-o", "gen", "--step", "4", "--project-name", "apt1", "--stamp",
                     "20261015-1432", "-i", "topology=/x.parm7", "-i", "coordinates=/x.rst7", "-i", "restraints=/x.dist",
                     "--set", "engine=pmemd.MPI", "--set", "stages.5.nstlim=1000", "-q"});
    ASSERT_EQ(gen.exit, 0) << gen.err;
    const Value res = core::parseJson(gen.out, "stdout");
    bool found = false;
    for (const Value& p : *res.find("written")->get<core::Array>()) {
        found = found || p.stringOr().ends_with("apt1_04_prod_20261015-1432.in");
    }
    EXPECT_TRUE(found) << gen.out;
    // os.path.abspath of the plan directory (on Windows in generic form, WP-03)
    EXPECT_EQ(res.find("folder")->stringOr().find('\\'), std::string::npos);
    EXPECT_EQ(fs::canonical(core::pathFromUtf8(res.find("folder")->stringOr())), fs::canonical(tmp.path() / "gen" / "04_amber-md"));
    const std::string prod = test::readFile(tmp.path() / "gen" / "04_amber-md" / "apt1_04_prod_20261015-1432.in");
    EXPECT_TRUE(contains(prod, "nstlim=1000,")) << prod;
    const CommandRun nonsense = runIn(tmp.path(), {"workflow", "generate", "amber-md", "--set", "nonsense=1"});
    EXPECT_EQ(nonsense.exit, 1);
    // WC-01: the hint names MDBridge's command
    EXPECT_EQ(nonsense.err, "error: amber-md has no setting 'nonsense' (see: mdbridge workflow tools amber-md)\n");
    fs::copy_file(kData / "topology" / "demo_dry.parm7", tmp.path() / "demo_dry.parm7");
    const CommandRun dist = runIn(tmp.path(), {"workflow", "restraints", "--top", "demo_dry.parm7", "--sequence",
                                               "GCAUGGCAUCGA UCGAUGCCAUGC", "--dotbracket",
                                               std::string(12, '(') + std::string(12, ')'), "-o", "helix.dist"});
    ASSERT_EQ(dist.exit, 0) << dist.err;
    const std::string text = test::readFile(tmp.path() / "helix.dist");
    std::size_t count = 0;
    for (std::size_t at = text.find("&rst"); at != std::string::npos; at = text.find("&rst", at + 1)) ++count;
    EXPECT_EQ(count, 31u);
    const std::string output = core::parseJson(dist.out, "stdout").find("output")->stringOr();
    EXPECT_EQ(output.find('\\'), std::string::npos);
    EXPECT_EQ(fs::canonical(core::pathFromUtf8(output)), fs::canonical(tmp.path() / "helix.dist"));
}

// ---- PubChem through the program's transport (LUA-18; M6 D7) ----------------------------------------

struct CountingPubchem {
    std::mutex mutex;
    std::vector<std::string> urls;
};

CountingPubchem& counting() {
    static CountingPubchem c;
    return c;
}

app::HttpReply pubchemAnswer(const std::string& url, const app::HttpHeaders&, double) {
    {
        const std::lock_guard<std::mutex> lock(counting().mutex);
        counting().urls.push_back(url);
    }
    app::HttpReply reply;
    reply.outcome = app::HttpReply::Outcome::Answered;
    reply.status = 200;
    reply.reason = "OK";
    const std::string smiles = "C1=NC(=C2C(=N1)N(C=N2)[C@@H]3[C@H]([C@H]([C@@H](O3)CO)O)O)N";  // L-adenosine
    reply.body = R"({"PropertyTable": {"Properties": [{"CID": 1, "SMILES": ")" + smiles + R"("}]}})";
    return reply;
}

std::size_t lookups() {
    const std::lock_guard<std::mutex> lock(counting().mutex);
    return counting().urls.size();
}

TEST(WorkflowCommands, RestraintDictionariesLookCompoundsUpThroughTheProgram) {
    test::TempDir tmp;
    const app::NetworkBackend network{&pubchemAnswer};
    const auto generate = [&](const std::string& cid, const app::NetworkBackend* net, bool dryRun) {
        std::vector<std::string> args{"workflow", "generate", "restraint-dicts", "-o", "out", "--stamp", "20261015-1432",
                                      "-s", "pubchem_fetch=true", "-s", "pubchem_ids=0A5 = " + cid, "-s",
                                      "codes_mode=list", "-s", "codes=0A5", "-q"};
        if (dryRun) {
            args.push_back("--dry-run");
        }
        return runIn(tmp.path(), args, net);
    };
    // a program without network access: the compound is not used, the step says why
    const CommandRun offline = generate("7001", nullptr, true);
    ASSERT_EQ(offline.exit, 0) << offline.err;
    EXPECT_TRUE(contains(offline.out, "WARNING: PubChem 7001 for 0A5 not used: PubChem lookups need the mdbridge program"))
        << offline.out;
    // the program's transport: the SMILES is fetched for the files (a dry run prints what a write writes)
    std::size_t before = lookups();
    const CommandRun dry = generate("7002", &network, true);
    ASSERT_EQ(dry.exit, 0) << dry.err;
    EXPECT_EQ(lookups(), before + 1);
    EXPECT_TRUE(contains(dry.out, "SMILES from the PubChem 7002")) << dry.out;
    EXPECT_TRUE(contains(dry.out, "[C@@H]3[C@H]([C@H]([C@@H](O3)CO)O)O)N\n")) << dry.out;
    {
        const std::lock_guard<std::mutex> lock(counting().mutex);
        EXPECT_TRUE(counting().urls.back().ends_with("/compound/cid/7002/property/SMILES/JSON")) << counting().urls.back();
    }
    before = lookups();
    const CommandRun written = generate("7003", &network, false);
    ASSERT_EQ(written.exit, 0) << written.err;
    EXPECT_EQ(lookups(), before + 1);
    EXPECT_TRUE(fs::exists(tmp.path() / "out" / "01_dicts" / "project_01_0A5_20261015-1432.smi")) << written.out;
    // checking a plan generates nothing, so it looks nothing up
    test::writeFile(tmp.path() / "d.mdatk.toml",
                    planProject({{"d", "restraint-dicts", 1,
                                  {"pubchem_fetch = true", "pubchem_ids = \"0A5 = 7004\"", "codes_mode = \"list\"",
                                   "codes = \"0A5\""},
                                  {}}}));
    before = lookups();
    EXPECT_EQ(runIn(tmp.path(), {"workflow", "check", "-p", "d.mdatk.toml"}, &network).exit, 0);
    EXPECT_EQ(lookups(), before);
    const CommandRun plan = runIn(tmp.path(), {"workflow", "write", "-p", "d.mdatk.toml", "-q"}, &network);
    ASSERT_EQ(plan.exit, 0) << plan.err;
    EXPECT_EQ(lookups(), before + 1);
}

// ---- WR-01, WC-03 ------------------------------------------------------------------------------------

std::string brokenPlan(const fs::path& work) {
    const std::string top = "topology = \"" + generic(work / "demo_dry.parm7") + "\"";
    const std::string trj = "trajectory = \"" + generic(work / "demo_dry.nc") + "\"";
    return planProject({{"b", "amber-build", 1, {}, {}},
                        {"r", "amber-restraints", 2, {"sequence = \"GC\"", "dotbracket = \"()\""}, {}},
                        {"m", "amber-md", 3, {}, {}},
                        {"v", "vmd", 4, {}, {top, trj}}},
                       {{"b", "topology", "r", "topology"},
                        {"b", "topology", "m", "topology"},
                        {"b", "coordinates", "m", "coordinates"},
                        {"r", "restraints", "m", "restraints"}});
}

TEST(WorkflowCommands, ReadersOfAStepWithErrorsOutsideTheSelectionAreNotStarted) {
    test::TempDir tmp;
    test::writeFile(tmp.path() / "broken.mdatk.toml", brokenPlan(tmp.path()));
    ASSERT_EQ(runIn(tmp.path(), {"workflow", "write", "-p", "broken.mdatk.toml", "--force", "-q"}).exit, 0);
    // step 03 alone: it reads from 01, which has errors (MDATK 0.1.0 ... 0.1.2 would run it)
    const CommandRun one = runIn(tmp.path(), {"workflow", "run", "-p", "broken.mdatk.toml", "--step", "3"});
    EXPECT_EQ(one.exit, 1);
    EXPECT_EQ(one.err, "03 · Amber · MD stages: not started (it reads from a step with errors)\n");
    EXPECT_EQ(one.out, "");
#ifndef _WIN32
    // write --run: the skipped step is not selected, the steps reading from it are reported and the
    // command ends with 1 although the independent step ran
    fs::create_directories(tmp.path() / "bin");
    test::writeFile(tmp.path() / "bin" / "vmd", "#!/bin/sh\necho \"stand-in vmd $*\"\n");
    fs::permissions(tmp.path() / "bin" / "vmd", fs::perms::owner_all, fs::perm_options::add);
    const ScopedVariable path("PATH", generic(tmp.path() / "bin") + ":/usr/bin:/bin");
    const ScopedVariable shell("MDBRIDGE_SHELL_ENV", "0");
    const CommandRun all = runIn(tmp.path(), {"workflow", "write", "-p", "broken.mdatk.toml", "--force", "-q", "--run"});
    EXPECT_EQ(all.exit, 1);
    EXPECT_TRUE(contains(all.err, "02 · Amber · helix restraints: not started (it reads from a step with errors)\n"
                                  "03 · Amber · MD stages: not started (it reads from a step with errors)\n"))
        << all.err;
    EXPECT_FALSE(contains(all.err, "has errors and was not run")) << all.err;
    EXPECT_TRUE(contains(all.out, "==== step 04: 04 · VMD · visualisation - bash apt1_04_vmd_20261015-1432.sh\n"
                                  "stand-in vmd -e apt1_04_vmd_20261015-1432.tcl\n"))
        << all.out;
#endif
}

TEST(WorkflowCommands, TemplateEditsTheProjectUnderItsLockAndRefusesParameterLogs) {
    test::TempDir tmp;
    fs::copy_file(kData / "projects" / "MDATK_params_log.toml", tmp.path() / "MDATK_params_log.toml");
    const std::string log = test::readFile(tmp.path() / "MDATK_params_log.toml");
    const CommandRun refused = runIn(tmp.path(), {"workflow", "template", "amber", "-p", "MDATK_params_log.toml"});
    EXPECT_EQ(refused.exit, 1);
    EXPECT_EQ(refused.err,
              "error: MDATK_params_log.toml is the parameter log of a run; save the project under another name\n");
    EXPECT_EQ(test::readFile(tmp.path() / "MDATK_params_log.toml"), log);
    // relative paths stay as written, the step log is kept
    test::writeFile(tmp.path() / "p.mdatk.toml",
                    "format = \"mdatk-project\"\n\n[inputs]\ntopology = \"in/sys.parm7\"\n\n"
                    "# ---- step log (entries are appended; newest last) ----\n\n[[log]]\nstep = \"render\"\n"
                    "title = \"Render\"\nstatus = \"ok\"\ntime = 2026-10-15T14:32:05\n");
    ASSERT_EQ(runIn(tmp.path(), {"workflow", "template", "amber-gromacs", "-p", "p.mdatk.toml"}).exit, 0);
    std::string text = test::readFile(tmp.path() / "p.mdatk.toml");
    for (std::size_t at = text.find("\r\n"); at != std::string::npos; at = text.find("\r\n", at)) {
        text.erase(at, 1);  // a project file has the platform's line ends (CR LF on Windows)
    }
    EXPECT_TRUE(contains(text, "topology = \"in/sys.parm7\"")) << text;
    EXPECT_TRUE(contains(text, "tool = \"gromacs\"")) << text;
    EXPECT_TRUE(text.ends_with("[[log]]\nstep = \"render\"\ntitle = \"Render\"\nstatus = \"ok\"\ntime = 2026-10-15T14:32:05\n"))
        << text;
}

// ---- Ctrl-C (WC-02) and Windows (D12) ------------------------------------------------------------------

#ifndef _WIN32
TEST(WorkflowCommands, CtrlCStopsTheRunningScriptAndLogsItCancelled) {
    test::TempDir tmp;
    fs::create_directories(tmp.path() / "bin");
    // the stand-in VMD says it started, then waits
    test::writeFile(tmp.path() / "bin" / "vmd", "#!/bin/sh\necho started\nsleep 30\necho never\n");
    fs::permissions(tmp.path() / "bin" / "vmd", fs::perms::owner_all, fs::perm_options::add);
    const ScopedVariable path("PATH", generic(tmp.path() / "bin") + ":/usr/bin:/bin");
    const ScopedVariable shell("MDBRIDGE_SHELL_ENV", "0");
    const std::string top = "topology = \"" + generic(tmp.path() / "t.parm7") + "\"";
    const std::string trj = "trajectory = \"" + generic(tmp.path() / "t.nc") + "\"";
    test::writeFile(tmp.path() / "v.mdatk.toml", planProject({{"v", "vmd", 1, {}, {top, trj}}}));
    ASSERT_EQ(runIn(tmp.path(), {"workflow", "write", "-p", "v.mdatk.toml"}).exit, 0);

    // a console whose output tells when the script has started
    struct Watched : std::stringbuf {
        std::atomic<bool> started{false};
        int sync() override {
            if (str().find("started\n") != std::string::npos) started = true;
            return 0;
        }
    } outBuffer;
    std::ostream out(&outBuffer);
    std::ostringstream err;
    const fs::path previous = fs::current_path();
    fs::current_path(tmp.path());
    const auto t0 = std::chrono::steady_clock::now();
    std::future<int> done = std::async(std::launch::async, [&] {
        app::Console console{out, err, false};
        const char* argv[] = {"mdbridge", "workflow", "run", "-p", "v.mdatk.toml"};
        return app::runCoreCommandLine(5, argv, console);
    });
    while (!outBuffer.started && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(20)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    ASSERT_TRUE(outBuffer.started.load());
    std::raise(SIGINT);  // the terminal's Ctrl-C reaches MDBridge, not the script (its own session)
    const int code = done.get();
    fs::current_path(previous);
    EXPECT_EQ(code, 130);
    EXPECT_EQ(err.str(), "cancelled\n");
    EXPECT_LT(std::chrono::steady_clock::now() - t0, std::chrono::seconds(20));  // not the script's 30 s
    EXPECT_FALSE(contains(outBuffer.str(), "never"));
    const core::Array log = core::readLog(tmp.path() / "v.mdatk.toml");
    ASSERT_FALSE(log.empty());
    EXPECT_EQ(log.back().find("status")->stringOr(), "cancelled");
    EXPECT_EQ(log.back().find("output")->stringOr(), "started");
}
#endif

#ifdef _WIN32
TEST(WorkflowCommands, WindowsWritesTheScriptsButDoesNotRunThem) {
    test::TempDir tmp;
    const std::string top = "topology = \"" + generic(tmp.path() / "t.parm7") + "\"";
    const std::string trj = "trajectory = \"" + generic(tmp.path() / "t.nc") + "\"";
    test::writeFile(tmp.path() / "v.mdatk.toml", planProject({{"v", "vmd", 1, {}, {top, trj}}}));
    const CommandRun write = runIn(tmp.path(), {"workflow", "write", "-p", "v.mdatk.toml", "--run", "-q"});
    EXPECT_EQ(write.exit, 1);
    ASSERT_TRUE(workflow::runnerProblem().has_value());
    EXPECT_EQ(write.err, "error: " + *workflow::runnerProblem() + "\n");
    EXPECT_TRUE(fs::exists(tmp.path() / "plan" / "01_vmd" / "apt1_01_vmd_20261015-1432.sh"));
    const CommandRun run = runIn(tmp.path(), {"workflow", "run", "-p", "v.mdatk.toml"});
    EXPECT_EQ(run.exit, 1);
    EXPECT_EQ(run.err, "error: " + *workflow::runnerProblem() + "\n");
}
#endif

}  // namespace
}  // namespace mdbridge
