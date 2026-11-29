// The plan writer against a plan directory someone else prepared (the security review of milestone 7,
// 2026-11-28; DIFFERENCES WP-04, WP-05): symbolic links in the directory never redirect a write, the
// temporary files cannot be planted, names that differ only in case count as one file, and a step
// cannot overwrite the master script or the summary.

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "../core/test_support.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace {

namespace fs = std::filesystem;
namespace wf = mdbridge::workflow;
namespace core = mdbridge::core;
using core::Table;
using mdbridge::test::readFile;
using mdbridge::test::TempDir;

// A step type (with a schema of its own, US-01) that writes the files its test asks for.
std::shared_ptr<const core::StepType> writerType(const std::string& name) {
    core::StepType t;
    t.name = name;
    t.tag = "w";
    t.generates = true;
    return std::make_shared<const core::StepType>(std::move(t));
}

class Writer : public wf::Generator {
public:
    Writer(const std::string& type, std::vector<std::string> names)
        : Generator(writerType(type)), m_names(std::move(names)) {}
    std::vector<wf::GeneratedFile> generate(const Table&, const wf::StepContext&) const override {
        std::vector<wf::GeneratedFile> out;
        for (const std::string& name : m_names) {
            out.push_back(wf::GeneratedFile{name, "echo written\n", "run", ""});
        }
        return out;
    }

private:
    std::vector<std::string> m_names;
};

struct Setup {
    wf::Generators registry;
    core::WorkflowParams workflow;
};

std::unique_ptr<Setup> plan(const std::string& type, std::vector<std::string> names, bool stepFolders = true) {
    auto setup = std::make_unique<Setup>();
    setup->registry.add(std::make_shared<Writer>(type, std::move(names)));
    setup->workflow.project_name = "p";
    setup->workflow.use_stamp = false;
    setup->workflow.step_dirs = stepFolders;
    core::PlanNode node;
    node.id = "n1";
    node.tool = type;
    node.step = 1;
    setup->workflow.nodes.push_back(node);
    return setup;
}

wf::PlanOptions at(const Setup& setup, const fs::path& root) {
    wf::PlanOptions options;
    options.root = root.generic_string();
    options.generators = &setup.registry;
    return options;
}

bool linksWork(const fs::path& dir) {
    std::error_code error;
    fs::create_symlink(dir / "probe-target", dir / "probe-link", error);
    fs::remove(dir / "probe-link");
    return !error;
}

TEST(PlanWriteLinks, AStepFolderThatIsALinkIsNotWrittenThrough) {
    TempDir tmp;
    if (!linksWork(tmp.path())) {
        GTEST_SKIP() << "no symbolic links here";
    }
    const auto setup = plan("sec-links-folder", {"x.sh"});
    fs::create_directories(tmp / "outside");
    fs::create_directories(tmp / "plan");
    fs::create_directory_symlink(tmp / "outside", tmp / "plan" / "01_w");  // e.g. -> ~/.config/autostart
    wf::Plan p(setup->workflow, at(*setup, tmp / "plan"));
    EXPECT_THROW(p.write(), fs::filesystem_error);
    EXPECT_TRUE(fs::is_empty(tmp / "outside"));
}

TEST(PlanWriteLinks, AFileThatIsALinkIsNotOverwritten) {
    TempDir tmp;
    if (!linksWork(tmp.path())) {
        GTEST_SKIP() << "no symbolic links here";
    }
    const auto setup = plan("sec-links-file", {"x.sh"});
    mdbridge::test::writeFile(tmp / "bashrc", "mine");
    fs::create_directories(tmp / "plan" / "01_w");
    fs::create_symlink(tmp / "bashrc", tmp / "plan" / "01_w" / "x.sh");
    wf::Plan p(setup->workflow, at(*setup, tmp / "plan"));
    try {
        p.write();
        ADD_FAILURE() << "wrote over a link";
    } catch (const fs::filesystem_error& e) {
        EXPECT_NE(std::string(e.what()).find("symbolic link"), std::string::npos) << e.what();
    }
    EXPECT_EQ(readFile(tmp / "bashrc"), "mine");
}

TEST(PlanWriteLinks, APlantedTemporaryFileIsNotFollowed) {
    TempDir tmp;
    if (!linksWork(tmp.path())) {
        GTEST_SKIP() << "no symbolic links here";
    }
    const auto setup = plan("sec-links-tmp", {"x.sh"});
    mdbridge::test::writeFile(tmp / "bashrc", "mine");
    fs::create_directories(tmp / "plan" / "01_w");
    fs::create_symlink(tmp / "bashrc", tmp / "plan" / "01_w" / "x.sh.tmp");  // the old <name>.tmp
    wf::Plan p(setup->workflow, at(*setup, tmp / "plan"));
    p.write();
    EXPECT_EQ(readFile(tmp / "bashrc"), "mine");
    EXPECT_EQ(readFile(tmp / "plan" / "01_w" / "x.sh"), "echo written\n");
    // and the same for every atomic write (project saves too)
    fs::create_symlink(tmp / "bashrc", tmp / "p.mdatk.toml.tmp");
    core::writeFileAtomically(tmp / "p.mdatk.toml", "saved");
    EXPECT_EQ(readFile(tmp / "bashrc"), "mine");
    EXPECT_EQ(readFile(tmp / "p.mdatk.toml"), "saved");
}

TEST(PlanWriteNames, NamesThatDifferOnlyInCaseAreOneFile) {
    TempDir tmp;
    const auto setup = plan("sec-case", {"Run.sh", "run.sh"});
    wf::Plan p(setup->workflow, at(*setup, tmp / "plan"));
    const wf::WriteReport report = p.write();
    ASSERT_EQ(report.skipped.size(), 1u);
    EXPECT_NE(report.skipped[0].second.find("is also written by"), std::string::npos);
}

TEST(PlanWriteNames, AStepCannotWriteTheMasterScript) {
    TempDir tmp;
    const auto setup = plan("sec-master", {"p_00_plan.sh"}, false);
    wf::Plan p(setup->workflow, at(*setup, tmp / "plan"));
    const wf::WriteReport report = p.write();
    ASSERT_EQ(report.skipped.size(), 1u);
    EXPECT_EQ(report.skipped[0].second, "p_00_plan.sh is the plan's own master script or summary");
    EXPECT_NE(readFile(tmp / "plan" / "p_00_plan.sh"), "echo written\n");
}

}  // namespace
