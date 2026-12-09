// The runner of the plan's scripts (src/workflow/runner.cpp) and what it needs of the process runner
// (src/core/process.cpp): the counterparts of MDATK v0.0.4.1's test_projectfile.py
// test_runner_runs_logs_and_stops and test_runner_stops_the_script_on_keyboard_interrupt_and_keeps_output,
// fake scripts that pass, fail, hang, ignore SIGTERM and leave programs running (WG-16), the scripts'
// environment (MDATK 0.0.13 / 0.0.14), and the checks before a run on plans with stub generators
// (WG-02, WG-13). Windows: the runner's message (D12). docs/DIFFERENCES.md "Workflow: the runner".
//
// Every script that starts something in the background writes its process id first; the test's
// Reaper ends those process groups at the end, so a failing test leaves no process behind. Time
// limits are short (a hang is cancelled after a fraction of a second, SIGKILL follows after 300 ms).

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#ifndef _WIN32
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#endif

#include "../core/test_support.hpp"
#include "../core/time_scale.hpp"
#include "mdbridge/core/errors.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/process.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/plan.hpp"
#include "mdbridge/workflow/runner.hpp"

namespace {

namespace fs = std::filesystem;
namespace wf = mdbridge::workflow;
namespace core = mdbridge::core;
using core::Table;
using core::Value;
using mdbridge::test::readFile;
using mdbridge::test::TempDir;
using mdbridge::test::writeFile;

constexpr const char* kStamp = "20261015-1432";

std::string utf8(const fs::path& path) {
    std::string text = core::pathToUtf8(path);
    std::replace(text.begin(), text.end(), '\\', '/');
    return text;
}

std::string field(const Value& entry, std::string_view key) {
    const Value* v = entry.find(key);
    return v ? v->stringOr() : std::string();
}

wf::ScriptJob job(std::int64_t step, std::string title, const fs::path& path) {
    wf::ScriptJob out;
    out.step = step;
    out.title = std::move(title);
    out.path = utf8(path);
    return out;
}

#ifndef _WIN32

bool contains(const std::vector<std::string>& lines, std::string_view line) {
    return std::find(lines.begin(), lines.end(), line) != lines.end();
}

// The options of a test run: no interactive shell, a short grace before SIGKILL.
wf::RunnerOptions quiet(std::vector<std::string>* lines = nullptr) {
    wf::RunnerOptions o;
    o.shellEnvironment = wf::ShellEnvironment::Never;
    o.terminateGrace = std::chrono::milliseconds(300);
    if (lines != nullptr) {
        o.onLine = [lines](const std::string& line) { lines->push_back(line); };
    }
    return o;
}

double since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// Ends the process groups (and processes) whose ids the test's scripts wrote to *.pid files.
class Reaper {
public:
    explicit Reaper(const fs::path& folder) : m_folder(folder) {}
    ~Reaper() {
        std::error_code ec;
        for (const auto& entry : fs::recursive_directory_iterator(m_folder, ec)) {
            if (entry.path().extension() != ".pid") {
                continue;
            }
            const int pid = std::atoi(readFile(entry.path()).c_str());
            if (pid > 1) {
                ::kill(-pid, SIGKILL);
                ::kill(pid, SIGKILL);
            }
        }
    }
    Reaper(const Reaper&) = delete;
    Reaper& operator=(const Reaper&) = delete;

private:
    fs::path m_folder;
};

// True while process `pid` runs (a zombie nobody has collected does not).
bool running(int pid) {
    if (pid <= 1 || ::kill(pid, 0) != 0) {
        return false;
    }
    const fs::path stat = "/proc/" + std::to_string(pid) + "/stat";
    std::error_code ec;
    if (!fs::exists(stat, ec)) {
        return false;
    }
    const std::string text = readFile(stat);
    const std::size_t close = text.rfind(')');
    return close == std::string::npos || text.size() < close + 3 || text[close + 2] != 'Z';
}

int pidIn(const fs::path& file) {
    std::error_code ec;
    return fs::exists(file, ec) ? std::atoi(readFile(file).c_str()) : 0;
}

// Waits up to `seconds` for `pid` to end.
bool ends(int pid, double seconds = 2.0) {
    const auto start = std::chrono::steady_clock::now();
    while (running(pid) && since(start) < seconds * mdbridge::test::timeScale()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return !running(pid);
}

fs::path project(const TempDir& tmp) {
    const fs::path p = tmp / "p.mdatk.toml";
    core::saveProject(p, core::Project{});
    return p;
}

// ---- MDATK's runner tests ------------------------------------------------------------------------

TEST(Runner, RunsLogsAndStops) {  // test_runner_runs_logs_and_stops
    TempDir tmp;
    Reaper reaper(tmp.path());
    const fs::path proj = project(tmp);
    writeFile(tmp / "ok.sh", "cd \"$(dirname \"$0\")\"\necho hello; touch made.txt\n");
    writeFile(tmp / "bad.sh", "echo oops >&2; exit 3\n");
    writeFile(tmp / "never.sh", "touch never.txt\n");
    std::vector<std::string> lines;
    wf::RunnerOptions options = quiet(&lines);
    options.project = proj;
    std::vector<wf::ScriptJob> jobs{job(1, "first", tmp / "ok.sh"), job(2, "second", tmp / "bad.sh"),
                                    job(3, "third", tmp / "never.sh")};
    jobs[0].citations = {"humphrey1996"};
    try {
        wf::runJobs(jobs, options);
        ADD_FAILURE() << "no ScriptFailed";
    } catch (const wf::ScriptFailed& e) {
        EXPECT_EQ(std::string(e.what()), "bad.sh (step 02) exited with status 3");
    }
    EXPECT_TRUE(contains(lines, "hello"));
    EXPECT_TRUE(contains(lines, "oops"));
    EXPECT_TRUE(contains(lines, "==== step 01: first - bash ok.sh"));
    EXPECT_FALSE(contains(lines, "==== step 03: third - bash never.sh"));
    EXPECT_TRUE(fs::exists(tmp / "made.txt"));
    EXPECT_FALSE(fs::exists(tmp / "never.txt"));
    core::Array log = core::readLog(proj);
    ASSERT_EQ(log.size(), 2u);
    EXPECT_EQ(field(log[0], "step"), "01");
    EXPECT_EQ(field(log[0], "status"), "ok");
    EXPECT_EQ(field(log[0], "title"), "first");
    EXPECT_EQ(field(log[0], "command"), "bash ok.sh");
    EXPECT_EQ(field(log[0], "folder"), utf8(tmp.path()));
    EXPECT_EQ(field(log[0], "summary"), "exit status 0");
    EXPECT_EQ(field(log[0], "output"), "hello");
    ASSERT_NE(log[0].find("citations"), nullptr);
    EXPECT_EQ(log[0].find("citations")->size(), 1u);
    EXPECT_EQ(field(log[1], "step"), "02");
    EXPECT_EQ(field(log[1], "status"), "failed");
    EXPECT_EQ(field(log[1], "summary"), "exit status 3");
    EXPECT_NE(field(log[1], "output").find("oops"), std::string::npos);

    writeFile(tmp / "slow.sh", "echo $$ > \"$(dirname \"$0\")/slow.pid\"\necho start; sleep 30; echo end\n");
    std::atomic<bool> cancel{false};
    options.onLine = [&cancel](const std::string& line) {
        if (line == "start") {
            cancel = true;
        }
    };
    options.cancelled = [&cancel] { return cancel.load(); };
    const auto start = std::chrono::steady_clock::now();
    EXPECT_THROW(wf::runJobs({job(4, "slow", tmp / "slow.sh")}, options), core::Cancelled);
    EXPECT_LT(since(start), 5.0 * mdbridge::test::timeScale());
    log = core::readLog(proj);
    ASSERT_EQ(log.size(), 3u);
    EXPECT_EQ(field(log[2], "status"), "cancelled");
    EXPECT_EQ(field(log[2], "output"), "start");
    EXPECT_TRUE(ends(pidIn(tmp / "slow.pid")));
}

// test_runner_stops_the_script_on_keyboard_interrupt_and_keeps_output: Ctrl-C reaches the runner
// (core::Cancelled from the output callback), never the script (a session of its own)
TEST(Runner, KeyboardInterruptStopsTheScriptAndKeepsOutput) {
    TempDir tmp;
    Reaper reaper(tmp.path());
    const fs::path proj = project(tmp);
    writeFile(tmp / "slow.sh", "cd \"$(dirname \"$0\")\"\necho $$ > slow.pid\necho start\nsleep 1\ntouch finished.txt\n");
    wf::RunnerOptions options = quiet();
    options.project = proj;
    options.onLine = [](const std::string& line) {
        if (line == "start") {
            throw core::Cancelled();
        }
    };
    try {
        wf::runJobs({job(1, "slow", tmp / "slow.sh")}, options);
        ADD_FAILURE() << "not cancelled";
    } catch (const wf::ScriptCancelled& e) {
        EXPECT_EQ(e.output(), "start");
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    EXPECT_FALSE(fs::exists(tmp / "finished.txt"));
    const core::Array log = core::readLog(proj);
    ASSERT_EQ(log.size(), 1u);
    EXPECT_EQ(field(log[0], "status"), "cancelled");
    EXPECT_NE(field(log[0], "output").find("start"), std::string::npos);
    // Ctrl-C at the runner's own line: no script starts, nothing is logged
    options.onLine = [](const std::string&) { throw core::Cancelled(); };
    EXPECT_THROW(wf::runJobs({job(2, "never", tmp / "slow.sh")}, options), wf::ScriptCancelled);
    EXPECT_EQ(core::readLog(proj).size(), 1u);
}

// ---- fake scripts: hang, ignore SIGTERM, fail to start, break the output ----------------------------

TEST(Runner, AScriptThatIgnoresSigtermIsKilled) {
    TempDir tmp;
    Reaper reaper(tmp.path());
    writeFile(tmp / "stubborn.sh", "trap '' TERM\necho $$ > \"$(dirname \"$0\")/s.pid\"\necho start\nsleep 20\necho never\n");
    std::vector<std::string> lines;
    wf::RunnerOptions options = quiet(&lines);
    std::atomic<bool> cancel{false};
    options.onLine = [&](const std::string& line) {
        lines.push_back(line);
        cancel = cancel || line == "start";
    };
    options.cancelled = [&cancel] { return cancel.load(); };
    const auto start = std::chrono::steady_clock::now();
    EXPECT_THROW(wf::runScript(utf8(tmp / "stubborn.sh"), options), wf::ScriptCancelled);
    EXPECT_LT(since(start), 4.0 * mdbridge::test::timeScale());
    EXPECT_FALSE(contains(lines, "never"));
    EXPECT_TRUE(ends(pidIn(tmp / "s.pid")));
}

TEST(Runner, MissingScriptStatesAndCancelBetweenScripts) {
    TempDir tmp;
    const fs::path proj = project(tmp);
    writeFile(tmp / "after.sh", "touch after.txt\n");
    std::vector<std::pair<std::size_t, wf::JobState>> states;
    wf::RunnerOptions options = quiet();
    options.project = proj;
    options.onState = [&states](std::size_t index, const wf::ScriptJob&, wf::JobState state) {
        states.emplace_back(index, state);
        throw std::runtime_error("a display callback never stops the run");
    };
    const std::string missing = utf8(tmp / "gone.sh");
    try {
        wf::runJobs({job(1, "gone", tmp / "gone.sh"), job(2, "after", tmp / "after.sh")}, options);
        ADD_FAILURE();
    } catch (const wf::ScriptFailed& e) {
        EXPECT_EQ(std::string(e.what()), missing + " does not exist (write the plan's files first)");
    }
    using S = wf::JobState;
    EXPECT_EQ(states, (std::vector<std::pair<std::size_t, wf::JobState>>{
                          {0, S::Queued}, {1, S::Queued}, {0, S::Running}, {0, S::Failed}, {1, S::Skipped}}));
    EXPECT_EQ(wf::jobStateName(S::Skipped), "skipped");
    const core::Array log = core::readLog(proj);
    ASSERT_EQ(log.size(), 1u);
    EXPECT_EQ(field(log[0], "status"), "failed");
    EXPECT_EQ(field(log[0], "summary"), "ScriptFailed: " + missing + " does not exist (write the plan's files first)");
    // a cancel before a script starts: none starts, nothing is logged
    states.clear();
    options.cancelled = [] { return true; };
    EXPECT_THROW(wf::runJobs({job(2, "after", tmp / "after.sh")}, options), wf::ScriptCancelled);
    EXPECT_FALSE(fs::exists(tmp / "after.txt"));
    EXPECT_EQ(core::readLog(proj).size(), 1u);
    EXPECT_EQ(states, (std::vector<std::pair<std::size_t, wf::JobState>>{{0, S::Queued}, {0, S::Cancelled}}));
}

TEST(Runner, AnErrorOfTheOutputCallbackStopsTheScript) {  // e.g. a closed output pipe
    TempDir tmp;
    Reaper reaper(tmp.path());
    const fs::path proj = project(tmp);
    writeFile(tmp / "s.sh", "cd \"$(dirname \"$0\")\"\necho $$ > s.pid\necho first\nsleep 20\ntouch s.done\necho never\n");
    wf::RunnerOptions options = quiet();
    options.project = proj;
    options.onLine = [](const std::string& line) {
        if (line == "first") {
            throw std::runtime_error("closed");
        }
    };
    const auto start = std::chrono::steady_clock::now();
    EXPECT_THROW(wf::runJobs({job(1, "s", tmp / "s.sh")}, options), std::runtime_error);
    EXPECT_LT(since(start), 4.0 * mdbridge::test::timeScale());
    EXPECT_TRUE(ends(pidIn(tmp / "s.pid")));
    EXPECT_FALSE(fs::exists(tmp / "s.done"));
    const core::Array log = core::readLog(proj);
    ASSERT_EQ(log.size(), 1u);
    EXPECT_EQ(field(log[0], "status"), "failed");
    EXPECT_EQ(field(log[0], "summary"), "RuntimeError: closed");
}

// the output as MDATK reads a script's (text mode): universal newlines, nothing else stripped,
// bytes that are not UTF-8 replaced
TEST(Runner, OutputLines) {
    TempDir tmp;
    writeFile(tmp / "p.sh", "printf 'a  \\r\\nb\\rc\\n\\377 tail'\n");
    std::vector<std::string> lines;
    const wf::ScriptRun run = wf::runScript(utf8(tmp / "p.sh"), quiet(&lines));
    EXPECT_EQ(run.exitCode, 0);
    EXPECT_EQ(lines, (std::vector<std::string>{"a  ", "b", "c", "\xEF\xBF\xBD tail"}));
    EXPECT_EQ(run.output, "a  \nb\nc\n\xEF\xBF\xBD tail");
    core::process::LineSplitter split(core::process::LineSplitter::Mode::Universal);
    EXPECT_EQ(split.add("x\r"), std::vector<std::string>{});  // "\r\n" may follow
    EXPECT_EQ(split.add("\ny\r"), std::vector<std::string>{"x"});
    EXPECT_EQ(split.add("z\xC3"), std::vector<std::string>{"y"});
    EXPECT_EQ(split.add("\xA9 \n"), std::vector<std::string>{"z\xC3\xA9 "});
    EXPECT_EQ(split.add("end\r"), std::vector<std::string>{});
    EXPECT_EQ(split.finish(), std::optional<std::string>("end"));
    EXPECT_EQ(split.finish(), std::nullopt);
}

// ---- RNAdo's output log (milestone 7 W3-A; MDATK 0.0.11 step_marks, on_stderr) ---------------------

TEST(Runner, StepMarksAndStandardErrorApart) {
    TempDir tmp;
    const fs::path proj = project(tmp);
    writeFile(tmp / "a.sh", "echo out1\necho err1 >&2\nsleep 0.1\necho out2\n");
    writeFile(tmp / "b.sh", "echo second >&2\nexit 0\n");
    std::vector<std::string> lines;
    std::vector<std::string> errors;
    wf::RunnerOptions options = quiet(&lines);
    options.project = proj;
    options.onStderr = [&errors](const std::string& line) { errors.push_back(line); };
    options.stepMarks = true;
    wf::runJobs({job(3, "first", tmp / "a.sh"), job(12, "second", tmp / "b.sh")}, options);
    // the runner's own lines unmarked, every script line marked with its step; standard error apart
    EXPECT_EQ(lines, (std::vector<std::string>{"==== step 03: first - bash a.sh", "[03] out1", "[03] out2",
                                               "==== step 12: second - bash b.sh"}));
    EXPECT_EQ(errors, (std::vector<std::string>{"[03] err1", "[12] second"}));
    // the step log holds both streams, unmarked, in the order the lines came
    const core::Array log = core::readLog(proj);
    ASSERT_EQ(log.size(), 2u);
    EXPECT_EQ(field(log[0], "output"), "out1\nerr1\nout2");
    EXPECT_EQ(field(log[1], "output"), "second");
}

TEST(Runner, WithoutMarksTheOutputIsAsBefore) {  // the command line: merged, unmarked (byte-identical)
    TempDir tmp;
    writeFile(tmp / "a.sh", "echo out1\necho err1 >&2\nsleep 0.1\necho out2\n");
    std::vector<std::string> lines;
    wf::runJobs({job(3, "first", tmp / "a.sh")}, quiet(&lines));
    EXPECT_EQ(lines, (std::vector<std::string>{"==== step 03: first - bash a.sh", "out1", "err1", "out2"}));
}

TEST(Runner, AnErrorOfTheStderrCallbackStopsTheScript) {
    TempDir tmp;
    Reaper reaper(tmp.path());
    writeFile(tmp / "s.sh", "echo $$ > \"$(dirname \"$0\")/s.pid\"\necho bad >&2\nsleep 30\n");
    wf::RunnerOptions options = quiet();
    options.onStderr = [](const std::string&) { throw std::runtime_error("stderr pipe closed"); };
    const auto start = std::chrono::steady_clock::now();
    EXPECT_THROW(wf::runScript(utf8(tmp / "s.sh"), options), std::runtime_error);
    EXPECT_LT(since(start), 5.0 * mdbridge::test::timeScale());
    EXPECT_TRUE(ends(pidIn(tmp / "s.pid")));
}

// ---- WG-16: programs a script leaves running ----------------------------------------------------------

// MDATK 0.1.0's test_cancel_ends_a_program_the_script_left_running, with the program holding the
// script's output and without it; the cancel comes once the script itself has ended
TEST(Runner, CancelEndsAProgramTheScriptLeftRunning) {
    for (const std::string redirect : {"", " >/dev/null 2>&1"}) {
        SCOPED_TRACE(redirect.empty() ? "holding the output" : "output redirected");
        TempDir tmp;
        Reaper reaper(tmp.path());
        writeFile(tmp / "s.sh", "cd \"$(dirname \"$0\")\"\necho $$ > s.pid\n(sleep 20; touch left.done)" + redirect +
                                    " &\necho $! > left.pid\necho \"script ended\"\n");
        std::vector<std::string> lines;
        wf::RunnerOptions options = quiet(&lines);
        options.cancelled = [&tmp, &lines] {
            const int script = pidIn(tmp / "s.pid");
            return contains(lines, "script ended") && script > 0 && !running(script);
        };
        const auto start = std::chrono::steady_clock::now();
        EXPECT_THROW(wf::runJobs({job(1, "s", tmp / "s.sh")}, options), wf::ScriptCancelled);
        EXPECT_LT(since(start), 4.0 * mdbridge::test::timeScale());
        EXPECT_TRUE(ends(pidIn(tmp / "left.pid")));
        EXPECT_FALSE(fs::exists(tmp / "left.done"));
    }
}

// the run goes on until the program the script left running has ended, so the next script starts
// after it and a cancel can still reach it
TEST(Runner, TheRunWaitsForProgramsTheScriptLeftRunning) {
    TempDir tmp;
    Reaper reaper(tmp.path());
    const fs::path proj = project(tmp);
    writeFile(tmp / "a.sh", "cd \"$(dirname \"$0\")\"\n(sleep 0.6; touch left.done) >/dev/null 2>&1 &\n"
                            "echo $! > left.pid\necho \"script ended\"\n");
    writeFile(tmp / "b.sh", "cd \"$(dirname \"$0\")\"\n[ -e left.done ] && echo \"after it\"\n");
    std::vector<std::string> lines;
    wf::RunnerOptions options = quiet(&lines);
    options.project = proj;
    const auto start = std::chrono::steady_clock::now();
    const std::vector<wf::ScriptResult> results = wf::runJobs({job(1, "a", tmp / "a.sh"), job(2, "b", tmp / "b.sh")}, options);
    EXPECT_GE(since(start), 0.5);
    ASSERT_EQ(results.size(), 2u);
    EXPECT_EQ(results[1].state, wf::JobState::Ok);
    EXPECT_EQ(results[1].returnCode, std::optional<int>(0));
    EXPECT_TRUE(contains(lines, "after it"));
    EXPECT_EQ(core::readLog(proj).size(), 2u);
}

// the process runner behind it: a session of its own, no descriptor inherited, a cancel honoured
// while the program runs on with its output closed
TEST(RunnerProcess, SessionDescriptorsAndCancelWithoutOutput) {
    TempDir tmp;
    Reaper reaper(tmp.path());
    const int fd = ::open("/dev/null", O_RDONLY);  // inheritable (no close-on-exec)
    ASSERT_GE(fd, 3);
    writeFile(tmp / "p.sh", "#!/bin/sh\n[ \"$(cut -d' ' -f6 /proc/$$/stat)\" = \"$$\" ] && echo \"own session\"\n"
                            "[ -e /proc/$$/fd/" + std::to_string(fd) + " ] && echo leaked || echo closed\n");
    fs::permissions(tmp / "p.sh", fs::perms::owner_all, fs::perm_options::add);
    std::string output;
    core::process::RunOptions options;
    options.newSession = true;
    options.onOutput = [&output](std::string_view chunk) { output.append(chunk); };
    EXPECT_EQ(core::process::run({utf8(tmp / "p.sh")}, options).exitCode, 0);
    ::close(fd);
    EXPECT_EQ(output, "own session\nclosed\n");

    // the program closes its output and keeps running: a cancel still ends it (it was waited for
    // without a time limit)
    writeFile(tmp / "quiet.sh", "#!/bin/sh\necho $$ > \"$(dirname \"$0\")/quiet.pid\"\nexec >/dev/null 2>&1\nsleep 20\n");
    fs::permissions(tmp / "quiet.sh", fs::perms::owner_all, fs::perm_options::add);
    core::process::RunOptions cancelling;
    cancelling.terminateGrace = std::chrono::milliseconds(300);
    const auto start = std::chrono::steady_clock::now();
    cancelling.cancelled = [&start, &tmp] { return fs::exists(tmp / "quiet.pid") && since(start) > 0.3; };
    const core::process::Result r = core::process::run({utf8(tmp / "quiet.sh")}, cancelling);
    EXPECT_TRUE(r.cancelled);
    EXPECT_LT(since(start), 4.0 * mdbridge::test::timeScale());
}

// ---- the scripts' environment (MDATK 0.0.13, 0.0.14) -------------------------------------------------

wf::Environment withValues(wf::Environment env, const std::vector<std::pair<std::string, std::string>>& values) {
    for (const auto& [name, text] : values) {
        auto it = std::find_if(env.begin(), env.end(), [&name](const auto& p) { return p.first == name; });
        if (it != env.end()) {
            it->second = text;
        } else {
            env.emplace_back(name, text);
        }
    }
    return env;
}

std::string valueOf(const wf::Environment& env, std::string_view name) {
    for (const auto& [n, v] : env) {
        if (n == name) {
            return v;
        }
    }
    return "<unset>";
}

TEST(RunnerEnvironment, StartedWithoutTerminal) {
    EXPECT_TRUE(wf::startedWithoutTerminal({{"MDBRIDGE_SHELL_ENV", " Yes "}, {"TERM", "xterm"}}));
    EXPECT_FALSE(wf::startedWithoutTerminal({{"MDBRIDGE_SHELL_ENV", "off"}}));
    EXPECT_FALSE(wf::startedWithoutTerminal({{"TERM", "xterm-256color"}}));
}

TEST(RunnerEnvironment, InteractiveShellOfADesktopLaunch) {
    TempDir tmp;
    Reaper reaper(tmp.path());
    fs::create_directories(tmp / "home");
    writeFile(tmp / "home" / ".bashrc", "export MDB_FROM_BASHRC=yes\necho \"bashrc says hello\"\n");
    writeFile(tmp / "s.sh", "echo \"v=${MDB_FROM_BASHRC:-none}\"\n");
    const wf::Environment base = withValues(core::process::childEnvironment(), {{"HOME", utf8(tmp / "home")}});
    std::vector<std::string> lines;
    wf::RunnerOptions options = quiet(&lines);
    options.shellEnvironment = wf::ShellEnvironment::Automatic;
    options.environment = withValues(base, {{"MDBRIDGE_SHELL_ENV", "1"}});
    wf::runScript(utf8(tmp / "s.sh"), options);
    EXPECT_TRUE(contains(lines, "v=yes"));
    EXPECT_TRUE(contains(lines, "MDBridge was started without a terminal: the script gets the environment of an "
                                "interactive shell (~/.bashrc), as from a terminal"));
    EXPECT_FALSE(contains(lines, "bashrc says hello"));
    const std::optional<wf::Environment> shell = wf::interactiveShellEnvironment(*options.environment);
    ASSERT_TRUE(shell);
    EXPECT_EQ(valueOf(*shell, "MDB_FROM_BASHRC"), "yes");
    EXPECT_EQ(valueOf(*shell, "SHLVL"), "<unset>");
    EXPECT_EQ(valueOf(*shell, "HOME"), utf8(tmp / "home"));
    lines.clear();
    options.environment = withValues(base, {{"MDBRIDGE_SHELL_ENV", "0"}});
    wf::runScript(utf8(tmp / "s.sh"), options);
    EXPECT_EQ(lines, std::vector<std::string>{"v=none"});
    // a ~/.bashrc that does not finish: a warning, the environment as it is
    fs::create_directories(tmp / "slow");
    writeFile(tmp / "slow" / ".bashrc", "echo $$ > \"$HOME/bash.pid\"\nsleep 20\n");
    lines.clear();
    const auto start = std::chrono::steady_clock::now();
    const std::optional<wf::Environment> none = wf::interactiveShellEnvironment(
        withValues(base, {{"HOME", utf8(tmp / "slow")}}),
        [&lines](const std::string& line) { lines.push_back(line); }, std::chrono::milliseconds(300));
    EXPECT_FALSE(none);
    EXPECT_LT(since(start), 4.0 * mdbridge::test::timeScale());
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0], "WARNING: MDBridge was started without a terminal, and the environment of an interactive "
                        "shell (~/.bashrc) could not be read (bash -i did not finish within 0.3 s); programs set up "
                        "there may be missing: add their set-up to the step's Setup commands, or start MDBridge from "
                        "a terminal");
}

TEST(RunnerEnvironment, CondaOnPath) {
    EXPECT_TRUE(wf::scriptUsesConda("set -e\neval \"$(conda shell.bash hook)\"\nconda activate AmberTools26\n"));
    EXPECT_TRUE(wf::scriptUsesConda("conda run -n x cpptraj"));
    EXPECT_TRUE(wf::scriptUsesConda("x; conda\tactivate"));
    EXPECT_FALSE(wf::scriptUsesConda("# conda activate x\necho hi # conda run"));
    EXPECT_FALSE(wf::scriptUsesConda("myconda activate x\nconda runner\nconda activated\nconda"));
    TempDir tmp;
    const fs::path conda = tmp / "miniforge" / "condabin" / "conda";
    fs::create_directories(conda.parent_path());
    writeFile(conda, "#!/bin/sh\n");
    fs::permissions(conda, fs::perms::owner_all, fs::perm_options::add);
    writeFile(tmp / "uses.sh", "eval \"$(conda shell.bash hook)\"\nconda activate AmberTools26\n");
    writeFile(tmp / "plain.sh", "echo hi  # conda activate\n");
    const wf::Environment env{{"PATH", "/usr/bin:/bin"}, {"CONDA_EXE", utf8(tmp / "miniforge" / "bin" / "conda")}};
    std::vector<std::string> lines;
    const auto collect = [&lines](const std::string& line) { lines.push_back(line); };
    const wf::Environment changed = wf::condaOnPath(env, utf8(tmp / "uses.sh"), collect);
    EXPECT_EQ(valueOf(changed, "PATH"), utf8(conda.parent_path()) + ":/usr/bin:/bin");
    EXPECT_EQ(lines, std::vector<std::string>{"conda is not on PATH here (conda init sets it up for interactive shells "
                                              "only): using " + utf8(conda)});
    lines.clear();
    EXPECT_EQ(wf::condaOnPath(env, utf8(tmp / "plain.sh"), collect), env);
    const wf::Environment onPath{{"PATH", utf8(conda.parent_path()) + ":/usr/bin"}};
    EXPECT_EQ(wf::condaOnPath(onPath, utf8(tmp / "uses.sh"), collect), onPath);
    EXPECT_TRUE(lines.empty());
}

TEST(RunnerEnvironment, RunnerProblemWithoutBash) {
    EXPECT_EQ(wf::runnerProblem(), std::nullopt);
    const char* old = std::getenv("PATH");
    const std::string saved = old ? old : "";
    TempDir tmp;
    setenv("PATH", utf8(tmp.path()).c_str(), 1);
    const std::optional<std::string> problem = wf::runnerProblem();
    setenv("PATH", saved.c_str(), 1);
    EXPECT_EQ(problem, std::optional<std::string>("bash was not found on PATH; the generated scripts need bash "
                                                  "(Linux, a cluster or WSL)"));
}

#else  // _WIN32

// D12: Windows writes the scripts but does not run them, with MDATK's message
TEST(Runner, WindowsDoesNotRunScripts) {
    const std::string message =
        "The generated scripts are bash scripts for Linux; MDBridge on Windows writes them but cannot run them. "
        "Copy the project directory to a Linux machine or cluster, or open it in WSL (Windows Subsystem for Linux), and "
        "run each script there with: bash <script>";
    EXPECT_EQ(wf::runnerProblem(), std::optional<std::string>(message));
    TempDir tmp;
    const fs::path proj = tmp / "p.mdatk.toml";
    core::saveProject(proj, core::Project{});
    writeFile(tmp / "s.sh", "echo hi\n");
    wf::RunnerOptions options;
    options.project = proj;
    try {
        wf::runJobs({job(1, "s", tmp / "s.sh")}, options);
        ADD_FAILURE();
    } catch (const wf::ScriptFailed& e) {
        EXPECT_EQ(std::string(e.what()), message);
    }
    const core::Array log = core::readLog(proj);
    ASSERT_EQ(log.size(), 1u);
    EXPECT_EQ(field(log[0], "status"), "failed");
    EXPECT_EQ(field(log[0], "summary"), "ScriptFailed: " + message);
    EXPECT_FALSE(wf::startedWithoutTerminal({}));
}

#endif

// ---- before a run: WG-02, WG-13 (plans with stub generators) ------------------------------------------

TEST(RunSelection, MaskVersionAndDates) {
    EXPECT_EQ(wf::maskVersionAndDates("# step 03 - written by MDBridge 0.7.0 on 2026-11-28."),
              "# step 03 - written by MDBridge <VERSION> on <DATE>.");
    EXPECT_EQ(wf::maskVersionAndDates("MDATK 0.0.4.1-dev+x2 mdbridge 1.2.3.4.5 mdatk 1.2.3"),
              "MDATK <VERSION>+x2 mdbridge <VERSION>.5 mdatk <VERSION>");
    EXPECT_EQ(wf::maskVersionAndDates("xMDBridge 1.2.3, MDBridge 1.2, MDBridge  1.2.3, MDBridge 1.2.3-"),
              "xMDBridge 1.2.3, MDBridge 1.2, MDBridge  1.2.3, MDBridge <VERSION>-");
    EXPECT_EQ(wf::maskVersionAndDates("2026-11-28x 12026-11-28 1999-01-01 (2030-01-31)"),
              "2026-11-28x 12026-11-28 1999-01-01 (<DATE>)");
}

core::Port port(std::string name, std::string label, std::vector<std::string> kinds) {
    core::Port p;
    p.name = std::move(name);
    p.label = std::move(label);
    p.kinds = std::move(kinds);
    return p;
}

wf::PortValue portValue(std::string path, std::string kind) {
    wf::PortValue v;
    v.paths = {std::move(path)};
    v.kind = std::move(kind);
    return v;
}

std::string header(const wf::StepContext& ctx) {
    return "#!/bin/bash\n# Project " + ctx.project + " - written by MDBridge 0.7.0 on " + ctx.today +
           ".\n\nset -eo pipefail\ncd \"$(dirname \"$0\")\"\n";
}

std::string settingText(const Table& settings, std::string_view key) {
    for (const auto& [k, v] : settings) {
        if (k == key) {
            return v.stringOr();
        }
    }
    return {};
}

class StubBuild : public wf::Generator {
public:
    StubBuild() : Generator("amber-build") {}
    std::vector<core::Port> inputPorts(const Table&) const override {
        return {port("structure", "Starting structure (PDB)", {"pdb"})};
    }
    std::vector<core::Port> outputPorts(const Table&) const override { return {port("topology", "Topology", {"parm7"})}; }
    wf::PortValues outputValues(const Table&, const wf::StepContext& ctx) const override {
        return {{"topology", portValue(ctx.own("parmed", "parm7"), "parm7")}};
    }
    std::vector<wf::GeneratedFile> generate(const Table&, const wf::StepContext& ctx) const override {
        return {{ctx.name("amber-build", "sh"), header(ctx) + "touch " + ctx.name("parmed", "parm7") + "\n", "run", ""}};
    }
};

class StubMd : public wf::Generator {
public:
    StubMd() : Generator("amber-md") {}
    std::vector<core::Port> inputPorts(const Table&) const override { return {port("topology", "Topology", {"parm7"})}; }
    std::vector<core::Port> outputPorts(const Table&) const override { return {}; }
    std::vector<wf::GeneratedFile> generate(const Table& s, const wf::StepContext& ctx) const override {
        return {{ctx.name("md1", "in"), "engine " + settingText(s, "engine") + "\n", "input", ""},
                {ctx.name("amber-md", "sh"), header(ctx) + "echo \"md " + ctx.inp("topology") + "\"\n", "run", ""},
                {ctx.name("amber-prod", "sh"), header(ctx) + "touch prod.started\n", "run-separate", ""}};
    }
};

class StubVmd : public wf::Generator {
public:
    StubVmd() : Generator("vmd") {}
    std::vector<core::Port> inputPorts(const Table&) const override { return {port("topology", "Topology", {"parm7"})}; }
    std::vector<core::Port> outputPorts(const Table&) const override { return {}; }
    std::vector<wf::GeneratedFile> generate(const Table& s, const wf::StepContext& ctx) const override {
        return {{ctx.name("vmd", "tcl"), "mol representation " + settingText(s, "rna_style") + "\n", "input", ""},
                {ctx.name("vmd", "sh"), header(ctx) + "echo \"vmd " + settingText(s, "rna_style") + "\"\n", "run", ""}};
    }
    std::vector<std::string> resources(const Table&) const override { return {"vmd"}; }
};

class StubBroken : public wf::Generator {  // its generator fails (WP-01)
public:
    StubBroken() : Generator("gromacs") {}
    std::vector<core::Port> inputPorts(const Table&) const override { return {}; }
    std::vector<core::Port> outputPorts(const Table&) const override { return {port("topology", "Topology", {"parm7"})}; }
    wf::PortValues outputValues(const Table&, const wf::StepContext& ctx) const override {
        return {{"topology", portValue(ctx.own("gmx", "parm7"), "parm7")}};
    }
    std::vector<wf::GeneratedFile> generate(const Table&, const wf::StepContext&) const override {
        throw std::runtime_error("boom");
    }
};

std::shared_ptr<wf::Generators> stubs() {
    auto registry = std::make_shared<wf::Generators>();
    registry->add(std::make_shared<StubBuild>());
    registry->add(std::make_shared<StubMd>());
    registry->add(std::make_shared<StubVmd>());
    registry->add(std::make_shared<StubBroken>());
    return registry;
}

core::PlanNode node(std::string id, std::string tool, std::int64_t step, Table files = {}, Table settings = {}) {
    core::PlanNode n;
    n.id = std::move(id);
    n.tool = std::move(tool);
    n.step = step;
    n.files = std::move(files);
    n.settings = std::move(settings);
    return n;
}

core::PlanEdge edge(std::string s, std::string o, std::string t, std::string i) {
    core::PlanEdge e;
    e.source = std::move(s);
    e.output = std::move(o);
    e.target = std::move(t);
    e.input = std::move(i);
    return e;
}

// a build without its structure (an error), MD reading from it, an independent VMD step
core::WorkflowParams brokenPlan(const fs::path& folder) {
    core::WorkflowParams w;
    w.project_name = "apt1";
    w.stamp = kStamp;
    w.nodes = {node("b", "amber-build", 1), node("m", "amber-md", 3),
               node("v", "vmd", 4, Table{{"topology", utf8(folder / "t.parm7")}})};
    w.edges = {edge("b", "topology", "m", "topology")};
    return w;
}

wf::PlanOptions options(const wf::Generators& registry, const fs::path& root) {
    wf::PlanOptions o;
    o.root = utf8(root);
    o.generators = &registry;
    return o;
}

std::vector<std::string> ids(const std::vector<wf::ScriptJob>& jobs) {
    std::vector<std::string> out;
    for (const wf::ScriptJob& j : jobs) {
        out.push_back(j.nodeId);
    }
    return out;
}

TEST(RunSelection, StepsWithErrorsAndTheirReaders) {  // WG-02 (MDATK 0.1.0 cli._run_plan_scripts)
    TempDir tmp;
#ifndef _WIN32
    Reaper reaper(tmp.path());
#endif
    writeFile(tmp / "t.parm7", "x");
    auto registry = stubs();
    wf::Plan plan(brokenPlan(tmp.path()), options(*registry, tmp / "plan"));
    wf::RunSelection run = wf::selectRun(plan);
    ASSERT_EQ(run.broken.size(), 1u);
    EXPECT_EQ(run.broken[0].nodeId, "b");
    EXPECT_EQ(run.broken[0].message(), "01 · Amber · system build has errors and was not run: Starting structure (PDB): "
                                       "connect a step that produces it or choose a file");
    ASSERT_EQ(run.notStarted.size(), 1u);
    EXPECT_EQ(run.notStarted[0].message(), "03 · Amber · MD stages: not started (it reads from a step with errors)");
    EXPECT_EQ(run.ids, wf::Selection(std::vector<std::string>{"v"}));
    EXPECT_EQ(ids(run.jobs), std::vector<std::string>{"v"});
    EXPECT_TRUE(run.separate.empty());
    ASSERT_EQ(run.stale.size(), 1u);  // not written yet
    EXPECT_EQ(run.stale[0].message(), "step 04: its files are not written yet; write the plan first");
    plan.write();
    run = wf::selectRun(plan);
    EXPECT_TRUE(run.stale.empty());
    EXPECT_FALSE(run.jobs[0].citations.empty());
#ifndef _WIN32
    std::vector<std::string> lines;
    wf::runJobs(run.jobs, quiet(&lines));
    EXPECT_EQ(lines, (std::vector<std::string>{"==== step 04: 04 · VMD · visualisation - bash apt1_04_vmd_20261015-1432.sh",
                                               "vmd NewCartoon"}));
#endif
    // a selection of the reader alone: not started either (MDATK 0.1.0 would run it, WR-01)
    run = wf::selectRun(plan, std::vector<std::string>{"m"});
    EXPECT_TRUE(run.broken.empty());
    ASSERT_EQ(run.notStarted.size(), 1u);
    EXPECT_EQ(run.notStarted[0].nodeId, "m");
    EXPECT_TRUE(run.jobs.empty());
    // without errors upstream every selected step runs; the separate script is listed, never started
    core::WorkflowParams good = brokenPlan(tmp.path());
    writeFile(tmp / "model.pdb", "x");
    good.nodes[0].files = Table{{"structure", utf8(tmp / "model.pdb")}};
    wf::Plan ok(good, options(*registry, tmp / "plan"));
    run = wf::selectRun(ok, std::nullopt, false);
    EXPECT_TRUE(run.broken.empty() && run.notStarted.empty() && run.stale.empty());
    EXPECT_EQ(run.ids, std::nullopt);
    EXPECT_EQ(ids(run.jobs), (std::vector<std::string>{"b", "m", "v"}));
    EXPECT_EQ(run.separate, std::vector<std::string>{utf8(tmp / "plan" / "03_amber-md" / "apt1_03_amber-prod_20261015-1432.sh")});
    ok.write();
#ifndef _WIN32
    lines.clear();  // the scripts run in order; the separate script is never started
    wf::runJobs(run.jobs, quiet(&lines));
    EXPECT_TRUE(contains(lines, "md ../01_amber-build/apt1_01_parmed_20261015-1432.parm7"));
    EXPECT_FALSE(fs::exists(tmp / "plan" / "03_amber-md" / "prod.started"));
#endif
}

TEST(RunSelection, AFailedGeneratorIsAStepWithErrors) {  // WP-01 in a run
    TempDir tmp;
    auto registry = stubs();
    core::WorkflowParams w;
    w.project_name = "apt1";
    w.stamp = kStamp;
    w.nodes = {node("g", "gromacs", 1), node("v", "vmd", 2)};
    w.edges = {edge("g", "topology", "v", "topology")};
    wf::Plan plan(w, options(*registry, tmp / "plan"));
    const wf::RunSelection run = wf::selectRun(plan);
    ASSERT_EQ(run.broken.size(), 1u);
    EXPECT_EQ(run.broken[0].errors, std::vector<std::string>{"internal error while writing this step: boom"});
    ASSERT_EQ(run.notStarted.size(), 1u);
    EXPECT_EQ(run.notStarted[0].nodeId, "v");
    EXPECT_TRUE(run.jobs.empty());
}

TEST(RunSelection, FilesWrittenWithOtherSettings) {  // WG-13, D14
    TempDir tmp;
    writeFile(tmp / "t.parm7", "x");
    auto registry = stubs();
    core::WorkflowParams w;
    w.project_name = "apt1";
    w.stamp = kStamp;
    w.nodes = {node("v", "vmd", 1, Table{{"topology", utf8(tmp / "t.parm7")}})};
    {
        wf::Plan plan(w, options(*registry, tmp / "plan"));
        plan.write();
        EXPECT_TRUE(wf::staleSteps(plan).empty());
    }
    const fs::path script = tmp / "plan" / "01_vmd" / "apt1_01_vmd_20261015-1432.sh";
    const fs::path tcl = tmp / "plan" / "01_vmd" / "apt1_01_vmd_20261015-1432.tcl";
    // another day, another version: the same files
    std::string text = readFile(script);
    const std::size_t at = text.find("MDBridge 0.7.0 on ");
    ASSERT_NE(at, std::string::npos);
    text.replace(at, 28, "MDBridge 0.9.1-rc1 on 2020-01-01");
    writeFile(script, text);
    {
        wf::Plan plan(w, options(*registry, tmp / "plan"));
        EXPECT_TRUE(wf::staleSteps(plan).empty());
    }
    // other settings
    w.nodes[0].settings = Table{{"rna_style", "Licorice"}};
    {
        wf::Plan plan(w, options(*registry, tmp / "plan"));
        const wf::RunSelection run = wf::selectRun(plan);
        ASSERT_EQ(run.stale.size(), 1u);
        EXPECT_FALSE(run.stale[0].unwritten);
        EXPECT_EQ(run.stale[0].message(), "step 01: its files on disk were written with other settings; write the plan first");
        EXPECT_EQ(ids(run.jobs), std::vector<std::string>{"v"});  // the caller decides (--force)
        EXPECT_TRUE(wf::selectRun(plan, std::nullopt, false).stale.empty());
        fs::remove(tcl);  // one file differs, another is missing: "other settings"
        EXPECT_FALSE(wf::staleSteps(plan).at(0).unwritten);
    }
    w.nodes[0].settings = {};
    wf::Plan plan(w, options(*registry, tmp / "plan"));
    const std::vector<wf::StaleStep> stale = wf::staleSteps(plan);  // only missing
    ASSERT_EQ(stale.size(), 1u);
    EXPECT_TRUE(stale[0].unwritten);
    EXPECT_TRUE(wf::staleSteps(plan, std::vector<std::string>{}).empty());
}

}  // namespace
