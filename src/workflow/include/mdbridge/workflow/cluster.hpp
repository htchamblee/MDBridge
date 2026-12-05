#pragma once
// Cluster mode (milestone 8 W1-D, owner decision D12; docs/specs/m8-plan.md section 2.3): the scripts of
// a plan run on a machine where MDBridge is not installed. MDBridge-only, MDATK has no counterpart
// (DIFFERENCES WG-30 ... WG-32).
//
// A plan with [workflow] cluster_mode = true hands every script of a step that calls "$MDBRIDGE" to
// transform():
//
// - A, where possible: an MDBridge call whose inputs exist when the plan is written (a hand-picked
//   file, a file this plan writes, the result of an earlier such call, an upstream step's output that
//   is already on this machine) runs while the plan is written (Plan::write, through
//   PlanOptions::mdbridgeCommand). The script keeps the call's comment and instead checks with
//   sha256sum that its input (when it is present there) and its result are the ones of that run:
//   "ERROR: the input changed since the plan was written: write the plan again".
// - D, where necessary: a call that needs a file only the cluster makes (a file an earlier line of the
//   script writes, an upstream output not on this machine, or AmberTools' files when this machine has
//   no AmberTools) splits the script into cluster stages. A cluster stage ends by packing what the
//   following local stage needs, with its SHA-256 list, into <project>_<NN>_stage<k>-return[_<stamp>].tar.gz;
//   `mdbridge workflow continue` (RNAdo: Continue...) checks and unpacks it, runs the stage's MDBridge
//   calls and packs their results into <project>_<NN>_stage<k+1>-upload[_<stamp>].tar.gz, which the next
//   cluster stage checks and unpacks before it starts. AmberTools' files are packed under their
//   $AMBERHOME-relative paths (io::amber::cp / tip4p2005 amberFiles()) in <step directory>/amberhome/.
//   Local calls whose results no later cluster line reads wait for the end of the cluster stage, so a
//   step with several of them (restraint dictionaries) stops once.
//
// The MDBRIDGE lines (text::mdbridgeLines) leave the scripts: no cluster script calls MDBridge.
// A step's stages are described in <project>_<NN>_stages[_<stamp>].json beside its scripts, which
// `workflow continue` reads on this machine.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/context.hpp"

namespace mdbridge::workflow::cluster {

// Runs one MDBridge command in this program: `args` are the words after the program name (paths
// absolute), `messages` gets what it printed; gives its exit status.
using Command = std::function<int(const std::vector<std::string>& args, std::string& messages)>;

// The text the scripts carry where a SHA-256 goes until the plan is written ("<hash>  <path>" lines of a
// sha256sum check list): previews and the summary show it, Plan::write puts in the hashes.
inline constexpr std::string_view kHashPlaceholder = "<SHA-256 when the plan is written>";
// The word of $AMBERHOME in an MDBridge call ("$AMBERHOME" unquoted by the shell).
inline constexpr std::string_view kAmberhomeWord = "$AMBERHOME";
// The directory (step-relative) AmberTools' files are packed into for a local stage.
inline constexpr std::string_view kAmberhomeCopy = "amberhome";

// An MDBridge call: its words after "$MDBRIDGE" and which of them are paths (relative to the step
// directory, absolute, or kAmberhomeWord).
struct Call {
    std::string label;  // "mdbridge pdb prep"
    std::vector<std::string> words;
    std::vector<std::size_t> paths;
    std::vector<std::string> outputs;  // step-relative (or absolute) as in the script, normalised
    std::vector<std::string> optionalOutputs;  // written only in some cases (lj_1264_pol_cp.dat)
};

// A local stage (D): what continues after cluster stage `after`.
struct LocalStage {
    int after = 1;
    std::string returnName;                 // file name in the step directory
    std::vector<std::string> returnFiles;   // plan-relative files / directories the cluster packs
    std::vector<std::string> amberFiles;    // $AMBERHOME-relative, packed under <step>/amberhome/
    std::vector<Call> calls;
    std::vector<std::string> uploadFiles;   // plan-relative (the calls' outputs)
    std::vector<std::string> optionalUploadFiles;
    std::string uploadName;
    std::string nextScript;                 // the cluster stage after it (file name)
};

// What transform() made of one step's files.
struct StepPlan {
    bool used = false;               // the step's scripts called MDBridge
    std::vector<GeneratedFile> files;
    std::vector<Call> writeTime;     // A: run by Plan::write in this order
    std::vector<LocalStage> stages;  // D: empty when every call runs at write time
    int clusterStages = 1;
    std::vector<std::string> scripts;  // the cluster stages' scripts, in order
    std::string manifest;              // the stages file's name ("" without stages)
};

struct Options {
    // AmberTools' directory on this machine ("" when it has none): calls that read it run at write time.
    std::string amberhome;
    // StepContext::mdbridge: how the scripts would start MDBridge (the MDBRIDGE lines to remove).
    std::string mdbridge = "mdbridge";
};

// The step's files with cluster mode applied. Throws std::runtime_error (the step's generate error)
// for an MDBridge line it cannot handle (a pipe, a continuation line, an input outside the plan that
// only the cluster has).
StepPlan transform(std::vector<GeneratedFile> files, const StepContext& ctx, const Options& options);

// The summary's lines for a step (Markdown list items and text), empty when the step does not use
// MDBridge.
std::vector<std::string> summaryLines(const StepPlan& plan, const StepContext& ctx);
// A one-line description for the plan checks (an info issue).
std::string checkText(const StepPlan& plan);

// AmberTools' directory on this machine: $AMBERHOME, else the directory two levels above tleap on
// PATH, when dat/leap/lib/RNA.lib is there; "" otherwise.
std::string localAmberhome();

// The absolute words of `call` for running it: relative paths joined to `stepDir`, kAmberhomeWord
// replaced by `amberhome`.
std::vector<std::string> resolvedWords(const Call& call, const std::string& stepDir, const std::string& amberhome);

// `script` with each "<placeholder>  <path>" line's placeholder replaced by the SHA-256 of the file
// (relative paths from `stepDir`, "$AMBERHOME/..." under `amberhome`). Throws std::runtime_error
// naming a file that cannot be read.
std::string fillHashes(std::string_view script, const std::string& stepDir, const std::string& amberhome);
// Lines "<64 hex digits>  <path>" with the hash replaced by the placeholder (the runner compares the
// scripts on disk with the plan's).
std::string maskHashes(std::string_view text);

// ---- the local stage: `mdbridge workflow continue` ------------------------------------------------

struct ContinueResult {
    std::string root;        // the plan directory
    std::string folder;      // the step directory, plan-relative
    int stage = 0;           // the cluster stage that packed the tarball
    int stages = 0;          // the step's cluster stages
    std::string upload;      // absolute path of the upload tarball written
    std::string nextScript;  // plan-relative
    std::vector<std::string> ran;  // labels of the calls run
    std::string messages;          // what they printed
};

// Checks `tarball` (a return tarball) against its SHA-256 list, finds the plan directory (`root`, else
// the tarball's directory and the current one and their parents: where the step's stages file is),
// unpacks it there, runs the local stage's calls with `command` and packs the upload tarball into the
// step directory. Throws std::runtime_error with the reason (a changed file, a tarball of another
// plan, a failed call with its messages).
ContinueResult continueStage(const std::string& tarball, const std::string& root, const Command& command,
                             std::int64_t mtime = 0);

}  // namespace mdbridge::workflow::cluster
