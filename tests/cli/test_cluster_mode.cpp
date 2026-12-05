// Cluster mode (milestone 8 W1-D, owner decision D12; DIFFERENCES WG-30 ... WG-32): the version check of
// the scripts that call MDBridge, the write-time part (A) with its SHA-256 checks, the stages (D) with
// their return and upload tarballs and `workflow continue`, the tarball format. The cluster is simulated:
// the scripts run with a PATH without mdbridge and stand-in AmberTools programs (tleap, parmed) in a
// copy of the plan directory; the synthetic AmberTools files of tests/data/amber/fixtures/full.
#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "commands.hpp"
#include "mdbridge/core/hash.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/io/tarball.hpp"
#include "mdbridge/version.hpp"
#include "mdbridge/workflow/cluster.hpp"
#include "test_support.hpp"

namespace mdbridge {
namespace {

namespace fs = std::filesystem;
using test::kData;

struct CommandRun {
    int exit = 0;
    std::string out;
    std::string err;
};

CommandRun runIn(const fs::path& folder, const std::vector<std::string>& args) {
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
        run.exit = app::runCoreCommandLine(static_cast<int>(argv.size()), argv.data(), console);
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

#ifndef _WIN32
class ScopedVariable {
public:
    ScopedVariable(const char* name, const std::optional<std::string>& value) : m_name(name) {
        if (const char* old = std::getenv(name)) {
            m_old = old;
        }
        if (value) {
            setenv(name, value->c_str(), 1);
        } else {
            unsetenv(name);
        }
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

// bash `script` in its directory with PATH = `bin` and the system's; exit status and output
std::pair<int, std::string> runScript(const fs::path& script, const fs::path& bin, const std::string& amberhome) {
    const fs::path log = script.parent_path() / "run.log";
    const std::string command = "cd '" + generic(script.parent_path()) + "' && env -i HOME=\"$HOME\" PATH='" + generic(bin) +
                                ":/usr/bin:/bin' AMBERHOME='" + amberhome + "' bash '" + script.filename().string() +
                                "' > '" + generic(log) + "' 2>&1";
    const int status = std::system(command.c_str());
    return {WEXITSTATUS(status), test::readFile(log)};
}
#endif

// amber-build from a hand-picked PDB, amber-restraints on its topology
std::string clusterProject(const fs::path& pdb, bool cluster) {
    return "format = \"mdatk-project\"\n\n[workflow]\nproject_name = \"apt1\"\nstamp = \"20261015-1432\"\nout_dir = \"plan\"\n" +
           std::string(cluster ? "cluster_mode = true\n" : "") +
           "\n[[workflow.nodes]]\nid = \"b\"\ntool = \"amber-build\"\nstep = 1\nx = 40.0\ny = 40.0\n"
           "\n[workflow.nodes.files]\nstructure = \"" + generic(pdb) + "\"\n"
           "\n[[workflow.nodes]]\nid = \"r\"\ntool = \"amber-restraints\"\nstep = 2\nx = 300.0\ny = 40.0\n"
           "\n[workflow.nodes.settings]\nsequence = \"GCAUGGCAUC GAUGCCAUGC\"\ndotbracket = \"(((((((((( ))))))))))\"\n"
           "\n[[workflow.edges]]\nsource = \"b\"\noutput = \"topology\"\ntarget = \"r\"\ninput = \"topology\"\n";
}

const char* const kBuild = "plan/01_amber-build/apt1_01_amber-build_20261015-1432.sh";
const char* const kRestraints = "plan/02_amber-restraints/apt1_02_amber-restraints_20261015-1432.sh";

TEST(ClusterMode, TarballsRoundTripAndRefuseUnsafeNames) {
    std::vector<io::tarball::Member> members{{"a/b.txt", "hello\n", false, false},
                                             {std::string(120, 'x') + "/" + std::string(90, 'y'), "long", false, true}};
    const std::vector<io::tarball::Member> back = io::tarball::read(io::tarball::write(members, 1700000000));
    ASSERT_EQ(back.size(), 2U);
    EXPECT_EQ(back[0].name, "a/b.txt");
    EXPECT_EQ(back[0].data, "hello\n");
    EXPECT_EQ(back[1].name, members[1].name);
    EXPECT_TRUE(back[1].executable);
    EXPECT_FALSE(io::tarball::safeName("../x"));
    EXPECT_FALSE(io::tarball::safeName("/etc/passwd"));
    EXPECT_FALSE(io::tarball::safeName("C:/x"));
    EXPECT_TRUE(io::tarball::safeName("01_amber-build/x.pdb"));
    EXPECT_THROW(io::tarball::write({{"../x", "", false, false}}), io::tarball::TarError);
    EXPECT_THROW(io::tarball::read("not a tarball at all, but long enough to be checked as a header block....."),
                 io::tarball::TarError);
}

TEST(ClusterMode, OffByDefaultTheScriptsCallMdbridgeAndCheckItsVersion) {
    test::TempDir tmp;
    test::writeFile(tmp.path() / "in.pdb", test::readFile(kData / "workflow" / "fixtures" / "d_duplex.pdb"));
    test::writeFile(tmp.path() / "p.mdatk.toml", clusterProject(tmp.path() / "in.pdb", false));
    const CommandRun run = runIn(tmp.path(), {"workflow", "write", "-p", "p.mdatk.toml", "-q"});
    ASSERT_EQ(run.exit, 0) << run.err;
    const std::string build = test::readFile(tmp.path() / kBuild);
    EXPECT_TRUE(contains(build, "\"$MDBRIDGE\" pdb prep ")) << build;
    // WG-30 (D3): the version is logged, a warning when it is not the writing one
    EXPECT_TRUE(contains(build, "MDBRIDGE_VERSION=\"$(\"$MDBRIDGE\" --version)\" || { echo \"ERROR: MDBridge cannot be run"));
    EXPECT_TRUE(contains(build, std::string("case \"$MDBRIDGE_VERSION\" in \"mdbridge ") + kVersion + " \"*) ;;"));
    EXPECT_FALSE(contains(build, "cluster mode"));
    EXPECT_FALSE(fs::exists(tmp.path() / "plan/01_amber-build/apt1_01_stages_20261015-1432.json"));
    EXPECT_FALSE(contains(test::readFile(tmp.path() / "p.mdatk.toml"), "cluster_mode"));
    // WG-34: off, the CP files are made by the script (MDATK's text)
    const CommandRun check = runIn(tmp.path(), {"workflow", "check", "-p", "p.mdatk.toml"});
    EXPECT_TRUE(contains(check.err, "the CP library and parameters are generated from AmberTools' RNA.lib and "
                                    "parm10.dat when the script runs (AMBERHOME or tleap on PATH)")) << check.err;
#ifndef _WIN32
    // a stand-in mdbridge of another version: the script warns and goes on (it fails later, at prep)
    const fs::path bin = tmp.path() / "bin";
    fs::create_directories(bin);
    test::writeFile(bin / "mdbridge", "#!/bin/sh\n[ \"$1\" = --version ] && { echo 'mdbridge 0.0.1 (stand-in)'; exit 0; }\nexit 3\n");
    fs::permissions(bin / "mdbridge", fs::perms::owner_all, fs::perm_options::add);
    const auto [status, log] = runScript(tmp.path() / kRestraints, bin, "");
    EXPECT_NE(status, 0);
    EXPECT_TRUE(contains(log, "mdbridge 0.0.1 (stand-in)\n")) << log;
    EXPECT_TRUE(contains(log, std::string("WARNING: this script was written by mdbridge ") + kVersion +
                                  "; mdbridge is mdbridge 0.0.1 (stand-in)")) << log;
    // none at all: a clear error
    const auto [none, noneLog] = runScript(tmp.path() / kRestraints, tmp.path() / "nothing", "");
    EXPECT_EQ(none, 1);
    EXPECT_TRUE(contains(noneLog, "ERROR: MDBridge cannot be run (mdbridge): install it, or set MDBRIDGE to the program"))
        << noneLog;
#endif
}

#ifndef _WIN32
// stand-in AmberTools on the "cluster": tleap writes the files its .leap file names, parmed copies a
// real topology (tests/data/restraints) to its output
fs::path standIns(const fs::path& dir) {
    const fs::path bin = dir / "bin";
    fs::create_directories(bin);
    test::writeFile(bin / "tleap",
                    "#!/bin/bash\nfor out in $(grep -oE '[A-Za-z0-9_./-]+\\.(parm7|rst7|pdb)' \"$2\"); do\n"
                    "  case \"$out\" in *lrna*|*prep*) ;; *) echo \"stand-in $out\" > \"$out\";; esac\ndone\n"
                    "grep -q RNA_CP.lib \"$2\" && { [ -s RNA_CP.lib ] || { echo 'no RNA_CP.lib' >&2; exit 1; }; }\n"
                    "echo stand-in tleap\n");
    test::writeFile(bin / "parmed", "#!/bin/bash\nout=$(grep -oE '[A-Za-z0-9_.-]+\\.parm7' \"$4\" | tail -1)\ncp '" +
                                        generic(kData / "restraints" / "topologies" / "rna.parm7") +
                                        "' \"$out\"\necho stand-in parmed\n");
    for (const char* name : {"tleap", "parmed"}) {
        fs::permissions(bin / name, fs::perms::owner_all, fs::perm_options::add);
    }
    return bin;
}

TEST(ClusterMode, WriteTimePartChecksItsInputAndResultOnTheCluster) {
    test::TempDir tmp;
    test::writeFile(tmp.path() / "in.pdb", test::readFile(kData / "workflow" / "fixtures" / "d_duplex.pdb"));
    test::writeFile(tmp.path() / "p.mdatk.toml", clusterProject(tmp.path() / "in.pdb", true));
    const std::string amberhome = generic(kData / "amber" / "fixtures" / "full");
    const ScopedVariable amber("AMBERHOME", amberhome);  // AmberTools here: cp-lib runs when the plan is written
    const CommandRun run = runIn(tmp.path(), {"workflow", "write", "-p", "p.mdatk.toml", "-q"});
    ASSERT_EQ(run.exit, 0) << run.err;
    const std::string build = test::readFile(tmp.path() / kBuild);
    EXPECT_FALSE(contains(build, "MDBRIDGE")) << build;
    EXPECT_TRUE(contains(build, "# cluster mode: MDBridge ran this when the plan was written: mdbridge pdb prep "));
    EXPECT_TRUE(contains(build, core::sha256Hex(test::readFile(tmp.path() / "in.pdb")) + "  " + generic(tmp.path() / "in.pdb")));
    EXPECT_FALSE(contains(build, std::string(workflow::cluster::kHashPlaceholder)));
    for (const char* made : {"RNA_CP.lib", "frcmod.cp", "apt1_01_prep_20261015-1432.pdb", "apt1_01_lrna_20261015-1432.pdb"}) {
        EXPECT_TRUE(fs::exists(tmp.path() / "plan/01_amber-build" / made)) << made;
    }
    EXPECT_FALSE(fs::exists(tmp.path() / "plan/01_amber-build/apt1_01_stages_20261015-1432.json"));
    // the summary says where each part runs; the runner's check of the files sees no change
    const std::string summary = test::readFile(tmp.path() / "plan/apt1_00_plan_20261015-1432.md");
    EXPECT_TRUE(contains(summary, "- On this machine, when the plan was written: `mdbridge amber cp-lib`, `mdbridge pdb prep`, "
                                  "`mdbridge pdb clean`")) << summary;
    const CommandRun check = runIn(tmp.path(), {"workflow", "check", "-p", "p.mdatk.toml"});
    EXPECT_TRUE(contains(check.err, "cluster mode: MDBridge's part of this step runs when the plan is written")) << check.err;
    // WG-34: the CP check says that MDBridge makes the files here, when the plan is written
    EXPECT_TRUE(contains(check.err, "the CP library and parameters are generated from AmberTools' RNA.lib and "
                                    "parm10.dat on this machine when the plan is written (cluster mode; AmberTools "
                                    "found here)")) << check.err;
    EXPECT_FALSE(contains(check.err, "when the script runs")) << check.err;

    // the "cluster": a copy of the plan, no mdbridge, stand-in AmberTools
    const fs::path bin = standIns(tmp.path());
    fs::copy(tmp.path() / "plan", tmp.path() / "cluster", fs::copy_options::recursive);
    const fs::path script = tmp.path() / "cluster/01_amber-build/apt1_01_amber-build_20261015-1432.sh";
    const auto [ok, okLog] = runScript(script, bin, amberhome);
    EXPECT_EQ(ok, 0) << okLog;
    // WG-33: neither AMBERHOME nor tleap on PATH: said so (MDATK: "... not found under .; set AMBERHOME")
    const auto [none, noneLog] = runScript(script, tmp.path() / "nothing", "");
    EXPECT_EQ(none, 1);
    EXPECT_TRUE(contains(noneLog, "ERROR: AmberTools not found: AMBERHOME is not set and tleap is not on PATH; set "
                                  "AMBERHOME or put tleap on PATH\n")) << noneLog;
    EXPECT_FALSE(contains(noneLog, "under .")) << noneLog;
    // an AMBERHOME without AmberTools' data: MDATK's message, naming it
    const auto [wrong, wrongLog] = runScript(script, bin, generic(tmp.path() / "nothing"));
    EXPECT_EQ(wrong, 1);
    EXPECT_TRUE(contains(wrongLog, "ERROR: AmberTools data not found under " + generic(tmp.path() / "nothing") +
                                       "; set AMBERHOME\n")) << wrongLog;
    // the input changed since: a clear stop
    test::writeFile(tmp.path() / "in.pdb", test::readFile(tmp.path() / "in.pdb") + "REMARK changed\n");
    const auto [changed, changedLog] = runScript(script, bin, amberhome);
    EXPECT_EQ(changed, 1);
    EXPECT_TRUE(contains(changedLog, "ERROR: the input changed since the plan was written: write the plan again (" +
                                         generic(tmp.path() / "in.pdb") + ")")) << changedLog;
}

TEST(ClusterMode, StagesRoundTripThroughContinue) {
    test::TempDir tmp;
    test::writeFile(tmp.path() / "in.pdb", test::readFile(kData / "workflow" / "fixtures" / "d_duplex.pdb"));
    test::writeFile(tmp.path() / "p.mdatk.toml", clusterProject(tmp.path() / "in.pdb", true));
    const std::string amberhome = generic(kData / "amber" / "fixtures" / "full");
    {
        // no AmberTools on this machine: cp-lib stops amber-build once; the restraints need its topology
        const ScopedVariable amber("AMBERHOME", std::nullopt);
        const ScopedVariable path("PATH", "/usr/bin:/bin");
        const CommandRun run = runIn(tmp.path(), {"workflow", "write", "-p", "p.mdatk.toml", "-q"});
        ASSERT_EQ(run.exit, 0) << run.err;
        // WG-34: the CP check says that `workflow continue` makes the files here, from the cluster's
        const CommandRun check = runIn(tmp.path(), {"workflow", "check", "-p", "p.mdatk.toml"});
        EXPECT_TRUE(contains(check.err, "the CP library and parameters are generated from AmberTools' RNA.lib and "
                                        "parm10.dat on this machine by 'mdbridge workflow continue' (cluster mode; "
                                        "AmberTools not found here: the cluster's first stage packs its files, "
                                        "AMBERHOME or tleap on PATH there)")) << check.err;
    }
    for (const char* script : {kBuild, kRestraints}) {
        EXPECT_FALSE(contains(test::readFile(tmp.path() / script), "MDBRIDGE")) << script;
    }
    const std::string master = test::readFile(tmp.path() / "plan/apt1_00_plan_20261015-1432.sh");
    EXPECT_TRUE(contains(master, "bash \"01_amber-build/apt1_01_amber-build_20261015-1432.sh\"\n"
                                 "#   run separately: bash 01_amber-build/apt1_01_amber-build-stage2_20261015-1432.sh\n"
                                 "echo \"Cluster mode: 01 · Amber · system build stopped after its stage 1.")) << master;
    EXPECT_TRUE(contains(master, "exit 0\n\n# 02 · Amber · helix restraints\n#   (cluster mode: not run here")) << master;

    const fs::path bin = standIns(tmp.path());
    fs::copy(tmp.path() / "plan", tmp.path() / "cluster", fs::copy_options::recursive);
    const fs::path cluster = tmp.path() / "cluster";
    const fs::path downloads = tmp.path() / "downloads";
    fs::create_directories(downloads);
    // a later stage without its upload tarball refuses to start
    const auto [early, earlyLog] = runScript(cluster / "01_amber-build/apt1_01_amber-build-stage2_20261015-1432.sh", bin, amberhome);
    EXPECT_EQ(early, 1);
    EXPECT_TRUE(contains(earlyLog, "ERROR: apt1_01_stage2-upload_20261015-1432.tar.gz is not in ")) << earlyLog;

    struct Step {
        const char* folder;
        const char* first;
        const char* second;
    };
    for (const Step& step : {Step{"01_amber-build", "apt1_01_amber-build_20261015-1432.sh", "apt1_01_amber-build-stage2_20261015-1432.sh"},
                             Step{"02_amber-restraints", "apt1_02_amber-restraints_20261015-1432.sh",
                                  "apt1_02_amber-restraints-stage2_20261015-1432.sh"}}) {
        const std::string tag = std::string(step.folder).substr(0, 2);
        const auto [s1, log1] = runScript(cluster / step.folder / step.first, bin, amberhome);
        ASSERT_EQ(s1, 0) << log1;
        const std::string ret = "apt1_" + tag + "_stage1-return_20261015-1432.tar.gz";
        EXPECT_TRUE(contains(log1, "mdbridge workflow continue " + ret)) << log1;
        fs::copy_file(cluster / step.folder / ret, downloads / ret);
        // on this machine: continue finds the plan from the current directory
        const CommandRun cont = runIn(tmp.path() / "plan", {"workflow", "continue", generic(downloads / ret)});
        ASSERT_EQ(cont.exit, 0) << cont.err;
        const std::string upload = "apt1_" + tag + "_stage2-upload_20261015-1432.tar.gz";
        EXPECT_TRUE(contains(cont.out, "wrote " + generic(tmp.path() / "plan" / step.folder / upload))) << cont.out;
        fs::copy_file(tmp.path() / "plan" / step.folder / upload, cluster / step.folder / upload);
        const auto [s2, log2] = runScript(cluster / step.folder / step.second, bin, amberhome);
        ASSERT_EQ(s2, 0) << log2;
    }
    // the restraints made on this machine reached the cluster
    const std::string dist = test::readFile(cluster / "02_amber-restraints/apt1_02_helix_20261015-1432.dist");
    EXPECT_TRUE(contains(dist, "# 1 O6 -- 20 N4\n&rst\n iat=11,618,")) << dist;
    EXPECT_TRUE(fs::exists(cluster / "01_amber-build/RNA_CP.lib"));

    // a changed tarball is refused, and so is one without a plan to continue
    const std::string ret = "apt1_02_stage1-return_20261015-1432.tar.gz";
    std::vector<io::tarball::Member> members = io::tarball::readFile(generic(downloads / ret));
    for (io::tarball::Member& m : members) {
        if (m.name.find(".parm7") != std::string::npos) {
            m.data += "x";
        }
    }
    test::writeFile(downloads / "bad.tar.gz", io::tarball::write(members));
    const CommandRun bad = runIn(tmp.path() / "plan", {"workflow", "continue", generic(downloads / "bad.tar.gz")});
    EXPECT_EQ(bad.exit, 1);
    EXPECT_TRUE(contains(bad.err, "01_amber-build/apt1_01_parmed_20261015-1432.parm7 does not match its SHA-256 list")) << bad.err;
    const CommandRun lost = runIn(downloads, {"workflow", "continue", generic(downloads / ret)});
    EXPECT_EQ(lost.exit, 1);
    EXPECT_TRUE(contains(lost.err, "no plan directory with 02_amber-restraints/apt1_02_stages_20261015-1432.json found")) << lost.err;
    const CommandRun given = runIn(downloads, {"workflow", "continue", generic(downloads / ret), "-o", generic(tmp.path() / "plan")});
    EXPECT_EQ(given.exit, 0) << given.err;
}
#endif

TEST(ClusterMode, ContinueRefusesWhatIsNotAReturnTarball) {
    test::TempDir tmp;
    test::writeFile(tmp.path() / "x.tar.gz", io::tarball::write({{"a.txt", "a", false, false}}));
    const CommandRun run = runIn(tmp.path(), {"workflow", "continue", "x.tar.gz"});
    EXPECT_EQ(run.exit, 1);
    EXPECT_TRUE(contains(run.err, "is not the return tarball of a cluster stage")) << run.err;
}

}  // namespace
}  // namespace mdbridge
