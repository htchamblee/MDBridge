// MDATK 0.1.0's `cluster list` and `cluster learn` (milestone 9 C1; src/app/commands/cluster_commands.cpp) on the
// command sequences MDATK 0.1.4.1 ran in tests/parity/make_cluster_cases.py (tests/data/mdatk-0.1.4.1/clusters):
// standard output and error, exit status and the profiles file after each command, byte for byte (the paths of
// the generator's folder written <DIR>); and MDATK's test_cli_cluster_learn_and_list.
#include <gtest/gtest.h>

#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

#include "../workflow/cluster_test_support.hpp"
#include "commands.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/workflow/clusters.hpp"

namespace mdbridge {
namespace {

namespace fs = std::filesystem;
using namespace test::cluster;

struct CommandResult {
    int exit = 0;
    std::string out;
    std::string err;
};

CommandResult command(const std::vector<std::string>& args) {
    std::vector<const char*> argv{"mdbridge"};
    for (const std::string& a : args) argv.push_back(a.c_str());
    std::ostringstream out;
    std::ostringstream err;
    app::Console console{out, err, false};
    CommandResult run;
    run.exit = app::runCoreCommandLine(static_cast<int>(argv.size()), argv.data(), console);
    run.out = out.str();
    run.err = err.str();
    return run;
}

// A text of this run as the record writes it: the profiles file "<DIR>/config/mdatk/clusters.toml" (its place
// differs on Windows), the folder <DIR>, '/' between path parts (on Windows also TOML's "\\").
std::string recorded(std::string text, const fs::path& dir) {
    text = unixLines(text);
    text = replaceAll(text, core::pathToUtf8(clusters::profilesPath()), "<DIR>/config/mdatk/clusters.toml");
#ifdef _WIN32
    text = replaceAll(text, replaceAll(core::pathToUtf8(dir), "\\", "\\\\"), "<DIR>");
    text = replaceAll(text, core::pathToUtf8(dir), "<DIR>");
    text = replaceAll(text, "\\\\", "/");
    text = replaceAll(text, "\\", "/");
#endif
    return replaceAll(text, core::pathToUtf8(dir), "<DIR>");
}

TEST(ClusterCommands, MatchMdatk) {
    for (const Value& c : list(record(), "cli")) {
        const std::string name = str(c, "name");
        SCOPED_TRACE(name);
        test::TempDir tmp;
        ConfigHome home(tmp / "config");
        if (!at(c, "config").isNull()) {
            fs::create_directories(clusters::profilesPath().parent_path());
            test::writeFile(clusters::profilesPath(), latin1(str(c, "config")));
        }
        for (const auto& [rel, stored] : *at(c, "logs").get<core::Table>()) {
            writeLog(tmp.path() / core::pathFromUtf8(rel), logBytes(stored), *at(record(), "mtime").get<std::int64_t>());
        }
        for (const Value& step : list(c, "commands")) {
            std::vector<std::string> args;
            std::string shown;
            for (const Value& a : *at(step, "args").get<core::Array>()) {
                args.push_back(replaceAll(a.stringOr(), "<DIR>", core::pathToUtf8(tmp.path())));
                shown += a.stringOr() + " ";
            }
            SCOPED_TRACE(shown);
            const CommandResult run = command(args);
            EXPECT_EQ(run.exit, *at(step, "status").get<std::int64_t>());
            EXPECT_EQ(recorded(run.out, tmp.path()), str(step, "out"));
            const std::string err = recorded(run.err, tmp.path());
            if (name == "unreadable") {  // the reason is the TOML reader's own (tomllib's, MDBridge's)
                const std::string expected = str(step, "err");
                const std::string head = expected.substr(0, expected.find("clusters.toml: ") + 15);
                EXPECT_EQ(err.substr(0, head.size()), head);
                EXPECT_GT(err.size(), head.size() + 1);
            } else {
                EXPECT_EQ(err, str(step, "err"));
            }
            const Value& after = at(step, "config");
            if (after.isNull()) {
                EXPECT_FALSE(fs::exists(clusters::profilesPath()));
            } else {
                EXPECT_EQ(recorded(test::readFile(clusters::profilesPath()), tmp.path()), latin1(after.stringOr()));
            }
        }
    }
}

// MDATK 0.1.4.1's test_cli_cluster_learn_and_list
TEST(ClusterCommands, CliClusterLearnAndList) {
    test::TempDir tmp;
    ConfigHome home(tmp / "config");
    clusters::Profile g = grace();
    g.benchmarks.clear();
    clusters::saveProfiles(std::vector<clusters::Profile>{g});
    writeLog(tmp / "prod.out", pmemdOut("NVIDIA A100-SXM4-40GB", 60000, 0.004, 190.0), 1794830400);
    CommandResult run = command({"cluster", "learn", "Grace", core::pathToUtf8(tmp.path())});
    EXPECT_EQ(run.exit, 0) << run.err;
    EXPECT_NE(run.out.find("1 run speed(s) added to Grace (1 on its GPU)"), std::string::npos) << run.out;
    run = command({"cluster", "list", "-v"});
    EXPECT_EQ(run.exit, 0);
    EXPECT_NE(run.out.find("Grace: GPU A100, queues gpu (≤ 48 h), long (≤ 168 h), cushion 10%, 1 run speed(s)"),
              std::string::npos)
        << run.out;
    EXPECT_NE(run.out.find("60,000 atoms"), std::string::npos);
    run = command({"cluster"});
    EXPECT_EQ(run.exit, 2);
    EXPECT_NE(run.out.find("learn"), std::string::npos);
}

}  // namespace
}  // namespace mdbridge
