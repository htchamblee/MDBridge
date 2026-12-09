#pragma once
// Running the scripts of a plan when the user asks for it (`workflow run`, `write --run`, the
// planner's Run…): MDATK v0.0.4.1's mdatk/workflows/runner.py with the fixes of docs/DIFFERENCES.md
// "Workflow: the runner" (WG-02 run, WG-13, WG-16, WR-01 ... WR-06).
//
// Generated scripts are meant to be reviewed and normally run by hand. On request the runner runs
// each step's main script (role "run") in plan order with `bash <script>` in the script's directory,
// in a session of its own, streams its output line by line and appends one entry per script to the
// project's step log. The first script that fails stops the run. Scripts marked "run separately"
// are started only when the jobs include them (Plan::jobs(ids, true): MDATK 0.0.10 / 0.0.13), each after
// its step's main script, which then runs once more. The main script of a step with such a script exits
// with status 75 (kWaitingStatus) until that script has finished, or exits 0 leaving <script>.waiting:
// the step is then waiting, which is no failure, but the steps that read from it are not started (WG-46).
// Every script runs with MDATK_LOCAL=1 (text::kLocalVariable: a separately run script activates its conda
// environment only then, WG-45). On Windows nothing runs (owner decision D12): runnerProblem() says why.
//
// Before a run, selectRun() leaves out the steps with errors and every step that reads from one
// (WG-02) and finds the steps whose files on disk are not what their settings write (WG-13).

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mdbridge/core/errors.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace mdbridge::workflow {

using Environment = std::vector<std::pair<std::string, std::string>>;
using LineFunction = std::function<void(const std::string& line)>;

// runner_problem: why the generated scripts cannot be run on this computer (Windows: written, not
// run, D12; no bash on PATH), std::nullopt when they can.
std::optional<std::string> runnerProblem();

// A script that exited with a non-zero status, or could not be started (its file missing, no bash).
// Logged with the summary "ScriptFailed: <message>" when it could not start.
class ScriptFailed : public core::NamedError {
public:
    explicit ScriptFailed(const std::string& message) : core::NamedError("ScriptFailed", message) {}
};

// The run was cancelled (options.cancelled, or core::Cancelled thrown by onLine: Ctrl-C);
// output() holds what the script printed until then.
class ScriptCancelled : public core::Cancelled {
public:
    ScriptCancelled(const std::string& message, std::string output)
        : core::Cancelled(message), m_output(std::move(output)) {}
    const std::string& output() const { return m_output; }

private:
    std::string m_output;
};

// What became of a job: queued (not started yet), running, ok, failed (non-zero exit, or it could
// not start), cancelled (stopped by a cancel, or not started because the run was cancelled),
// skipped (not started because an earlier script failed, or because a step it reads from waits),
// waiting (a main script that waits for its separately run script: MDATK 0.0.10 / 0.0.13, WG-46).
enum class JobState { Queued, Running, Ok, Failed, Cancelled, Skipped, Waiting };
std::string_view jobStateName(JobState state);

struct ScriptResult {
    ScriptJob job;
    JobState state = JobState::Ok;
    std::optional<int> returnCode;
    double durationSeconds = 0.0;
    std::string message = {};  // waiting: what it waits for (ScriptJob::waitingMessage)
};

// Whether the scripts get the environment of an interactive bash (~/.bashrc; MDATK 0.0.14, WR-03):
// Automatic: when MDBridge was started without a terminal (startedWithoutTerminal), as from the
// desktop menu; Always / Never regardless.
enum class ShellEnvironment { Automatic, Always, Never };

// MDBRIDGE_SHELL_ENV = 1 / 0 (also yes / no, true / false, on / off) decides Automatic instead of
// the terminal check (MDATK_SHELL_ENV).
inline constexpr std::string_view kShellEnvironmentVariable = "MDBRIDGE_SHELL_ENV";

struct RunnerOptions {
    // The project whose step log gets one entry per script ("" or not a file: none).
    std::filesystem::path project;
    // Every line: the runner's "==== step NN: <title> - bash <script>" lines, the notes about the
    // environment and the scripts' output (standard output and error merged, as they arrive). Called
    // on the runner's thread. An exception stops the script (its process group, as a cancel) and
    // propagates; core::Cancelled (Ctrl-C) is reported as ScriptCancelled with the step logged
    // "cancelled", others log the step "failed".
    LineFunction onLine;
    // When set: the scripts' standard error, line by line, apart from their output (which alone
    // goes to onLine then), as MDATK 0.0.11's on_stderr for RNAdo's output log; the step log's
    // output still holds both, in the order their lines arrived. Called on the runner's thread;
    // an exception is handled as one of onLine. The command line leaves it unset (merged output).
    LineFunction onStderr;
    // 0.0.11 step_marks: every line a script prints (and the runner's notes about its environment)
    // starts with its step number, "[03] ", in onLine and onStderr; the runner's own "==== step"
    // lines and the step log's output have none. Off for the command line.
    bool stepMarks = false;
    // The state of job `index` of the run (Queued for every job first). Exceptions are ignored.
    std::function<void(std::size_t index, const ScriptJob& job, JobState state)> onState;
    // Polled while a script runs (every 50 ms) and between scripts; true cancels the run: SIGTERM to
    // the script's process group, SIGKILL after terminateGrace, also for programs a finished script
    // left running (WG-16).
    std::function<bool()> cancelled;
    std::chrono::milliseconds terminateGrace{10000};
    // The environment the scripts start from (default: core::process::childEnvironment(), the
    // process's own without what the AppImage added).
    std::optional<Environment> environment;
    ShellEnvironment shellEnvironment = ShellEnvironment::Automatic;
    // How long bash -i may take to give its environment (MDATK: 30 s).
    std::chrono::milliseconds shellTimeout{30000};
};

struct ScriptRun {
    int exitCode = 0;
    std::string output;  // the lines the script printed, joined with "\n"
};

// run_script: `bash <path>` in the script's directory; returns when the script and every program it
// left running in its process group have ended (WG-16). Throws ScriptFailed (runnerProblem(), the
// script missing: "<path> does not exist (write the plan's files first)"), ScriptCancelled, or what
// onLine threw.
ScriptRun runScript(const std::string& path, const RunnerOptions& options = {});

// run_jobs: runs `jobs` one after the other, each logged in the project's step log (step "NN",
// the job's title and citations, command "bash <script>", directory, output, summary "exit status N";
// status ok / failed / cancelled / waiting). Stops at the first failure with ScriptFailed("<script> (step NN)
// exited with status N") and on a cancel with ScriptCancelled; the jobs after it are not started
// (onState: Skipped / Cancelled).
//
// The waiting exit (MDATK 0.0.10 / 0.0.13, WG-46): a main script of a step with separate scripts that exits
// with kWaitingStatus, or exits 0 leaving its <script>.waiting (when its text names that file), or exits 0 but
// never checks its separate scripts (written before the check: it cannot tell) waits: when the step's separate
// scripts are among `jobs` they run next (the job is ok, "(its separately run scripts run next)" in the
// summary) and then the job with `again`, whose exit decides; otherwise the job is Waiting (logged "waiting",
// "exit status N: waiting for a separately run script: <names>", and the line "==== step NN: <title> -
// <that message>"), and the later jobs of its step and of the steps that read from it are Skipped ("====
// step NN: <title> - not started (step MM waits for a separately run script)"), while the others go on. A
// separate script whose main script found it finished is not run ("<script> has already finished (its
// step's main script says so) - not run again"), nor is the main script again ("<script>: not run again
// (it found its separately run scripts finished and ran to its end)", or, for a script written before the
// check, "(written by an older MDBridge, it cannot tell whether its separately run scripts have
// finished)").
std::vector<ScriptResult> runJobs(const std::vector<ScriptJob>& jobs, const RunnerOptions& options = {});

// Whether a run's results hold a waiting step (`workflow run` then exits with kWaitingStatus).
bool anyWaiting(const std::vector<ScriptResult>& results);

// ---- the scripts' environment (MDATK 0.0.13, 0.0.14) ----------------------------------------------

// started_without_terminal: MDBRIDGE_SHELL_ENV in `environment` when set to a yes / no value; else
// true when TERM is unset, empty or "dumb" and none of standard input, output and error is a
// terminal (Windows: false).
bool startedWithoutTerminal(const Environment& environment);

// interactive_shell_env: the environment of `bash -i` started with `environment` (after ~/.bashrc,
// without the shell's own PWD, OLDPWD, SHLVL, _, PS1, PS2, PROMPT_COMMAND), read once per
// `environment` and kept; std::nullopt when bash cannot give it (a warning goes to onLine the first
// time).
std::optional<Environment> interactiveShellEnvironment(const Environment& environment, const LineFunction& onLine = {},
                                                       std::chrono::milliseconds timeout = std::chrono::seconds(30));

// Whether the script text calls conda (`conda activate`, `conda shell.bash`, `conda run` outside a
// comment), as the steps' Conda environment writes.
bool scriptUsesConda(std::string_view scriptText);

// conda_on_path: `environment` with conda's directory first on PATH when the script at `script` uses
// conda and conda is not on that PATH (conda init sets it up for interactive shells only): found
// through CONDA_EXE, the usual installation directories and ~/.conda/environments.txt (core::conda), its
// condabin directory, else that of bin/conda; a note goes to onLine. Unchanged otherwise (with a
// warning when no conda was found).
Environment condaOnPath(Environment environment, const std::string& script, const LineFunction& onLine = {});

struct ScriptEnvironment {
    Environment environment;
    bool fromShell = false;  // that of an interactive shell
};

// script_environ: the environment the script at `path` runs in: options.environment (or the child
// environment), replaced by the interactive shell's when options.shellEnvironment says so (with a
// note on onLine), then MDATK_LOCAL=1 (MDATK 0.0.13: run here, a separately run script activates its conda
// environment), then conda on PATH when the script uses it.
ScriptEnvironment scriptEnvironment(const std::string& path, const RunnerOptions& options);

// ---- before a run: WG-02 and WG-13 -------------------------------------------------------------

// improvements_workflow.mask(): "<MDBridge|MDATK|mdatk|mdbridge> <version>" -> "<name> <VERSION>"
// and dates (20YY-MM-DD) -> "<DATE>": what may differ between a plan's files written on another
// day or by another version and the files its settings write now.
std::string maskVersionAndDates(std::string_view text);

inline constexpr std::string_view kStaleFiles = "its files on disk were written with other settings; write the plan first";
inline constexpr std::string_view kUnwrittenFiles = "its files are not written yet; write the plan first";
inline constexpr std::string_view kNothingRun = "nothing was run (use --force to run the scripts on disk anyway)";

// A selected step with errors (WG-02): not run, and the steps that read from it are not started.
struct BrokenStep {
    std::string nodeId;
    std::string label;
    std::vector<std::string> errors;  // the messages of its error issues (or of a failed generator)
    // "<label> has errors and was not run: <errors joined by '; '>"
    std::string message() const;
};

// A selected step that reads, directly or not, from a step with errors (WG-02).
struct NotStartedStep {
    std::string nodeId;
    std::string label;
    // "<label>: not started (it reads from a step with errors)"
    std::string message() const;
};

// A step whose files on disk are not what its settings write (WG-13, owner decision D14).
struct StaleStep {
    std::string nodeId;
    std::int64_t step = 0;
    bool unwritten = false;  // a file is missing (else: one differs)
    // "step NN: <kStaleFiles or kUnwrittenFiles>"
    std::string message() const;
};

struct RunSelection {
    std::vector<BrokenStep> broken;
    std::vector<NotStartedStep> notStarted;
    std::vector<StaleStep> stale;  // of `ids` (empty when not checked)
    Selection ids;                 // the steps that run: the selection without `broken` and their readers
    std::vector<ScriptJob> jobs;   // plan.jobs(ids)
    std::vector<std::string> separate;  // plan.separateScripts(ids): listed, started only with withSeparate
    // plan.jobs(ids, true): with each step's separate scripts after its main script, which then runs again
    // (MDATK 0.0.10 / 0.0.13, WG-46); empty when no step has one
    std::vector<ScriptJob> withSeparate;
};

// The steps of `ids` (all by default) a run starts, as `workflow run` and the planner's Run… decide
// (MDATK 0.1.0 cli._run_plan_scripts): the selected steps that write files and have errors or whose
// generator failed (WP-01) are `broken`, the selected steps that read from them or from any other
// step with errors (through connections, directly or not; WR-01) are `notStarted`, the rest run. With checkFiles, `stale` lists those of the rest whose
// files differ from what plan.files() generates now (dates and versions masked) or are missing
// (D14: the caller runs nothing then, unless forced). Generates the files of the selected steps.
RunSelection selectRun(Plan& plan, const Selection& ids = std::nullopt, bool checkFiles = true);

// D14 alone: the steps of `ids` (plan order; steps that write files and have no errors) whose
// files on disk differ from what their settings write or are missing.
std::vector<StaleStep> staleSteps(Plan& plan, const Selection& ids = std::nullopt);

}  // namespace mdbridge::workflow
