// D3 of milestone 9 (docs/DIFFERENCES.md PRJ-15): the mdatk_version MDBridge writes is the lowest MDATK
// version that has every key the file uses. The table of the keys MDATK v0.0.4.1 lacks
// (core::keyVersions) is checked against the keys MDATK itself writes, recorded from v0.0.4.1, 0.1.1
// and 0.1.4.1 by tests/parity/make_key_sets.py (tests/data/key-versions).

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "mdbridge/core/key_versions.hpp"
#include "mdbridge/core/project_document.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/version.hpp"
#include "test_support.hpp"

using namespace mdbridge::core;
using namespace mdbridge::test;

namespace {

const fs::path kKeySets = kData / "key-versions";

// The keys one MDATK version writes, under its own names: "project:<meta key>", "params_log:<key>",
// model paths, "<tool>:<setting>" and "<tool>:<setting>=<choice value>".
std::set<std::string> mdatkKeys(const std::string& version) {
    const Value data = readJson(kKeySets / ("mdatk-" + version + ".json"));
    EXPECT_EQ(data.find("mdatk_version")->stringOr(), version);
    std::set<std::string> out;
    for (const char* group : {"project", "params_log"}) {
        for (const Value& key : *data.find(group)->get<Array>()) {
            out.insert(std::string(group) + ":" + key.stringOr());
        }
    }
    for (const Value& path : *data.find("model")->get<Array>()) {
        out.insert(path.stringOr());
    }
    for (const auto& [tool, keys] : *data.find("steps")->get<Table>()) {
        for (const Value& key : *keys.get<Array>()) {
            out.insert(tool + ":" + key.stringOr());
        }
    }
    for (const auto& [tool, options] : *data.find("choices")->get<Table>()) {
        for (const auto& [key, values] : *options.get<Table>()) {
            for (const Value& value : *values.get<Array>()) {
                out.insert(tool + ":" + key + "=" + value.stringOr());
            }
        }
    }
    return out;
}

std::vector<std::string> topLevelKeys(const std::string& text) {
    std::vector<std::string> out;
    const Value data = parseToml(text, "test");
    for (const auto& [key, value] : *data.get<Table>()) {
        out.push_back(key);
    }
    return out;
}

// Every key MDBridge writes, as keyVersions() names them; the entries about the file prefixed as
// mdatkKeys() prefixes them.
std::vector<std::string> writtenKeys() {
    std::vector<std::string> out;
    const std::vector<std::string> model = modelPaths();
    for (const std::string& key : topLevelKeys(projectText(Project{}))) {
        if (std::find(model.begin(), model.end(), key) == model.end()) {
            out.push_back("project:" + key);
        }
    }
    TempDir dir;
    writeParamsLog(dir / "MDATK_params_log.toml", Project{}, Value(Table{}));
    for (const std::string& key : topLevelKeys(readFile(dir / "MDATK_params_log.toml"))) {
        out.push_back("params_log:" + key);
    }
    out.insert(out.end(), model.begin(), model.end());
    for (const StepType& type : stepTypes()) {
        for (const Section& section : type.sections) {
            if (section.repeat) {
                out.push_back(type.name + ":" + section.key);
            }
            for (const Option& option : section.options) {
                const std::string key = type.name + ":" + (section.repeat ? section.key + "." : "") + option.key;
                out.push_back(key);
                for (const Choice& choice : option.choices) {
                    out.push_back(key + "=" + choice.value);
                }
            }
        }
    }
    return out;
}

Project withNode(const std::string& tool) {
    Project project;
    PlanNode node;
    node.id = "n1";
    node.tool = tool;
    node.settings = stepType(tool).defaults();
    project.workflow.nodes.push_back(node);
    return project;
}

}  // namespace

// The test that a key MDBridge starts to write fails without an entry in keyVersions(): every key is
// v0.0.4.1's (in MDATK v0.0.4.1's record) or has an entry, whose version agrees with the records of
// 0.1.1 and 0.1.4.1 (a key of 0.0.7 ... 0.1.1 is in 0.1.1's, a key of 0.1.2 ... 0.1.4.1 in 0.1.4.1's
// and not in 0.1.1's) and MDBridge's own keys are in none.
TEST(KeyVersions, EveryWrittenKeyHasAVersion) {
    const std::set<std::string> v0041 = mdatkKeys("0.0.4.1");
    const std::set<std::string> v011 = mdatkKeys("0.1.1");
    const std::set<std::string> v0141 = mdatkKeys("0.1.4.1");
    const std::vector<std::string> written = writtenKeys();
    EXPECT_GT(written.size(), 500U);
    for (const std::string& key : written) {
        const KeyVersion* entry = keyVersion(key);
        const std::size_t equals = key.find('=');
        if (!entry && equals != std::string::npos && keyVersion(key.substr(0, equals))) {
            // a value of a setting that has an entry came with the setting: in the record of that release
            const KeyVersion& setting = *keyVersion(key.substr(0, equals));
            EXPECT_TRUE(!laterMdatkVersion(setting.version, "0.1.4.1") && v0141.count(key)) << key;
            continue;
        }
        if (!entry) {
            EXPECT_TRUE(v0041.count(key)) << key << ": MDATK v0.0.4.1 does not write it; give it an entry in "
                                          << "src/core/key_versions.cpp (and tests/parity/improvements_versions.py)";
            continue;
        }
        const std::string name = entry->mdatkName.empty()
                                     ? key
                                     : key.substr(0, key.rfind('.') + 1) + std::string(entry->mdatkName);
        if (entry->version.empty()) {  // MDBridge's own
            EXPECT_FALSE(v0041.count(name) || v011.count(name) || v0141.count(name)) << key;
            continue;
        }
        const std::string version(entry->version);
        EXPECT_EQ(v0041.count(name) == 1, version == "0.0.4.1") << key;
        EXPECT_EQ(v011.count(name) == 1, !laterMdatkVersion(version, "0.1.1")) << key << " " << version;
        EXPECT_EQ(v0141.count(name) == 1, !laterMdatkVersion(version, "0.1.4.1")) << key << " " << version;
        EXPECT_FALSE(entry->source.empty()) << key;
    }
    for (const KeyVersion& entry : keyVersions()) {  // no entry for a key MDBridge does not write
        EXPECT_NE(std::find(written.begin(), written.end(), std::string(entry.key)), written.end()) << entry.key;
    }
}

TEST(KeyVersions, RequiredVersionOfAProject) {
    EXPECT_EQ(requiredMdatkVersion(Project{}), mdbridge::kMdatkReference);
    EXPECT_EQ(std::string(mdbridge::kMdatkReference), "0.0.4.1");
    for (const StepType& type : stepTypes()) {  // every step type but amber-build, amber-md, gromacs and their defaults
        if (type.name != "amber-build" && type.name != "amber-md" && type.name != "gromacs") {
            EXPECT_EQ(requiredMdatkVersion(withNode(type.name)), "0.0.4.1") << type.name;
        }
    }
    EXPECT_EQ(requiredMdatkVersion(withNode("amber-build")), "0.1.4");  // pbradii (0.1.4), drop_virtual (0.0.12)
    // milestone 9 B1: the waiting exit and the separate script's conda option (0.0.13), and amber-md's stage options
    EXPECT_EQ(requiredMdatkVersion(withNode("amber-md")), "0.0.13");
    EXPECT_EQ(requiredMdatkVersion(withNode("gromacs")), "0.0.13");
    Project p = withNode("input-file");
    EXPECT_EQ(requiredMdatkVersion(p), "0.0.4.1");
    for (auto& [key, value] : p.workflow.nodes[0].settings) {
        if (key == "kind") {
            value = Value("dcd");  // a file kind of 0.1.4
        }
    }
    EXPECT_EQ(requiredMdatkVersion(p), "0.1.4");
    Project q;
    q.workflow.parallel = 2;
    EXPECT_EQ(requiredMdatkVersion(q), "0.0.7");
    q.workflow.last_node = 3;
    EXPECT_EQ(requiredMdatkVersion(q), "0.0.13");
    q.workflow.cluster_mode = true;  // MDBridge's own: raises nothing
    q.workflow.user_step_dirs = {"steps"};
    EXPECT_EQ(requiredMdatkVersion(q), "0.0.13");
    Project r;
    r.workflow.scratch.push_back(withNode("amber-build").workflow.nodes[0]);  // the scratch area counts too
    EXPECT_EQ(requiredMdatkVersion(r), "0.1.4");
    // unknown keys and the settings of a step type MDATK does not have raise nothing
    Project s;
    s.unknownKeys.emplace_back("pbradii", Value("x"));
    PlanNode user;
    user.tool = "us-mine";
    user.settings = Table{{"pbradii", Value("mbondi3")}, {"kind", Value("dcd")}};
    s.workflow.nodes.push_back(user);
    EXPECT_EQ(requiredMdatkVersion(s), "0.0.4.1");
    // a part of a project, keys from the root
    EXPECT_EQ(requiredMdatkVersion(Value(Table{{"workflow", Value(Table{{"gpus", Value(std::int64_t{1})}})}})), "0.0.12");
    EXPECT_EQ(requiredMdatkVersion(Value(Table{{"cleaning", Value(Table{{"enabled", Value(true)}})}})), "0.0.4.1");
}

TEST(KeyVersions, WrittenVersionIsNeverLowered) {
    Project p = withNode("amber-build");
    const auto written = [&](const std::string& had) {
        p.mdatkVersion = had;
        return writtenMdatkVersion(p);
    };
    EXPECT_EQ(written(""), "0.1.4");
    EXPECT_EQ(written("0.0.4.1"), "0.1.4");
    EXPECT_EQ(written("0.1.1"), "0.1.4");      // raised: the file holds a key of 0.1.4 now
    EXPECT_EQ(written("0.1.4"), "0.1.4");
    EXPECT_EQ(written("0.1.4.1"), "0.1.4.1");  // MDATK 0.1.2's rule: a later file's version stays
    EXPECT_EQ(written("0.2"), "0.2");
    EXPECT_EQ(written("x0.2"), "0.1.4");       // no version
    Project plain;
    plain.mdatkVersion = "0.1.1";
    EXPECT_EQ(writtenMdatkVersion(plain), "0.1.1");
    plain.mdatkVersion = "0.0.3d";
    EXPECT_EQ(writtenMdatkVersion(plain), "0.0.4.1");
    EXPECT_TRUE(laterMdatkVersion("0.0.4.1", "0.0.4"));
    EXPECT_TRUE(laterMdatkVersion("0.1.4", "0.0.13"));
    EXPECT_TRUE(laterMdatkVersion("0.0.13", "0.0.7"));
    EXPECT_FALSE(laterMdatkVersion("0.1.4", "0.1.4.1"));
    EXPECT_FALSE(laterMdatkVersion("x", "0.0.1"));
    EXPECT_FALSE(laterMdatkVersion("0.0.1", "x"));
}

TEST(KeyVersions, ProjectFilesAndParameterLogsDeclareIt) {
    TempDir dir;
    const Project p = withNode("amber-build");
    saveProject(dir / "p.mdatk.toml", p);
    EXPECT_NE(readFile(dir / "p.mdatk.toml").find("mdatk_version = \"0.1.4\""), std::string::npos);
    EXPECT_EQ(loadProject(dir / "p.mdatk.toml").mdatkVersion, "0.1.4");
    writeParamsLog(dir / "MDATK_params_log.toml", p, Value(Table{}));
    EXPECT_NE(readFile(dir / "MDATK_params_log.toml").find("mdatk_version = \"0.1.4\""), std::string::npos);
    saveProject(dir / "q.mdatk.toml", Project{});
    EXPECT_NE(readFile(dir / "q.mdatk.toml").find("mdatk_version = \"0.0.4.1\""), std::string::npos);
    writeParamsLog(dir / "q_params_log.toml", Project{}, Value(Table{}));
    EXPECT_NE(readFile(dir / "q_params_log.toml").find("mdatk_version = \"0.0.4.1\""), std::string::npos);
}

// ED-07 with D3: a file MDBridge saved declares the version its keys need, so its comments are
// MDBridge's on the next save; a file whose version is later than that (a later MDATK's) keeps its own.
TEST(KeyVersions, OnlyALaterMdatksFileKeepsItsComments) {
    TempDir dir;
    const fs::path path = dir / "p.mdatk.toml";
    saveProject(path, withNode("amber-build"));
    std::string text = readFile(path);
    const std::string mine = "# Version of the project file layout.";
    ASSERT_NE(text.find(mine), std::string::npos);
    text.replace(text.find(mine), mine.size(), "# Edited by hand.");
    writeFile(path, text);
    {
        ProjectDocument doc;
        doc.open(path);
        EXPECT_FALSE(doc.comments());  // 0.1.4: what its keys need
        doc.save();
        EXPECT_NE(readFile(path).find(mine), std::string::npos);
    }
    text = readFile(path);
    text.replace(text.find(mine), mine.size(), "# Edited by hand.");
    const std::string version = "mdatk_version = \"0.1.4\"";
    ASSERT_NE(text.find(version), std::string::npos);
    text.replace(text.find(version), version.size(), "mdatk_version = \"0.1.4.1\"");
    writeFile(path, text);
    ProjectDocument doc;
    doc.open(path);
    EXPECT_TRUE(doc.comments());  // later than 0.1.4: a later MDATK's file
    doc.save();
    EXPECT_NE(readFile(path).find("# Edited by hand."), std::string::npos);
    EXPECT_NE(readFile(path).find("mdatk_version = \"0.1.4.1\""), std::string::npos);
}
