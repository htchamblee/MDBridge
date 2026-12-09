// The cluster profiles of milestone 9 C1 (src/workflow/clusters.cpp, a port of MDATK 0.1.4.1's mdatk/clusters.py;
// docs/DIFFERENCES.md CL-01 ... CL-07):
// - the record of MDATK 0.1.4.1 (tests/data/mdatk-0.1.4.1/clusters/cluster_cases.json, make_cluster_cases.py)
//   replayed: run logs, profiles files read and written byte for byte, profiles written, speeds, wall-time
//   estimates, queues, wall-time lines, module lines, atom counts (ClusterRecord.*);
// - the counterparts of MDATK 0.1.4.1's tests of the profiles, named after them (tests/test_cluster_profiles.py,
//   and the profile parts of test_openmm_md.py, test_openmm_amoeba.py, test_openmm_implicit.py and
//   test_cluster_namd.py) (ClusterProfiles.*);
// - MDBridge's fixes (ClusterProfiles.Cl0*).
// The `cluster` commands are tests/cli/test_cluster_commands.cpp's; the profiles window tests/gui/test_settings.cpp's.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "cluster_test_support.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/workflow/clusters.hpp"

namespace {

namespace fs = std::filesystem;
namespace core = mdbridge::core;
namespace clusters = mdbridge::workflow::clusters;
using namespace mdbridge::test::cluster;
using mdbridge::test::readFile;
using mdbridge::test::TempDir;
using mdbridge::test::writeFile;

std::int64_t mtime() { return *at(record(), "mtime").get<std::int64_t>(); }

std::vector<fs::path> paths(std::initializer_list<fs::path> list) { return std::vector<fs::path>(list); }

clusters::Profile profileNamed(const std::string& name) { return profileOf(at(at(at(record(), "wall_time"), "profiles"), name)); }

// ---------------------------------------------------------------------------------------------- the record

TEST(ClusterRecord, RunLogs) {
    TempDir tmp;
    for (const Value& c : list(record(), "logs")) {
        const std::string name = str(c, "name");
        writeLog(tmp.path() / name, logBytes(c), mtime());
    }
    for (const Value& c : list(record(), "logs")) {
        const std::string name = str(c, "name");
        SCOPED_TRACE(name);
        const std::optional<clusters::Benchmark> got = clusters::parseOut(tmp.path() / name);
        const Value& expected = at(c, "result");
        if (expected.isNull()) {
            EXPECT_FALSE(got.has_value());
            continue;
        }
        ASSERT_TRUE(got.has_value());
        clusters::Benchmark want = benchmarkOf(expected);
        EXPECT_EQ(fs::path(core::pathFromUtf8(got->source)).lexically_normal(), (tmp.path() / name).lexically_normal());
        want.source = got->source;
        EXPECT_EQ(*got, want);
    }
}

TEST(ClusterRecord, ProfilesFilesReadAndWritten) {
    TempDir tmp;
    for (const Value& c : list(record(), "files")) {
        const std::string name = str(c, "name");
        SCOPED_TRACE(name);
        const fs::path path = tmp / (name + ".toml");
        writeFile(path, latin1(str(c, "data")));
        clusters::ProfilesFile file = clusters::readProfiles(path);
        EXPECT_EQ(file.unreadable.empty(), at(c, "readable") == Value(true)) << file.unreadable;
        std::vector<clusters::Profile> want;
        for (const Value& p : list(c, "profiles")) want.push_back(profileOf(p));
        EXPECT_EQ(file.profiles, want);
        EXPECT_TRUE(file.extra.empty());
        EXPECT_EQ(clusters::profilesText(file), str(c, "saved"));
        clusters::saveProfiles(file, tmp / (name + ".saved.toml"));
        EXPECT_EQ(unixLines(readFile(tmp / (name + ".saved.toml"))), str(c, "saved"));
    }
}

TEST(ClusterRecord, ProfilesWritten) {
    for (const Value& c : list(record(), "save")) {
        SCOPED_TRACE(str(c, "name"));
        clusters::ProfilesFile file;
        for (const Value& p : list(c, "profiles")) file.profiles.push_back(profileOf(p));
        EXPECT_EQ(clusters::profilesText(file), str(c, "text"));
    }
}

TEST(ClusterRecord, Speeds) {
    for (const Value& c : list(at(record(), "wall_time"), "speed")) {
        SCOPED_TRACE(str(c, "profile") + " " + core::pythonRepr(at(c, "atoms")) + " " + str(c, "engine"));
        const std::optional<clusters::Speed> got = clusters::speed(profileNamed(str(c, "profile")),
                                                                   *at(c, "atoms").get<std::int64_t>(), num(c, "dt"),
                                                                   str(c, "engine"));
        const Value& expected = at(c, "result");
        if (expected.isNull()) {
            EXPECT_FALSE(got.has_value());
            continue;
        }
        ASSERT_TRUE(got.has_value());
        EXPECT_EQ(got->secondsPerNs, num(expected, "s_per_ns"));
        std::vector<clusters::Benchmark> nearest;
        for (const Value& b : list(expected, "near")) nearest.push_back(benchmarkOf(b));
        EXPECT_EQ(got->runs, nearest);
    }
}

TEST(ClusterRecord, Estimates) {
    for (const Value& c : list(at(record(), "wall_time"), "estimate")) {
        std::vector<clusters::MdStage> md;
        for (const Value& stage : list(c, "md")) {
            const Array& pair = *stage.get<Array>();
            md.push_back({num(pair[0]), num(pair[1])});
        }
        SCOPED_TRACE(str(c, "profile") + " " + core::pythonRepr(at(c, "md")));
        const std::optional<clusters::Estimate> got =
            clusters::estimate(profileNamed(str(c, "profile")), *at(c, "atoms").get<std::int64_t>(), md,
                               static_cast<int>(*at(c, "minimisations").get<std::int64_t>()), str(c, "engine"));
        const Value& expected = at(c, "result");
        if (expected.isNull()) {
            EXPECT_FALSE(got.has_value());
            continue;
        }
        ASSERT_TRUE(got.has_value());
        EXPECT_EQ(got->seconds, num(expected, "seconds"));
        EXPECT_EQ(got->queue, queueOf(at(expected, "queue")));
        EXPECT_EQ(got->jobs, *at(expected, "jobs").get<std::int64_t>());
        EXPECT_EQ(got->basis, str(expected, "basis"));
    }
}

TEST(ClusterRecord, QueuesHmsAndTimeLines) {
    const Value& w = at(record(), "wall_time");
    for (const Value& c : list(w, "queue_for")) {
        const auto [queue, jobs] = clusters::queueFor(profileNamed(str(c, "profile")), num(c, "seconds"));
        EXPECT_EQ(queue.name, str(c, "queue")) << str(c, "profile") << " " << num(c, "seconds");
        EXPECT_EQ(jobs, *at(c, "jobs").get<std::int64_t>());
    }
    for (const Value& c : list(w, "hms")) EXPECT_EQ(clusters::hms(num(c, "seconds")), str(c, "result")) << num(c, "seconds");
    for (const Value& c : list(w, "time_line")) {
        clusters::Profile p = grace();
        p.timeDirective = str(c, "time_directive");
        EXPECT_EQ(clusters::timeLine(p, str(c, "scheduler"), num(c, "seconds")), str(c, "result"))
            << str(c, "time_directive") << " | " << str(c, "scheduler") << " | " << num(c, "seconds");
    }
    const auto strings = [](const Value& v) {
        std::vector<std::string> out;
        for (const Value& x : *v.get<Array>()) out.push_back(x.stringOr());
        return out;
    };
    for (const Value& c : list(w, "without_time")) {
        const auto [keep, dropped] = clusters::withoutTime(strings(at(c, "lines")));
        EXPECT_EQ(keep, strings(at(c, "keep")));
        EXPECT_EQ(dropped, strings(at(c, "dropped")));
    }
    for (const Value& c : list(w, "module_lines")) {
        clusters::Profile p;
        p.moduleOpenmm = str(c, "text");
        EXPECT_EQ(p.moduleLines("openmm"), strings(at(c, "result"))) << core::pythonRepr(at(c, "text"));
    }
    for (const Value& c : list(w, "header_module_lines")) {
        EXPECT_EQ(clusters::headerModuleLines(str(c, "header")), strings(at(c, "result")))
            << core::pythonRepr(at(c, "header"));
    }
}

TEST(ClusterRecord, AtomsOfSystemFiles) {
    TempDir tmp;
    for (const Value& c : list(record(), "atoms_in")) {
        const std::string name = str(c, "name");
        if (!at(c, "text").isNull()) writeFile(tmp / name, str(c, "text"));
        const std::optional<std::int64_t> got = clusters::atomsIn(tmp / (at(c, "text").isNull() ? "x.parm7" : name));
        const Value& expected = at(c, "result");
        if (expected.isNull()) {
            EXPECT_FALSE(got.has_value()) << name;
        } else {
            EXPECT_EQ(got, std::optional<std::int64_t>(*expected.get<std::int64_t>())) << name;
        }
    }
}

// ---------------------------------------------------------------------------------------------- MDATK's tests

TEST(ClusterProfiles, ProfilesAreKeptPerUserAndOutsideProjects) {
    TempDir tmp;
    ConfigHome home(tmp / "config");
    EXPECT_TRUE(clusters::loadProfiles().empty());
    clusters::Profile faster = grace();
    faster.name = "FASTER";
    faster.gpu = "A40";
    faster.cushion = 55.0;
    faster.benchmarks.clear();
    clusters::saveProfiles(std::vector<clusters::Profile>{grace(), faster});
#ifdef _WIN32
    const fs::path folder = "MDBridge";
#else
    const fs::path folder = "mdatk";
#endif
    EXPECT_EQ(clusters::profilesPath().parent_path().filename(), folder);
    EXPECT_TRUE(fs::is_regular_file(clusters::profilesPath()));
    const std::vector<clusters::Profile> back = clusters::loadProfiles();
    ASSERT_EQ(back.size(), 2u);
    EXPECT_EQ(back[0], grace());  // queues and run speeds kept
    EXPECT_EQ(back[1].cushion, 20.0);  // saved as given, read within 1-20 %
    ASSERT_NE(clusters::find("FASTER", back), nullptr);
    EXPECT_EQ(clusters::find("FASTER", back)->gpu, "A40");
    EXPECT_EQ(clusters::find(" FASTER ", back), clusters::find("FASTER", back));
    EXPECT_EQ(clusters::find("Nope", back), nullptr);
}

TEST(ClusterProfiles, SpeedsComeFromFinishedPmemdCudaRuns) {
    TempDir tmp;
    const fs::path run = tmp / "runs";
    writeLog(run / "prod-001.out", pmemdOut("NVIDIA A100-SXM4-40GB", 52345, 0.004, 159.73), mtime());
    writeLog(run / "heat.out", pmemdOut("NVIDIA A100-SXM4-40GB", 50000, 0.004, 160.0, false), mtime());
    writeLog(run / "cpu.out", pmemdOut(""), mtime());
    writeLog(run / "min1.out", "NATOM = 100\n minimization\n", mtime());
    writeLog(run / "superseded" / "old.out", pmemdOut(), mtime());
    const std::optional<clusters::Benchmark> b = clusters::parseOut(run / "prod-001.out");
    ASSERT_TRUE(b.has_value());
    EXPECT_EQ(b->gpu, "NVIDIA A100-SXM4-40GB");
    EXPECT_EQ(b->atoms, 52345);
    EXPECT_EQ(b->dt, 0.004);
    EXPECT_EQ(b->sPerNs, 159.73);
    clusters::Profile p = grace();
    p.benchmarks.clear();
    const std::vector<clusters::Benchmark> added = clusters::learn(p, paths({run}));
    ASSERT_EQ(added.size(), 1u);
    EXPECT_EQ(fs::path(core::pathFromUtf8(added[0].source)).filename(), "prod-001.out");
    clusters::learn(p, paths({run / "prod-001.out"}));  // the same file again: replaced, not added
    EXPECT_EQ(p.benchmarks.size(), 1u);
}

TEST(ClusterProfiles, TheTimeStepIsTheOnePmemdReports) {
    // pmemd echoes the input file before its own report: a title that mentions 'dt=4fs' or a Fortran 'dt=4.0d-3'
    // was read as a time step of 4 ps
    const std::pair<const char*, const char*> cases[] = {{"Production, dt=4fs with HMR", "dt=0.004,"},
                                                         {"Production", "dt=4.0d-3,"},
                                                         {"Production", "dt = .004, ! was dt=0.002"}};
    TempDir tmp;
    for (const auto& [title, namelist] : cases) {
        const std::string text = std::string(" Here is the input file:\n\n") + title + "\n&cntrl\n  imin=0, nstlim=5000000, " +
                                 namelist + "\n/\n\n" + pmemdOut();
        writeLog(tmp / "prod.out", text, mtime());
        const std::optional<clusters::Benchmark> b = clusters::parseOut(tmp / "prod.out");
        ASSERT_TRUE(b.has_value()) << title;
        EXPECT_EQ(b->dt, 0.004) << namelist;
    }
}

TEST(ClusterProfiles, TheWallTimeScalesWithAtomsTimeStepAndNs) {
    clusters::Profile p = grace();
    // 200 ns + 6 ns at 4 fs on 50,000 atoms: 206 x 160 s, + 5 min + 2 x 2 min (minimisations), + 10%
    const std::optional<clusters::Estimate> est = clusters::estimate(p, 50000, {{6.0, 0.004}, {200.0, 0.004}}, 2);
    ASSERT_TRUE(est.has_value());
    const double raw = (206 * 160 + 9 * 60) * 1.10;
    EXPECT_DOUBLE_EQ(est->seconds, std::ceil(raw / 300) * 300);
    EXPECT_EQ(clusters::hms(est->seconds), "10:15:00");
    EXPECT_EQ(est->queue.name, "gpu");
    EXPECT_EQ(est->jobs, 1);
    EXPECT_NE(est->basis.find("50,000 atoms, 206 ns at 160.0 s/ns (NVIDIA A100-SXM4-40GB"), std::string::npos);
    EXPECT_NE(est->basis.find("+ 10%"), std::string::npos);
    // twice the atoms and half the time step: four times the seconds/ns
    EXPECT_DOUBLE_EQ(clusters::speed(p, 100000, 0.002)->secondsPerNs, 640.0);
    // the nearest runs in size set the speed (median), not a far one
    for (const auto& [atoms, speed] : std::vector<std::pair<std::int64_t, double>>{{52000, 170.0}, {49000, 150.0}, {400000, 9000.0}}) {
        clusters::Benchmark b = p.benchmarks.front();
        b.atoms = atoms;
        b.sPerNs = speed;
        p.benchmarks.push_back(b);
    }
    EXPECT_NEAR(clusters::speed(p, 50000, 0.004)->secondsPerNs, 160.0, 160.0 * 0.03);
    // another GPU's runs do not count; none of the profile's GPU: no estimate
    clusters::Profile h100 = grace();
    h100.gpu = "H100";
    EXPECT_FALSE(clusters::estimate(h100, 50000, {{200.0, 0.004}}).has_value());
}

TEST(ClusterProfiles, QueueChoiceAndJobsInARow) {
    const clusters::Profile p = grace();
    const std::optional<clusters::Estimate> longRun = clusters::estimate(p, 50000, {{1200.0, 0.004}});  // ~59 h
    EXPECT_EQ(longRun->queue.name, "long");
    EXPECT_EQ(longRun->jobs, 1);
    const std::optional<clusters::Estimate> huge = clusters::estimate(p, 50000, {{5000.0, 0.004}});  // ~245 h
    EXPECT_EQ(huge->jobs, 2);
    EXPECT_EQ(huge->seconds, 168 * 3600);
    EXPECT_NE(huge->basis.find("2 jobs in a row"), std::string::npos);
}

TEST(ClusterProfiles, TimeDirectives) {
    const std::pair<const char*, const char*> cases[] = {{"Slurm", "#SBATCH --time=10:15:00"},
                                                         {"PBS / Torque", "#PBS -l walltime=10:15:00"},
                                                         {"LSF", "#BSUB -W 10:15"},
                                                         {"Grid Engine", "#$ -l h_rt=10:15:00"}};
    for (const auto& [scheduler, line] : cases) {
        EXPECT_EQ(clusters::timeLine(grace(), scheduler, 36900), line);
        clusters::Profile p = grace();
        p.timeDirective = "#SBATCH -t {minutes}";
        EXPECT_EQ(clusters::timeLine(p, scheduler, 36900), "#SBATCH -t 615");
    }
}

TEST(ClusterProfiles, AQueueLimitInTenthsOfAnHourIsNotExceeded) {
    // 1.1 h x 3600 is 3960.0000000000005 s: rounded up to whole minutes it became 1:07:00, over the limit
    EXPECT_EQ(clusters::hms(1.1 * 3600), "1:06:00");
    EXPECT_EQ(clusters::hms(4.4 * 3600), "4:24:00");
    EXPECT_EQ(clusters::hms(3961), "1:07:00");  // a real second more still rounds up
    clusters::Profile p = grace();
    p.queues = {clusters::Queue{"short", 2.2, "#SBATCH --partition=short", {}}};
    EXPECT_EQ(clusters::timeLine(p, "Slurm", p.queues[0].maxHours * 3600), "#SBATCH --time=2:12:00");
    const std::optional<clusters::Estimate> huge = clusters::estimate(p, 50000, {{5000.0, 0.004}});
    EXPECT_GT(huge->jobs, 1);
    EXPECT_EQ(clusters::hms(huge->seconds), "2:12:00");
}

TEST(ClusterProfiles, AProfilesFileEditedByHandStillLoads) {
    TempDir tmp;
    const fs::path path = tmp / "clusters.toml";
    writeFile(path, "[[profile]]\nname = \"Odd\"\ngpu = \"A100\"\ncushion = nan\n"
                    "[[profile.queues]]\nname = \"none\"\nmax_hours = 0\n"
                    "[[profile.queues]]\nname = \"text\"\nmax_hours = \"72\"\n"
                    "[[profile.benchmarks]]\ngpu = \"NVIDIA A100\"\natoms = 50000\ndt = 0.004\ns_per_ns = 160.0\n"
                    "[[profile.benchmarks]]\ngpu = \"NVIDIA A100\"\natoms = 0\ndt = 0.004\ns_per_ns = 160.0\n"
                    "[[profile.benchmarks]]\ngpu = \"NVIDIA A100\"\natoms = \"many\"\ndt = 0.004\ns_per_ns = 1.0\n"
                    "[[profile]]\nname = \"NoQueues\"\nqueues = 5\n");
    const std::vector<clusters::Profile> loaded = clusters::loadProfiles(path);
    ASSERT_EQ(loaded.size(), 2u);
    const clusters::Profile& odd = loaded[0];
    // limits that are no number above zero are the default 48 h (MDATK 0.1.0: ZeroDivisionError / TypeError)
    ASSERT_EQ(odd.queues.size(), 2u);
    EXPECT_EQ(odd.queues[0].name, "none");
    EXPECT_EQ(odd.queues[0].maxHours, 48.0);
    EXPECT_EQ(odd.queues[1].maxHours, 72.0);
    EXPECT_EQ(odd.cushion, 10.0);
    ASSERT_EQ(odd.benchmarks.size(), 1u);
    EXPECT_EQ(odd.benchmarks[0].atoms, 50000);
    EXPECT_EQ(loaded[1].queues.size(), 1u);
    EXPECT_EQ(loaded[1].queues[0].maxHours, 48.0);
    const std::optional<clusters::Estimate> est = clusters::estimate(odd, 50000, {{1200.0, 0.004}});  // ~59 h
    ASSERT_TRUE(est.has_value());
    EXPECT_EQ(est->queue.name, "text");
    EXPECT_EQ(est->jobs, 1);
}

TEST(ClusterProfiles, OnlyTheWallTimeLeavesAResourceList) {
    // '#$ -l h_rt=...,gpu=1' went as a whole: the job no longer asked for its GPU
    const auto [keep, dropped] = clusters::withoutTime({"#$ -cwd", "#$ -l h_rt=10:00:00,gpu=1",
                                                        "#PBS -l nodes=1:ppn=4,walltime=12:00:00",
                                                        "#PBS -l walltime=12:00:00", "#SBATCH --time=1:00:00",
                                                        "module load amber"});
    EXPECT_EQ(keep, (std::vector<std::string>{"#$ -cwd", "#$ -l gpu=1", "#PBS -l nodes=1:ppn=4", "module load amber"}));
    EXPECT_EQ(dropped, (std::vector<std::string>{"h_rt=10:00:00 (of #$ -l h_rt=10:00:00,gpu=1)",
                                                 "walltime=12:00:00 (of #PBS -l nodes=1:ppn=4,walltime=12:00:00)",
                                                 "#PBS -l walltime=12:00:00", "#SBATCH --time=1:00:00"}));
}

TEST(ClusterProfiles, LearningARunAgainAddsNothingAndShortTimeOptionsAreWallTimes) {
    TempDir tmp;
    clusters::Profile p = grace();
    p.benchmarks.clear();
    writeLog(tmp / "prod.out", pmemdOut(), mtime());
    EXPECT_EQ(clusters::learn(p, paths({tmp.path()})).size(), 1u);
    EXPECT_TRUE(clusters::learn(p, paths({tmp.path()})).empty());  // read again: not new
    EXPECT_EQ(p.benchmarks.size(), 1u);
    writeLog(tmp / "prod.out", pmemdOut("NVIDIA A100-SXM4-40GB", 50000, 0.004, 170.0), mtime());  // made again
    const std::vector<clusters::Benchmark> again = clusters::learn(p, paths({tmp.path()}));
    ASSERT_EQ(again.size(), 1u);
    EXPECT_EQ(again[0].sPerNs, 170.0);
    EXPECT_EQ(p.benchmarks.size(), 1u);
    const auto [keep, dropped] = clusters::withoutTime(
        {"#SBATCH -t10:00", "#SBATCH -t 1-00:00:00", "#SBATCH --time=1:00:00", "#SBATCH --ntasks=1", "#SBATCH -p gpu"});
    EXPECT_EQ(keep, (std::vector<std::string>{"#SBATCH --ntasks=1", "#SBATCH -p gpu"}));
    EXPECT_EQ(dropped.size(), 3u);
}

TEST(ClusterProfiles, AProfilesFileThatIsNoTextOrNoListGivesNoProfiles) {
    TempDir tmp;
    ConfigHome home(tmp / "config");
    fs::create_directories(clusters::profilesPath().parent_path());
    writeFile(clusters::profilesPath(), "[[profile]]\nname = \"Gr\xe4" "ce\"\n");  // latin-1
    EXPECT_TRUE(clusters::loadProfiles().empty());
    EXPECT_NE(clusters::readProfiles().unreadable, "");
    writeFile(clusters::profilesPath(), "[profile]\nname = \"Grace\"\n");
    EXPECT_TRUE(clusters::loadProfiles().empty());
    EXPECT_EQ(clusters::readProfiles().unreadable, "its 'profile' is not a list of tables ([[profile]])");
    writeFile(clusters::profilesPath(), "[[profile]]\nname = \"Grace\n");
    EXPECT_TRUE(clusters::loadProfiles().empty());
    EXPECT_NE(clusters::readProfiles().unreadable, "");
}

// test_a_job_loads_the_module_lines_of_the_programs_its_step_runs_only: the profile's part (the jobs are C2's)
TEST(ClusterProfiles, ModuleLinesOfTheGraceExample) {
    TempDir tmp;
    clusters::Profile g = clusters::graceExample();
    g.name = "Grace";
    EXPECT_EQ(g.moduleAmber, "module load GCC/13.2.0 OpenMPI/4.1.6 Amber/24-NCCL-2.20.5-CUDA-12.4.1");
    EXPECT_EQ(g.moduleOpenmm, "module load GCC/13.2.0 OpenMPI/4.1.6 OpenMM/8.3.1-CUDA-12.2.0");
    EXPECT_EQ(g.moduleNamd, "module load NAMD/3.0.1-muliticore-CUDA");
    EXPECT_EQ(g.header.find("module load"), std::string::npos);
    EXPECT_TRUE(clusters::headerModuleLines(g.header).empty());
    clusters::saveProfiles(std::vector<clusters::Profile>{g}, tmp / "clusters.toml");
    EXPECT_EQ(clusters::loadProfiles(tmp / "clusters.toml").front(), g);  // the module lines are kept
    clusters::Profile old = grace();
    old.header = "#SBATCH --gres=gpu:a100:1\nmodule load Amber/24";
    EXPECT_EQ(clusters::headerModuleLines(old.header), std::vector<std::string>{"module load Amber/24"});
    old.moduleOpenmm = "module purge; module load A B";
    EXPECT_EQ(old.moduleLines("openmm"), (std::vector<std::string>{"module purge", "module load A B"}));
    EXPECT_TRUE(old.moduleLines("gromacs").empty());
    EXPECT_TRUE(old.moduleLines("cp2k").empty());
    EXPECT_EQ(clusters::moduleLabel("amber"), "Amber / AmberTools");
}

// test_openmm_md.py test_cluster_profiles_learn_openmm_speeds_apart_from_pmemd (and the speeds of
// test_openmm_amoeba.py, test_openmm_implicit.py): OpenMM speeds by engine, apart from pmemd.cuda's
TEST(ClusterProfiles, OpenmmSpeedsAreLearntApartFromPmemdByEngine) {
    TempDir tmp;
    for (const Value& c : list(record(), "logs")) {
        const std::string name = str(c, "name");
        if (name.starts_with("openmm/") || name == "pmemd/prod.out") writeLog(tmp / "runs" / name, logBytes(c), mtime());
    }
    clusters::Profile p;
    p.name = "Grace";
    p.gpu = "A100";
    const std::vector<clusters::Benchmark> learnt = clusters::learn(p, paths({tmp / "runs"}));
    std::vector<std::string> engines;
    for (const clusters::Benchmark& b : learnt) engines.push_back(b.engine);
    std::sort(engines.begin(), engines.end());
    // the AMD runs are on another GPU but learnt; a CPU run and an unfinished one are not
    EXPECT_EQ(engines, (std::vector<std::string>{"openmm", "openmm", "openmm", "openmm", "openmm", "openmm-amoeba",
                                                 "openmm-amoeba", "openmm-amoeba-gk", "openmm-gb", "pmemd"}));
    EXPECT_DOUBLE_EQ(clusters::speed(p, 52345, 0.004)->secondsPerNs, 159.73);
    EXPECT_DOUBLE_EQ(clusters::speed(p, 2000, 0.002, "openmm-gb")->secondsPerNs, 20.0);
    const std::optional<clusters::Estimate> est = clusters::estimate(p, 2000, {{1.0, 0.002}}, 1, "openmm-gb");
    ASSERT_TRUE(est.has_value());
    EXPECT_NE(est->basis.find("OpenMM GB on NVIDIA A100-SXM4-40GB"), std::string::npos);
    EXPECT_FALSE(clusters::estimate(p, 2000, {{1.0, 0.002}}, 1, "namd").has_value());
    // a profiles file written before OpenMM: its speeds are pmemd.cuda's
    clusters::saveProfiles(std::vector<clusters::Profile>{p}, tmp / "clusters.toml");
    std::string text = readFile(tmp / "clusters.toml");
    for (const char* engine : {"engine = \"openmm\"", "engine = \"pmemd\"", "engine = \"openmm-gb\""}) {
        text = replaceAll(text, engine, "");
    }
    writeFile(tmp / "clusters.toml", text);
    std::size_t pmemd = 0;
    const std::vector<clusters::Profile> reread = clusters::loadProfiles(tmp / "clusters.toml");
    for (const clusters::Benchmark& b : reread.front().benchmarks) {
        pmemd += b.engine == "pmemd";
    }
    EXPECT_EQ(pmemd, 7u);
    EXPECT_TRUE(clusters::knownEngine("openmm-amoeba-gk"));
    EXPECT_EQ(clusters::engineLabel("openmm-amoeba-gk"), "OpenMM AMOEBA GK");
    EXPECT_EQ(clusters::engineLabel("pmemd"), "");
}

// test_cluster_namd.py test_the_speed_of_a_namd_run_is_read_from_its_log (the profile's part; NAMD MDFF's jobs
// wait for wave G)
TEST(ClusterProfiles, TheSpeedOfANamdRunIsReadFromItsLog) {
    TempDir tmp;
    for (const Value& c : list(record(), "logs")) {
        const std::string name = str(c, "name");
        if (name.starts_with("namd/")) writeLog(tmp / "runs" / fs::path(name).filename(), logBytes(c), mtime());
    }
    const std::optional<clusters::Benchmark> b = clusters::parseOut(tmp / "runs" / "fit.log");
    ASSERT_TRUE(b.has_value());
    EXPECT_EQ(b->engine, "namd");
    EXPECT_EQ(b->atoms, 52000);
    EXPECT_EQ(b->dt, 0.004);
    EXPECT_DOUBLE_EQ(b->sPerNs, 0.0125 * 86400);
    EXPECT_DOUBLE_EQ(clusters::parseOut(tmp / "runs" / "nobench.log")->sPerNs, 1190.2);
    for (const char* name : {"min.log", "cpu.log", "unfinished.log", "tleap.log"}) {
        EXPECT_FALSE(clusters::parseOut(tmp / "runs" / name).has_value()) << name;
    }
    clusters::Profile p;
    p.name = "Grace";
    p.gpu = "A100";
    const std::vector<clusters::Benchmark> learnt = clusters::learn(p, paths({tmp / "runs"}));
    ASSERT_EQ(learnt.size(), 3u);  // fit, nobench, exponent
    EXPECT_EQ(learnt[0].engine, "namd");
    EXPECT_EQ(clusters::engineLabel("namd"), "NAMD");
}

// ---------------------------------------------------------------------------------------------- MDBridge's fixes

// CL-01: what MDATK does not know is kept (MDATK 0.1.4.1 dropped it when it saved the profiles)
TEST(ClusterProfiles, Cl01EntriesMdatkDoesNotKnowAreKept) {
    TempDir tmp;
    const fs::path path = tmp / "clusters.toml";
    writeFile(path, "note = \"by hand\"\n\n[[profile]]\nname = \"Grace\"\nqos = \"high\"\n"
                    "[profile.contact]\nmail = \"a@b\"\n"
                    "[[profile.queues]]\nname = \"gpu\"\nmax_hours = 48.0\nnodes = 2\n"
                    "[[profile.benchmarks]]\ngpu = \"G\"\natoms = 10\ndt = 0.002\ns_per_ns = 3.0\ncomment = \"first\"\n"
                    "\n[other]\nkey = 1\n");
    clusters::ProfilesFile file = clusters::readProfiles(path);
    ASSERT_EQ(file.profiles.size(), 1u);
    EXPECT_EQ(file.extra.size(), 2u);
    EXPECT_EQ(file.profiles[0].extra.size(), 2u);
    EXPECT_EQ(file.profiles[0].queues[0].extra.size(), 1u);
    EXPECT_EQ(file.profiles[0].benchmarks[0].extra.size(), 1u);
    file.profiles[0].cushion = 12.0;
    clusters::saveProfiles(file, path);
    const clusters::ProfilesFile back = clusters::readProfiles(path);
    EXPECT_EQ(back.extra, file.extra);
    EXPECT_EQ(back.profiles, file.profiles);
    const std::string text = unixLines(readFile(path));
    for (const char* kept : {"note = \"by hand\"", "qos = \"high\"", "mail = \"a@b\"", "nodes = 2", "comment = \"first\"",
                             "[other]"}) {
        EXPECT_NE(text.find(kept), std::string::npos) << kept;
    }
    // a run speed learnt again from its file has no kept entries: it is that file's run now
    EXPECT_TRUE(clusters::Benchmark{}.sameRun(clusters::Benchmark{}));
}

// CL-04: folders are searched in name order (os.walk: the file system's order); superseded/ and links to folders
// left out
TEST(ClusterProfiles, Cl04FoldersAreSearchedInNameOrder) {
    TempDir tmp;
    for (const char* folder : {"c", "a", "b/z", "b/superseded", "superseded"}) {
        writeLog(tmp / "runs" / folder / "prod.out", pmemdOut(), mtime());
    }
    writeLog(tmp / "runs" / "top.log", pmemdOut(), mtime());
    writeLog(tmp / "runs" / "top.txt", pmemdOut(), mtime());
    std::vector<std::string> found;
    for (const fs::path& p : clusters::outFiles(paths({tmp / "runs", tmp / "missing"}))) {
        found.push_back(fs::relative(p, tmp / "runs").generic_string());
    }
    EXPECT_EQ(found, (std::vector<std::string>{"top.log", "a/prod.out", "b/z/prod.out", "c/prod.out"}));
    EXPECT_EQ(clusters::outFiles(paths({tmp / "runs" / "top.txt"})).size(), 1u);  // a file named: read whatever its name
}

// CL-05: a profile without queues has the default one (MDATK raised IndexError)
TEST(ClusterProfiles, Cl05AProfileWithoutQueues) {
    clusters::Profile p = grace();
    p.queues.clear();
    const auto [queue, jobs] = clusters::queueFor(p, 3600);
    EXPECT_EQ(queue.name, "gpu");
    EXPECT_EQ(queue.maxHours, 48.0);
    EXPECT_EQ(jobs, 1);
    const std::optional<clusters::Estimate> est = clusters::estimate(p, 50000, {{5000.0, 0.004}});
    ASSERT_TRUE(est.has_value());
    EXPECT_EQ(est->jobs, 6);
    clusters::ProfilesFile file;
    file.profiles = {p};
    EXPECT_NE(clusters::profilesText(file).find("queues = []"), std::string::npos);  // written as MDATK writes it
}

// The cushion as MDATK reads it: a number (text too), NaN 10, within 1 ... 20 %
TEST(ClusterProfiles, TheCushionStaysWithinItsRange) {
    EXPECT_EQ(clusters::clampCushion(Value(0.5)), 1.0);
    EXPECT_EQ(clusters::clampCushion(Value(55)), 20.0);
    EXPECT_EQ(clusters::clampCushion(Value("12.5")), 12.5);
    EXPECT_EQ(clusters::clampCushion(Value(true)), 1.0);
    EXPECT_EQ(clusters::clampCushion(Value(core::Array{})), 10.0);
    EXPECT_EQ(clusters::clampCushion(Value(std::nan(""))), 10.0);
    EXPECT_EQ(clusters::clampCushion(Value(std::string("many"))), 10.0);
}

}  // namespace
