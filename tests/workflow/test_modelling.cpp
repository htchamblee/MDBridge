// The modelling step types written in Lua (milestone 7 W2-C; src/workflow/lua/steps: farfar2.lua,
// simrna.lua, rnamake.lua, structure-builder.lua): the counterparts of MDATK v0.0.4.1's tests of
// these steps (tests/test_workflows.py: FARFAR2 files and flags, FARFAR2 models with a fake Rosetta,
// SimRNA files, RNAMake commands, every generated script passes bash -n; tests/test_builder.py: the
// planner-step tests), with MDBridge's fixes (docs/DIFFERENCES.md WG-07 ... WG-10, WG-18 ... WG-20,
// D6), and runs of the generated scripts with stand-in programs that show those fixes. The byte-exact
// comparison with MDATK of every case (under two Lua string-hash seeds) is test_plan_cases.cpp's.

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#ifndef _WIN32
#include <stdlib.h>  // setenv, unsetenv
#include <sys/wait.h>
#endif

#include "../core/test_support.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/plan.hpp"
#include "mdbridge/workflow/text.hpp"

namespace {

namespace fs = std::filesystem;
namespace wf = mdbridge::workflow;
namespace core = mdbridge::core;
using core::Array;
using core::Table;
using core::Value;
using mdbridge::test::readFile;
using mdbridge::test::TempDir;

// writes a file, making its folder first
void writeFile(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    mdbridge::test::writeFile(path, text);
}

const std::string kStamp = "20261015-1432";

// The bundled generators (loaded once).
const wf::Generators& generators() {
    static const wf::Generators registry = [] {
        wf::Generators r;
        wf::lua::registerBuiltInSteps(r);
        return r;
    }();
    return registry;
}

const wf::Generator& generator(std::string_view name) {
    const wf::Generator* g = generators().find(name);
    if (g == nullptr) {
        throw std::out_of_range("no bundled generator " + std::string(name));
    }
    return *g;
}

Table normalised(std::string_view tool, const Table& settings = {}) {
    return core::stepType(tool).normalise(settings, nullptr, [](const std::string&) {});
}

// (level, message) of the step type's check
std::vector<std::pair<std::string, std::string>> issues(std::string_view tool, const Table& settings,
                                                        const wf::StepContext& ctx) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const wf::Issue& i : generator(tool).check(normalised(tool, settings), ctx)) {
        out.emplace_back(i.level, i.message);
    }
    return out;
}

bool hasIssue(const std::vector<std::pair<std::string, std::string>>& list, std::string_view level,
              std::string_view part) {
    return std::any_of(list.begin(), list.end(), [&](const auto& i) {
        return i.first == level && i.second.find(part) != std::string::npos;
    });
}

bool hasLevel(const std::vector<std::pair<std::string, std::string>>& list, std::string_view level) {
    return std::any_of(list.begin(), list.end(), [&](const auto& i) { return i.first == level; });
}

bool contains(const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; }

std::vector<std::string> portNames(const std::vector<core::Port>& ports) {
    std::vector<std::string> out;
    for (const core::Port& p : ports) {
        out.push_back(p.name);
    }
    return out;
}

std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            if (start < text.size()) {
                out.push_back(text.substr(start));
            }
            break;
        }
        out.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return out;
}

wf::PlanOptions planOptions(const fs::path& root) {
    wf::PlanOptions o;
    o.root = core::pathToUtf8(root);
    o.generators = &generators();
    return o;
}

core::WorkflowParams workflow(std::string project = "apt1") {
    core::WorkflowParams w;
    w.project_name = std::move(project);
    w.stamp = kStamp;
    return w;
}

// add_node with settings: the node's id
std::string add(core::WorkflowParams& w, std::string_view tool, const Table& settings = {}, Table files = {}) {
    const core::PlanNode n = wf::addNode(w, tool, 40.0, 40.0, std::nullopt, {}, settings);
    w.nodes.back().files = std::move(files);
    return n.id;
}

// The step's generated files by name.
std::map<std::string, std::string> files(wf::Plan& plan, const std::string& id) {
    std::map<std::string, std::string> out;
    for (const wf::GeneratedFile& f : plan.files(id)) {
        out[f.name] = f.content;
    }
    return out;
}

std::vector<std::string> errors(const wf::Plan& plan) {
    std::vector<std::string> out;
    for (const auto& [nid, i] : plan.allIssues()) {
        if (i.level == wf::kError) {
            out.push_back(nid + ": " + i.message);
        }
    }
    return out;
}

#ifndef _WIN32

bool haveBash() { return std::system("bash -c true > /dev/null 2>&1") == 0; }

std::string quoted(const std::string& text) { return wf::text::shellQuote(text); }

struct ScriptRun {
    int status = -1;
    std::string out, err;
};

// bash <script> in its folder, with `bin` first on PATH and `env` assignments before it
ScriptRun runScript(const fs::path& script, const fs::path& bin, const std::string& env = {}) {
    const fs::path log = script.parent_path() / ".run";
    fs::create_directories(log);
    const std::string command = "cd " + quoted(script.parent_path().string()) + " && " + env + " PATH=" +
                                quoted(bin.string()) + ":\"$PATH\" bash " + quoted(script.string()) + " > " +
                                quoted((log / "out").string()) + " 2> " + quoted((log / "err").string());
    const int status = std::system(command.c_str());
    ScriptRun r;
    r.status = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    r.out = readFile(log / "out");
    r.err = readFile(log / "err");
    fs::remove_all(log);
    return r;
}

// bash -n of a script: "" when it passes, else bash's message
std::string bashSyntax(const fs::path& script) {
    const fs::path err = script.parent_path() / (script.filename().string() + ".syntax");
    const int status = std::system(("bash -n " + quoted(script.string()) + " 2> " + quoted(err.string())).c_str());
    std::string message = readFile(err);
    fs::remove(err);
    return status == 0 ? std::string() : (message.empty() ? "bash -n failed" : message);
}

// Stand-in programs: name -> bash body (after #!/bin/bash)
fs::path fakeTools(const fs::path& dir, const std::map<std::string, std::string>& scripts) {
    const fs::path bin = dir / "bin";
    fs::create_directories(bin);
    for (const auto& [name, body] : scripts) {
        writeFile(bin / name, "#!/bin/bash\n" + body + "\n");
        fs::permissions(bin / name, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                                        fs::perms::others_read | fs::perms::others_exec);
    }
    return bin;
}

#endif

// ---- every generated script passes bash -n ----------------------------------------------------------------

const std::vector<std::string> kGroups = {"farfar2", "farfar2-models", "rnamake", "simrna", "structure-builder"};

std::string deroot(std::string text, const std::string& root) {
    for (std::size_t pos = 0; (pos = text.find("<ROOT>", pos)) != std::string::npos; pos += root.size()) {
        text.replace(pos, 6, root);
    }
    return text;
}

Value derootValue(const Value& v, const std::string& root) {
    if (const std::string* s = v.get<std::string>()) {
        return Value(deroot(*s, root));
    }
    if (const Array* a = v.get<Array>()) {
        Array out;
        for (const Value& x : *a) {
            out.push_back(derootValue(x, root));
        }
        return Value(std::move(out));
    }
    if (const Table* t = v.get<Table>()) {
        Table out;
        for (const auto& [k, x] : *t) {
            out.emplace_back(k, derootValue(x, root));
        }
        return Value(std::move(out));
    }
    return v;
}

const Value& member(const Value& v, std::string_view key) {
    static const Value kNull;
    const Value* m = v.find(key);
    return m != nullptr ? *m : kNull;
}

TEST(ModellingScripts, EveryGeneratedScriptPassesBashSyntaxCheck) {
#ifdef _WIN32
    GTEST_SKIP() << "the scripts are bash for Linux";
#else
    if (!haveBash()) {
        GTEST_SKIP() << "no bash";
    }
    std::size_t checked = 0;
    for (const std::string& group : kGroups) {
        if (generators().find(group) == nullptr) {
            ADD_FAILURE() << "no bundled generator for " << group;
            continue;
        }
        const Value cases = mdbridge::test::readJson(fs::path(MDBRIDGE_TEST_DATA) / "workflow" / "cases" /
                                                     (group + ".json"));
        for (const Value& c : *member(cases, "cases").get<Array>()) {
            SCOPED_TRACE(mdbridge::test::text(c, "name"));
            TempDir tmp;
            const fs::path root = tmp.path() / "plan";
            fs::create_directories(root);
            const std::string r = core::pathToUtf8(root);
            if (const Table* fixtures = member(c, "fixtures").get<Table>()) {
                for (const auto& [dest, source] : *fixtures) {
                    fs::create_directories((root / dest).parent_path());
                    fs::copy_file(fs::path(MDBRIDGE_TEST_DATA) / source.stringOr(), root / dest);
                }
            }
            const Value& w = member(c, "workflow");
            core::WorkflowParams params = workflow(mdbridge::test::text(w, "project_name"));
            for (const Value& n : *member(w, "nodes").get<Array>()) {
                core::PlanNode node;
                node.id = mdbridge::test::text(n, "id");
                node.tool = mdbridge::test::text(n, "tool");
                node.step = *member(n, "step").get<std::int64_t>();
                node.settings = *derootValue(member(n, "settings"), r).get<Table>();
                node.files = *derootValue(member(n, "files"), r).get<Table>();
                params.nodes.push_back(std::move(node));
            }
            wf::Plan plan(params, planOptions(root));
            // the steps with errors too: their scripts are what the wizard previews
            for (const std::string& id : plan.order()) {
                const wf::ResolvedStep& step = plan.at(id);
                if (!step.ctx) {
                    continue;
                }
                std::vector<wf::GeneratedFile> generated;
                try {
                    generated = step.generator->generate(step.settings, *step.ctx);
                } catch (const std::exception&) {
                    continue;  // e.g. a fit without a resolution: no script to preview
                }
                for (const wf::GeneratedFile& f : generated) {
                    if (!f.isScript()) {
                        continue;
                    }
                    const fs::path p = tmp.path() / f.name;
                    writeFile(p, f.content);
                    EXPECT_EQ(bashSyntax(p), "") << f.name;
                    ++checked;
                }
            }
        }
    }
    EXPECT_GE(checked, 70u);
#endif
}

// ---- FARFAR2 --------------------------------------------------------------------------------------------

// test_farfar2_files_and_flags
TEST(Farfar2, FilesAndFlags) {
    TempDir tmp;
    core::WorkflowParams w = workflow();
    const std::string id = add(w, "farfar2",
                               Table{{"sequence", "A: GGGCAC\nB: GUGCCC"}, {"dotbracket", "(((((( ))))))"},
                                     {"input_res_mode", "stems"}},
                               Table{{"structure", "/data/helices.pdb"}, {"map", "/data/map.mrc"}});
    wf::Plan plan(w, planOptions(tmp.path()));
    EXPECT_EQ(errors(plan), std::vector<std::string>{});
    const auto f = files(plan, id);
    EXPECT_EQ(f.at("apt1_01_farfar2_20261015-1432.fasta"), ">apt1 A:1-6\ngggcac\n>apt1 B:7-12\ngugccc\n");
    const std::vector<std::string> flags = lines(f.at("apt1_01_farfar2_20261015-1432.flags"));
    for (const char* flag :
         {"-fasta ../../apt1_01_farfar2_20261015-1432.fasta", "-cycles 50000", "-fixed_stems",
          "-rna:denovo:bps_moves false", "-autofilter false", "-filter_chain_closure_distance 15.0",
          "-s /data/helices.pdb", "-input_res A:1-6 B:7-12", "-edensity:mapfile /data/map.mrc", "-edensity:mapreso 4.3",
          "-set_weights elec_dens_fast 20.0 coordinate_constraint 1 linear_chainbreak 10.0", "-run:constant_seed"}) {
        EXPECT_NE(std::find(flags.begin(), flags.end(), flag), flags.end()) << flag;
    }
    const std::string& sh = f.at("apt1_01_farfar2_20261015-1432.sh");
    EXPECT_TRUE(contains(sh, "-out:file:silent ../../apt1_01_farfar2-r${N}_20261015-1432.out -run:jran $((3000 + I))"));
    EXPECT_TRUE(contains(sh, "seq 1 12 | xargs -P 6"));
    EXPECT_FALSE(contains(sh, "set -eo pipefail"));
    const wf::ResolvedStep& st = plan.at(id);
    ASSERT_NE(wf::findPort(st.outputs, "silent"), nullptr);
    EXPECT_EQ(wf::findPort(st.outputs, "silent")->paths.size(), 12u);
    const Value data(wf::findPort(st.outputs, "secstruct")->data);
    const Value* model = data.find("rna_model");
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(core::toJson(member(*model, "pairs").get<Array>()->front(), -1), "[1, 12]");

    wf::StepContext ctx("apt1", 1, kStamp, "farfar2");
    EXPECT_TRUE(hasIssue(issues("farfar2", Table{{"sequence", "GGGAAA"}, {"dotbracket", "((()))"}}, ctx), wf::kError,
                         "not complementary"));
    EXPECT_TRUE(hasIssue(issues("farfar2", Table{{"sequence", "GGGCCC"}, {"dotbracket", "((()))"}, {"input_res", "A:1-3"}},
                                ctx),
                         wf::kWarning, "-input_res is set but no fixed-helix PDB"));
}

// MO-01: existing FASTA / secstruct files are read relative to the step folder, where the runs read them
TEST(Farfar2, ExistingFilesAreReadFromTheStepFolder) {
    TempDir tmp;
    core::WorkflowParams w = workflow();
    const std::string id = add(w, "farfar2", Table{{"make_inputs", false}, {"fasta_file", "../inputs/x.fasta"},
                                                   {"secstruct_file", "../inputs/x.secstruct"},
                                                   {"input_res_mode", "stems"}});
    writeFile(tmp.path() / "inputs" / "x.fasta", ">x A:1-6\ngggcac\n");
    writeFile(tmp.path() / "inputs" / "x.secstruct", "((()))\n");
    wf::Plan plan(w, planOptions(tmp.path()));
    const wf::ResolvedStep& st = plan.at(id);
    // the model of the files: 'All helix residues' has its pairs (no "needs a secondary structure")
    for (const wf::Issue& i : st.issues) {
        EXPECT_NE(i.message, "'All helix residues' needs a secondary structure");
    }
    const Value data(wf::findPort(st.outputs, "silent")->data);
    const Value* model = data.find("rna_model");
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(core::toJson(member(*model, "dotbracket"), -1), "\"((()))\"");
    const std::string flags = files(plan, id).at("apt1_01_farfar2_20261015-1432.flags");
    EXPECT_TRUE(contains(flags, "-fasta ../../../inputs/x.fasta\n-secstruct_file ../../../inputs/x.secstruct\n"));
}

#ifndef _WIN32

const std::string kSilent =
    "SEQUENCE: gggcac\n"
    "SCORE:     score    rna_vdw   description\n"
    "REMARK BINARY SILENTFILE\n"
    "SCORE:   -10.5    1.0   S_000001\n"
    "SCORE:   -30.0    1.0   S_000002\n"
    "SCORE:   -20.0    1.0   S_000003\n";

const std::map<std::string, std::string> kFakeRosetta = {
    {"rna_cluster", R"(out=""; for ((i=1;i<=$#;i++)); do [ "${!i}" = -out:file:silent ] && j=$((i+1)) && out="${!j}"; done; printf "SCORE: score description\nSCORE: -30 S_0\nSCORE: -20 S_1\n" > "$out")"},
    {"extract_pdbs", R"(for ((i=1;i<=$#;i++)); do [ "${!i}" = -in:file:tags ] && j=$((i+1)) && echo "ATOM" > "${!j}.pdb"; done; exit 1)"},
    {"x3dna-dssr", R"(for a in "$@"; do case "$a" in -o=*) echo dssr > "${a#-o=}";; esac; done)"}};

// test_farfar2_models_script_runs_with_fake_rosetta; WG-09: the models of an earlier run go first
TEST(Farfar2Models, ScriptRunsWithFakeRosetta) {
    if (!haveBash()) {
        GTEST_SKIP() << "no bash";
    }
    for (const bool clustering : {true, false}) {
        SCOPED_TRACE(clustering ? "clustering" : "by score");
        TempDir tmp;
        core::WorkflowParams w = workflow();
        const std::string fold = add(w, "farfar2", Table{{"sequence", "GGGCAC"}, {"runs", 2}});
        const std::string models = add(w, "farfar2-models", Table{{"cluster", clustering}, {"n_models", 2}});
        wf::connect(w, fold, "silent", models, "silent", &generators());
        wf::Plan plan(w, planOptions(tmp.path()));
        for (const wf::Issue& i : plan.at(models).issues) {
            EXPECT_NE(i.level, wf::kError) << i.message;
        }
        plan.write(std::vector<std::string>{models});
        for (int k : {1, 2}) {
            writeFile(tmp.path() / "01_farfar2" / ("apt1_01_farfar2-r0" + std::to_string(k) + "_" + kStamp + ".out"),
                      kSilent);
        }
        const fs::path folder = tmp.path() / "02_farfar2-models";
        // an earlier run's third model and its list
        writeFile(folder / ("apt1_02_model-03_" + kStamp + ".pdb"), "old\n");
        writeFile(folder / ("apt1_02_models_" + kStamp + ".txt"), "03 -1 old file\n");
        const fs::path bin = fakeTools(tmp.path(), kFakeRosetta);
        const ScriptRun run = runScript(folder / ("apt1_02_farfar2-models_" + kStamp + ".sh"), bin);
        EXPECT_EQ(run.status, 0) << run.err;
        EXPECT_TRUE(fs::exists(folder / ("apt1_02_model-01_" + kStamp + ".pdb")));
        EXPECT_TRUE(fs::exists(folder / ("apt1_02_model-02_" + kStamp + ".dssr")));
        EXPECT_FALSE(fs::exists(folder / ("apt1_02_model-03_" + kStamp + ".pdb")));
        const std::vector<std::string> ranking = lines(readFile(folder / ("apt1_02_models_" + kStamp + ".txt")));
        ASSERT_EQ(ranking.size(), 2u);
        EXPECT_EQ(ranking[0].substr(0, ranking[0].find(' ', ranking[0].find(' ', 3) + 1)),
                  clustering ? "01 -30 S_0" : "01 -30.0 S_000002");
    }
}

// WG-19: every extracted model is annotated, models 100 on too
TEST(Farfar2Models, DssrAnnotatesModelsFrom100On) {
    if (!haveBash()) {
        GTEST_SKIP() << "no bash";
    }
    TempDir tmp;
    core::WorkflowParams w = workflow();
    const fs::path silent = tmp.path() / "inputs" / "all.out";
    std::string text = "SCORE: score description\n";
    for (int k = 1; k <= 101; ++k) {
        text += "SCORE: -" + std::to_string(k) + " S_" + std::to_string(k) + "\n";
    }
    writeFile(silent, text);
    const std::string models = add(w, "farfar2-models", Table{{"cluster", false}, {"n_models", 101}},
                                   Table{{"silent", core::pathToUtf8(silent)}});
    wf::Plan plan(w, planOptions(tmp.path() / "plan"));
    plan.write();
    std::map<std::string, std::string> fake = kFakeRosetta;
    fake["extract_pdbs"] = R"(for ((i=1;i<=$#;i++)); do [ "${!i}" = -in:file:tags ] && j=$((i+1)) && echo "ATOM" > "${!j}.pdb"; done)";
    const fs::path folder = tmp.path() / "plan" / "01_farfar2-models";
    const ScriptRun run = runScript(folder / ("apt1_01_farfar2-models_" + kStamp + ".sh"), fakeTools(tmp.path(), fake));
    EXPECT_EQ(run.status, 0) << run.err;
    for (const char* n : {"01", "99", "100", "101"}) {
        EXPECT_TRUE(fs::exists(folder / ("apt1_01_model-" + std::string(n) + "_" + kStamp + ".dssr"))) << n;
    }
}

// WG-07: the run script fails when every rna_denovo run failed and warns when some did
TEST(Farfar2, RunScriptReportsFailedRuns) {
    if (!haveBash()) {
        GTEST_SKIP() << "no bash";
    }
    // a stand-in rna_denovo: writes its silent file for even seeds, fails for odd ones (or always)
    const std::string fake = R"(out=""; seed=0; for ((i=1;i<=$#;i++)); do j=$((i+1)); [ "${!i}" = -out:file:silent ] && out="${!j}"; [ "${!i}" = -run:jran ] && seed="${!j}"; done; [ -n "$ALWAYS_FAIL" ] && exit 1; [ $((seed % 2)) -eq 0 ] || exit 1; echo "SCORE: -1 S_1" > "$out")";
    for (const bool always : {true, false}) {
        SCOPED_TRACE(always ? "every run fails" : "one of two fails");
        TempDir tmp;
        core::WorkflowParams w = workflow();
        add(w, "farfar2", Table{{"sequence", "GGGCAC"}, {"runs", 2}, {"nice", false}, {"fixed_stems", false}});
        wf::Plan plan(w, planOptions(tmp.path()));
        EXPECT_EQ(errors(plan), std::vector<std::string>{});
        plan.write();
        const fs::path bin = fakeTools(tmp.path(), {{"rna_denovo", fake}});
        const ScriptRun run = runScript(tmp.path() / "01_farfar2" / ("apt1_01_farfar2_" + kStamp + ".sh"), bin,
                                  always ? "ALWAYS_FAIL=1" : "");
        if (always) {
            EXPECT_EQ(run.status, 1);
            EXPECT_TRUE(contains(run.err, "ERROR: every rna_denovo run failed (see above)")) << run.err;
        } else {
            EXPECT_EQ(run.status, 0) << run.err;
            EXPECT_TRUE(contains(run.err, "WARNING: 1 of 2 rna_denovo runs failed (see above): their models are missing"))
                << run.err;
            EXPECT_TRUE(fs::exists(tmp.path() / "01_farfar2" / ("apt1_01_farfar2-r02_" + kStamp + ".out")));
        }
    }
}

#endif

// ---- RNAMake ---------------------------------------------------------------------------------------------

// test_rnamake_commands
TEST(Rnamake, Commands) {
    TempDir tmp;
    const Table base{{"start_bp", "A222-A251"}, {"end_bp", "A149-A154"}, {"search_type", "mc"}, {"thermo_fluc", true}};
    {
        core::WorkflowParams w = workflow();
        const std::string id = add(w, "rnamake", base, Table{{"structure", "/data/scaffold.pdb"}});
        wf::Plan plan(w, planOptions(tmp.path()));
        EXPECT_EQ(errors(plan), std::vector<std::string>{});
        const std::string sh = files(plan, id).at("apt1_01_rnamake_20261015-1432.sh");
        for (const char* flag : {"design_rna_scaffold", "--pdb /data/scaffold.pdb", "--start_bp A222-A251", "--designs 10",
                                 "--search_type mc", "--thermo_fluc --thermo_fluc_steps 1000000", "--dump_pdbs"}) {
            EXPECT_TRUE(contains(sh, flag)) << flag;
        }
    }
    {
        Table legacy = base;
        legacy.emplace_back("app", "design_rna");
        legacy.emplace_back("skip_seq_opt", true);
        core::WorkflowParams w = workflow();
        const std::string id = add(w, "rnamake", legacy, Table{{"structure", "/data/s.pdb"}});
        wf::Plan plan(w, planOptions(tmp.path()));
        const std::string sh = files(plan, id).at("apt1_01_rnamake_20261015-1432.sh");
        EXPECT_TRUE(contains(sh, "design_rna \\\n  -pdb /data/s.pdb"));
        EXPECT_TRUE(contains(sh, "-mc") && contains(sh, "-only_ideal") && contains(sh, "-pdbs"));
        bool ignores = false;
        for (const wf::Issue& i : plan.at(id).issues) {
            ignores = ignores || (i.level == wf::kWarning && contains(i.message, "ignores: thermo_fluc"));
        }
        EXPECT_TRUE(ignores);
    }
    wf::StepContext ctx("apt1", 1, kStamp, "rnamake");
    std::size_t count = 0;
    for (const auto& i : issues("rnamake", Table{{"start_bp", "A1"}, {"end_bp", "A1"}}, ctx)) {
        count += i.first == wf::kError ? 1 : 0;
    }
    EXPECT_GE(count, 2u);
}

#ifndef _WIN32

// WG-09: the design PDBs of an earlier run go first; WG-01: a scaffold path with spaces
TEST(Rnamake, ScriptRemovesEarlierDesigns) {
    if (!haveBash()) {
        GTEST_SKIP() << "no bash";
    }
    TempDir tmp;
    const fs::path scaffold = tmp.path() / "my inputs" / "scaffold.pdb";
    writeFile(scaffold, "ATOM\n");
    core::WorkflowParams w = workflow();
    add(w, "rnamake", Table{{"start_bp", "A1-A12"}, {"end_bp", "A6-A7"}, {"designs", 2}, {"rnamake_dir", "/opt/rnamake"}},
        Table{{"structure", core::pathToUtf8(scaffold)}});
    wf::Plan plan(w, planOptions(tmp.path() / "plan"));
    plan.write();
    const fs::path folder = tmp.path() / "plan" / "01_rnamake";
    writeFile(folder / ("apt1_01_design-07_" + kStamp + ".pdb"), "old\n");
    writeFile(folder / "design.5.pdb", "old\n");
    const fs::path bin = fakeTools(tmp.path(), {{"design_rna_scaffold",
        R"(pdb=""; for ((i=1;i<=$#;i++)); do j=$((i+1)); [ "${!i}" = --pdb ] && pdb="${!j}"; [ "${!i}" = --score_file ] && echo 1 > "${!j}"; done; [ -s "$pdb" ] || exit 3; echo A > design.0.pdb; echo B > design.1.pdb)"}});
    const ScriptRun run = runScript(folder / ("apt1_01_rnamake_" + kStamp + ".sh"), bin);
    EXPECT_EQ(run.status, 0) << run.err;
    EXPECT_EQ(readFile(folder / ("apt1_01_design-01_" + kStamp + ".pdb")), "A\n");
    EXPECT_EQ(readFile(folder / ("apt1_01_design-02_" + kStamp + ".pdb")), "B\n");
    EXPECT_FALSE(fs::exists(folder / ("apt1_01_design-07_" + kStamp + ".pdb")));
    EXPECT_FALSE(fs::exists(folder / ("apt1_01_design-06_" + kStamp + ".pdb")));
}

#endif

// ---- the structure builder -------------------------------------------------------------------------------

// test_builder.py test_planner_step_checks_and_script (D6: the scripts run "$MDBRIDGE")
TEST(StructureBuilder, PlannerStepChecksAndScript) {
    EXPECT_EQ(core::stepType("structure-builder").category, "Structure building");
    wf::StepContext ctx("p", 1, "s", "build");
    auto check = [&](const Table& s) { return issues("structure-builder", s, ctx); };
    const auto none = check({});
    EXPECT_NE(std::find(none.begin(), none.end(), std::pair<std::string, std::string>{"error", "enter the sequence"}),
              none.end());
    EXPECT_TRUE(hasIssue(check(Table{{"sequence", "GGXU"}}), wf::kError, "invalid letter"));
    EXPECT_TRUE(hasIssue(check(Table{{"sequence", "GGCU"}, {"partner_mode", "explicit"}, {"partner", "AGC"}}), wf::kError,
                         "same length"));
    EXPECT_TRUE(hasIssue(check(Table{{"sequence", "GGCU"}, {"partner_mode", "explicit"}}), wf::kError, "partner sequence"));
    const auto fit = check(Table{{"mode", "fit"}});
    EXPECT_NE(std::find(fit.begin(), fit.end(), std::pair<std::string, std::string>{"error", "enter the map resolution"}),
              fit.end());
    EXPECT_TRUE(hasIssue(check(Table{{"mode", "mutate"}, {"mutations", "A5"}}), wf::kError, "cannot read mutation"));
    EXPECT_FALSE(hasLevel(check(Table{{"sequence", "GGCAU"}, {"chirality", "L"}}), wf::kError));
    const wf::Generator& g = generator("structure-builder");
    EXPECT_EQ(portNames(g.inputPorts(normalised("structure-builder", Table{{"mode", "fit"}}))),
              (std::vector<std::string>{"pdb", "map"}));
    EXPECT_TRUE(g.inputPorts(normalised("structure-builder")).empty());

    // a plan: helix -> mutate -> fit (the map an existing file), the scripts pass bash -n
    TempDir tmp;
    const fs::path map = tmp.path() / "x.mrc";
    writeFile(map, "map");
    core::WorkflowParams w = workflow("bld");
    w.stamp = "20261018-1200";
    const std::string helix =
        add(w, "structure-builder", Table{{"sequence", "GGCAUCG"}, {"chirality", "L"}, {"scheme", "amber"}});
    const std::string mut = add(w, "structure-builder", Table{{"mode", "mutate"}, {"mutations", "A:2C, B:3G"}});
    wf::connect(w, helix, "pdb", mut, "pdb", &generators());
    const std::string fitted = add(w, "structure-builder", Table{{"mode", "fit"}, {"resolution", 4.0}, {"search", "local"}},
                                   Table{{"map", core::pathToUtf8(map)}});
    wf::connect(w, mut, "pdb", fitted, "pdb", &generators());
    wf::Plan plan(w, planOptions(tmp.path() / "plan"));
    EXPECT_EQ(errors(plan), std::vector<std::string>{});
    const wf::WriteReport report = plan.write();
    std::vector<std::string> scripts;
    for (const std::string& p : report.written) {
        const std::string name = fs::path(p).filename().string();
        if (name.size() > 3 && name.compare(name.size() - 3, 3, ".sh") == 0 && contains(name, "_build_")) {
            scripts.push_back(p);
        }
    }
    std::sort(scripts.begin(), scripts.end());
    ASSERT_EQ(scripts.size(), 3u);
    std::vector<std::string> texts;
    for (const std::string& p : scripts) {
        texts.push_back(readFile(fs::path(p)));
    }
    EXPECT_TRUE(contains(texts[0], "\"$MDBRIDGE\" build helix --seq GGCAUCG --partner auto --chirality L"));
    EXPECT_TRUE(contains(texts[0], "--scheme amber"));
    EXPECT_TRUE(contains(texts[0], "MDBridge must be on PATH"));
    EXPECT_TRUE(contains(texts[0], "MDBRIDGE=\"${MDBRIDGE:-mdbridge}\""));
    EXPECT_TRUE(contains(texts[1], "build mutate ../"));
    EXPECT_TRUE(contains(texts[1], "'A:2C, B:3G'"));
    EXPECT_TRUE(contains(texts[2], "build fit ../"));
    EXPECT_TRUE(contains(texts[2], "--resolution 4 --search local"));
#ifndef _WIN32
    if (haveBash()) {
        for (const std::string& p : scripts) {
            EXPECT_EQ(bashSyntax(fs::path(p)), "") << p;
        }
    }
#endif
}

// the planner part of test_builder.py test_pairing_cli_and_planner_step
TEST(StructureBuilder, PairingsAndTriplexesInThePlannerStep) {
    wf::StepContext ctx("p", 1, "s", "build");
    const wf::Generator& g = generator("structure-builder");
    auto check = [&](const Table& s) { return issues("structure-builder", s, ctx); };
    auto script = [&](const Table& s) {
        const std::vector<wf::GeneratedFile> f = g.generate(normalised("structure-builder", s), ctx);
        return f.empty() ? std::string() : f.front().content;
    };

    const Table hoogsteen{{"sequence", "AAGAG"}, {"pairing", "hoogsteen"}};
    const auto hi = check(hoogsteen);
    EXPECT_NE(std::find(hi.begin(), hi.end(),
                        std::pair<std::string, std::string>{"info", "no secondary-structure output: the helix restraints "
                                                                    "(dot-bracket) assume antiparallel Watson-Crick pairs"}),
              hi.end());
    const Table s = normalised("structure-builder", hoogsteen);
    EXPECT_EQ(portNames(g.outputPorts(s)), std::vector<std::string>{"pdb"});
    EXPECT_EQ(wf::findPort(g.outputValues(s, ctx), "secstruct"), nullptr);
    EXPECT_EQ(g.generate(s, ctx).size(), 1u);  // no secondary-structure file
    EXPECT_TRUE(contains(script(hoogsteen), "--pairing hoogsteen"));
    EXPECT_TRUE(contains(g.describe(s), "(hoogsteen)"));
    const Table hh{{"sequence", "AAGAG"}, {"pairing", "hh"}};
    // CH-19 (milestone 6, owner decision D19): hh is the poly(rA) duplex of 4JRD; other bases are refused
    // (MDATK 0.0.4.1 built them with a "mismatched" warning)
    EXPECT_TRUE(hasIssue(check(hh), wf::kError, "pairing hh: the parallel duplex of PDB 4JRD has A·A pairs only"));
    EXPECT_FALSE(hasLevel(check(Table{{"sequence", "AAAAA"}, {"pairing", "hh"}}), wf::kError));

    const Table triplex{{"sequence", "AAGAG"}, {"triplex", "hoogsteen"}, {"start1", -3}};
    const std::string cmd = script(triplex);
    EXPECT_TRUE(contains(cmd, "--triplex hoogsteen --third-strand auto"));
    EXPECT_TRUE(contains(cmd, "--start=-3,1,1"));
    const Table t = normalised("structure-builder", triplex);
    const std::vector<wf::GeneratedFile> tf = g.generate(t, ctx);
    ASSERT_EQ(tf.size(), 2u);
    EXPECT_EQ(lines(tf[1].content).at(0), "((((( ))))) .....");
    EXPECT_EQ(portNames(g.outputPorts(t)), (std::vector<std::string>{"pdb", "secstruct"}));
    const auto third = check(Table{{"sequence", "AAGAG"}, {"triplex", "hoogsteen"}, {"third_mode", "explicit"}});
    EXPECT_NE(std::find(third.begin(), third.end(),
                        std::pair<std::string, std::string>{"error",
                                                            "type the third-strand sequence (or choose the motif bases)"}),
              third.end());
    EXPECT_TRUE(hasIssue(check(Table{{"sequence", "AAGAG"}, {"triplex", "hoogsteen"}, {"third_mode", "explicit"},
                                     {"third", "UUCUA"}}),
                         wf::kWarning, "third-strand mismatches"));
    EXPECT_TRUE(hasIssue(check(Table{{"sequence", "AAGAG"}, {"triplex", "hoogsteen"}, {"chains", "A,B,B"}}), wf::kError,
                         "three different chain ids"));
    // pairing / triplex options are ignored for a single strand
    const std::string single =
        script(Table{{"sequence", "AAGAG"}, {"partner_mode", "none"}, {"pairing", "hh"}, {"triplex", "hoogsteen"}});
    EXPECT_FALSE(contains(single, "--pairing"));
    EXPECT_FALSE(contains(single, "--triplex"));
}

// D6 / WG-18: a plan written by an AppImage runs that AppImage (any path), MDBRIDGE overrides it, and the
// summary says so; a Python setting other than python3 keeps MDATK's "<python> -m mdatk"
TEST(StructureBuilder, ScriptsRunTheAppImageThatWroteThem) {
    TempDir tmp;
    const fs::path apps = tmp.path() / "my apps" / "it's $HOME";
    const fs::path appimage = apps / "MDBridge}`x`.AppImage";
    core::WorkflowParams w = workflow();
    const std::string id = add(w, "structure-builder", Table{{"sequence", "GGCAUC"}});
    const std::string py = add(w, "structure-builder", Table{{"sequence", "GGCAUC"}, {"python", "python3.12"}});
    w.nodes.back().step = 2;
    wf::PlanOptions o = planOptions(tmp.path() / "plan");
    o.mdbridge = core::pathToUtf8(appimage);
    wf::Plan plan(w, o);
    EXPECT_EQ(errors(plan), std::vector<std::string>{});
    plan.write();
    const fs::path script = tmp.path() / "plan" / "01_build" / ("apt1_01_build_" + kStamp + ".sh");
    const std::string text = readFile(script);
    EXPECT_TRUE(contains(text, "# MDBridge is the AppImage that wrote this script, unless MDBRIDGE names another program.\n"));
    EXPECT_TRUE(contains(text, "# MDBridge: the AppImage that wrote this script, unless MDBRIDGE names another\n"));
    EXPECT_TRUE(contains(text, "\n\"$MDBRIDGE\" build helix --seq GGCAUC"));
    const std::string other = readFile(tmp.path() / "plan" / "02_build" / ("apt1_02_build_" + kStamp + ".sh"));
    EXPECT_TRUE(contains(other, "\npython3.12 -m mdatk build helix --seq GGCAUC"));
    EXPECT_FALSE(contains(other, "MDBRIDGE"));
    const std::string summary = plan.summaryText();
    const std::string line = "MDBridge: `" + core::pathToUtf8(appimage) +
                             "`, the AppImage that wrote the plan (MDBRIDGE in the scripts overrides it)";
    const std::size_t first = summary.find("## 01 · ");
    const std::size_t second = summary.find("## 02 · ");
    ASSERT_NE(first, std::string::npos);
    ASSERT_NE(second, std::string::npos);
    EXPECT_NE(summary.find(line), std::string::npos) << summary;
    EXPECT_LT(summary.find(line), second);  // only under the step that runs MDBridge
    EXPECT_EQ(summary.find(line, second), std::string::npos);
    (void)id;
    (void)py;
#ifndef _WIN32
    if (!haveBash()) {
        return;
    }
    // the escaped path reads back as itself: the script runs the stand-in "AppImage"
    fs::create_directories(apps);
    writeFile(appimage, "#!/bin/bash\nfor ((i=1;i<=$#;i++)); do [ \"${!i}\" = -o ] && j=$((i+1)) && echo built > \"${!j}\"; done\ntrue\n");
    fs::permissions(appimage, fs::perms::owner_all);
    const fs::path empty = tmp.path() / "empty-bin";
    fs::create_directories(empty);
    ScriptRun run = runScript(script, empty, "unset MDBRIDGE;");
    EXPECT_EQ(run.status, 0) << run.err;
    EXPECT_EQ(readFile(script.parent_path() / ("apt1_01_helix_" + kStamp + ".pdb")), "built\n");
    // MDBRIDGE names another program
    const fs::path bin = fakeTools(tmp.path(), {{"other-mdbridge", "for ((i=1;i<=$#;i++)); do [ \"${!i}\" = -o ] && "
                                                                   "j=$((i+1)) && echo other > \"${!j}\"; done; true"}});
    run = runScript(script, bin, "MDBRIDGE=other-mdbridge");
    EXPECT_EQ(run.status, 0) << run.err;
    EXPECT_EQ(readFile(script.parent_path() / ("apt1_01_helix_" + kStamp + ".pdb")), "other\n");
#endif
}

// D6: the program the scripts start
TEST(StructureBuilder, ProgramIsTheAppImageWhenRunningAsOne) {
#ifdef _WIN32
    EXPECT_EQ(wf::mdbridgeProgram(), "mdbridge");
#else
    const char* appimage = std::getenv("APPIMAGE");
    const char* appdir = std::getenv("APPDIR");
    const std::string savedImage = appimage != nullptr ? appimage : "";
    const std::string savedDir = appdir != nullptr ? appdir : "";
    unsetenv("APPIMAGE");
    unsetenv("APPDIR");
    EXPECT_EQ(wf::mdbridgeProgram(), "mdbridge");
    setenv("APPIMAGE", "/opt/apps/MDBridge-1.0-x86_64.AppImage", 1);
    EXPECT_EQ(wf::mdbridgeProgram(), "mdbridge");  // not started by the AppImage runtime
    setenv("APPDIR", "/tmp/.mount_MDBrid", 1);
    EXPECT_EQ(wf::mdbridgeProgram(), "/opt/apps/MDBridge-1.0-x86_64.AppImage");
    unsetenv("APPIMAGE");
    unsetenv("APPDIR");
    if (!savedImage.empty()) {
        setenv("APPIMAGE", savedImage.c_str(), 1);
    }
    if (!savedDir.empty()) {
        setenv("APPDIR", savedDir.c_str(), 1);
    }
#endif
    EXPECT_EQ(wf::text::mdbridgeLines("mdbridge"),
              (std::vector<std::string>{"# MDBridge: the mdbridge program on PATH, unless MDBRIDGE names another",
                                        "MDBRIDGE=\"${MDBRIDGE:-mdbridge}\"", ""}));
    EXPECT_EQ(wf::text::mdbridgeLines("/opt/MDBridge-1.0_x86-64.AppImage").at(1),
              "MDBRIDGE=\"${MDBRIDGE:-/opt/MDBridge-1.0_x86-64.AppImage}\"");
    EXPECT_EQ(wf::text::mdbridgeLines("/a b/it's.AppImage").at(1),
              "[ -n \"${MDBRIDGE:-}\" ] || MDBRIDGE='/a b/it'\"'\"'s.AppImage'");
}

}  // namespace
