// MDBridge's `amber` commands (milestone 8 W0-D): `amber cp-lib` and `amber tip4p2005` through the command
// line, on the cases of tests/parity/make_amber_cases.py (MDATK's cp-lib.py / tip4p2005.py run on synthetic
// AmberTools files; tests/data/amber): exit status, standard error, nothing on standard output, and every
// file written, byte for byte. The io functions behind them: tests/io/test_amber_files.cpp.
#include <gtest/gtest.h>

#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../io/amber_cases.hpp"
#include "commands.hpp"
#include "test_support.hpp"

namespace mdbridge {
namespace {

struct CommandResult {
    int exit = 0;
    std::string out;
    std::string err;
};

CommandResult command(const std::vector<std::string>& args) {
    std::vector<const char*> argv{"mdbridge"};
    for (const std::string& a : args) {
        argv.push_back(a.c_str());
    }
    std::ostringstream out;
    std::ostringstream err;
    app::Console console{out, err, false};
    CommandResult run;
    run.exit = app::runCoreCommandLine(static_cast<int>(argv.size()), argv.data(), console);
    run.out = out.str();
    run.err = err.str();
    return run;
}

TEST(AmberCommands, MatchMdatk) {
    for (const test::amber::Case& c : test::amber::amberCases()) {
        test::amber::checkCase(c, [](const std::string& name, const std::vector<std::string>& args) {
            std::vector<std::string> line{"amber", name};
            line.insert(line.end(), args.begin(), args.end());
            const CommandResult run = command(line);
            EXPECT_EQ(run.out, "");
            return std::pair<int, std::string>(run.exit, run.err);
        });
    }
}

TEST(AmberCommands, UsageErrorsExitWith2) {
    const CommandResult group = command({"amber"});
    EXPECT_EQ(group.exit, 2);
    EXPECT_NE(group.out.find("cp-lib"), std::string::npos);
    EXPECT_NE(group.out.find("tip4p2005"), std::string::npos);
    EXPECT_EQ(command({"amber", "cp-lib"}).exit, 2);
    EXPECT_EQ(command({"amber", "cp-lib", "home"}).exit, 2);
    EXPECT_EQ(command({"amber", "tip4p2005", "home", "out", "extra"}).exit, 2);
    EXPECT_EQ(command({"amber", "nothing"}).exit, 2);
    EXPECT_EQ(command({"amber", "cp-lib", "--help"}).exit, 0);
}

}  // namespace
}  // namespace mdbridge
