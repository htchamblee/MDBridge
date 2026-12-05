// Checks against the real MD programs (milestone 8 W1-B, owner decision D9): the generated scripts of
// recorded-style plans run with real AmberTools (tleap, parmed, sander for pmemd, cpptraj) and
// GROMACS, the counterparts of MDATK v0.0.4.1's opt-in tests/test_workflow_integration.py,
// test_cleaning.py::test_real_cpptraj_strips_solvent and test_builder.py::test_tleap_finds_no_close_contacts,
// and cluster mode (D12, WG-31 / WG-32) end to end with the real programs instead of stand-ins.
//
// Gated (ctest label md-tools; docs/BUILDING.md, Tests): each test is skipped with its reason unless
//   MDBRIDGE_TEST_AMBERHOME  an AmberTools installation: bin/tleap, bin/parmed, bin/sander, bin/cpptraj,
//                            and a bin/python3 (or python3 on PATH) that imports ParmEd (MDATK's
//                            MDATK_TEST_AMBERHOME is read too);
//   MDBRIDGE_TEST_GMX        the gmx program (GROMACS 2023 or later) for the GROMACS parts.
// The scripts run in bash with PATH = wrappers (pmemd -> sander, as MDATK's test), $AMBERHOME/bin,
// the gmx directory, /usr/bin:/bin; MDBRIDGE names the Qt-free commands program in the default mode,
// and no mdbridge is reachable at all in cluster mode. POSIX only (bash, the scripts' tools).
#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <sys/wait.h>
#endif

#include "commands.hpp"
#include "demo.hpp"
#include "mdbridge/analysis/cleaning.hpp"
#include "mdbridge/chem/helix.hpp"
#include "mdbridge/core/progress.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/topology.hpp"
#include "mdbridge/io/loader.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/plan.hpp"
#include "mdbridge/workflow/tables.hpp"
#include "test_support.hpp"

namespace mdbridge {
namespace {

namespace fs = std::filesystem;

#ifndef _WIN32
const char* const kStamp = "20261015-1432";

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
std::string generic(const fs::path& p) { return fs::absolute(p).lexically_normal().generic_string(); }
std::string tail(const std::string& text, std::size_t n = 4000) {
    return text.size() > n ? text.substr(text.size() - n) : text;
}

std::string variable(const char* name) {
    const char* value = std::getenv(name);
    return value ? std::string(value) : std::string();
}

// MDBRIDGE_TEST_AMBERHOME (or MDATK_TEST_AMBERHOME) when it has bin/tleap; "" otherwise
std::string amberhome() {
    for (const char* name : {"MDBRIDGE_TEST_AMBERHOME", "MDATK_TEST_AMBERHOME"}) {
        const std::string home = variable(name);
        if (!home.empty() && fs::exists(fs::path(home) / "bin" / "tleap")) {
            return generic(home);
        }
    }
    return {};
}

// MDBRIDGE_TEST_GMX when it is a program; "" otherwise
std::string gmxProgram() {
    const std::string gmx = variable("MDBRIDGE_TEST_GMX");
    return !gmx.empty() && fs::is_regular_file(gmx) ? generic(gmx) : std::string();
}

#define REQUIRE_AMBERTOOLS()                                                                                 \
    const std::string home = amberhome();                                                                    \
    if (home.empty()) {                                                                                      \
        GTEST_SKIP() << "AmberTools not available (set MDBRIDGE_TEST_AMBERHOME to an installation with bin/tleap)"; \
    }

struct CommandRun {
    int exit = 0;
    std::string out;
    std::string err;
};

// mdbridge `args` in-process, in `folder`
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

void executable(const fs::path& path, const std::string& text) {
    test::writeFile(path, text);
    fs::permissions(path, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec, fs::perm_options::add);
}

// MDATK's _wrappers: tleap, ambpdb, sander, cpptraj, parmed with AMBERHOME set, pmemd -> sander
fs::path wrappers(const fs::path& dir, const std::string& home) {
    const fs::path bin = dir / "md-bin";
    fs::create_directories(bin);
    for (const auto& [name, target] : std::vector<std::pair<std::string, std::string>>{
             {"tleap", "tleap"}, {"ambpdb", "ambpdb"}, {"sander", "sander"}, {"cpptraj", "cpptraj"},
             {"parmed", "parmed"}, {"pmemd", "sander"}}) {
        executable(bin / name, "#!/bin/sh\nexport AMBERHOME='" + home + "'\nLD_LIBRARY_PATH='" + home +
                                   "/lib'${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH} exec '" + home + "/bin/" + target +
                                   "' \"$@\"\n");
    }
    return bin;
}

struct Script {
    int status = 0;
    std::string log;
};

// bash `script` in its directory, with only `path` (and /usr/bin:/bin) and the given variables
Script runScript(const fs::path& script, const std::string& path,
                 const std::vector<std::pair<std::string, std::string>>& variables, const fs::path& log) {
    std::string command = "cd '" + generic(script.parent_path()) + "' && env -i HOME=\"$HOME\" PATH='" + path +
                          ":/usr/bin:/bin' OMP_NUM_THREADS=2";
    for (const auto& [name, value] : variables) {
        command += " " + name + "='" + value + "'";
    }
    command += " bash '" + script.filename().string() + "' > '" + generic(log) + "' 2>&1";
    const int status = std::system(command.c_str());
    return {WEXITSTATUS(status), test::readFile(log)};
}

// the default mode's environment: the wrappers, AmberTools, gmx; MDBRIDGE = the commands program
struct Machine {
    std::string home;
    std::string path;
    std::vector<std::pair<std::string, std::string>> variables;
};

Machine machine(const fs::path& dir, const std::string& home, bool withMdbridge, bool withGmx) {
    Machine m;
    m.home = home;
    m.path = generic(wrappers(dir, home)) + ":" + home + "/bin";
    if (withGmx && !gmxProgram().empty()) {
        m.path += ":" + generic(fs::path(gmxProgram()).parent_path());
    }
    m.variables = {{"AMBERHOME", home}};
    if (withMdbridge) {
        m.variables.emplace_back("MDBRIDGE", MDBRIDGE_COMMANDS_CLI);
    }
    return m;
}

Script run(const Machine& m, const fs::path& script) {
    Script s = runScript(script, m.path, m.variables, script.parent_path() / (script.stem().string() + ".run.log"));
    return s;
}

// MDATK's _duplex_pdb: the 12-bp GCAUGGCAUCGA duplex (chains A and B), here from the builder
fs::path duplexPdb(const fs::path& dir) {
    const fs::path pdb = dir / "duplex.pdb";
    test::writeFile(pdb, chem::buildHelix("GCAUGGCAUCGA"));
    return pdb;
}

// the bundled generators (their ports), loaded once
const workflow::Generators& generators() {
    static const workflow::Generators registry = [] {
        workflow::Generators r;
        workflow::lua::registerBuiltInSteps(r);
        return r;
    }();
    return registry;
}

void link(core::WorkflowParams& wf, const std::string& source, const std::string& output, const std::string& target,
          const std::string& input) {
    workflow::connect(wf, source, output, target, input, &generators());
}

void set(core::WorkflowParams& wf, const std::string& id, const std::string& assignment) {
    for (core::PlanNode& node : wf.nodes) {
        if (node.id == id) {
            workflow::applyToolOverride(core::stepType(node.tool), node.settings, assignment);
            return;
        }
    }
    FAIL() << "no node " << id;
}

std::string add(core::WorkflowParams& wf, const std::string& tool, const std::vector<std::string>& settings) {
    const core::PlanNode node = workflow::addNode(wf, tool, 40.0, 40.0, std::nullopt, {}, {}, &generators());
    for (const std::string& s : settings) {
        set(wf, node.id, s);
    }
    return node.id;
}

void pick(core::WorkflowParams& wf, const std::string& id, const std::string& port, const fs::path& file) {
    for (core::PlanNode& node : wf.nodes) {
        if (node.id == id) {
            node.files.emplace_back(port, core::Value(generic(file)));
        }
    }
}

// the plan written by `mdbridge workflow write` from a saved project; the master script's path
fs::path writePlan(const fs::path& dir, core::WorkflowParams wf) {
    core::Project project;
    wf.out_dir = generic(dir / "plan");
    project.workflow = std::move(wf);
    core::saveProject(dir / "p.mdatk.toml", project);
    const CommandRun write = runIn(dir, {"workflow", "write", "-p", "p.mdatk.toml", "-q"});
    EXPECT_EQ(write.exit, 0) << write.out << write.err;
    return dir / "plan" / (project.workflow.project_name + "_00_plan_" + kStamp + ".sh");
}

std::string stamped(const std::string& project, const std::string& nn, const std::string& what, const std::string& ext) {
    return project + "_" + nn + "_" + what + "_" + kStamp + "." + ext;
}

core::WorkflowParams named(const std::string& project) {
    core::WorkflowParams wf;
    wf.project_name = project;
    wf.stamp = kStamp;
    return wf;
}

const char* const kCpFrcmod = "placeholder CP frcmod\nMASS\n\nBOND\n\nANGLE\n\nDIHE\n\nIMPROPER\n\nNONBON\n\n";

// shortened MD stages (MDATK's test: enough minimisation for a stable heating, 20-step runs)
void shortStages(core::WorkflowParams& wf, const std::string& id) {
    const core::Value* stages = nullptr;
    for (const core::PlanNode& node : wf.nodes) {
        if (node.id == id) {
            for (const auto& [key, value] : node.settings) {
                if (key == "stages") {
                    stages = &value;
                }
            }
        }
    }
    ASSERT_NE(stages, nullptr);
    ASSERT_TRUE(stages->isArray());
    const std::size_t stageCount = stages->get<core::Array>()->size();
    std::vector<std::string> kinds;
    for (const core::Value& stage : *stages->get<core::Array>()) {
        const core::Value* kind = stage.find("kind");
        kinds.push_back(kind ? kind->stringOr() : std::string());
    }
    for (std::size_t k = 0; k < stageCount; ++k) {
        const std::string key = "stages." + std::to_string(k) + ".";
        if (kinds[k] == "min") {
            set(wf, id, key + "maxcyc=300");
            set(wf, id, key + "ncyc=100");
        } else {
            for (const char* field : {"nstlim=20", "ntpr=10", "ntwx=10", "ntwr=10"}) {
                set(wf, id, key + field);
            }
        }
    }
    set(wf, id, "stages." + std::to_string(stageCount - 1) + ".segments=2");
}

// the GROMACS step's stages: `steep` minimisation steps, `md` steps of the others
void shortGromacsStages(core::WorkflowParams& wf, const std::string& id, int steep, int md) {
    const core::Value* stages = nullptr;
    for (const core::PlanNode& node : wf.nodes) {
        if (node.id == id) {
            for (const auto& [key, value] : node.settings) {
                if (key == "stages") {
                    stages = &value;
                }
            }
        }
    }
    ASSERT_NE(stages, nullptr);
    ASSERT_TRUE(stages->isArray());
    std::vector<std::string> integrators;
    for (const core::Value& stage : *stages->get<core::Array>()) {
        const core::Value* integrator = stage.find("integrator");
        integrators.push_back(integrator ? integrator->stringOr() : std::string());
    }
    for (std::size_t k = 0; k < integrators.size(); ++k) {
        const std::string key = "stages." + std::to_string(k) + ".";
        set(wf, id, key + "nsteps=" + std::to_string(integrators[k] == "steep" ? steep : md));
        set(wf, id, key + "nstxout_compressed=10");
        set(wf, id, key + "nstenergy=10");
    }
}

// [ nonbond_params ] rows of a GROMACS topology: (type i, type j, sigma, epsilon)
struct NonbondRow {
    std::string a, b;
    double sigma = 0, epsilon = 0;
};
std::vector<NonbondRow> nonbondRows(const std::string& top) {
    std::vector<NonbondRow> rows;
    std::string state;
    std::istringstream in(top);
    for (std::string line; std::getline(in, line);) {
        std::string s = line.substr(0, line.find(';'));
        const std::size_t first = s.find_first_not_of(" \t\r");
        if (first == std::string::npos) {
            continue;
        }
        s = s.substr(first);
        if (s[0] == '[') {
            std::istringstream name(s.substr(1));
            name >> state;
            continue;
        }
        if (state == "nonbond_params") {
            std::istringstream fields(s);
            NonbondRow row;
            int function = 0;
            fields >> row.a >> row.b >> function >> row.sigma >> row.epsilon;
            rows.push_back(row);
        }
    }
    return rows;
}

std::string atomTypes(const std::string& parm7) {
    const std::size_t at = parm7.find("%FLAG AMBER_ATOM_TYPE");
    if (at == std::string::npos) {
        return {};
    }
    const std::size_t start = parm7.find('\n', parm7.find('\n', at) + 1);  // past the FORMAT line
    const std::size_t end = parm7.find("%FLAG", start);
    std::string types = " " + parm7.substr(start, end - start) + " ";
    for (char& c : types) {
        if (c == '\n') {
            c = ' ';
        }
    }
    return types;
}

std::size_t count(const std::string& text, const std::string& part) {
    std::size_t n = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) {
        ++n;
    }
    return n;
}

// ---- test_workflow_integration.py ------------------------------------------------------------------

// test_amber_chain_runs: amber-build (CP frcmod, Mg2+, HMR, two passes) -> amber-restraints (DISANG
// from the real parm7) -> amber-md (pmemd = sander, short stages, two segments, dry trajectory), and
// with MDBRIDGE_TEST_GMX the GROMACS step on the same build (convert.py with ParmEd, posre.py, grompp,
// mdrun)
TEST(MdTools, AmberChainRuns) {
    REQUIRE_AMBERTOOLS();
    test::TempDir tmp;
    test::writeFile(tmp.path() / "frcmod.cp", kCpFrcmod);
    core::WorkflowParams wf = named("duplex");
    const std::string b = add(wf, "amber-build", {"cp_frcmod=" + generic(tmp.path() / "frcmod.cp"), "buffer=8.0",
                                                  "mg_count=2", "hmr=true", "two_pass=true"});
    pick(wf, b, "structure", duplexPdb(tmp.path()));
    const std::string r = add(wf, "amber-restraints", {"sequence=GCAUGGCAUCGA UCGAUGCCAUGC",
                                                       "dotbracket=" + std::string(12, '(') + std::string(12, ')')});
    const std::string m = add(wf, "amber-md", {"engine=pmemd", "separate_production=false", "dry_traj=true"});
    shortStages(wf, m);
    link(wf, b, "topology", r, "topology");
    link(wf, b, "topology", m, "topology");
    link(wf, b, "coordinates", m, "coordinates");
    link(wf, r, "restraints", m, "restraints");
    const bool gmx = !gmxProgram().empty();
    if (gmx) {
        const std::string g = add(wf, "gromacs", {"gmx_version=2023", "module=", "gpu=false", "separate_production=false"});
        shortGromacsStages(wf, g, 20, 20);
        link(wf, b, "topology", g, "topology");
        link(wf, b, "coordinates", g, "coordinates");
    }
    const fs::path master = writePlan(tmp.path(), wf);
    const Script s = run(machine(tmp.path(), home, true, gmx), master);
    ASSERT_EQ(s.status, 0) << tail(s.log);
    const fs::path root = tmp.path() / "plan";
    const std::string dist = test::readFile(root / "02_amber-restraints" / stamped("duplex", "02", "helix", "dist"));
    EXPECT_EQ(count(dist, "&rst"), 31U) << dist;
    const std::string parmedLog = test::readFile(root / "01_amber-build" / stamped("duplex", "01", "parmed", "log"));
    EXPECT_TRUE(contains(parmedLog, "Repartitioning hydrogen masses")) << parmedLog;
    EXPECT_TRUE(contains(parmedLog, "@%NB,NC-@%H pairwise")) << parmedLog;
    const fs::path md = root / "03_amber-md";
    EXPECT_TRUE(fs::exists(md / stamped("duplex", "03", "prod-002", "rst7")));
    EXPECT_TRUE(contains(test::readFile(md / stamped("duplex", "03", "heat", "out")), "RESTRAINT"));
    EXPECT_TRUE(fs::exists(md / stamped("duplex", "03", "dry-prod", "nc")));
    if (gmx) {
        const std::string top = test::readFile(root / "04_gromacs" / stamped("duplex", "04", "convert", "top"));
        EXPECT_TRUE(contains(top, "[ nonbond_params ]"));
        EXPECT_TRUE(contains(top, "[ pairtypes ]"));
        EXPECT_TRUE(contains(top, "#ifdef POSRES"));
        EXPECT_TRUE(fs::exists(root / "04_gromacs" / stamped("duplex", "04", "md", "gro")));
    }
}

// test_optimised_mg_pairs_reach_gromacs[nano-spce / micro-tip3p]: the microMg / nanoMg frcmod and
// ParmEd pair terms survive NBfix19's addLJType and reach GROMACS as [ nonbond_params ] with the
// authors' values (with gmx: the whole plan; without: the step's convert.py on the real parm7)
class MgPairs : public ::testing::TestWithParam<std::pair<const char*, const char*>> {};

TEST_P(MgPairs, OptimisedMgPairsReachGromacs) {
    REQUIRE_AMBERTOOLS();
    const auto [model, water] = GetParam();
    test::TempDir tmp;
    test::writeFile(tmp.path() / "frcmod.cp", kCpFrcmod);
    core::WorkflowParams wf = named("mg");
    const std::string b = add(wf, "amber-build", {"cp_frcmod=" + generic(tmp.path() / "frcmod.cp"), "buffer=8.0",
                                                  "mg_count=2", std::string("water=") + water,
                                                  std::string("mg_model=") + model, "split_types=true", "save_pdb=false"});
    pick(wf, b, "structure", duplexPdb(tmp.path()));
    const bool gmx = !gmxProgram().empty();
    const std::string g = add(wf, "gromacs", {"gmx_version=2023", "module=", "gpu=false", "separate_production=false",
                                              "maxwarn=1"});
    shortGromacsStages(wf, g, 500, 10);
    link(wf, b, "topology", g, "topology");
    link(wf, b, "coordinates", g, "coordinates");
    const fs::path master = writePlan(tmp.path(), wf);
    const fs::path root = tmp.path() / "plan";
    const fs::path build = root / "01_amber-build";
    const Machine here = machine(tmp.path(), home, true, gmx);
    const Script s = run(here, gmx ? master : build / stamped("mg", "01", "amber-build", "sh"));
    ASSERT_EQ(s.status, 0) << tail(s.log);
    EXPECT_TRUE(contains(test::readFile(build / stamped("mg", "01", "tleap", "log")), stamped("mg", "01", "mg", "frcmod")));
    const fs::path gro = root / "02_gromacs";
    std::string top;
    if (gmx) {
        top = test::readFile(gro / stamped("mg", "02", "convert", "top"));
    } else {
        fs::path helper;
        for (const fs::directory_entry& e : fs::directory_iterator(gro)) {
            if (e.path().extension() == ".py" && contains(e.path().filename().string(), "convert")) {
                helper = e.path();
            }
        }
        ASSERT_FALSE(helper.empty()) << "no convert helper in " << gro;
        const std::string line = "python3 '" + generic(helper) + "' '" + generic(build / stamped("mg", "01", "parmed", "parm7")) +
                                 "' '" + generic(build / stamped("mg", "01", "tleap", "rst7")) + "' '" +
                                 generic(tmp.path() / "conv.top") + "' '" + generic(tmp.path() / "conv.gro") + "'\n";
        executable(tmp.path() / "convert.sh", line);
        const Script c = run(here, tmp.path() / "convert.sh");
        ASSERT_EQ(c.status, 0) << c.log;
        top = test::readFile(tmp.path() / "conv.top");
    }
    const workflow::tables::MgSet* mgSet = workflow::tables::findMgSet(model, water);
    ASSERT_NE(mgSet, nullptr);
    const std::vector<NonbondRow> rows = nonbondRows(top);
    const auto present = [&](double sigma, double epsilon) {
        for (const NonbondRow& row : rows) {
            if ((contains(row.a, "Mg") || contains(row.b, "Mg")) && std::abs(row.sigma - sigma) <= 1e-6 * sigma &&
                std::abs(row.epsilon - epsilon) <= 1e-6 * epsilon) {
                return true;
            }
        }
        return false;
    };
    std::set<std::string> types;
    for (const workflow::tables::MgPair& pair : workflow::tables::mgRnaPairs(*mgSet)) {
        types.insert(std::string(pair.rna_type));
        if (pair.rna_type == "O2" || pair.rna_type == "NB" || pair.rna_type == "OS" || pair.rna_type == "P" ||
            pair.rna_type == "C") {
            EXPECT_TRUE(present(pair.sigma_nm, pair.epsilon_kj)) << pair.rna_type;
        }
    }
    for (const char* type : {"O2", "NB", "OS", "P", "C"}) {
        EXPECT_TRUE(types.count(type)) << type;
    }
    EXPECT_TRUE(present(mgSet->mg_cl_sigma_nm, mgSet->mg_cl_epsilon_kj));
    // NBfix19 pairs are still there next to the Mg2+ terms
    bool nbfix = false;
    for (const NonbondRow& row : rows) {
        nbfix = nbfix || std::abs(row.sigma - 2.1 / std::pow(2.0, 1.0 / 6.0) / 10) < 1e-6;
    }
    EXPECT_TRUE(nbfix);
    const std::size_t at = top.find("[ atomtypes ]");
    ASSERT_NE(at, std::string::npos);
    const std::string atomtypes = top.substr(at, top.find('[', at + 1) - at);
    std::istringstream in(atomtypes);
    bool found = false;
    for (std::string line; std::getline(in, line);) {
        std::istringstream fields(line);
        std::vector<std::string> f;
        for (std::string x; fields >> x;) {
            f.push_back(x);
        }
        if (!f.empty() && f[0].rfind("Mg", 0) == 0) {
            found = true;
            EXPECT_NEAR(std::stod(f[f.size() - 2]), mgSet->ion_sigma_nm, 1e-5 * mgSet->ion_sigma_nm) << line;
            EXPECT_NEAR(std::stod(f.back()), mgSet->ion_epsilon_kj, 1e-5 * mgSet->ion_epsilon_kj) << line;
            break;
        }
    }
    EXPECT_TRUE(found) << atomtypes;
    if (gmx) {
        EXPECT_TRUE(fs::exists(gro / stamped("mg", "02", "md", "gro")));
    }
}

INSTANTIATE_TEST_SUITE_P(MdTools, MgPairs,
                         ::testing::Values(std::make_pair("nano", "spce"), std::make_pair("micro", "tip3p")),
                         [](const auto& info) { return std::string(info.param.first) + "_" + info.param.second; });

// test_amber_build_cp_library_tip4p2005_nanomg: `amber cp-lib` and `amber tip4p2005` on the real
// AmberTools files, accepted by tleap; the CP types (OP, OR) and TIP4P/2005's EP in the topology
TEST(MdTools, AmberBuildCpLibraryTip4p2005NanoMg) {
    REQUIRE_AMBERTOOLS();
    test::TempDir tmp;
    core::WorkflowParams wf = named("duplex");
    const std::string b = add(wf, "amber-build", {"water=tip4p2005", "mg_model=nano", "mg_count=2", "buffer=8.0"});
    pick(wf, b, "structure", duplexPdb(tmp.path()));
    const fs::path master = writePlan(tmp.path(), wf);
    const Script s = run(machine(tmp.path(), home, true, false), master);
    ASSERT_EQ(s.status, 0) << tail(s.log);
    const fs::path step = tmp.path() / "plan" / "01_amber-build";
    const std::string log = test::readFile(step / stamped("duplex", "01", "tleap", "log"));
    EXPECT_FALSE(contains(log, "Could not find")) << tail(log);
    EXPECT_FALSE(contains(log, "FATAL")) << tail(log);
    const std::string types = atomTypes(test::readFile(step / stamped("duplex", "01", "parmed", "parm7")));
    EXPECT_TRUE(contains(types, " OP ")) << types.substr(0, 400);
    EXPECT_TRUE(contains(types, " OR "));
    EXPECT_TRUE(contains(types, " EP "));
    EXPECT_TRUE(contains(test::readFile(step / stamped("duplex", "01", "parmed", "log")), "OP"));
}

// test_amber_build_1264_with_cp_library: the 12-6-4 Mg2+ with the CP library (C coefficients in the
// topology)
TEST(MdTools, AmberBuild1264WithCpLibrary) {
    REQUIRE_AMBERTOOLS();
    test::TempDir tmp;
    core::WorkflowParams wf = named("duplex");
    const std::string b = add(wf, "amber-build", {"water=tip3p", "mg_model=1264", "mg_count=2", "buffer=8.0"});
    pick(wf, b, "structure", duplexPdb(tmp.path()));
    const fs::path master = writePlan(tmp.path(), wf);
    const Script s = run(machine(tmp.path(), home, true, false), master);
    ASSERT_EQ(s.status, 0) << tail(s.log);
    const fs::path step = tmp.path() / "plan" / "01_amber-build";
    EXPECT_TRUE(contains(test::readFile(step / stamped("duplex", "01", "parmed", "parm7")), "LENNARD_JONES_CCOEF"));
}

// ---- test_cleaning.py::test_real_cpptraj_strips_solvent -----------------------------------------------

TEST(MdTools, RealCpptrajStripsSolvent) {
    REQUIRE_AMBERTOOLS();
    test::TempDir tmp;
    app::DemoOptions options;
    options.frames = 12;
    const app::DemoFiles demo = app::buildDemo(generic(tmp.path() / "demo_wet"), options);
    core::CleaningParams params;
    params.enabled = true;
    params.cpptraj_path = home + "/bin/cpptraj";
    const ScopedVariable amber("AMBERHOME", home);
    const analysis::CleanResult res =
        analysis::clean(params, demo.topology, {demo.trajectory}, generic(tmp.path() / "cache"), core::Reporter());
    const core::System raw = io::loadSystem(demo.topology, {demo.trajectory});
    const core::System u = io::loadSystem(res.topology, {res.trajectory});
    EXPECT_LT(u.topology->atomCount(), raw.topology->atomCount());
    std::set<std::string> names;
    for (std::size_t k = 0; k < u.topology->residueCount(); ++k) {
        names.insert(u.topology->resname(static_cast<std::int32_t>(k)));
    }
    EXPECT_EQ(names, (std::set<std::string>{"A", "C", "G", "U", "MG"}));
    EXPECT_EQ(u.trajectory->frameCount(), raw.trajectory->frameCount());
    EXPECT_TRUE(fs::exists(res.referencePdb));
}

// ---- test_builder.py::test_tleap_finds_no_close_contacts -------------------------------------------------

// tleap (leaprc.RNA.OL3, check) on the Amber-named, hydrogenated model: no close contact, no atom
// created. MDATK's hh AAAAAAAA and, of its MIXED kinds, those MDBridge still builds (CH-18: the others
// are refused), and a Watson-Crick duplex.
struct LeapCase {
    const char* pairing;
    const char* motif;
    const char* seq;
};

class TleapContacts : public ::testing::TestWithParam<LeapCase> {};

TEST_P(TleapContacts, TleapFindsNoCloseContacts) {
    REQUIRE_AMBERTOOLS();
    const LeapCase c = GetParam();
    chem::HelixOptions options;
    options.pairing = std::string(c.pairing);
    if (*c.motif) {
        options.triplex = std::string(c.motif);
    }
    options.hydrogens = true;
    options.scheme = "amber";
    test::TempDir tmp;
    test::writeFile(tmp.path() / "m.pdb", chem::buildHelix(c.seq, options));
    test::writeFile(tmp.path() / "leap.in", "source leaprc.RNA.OL3\nm = loadpdb m.pdb\ncheck m\nquit\n");
    executable(tmp.path() / "leap.sh", "tleap -f leap.in > leap.out 2>&1\n");
    const Script s = run(machine(tmp.path(), home, false, false), tmp.path() / "leap.sh");
    ASSERT_EQ(s.status, 0) << s.log;
    const std::string out = test::readFile(tmp.path() / "leap.out");
    EXPECT_TRUE(contains(out, "Checking 'm'")) << tail(out, 2000);
    // tleap has no C+ template: the protonated cytidines (CH, CH-21) of the G·C+ kinds are built by
    // tleap from their atoms, without bonds, so their own atoms are reported; everything else is clean
    std::istringstream in(out);
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) {
        lines.push_back(line);
    }
    for (std::size_t k = 0; k < lines.size(); ++k) {
        if (contains(lines[k], "Close contact")) {
            const std::string pair = k + 1 < lines.size() ? lines[k + 1] : std::string();
            EXPECT_TRUE(count(pair, ".R<") == 2 && count(pair, ".R<CH ") == 2) << lines[k] << "\n" << pair;
        }
        if (contains(lines[k], "Created a new atom")) {
            EXPECT_TRUE(contains(lines[k], "within residue: .R<CH ")) << lines[k];
        }
    }
    if (std::string(c.seq).find('G') == std::string::npos) {
        EXPECT_FALSE(contains(out, ".R<CH ")) << tail(out, 3000);
    }
}

INSTANTIATE_TEST_SUITE_P(MdTools, TleapContacts,
                         ::testing::Values(LeapCase{"hh", "", "AAAAAAAA"}, LeapCase{"wc", "", "GCAUGGCAUCGA"},
                                           LeapCase{"hoogsteen", "", "AAAAAA"}, LeapCase{"wc", "hoogsteen", "AAAAAA"},
                                           LeapCase{"hoogsteen", "", "AAGAGAAGGA"}, LeapCase{"wc", "hoogsteen", "GAGGAG"},
                                           LeapCase{"hoogsteen", "", "GGAGGA"},
                                           LeapCase{"wc", "hoogsteen", "AAGAGAAGGA"}),
                         [](const auto& info) {
                             std::string name = std::string(info.param.pairing) + "_" +
                                                (*info.param.motif ? std::string(info.param.motif) + "_" : "") +
                                                info.param.seq;
                             for (char& ch : name) {
                                 if (ch == '-') {
                                     ch = '_';
                                 }
                             }
                             return name;
                         });

// ---- cluster mode with the real programs (D12) -----------------------------------------------------------

// amber-build -> amber-restraints; with `md` also amber-md on both and, with MDBRIDGE_TEST_GMX, GROMACS
core::WorkflowParams clusterPlan(const fs::path& pdb, bool md = false) {
    core::WorkflowParams wf = named("apt1");
    wf.cluster_mode = true;
    const std::string b = add(wf, "amber-build", {"mg_count=2", "buffer=8.0"});
    pick(wf, b, "structure", pdb);
    const std::string r = add(wf, "amber-restraints", {"sequence=GCAUGGCAUCGA UCGAUGCCAUGC",
                                                       "dotbracket=" + std::string(12, '(') + std::string(12, ')')});
    link(wf, b, "topology", r, "topology");
    if (md) {
        const std::string m = add(wf, "amber-md", {"engine=pmemd", "separate_production=false", "dry_traj=true"});
        shortStages(wf, m);
        link(wf, b, "topology", m, "topology");
        link(wf, b, "coordinates", m, "coordinates");
        link(wf, r, "restraints", m, "restraints");
        if (!gmxProgram().empty()) {
            const std::string g = add(wf, "gromacs", {"gmx_version=2023", "module=", "gpu=false", "separate_production=false"});
            shortGromacsStages(wf, g, 20, 20);
            link(wf, b, "topology", g, "topology");
            link(wf, b, "coordinates", g, "coordinates");
        }
    }
    return wf;
}

void expectNoMdbridgeCall(const fs::path& root) {
    for (const fs::directory_entry& e : fs::recursive_directory_iterator(root)) {
        if (e.path().extension() == ".sh") {
            EXPECT_FALSE(contains(test::readFile(e.path()), "MDBRIDGE")) << e.path();
        }
    }
}

// A: AmberTools on this machine when the plan is written; pdb prep and cp-lib run then, the build runs
// on the "cluster" (no mdbridge anywhere on its PATH) with the real programs in one go
TEST(MdTools, ClusterModeWriteTimePartWithRealAmberTools) {
    REQUIRE_AMBERTOOLS();
    test::TempDir tmp;
    core::WorkflowParams wf = clusterPlan(duplexPdb(tmp.path()));
    {
        const ScopedVariable amber("AMBERHOME", home);
        writePlan(tmp.path(), wf);
    }
    expectNoMdbridgeCall(tmp.path() / "plan");
    EXPECT_FALSE(fs::exists(tmp.path() / "plan/01_amber-build/apt1_01_stages_20261015-1432.json"));
    fs::copy(tmp.path() / "plan", tmp.path() / "cluster", fs::copy_options::recursive);
    const Machine cluster = machine(tmp.path(), home, false, false);
    const fs::path build = tmp.path() / "cluster/01_amber-build";
    const Script s = run(cluster, build / stamped("apt1", "01", "amber-build", "sh"));
    ASSERT_EQ(s.status, 0) << tail(s.log);
    const std::string leap = test::readFile(build / stamped("apt1", "01", "tleap", "log"));
    EXPECT_FALSE(contains(leap, "FATAL")) << tail(leap);
    EXPECT_TRUE(contains(test::readFile(build / stamped("apt1", "01", "parmed", "parm7")), "%FLAG AMBER_ATOM_TYPE"));
}

// D: no AmberTools when the plan is written: amber-build stops for cp-lib, amber-restraints for the
// topology; stage 1 on the cluster -> `workflow continue` here -> stage 2 on the cluster, with the real
// programs; the DISANG file made here from the cluster's real parm7. Then the MD steps (amber-md, and
// GROMACS with MDBRIDGE_TEST_GMX), which never need MDBridge, run there on those results.
TEST(MdTools, ClusterModeStagesRoundTripWithRealAmberTools) {
    REQUIRE_AMBERTOOLS();
    test::TempDir tmp;
    core::WorkflowParams wf = clusterPlan(duplexPdb(tmp.path()), true);
    {
        const ScopedVariable amber("AMBERHOME", std::nullopt);
        const ScopedVariable path("PATH", "/usr/bin:/bin");
        writePlan(tmp.path(), wf);
    }
    expectNoMdbridgeCall(tmp.path() / "plan");
    fs::copy(tmp.path() / "plan", tmp.path() / "cluster", fs::copy_options::recursive);
    const fs::path cluster = tmp.path() / "cluster";
    const Machine there = machine(tmp.path(), home, false, true);
    const fs::path downloads = tmp.path() / "downloads";
    fs::create_directories(downloads);
    for (const std::string folder : {"01_amber-build", "02_amber-restraints"}) {
        const std::string nn = folder.substr(0, 2);
        const std::string tool = folder.substr(3);
        const Script s1 = run(there, cluster / folder / stamped("apt1", nn, tool, "sh"));
        ASSERT_EQ(s1.status, 0) << tail(s1.log);
        const std::string ret = stamped("apt1", nn, "stage1-return", "tar.gz");
        ASSERT_TRUE(contains(s1.log, "mdbridge workflow continue " + ret)) << tail(s1.log);
        fs::copy_file(cluster / folder / ret, downloads / ret);
        const CommandRun cont = runIn(tmp.path() / "plan", {"workflow", "continue", generic(downloads / ret)});
        ASSERT_EQ(cont.exit, 0) << cont.out << cont.err;
        const std::string upload = stamped("apt1", nn, "stage2-upload", "tar.gz");
        fs::copy_file(tmp.path() / "plan" / folder / upload, cluster / folder / upload);
        const Script s2 = run(there, cluster / folder / stamped("apt1", nn, tool + "-stage2", "sh"));
        ASSERT_EQ(s2.status, 0) << tail(s2.log);
    }
    const std::string leap = test::readFile(cluster / "01_amber-build" / stamped("apt1", "01", "tleap", "log"));
    EXPECT_FALSE(contains(leap, "FATAL")) << tail(leap);
    EXPECT_TRUE(fs::exists(cluster / "01_amber-build" / stamped("apt1", "01", "parmed", "parm7")));
    const std::string dist = test::readFile(cluster / "02_amber-restraints" / stamped("apt1", "02", "helix", "dist"));
    EXPECT_EQ(count(dist, "&rst"), 31U) << dist;
    const Script md = run(there, cluster / "03_amber-md" / stamped("apt1", "03", "amber-md", "sh"));
    ASSERT_EQ(md.status, 0) << tail(md.log);
    EXPECT_TRUE(contains(test::readFile(cluster / "03_amber-md" / stamped("apt1", "03", "heat", "out")), "RESTRAINT"));
    EXPECT_TRUE(fs::exists(cluster / "03_amber-md" / stamped("apt1", "03", "prod-002", "rst7")));
    if (!gmxProgram().empty()) {
        const Script g = run(there, cluster / "04_gromacs" / stamped("apt1", "04", "gromacs", "sh"));
        ASSERT_EQ(g.status, 0) << tail(g.log);
        EXPECT_TRUE(fs::exists(cluster / "04_gromacs" / stamped("apt1", "04", "md", "gro")));
    }
}
#else
TEST(MdTools, PosixOnly) { GTEST_SKIP() << "the MD programs' scripts run in bash (POSIX only)"; }
#endif

}  // namespace
}  // namespace mdbridge
