// Running the plan's scripts (see runner.hpp): MDATK v0.0.4.1's mdatk/workflows/runner.py, the
// environment of MDATK 0.0.13 / 0.0.14 (conda_on_path, interactive_shell_env, script_environ) and
// 0.1.0's handling of steps with errors (cli._run_plan_scripts), with D14's check of the files.
#include "mdbridge/workflow/runner.hpp"

#include "mdbridge/workflow/cluster.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <system_error>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "mdbridge/core/clock.hpp"
#include "mdbridge/core/conda.hpp"
#include "mdbridge/core/naming.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/process.hpp"
#include "mdbridge/core/step_log.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/text.hpp"
#include "path_util.hpp"

namespace mdbridge::workflow {

namespace fs = std::filesystem;

namespace {

std::string join(const std::vector<std::string>& items, std::string_view separator) {
    std::string out;
    for (std::size_t k = 0; k < items.size(); ++k) {
        if (k) {
            out += separator;
        }
        out += items[k];
    }
    return out;
}

bool contains(const std::vector<std::string>& items, const std::string& item) {
    return std::find(items.begin(), items.end(), item) != items.end();
}

bool isSeparator(char c) {
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

// os.path.dirname: the part before the last separator, trailing separators removed unless it is
// only separators ("/x" -> "/", "x" -> "").
std::string dirname(std::string_view path) {
    std::size_t end = path.size();
    while (end > 0 && !isSeparator(path[end - 1])) {
        --end;
    }
    std::string head(path.substr(0, end));
    if (!head.empty() && head.find_first_not_of("/\\") != std::string::npos) {
        while (!head.empty() && isSeparator(head.back())) {
            head.pop_back();
        }
    }
    return head;
}

std::string value(const Environment& environment, std::string_view name) {
    for (const auto& [n, v] : environment) {
        if (n == name) {
            return v;
        }
    }
    return {};
}

void setValue(Environment& environment, const std::string& name, std::string text) {
    for (auto& [n, v] : environment) {
        if (n == name) {
            v = std::move(text);
            return;
        }
    }
    environment.emplace_back(name, std::move(text));
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return text;
}

std::string strip(std::string_view text) {
    const std::size_t start = text.find_first_not_of(" \t\r\n\v\f");
    if (start == std::string_view::npos) {
        return {};
    }
    const std::size_t end = text.find_last_not_of(" \t\r\n\v\f");
    return std::string(text.substr(start, end - start + 1));
}

// shutil.which(name, path=pathValue) on POSIX: the first executable regular file in the directories of
// `pathValue` (an empty entry is the current directory).
std::optional<std::string> whichIn(std::string_view name, std::string_view pathValue) {
#ifdef _WIN32
    (void)pathValue;
    return core::process::which(name);
#else
    std::size_t start = 0;
    while (true) {
        const std::size_t end = pathValue.find(':', start);
        std::string folder(pathValue.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
        if (folder.empty()) {
            folder = ".";
        }
        const std::string candidate = folder + (folder.back() == '/' ? "" : "/") + std::string(name);
        if (core::process::isExecutableFile(candidate)) {
            return candidate;
        }
        if (end == std::string_view::npos) {
            return std::nullopt;
        }
        start = end + 1;
    }
#endif
}

std::optional<std::string> readBytes(const std::string& path) {
    std::ifstream in(core::pathFromUtf8(path), std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) {
        return std::nullopt;
    }
    return text;
}

void say(const LineFunction& onLine, const std::string& line) {
    if (onLine) {
        onLine(line);
    }
}

// "30" for 30 s, as Python's f"{timeout:g}"
std::string seconds(std::chrono::milliseconds duration) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%g", static_cast<double>(duration.count()) / 1000.0);
    return buffer;
}

bool isWord(char c) {
    const auto u = static_cast<unsigned char>(c);
    return (u >= '0' && u <= '9') || (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || u == '_' || u >= 0x80;
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

}  // namespace

// ---- states and problems ------------------------------------------------------------------------

std::string_view jobStateName(JobState state) {
    switch (state) {
    case JobState::Queued:
        return "queued";
    case JobState::Running:
        return "running";
    case JobState::Ok:
        return "ok";
    case JobState::Failed:
        return "failed";
    case JobState::Cancelled:
        return "cancelled";
    case JobState::Skipped:
        return "skipped";
    case JobState::Waiting:
        return "waiting";
    }
    return "unknown";
}

std::optional<std::string> runnerProblem() {
#ifdef _WIN32
    // D12: MDATK's behaviour (written, not run) and message
    return std::string(
        "The generated scripts are bash scripts for Linux; MDBridge on Windows writes them but cannot run them. "
        "Copy the project directory to a Linux machine or cluster, or open it in WSL (Windows Subsystem for Linux), "
        "and run each script there with: bash <script>");
#else
    if (!core::process::which("bash")) {
        return std::string("bash was not found on PATH; the generated scripts need bash (Linux, a cluster or WSL)");
    }
    return std::nullopt;
#endif
}

// ---- the environment ----------------------------------------------------------------------------

bool startedWithoutTerminal(const Environment& environment) {
    const std::string flag = lower(strip(value(environment, kShellEnvironmentVariable)));
    if (flag == "1" || flag == "yes" || flag == "true" || flag == "on") {
        return true;
    }
    if (flag == "0" || flag == "no" || flag == "false" || flag == "off") {
        return false;
    }
#ifdef _WIN32
    return false;  // the scripts do not run there (D12)
#else
    const std::string term = value(environment, "TERM");
    if (!term.empty() && term != "dumb") {
        return false;
    }
    for (int fd = 0; fd < 3; ++fd) {
        if (::isatty(fd) == 1) {
            return false;
        }
    }
    return true;
#endif
}

std::optional<Environment> interactiveShellEnvironment(const Environment& environment, const LineFunction& onLine,
                                                       std::chrono::milliseconds timeout) {
    static std::mutex lock;
    static std::map<Environment, std::optional<Environment>> cache;
    const std::lock_guard<std::mutex> guard(lock);
    if (const auto it = cache.find(environment); it != cache.end()) {
        return it->second;
    }
    std::optional<Environment> result;
    std::string problem;
    std::string path = value(environment, "PATH");
    const std::optional<std::string> bash = whichIn("bash", path.empty() ? "/bin:/usr/bin" : path);
    if (!bash) {
        problem = "bash not found";
    } else {
        static constexpr std::string_view kMark = "__MDBRIDGE_SHELL_ENV__";
        core::process::RunOptions options;
        options.environment = environment;
        options.newSession = true;  // no terminal: bash -i only says it has no job control (discarded)
        options.terminateGrace = std::chrono::milliseconds(1000);
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        options.cancelled = [deadline] { return std::chrono::steady_clock::now() >= deadline; };
        std::string output;
        options.onOutput = [&output](std::string_view chunk) { output.append(chunk); };
        try {
            // what ~/.bashrc prints comes before the mark; standard error is dropped after it
            const core::process::Result run = core::process::run(
                {*bash, "-i", "-c", "exec 2>/dev/null; printf '\\0" + std::string(kMark) + "\\0'; env -0"}, options);
            const std::string marker = std::string(1, '\0') + std::string(kMark) + std::string(1, '\0');
            const std::size_t at = output.find(marker);
            if (run.cancelled) {
                problem = "bash -i did not finish within " + seconds(timeout) + " s";
            } else if (at == std::string::npos) {
                problem = "bash -i exited with status " + std::to_string(run.exitCode) + " before printing it";
            } else {
                static const std::set<std::string, std::less<>> drop{"PWD", "OLDPWD", "SHLVL", "_", "PS1", "PS2",
                                                                     "PROMPT_COMMAND"};
                result = Environment{};
                std::size_t start = at + marker.size();
                while (start < output.size()) {
                    std::size_t end = output.find('\0', start);
                    if (end == std::string::npos) {
                        end = output.size();
                    }
                    const std::string_view item = std::string_view(output).substr(start, end - start);
                    const std::size_t eq = item.find('=');
                    if (eq != std::string_view::npos && eq > 0 && drop.count(item.substr(0, eq)) == 0) {
                        result->emplace_back(std::string(item.substr(0, eq)), std::string(item.substr(eq + 1)));
                    }
                    start = end + 1;
                }
            }
        } catch (const std::exception& error) {
            problem = error.what();
        }
    }
    if (!result) {
        say(onLine, "WARNING: MDBridge was started without a terminal, and the environment of an interactive shell "
                    "(~/.bashrc) could not be read (" + problem + "); programs set up there may be missing: add "
                    "their set-up to the step's Setup commands, or start MDBridge from a terminal");
    }
    cache.emplace(environment, result);
    return result;
}

bool scriptUsesConda(std::string_view text) {
    // (?m)^[^#\n]*\bconda\s+(?:activate|shell\.bash|run)\b
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(start, end - start);
        line = line.substr(0, line.find('#'));
        for (std::size_t at = line.find("conda"); at != std::string_view::npos; at = line.find("conda", at + 1)) {
            if (at > 0 && isWord(line[at - 1])) {
                continue;
            }
            std::size_t k = at + 5;
            const std::size_t spaces = k;
            while (k < line.size() && (line[k] == ' ' || line[k] == '\t' || line[k] == '\r' || line[k] == '\v' ||
                                       line[k] == '\f')) {
                ++k;
            }
            if (k == spaces) {
                continue;
            }
            for (std::string_view word : {std::string_view("activate"), std::string_view("shell.bash"), std::string_view("run")}) {
                if (line.substr(k, word.size()) == word && (k + word.size() == line.size() || !isWord(line[k + word.size()]))) {
                    return true;
                }
            }
        }
        start = end + 1;
    }
    return false;
}

Environment condaOnPath(Environment environment, const std::string& script, const LineFunction& onLine) {
    const std::optional<std::string> text = readBytes(script);
    if (!text || !scriptUsesConda(*text)) {
        return environment;
    }
    std::string path = value(environment, "PATH");
    if (path.empty()) {
        path = "/bin:/usr/bin";  // os.defpath
    }
    if (whichIn("conda", path)) {
        return environment;
    }
    std::vector<std::string> roots;
    if (const std::string exe = value(environment, "CONDA_EXE"); !exe.empty()) {
        roots.push_back(dirname(dirname(exe)));
    }
    for (const std::string& root : core::conda::candidateRoots()) {
        roots.push_back(root);
    }
    for (const core::conda::CondaEnv& env : core::conda::findEnvs(std::vector<std::string>{}, true)) {
        roots.push_back(env.root);  // the installations of the environments ~/.conda/environments.txt lists
    }
    std::string found;
    for (const std::string& root : roots) {
        for (const char* rel : {"condabin/conda", "bin/conda"}) {
            const std::string candidate = detail::joinPath(root, rel);
            if (core::process::isExecutableFile(candidate)) {
                found = candidate;
                break;
            }
        }
        if (!found.empty()) {
            break;
        }
    }
    if (found.empty()) {
        say(onLine, "WARNING: the script uses conda, but conda is not on PATH here (conda init sets it up for "
                    "interactive shells only) and was not found in the usual places; set CONDA_EXE to the conda "
                    "program, or start MDBridge from a terminal where conda works");
        return environment;
    }
    setValue(environment, "PATH", dirname(found) + ":" + path);
    say(onLine, "conda is not on PATH here (conda init sets it up for interactive shells only): using " + found);
    return environment;
}

ScriptEnvironment scriptEnvironment(const std::string& path, const RunnerOptions& options) {
    ScriptEnvironment out;
    out.environment = options.environment ? *options.environment : core::process::childEnvironment();
    bool shell = false;
    switch (options.shellEnvironment) {
    case ShellEnvironment::Always:
        shell = true;
        break;
    case ShellEnvironment::Never:
        shell = false;
        break;
    case ShellEnvironment::Automatic:
        shell = startedWithoutTerminal(out.environment);
        break;
    }
    if (shell) {
        if (std::optional<Environment> fromShell =
                interactiveShellEnvironment(out.environment, options.onLine, options.shellTimeout)) {
            out.environment = std::move(*fromShell);
            out.fromShell = true;
            say(options.onLine, "MDBridge was started without a terminal: the script gets the environment of an "
                                "interactive shell (~/.bashrc), as from a terminal");
        }
    }
    // run here by MDBridge: a separately run script activates its conda environment (MDATK 0.0.13, WG-45)
    setValue(out.environment, std::string(text::kLocalVariable), "1");
    out.environment = condaOnPath(std::move(out.environment), path, options.onLine);
    return out;
}

// ---- running ------------------------------------------------------------------------------------

ScriptRun runScript(const std::string& path, const RunnerOptions& options) {
    if (const std::optional<std::string> problem = runnerProblem()) {
        throw ScriptFailed(*problem);
    }
    const std::optional<std::string> bash = core::process::which("bash");
    std::error_code ec;
    if (!fs::is_regular_file(core::pathFromUtf8(path), ec)) {
        throw ScriptFailed(path + " does not exist (write the plan's files first)");
    }
    ScriptEnvironment environment = scriptEnvironment(path, options);
    std::vector<std::string> captured;
    core::process::LineSplitter splitter(core::process::LineSplitter::Mode::Universal);
    core::process::LineSplitter errorSplitter(core::process::LineSplitter::Mode::Universal);
    const auto deliver = [&](std::string line) {
        captured.push_back(std::move(line));
        say(options.onLine, captured.back());
    };
    // standard error apart (RNAdo); captured with the output in the order the lines arrive
    const auto deliverError = [&](std::string line) {
        captured.push_back(std::move(line));
        say(options.onStderr, captured.back());
    };
    core::process::RunOptions run;
    const std::string folder = dirname(path);
    run.workingDirectory = core::pathFromUtf8(folder.empty() ? std::string(".") : folder);
    run.environment = std::move(environment.environment);
    run.newSession = true;   // the script never sees the terminal's Ctrl-C: the runner stops it
    run.untilAllEnd = true;  // WG-16: a program the script left running belongs to the run
    run.terminateGrace = options.terminateGrace;
    run.cancelled = options.cancelled;
    run.onOutput = [&](std::string_view chunk) {
        for (std::string& line : splitter.add(chunk)) {
            deliver(std::move(line));
        }
    };
    if (options.onStderr) {
        run.onError = [&](std::string_view chunk) {
            for (std::string& line : errorSplitter.add(chunk)) {
                deliverError(std::move(line));
            }
        };
    }
    core::process::Result result;
    try {
        result = core::process::run({*bash, path}, run);
        if (std::optional<std::string> rest = splitter.finish()) {
            deliver(std::move(*rest));
        }
        if (std::optional<std::string> rest = errorSplitter.finish()) {
            deliverError(std::move(*rest));
        }
    } catch (const core::Cancelled&) {  // Ctrl-C in onLine: the script was stopped
        throw ScriptCancelled("script run interrupted", join(captured, "\n"));
    } catch (const core::process::StartError& error) {
        throw ScriptFailed(error.what());
    }
    std::string output = join(captured, "\n");
    if (result.cancelled || (options.cancelled && options.cancelled())) {
        throw ScriptCancelled("script run cancelled", std::move(output));
    }
    return ScriptRun{result.exitCode, std::move(output)};
}

namespace {

// Whether the main script at `path` (its text) waits in the 'exit 0' mode: it leaves its <script>.waiting
// instead of exiting with kWaitingStatus (MDATK 0.0.13 runner._flags_waiting).
bool flagsWaiting(const std::string& text, const std::string& path) {
    return text.find(core::pathBasename(path) + std::string(kWaitingExtension)) != std::string::npos;
}

// Whether a step's main script checks that its separately run scripts have finished (older ones exit 0
// having run only the part before them: MDATK 0.0.10 runner._checks_separate).
bool checksSeparate(const std::string& path) {
    const std::string text = readBytes(path).value_or(std::string());
    return text.find("exit " + std::to_string(kWaitingStatus)) != std::string::npos || flagsWaiting(text, path);
}

// A main script in the 'exit 0' waiting mode that exited 0 left its waiting file: it waits.
bool leftWaiting(const std::string& path) {
    std::error_code ec;
    if (!fs::exists(core::pathFromUtf8(path + std::string(kWaitingExtension)), ec)) {
        return false;
    }
    return flagsWaiting(readBytes(path).value_or(std::string()), path);
}

}  // namespace

bool anyWaiting(const std::vector<ScriptResult>& results) {
    return std::any_of(results.begin(), results.end(), [](const ScriptResult& r) { return r.state == JobState::Waiting; });
}

std::vector<ScriptResult> runJobs(const std::vector<ScriptJob>& jobs, const RunnerOptions& options) {
    const auto state = [&](std::size_t index, JobState s) {
        if (options.onState) {
            try {
                options.onState(index, jobs[index], s);
            } catch (...) {  // a display callback never stops the run
            }
        }
    };
    const auto rest = [&](std::size_t index, JobState s) {
        for (std::size_t k = index + 1; k < jobs.size(); ++k) {
            state(k, s);
        }
    };
    for (std::size_t k = 0; k < jobs.size(); ++k) {
        state(k, JobState::Queued);
    }
    // WG-46 (MDATK 0.0.10 / 0.0.13): the steps with a main script among the jobs, those whose separate scripts
    // run next, the steps whose main script waited for them (they ran next) and those whose main script runs
    // again after them (not one written before the waiting check)
    std::set<std::string> withMain;
    std::set<std::string> separateNext;
    for (const ScriptJob& job : jobs) {
        if (!job.nodeId.empty()) {
            (job.role == kRoleRunSeparate ? separateNext : withMain).insert(job.nodeId);
        }
    }
    std::set<std::string> waited;
    std::set<std::string> rerun;
    std::vector<JobState> status(jobs.size(), JobState::Queued);
    std::vector<ScriptResult> results;
    for (std::size_t index = 0; index < jobs.size(); ++index) {
        const ScriptJob& job = jobs[index];
        if (options.cancelled && options.cancelled()) {  // cancelled between two scripts: start no other
            state(index, JobState::Cancelled);
            rest(index, JobState::Cancelled);
            throw ScriptCancelled("script run cancelled", "");
        }
        const std::string rel = core::pathBasename(job.path);
        const std::string number = core::stepLabel(job.step);
        // a step that waits (or was not started) keeps its later scripts and its readers from starting
        std::optional<std::size_t> blocked;
        for (std::size_t k = 0; k < index && !blocked; ++k) {
            const bool depends = !job.nodeId.empty() && !jobs[k].nodeId.empty() &&
                                 (jobs[k].nodeId == job.nodeId || contains(job.after, jobs[k].nodeId));
            if (depends && (status[k] == JobState::Waiting || status[k] == JobState::Skipped)) {
                blocked = k;
            }
        }
        if (blocked) {
            status[index] = JobState::Skipped;
            say(options.onLine, "==== step " + number + ": " + job.title + " - not started (step " +
                                    core::stepLabel(jobs[*blocked].step) + " " +
                                    (status[*blocked] == JobState::Waiting ? "waits for a separately run script"
                                                                           : "did not succeed") + ")");
            state(index, JobState::Skipped);
            results.push_back(ScriptResult{job, JobState::Skipped, std::nullopt, 0.0, {}});
            continue;
        }
        if (job.role == kRoleRunSeparate && withMain.count(job.nodeId) != 0 && waited.count(job.nodeId) == 0) {
            say(options.onLine, rel + " has already finished (its step's main script says so) - not run again");
            status[index] = JobState::Ok;
            state(index, JobState::Ok);
            results.push_back(ScriptResult{job, JobState::Ok, std::nullopt, 0.0, {}});
            continue;
        }
        if (job.again && rerun.count(job.nodeId) == 0) {
            say(options.onLine, rel + ": not run again (" +
                                    (waited.count(job.nodeId) != 0
                                         ? "written by an older MDBridge, it cannot tell whether its separately run scripts "
                                           "have finished)"
                                         : "it found its separately run scripts finished and ran to its end)"));
            status[index] = JobState::Ok;
            state(index, JobState::Ok);
            results.push_back(ScriptResult{job, JobState::Ok, std::nullopt, 0.0, {}});
            continue;
        }
        const double start = core::clockMonotonic();
        // 0.0.11 step_marks: the script's lines (and the notes about its environment) marked "[NN] "
        RunnerOptions scriptOptions = options;
        if (options.stepMarks) {
            const std::string mark = "[" + number + "] ";
            const auto marked = [&mark](const LineFunction& to) -> LineFunction {
                if (!to) {
                    return {};
                }
                return [to, mark](const std::string& line) { to(mark + line); };
            };
            scriptOptions.onLine = marked(options.onLine);
            scriptOptions.onStderr = marked(options.onStderr);
        }
        std::optional<int> code;
        JobState outcome = JobState::Ok;
        std::string message;
        try {
            say(options.onLine, "==== step " + number + ": " + job.title + " - bash " + rel);
            state(index, JobState::Running);
            core::logged(options.project, number, job.title, job.citations, [&](core::LogEntry& entry) {
                entry.command = "bash " + rel;
                entry.folder = dirname(job.path);
                ScriptRun run;
                try {
                    run = runScript(job.path, scriptOptions);
                } catch (const ScriptCancelled& cancelled) {
                    entry.output = cancelled.output();
                    throw;
                }
                entry.output = run.output;
                entry.summary = "exit status " + std::to_string(run.exitCode);
                code = run.exitCode;
                const bool isMain = job.role == kRoleRun && !job.separate.empty();
                // the 'exit 0' waiting mode: the script left <script>.waiting
                const bool flagged = isMain && run.exitCode == 0 && leftWaiting(job.path);
                // a main script written before the waiting check "succeeds" whether or not its separate script ran
                const bool legacy = isMain && run.exitCode == 0 && !flagged && !checksSeparate(job.path);
                if (isMain && (run.exitCode == kWaitingStatus || flagged || legacy)) {
                    if (separateNext.count(job.nodeId) != 0 && !job.again) {  // asked for: its separate scripts run
                        waited.insert(job.nodeId);                           // next, then this one again
                        if (!legacy) {
                            rerun.insert(job.nodeId);
                        }
                        entry.summary += " (its separately run scripts run next)";
                    } else {  // not a failure, but the step is not complete
                        message = job.waitingMessage() +
                                  (legacy ? " (" + rel + " was written by an older MDBridge and cannot tell whether "
                                                         "that script has finished: write the step again)"
                                          : std::string());
                        entry.status = "waiting";
                        entry.summary = "exit status " + std::to_string(run.exitCode) + ": " + message;
                        outcome = JobState::Waiting;
                    }
                } else if (run.exitCode != 0) {
                    throw ScriptFailed(rel + " (step " + number + ") exited with status " + std::to_string(run.exitCode));
                }
            });
        } catch (const core::Cancelled&) {
            state(index, JobState::Cancelled);
            rest(index, JobState::Cancelled);
            try {
                throw;
            } catch (const ScriptCancelled&) {
                throw;
            } catch (const core::Cancelled&) {  // Ctrl-C at the runner's own line: no script ran
                throw ScriptCancelled("script run interrupted", "");
            }
        } catch (...) {
            state(index, JobState::Failed);
            rest(index, JobState::Skipped);
            throw;
        }
        if (outcome == JobState::Waiting) {
            say(options.onLine, "==== step " + number + ": " + job.title + " - " + message);
        }
        status[index] = outcome;
        state(index, outcome);
        results.push_back(ScriptResult{job, outcome, code, core::clockMonotonic() - start, message});
    }
    return results;
}

// ---- before a run ---------------------------------------------------------------------------------

std::string maskVersionAndDates(std::string_view text) {
    static constexpr std::string_view kNames[] = {"MDBridge", "MDATK", "mdatk", "mdbridge"};
    const auto digits = [&text](std::size_t k) {
        const std::size_t from = k;
        while (k < text.size() && isDigit(text[k])) {
            ++k;
        }
        return k > from ? k : std::string_view::npos;
    };
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        const bool boundary = i == 0 || !isWord(text[i - 1]);
        if (boundary) {
            bool replaced = false;
            // \b(MDBridge|MDATK|mdatk|mdbridge) \d+\.\d+\.\d+(?:\.\d+)?(?:[-+][0-9A-Za-z.]+)?
            for (std::string_view name : kNames) {
                if (text.substr(i, name.size()) != name || i + name.size() >= text.size() || text[i + name.size()] != ' ') {
                    continue;
                }
                std::size_t k = i + name.size() + 1;
                bool ok = true;
                for (int part = 0; part < 3 && ok; ++part) {
                    if (part > 0) {
                        ok = k < text.size() && text[k] == '.';
                        ++k;
                    }
                    if (ok) {
                        k = digits(k);
                        ok = k != std::string_view::npos;
                    }
                }
                if (!ok) {
                    continue;
                }
                if (k + 1 < text.size() && text[k] == '.' && isDigit(text[k + 1])) {
                    k = digits(k + 1);
                }
                const auto suffix = [](char c) {
                    return isDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.';
                };
                if (k + 1 < text.size() && (text[k] == '-' || text[k] == '+') && suffix(text[k + 1])) {
                    ++k;
                    while (k < text.size() && suffix(text[k])) {
                        ++k;
                    }
                }
                out.append(name);
                out.append(" <VERSION>");
                i = k;
                replaced = true;
                break;
            }
            if (replaced) {
                continue;
            }
            // \b20\d\d-\d\d-\d\d\b
            if (i + 10 <= text.size() && text[i] == '2' && text[i + 1] == '0' && isDigit(text[i + 2]) &&
                isDigit(text[i + 3]) && text[i + 4] == '-' && isDigit(text[i + 5]) && isDigit(text[i + 6]) &&
                text[i + 7] == '-' && isDigit(text[i + 8]) && isDigit(text[i + 9]) &&
                (i + 10 == text.size() || !isWord(text[i + 10]))) {
                out.append("<DATE>");
                i += 10;
                continue;
            }
        }
        out += text[i];
        ++i;
    }
    return out;
}

std::string BrokenStep::message() const { return label + " has errors and was not run: " + join(errors, "; "); }

std::string NotStartedStep::message() const { return label + ": not started (it reads from a step with errors)"; }

std::string StaleStep::message() const {
    return "step " + core::stepLabel(step) + ": " + std::string(unwritten ? kUnwrittenFiles : kStaleFiles);
}

std::vector<StaleStep> staleSteps(Plan& plan, const Selection& ids) {
    std::vector<StaleStep> out;
    for (const std::string& id : plan.order()) {
        if (ids && !contains(*ids, id)) {
            continue;
        }
        const ResolvedStep& step = plan.at(id);
        if (!step.generates() || !step.ok() || !step.ctx) {
            continue;
        }
        bool differs = false;
        bool missing = false;
        for (const GeneratedFile& file : plan.files(id)) {
            const std::optional<std::string> disk = readBytes(detail::joinPath(plan.root(), step.ctx->fromOwn(file.name)));
            if (!disk) {
                missing = true;
                continue;
            }
            // as the plan writes it: with a final newline
            const std::string want = !file.content.empty() && file.content.back() == '\n' ? file.content : file.content + "\n";
            // cluster mode (WG-31): the SHA-256 written with the plan stand for the plan's placeholders
            if (maskVersionAndDates(cluster::maskHashes(*disk)) != maskVersionAndDates(want)) {
                differs = true;
            }
        }
        if (differs || missing) {
            out.push_back(StaleStep{id, step.node.step, !differs});
        }
    }
    return out;
}

RunSelection selectRun(Plan& plan, const Selection& ids, bool checkFiles) {
    RunSelection selection;
    std::vector<std::string> chosen;
    for (const std::string& id : plan.allStepIds()) {
        if (!ids || contains(*ids, id)) {
            chosen.push_back(id);
        }
    }
    std::vector<std::string> broken;
    for (const std::string& id : chosen) {
        const ResolvedStep& step = plan.at(id);
        if (!step.generates()) {
            continue;
        }
        std::vector<std::string> errors;
        if (!step.ok()) {
            for (const Issue& issue : step.issues) {
                if (issue.level == kError) {
                    errors.push_back(issue.message);
                }
            }
        } else {
            plan.files(id);  // WP-01: a generator that fails leaves its step without files
            if (!plan.at(id).generateError.empty()) {
                errors.push_back("internal error while writing this step: " + plan.at(id).generateError);
            }
        }
        if (!errors.empty() || !step.ok()) {
            broken.push_back(id);
            selection.broken.push_back(BrokenStep{id, step.label, std::move(errors)});
        }
    }
    // WG-02: the selected steps that read from a step with errors, directly or through other steps:
    // from a selected one (MDATK 0.1.0), and also from one outside the selection (WR-01)
    const std::vector<std::string> readers = broken.empty() ? std::vector<std::string>{} : plan.readersOf(broken);
    std::vector<std::string> run;
    for (const std::string& id : chosen) {
        if (contains(broken, id)) {
            continue;
        }
        if (contains(readers, id) || !plan.brokenSources(id).empty()) {
            if (plan.at(id).generates()) {
                selection.notStarted.push_back(NotStartedStep{id, plan.at(id).label});
            }
            continue;
        }
        run.push_back(id);
    }
    if (ids || run.size() != chosen.size()) {
        selection.ids = std::move(run);
    }
    if (checkFiles) {
        selection.stale = staleSteps(plan, selection.ids);
    }
    selection.jobs = plan.jobs(selection.ids);
    selection.separate = plan.separateScripts(selection.ids);
    if (!selection.separate.empty()) {
        selection.withSeparate = plan.jobs(selection.ids, true);
    }
    return selection;
}

}  // namespace mdbridge::workflow
