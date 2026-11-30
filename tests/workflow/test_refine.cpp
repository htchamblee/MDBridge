// The refinement and planning step types through their Lua generators (src/workflow/lua/steps:
// refine.lua, dicts.lua, misc.lua) and the plan engine: counterparts of MDATK v0.0.4.1's
// tests/test_refine.py (21 tests, one TEST each, named after it) and of the planner-step tests of
// tests/test_dictionaries.py (the restraint-dicts step, the end-to-end run with a stand-in acedrg and
// `mdbridge dict finish`, the wizard preview). MDATK's own code, ported; where MDBridge deliberately
// differs the expectation is MDBridge's: D3 (no dictionaries.py helper: "$MDBRIDGE" dict finish),
// RF-01 (MDBridge's SMILES table), RF-02 ('mdbridge pdb clean' / 'mdbridge pdb annotate'). The cases
// of tests/data/workflow run byte for byte in test_plan_cases.cpp.
//
// Linux only, as the cases: MDATK's tests use POSIX paths (/data/m.pdb is no absolute path
// on Windows, where plans written are checked on Linux: docs/specs/m7-plan.md risk 9). The tests that
// need bash or python3 (syntax checks, the Coot script with a stand-in Coot, the stand-in acedrg) are
// skipped when the program is not found.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#ifndef _WIN32
#include <sys/wait.h>  // WIFEXITED, WEXITSTATUS of std::system
#endif

#include "../core/test_support.hpp"
#include "mdbridge/chem/dictionaries.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/io/cif.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace {

#ifdef _WIN32
TEST(RefineMdatk, PosixPathsOnly) { GTEST_SKIP() << "MDATK's refinement tests use POSIX paths (Linux)"; }
#else

namespace fs = std::filesystem;
namespace wf = mdbridge::workflow;
namespace core = mdbridge::core;
namespace io = mdbridge::io;
using core::Table;
using core::Value;
using mdbridge::test::readFile;
using mdbridge::test::TempDir;
using mdbridge::test::writeFile;

const std::string kStamp = "20261015-1432";

// ---- PubChem stand-in (test_dictionaries.py monkeypatches fetch_pubchem_smiles) ---------------------

struct FakePubchem {
    std::mutex mutex;
    std::map<std::string, std::string> answers;  // id -> SMILES (an unknown id: DictionaryError)
    std::vector<std::string> calls;
};

FakePubchem& pubchem() {
    static FakePubchem fake;
    return fake;
}

// The bundled generators, with the PubChem stand-in.
const wf::Generators& registry() {
    static const std::unique_ptr<wf::Generators> generators = [] {
        auto out = std::make_unique<wf::Generators>();
        wf::lua::LoadOptions options;
        options.services.pubchem = [](const std::string& id, double) {
            FakePubchem& fake = pubchem();
            const std::lock_guard<std::mutex> lock(fake.mutex);
            fake.calls.push_back(id);
            const auto it = fake.answers.find(id);
            if (it == fake.answers.end()) {
                throw io::DictionaryError("PubChem has no compound " + id);
            }
            return it->second;
        };
        wf::lua::registerBuiltInSteps(*out, options);
        return out;
    }();
    return *generators;
}

// ---- plans --------------------------------------------------------------------------------------

wf::PlanOptions planOptions(const std::string& root) {
    wf::PlanOptions options;
    options.root = root;
    options.generators = &registry();
    return options;
}

core::WorkflowParams workflow() {
    core::WorkflowParams w;
    w.project_name = "apt1";
    w.stamp = kStamp;
    return w;
}

// test_workflows.step: a single-step plan of `tool` (node "x", step `stepNo`) with the hand-picked
// files ("a;b" for several).
wf::Plan step(const std::string& tool, const Table& settings = {}, const Table& files = {}, std::int64_t stepNo = 1) {
    core::PlanNode node;
    node.id = "x";
    node.tool = tool;
    node.step = stepNo;
    node.settings = core::stepType(tool).normalise(settings, nullptr, [](const std::string&) {});
    node.files = files;
    return wf::singleStepPlan(workflow(), node, planOptions("/tmp/mdatk-plan"));
}

std::vector<std::string> messages(const wf::Plan& plan, const std::string& level = {}, const std::string& id = "x") {
    std::vector<std::string> out;
    for (const wf::Issue& i : plan.at(id).issues) {
        if (level.empty() || i.level == level) {
            out.push_back(i.message);
        }
    }
    return out;
}

bool anyContains(const std::vector<std::string>& list, const std::string& part) {
    return std::any_of(list.begin(), list.end(), [&](const std::string& m) { return m.find(part) != std::string::npos; });
}

bool anyStartsWith(const std::vector<std::string>& list, const std::string& head) {
    return std::any_of(list.begin(), list.end(), [&](const std::string& m) { return m.rfind(head, 0) == 0; });
}

std::string joined(const std::vector<std::string>& list) {
    std::string out;
    for (const std::string& m : list) {
        out += (out.empty() ? "" : " | ") + m;
    }
    return out;
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::size_t count(const std::string& text, const std::string& part) {
    std::size_t n = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) {
        ++n;
    }
    return n;
}

// test_workflows.generated: the step's files by name
std::map<std::string, wf::GeneratedFile> generated(wf::Plan& plan, const std::string& id = "x") {
    std::map<std::string, wf::GeneratedFile> out;
    for (const auto& [nid, files] : plan.generate(std::vector<std::string>{id})) {
        for (const wf::GeneratedFile& f : files) {
            out.emplace(f.name, f);
        }
    }
    return out;
}

const wf::PortValue& output(const wf::Plan& plan, const std::string& port, const std::string& id = "x") {
    const wf::PortValue* v = wf::findPort(plan.at(id).outputs, port);
    if (v == nullptr) {
        static const wf::PortValue kNone;
        ADD_FAILURE() << "no output " << port;
        return kNone;
    }
    return *v;
}

std::vector<std::string> strings(const Value& v) {
    std::vector<std::string> out;
    if (const core::Array* a = v.get<core::Array>()) {
        for (const Value& x : *a) {
            out.push_back(x.stringOr());
        }
    }
    return out;
}

std::string pathText(const fs::path& p) { return core::pathToUtf8(p); }

// ---- programs ----------------------------------------------------------------------------------

bool haveProgram(const std::string& name) {
    return std::system(("command -v " + name + " > /dev/null 2>&1").c_str()) == 0;
}

std::string shq(const std::string& s) {
    std::string out = "'";
    for (const char c : s) {
        out += c == '\'' ? std::string("'\"'\"'") : std::string(1, c);
    }
    return out + "'";
}

int status(int raw) { return WIFEXITED(raw) ? WEXITSTATUS(raw) : -1; }

// bash -n of a script text
bool bashSyntaxOk(const fs::path& dir, const std::string& name, const std::string& text) {
    const fs::path p = dir / name;
    writeFile(p, text);
    return std::system(("bash -n " + shq(pathText(p)) + " > /dev/null 2>&1").c_str()) == 0;
}

// ---- test_pdbtools.make_pdb (MDATK's fixture, ported): nucleotides with AmberTools' RNA.lib
// geometry, mirrored for L ---------------------------------------------------------------------------

struct AtomXyz {
    const char* name;
    double x, y, z;
};

const std::vector<AtomXyz> kBackbone = {
    {"P", 2.314, 1.777, -0.478},  {"OP1", 1.933, 3.073, -1.082}, {"OP2", 3.157, 0.872, -1.292},
    {"O5'", 2.994, 2.142, 0.923}, {"C5'", 2.156, 2.552, 2.020},  {"H5''", 1.605, 3.450, 1.741},
    {"C4'", 3.008, 2.848, 3.243}, {"O4'", 3.228, 1.605, 3.977},  {"C1'", 4.559, 1.151, 3.778},
    {"C3'", 4.416, 3.378, 2.961}, {"C2'", 5.230, 2.096, 2.779},  {"O2'", 6.273, 2.050, 3.757},
    {"HO2'", 6.759, 1.235, 3.611}, {"O3'", 5.030, 4.129, 3.998},
};

const std::vector<AtomXyz>& baseAtoms(char base) {
    static const std::map<char, std::vector<AtomXyz>> b = {
        {'A', {{"N9", 4.539, -0.297, 3.316}, {"C8", 4.337, -0.846, 2.077}, {"N7", 4.453, -2.141, 2.049},
               {"C5", 4.754, -2.480, 3.363}, {"C6", 4.998, -3.708, 3.989}, {"N6", 4.977, -4.883, 3.346},
               {"N1", 5.265, -3.689, 5.302}, {"C2", 5.285, -2.520, 5.935}, {"N3", 5.073, -1.309, 5.456},
               {"C4", 4.806, -1.356, 4.133}}},
        {'C', {{"N1", 4.501, -0.268, 3.327}, {"C6", 4.258, -0.582, 2.026}, {"C5", 4.206, -1.878, 1.616},
               {"C4", 4.416, -2.881, 2.614}, {"N4", 4.379, -4.159, 2.286}, {"N3", 4.653, -2.564, 3.884},
               {"C2", 4.701, -1.262, 4.273}, {"O2", 4.919, -0.928, 5.447}}},
        {'G', {{"N9", 4.500, -0.268, 3.327}, {"C8", 4.268, -0.773, 2.063}, {"N7", 4.279, -2.081, 2.002},
               {"C5", 4.535, -2.475, 3.310}, {"C6", 4.665, -3.772, 3.873}, {"O6", 4.578, -4.865, 3.316},
               {"N1", 4.926, -3.709, 5.247}, {"C2", 5.048, -2.547, 5.982}, {"N2", 5.299, -2.702, 7.289},
               {"N3", 4.928, -1.333, 5.453}, {"C4", 4.674, -1.377, 4.118}}},
        {'U', {{"N1", 4.539, -0.307, 3.313}, {"C6", 4.317, -0.673, 2.011}, {"C5", 4.360, -1.958, 1.634},
               {"C4", 4.643, -2.997, 2.590}, {"O4", 4.703, -4.199, 2.337}, {"N3", 4.853, -2.538, 3.874},
               {"C2", 4.815, -1.224, 4.292}, {"O2", 5.015, -0.915, 5.455}}},
    };
    return b.at(base);
}

std::string format(const char* pattern, auto... args) {
    char buf[256];
    std::snprintf(buf, sizeof buf, pattern, args...);
    return buf;
}

std::string atomLine(int serial, const std::string& name, const std::string& resname, const std::string& chain,
                     int resseq, double x, double y, double z) {
    const std::string element = name.substr(name.find_first_not_of("0123456789"), 1);
    const std::string field = name.size() == 4 ? name : " " + name + std::string(3 - std::min<std::size_t>(3, name.size()), ' ');
    return format("%-6s%5d %s %3s %1s%4d    %8.3f%8.3f%8.3f  1.00  0.00          %2s", "ATOM", serial, field.c_str(),
                  resname.c_str(), chain.empty() ? " " : chain.c_str(), resseq, x, y, z, element.c_str());
}

struct Res {
    std::string name;
    int resseq;
    char base;
    bool mirror;
};
using Segments = std::vector<std::pair<std::string, std::vector<Res>>>;

std::string makePdb(const Segments& segments, const std::vector<std::string>& header = {}) {
    std::vector<std::string> lines = header;
    int serial = 0;
    int k = 0;
    for (const auto& [chain, residues] : segments) {
        const Res* last = nullptr;
        for (const Res& r : residues) {
            const double sign = r.mirror ? -1.0 : 1.0;
            std::vector<AtomXyz> atoms(kBackbone.begin(), kBackbone.begin() + 9);
            atoms.insert(atoms.end(), baseAtoms(r.base).begin(), baseAtoms(r.base).end());
            atoms.insert(atoms.end(), kBackbone.begin() + 9, kBackbone.end());
            for (const AtomXyz& a : atoms) {
                lines.push_back(atomLine(++serial, a.name, r.name, chain, r.resseq, sign * a.x, a.y, a.z + 7.0 * k));
            }
            ++k;
            last = &r;
        }
        ++serial;
        lines.push_back(format("TER   %5d      %3s %1s%4d", serial, last->name.c_str(), chain.c_str(), last->resseq));
    }
    lines.push_back("END");
    std::string text;
    for (const std::string& l : lines) {
        text += l + "\n";
    }
    return text;
}

std::string write(const fs::path& dir, const std::string& name, const std::string& text) {
    writeFile(dir / name, text);
    return pathText(dir / name);
}

// test_refine.lrna_model: one chain A of L (mirrored) nucleotides with the given names (5' variants
// without their 5'-phosphate unless `phosphate5`)
std::string lrnaModel(const fs::path& dir, const std::vector<std::string>& names = {"0G5", "0C", "0A3"},
                      bool mirror = true, const std::string& file = "model.pdb", bool phosphate5 = false) {
    std::vector<Res> residues;
    for (std::size_t k = 0; k < names.size(); ++k) {
        const std::string& n = names[k];
        residues.push_back({n, static_cast<int>(k + 1), n[n.find_first_not_of("0LR")], mirror});
    }
    const std::string text = makePdb({{"A", residues}});
    std::string out;
    for (std::size_t start = 0; start < text.size();) {
        const std::size_t end = text.find('\n', start);
        const std::string line = text.substr(start, end - start + 1);
        start = end + 1;
        if (!phosphate5 && line.rfind("ATOM", 0) == 0) {
            std::string res = line.substr(17, 3);
            res.erase(0, res.find_first_not_of(' '));
            std::string atom = line.substr(12, 4);
            atom.erase(0, atom.find_first_not_of(' '));
            atom.erase(atom.find_last_not_of(' ') + 1);
            if (!res.empty() && res.back() == '5' && (atom == "P" || atom == "OP1" || atom == "OP2" || atom == "OP3")) {
                continue;
            }
        }
        out += line;
    }
    return write(dir, file, out);
}

Table phenixSettings(Table extra = {}) {
    Table out{{"resolution", Value(3.5)}};
    for (auto& [k, v] : extra) {
        bool replaced = false;
        for (auto& [k2, v2] : out) {
            if (k2 == k) {
                v2 = v;
                replaced = true;
            }
        }
        if (!replaced) {
            out.emplace_back(k, v);
        }
    }
    return out;
}

wf::Plan phenix(const Table& settings = {}, Table files = {}) {
    if (files.empty()) {
        files = {{"model", Value("/tmp/missing/model.pdb")}, {"map", Value("/tmp/missing/map.mrc")}};
    }
    return step("phenix-rsr", phenixSettings(settings), files);
}

// ================================================================================================
// test_refine.py

TEST(RefineMdatk, test_registered_in_refinement_category) {
    for (const std::string name : {"phenix-rsr", "coot-rsr"}) {
        const core::StepType& tool = core::stepType(name);
        EXPECT_EQ(tool.category, "Refinement");
        EXPECT_TRUE(tool.generates);
        ASSERT_EQ(tool.outputs.size(), 2u);
        EXPECT_EQ(tool.outputs[0].name, "refined");
        EXPECT_EQ(tool.outputs[1].name, "log");
        EXPECT_EQ(tool.outputs[0].kinds.front(), "pdb");
        EXPECT_EQ(tool.outputs[1].kinds.front(), "text");
        for (const core::Port& p : tool.inputs) {
            if (p.name == "map") {
                EXPECT_EQ(p.kinds, std::vector<std::string>{"map"});
            }
            if (p.name == "dictionaries") {
                EXPECT_TRUE(p.multiple && p.optional);
                EXPECT_EQ(p.kinds, std::vector<std::string>{"cif"});
            }
        }
        // the bundled generator implements it
        EXPECT_NE(registry().find(name), nullptr);
    }
    for (const std::string name : {"restraint-dicts", "note", "input-file", "mdatk"}) {
        EXPECT_NE(registry().find(name), nullptr) << name;
    }
}

class PhenixVersions : public testing::TestWithParam<std::string> {};

TEST_P(PhenixVersions, test_phenix_script_for_both_versions) {
    const std::string version = GetParam();
    wf::Plan plan = phenix({{"phenix_version", Value(version)}, {"phenix_dir", Value("/opt/phenix-" + version)},
                            {"macro_cycles", Value(3)}, {"run_rigid_body", Value(true)}, {"run_adp", Value(false)},
                            {"nproc", Value(8)}, {"random_seed", Value(42)},
                            {"extra", Value("# a comment\nramachandran_plot_restraints.enabled=False\n"
                                            "write_initial_geo_file=False")}},
                           {{"model", Value("/data/m.pdb")}, {"map", Value("/data/emd_1.map")},
                            {"dictionaries", Value("/data/0A5.cif;/data/0G3.cif")}});
    EXPECT_TRUE(messages(plan, "error").empty()) << joined(messages(plan, "error"));
    auto files = generated(plan);
    const wf::GeneratedFile& sh = files.at("apt1_01_phenix-rsr_20261015-1432.sh");
    EXPECT_EQ(sh.role, "run");
    const std::string& text = sh.content;
    EXPECT_TRUE(contains(text, "source /opt/phenix-" + version + "/phenix_env.sh"));
    EXPECT_TRUE(contains(text, "# Phenix " + version));
    EXPECT_TRUE(contains(text, "phenix.real_space_refine \\\n    /data/m.pdb \\\n    /data/emd_1.map \\\n"));
    EXPECT_TRUE(contains(text, "    /data/0A5.cif \\\n    /data/0G3.cif \\\n"));
    EXPECT_TRUE(contains(text, "resolution=3.5 \\") && contains(text, "macro_cycles=3 \\"));
    EXPECT_TRUE(contains(text, "run=minimization_global+rigid_body+local_grid_search \\"));
    EXPECT_TRUE(contains(text, "pdb_interpretation.secondary_structure.enabled=True \\"));
    EXPECT_TRUE(contains(text, "nproc=8 \\") && contains(text, "random_seed=42 \\"));
    EXPECT_TRUE(contains(text, "output.prefix=apt1_01_phenix-rsr_20261015-1432 \\"));
    EXPECT_TRUE(contains(text, "    ramachandran_plot_restraints.enabled=False \\\n    write_initial_geo_file=False \\\n"));
    EXPECT_FALSE(contains(text, "a comment"));
    EXPECT_TRUE(contains(text, "ls -t apt1_01_phenix-rsr_20261015-1432*real_space_refined*.pdb"));
    EXPECT_TRUE(contains(text, "real_space_refined*.cif"));
    EXPECT_TRUE(contains(text, "cp \"$OUT\" apt1_01_refined_20261015-1432.pdb"));
    for (const auto& [name, f] : files) {
        EXPECT_FALSE(name.size() > 4 && name.substr(name.size() - 4) == ".eff") << name;  // no dot-bracket given
    }
    EXPECT_EQ(output(plan, "refined").paths, std::vector<std::string>{"01_phenix-rsr/apt1_01_refined_20261015-1432.pdb"});
    EXPECT_EQ(output(plan, "log").paths, std::vector<std::string>{"01_phenix-rsr/apt1_01_phenix-rsr_20261015-1432.log"});
}

INSTANTIATE_TEST_SUITE_P(RefineMdatk, PhenixVersions, testing::Values("1.21", "2.x"),
                         [](const testing::TestParamInfo<std::string>& info) {
                             return info.param == "1.21" ? std::string("v1_21") : std::string("v2_x");
                         });

TEST(RefineMdatk, test_phenix_defaults_and_options_off) {
    wf::Plan plan = phenix({{"na_ss", Value(false)}, {"prefix", Value("my run")}});
    const std::string text = generated(plan).at("apt1_01_phenix-rsr_20261015-1432.sh").content;
    EXPECT_FALSE(contains(text, "source ") || contains(text, "secondary_structure"));
    EXPECT_FALSE(contains(text, "nproc=") || contains(text, "random_seed"));
    EXPECT_TRUE(contains(text, "run=minimization_global+local_grid_search+adp"));
    EXPECT_TRUE(contains(text, "output.prefix=my_run") && contains(text, "ls -t my_run*real_space_refined*.pdb"));
    EXPECT_TRUE(anyContains(messages(plan, "info"), "output prefix written as my_run"));
    EXPECT_TRUE(anyContains(messages(plan, "info"), "must be on PATH"));
    // MDBridge: one "_" per character of the prefix, also for characters beyond ASCII
    wf::Plan wide = phenix({{"prefix", Value("Lauf \xc3\xa4")}});
    EXPECT_TRUE(contains(generated(wide).at("apt1_01_phenix-rsr_20261015-1432.sh").content, "output.prefix=Lauf__ \\"));
}

TEST(RefineMdatk, test_phenix_script_passes_bash_syntax_check) {
    if (!haveProgram("bash")) {
        GTEST_SKIP() << "no bash";
    }
    TempDir tmp;
    wf::Plan plan = phenix({{"phenix_dir", Value("/opt/phenix")}, {"sequence", Value("GGGCAC GUGCCC")},
                            {"dotbracket", Value("(((((( ))))))")}, {"numbering", Value("continuous")}});
    for (const auto& [name, f] : generated(plan)) {
        if (name.size() > 3 && name.substr(name.size() - 3) == ".sh") {
            EXPECT_TRUE(bashSyntaxOk(tmp.path(), name, f.content)) << name;
        }
    }
}

TEST(RefineMdatk, test_phenix_eff_from_dot_bracket) {
    wf::Plan plan = phenix({{"sequence", Value("GGGCAC GUGCCU")}, {"dotbracket", Value("(((((( ))))))")},
                            {"numbering", Value("continuous")}});
    EXPECT_TRUE(messages(plan, "error").empty()) << joined(messages(plan, "error"));
    auto files = generated(plan);
    const std::string eff = files.at("apt1_01_basepairs_20261015-1432.eff").content;
    EXPECT_EQ(eff.rfind("# Base-pair restraints for phenix.real_space_refine", 0), 0u);
    std::vector<std::string> lines;
    for (std::size_t start = 0; start < eff.size();) {
        const std::size_t end = eff.find('\n', start);
        std::string line = eff.substr(start, end - start);
        line.erase(0, line.find_first_not_of(' '));
        lines.push_back(line);
        start = end + 1;
    }
    ASSERT_GE(lines.size(), 6u);
    EXPECT_EQ(std::vector<std::string>(lines.begin() + 2, lines.begin() + 6),
              (std::vector<std::string>{"pdb_interpretation {", "secondary_structure {", "enabled = True", "nucleic_acid {"}));
    EXPECT_EQ(count(eff, "base_pair {"), 6u);
    EXPECT_FALSE(contains(eff, "stacking_pair"));
    // G1-U12 is a wobble pair (Saenger 28); the rest are Watson-Crick G-C (19) / A-U (20)
    const std::size_t a = eff.find("base_pair {");
    const std::string first = eff.substr(a, eff.find("base_pair {", a + 1) - a);
    EXPECT_TRUE(contains(first, "base1 = \"chain 'A' and resid 1\"") && contains(first, "base2 = \"chain 'B' and resid 12\""));
    EXPECT_TRUE(contains(first, "saenger_class = 28"));
    EXPECT_TRUE(contains(eff, "base1 = \"chain 'A' and resid 5\"") && contains(eff, "base2 = \"chain 'B' and resid 8\""));
    EXPECT_EQ(count(eff, "saenger_class = 19"), 4u);
    EXPECT_EQ(count(eff, "saenger_class = 20"), 1u);
    EXPECT_EQ(count(eff, "{"), count(eff, "}"));
    EXPECT_TRUE(contains(files.at("apt1_01_phenix-rsr_20261015-1432.sh").content, "    apt1_01_basepairs_20261015-1432.eff \\"));
    // per-chain numbering restarts at 1; no wobble pairs without the option
    wf::Plan chain = phenix({{"sequence", Value("GGGCAC GUGCCU")}, {"dotbracket", Value("(((((( ))))))")},
                             {"numbering", Value("chain")}, {"wobble", Value(false)}});
    const std::string eff2 = generated(chain).at("apt1_01_basepairs_20261015-1432.eff").content;
    EXPECT_EQ(count(eff2, "base_pair {"), 5u);
    EXPECT_FALSE(contains(eff2, "saenger_class = 28"));
    EXPECT_TRUE(contains(eff2, "base2 = \"chain 'B' and resid 2\""));
    EXPECT_TRUE(anyContains(messages(chain, "info"), "1 base pair(s) not restrained (GU)"));
}

TEST(RefineMdatk, test_phenix_eff_numbering_from_model) {
    TempDir tmp;
    const std::string model = write(tmp.path(), "m.pdb", makePdb({{"C", {{"G", 45, 'G', false}, {"G", 46, 'G', false}}},
                                                                  {"D", {{"C", 70, 'C', false}, {"C", 71, 'C', false}}}}));
    const Table files{{"model", Value(model)}, {"map", Value(model)}};
    wf::Plan plan = phenix({{"sequence", Value("GG CC")}, {"dotbracket", Value("(( ))")}}, files);
    EXPECT_TRUE(messages(plan, "error").empty()) << joined(messages(plan, "error"));
    const std::string eff = generated(plan).at("apt1_01_basepairs_20261015-1432.eff").content;
    EXPECT_TRUE(contains(eff, "base1 = \"chain 'C' and resid 45\"") && contains(eff, "base2 = \"chain 'D' and resid 71\""));
    EXPECT_TRUE(contains(eff, "base1 = \"chain 'C' and resid 46\"") && contains(eff, "base2 = \"chain 'D' and resid 70\""));
    wf::Plan longer = phenix({{"sequence", Value("GGG CCC")}, {"dotbracket", Value("((( )))")}}, files);
    EXPECT_TRUE(anyContains(messages(longer, "error"), "6 nucleotides, the model 4"));
    wf::Plan other = phenix({{"sequence", Value("GA UC")}, {"dotbracket", Value("(( ))")}}, files);
    EXPECT_TRUE(anyContains(messages(other, "warning"), "sequence differs from the model at 2 position(s)"));
}

TEST(RefineMdatk, test_phenix_eff_from_annotation) {
    TempDir tmp;
    const std::vector<std::string> header{"REMARK 950 MDBridge BASE-PAIR ANNOTATION",
                                          "REMARK 950 PAIR  A   1 0G  B   4 0C  WCc",
                                          "REMARK 950 PAIR  A   2 0G  B   3 0U  GUc",
                                          "REMARK 950 PAIR  A   1 0G  B   3 0U  cWH",
                                          "REMARK 950 STACK A   1 0G  A   2 0G  >>"};
    const std::string model = write(tmp.path(), "m.pdb",
                                    makePdb({{"A", {{"0G", 1, 'G', true}, {"0G", 2, 'G', true}}},
                                             {"B", {{"0U", 3, 'U', true}, {"0C", 4, 'C', true}}}},
                                            header));
    wf::Plan plan = phenix({{"pairs_source", Value("annotation")}, {"stacking", Value(true)}},
                           {{"model", Value(model)}, {"map", Value(model)}});
    EXPECT_TRUE(messages(plan, "error").empty()) << joined(messages(plan, "error"));
    EXPECT_TRUE(anyContains(messages(plan, "info"), "1 annotated pair(s) are not Watson-Crick"));
    const std::string eff = generated(plan).at("apt1_01_basepairs_20261015-1432.eff").content;
    EXPECT_TRUE(contains(eff, "# Source: REMARK 950 annotation of m.pdb"));
    EXPECT_EQ(count(eff, "base_pair {"), 2u);
    EXPECT_EQ(count(eff, "stacking_pair {"), 1u);
    EXPECT_TRUE(contains(eff, "saenger_class = 19") && contains(eff, "saenger_class = 28"));
    // RF-03: an annotation without STACK records (MDBridge's own) says so
    const std::string unstacked = write(tmp.path(), "u.pdb",
                                        makePdb({{"A", {{"0G", 1, 'G', true}}}, {"B", {{"0C", 4, 'C', true}}}},
                                                {"REMARK 950 PAIR  A   1 0G  B   4 0C  WCc"}));
    wf::Plan noStacks = phenix({{"pairs_source", Value("annotation")}, {"stacking", Value(true)}},
                               {{"model", Value(unstacked)}, {"map", Value(unstacked)}});
    EXPECT_TRUE(anyContains(messages(noStacks, "info"), "the annotation has no STACK records (they come from MDATK's "
                                                        "barnaba engine; 'mdbridge pdb annotate' writes none)"));
    const std::string plain = write(tmp.path(), "plain.pdb", makePdb({{"A", {{"G", 1, 'G', false}}}}));
    wf::Plan none = phenix({{"pairs_source", Value("annotation")}}, {{"model", Value(plain)}, {"map", Value(plain)}});
    EXPECT_TRUE(anyContains(messages(none, "warning"), "mdbridge pdb annotate"));  // RF-02
    wf::Plan missing = phenix({{"pairs_source", Value("annotation")}});
    EXPECT_TRUE(anyContains(messages(missing, "error"), "must exist when the files are written"));
}

TEST(RefineMdatk, test_phenix_checks) {
    EXPECT_TRUE(anyContains(messages(phenix({{"resolution", Value()}}), "error"), "give the resolution"));
    EXPECT_TRUE(anyContains(messages(phenix({{"resolution", Value(25.0)}}), "warning"), "outside the usual 1-20 Å"));
    EXPECT_TRUE(anyContains(messages(phenix({{"resolution", Value(0.8)}}), "warning"), "outside the usual 1-20 Å"));
    EXPECT_TRUE(anyContains(messages(phenix({{"run_minimization_global", Value(false)},
                                             {"run_local_grid_search", Value(false)},
                                             {"run_adp", Value(false)}}),
                                     "error"),
                            "at least one run strategy"));
    EXPECT_TRUE(anyContains(messages(phenix({{"resolution", Value(6.0)}, {"na_ss", Value(false)}}), "info"),
                            "RNA helices tend to deform"));
    const std::vector<std::string> errs = messages(step("phenix-rsr", {{"resolution", Value(3.0)}}), "error");
    EXPECT_TRUE(anyStartsWith(errs, "Model (PDB): connect a step"));
    EXPECT_TRUE(anyStartsWith(errs, "Density map: connect a step"));
    EXPECT_TRUE(anyContains(messages(phenix(), "warning"), "Density map: file not found (yet)"));
    EXPECT_TRUE(messages(phenix({{"pairs_source", Value("none")}, {"dotbracket", Value("((..))")}}), "error").empty());
}

class RefineTools : public testing::TestWithParam<std::string> {};

TEST_P(RefineTools, test_lrna_variants_need_dictionaries) {
    const std::string tool = GetParam();
    TempDir tmp;
    const std::string model = lrnaModel(tmp.path());
    const std::string program = tool == "phenix-rsr" ? "Phenix" : "Coot";
    const Table settings{{"resolution", Value(3.0)}};
    wf::Plan plan = step(tool, tool == "phenix-rsr" ? settings : Table{}, {{"model", Value(model)}, {"map", Value(model)}});
    std::string warn = joined(messages(plan, "warning"));
    EXPECT_TRUE(contains(warn, "0A3, 0G5") && contains(warn, "connect a 'restraint-dicts' step")) << warn;
    EXPECT_TRUE(contains(warn, "it knows 0A/0C/0G/0U"));
    EXPECT_TRUE(anyContains(messages(plan, "info"), "0C are Chemical Component Dictionary entries; " + program));
    // dictionaries chosen by hand: the codes are read from the files
    const std::string d1 = write(tmp.path(), "0G5.cif", "data_comp_list\nloop_\n_chem_comp.id\n0G5\ndata_comp_0G5\n");
    wf::Plan one = step(tool, tool == "phenix-rsr" ? settings : Table{},
                        {{"model", Value(model)}, {"map", Value(model)}, {"dictionaries", Value(d1)}});
    warn = joined(messages(one, "warning"));
    EXPECT_TRUE(contains(warn, "no restraint dictionary for 0A3 among the connected dictionaries")) << warn;
    const std::string d2 = write(tmp.path(), "0A3.cif", "data_comp_0A3\n_chem_comp.id 0A3\n");
    wf::Plan both = step(tool, tool == "phenix-rsr" ? settings : Table{},
                         {{"model", Value(model)}, {"map", Value(model)}, {"dictionaries", Value(d1 + ";" + d2)}});
    for (const std::string& m : messages(both, "warning")) {
        EXPECT_FALSE(contains(m, "dictionar")) << m;
    }
}

TEST_P(RefineTools, test_amber_style_and_cpptraj_names_are_flagged) {
    const std::string tool = GetParam();
    TempDir tmp;
    const Table settings = tool == "phenix-rsr" ? Table{{"resolution", Value(3.0)}} : Table{};
    const std::string amber = lrnaModel(tmp.path(), {"LG5", "LC", "LA3"}, true, "amber.pdb");
    std::string warn = joined(messages(step(tool, settings, {{"model", Value(amber)}, {"map", Value(amber)}}), "warning"));
    EXPECT_TRUE(contains(warn, "does not recognise the residue names") && contains(warn, "LG5 x1") && contains(warn, "LA3 x1"))
        << warn;
    EXPECT_TRUE(contains(warn, "mdbridge pdb clean --scheme ccd"));  // RF-02
    const std::string dterm = write(tmp.path(), "d.pdb", makePdb({{"A", {{"G5", 1, 'G', false}, {"C3", 2, 'C', false}}}}));
    EXPECT_TRUE(anyContains(messages(step(tool, settings, {{"model", Value(dterm)}, {"map", Value(dterm)}}), "warning"),
                            "G5 x1, C3 x1"));
    // cpptraj output: L sugars with plain D names
    const std::string cpptraj = lrnaModel(tmp.path(), {"G", "C", "A"}, true, "cpptraj.pdb");
    EXPECT_TRUE(anyContains(messages(step(tool, settings, {{"model", Value(cpptraj)}, {"map", Value(cpptraj)}}), "warning"),
                            "3 residues have L sugars but D names"));
    // D-RNA with CCD names: nothing to report about names
    const std::string plain = write(tmp.path(), "plain.pdb", makePdb({{"A", {{"G", 1, 'G', false}, {"C", 2, 'C', false}}}}));
    EXPECT_TRUE(messages(step(tool, settings, {{"model", Value(plain)}, {"map", Value(plain)}}), "warning").empty());
}

INSTANTIATE_TEST_SUITE_P(RefineMdatk, RefineTools, testing::Values("phenix-rsr", "coot-rsr"),
                         [](const testing::TestParamInfo<std::string>& info) {
                             return info.param == "phenix-rsr" ? std::string("phenix") : std::string("coot");
                         });

TEST(RefineMdatk, test_model_from_a_step_and_lrna_builder_data) {
    core::WorkflowParams w = workflow();
    core::PlanNode src = wf::addNode(w, "phenix-rsr");
    for (core::PlanNode& n : w.nodes) {
        if (n.id == src.id) {
            n.settings = core::stepType("phenix-rsr").normalise({{"resolution", Value(3.0)}}, nullptr,
                                                                [](const std::string&) {});
            n.files = {{"model", Value("/tmp/missing/m.pdb")}, {"map", Value("/tmp/missing/m.mrc")}};
        }
    }
    const core::PlanNode coot = wf::addNode(w, "coot-rsr");
    for (core::PlanNode& n : w.nodes) {
        if (n.id == coot.id) {
            n.files = {{"map", Value("/tmp/missing/m.mrc")}};
        }
    }
    wf::connect(w, src.id, "refined", coot.id, "model", &registry());
    wf::Plan plan(w, planOptions("/tmp/mdatk-plan"));
    const wf::ResolvedStep& st = plan.at(coot.id);
    ASSERT_TRUE(st.ctx.has_value());
    EXPECT_EQ(st.ctx->inp("model"), "../01_phenix-rsr/apt1_01_refined_20261015-1432.pdb");
    EXPECT_TRUE(anyContains(messages(plan, "info", coot.id), "residue names are checked once the model exists"));
    EXPECT_TRUE(anyContains(messages(plan, "info", coot.id), "found in the model when the script runs"));
    const std::string py = generated(plan, coot.id).at("apt1_02_coot-rsr_20261015-1432.py").content;
    EXPECT_TRUE(contains(py, "MODEL = '../01_phenix-rsr/apt1_01_refined_20261015-1432.pdb'"));
    EXPECT_TRUE(contains(py, "ZONES = None"));
}

class CootVersions : public testing::TestWithParam<std::pair<std::string, std::string>> {};

TEST_P(CootVersions, test_coot_scripts_for_both_versions) {
    const auto& [version, flags] = GetParam();
    TempDir tmp;
    std::vector<std::string> names{"0G5"};
    for (int k = 0; k < 22; ++k) {
        names.push_back("0C");
    }
    names.push_back("0A3");
    const std::string model = lrnaModel(tmp.path(), names);
    wf::Plan plan = step("coot-rsr",
                         {{"coot_version", Value(version)}, {"coot_exe", Value("/opt/coot/bin/coot")}, {"zone_size", Value(10)},
                          {"overlap", Value(3)}, {"cycles", Value(3)}, {"weight_mode", Value("fixed")},
                          {"weight", Value(45.0)}, {"torsions", Value(true)}},
                         {{"model", Value(model)}, {"map", Value("/data/emd.map")},
                          {"dictionaries", Value("/d/0G5.cif;/d/0A3.cif")}});
    EXPECT_TRUE(messages(plan, "error").empty()) << joined(messages(plan, "error"));
    auto files = generated(plan);
    const wf::GeneratedFile& sh = files.at("apt1_01_coot-rsr_20261015-1432.sh");
    const wf::GeneratedFile& py = files.at("apt1_01_coot-rsr_20261015-1432.py");
    EXPECT_EQ(sh.role, "run");
    EXPECT_EQ(py.role, "input");
    EXPECT_TRUE(contains(sh.content, "/opt/coot/bin/coot " + flags + " apt1_01_coot-rsr_20261015-1432.py < /dev/null "
                                     "> apt1_01_coot-rsr_20261015-1432.log 2>&1"))
        << sh.content;
    EXPECT_EQ(contains(sh.content, "--no-guano"), version == "0.9");
    EXPECT_TRUE(contains(sh.content, "# Coot batch real-space refinement (Coot " + version + ")"));
    const std::string& text = py.content;
    std::vector<std::string> pyLines;  // text.splitlines()[3]
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        pyLines.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    ASSERT_GT(pyLines.size(), 3u);
    EXPECT_EQ(pyLines[3], "from __future__ import print_function");
    EXPECT_TRUE(contains(text, "DICTIONARIES = ['/d/0G5.cif', '/d/0A3.cif']"));
    EXPECT_TRUE(contains(text, "WEIGHT_MODE = 'fixed'") && contains(text, "WEIGHT = 45.0") && contains(text, "TORSIONS = True"));
    EXPECT_TRUE(contains(text, "    ('A', 1, 10),\n    ('A', 8, 17),\n    ('A', 15, 24),\n]"));
    EXPECT_TRUE(contains(text, "'accept': ('accept_regularizement', 'accept_moving_atoms'),"));
    EXPECT_FALSE(std::regex_search(text, std::regex(R"((^|[^\w'])f['"])")));  // no f-strings: Python 2.7 too
    if (haveProgram("bash")) {
        EXPECT_TRUE(bashSyntaxOk(tmp.path(), "coot.sh", sh.content));
    }
    if (haveProgram("python3")) {
        const std::string p = write(tmp.path(), "coot.py", text);
        EXPECT_EQ(status(std::system(("python3 -I -c " + shq("compile(open(" + core::pythonStringRepr(p) +
                                                                ").read(), 'coot.py', 'exec')") +
                                      " > /dev/null 2>&1")
                                         .c_str())),
                  0);
    }
}

INSTANTIATE_TEST_SUITE_P(RefineMdatk, CootVersions,
                         testing::Values(std::make_pair(std::string("0.9"), std::string("--no-graphics --no-guano --script")),
                                         std::make_pair(std::string("1.x"), std::string("--no-graphics --script"))),
                         [](const testing::TestParamInfo<std::pair<std::string, std::string>>& info) {
                             return info.param.first == "0.9" ? std::string("v0_9") : std::string("v1_x");
                         });

// The Coot script of a model (a single-step plan with these settings): R.coot_script's arguments
// become settings and inputs.
std::string cootScript(const fs::path& dir, const Table& settings, const std::string& model, const std::string& map,
                       const std::string& dictionaries = {}) {
    Table files{{"model", Value(model)}, {"map", Value(map)}};
    if (!dictionaries.empty()) {
        files.emplace_back("dictionaries", Value(dictionaries));
    }
    wf::Plan plan = step("coot-rsr", settings, files);
    (void)dir;
    return generated(plan).at("apt1_01_coot-rsr_20261015-1432.py").content;
}

TEST(RefineMdatk, test_coot_script_compiles_as_python2_syntax_subset) {
    TempDir tmp;
    const std::string text = cootScript(tmp.path(), {{"residues", Value("A:1-5, 7-9")}, {"zone_size", Value(5)},
                                                     {"overlap", Value(1)}, {"cycles", Value(1)},
                                                     {"weight_mode", Value("auto")}, {"coot_version", Value("0.9")}},
                                        "m.pdb", "m.map");
    EXPECT_TRUE(contains(text, "RANGES = [('A', 1, 5), (None, 7, 9)]")) << text.substr(0, 800);
    EXPECT_TRUE(contains(text, "ZONES = None"));
    if (!haveProgram("python3")) {
        GTEST_SKIP() << "no python3";
    }
    const std::string p = write(tmp.path(), "coot.py", text);
    EXPECT_EQ(status(std::system(("python3 -I -c " + shq("compile(open(" + core::pythonStringRepr(p) +
                                                            ").read(), 'coot.py', 'exec')") + " > /dev/null 2>&1")
                                     .c_str())),
              0);
}

// _fake_coot: the stand-in Coot functions, as Coot 0.9's globals or Coot 1.x's module; the calls are
// written as JSON to calls.json
const char* kFakeCoot = R"py(
import json, os, sys, types
style, script = sys.argv[1], sys.argv[2]
calls = []
accept = 'accept_regularizement' if style == '0.9-globals' else 'accept_moving_atoms'
def record(name, result=None):
    def fn(*args):
        calls.append([name] + list(args))
        return result
    return fn
funcs = {name: record(name, 0) for name in (
    'read_cif_dictionary', 'set_imol_refinement_map', 'set_refinement_immediate_replacement', 'refine_zone',
    'set_matrix', 'set_refine_with_torsion_restraints', accept)}
funcs['read_pdb'] = record('read_pdb', 0)
funcs['handle_read_ccp4_map'] = record('handle_read_ccp4_map', 1)
def write_pdb_file(imol, path):
    calls.append(['write_pdb_file', imol, path])
    with open(path, 'w') as fh:
        fh.write('END\n')
funcs['write_pdb_file'] = write_pdb_file
funcs['coot_real_exit'] = record('coot_real_exit')
namespace = {'__name__': '__main__'}
if style == '0.9-globals':
    namespace.update(funcs)
    sys.modules['coot'] = None
elif style == '1.x-module':
    sys.modules['coot'] = types.SimpleNamespace(**funcs)
else:
    sys.modules['coot'] = types.SimpleNamespace(read_pdb=lambda p: 0)
code = 0
try:
    exec(compile(open(script).read(), 'coot.py', 'exec'), namespace)
except SystemExit as exc:
    code = exc.code
with open('calls.json', 'w') as fh:
    json.dump({'code': code, 'calls': calls}, fh)
)py";

// output: what the script printed (stdout and stderr together, or stdout alone with `errors`);
// errors: its stderr
core::Value runFakeCoot(const fs::path& dir, const std::string& style, const std::string& script, std::string* output = nullptr,
                        std::string* errors = nullptr) {
    const std::string driver = write(dir, "fake_coot.py", kFakeCoot);
    const std::string path = write(dir, "coot.py", script);
    const std::string log = pathText(dir / "coot.log");
    const std::string err = pathText(dir / "coot.err");
    const int rc = std::system(("cd " + shq(pathText(dir)) + " && python3 -I " + shq(driver) + " " + style + " " + shq(path) +
                                " > " + shq(log) + (errors != nullptr ? " 2> " + shq(err) : std::string(" 2>&1")))
                                   .c_str());
    (void)rc;  // the driver records the script's exit status
    if (output != nullptr) {
        *output = readFile(log);
    }
    if (errors != nullptr) {
        *errors = readFile(err);
    }
    return core::parseJson(readFile(dir / "calls.json"), "calls.json");
}

class CootStyles : public testing::TestWithParam<std::string> {};

TEST_P(CootStyles, test_coot_script_runs_with_a_fake_coot) {
    if (!haveProgram("python3")) {
        GTEST_SKIP() << "no python3";
    }
    const std::string style = GetParam();
    TempDir tmp;
    std::vector<std::string> names{"0G5"};
    for (int k = 0; k < 6; ++k) {
        names.push_back("0C");
    }
    names.push_back("0A3");
    const std::string model = lrnaModel(tmp.path(), names);
    std::string text = readFile(model);  // water and an ion are not refined
    text.insert(text.rfind("END"), "HETATM  999  O   HOH W   1       0.000   0.000   0.000  1.00  0.00           O\n"
                                   "HETATM 1000 MG    MG M   1       1.000   0.000   0.000  1.00  0.00          MG\n");
    writeFile(model, text);
    // the model does not exist when the plan is made, so the script finds the zones itself
    const std::string later = pathText(tmp.path() / "later.pdb");
    const std::string script = cootScript(tmp.path(), {{"zone_size", Value(4)}, {"overlap", Value(1)}, {"cycles", Value(2)},
                                                       {"weight_mode", Value("fixed")}, {"weight", Value(50.0)},
                                                       {"torsions", Value(true)}, {"coot_version", Value(style.substr(0, 3))}},
                                          later, "map.mrc", "d.cif");
    ASSERT_TRUE(contains(script, "ZONES = None"));
    fs::copy_file(model, later);
    const core::Value result = runFakeCoot(tmp.path(), style, script);
    ASSERT_NE(result.find("code"), nullptr);
    EXPECT_EQ(core::toJson(*result.find("code"), -1), "0");
    std::vector<std::string> calls;
    std::vector<std::string> zones;
    for (const Value& c : *result.find("calls")->get<core::Array>()) {
        const core::Array& call = *c.get<core::Array>();
        calls.push_back(call[0].stringOr());
        if (calls.back() == "refine_zone") {
            zones.push_back(core::toJson(Value(core::Array(call.begin() + 2, call.begin() + 5)), -1));
        }
    }
    ASSERT_GE(calls.size(), 2u);
    EXPECT_EQ(calls[0], "read_cif_dictionary");
    EXPECT_EQ(calls[1], "read_pdb");
    const std::string all = core::toJson(*result.find("calls"), -1);
    EXPECT_TRUE(contains(all, "[\"set_matrix\", 50.0]") || contains(all, "[\"set_matrix\",50.0]")) << all;
    const auto called = [&result](const std::string& call) {  // the call with exactly these arguments
        const Value wanted = core::parseJson(call, "call");
        const core::Array& made = *result.find("calls")->get<core::Array>();
        return std::find(made.begin(), made.end(), wanted) != made.end();
    };
    EXPECT_TRUE(called(R"(["set_refine_with_torsion_restraints", 1])")) << all;
    EXPECT_TRUE(called(R"(["write_pdb_file", 0, "apt1_01_refined_20261015-1432.pdb"])")) << all;
    EXPECT_EQ(result.find("calls")->get<core::Array>()->back(), core::parseJson(R"(["coot_real_exit", 0])", "call"));
    std::vector<std::string> want;
    for (int k = 0; k < 2; ++k) {
        for (const char* z : {"[\"A\", 1, 4]", "[\"A\", 4, 7]", "[\"A\", 5, 8]"}) {
            want.push_back(core::toJson(core::parseJson(z, "z"), -1));
        }
    }
    EXPECT_EQ(zones, want);
    const std::string accept = style == "0.9-globals" ? "accept_regularizement" : "accept_moving_atoms";
    EXPECT_EQ(std::count(calls.begin(), calls.end(), accept), 6);
    EXPECT_EQ(calls.back(), "coot_real_exit");
    EXPECT_TRUE(fs::exists(tmp.path() / "apt1_01_refined_20261015-1432.pdb"));
    // the zones MDBridge computes when the model exists are the script's own (Lua and Python agree)
    const std::string now = cootScript(tmp.path(), {{"zone_size", Value(4)}, {"overlap", Value(1)}}, model, "map.mrc");
    EXPECT_TRUE(contains(now, "ZONES = [\n    ('A', 1, 4),\n    ('A', 4, 7),\n    ('A', 5, 8),\n]")) << now.substr(0, 1200);
}

INSTANTIATE_TEST_SUITE_P(RefineMdatk, CootStyles, testing::Values("0.9-globals", "1.x-module"),
                         [](const testing::TestParamInfo<std::string>& info) {
                             return info.param == "0.9-globals" ? std::string("globals") : std::string("module");
                         });

TEST(RefineMdatk, test_coot_script_reports_missing_functions) {
    if (!haveProgram("python3")) {
        GTEST_SKIP() << "no python3";
    }
    TempDir tmp;
    const std::string script = cootScript(tmp.path(), {{"zone_size", Value(5)}, {"overlap", Value(1)}, {"cycles", Value(1)}},
                                          "m.pdb", "m.map");
    std::string out;
    std::string err;
    const core::Value result = runFakeCoot(tmp.path(), "missing", script, &out, &err);
    EXPECT_EQ(core::toJson(*result.find("code"), -1), "1");
    EXPECT_TRUE(contains(err, "Coot functions not found: handle_read_ccp4_map")) << err;  // on stderr
    EXPECT_TRUE(contains(out, "ERROR: Coot refinement failed")) << out;                  // on stdout
}

TEST(RefineMdatk, test_coot_zones_and_ranges) {
    TempDir tmp;
    // R.refinement_zones through models whose residues are the MDATK test's
    std::vector<Res> a;
    for (int n = 1; n <= 23; ++n) {
        a.push_back({"G", n, 'G', false});
    }
    const std::string model = write(tmp.path(), "zones.pdb",
                                    makePdb({{"A", a}, {"B", {{"C", 5, 'C', false}, {"C", 6, 'C', false}, {"C", 7, 'C', false}}}}));
    const auto zones = [&](const Table& settings) {
        const std::string py = cootScript(tmp.path(), settings, model, model);
        const std::size_t at = py.find("ZONES = ");
        return py.substr(at, py.find("\n]", at) + 2 - at);
    };
    EXPECT_EQ(zones({{"zone_size", Value(10)}, {"overlap", Value(3)}}),
              "ZONES = [\n    ('A', 1, 10),\n    ('A', 8, 17),\n    ('A', 14, 23),\n    ('B', 5, 7),\n]");
    EXPECT_EQ(zones({{"residues", Value("A:5-12, 20-22")}, {"zone_size", Value(4)}, {"overlap", Value(1)}}),
              "ZONES = [\n    ('A', 5, 8),\n    ('A', 8, 11),\n    ('A', 9, 12),\n    ('A', 20, 22),\n]");
    EXPECT_EQ(zones({{"residues", Value("B:1-100")}, {"zone_size", Value(1)}, {"overlap", Value(0)}}),
              "ZONES = [\n    ('B', 5, 5),\n    ('B', 6, 6),\n    ('B', 7, 7),\n]");
    std::vector<std::string> names{"0G5"};
    for (int k = 0; k < 10; ++k) {
        names.push_back("0C");
    }
    names.push_back("0A3");
    const std::string lmodel = lrnaModel(tmp.path(), names);
    wf::Plan plan = step("coot-rsr", {{"residues", Value("A : 3 - 8")}}, {{"model", Value(lmodel)}, {"map", Value(lmodel)}});
    EXPECT_TRUE(messages(plan, "error").empty()) << joined(messages(plan, "error"));
    EXPECT_TRUE(contains(generated(plan).at("apt1_01_coot-rsr_20261015-1432.py").content, "ZONES = [\n    ('A', 3, 8),\n]"));
    wf::Plan whole = step("coot-rsr", {{"residues", Value("A")}}, {{"model", Value(lmodel)}, {"map", Value(lmodel)}});
    EXPECT_TRUE(contains(generated(whole).at("apt1_01_coot-rsr_20261015-1432.py").content,
                         "    ('A', 1, 10),\n    ('A', 3, 12),\n]"));
}

TEST(RefineMdatk, test_coot_checks) {
    TempDir tmp;
    const std::string model = lrnaModel(tmp.path(), {"G", "C"}, false);
    const Table files{{"model", Value(model)}, {"map", Value(model)}};
    EXPECT_TRUE(anyContains(messages(step("coot-rsr", {{"zone_size", Value(5)}, {"overlap", Value(5)}}, files), "error"),
                            "overlap must be smaller"));
    EXPECT_TRUE(anyStartsWith(messages(step("coot-rsr", {{"residues", Value("A:1-x")}}, files), "error"),
                              "Residues: invalid residue range"));
    EXPECT_TRUE(anyContains(messages(step("coot-rsr", {{"residues", Value("B:1-5")}}, files), "error"),
                            "no residue of the model matches"));
    EXPECT_TRUE(anyContains(messages(step("coot-rsr", {{"residues", Value("1-5")}}, files), "info"),
                            "without a chain id apply to every chain"));
    EXPECT_TRUE(anyContains(messages(step("coot-rsr", {{"coot_exe", Value(" ")}}, files), "error"), "Coot executable"));
    const std::vector<std::string> errs = messages(step("coot-rsr"), "error");
    EXPECT_TRUE(anyStartsWith(errs, "Model (PDB)") && anyStartsWith(errs, "Density map"));
}

TEST(RefineMdatk, test_planner_input_files_to_phenix_and_coot) {
    TempDir tmp;
    const std::string model = lrnaModel(tmp.path(), {"0G5", "0C", "0A3"});
    const std::string map = pathText(tmp.path() / "emd_1234.map");
    core::WorkflowParams w = workflow();
    const auto add = [&](const std::string& tool, const Table& settings) {
        core::PlanNode n = wf::addNode(w, tool);
        for (core::PlanNode& m : w.nodes) {
            if (m.id == n.id) {
                m.settings = core::stepType(tool).normalise(settings, nullptr, [](const std::string&) {});
            }
        }
        return n;
    };
    const core::PlanNode pdb = add("input-file", {{"path", Value(model)}, {"kind", Value("pdb")}});
    const core::PlanNode emap = add("input-file", {{"path", Value(map)}, {"kind", Value("map")}});
    const core::PlanNode rsr = add("phenix-rsr", {{"resolution", Value(3.2)}});
    const core::PlanNode coot = add("coot-rsr", {});
    wf::connect(w, pdb.id, "file", rsr.id, "model", &registry());
    wf::connect(w, emap.id, "file", rsr.id, "map", &registry());
    wf::connect(w, rsr.id, "refined", coot.id, "model", &registry());
    wf::connect(w, emap.id, "file", coot.id, "map", &registry());
    const core::PlanNode dicts = add("restraint-dicts", {{"codes_mode", Value("variants")}});
    wf::connect(w, dicts.id, "dictionaries", rsr.id, "dictionaries", &registry());
    wf::Plan plan(w, planOptions(pathText(tmp.path() / "plan")));
    const std::vector<std::string>& order = plan.order();
    EXPECT_LT(std::find(order.begin(), order.end(), rsr.id), std::find(order.begin(), order.end(), coot.id));
    const wf::ResolvedStep& st = plan.at(rsr.id);
    EXPECT_EQ(st.ctx->inp("model"), model);
    EXPECT_EQ(st.ctx->inp("map"), map);
    EXPECT_TRUE(anyContains(messages(plan, "warning", rsr.id), "map file not found (yet)"));
    for (const std::string& m : messages(plan, "warning", rsr.id)) {
        EXPECT_FALSE(contains(m, "dictionar")) << m;
    }
    for (const std::string& p : st.ctx->inps("dictionaries")) {
        EXPECT_TRUE(p.rfind("../", 0) == 0 && p.substr(p.size() - 4) == ".cif") << p;
    }
    EXPECT_TRUE(messages(plan, "error", rsr.id).empty()) << joined(messages(plan, "error", rsr.id));
    const std::string number = (rsr.step < 10 ? "0" : "") + std::to_string(rsr.step);
    const std::string sh = generated(plan, rsr.id).at("apt1_" + number + "_phenix-rsr_20261015-1432.sh").content;
    EXPECT_TRUE(contains(sh, "    " + model + " \\\n    " + map + " \\\n"));
    for (const std::string& p : st.ctx->inps("dictionaries")) {
        EXPECT_TRUE(contains(sh, "    " + p + " \\\n"));
    }
    EXPECT_EQ(plan.at(coot.id).ctx->inp("model"), "../" + number + "_phenix-rsr/apt1_" + number + "_refined_20261015-1432.pdb");
    const wf::WriteReport report = plan.write(std::vector<std::string>{rsr.id, coot.id});
    const bool bash = haveProgram("bash");
    const bool python = haveProgram("python3");
    for (const std::string& path : report.written) {
        if (bash && path.size() > 3 && path.substr(path.size() - 3) == ".sh") {
            EXPECT_EQ(std::system(("bash -n " + shq(path) + " > /dev/null 2>&1").c_str()), 0) << path;
        }
        if (python && path.size() > 3 && path.substr(path.size() - 3) == ".py") {
            EXPECT_EQ(std::system(("python3 -I -m py_compile " + shq(path) + " > /dev/null 2>&1").c_str()), 0) << path;
        }
    }
}

TEST(RefineMdatk, test_describe_and_resources) {
    const wf::Generator* rsr = registry().find("phenix-rsr");
    const Table s = core::stepType("phenix-rsr").normalise({{"resolution", Value(3.5)}, {"phenix_version", Value("1.21")}},
                                                           nullptr, [](const std::string&) {});
    EXPECT_EQ(rsr->describe(s), "Phenix 1.21: 3.5 Å, 5 macro cycles");
    for (const std::string& r : rsr->resources(s)) {
        EXPECT_TRUE(r == "phenix" || r == "phenix_rsr") << r;
    }
    const wf::Generator* coot = registry().find("coot-rsr");
    const Table d = core::stepType("coot-rsr").defaults();
    EXPECT_EQ(coot->describe(d), "Coot 1.x: 10-residue zones × 2");
    for (const std::string& r : coot->resources(d)) {
        EXPECT_EQ(r, "coot");
    }
}

TEST(RefineMdatk, test_5prime_variant_with_a_phosphate_is_flagged) {
    TempDir tmp;
    const std::string model = lrnaModel(tmp.path(), {"0G5", "0C", "0A3"}, true, "model.pdb", true);
    const std::string warn = joined(messages(step("phenix-rsr", {{"resolution", Value(3.0)}},
                                                  {{"model", Value(model)}, {"map", Value(model)}}),
                                             "warning"));
    EXPECT_TRUE(contains(warn, "carry a phosphate: A:1 0G5") && contains(warn, "mdbridge pdb clean --scheme ccd")) << warn;
}

TEST(RefineMdatk, test_inline_comments_mmcif_numbering_and_coot_mmcif) {
    TempDir tmp;
    const std::string cif = write(tmp.path(), "model.cif", "data_x\n");
    EXPECT_TRUE(anyContains(messages(phenix({{"pairs_source", Value("secstruct")}, {"sequence", Value("GGC GCC")},
                                             {"dotbracket", Value("((( )))")}, {"numbering", Value("model")}},
                                            {{"model", Value(cif)}, {"map", Value(cif)}}),
                                     "error"),
                            "numbering from the model needs a PDB model"));
    EXPECT_TRUE(anyContains(messages(step("coot-rsr", {}, {{"model", Value(cif)}, {"map", Value(cif)}}), "error"),
                            "give a PDB file"));
    // extra_flags with inline comments reach the Phenix command line without them
    wf::Plan plan = phenix({{"extra", Value("a=1  # off for RNA\n# note\nb=2\nc=x#y")}});
    const std::string sh = generated(plan).at("apt1_01_phenix-rsr_20261015-1432.sh").content;
    EXPECT_TRUE(contains(sh, "    a=1 \\\n    b=2 \\\n    c=x#y \\\n")) << sh;
}

// RF-05 (MDATK 0.1.2): the L-DNA names MDBridge reads (NA-01) in the refinement checks
TEST(RefineDna, LdnaNamesAreCcdEntriesAndDnaNamesGetTheirOwnFix) {
    TempDir tmp;
    const std::string text = makePdb({{"A", {{"DA5", 1, 'A', false}}},
                                      {"B", {{"0DA", 1, 'A', true}, {"DC", 2, 'C', true}, {"0DC", 3, 'C', true}}}});
    std::string dna;  // 2'-deoxy: no O2' / HO2'
    for (std::size_t start = 0; start < text.size();) {
        const std::size_t end = text.find('\n', start);
        const std::string line = text.substr(start, end - start + 1);
        start = end + 1;
        if (!contains(line, " O2' ") && !contains(line, " HO2'")) {
            dna += line;
        }
    }
    const std::string model = write(tmp.path(), "dna.pdb", dna);
    for (const std::string tool : {"phenix-rsr", "coot-rsr"}) {
        SCOPED_TRACE(tool);
        const std::string program = tool == "phenix-rsr" ? "Phenix" : "Coot";
        wf::Plan plan = step(tool, tool == "phenix-rsr" ? Table{{"resolution", Value(3.0)}} : Table{},
                             {{"model", Value(model)}, {"map", Value(model)}});
        const std::string fix = "rename them to the CCD components DA, DC, DG, DT (L-DNA: 0DA, 0DC, 0DG, 0DT; no 5'/3' "
                                "variants) first: 'mdbridge pdb clean' renames RNA only";
        EXPECT_EQ(messages(plan, "warning"),
                  (std::vector<std::string>{program + " does not recognise the DNA residue names DA5 x1 (Amber-style "
                                                      "names); " + fix,
                                            "1 DNA residues have L sugars but D names and would be restrained as D-DNA: "
                                            "B:2 DC; " + fix}));
        EXPECT_TRUE(anyContains(messages(plan, "info"), "0DA, 0DC are Chemical Component Dictionary entries; " + program))
            << joined(messages(plan, "info"));
    }
}

// ================================================================================================
// test_dictionaries.py: the restraint-dicts step

const std::vector<std::string> kVariants{"0A5", "0A3", "0C5", "0C3", "0G5", "0G3", "0U5", "0U3"};
const std::string kDAdenosine = "C1=NC(=C2C(=N1)N(C=N2)[C@H]3[C@@H]([C@@H]([C@H](O3)CO)O)O)N";
const std::string kLAdenosine = "C1=NC(=C2C(=N1)N(C=N2)[C@@H]3[C@H]([C@H]([C@@H](O3)CO)O)O)N";

// _ctx: a restraint-dicts step 4 of project apt1, with a structure input when given
wf::Plan dicts(const fs::path& root, const Table& settings = {}, const std::string& pdb = {}, bool preview = false,
               const std::string& source = {}) {
    core::PlanNode node;
    node.id = "x";
    node.tool = "restraint-dicts";
    node.step = 4;
    node.settings = core::stepType("restraint-dicts").normalise(settings, nullptr, [](const std::string&) {});
    core::WorkflowParams w = workflow();
    wf::PlanOptions options = planOptions(pathText(root));
    options.preview = preview;
    if (!source.empty()) {
        // a model produced by an earlier step (not on disk yet)
        core::PlanNode src;
        src.id = "n3";
        src.tool = "phenix-rsr";
        src.step = 3;
        src.settings = core::stepType("phenix-rsr").defaults();
        w.nodes.push_back(src);
        w.nodes.push_back(node);
        w.edges.push_back(core::PlanEdge{"n3", "refined", "x", "structure"});
        return wf::Plan(w, options);
    }
    if (!pdb.empty()) {
        node.files = {{"structure", Value(pdb)}};
    }
    return wf::singleStepPlan(w, node, options);
}

std::string lModel(const fs::path& dir) {
    return write(dir, "model.pdb", makePdb({{"A", {{"G", 1, 'G', false}, {"A", 2, 'A', false}, {"C", 3, 'C', false}}},
                                            {"B", {{"LG", 1, 'G', true}, {"A", 2, 'A', true}, {"LU", 3, 'U', true}}}}));
}

std::vector<std::string> codesOf(const wf::Plan& plan) {
    const wf::PortValue* v = wf::findPort(plan.at("x").outputs, "dictionaries");
    if (v == nullptr) {
        return {};
    }
    for (const auto& [k, x] : v->data) {
        if (k == "codes") {
            return strings(x);
        }
    }
    return {};
}

TEST(DictionariesMdatk, test_step_codes_from_model_and_defaults) {
    const core::StepType& tool = core::stepType("restraint-dicts");
    EXPECT_EQ(tool.category, "Refinement");
    EXPECT_EQ(tool.outputs.at(0).kinds.front(), "cif");
    EXPECT_TRUE(tool.outputs.at(0).multiple);
    const Table s = tool.defaults();
    const auto setting = [&](const std::string& key) {
        for (const auto& [k, v] : s) {
            if (k == key) {
                return core::toJson(v, -1);
            }
        }
        return std::string();
    };
    EXPECT_EQ(setting("program"), "\"acedrg\"");
    EXPECT_EQ(setting("pubchem_fetch"), "false");
    EXPECT_EQ(setting("group"), "\"RNA\"");
    TempDir tmp;
    wf::Plan plain = dicts(tmp.path());
    EXPECT_EQ(codesOf(plain), kVariants);
    // chain B is L (mirrored, even residue 2 named 'A'); its 5' end keeps the phosphate, so it is the
    // CCD component 0G itself and only the 3' end needs a variant
    wf::Plan model = dicts(tmp.path(), {}, lModel(tmp.path()));
    EXPECT_EQ(codesOf(model), std::vector<std::string>{"0U3"});
    EXPECT_EQ(wf::findPort(model.at("x").outputs, "dictionaries")->paths,
              std::vector<std::string>{"04_dicts/apt1_04_0U3_20261015-1432.cif"});
    EXPECT_TRUE(messages(model, "error").empty()) << joined(messages(model, "error"));
    // a model without L chain ends
    const std::string d = write(tmp.path(), "d.pdb", makePdb({{"A", {{"G", 1, 'G', false}, {"C", 2, 'C', false}}}}));
    const std::vector<std::string> errors = messages(dicts(tmp.path(), {}, d), "error");
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(contains(errors[0], "no L-RNA chain ends"));
    // a model produced by an earlier step (not on disk yet): all eight
    EXPECT_EQ(codesOf(dicts(tmp.path(), {}, {}, false, "n3")), kVariants);
    EXPECT_EQ(codesOf(dicts(tmp.path(), {{"codes_mode", Value("list")}, {"codes", Value("0a5, 0G3")}}, lModel(tmp.path()))),
              (std::vector<std::string>{"0A5", "0G3"}));
    wf::Plan all = dicts(tmp.path(), {{"codes_mode", Value("all")}}, lModel(tmp.path()));
    EXPECT_EQ(wf::findPort(all.at("x").outputs, "dictionaries")->paths.size(), 12u);
    EXPECT_TRUE(anyContains(messages(all), "already ship"));
}

TEST(DictionariesMdatk, test_step_checks_custom_smiles_and_pubchem_options) {
    TempDir tmp;
    const auto issues = [&](const Table& settings) { return messages(dicts(tmp.path(), settings)); };
    const auto has = [&](const Table& settings, const std::string& level, const std::string& part) {
        return anyContains(messages(dicts(tmp.path(), settings), level), part);
    };
    EXPECT_TRUE(has({{"custom", Value("0A5 = " + kDAdenosine)}}, "error", "opposite configuration"));
    EXPECT_TRUE(messages(dicts(tmp.path(), {{"custom", Value("0A5 = " + kLAdenosine)}}), "error").empty());
    // RF-01: the table is MDBridge's
    EXPECT_TRUE(has({{"codes_mode", Value("list")}, {"codes", Value("0A5 XYZ")}, {"custom", Value("XYZ = CCO")}}, "warning",
                    "XYZ is not in MDBridge's table"));
    EXPECT_TRUE(has({{"codes_mode", Value("list")}, {"codes", Value("XYZ")}}, "error", "no SMILES for XYZ"));
    EXPECT_TRUE(has({{"custom", Value("0A5 OCC")}}, "error", "expected 'code = SMILES'"));
    EXPECT_TRUE(anyContains(issues({{"codes_mode", Value("list")}, {"codes", Value("ABCD")}, {"custom", Value("ABCD = CCO")}}),
                            "at most 3 characters"));
    EXPECT_TRUE(has({{"pubchem_fetch", Value(true)}, {"pubchem_ids", Value("0A5 = 12345")}}, "info", "downloaded from PubChem"));
    EXPECT_TRUE(anyContains(issues({{"pubchem_fetch", Value(true)}}), "PubChem is switched on"));
    EXPECT_TRUE(anyContains(issues({{"group", Value("non-polymer")}}), "non-polymer"));
    const wf::Generator* tool = registry().find("restraint-dicts");
    const auto normal = [](const Table& settings) {
        return core::stepType("restraint-dicts").normalise(settings, nullptr, [](const std::string&) {});
    };
    EXPECT_EQ(tool->resources(normal({{"pubchem_fetch", Value(true)}, {"pubchem_ids", Value("0A5 = 1")},
                                      {"program", Value("phenix.elbow")}})),
              (std::vector<std::string>{"phenix_elbow", "ccd", "pubchem"}));
    EXPECT_EQ(tool->resources(normal({})), (std::vector<std::string>{"acedrg", "ccd"}));
}

TEST(DictionariesMdatk, test_step_never_uses_the_network_unless_asked) {
    TempDir tmp;
    std::size_t before = 0;
    {
        const std::lock_guard<std::mutex> lock(pubchem().mutex);
        before = pubchem().calls.size();
    }
    wf::Plan plan = dicts(tmp.path(), {{"pubchem_ids", Value("0A5 = 6083")}});  // entries typed but the switch is off
    EXPECT_FALSE(generated(plan).empty());
    const std::lock_guard<std::mutex> lock(pubchem().mutex);
    EXPECT_EQ(pubchem().calls.size(), before);
}

TEST(DictionariesMdatk, test_step_pubchem_used_or_refused_when_writing) {
    {
        const std::lock_guard<std::mutex> lock(pubchem().mutex);
        pubchem().answers["101"] = kLAdenosine;
        pubchem().answers["102"] = kDAdenosine;
    }
    TempDir tmp;
    wf::Plan plan = dicts(tmp.path(), {{"pubchem_fetch", Value(true)}, {"pubchem_ids", Value("0A5 = 101\n0G5 = 102")},
                                       {"codes_mode", Value("list")}, {"codes", Value("0A5 0G5")}});
    auto files = generated(plan);
    EXPECT_EQ(files.at("apt1_04_0A5_20261015-1432.smi").content, kLAdenosine + "\n");
    const std::string sh = files.at("apt1_04_dicts_20261015-1432.sh").content;
    EXPECT_TRUE(contains(sh, "SMILES from the PubChem 101")) << sh;
    EXPECT_TRUE(contains(sh, "WARNING: PubChem 102 for 0G5 not used"));
    EXPECT_TRUE(contains(files.at("apt1_04_0G5_20261015-1432.smi").description, "(MDBridge table)"));  // RF-01
    // the refused answer leaves the table's SMILES in the file
    EXPECT_EQ(files.at("apt1_04_0G5_20261015-1432.smi").content, mdbridge::chem::getComponent("0G5").smiles + "\n");
    EXPECT_NE(mdbridge::chem::getComponent("0G5").smiles, kDAdenosine);
}

class DictPrograms : public testing::TestWithParam<std::string> {};

TEST_P(DictPrograms, test_step_script_contents) {
    const std::string program = GetParam();
    TempDir tmp;
    wf::Plan plan = dicts(tmp.path(), {{"program", Value(program)}, {"phenix_dir", Value("/opt/phenix-2.0")},
                                       {"ccp4_setup", Value("/opt/ccp4/setup.sh")}, {"codes_mode", Value("list")},
                                       {"codes", Value("0A3 XY1")}, {"custom", Value("XY1 = CCO")},
                                       {"program_args", Value("--extra")}});
    auto files = generated(plan);
    const wf::GeneratedFile& sh = files.at("apt1_04_dicts_20261015-1432.sh");
    EXPECT_EQ(sh.role, "run");
    // D3: no copy of MDATK's dictionaries.py; MDBridge's dict finish renames the atoms
    EXPECT_EQ(files.count("apt1_04_dictionaries_20261015-1432.py"), 0u);
    const std::string& text = sh.content;
    if (program == "acedrg") {
        EXPECT_TRUE(contains(text, "acedrg -i ../apt1_04_0A3_20261015-1432.smi -r 0A3 -o 0A3 --extra"));
        EXPECT_TRUE(contains(text, "source /opt/ccp4/setup.sh") && !contains(text, "phenix"));
    } else {
        EXPECT_TRUE(contains(text, "phenix.elbow ../apt1_04_0A3_20261015-1432.smi --id=0A3 --output=0A3 --extra"));
        EXPECT_TRUE(contains(text, "source /opt/phenix-2.0/phenix_env.sh"));
    }
    EXPECT_TRUE(contains(text, "MDBRIDGE=\"${MDBRIDGE:-mdbridge}\"\n"));
    EXPECT_TRUE(contains(text, "\"$MDBRIDGE\" dict finish work_0A3 --code 0A3 --group RNA -o apt1_04_0A3_20261015-1432.cif\n"));
    EXPECT_TRUE(contains(text, "dict finish work_XY1 --code XY1 --group RNA -o apt1_04_XY1_20261015-1432.cif --keep-names"));
    EXPECT_TRUE(contains(text, "leaving atom OP3"));
    if (haveProgram("bash")) {
        EXPECT_TRUE(bashSyntaxOk(tmp.path(), "s.sh", text));
    }
}

INSTANTIATE_TEST_SUITE_P(DictionariesMdatk, DictPrograms, testing::Values("acedrg", "phenix.elbow"),
                         [](const testing::TestParamInfo<std::string>& info) {
                             return info.param == "acedrg" ? std::string("acedrg") : std::string("elbow");
                         });

TEST(DictionariesMdatk, test_generated_step_runs_end_to_end_with_a_fake_acedrg) {
    if (!haveProgram("bash")) {
        GTEST_SKIP() << "no bash";
    }
    // Plan -> written files -> bash script with a stand-in 'acedrg' -> `mdbridge dict finish` -> renamed
    // dictionaries (the synthetic acedrg dictionaries of MDATK's tests, tests/data/chem/dict_cases.json)
    TempDir tmp;
    core::WorkflowParams w = workflow();
    wf::addNode(w, "restraint-dicts");
    for (core::PlanNode& n : w.nodes) {
        n.settings = core::stepType("restraint-dicts").normalise({{"codes_mode", Value("list")}, {"codes", Value("0A5 0C3 0G3 0U5")}},
                                                                 nullptr, [](const std::string&) {});
    }
    wf::Plan plan(w, planOptions(pathText(tmp.path() / "plan")));
    for (const auto& [nid, issue] : plan.allIssues()) {
        EXPECT_NE(issue.level, "error") << issue.message;
    }
    const wf::WriteReport report = plan.write();
    std::string script;
    for (const std::string& p : report.written) {
        const std::string tail = "_dicts_20261015-1432.sh";
        if (p.size() > tail.size() && p.compare(p.size() - tail.size(), tail.size(), tail) == 0) {
            script = p;
        }
    }
    ASSERT_FALSE(script.empty());
    const fs::path fake = tmp.path() / "bin";
    const fs::path store = tmp.path() / "store";
    fs::create_directories(fake);
    fs::create_directories(store);
    const core::Value cases = mdbridge::test::readJson(fs::path(MDBRIDGE_TEST_DATA) / "chem" / "dict_cases.json");
    std::map<std::string, std::string> expected;  // code -> MDBridge's finished dictionary
    for (const std::string code : {"0A5", "0C3", "0G3", "0U5"}) {
        for (const Value& c : *cases.find("finish")->get<core::Array>()) {
            if (c.find("label")->stringOr() == code + " acedrg") {
                writeFile(store / (code + ".cif"), c.find("input")->stringOr());
                expected[code] = c.find("text")->stringOr();
            }
        }
        ASSERT_EQ(expected.count(code), 1u) << code;
    }
    writeFile(fake / "acedrg",
              "#!/bin/bash\n"
              "while [ $# -gt 0 ]; do case $1 in -r) code=$2; shift;; -o) out=$2; shift;; "
              "-i) smi=$2; shift;; esac; shift; done\n"
              "[ -s \"$smi\" ] || exit 3\n"
              "mkdir -p \"${out}_TMP\" && cp " + shq(pathText(store)) + "/$code.cif \"${out}_TMP/x.cif\"\n"
              "cp " + shq(pathText(store)) + "/$code.cif \"$out.cif\" && echo END > \"$out.pdb\"\n");
    fs::permissions(fake / "acedrg", fs::perms::owner_all, fs::perm_options::add);
    const std::string log = pathText(tmp.path() / "run.log");
    const int rc = std::system(("PATH=" + shq(pathText(fake)) + ":\"$PATH\" MDBRIDGE=" + shq(MDBRIDGE_COMMANDS_CLI) +
                                " bash " + shq(script) + " > " + shq(log) + " 2>&1")
                                   .c_str());
    ASSERT_EQ(status(rc), 0) << readFile(log);
    const fs::path folder = fs::path(script).parent_path();
    for (const auto& [code, text] : expected) {
        const std::string got = readFile(folder / ("apt1_01_" + code + "_20261015-1432.cif"));
        const io::CifDocument out = io::parseCif(got);
        const io::CifDocument want = io::parseCif(text);
        const io::CifBlock* block = out.block("comp_" + code);
        ASSERT_NE(block, nullptr) << code;
        ASSERT_NE(block->get("_chem_comp_atom"), nullptr);
        std::vector<std::string> names = block->get("_chem_comp_atom")->column("atom_id");
        std::vector<std::string> ref = want.block("comp_" + code)->get("_chem_comp_atom")->column("atom_id");
        EXPECT_EQ(names, ref) << code;
        // the finished text is what `dict finish` makes of the dictionary, as the chem cases record it
        EXPECT_EQ(got, text) << code;
    }
}

TEST(DictionariesMdatk, test_global_section_lower_case_code_and_wizard_preview) {
    // the wizard preview never asks PubChem; writing asks once (cached for the program's run) and
    // warns about a neutral phosphate
    std::string neutral;
    {
        // 0A3's SMILES with its charged phosphate oxygen neutral, as PubChem lists acids
        const core::Value cases = mdbridge::test::readJson(fs::path(MDBRIDGE_TEST_DATA) / "chem" / "dict_cases.json");
        for (const Value& c : *cases.find("components")->get<core::Array>()) {
            if (c.find("code")->stringOr() == "0A3") {
                neutral = c.find("smiles")->stringOr();
            }
        }
        const std::size_t at = neutral.find("[O-]");
        ASSERT_NE(at, std::string::npos);
        neutral.replace(at, 4, "O");
    }
    {
        const std::lock_guard<std::mutex> lock(pubchem().mutex);
        pubchem().answers["6083"] = neutral;
    }
    const auto calls = [] {
        const std::lock_guard<std::mutex> lock(pubchem().mutex);
        return static_cast<long>(std::count(pubchem().calls.begin(), pubchem().calls.end(), "6083"));
    };
    TempDir tmp;
    const Table s{{"pubchem_fetch", Value(true)}, {"pubchem_ids", Value("0A3 = 6083")}, {"codes_mode", Value("list")},
                  {"codes", Value("0A3")}};
    wf::Plan preview = dicts(tmp.path(), s, {}, true);
    const std::string sh = generated(preview).at("apt1_04_dicts_20261015-1432.sh").content;
    EXPECT_EQ(calls(), 0);
    EXPECT_TRUE(contains(sh, "fetched when the files are written")) << sh;
    wf::Plan written = dicts(tmp.path(), s);
    auto files = generated(written);
    wf::Plan again = dicts(tmp.path(), s);
    generated(again);
    EXPECT_EQ(calls(), 1);  // cached for the session
    EXPECT_TRUE(contains(files.at("apt1_04_dicts_20261015-1432.sh").content, "WARNING: PubChem 6083 for 0A3"));
    EXPECT_TRUE(contains(files.at("apt1_04_dicts_20261015-1432.sh").content, "(use the MDBridge table for the "
                                                                             "phosphodiester form)"));  // RF-01
}

// ================================================================================================
// misc.py: note, input-file, mdatk (their cases run in test_plan_cases.cpp)

TEST(PlanningSteps, ExistingFileFollowsItsKindAndPath) {
    TempDir tmp;
    const std::string pdb = write(tmp.path(), "x.pdb", "END\n");
    wf::Plan plan = step("input-file", {{"path", Value(pdb)}, {"kind", Value("pdb")}});
    EXPECT_TRUE(messages(plan).empty()) << joined(messages(plan));
    EXPECT_EQ(output(plan, "file").paths, std::vector<std::string>{pdb});
    EXPECT_EQ(plan.at("x").outputPorts.at(0).label, "PDB structure");
    wf::Plan map = step("input-file", {{"path", Value(pathText(tmp.path() / "none.map"))}, {"kind", Value("map")}});
    EXPECT_EQ(messages(map, "warning"), std::vector<std::string>{"file not found (yet): " + pathText(tmp.path() / "none.map")});
    EXPECT_EQ(map.at("x").outputPorts.at(0).kinds, std::vector<std::string>{"map"});
    EXPECT_EQ(registry().find("input-file")->describe(core::stepType("input-file").normalise({{"path", Value(pdb)}}, nullptr,
                                                                                              [](const std::string&) {})),
              "x.pdb");
    // a directory is no file for a step to read (MDATK: os.path.exists)
    wf::Plan folder = step("input-file", {{"path", Value(pathText(tmp.path()))}});
    EXPECT_TRUE(anyContains(messages(folder, "warning"), "file not found (yet)"));
}

// ================================================================================================
// every script the cases of these step types write passes `bash -n`, every Python file py_compile
// (test_workflows.test_all_generated_scripts_pass_bash_syntax_check for these step types)

void replaceAll(std::string& text, const std::string& from, const std::string& to) {
    for (std::size_t pos = text.find(from); pos != std::string::npos; pos = text.find(from, pos + to.size())) {
        text.replace(pos, from.size(), to);
    }
}

Value derooted(const Value& v, const std::string& root) {
    if (const std::string* s = v.get<std::string>()) {
        std::string out = *s;
        replaceAll(out, "<ROOT>", root);
        return Value(out);
    }
    if (const Table* table = v.get<Table>()) {
        Table out;
        for (const auto& [k, x] : *table) {
            out.emplace_back(k, derooted(x, root));
        }
        return Value(std::move(out));
    }
    return v;
}

TEST(RefineCases, EveryGeneratedScriptPassesTheSyntaxChecks) {
    if (!haveProgram("bash")) {
        GTEST_SKIP() << "no bash";
    }
    const bool python = haveProgram("python3");
    std::size_t scripts = 0;
    for (const std::string group : {"restraint-dicts", "phenix-rsr", "coot-rsr", "note", "input-file", "mdatk"}) {
        const Value cases = mdbridge::test::readJson(fs::path(MDBRIDGE_TEST_DATA) / "workflow" / "cases" / (group + ".json"));
        for (const Value& c : *cases.find("cases")->get<core::Array>()) {
            SCOPED_TRACE(c.find("name")->stringOr());
            TempDir tmp;
            const fs::path root = tmp.path() / "plan";
            const std::string rootText = pathText(root);
            for (const auto& [dest, source] : *c.find("fixtures")->get<Table>()) {
                fs::create_directories((root / dest).parent_path());
                fs::copy_file(fs::path(MDBRIDGE_TEST_DATA) / source.stringOr(), root / dest);
            }
            const Value& w = *c.find("workflow");
            core::WorkflowParams params = workflow();
            params.project_name = w.find("project_name")->stringOr();
            params.stamp = w.find("stamp")->stringOr();
            for (const Value& n : *w.find("nodes")->get<core::Array>()) {
                core::PlanNode node;
                node.id = n.find("id")->stringOr();
                node.tool = n.find("tool")->stringOr();
                node.step = *n.find("step")->get<std::int64_t>();
                const Value settings = derooted(*n.find("settings"), rootText);
                node.settings = core::stepType(node.tool).normalise(*settings.get<Table>(), nullptr, [](const std::string&) {});
                node.files = *derooted(*n.find("files"), rootText).get<Table>();
                params.nodes.push_back(std::move(node));
            }
            wf::Plan plan(params, planOptions(rootText));
            for (const std::string& path : plan.write().written) {
                if (path.size() > 3 && path.compare(path.size() - 3, 3, ".sh") == 0) {
                    ++scripts;
                    EXPECT_EQ(std::system(("bash -n " + shq(path) + " > /dev/null 2>&1").c_str()), 0) << path;
                }
                if (python && path.size() > 3 && path.compare(path.size() - 3, 3, ".py") == 0) {
                    EXPECT_EQ(std::system(("python3 -I -m py_compile " + shq(path) + " > /dev/null 2>&1").c_str()), 0) << path;
                }
            }
        }
    }
    EXPECT_GT(scripts, 60u);
}

#endif  // _WIN32

}  // namespace
