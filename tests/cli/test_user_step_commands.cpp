// The `workflow` commands with user step types (milestone 7 W3-D; DIFFERENCES US-01 ... US-05): a -p
// project's steps/ (and the user's directory) load for check / write / run / generate, and `tools` lists
// the user's; a bad file is an error line and the others still work; with user steps loaded, each
// absolute path outside the project directory is a warning line (owner decision of 2026-11-29); the step
// log names each user step a write used with its file's SHA-256 (plan 4.5).
#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "commands.hpp"
#include "mdbridge/core/hash.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/core/project_io.hpp"
#include "test_support.hpp"

namespace {

namespace fs = std::filesystem;
using mdbridge::test::readFile;
using mdbridge::test::TempDir;

const fs::path kExample = fs::path(MDBRIDGE_SOURCE_DIR) / "docs" / "user-steps" / "example-rmsd.lua";

void put(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    mdbridge::test::writeFile(path, text);
}

std::string generic(const fs::path& p) { return fs::absolute(p).lexically_normal().generic_string(); }
bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

void setEnvironment(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    if (value.empty()) {
        unsetenv(name);
    } else {
        setenv(name, value.c_str(), 1);
    }
#endif
}

class ScopedConfig {
public:
    explicit ScopedConfig(const fs::path& root) {
        for (const char* name : {"XDG_CONFIG_HOME", "APPDATA"}) {
            const char* old = std::getenv(name);
            m_saved.emplace_back(name, old != nullptr ? old : "");
            setEnvironment(name, mdbridge::core::pathToUtf8(root));
        }
    }
    ~ScopedConfig() {
        for (const auto& [name, value] : m_saved) {
            setEnvironment(name, value);
        }
    }
    ScopedConfig(const ScopedConfig&) = delete;
    ScopedConfig& operator=(const ScopedConfig&) = delete;

private:
    std::vector<std::pair<const char*, std::string>> m_saved;
};

struct CommandRun {
    int exit = 0;
    std::string out, err;
};

CommandRun run(const fs::path& folder, const std::vector<std::string>& args) {
    std::vector<const char*> argv{"mdbridge"};
    for (const std::string& a : args) {
        argv.push_back(a.c_str());
    }
    std::ostringstream out, err;
    mdbridge::app::Console console{out, err, false};
    const fs::path previous = fs::current_path();
    fs::current_path(folder);
    CommandRun r;
    try {
        r.exit = mdbridge::app::runCoreCommandLine(static_cast<int>(argv.size()), argv.data(), console);
    } catch (...) {
        fs::current_path(previous);
        throw;
    }
    fs::current_path(previous);
    r.out = out.str();
    r.err = err.str();
    return r;
}

// A project in <dir>/proj with the example step in steps/ and one step of it, its topology inside the
// project, its trajectory `trajectory`
fs::path exampleProject(const fs::path& dir, const std::string& trajectory, bool withSteps = true) {
    const fs::path proj = dir / "proj";
    if (withSteps) {
        put(proj / "steps" / "example-rmsd.lua", readFile(kExample));
        put(proj / "steps" / "broken.lua", "return {");
    }
    put(proj / "inputs" / "sys.parm7", "%VERSION\n");
    put(proj / "p.mdatk.toml", "format = \"mdatk-project\"\n\n[workflow]\nproject_name = \"p\"\nuse_stamp = false\n"
                               "out_dir = \"plan\"\n\n[[workflow.nodes]]\nid = \"r\"\ntool = \"" +
                                   std::string(withSteps ? "example-rmsd" : "vmd") +
                                   "\"\nstep = 1\n[workflow.nodes.files]\ntopology = \"inputs/sys.parm7\"\n"
                                   "trajectory = \"" + trajectory + "\"\n");
    return proj;
}

}  // namespace

TEST(UserStepCommands, CheckLoadsTheProjectsStepsAndWarnsAboutOutsidePaths) {
    TempDir dir;
    const ScopedConfig config(dir / "config");
    const std::string outside = generic(dir / "elsewhere" / "md.nc");
    const fs::path proj = exampleProject(dir.path(), outside);
    const CommandRun r = run(proj, {"workflow", "check", "-p", "p.mdatk.toml"});
    EXPECT_EQ(r.exit, 0) << r.err;
    EXPECT_TRUE(contains(r.out, "RMSD (cpptraj, example)\"")) << r.out;
    // the broken file is reported; the example loaded all the same
    EXPECT_TRUE(contains(r.err, "error: " + mdbridge::core::pathToUtf8(fs::absolute(proj / "steps" / "broken.lua").lexically_normal()) +
                                    ":1:"))
        << r.err;
    EXPECT_TRUE(contains(r.err, "warning: " + outside + " is outside the project directory ")) << r.err;
    EXPECT_TRUE(contains(r.err, "01 · RMSD (cpptraj, example): the hand-picked input 'Trajectory'")) << r.err;
    // US-04: saved here (the record of its path), the project is no longer from another place
    mdbridge::core::editProjectWorkflow(proj / "p.mdatk.toml", [](mdbridge::core::WorkflowParams&) {});
    const CommandRun saved = run(proj, {"workflow", "check", "-p", "p.mdatk.toml"});
    EXPECT_EQ(saved.exit, 0) << saved.err;
    EXPECT_FALSE(contains(saved.err, "outside the project directory")) << saved.err;
    // copied to another directory: the warning again
    const fs::path copy = dir / "copy";
    fs::create_directories(copy);
    fs::copy(proj, copy, fs::copy_options::recursive);
    const CommandRun copied = run(copy, {"workflow", "check", "-p", "p.mdatk.toml"});
    EXPECT_TRUE(contains(copied.err, "warning: " + outside + " is outside the project directory ")) << copied.err;
    // a project without user steps: no warning (MDATK's output stays as it was)
    TempDir other;
    const ScopedConfig config2(other / "config");
    const fs::path plain = exampleProject(other.path(), outside, false);
    const CommandRun r2 = run(plain, {"workflow", "check", "-p", "p.mdatk.toml"});
    EXPECT_FALSE(contains(r2.err, "outside the project directory")) << r2.err;
}

TEST(UserStepCommands, WriteRecordsTheUserStepsInTheStepLog) {
    TempDir dir;
    const ScopedConfig config(dir / "config");
    const fs::path proj = exampleProject(dir.path(), "inputs/md.nc");
    put(proj / "inputs" / "md.nc", "CDF");
    const CommandRun r = run(proj, {"workflow", "write", "-p", "p.mdatk.toml"});
    ASSERT_EQ(r.exit, 0) << r.err;
    EXPECT_FALSE(contains(r.err, "outside the project directory")) << r.err;
    EXPECT_TRUE(fs::exists(proj / "plan" / "01_rmsd" / "p_01_rmsd.sh"));
    const std::string log = readFile(proj / "p.mdatk.toml");
    EXPECT_TRUE(contains(log, "user step 'example-rmsd' (version 1.0): ")) << log;
    EXPECT_TRUE(contains(log, mdbridge::core::sha256Hex(readFile(kExample)))) << log;
    // generate: the project's step type by name
    const CommandRun g = run(proj, {"workflow", "generate", "example-rmsd", "-p", "p.mdatk.toml", "--input",
                             "topology=inputs/sys.parm7", "--input", "trajectory=inputs/md.nc", "--dry-run"});
    EXPECT_EQ(g.exit, 0) << g.err;
    EXPECT_TRUE(contains(g.out, "===== p_01_rmsd.in\nparm ")) << g.out;
}

TEST(UserStepCommands, ToolsListsTheUsersSteps) {
    TempDir dir;
    const ScopedConfig config(dir / "config");
    put(dir / "config" / "mdbridge" / "steps" / "example-rmsd.lua", readFile(kExample));
    put(dir / "config" / "MDBridge" / "steps" / "example-rmsd.lua", readFile(kExample));  // Windows' directory name
    const CommandRun r = run(dir.path(), {"workflow", "tools"});
    ASSERT_EQ(r.exit, 0) << r.err;
    EXPECT_TRUE(contains(r.out, "\n  example-rmsd       RMSD (cpptraj, example) - RMSD of a trajectory")) << r.out;
    const CommandRun one = run(dir.path(), {"workflow", "tools", "example-rmsd"});
    ASSERT_EQ(one.exit, 0) << one.err;
    EXPECT_TRUE(contains(one.out, "RMSD (cpptraj, example) (example-rmsd)\n")) << one.out;
    EXPECT_TRUE(contains(one.out, "input  trajectory     Amber trajectory\n")) << one.out;
}
