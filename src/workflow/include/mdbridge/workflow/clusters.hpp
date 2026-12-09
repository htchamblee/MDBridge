#pragma once
// Cluster profiles (milestone 9 C1; rows 10, 15, 69, 70 of docs/specs/m9-plan.md section 2.1; owner
// decision D9): the per-user description of a batch cluster that the MD steps' cluster job scripts use
// (wave C2), kept outside project files in <config>/mdatk/clusters.toml, the file MDATK uses, so that every
// project on this computer, and MDATK, use the same profiles and learnt speeds. A port of MDATK 0.1.4.1's
// mdatk/clusters.py (MDATK's own code), with the fixes of docs/DIFFERENCES.md CL-01 ... CL-07.
//
// A profile holds the job header (the scheduler's directives and what every job runs first), the module
// lines of each program family (kModules: a job loads only those of the programs its step runs), the GPU
// the jobs ask for, the cluster's queues (the lines that choose one and its wall-time limit), a cushion
// and the speeds of earlier runs: GPU, atoms, time step and seconds/ns read from finished pmemd .out files,
// from the .out logs of the OpenMM step's GPU runs and from NAMD's logs of GPU runs (learn(); each speed
// records its engine, as a GPU runs pmemd.cuda, OpenMM and NAMD at different speeds). A job's wall time
// (estimate()) is the ns of the stages it runs times the seconds/ns of the nearest earlier runs of its
// engine on that GPU, scaled to the system's atoms and time step, plus a few minutes, plus the cushion; the
// job goes into the shortest queue whose limit holds it.
//
// MDBridge keeps what it does not know: entries of the file, of a profile, a queue or a run speed that
// are not MDATK 0.1.4.1's are written back as they were (CL-01; MDATK drops them).

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mdbridge/core/value.hpp"

namespace mdbridge::workflow::clusters {

inline constexpr double kCushionMin = 1.0;  // percent
inline constexpr double kCushionMax = 20.0;
inline constexpr std::size_t kMaxBenchmarks = 400;  // per profile: the newest are kept
inline constexpr double kOverheadMin = 5.0;         // minutes per job (start-up, the main script's checks, dry copies)
inline constexpr double kPerMinStage = 2.0;         // minutes per energy minimisation the job runs
inline constexpr int kRoundMin = 5;                 // wall times are rounded up to this many minutes
inline constexpr std::size_t kNearest = 3;          // earlier runs that set a speed (the nearest in size)

struct Queue {
    std::string name = "gpu";
    double maxHours = 48.0;
    std::string directives;  // the lines that choose it, e.g. #SBATCH --partition=gpu
    core::Table extra;       // entries MDATK does not know, kept (CL-01)

    bool operator==(const Queue&) const = default;
};

// The MD engines whose speeds are learnt: pmemd.cuda, OpenMM on a GPU with a fixed-charge (Amber) system and
// with AMOEBA (polarisable), NAMD, and the two OpenMM systems in implicit solvent.
inline constexpr std::string_view kEngines[] = {"pmemd", "openmm", "openmm-amoeba", "namd", "openmm-gb",
                                                "openmm-amoeba-gk"};
bool knownEngine(std::string_view engine);
// ENGINE_LABELS: "OpenMM", "OpenMM AMOEBA", "NAMD", "OpenMM GB", "OpenMM AMOEBA GK"; "" for pmemd (and any
// other engine).
std::string_view engineLabel(std::string_view engine);

struct Benchmark {
    std::string gpu;  // as pmemd / OpenMM / NAMD name the device, e.g. NVIDIA A100-PCIE-40GB
    std::int64_t atoms = 0;
    double dt = 0.0;  // ps
    double sPerNs = 0.0;
    std::string when;    // date of the log file (YYYY-MM-DD, local time)
    std::string source;  // its absolute path
    std::string engine = "pmemd";
    core::Table extra;

    bool operator==(const Benchmark&) const = default;
    // The same run as MDATK compares two (the dataclass's fields; the kept entries do not count).
    bool sameRun(const Benchmark& other) const;
};

// The program families a profile sets up for the steps that use them: key, label, what the steps run.
struct ModuleFamily {
    std::string_view key;
    std::string_view label;
    std::string_view what;
};
inline constexpr ModuleFamily kModules[] = {
    {"amber", "Amber / AmberTools", "pmemd, sander, cpptraj, ParmEd"},
    {"openmm", "OpenMM", "the OpenMM step's helper"},
    {"gromacs", "GROMACS", "gmx"},
    {"namd", "NAMD", "namd3 / namd2"},
};
// The label of a family key ("" for an unknown key).
std::string_view moduleLabel(std::string_view key);

struct Profile {
    std::string name;
    std::string header;  // directives and commands every job runs, without the wall time and the queue
    std::string gpu;     // the GPU the jobs ask for, as part of the device's name (e.g. A100); "": any
    std::vector<Queue> queues{Queue{}};
    double cushion = 10.0;      // percent added to the estimate
    std::string timeDirective;  // "": from the scheduler ({time} HH:MM:SS, {hhmm} HH:MM, {minutes})
    std::string submit;         // "": from the scheduler ({name}, {file})
    std::vector<Benchmark> benchmarks;
    // the commands that set up each program family, run in the jobs of the steps that use it only
    std::string moduleAmber;
    std::string moduleOpenmm;
    std::string moduleGromacs;
    std::string moduleNamd;
    core::Table extra;

    bool operator==(const Profile&) const = default;

    // The module text of a family key (kModules), nullptr for another key.
    const std::string* module(std::string_view key) const;
    std::string* module(std::string_view key);
    // The setup commands of a family, one per line (';'-separated or on lines of their own).
    std::vector<std::string> moduleLines(std::string_view key) const;
    // The earlier runs on the profile's GPU (a GPU name containing gpu, any case; all for an empty gpu);
    // with `engine`, of that engine only.
    std::vector<Benchmark> speeds(std::string_view engine = {}) const;
};

// The lines of a job header that load modules (module load / add / swap, ml ...), stripped.
std::vector<std::string> headerModuleLines(std::string_view header);

// ---------------------------------------------------------------------------- the file

// <config>/mdatk/clusters.toml: $XDG_CONFIG_HOME/mdatk (else ~/.config/mdatk), as MDATK's and as the
// settings file MDATK and MDBridge share (core::sharedConfigDir()); on Windows MDBridge's own settings
// directory (%APPDATA%\MDBridge\clusters.toml), as for the settings file (CL-02).
std::filesystem::path profilesPath();

struct ProfilesFile {
    std::vector<Profile> profiles;
    core::Table extra;       // the file's other entries, kept (CL-01)
    std::string unreadable;  // why the file could not be read ("": it could, or there is none)
};

// The profiles of a file (profilesPath() for an empty path), read as MDATK 0.1.4.1 reads them: entries of
// [[profile]] without a name, or that are no table, are left out; text entries as text (str()), a queue's
// limit that is no number above zero the default 48 h, run speeds without usable numbers left out, the
// cushion within 1 ... 20 %, a profile without queues one default queue. No file: no profiles. A file that
// is no UTF-8 TOML, or whose `profile` is no array of tables, gives no profiles and the reason in
// `unreadable` (the Settings window's Clusters page reports it and keeps the file; the commands stop, CL-06).
// Never throws.
ProfilesFile readProfiles(const std::filesystem::path& path = {});
std::vector<Profile> loadProfiles(const std::filesystem::path& path = {});

// The text save_profiles writes (tomlio, MDATK's header comment), the kept entries in it.
std::string profilesText(const ProfilesFile& file);
// Writes the file (its directory made; a temporary file renamed over it). Throws
// std::filesystem::filesystem_error.
void saveProfiles(const ProfilesFile& file, const std::filesystem::path& path = {});
void saveProfiles(const std::vector<Profile>& profiles, const std::filesystem::path& path = {});

// The profile named `name` (stripped); nullptr when there is none.
const Profile* find(std::string_view name, const std::vector<Profile>& profiles);
Profile* find(std::string_view name, std::vector<Profile>& profiles);

// The cushion as a profile keeps it: a number, else 10; NaN 10; within 1 ... 20.
double clampCushion(const core::Value& value);
double clampCushion(double value);

// ---------------------------------------------------------------------------- speeds from run logs

// The engine of an OpenMM step's run by the system its log names: "openmm-amoeba-gk", "openmm-amoeba",
// "openmm-gb", else "openmm".
std::string openmmEngine(std::string_view text);
// The speed of a finished MD run of the OpenMM step on a GPU platform (CUDA, OpenCL, HIP), from its log
// text; nullopt for anything else. `path` is the log file (date and source).
std::optional<Benchmark> parseOpenmmLog(std::string_view text, const std::filesystem::path& path);
// The speed of a finished NAMD MD run on a GPU (its log): the last "Benchmark time" (days/ns), else the
// wall clock over the ns run; engine "namd".
std::optional<Benchmark> parseNamdLog(std::string_view text, const std::filesystem::path& path);
// The speed of a finished pmemd.cuda MD run (its .out file), of an OpenMM step's GPU run (its .out log,
// which starts with "MDATK-OpenMM") or of a NAMD GPU run (its .log); nullopt for anything else (a
// minimisation, a CPU run, a run that has not finished, a file that cannot be read).
std::optional<Benchmark> parseOut(const std::filesystem::path& path);
// The log files of `paths`: a file as it is, a folder searched for .out and .log files (superseded/ left
// out), in name order folder by folder (CL-04); only regular files (CL-03).
std::vector<std::filesystem::path> outFiles(const std::vector<std::filesystem::path>& paths);
// Adds the speeds of the finished runs in `paths` to the profile (a file read before is replaced) and
// gives the new ones (not those it already had, unchanged); at most kMaxBenchmarks are kept. Not saved.
std::vector<Benchmark> learn(Profile& profile, const std::vector<std::filesystem::path>& paths);

// ---------------------------------------------------------------------------- wall time

struct Estimate {
    double seconds = 0.0;  // the wall time asked for (cushion included, rounded up)
    Queue queue;
    int jobs = 1;       // > 1: longer than the longest queue, that many jobs one after the other
    std::string basis;  // how it was worked out, for the job file and the planner
};

struct Speed {
    double secondsPerNs = 0.0;
    std::vector<Benchmark> runs;  // the runs it came from (not `near`: a macro of <windows.h>)
};

// Seconds per ns of a system of `atoms` atoms at time step `dt` on the profile's GPU with `engine`: the
// median of the kNearest runs of that engine nearest in size, each scaled by atoms and time step; nullopt
// without one.
std::optional<Speed> speed(const Profile& profile, std::int64_t atoms, double dt, std::string_view engine = "pmemd");

// The shortest queue whose limit holds `seconds`, and 1; else the longest and the number of jobs in a row.
// A profile without queues has the default one (CL-05).
std::pair<Queue, int> queueFor(const Profile& profile, double seconds);

struct MdStage {
    double ns = 0.0;
    double dt = 0.0;  // ps
};
// The wall time of a job that runs the MD stages `md` and `minimisations` energy minimisations on a system
// of `atoms` atoms with `engine`; nullopt without an earlier run of that engine on the profile's GPU.
std::optional<Estimate> estimate(const Profile& profile, std::int64_t atoms, const std::vector<MdStage>& md,
                                 int minimisations = 0, std::string_view engine = "pmemd");

// H:MM:00, whole minutes rounded up (a limit such as 1.1 h * 3600 is not rounded up past its minute).
std::string hms(double seconds);
// The wall-time directive: the profile's own ({time}, {hhmm}, {minutes}) or the scheduler's ("Slurm",
// "PBS / Torque", "LSF", "Grid Engine"; "" for another).
std::string timeLine(const Profile& profile, std::string_view scheduler, double seconds);
// (the lines without their wall time, what was left out): a wall-time line goes, and of a PBS / Grid
// Engine resource list that asks for more than the wall time only that entry.
std::pair<std::vector<std::string>, std::vector<std::string>> withoutTime(const std::vector<std::string>& lines);
// A wall-time directive line (#SBATCH --time / -t, #PBS -l walltime, #BSUB -W, #$ -l h_rt).
bool isTimeLine(std::string_view line);

// A starting point for a new profile: Slurm, one A100, a 48 h queue and a 168 h one, TAMU HPRC Grace's
// module lines (December 2026).
Profile graceExample();

// The atom count of a system file: an Amber topology (POINTERS), a GROMACS .gro, a PDB; nullopt if unknown.
std::optional<std::int64_t> atomsIn(const std::filesystem::path& path);

}  // namespace mdbridge::workflow::clusters
