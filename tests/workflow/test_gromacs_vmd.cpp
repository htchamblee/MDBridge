// The GROMACS and VMD step types (src/workflow/lua/steps/gromacs.lua, vmd.lua; milestone 7 W2-B):
// the counterparts of MDATK v0.0.4.1's tests of them (tests/test_workflows.py:
// test_gromacs_keeps_optimised_mg_pairs, test_gromacs_mdp_scripts_and_checks,
// test_amber2gmx_pair_transfer, test_gmx_posre_insertion, test_vmd_script_uses_groups and, for these
// two step types, test_all_generated_scripts_pass_bash_syntax_check), with the helper scripts run by
// python3 as MDATK's tests import them, and MDBridge's changes: WG-01 (paths with spaces), WG-09 (the
// VMD movie's earlier frames), WG-21 (L-DNA position restraints), GV-01 (a residue-group colour that is
// not #rrggbb). The byte-for-byte cases of tests/data/workflow run in test_plan_cases.cpp.

#include <algorithm>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "../core/test_support.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/process.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace {

namespace fs = std::filesystem;

// A POSIX absolute path as the plan writes it on this platform (WP-03: absolute, with '/'; on Windows
// the current drive comes first), for expectations that name hand-picked files
std::string onDrive(std::string_view posix) {
    return fs::absolute(fs::path(std::string(posix))).generic_string();
}

// `text` with each of `paths` (POSIX absolute) as onDrive gives it
std::string withAbsolute(std::string text, std::initializer_list<std::string_view> paths) {
    for (std::string_view p : paths) {
        const std::string to = onDrive(p);
        for (std::size_t at = text.find(p); at != std::string::npos; at = text.find(p, at + to.size())) {
            text.replace(at, p.size(), to);
        }
    }
    return text;
}
namespace wf = mdbridge::workflow;
namespace core = mdbridge::core;
namespace process = mdbridge::core::process;
using core::Table;
using core::Value;
using mdbridge::test::readFile;
using mdbridge::test::TempDir;
using mdbridge::test::writeFile;

constexpr const char* kStamp = "20261015-1432";

// Stands in for the amber-build step (milestone 7 W2-A): its topology and coordinates with the facts
// MDATK's amber-build gives them (amber.py:698-703).
class AmberBuildStub : public wf::Generator {
public:
    explicit AmberBuildStub(Table data) : Generator("amber-build"), m_data(std::move(data)) {}
    std::vector<core::Port> outputPorts(const Table&) const override {
        core::Port topology;
        topology.name = "topology";
        topology.label = "Topology (parm7)";
        topology.kinds = {"parm7"};
        core::Port coordinates;
        coordinates.name = "coordinates";
        coordinates.label = "Coordinates (rst7)";
        coordinates.kinds = {"rst7"};
        return {topology, coordinates};
    }
    wf::PortValues outputValues(const Table&, const wf::StepContext& ctx) const override {
        wf::PortValues out;
        out.emplace_back("topology", wf::PortValue{{ctx.own("parmed", "parm7")}, "parm7", m_data, "", ""});
        out.emplace_back("coordinates", wf::PortValue{{ctx.own("tleap", "rst7")}, "rst7", {}, "", ""});
        return out;
    }

private:
    Table m_data;
};

// The bundled generators (and, when given, the amber-build stand-in).
std::shared_ptr<wf::Generators> registry(std::optional<Table> amberData = std::nullopt) {
    auto out = std::make_shared<wf::Generators>();
    wf::lua::registerBuiltInSteps(*out);
    if (amberData) {
        out->add(std::make_shared<AmberBuildStub>(*amberData));
    }
    return out;
}

// amber_plan()'s topology facts: NBfix19 on, solvated, the water and the Mg2+ pair set given
Table amberFacts(bool fourSite = false, std::string mgPairs = "") {
    return Table{{"nbfix", Value(true)}, {"hmr", Value(false)}, {"c4", Value(false)},
                 {"mg_pairs", Value(std::move(mgPairs))}, {"box", Value(true)}, {"four_site_water", Value(fourSite)}};
}

core::PlanNode node(std::string id, std::string tool, std::int64_t step, Table settings, Table files = {}) {
    core::PlanNode n;
    n.id = std::move(id);
    n.tool = std::move(tool);
    n.step = step;
    n.settings = core::stepType(n.tool).normalise(settings, nullptr, [](const std::string&) {});
    n.files = std::move(files);
    return n;
}

core::WorkflowParams workflow(std::vector<core::PlanNode> nodes, std::vector<core::PlanEdge> edges = {}) {
    core::WorkflowParams w;
    w.project_name = "apt1";
    w.stamp = kStamp;
    w.use_stamp = true;
    w.step_dirs = true;
    w.nodes = std::move(nodes);
    w.edges = std::move(edges);
    return w;
}

struct Resolved {
    std::shared_ptr<wf::Generators> generators;  // outlives the plan
    std::unique_ptr<wf::Plan> plan;
};

Resolved resolve(const core::WorkflowParams& w, const std::string& root, std::shared_ptr<wf::Generators> generators,
                 std::vector<core::ResidueGroup> groups = {}) {
    wf::PlanOptions options;
    options.root = root;
    options.generators = generators.get();
    options.groups = std::move(groups);
    Resolved out{std::move(generators), nullptr};
    out.plan = std::make_unique<wf::Plan>(w, options);
    return out;
}

// step("gromacs", settings, files) of test_workflows.py: one step "x" at step 1
Resolved step(const std::string& tool, Table settings, Table files, const std::string& root = "/tmp/mdatk-plan",
              std::vector<core::ResidueGroup> groups = {}, std::int64_t number = 1) {
    return resolve(workflow({node("x", tool, number, std::move(settings), std::move(files))}), root, registry(),
                   std::move(groups));
}

std::vector<std::string> messages(const wf::ResolvedStep& st, std::string_view level = {}) {
    std::vector<std::string> out;
    for (const wf::Issue& i : st.issues) {
        if (level.empty() || i.level == level) {
            out.push_back(i.message);
        }
    }
    return out;
}

std::string joined(const std::vector<std::string>& items) {
    std::string out;
    for (const std::string& s : items) {
        out += (out.empty() ? "" : " | ") + s;
    }
    return out;
}

std::map<std::string, std::string> generated(wf::Plan& plan, const std::string& id = "x") {
    std::map<std::string, std::string> out;
    for (const auto& [nid, files] : plan.generate()) {
        if (nid == id) {
            for (const wf::GeneratedFile& f : files) {
                out[f.name] = f.content;
            }
        }
    }
    return out;
}

bool contains(const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; }

Value records(std::initializer_list<Table> items) {
    core::Array out;
    for (const Table& t : items) {
        out.emplace_back(t);
    }
    return Value(std::move(out));
}

std::vector<core::ResidueGroup> projectGroups() {
    return core::Project().groups;  // Aptamer 1-12, Target 13-24 (MDATK's default groups)
}

// ---- running programs ----------------------------------------------------------------------------------

std::optional<std::string> program(std::string_view name) {
#ifdef _WIN32
    (void)name;
    return std::nullopt;  // the scripts and helper tests are for Linux (docs/specs/m7-plan.md risk 9)
#else
    return process::which(name);
#endif
}

struct Ran {
    int exitCode = -1;
    std::string output;
};

Ran run(const std::vector<std::string>& argv, const fs::path& folder = {},
        std::optional<std::vector<std::pair<std::string, std::string>>> environment = std::nullopt) {
    Ran out;
    process::RunOptions options;
    options.workingDirectory = folder;
    options.environment = std::move(environment);
    options.onOutput = [&out](std::string_view chunk) { out.output += chunk; };
    out.exitCode = process::run(argv, options).exitCode;
    return out;
}

// Runs `driver` (Python) with python3 -I -B and the helper file as its argument.
Ran runPython(const TempDir& tmp, const std::string& driver, const std::string& helper, const std::string& helperName) {
    const fs::path helperPath = tmp / helperName;
    const fs::path driverPath = tmp / "driver.py";
    writeFile(helperPath, helper);
    writeFile(driverPath, driver);
    return run({*program("python3"), "-I", "-B", core::pathToUtf8(driverPath), core::pathToUtf8(helperPath)});
}

const char* kImportHelper = R"py(import importlib.util
import sys

spec = importlib.util.spec_from_file_location("helper", sys.argv[1])
helper = importlib.util.module_from_spec(spec)
spec.loader.exec_module(helper)


def approx(a, b, rel=1e-6):
    return abs(a - b) <= rel * abs(b)

)py";

// ---- GROMACS ----------------------------------------------------------------------------------------------

TEST(Gromacs, KeepsOptimisedMgPairs) {  // test_gromacs_keeps_optimised_mg_pairs
    for (const char* convert : {"acpype", "parmed"}) {
        SCOPED_TRACE(convert);
        auto w = workflow({node("b", "amber-build", 1, {}), node("g", "gromacs", 2, Table{{"convert", Value(convert)}})},
                          {{"b", "topology", "g", "topology"}, {"b", "coordinates", "g", "coordinates"}});
        Resolved r = resolve(w, "/tmp/mdatk-plan", registry(amberFacts(false, "microMg")));
        const wf::ResolvedStep& g = r.plan->at("g");
        if (std::string_view(convert) == "acpype") {
            EXPECT_TRUE(contains(joined(messages(g, "error")), "acpype drops the microMg")) << joined(messages(g));
        } else {
            EXPECT_TRUE(messages(g, "error").empty()) << joined(messages(g));
            EXPECT_TRUE(contains(joined(messages(g, "info")), "microMg Mg²⁺-RNA pair terms are written"));
        }
    }
}

TEST(Gromacs, MdpScriptsAndChecks) {  // test_gromacs_mdp_scripts_and_checks
    const Table files{{"topology", Value("/x.parm7")}, {"coordinates", Value("/x.rst7")}};
    {
        Resolved r = step("gromacs", {}, files);
        EXPECT_TRUE(messages(r.plan->at("x"), "error").empty());
        auto out = generated(*r.plan);
        const std::string& npt = out["apt1_01_npt_20261015-1432.mdp"];
        EXPECT_TRUE(contains(npt, "define                  = -DPOSRES"));
        EXPECT_TRUE(contains(npt, "pcoupl                  = C-rescale"));
        EXPECT_TRUE(contains(npt, "refcoord-scaling        = com"));
        EXPECT_TRUE(contains(npt, "continuation            = yes"));
        EXPECT_TRUE(contains(out["apt1_01_nvt_20261015-1432.mdp"], "gen-vel                 = yes"));
        const std::string& sh = out["apt1_01_gromacs_20261015-1432.sh"];
        EXPECT_TRUE(contains(sh, withAbsolute("python3 apt1_01_convert_20261015-1432.py /x.parm7 /x.rst7", {"/x.parm7", "/x.rst7"})));
        EXPECT_TRUE(contains(sh, "-c apt1_01_em_20261015-1432.gro -r apt1_01_em_20261015-1432.gro"));
        EXPECT_TRUE(contains(sh, "-t apt1_01_nvt_20261015-1432.cpt"));
        EXPECT_FALSE(contains(sh, "-update gpu"));
        EXPECT_TRUE(contains(out["apt1_01_gromacs-prod_20261015-1432.sh"], "-t apt1_01_npt_20261015-1432.cpt"));
    }
    {
        const Table bad{{"gmx_version", Value("2023")}, {"mass_repartition", Value(true)}, {"update_gpu", Value(true)},
                        {"stages", records({Table{{"name", Value("em")}, {"integrator", Value("steep")}},
                                            Table{{"name", Value("md")}, {"integrator", Value("md")},
                                                  {"tcoupl", Value("Berendsen")}, {"pcoupl", Value("Parrinello-Rahman")}}})}};
        Resolved r = step("gromacs", bad, files);
        const std::string errors = joined(messages(r.plan->at("x"), "error"));
        for (const char* text : {"mass-repartition-factor exists only in GROMACS 2024", "Berendsen",
                                 "Parrinello-Rahman with new velocities"}) {
            EXPECT_TRUE(contains(errors, text)) << text << " in " << errors;
        }
    }
    {
        auto w = workflow({node("b", "amber-build", 1, Table{{"water", Value("opc")}}),
                           node("g", "gromacs", 2, Table{{"convert", Value("acpype")}, {"update_gpu", Value(true)}})},
                          {{"b", "topology", "g", "topology"}, {"b", "coordinates", "g", "coordinates"}});
        Resolved r = resolve(w, "/tmp/mdatk-plan", registry(amberFacts(true)));
        const std::string errors = joined(messages(r.plan->at("g"), "error"));
        EXPECT_TRUE(contains(errors, "acpype drops off-diagonal")) << errors;
        EXPECT_TRUE(contains(errors, "virtual sites")) << errors;
    }
}

// WG-01: hand-picked GROMACS files with a space stay one word wherever grompp reads them
TEST(Gromacs, HandPickedPathsWithSpacesAreQuoted) {
    const Table files{{"topology", Value("/my data/sys.top")}, {"coordinates", Value("/my data/sys.gro")}};
    Resolved r = step("gromacs", Table{{"convert", Value("none")}}, files);
    EXPECT_TRUE(messages(r.plan->at("x"), "error").empty()) << joined(messages(r.plan->at("x")));
    const std::string sh = generated(*r.plan)["apt1_01_gromacs_20261015-1432.sh"];
    EXPECT_TRUE(contains(sh, withAbsolute("$GMX grompp -f apt1_01_em_20261015-1432.mdp -c '/my data/sys.gro' -p '/my data/sys.top' ",
                                        {"/my data/sys.gro", "/my data/sys.top"})))
        << sh;
    EXPECT_TRUE(contains(sh, withAbsolute(" -p '/my data/sys.top' -o apt1_01_nvt_20261015-1432.tpr", {"/my data/sys.top"}))) << sh;
    for (const char* convert : {"parmed", "acpype"}) {
        Resolved amber = step("gromacs", Table{{"convert", Value(convert)}},
                              Table{{"topology", Value("/my data/sys.parm7")}, {"coordinates", Value("/my data/it's.rst7")}});
        const std::string text = generated(*amber.plan)["apt1_01_gromacs_20261015-1432.sh"];
        EXPECT_TRUE(contains(text, withAbsolute(" '/my data/sys.parm7' ", {"/my data/sys.parm7"}))) << text;
        EXPECT_TRUE(contains(text, withAbsolute(" '/my data/it'\"'\"'s.rst7' ", {"/my data/it"}))) << text;
    }
}

// The helpers run with the python3 of the machine, as the scripts run them (MDATK imports them).
TEST(GromacsHelpers, Amber2gmxPairTransfer) {  // test_amber2gmx_pair_transfer
    if (!program("python3")) {
        GTEST_SKIP() << "no python3 on PATH";
    }
    Resolved r = step("gromacs", {}, Table{{"topology", Value("/x.parm7")}, {"coordinates", Value("/x.rst7")}});
    const std::string helper = generated(*r.plan)["apt1_01_convert_20261015-1432.py"];
    ASSERT_FALSE(helper.empty());
    const std::string driver = std::string(kImportHelper) + R"py(
rad, eps = [1.0, 1.5, 0.0], [0.1, 0.2, 0.0]
nt = 3
pairs = {}
for i in range(nt):
    for j in range(i, nt):
        r, e = rad[i] + rad[j], (eps[i] * eps[j]) ** 0.5
        if (i, j) == (0, 2):
            r, e = 2.73, 0.01
        pairs[(i, j)] = (e * r ** 12, 2 * e * r ** 6)
order = list(pairs)
idx = [order.index((min(i, j), max(i, j))) + 1 for i in range(nt) for j in range(nt)]
data = {"POINTERS": [0, nt], "NONBONDED_PARM_INDEX": idx,
        "LENNARD_JONES_ACOEF": [pairs[k][0] for k in order], "LENNARD_JONES_BCOEF": [pairs[k][1] for k in order]}
found = helper.modified_pairs(data)
assert len(found) == 1 and found[0][:2] == (0, 2), found
assert approx(found[0][2], 2.73) and approx(found[0][3], 0.01), found
top = "[ defaults ]\n1 2 yes 0.5 0.8333\n\n[ atomtypes ]\nHO 0 1.0 0 A 0 0\n\n[ moleculetype ]\nX 3\n"
text, with_pairs = helper.insert_pair_sections(top, found, {0: ["HO", "HW"], 2: ["O2"]})
assert with_pairs
nb = text[text.index("[ nonbond_params ]"):text.index("[ moleculetype ]")]
assert nb.count("1  2.43215") == 4, nb
assert text.index("[ atomtypes ]") < text.index("[ nonbond_params ]") < text.index("[ pairtypes ]") < \
    text.index("[ moleculetype ]")
sigma = 2.73 / 2 ** (1 / 6) / 10
line = [ln for ln in text.splitlines() if ln.startswith("HO") and "O2" in ln]
assert approx(float(line[0].split()[3]), sigma) and approx(float(line[0].split()[4]), 0.04184), line
assert approx(float(line[1].split()[4]), 0.02092), line
assert helper.ALLOW_NBFIX_LOSS is False
print("ok")
)py";
    const Ran ran = runPython(TempDir(), driver, helper, "convert.py");
    EXPECT_EQ(ran.exitCode, 0) << ran.output;
    EXPECT_EQ(ran.output, "ok\n");
}

// WG-27: without ParmEd the conversion says how to install it (MDATK: an ImportError traceback)
TEST(GromacsHelpers, ConvertWithoutParmedGivesAdvice) {
    if (!program("python3")) {
        GTEST_SKIP() << "no python3 on PATH";
    }
    Resolved r = step("gromacs", {}, Table{{"topology", Value("/x.parm7")}, {"coordinates", Value("/x.rst7")}});
    const std::string helper = generated(*r.plan)["apt1_01_convert_20261015-1432.py"];
    ASSERT_FALSE(helper.empty());
    const std::string driver = R"py(import importlib.util
import sys

sys.modules["parmed"] = None  # import parmed raises ImportError, as on a machine without ParmEd
spec = importlib.util.spec_from_file_location("helper", sys.argv[1])
helper = importlib.util.module_from_spec(spec)
spec.loader.exec_module(helper)
sys.exit(helper.main(["a.parm7", "a.rst7", "a.top", "a.gro"]))
)py";
    const Ran ran = runPython(TempDir(), driver, helper, "convert.py");
    EXPECT_EQ(ran.exitCode, 1) << ran.output;
    EXPECT_EQ(ran.output.rfind("ERROR: the conversion needs ParmEd, which ", 0), 0u) << ran.output;
    EXPECT_NE(ran.output.find("install it (pip install parmed) or run this script in the AmberTools environment\n"),
              std::string::npos)
        << ran.output;
    EXPECT_EQ(ran.output.find("Traceback"), std::string::npos) << ran.output;
}

TEST(GromacsHelpers, GmxPosreInsertion) {  // test_gmx_posre_insertion
    if (!program("python3")) {
        GTEST_SKIP() << "no python3 on PATH";
    }
    Resolved r = step("gromacs", Table{{"posres_fc", Value(500.0)}},
                      Table{{"topology", Value("/x.parm7")}, {"coordinates", Value("/x.rst7")}}, "/tmp/mdatk-plan", {}, 4);
    const std::string helper = generated(*r.plan)["apt1_04_posre_20261015-1432.py"];
    ASSERT_FALSE(helper.empty());
    const std::string driver = std::string(kImportHelper) + R"py(
top = """[ moleculetype ]
; name nrexcl
system1   3

[ atoms ]
  1  P   1  G5  O5'  1 -0.6 16.0
  2  HO  1  G5  HO5' 1  0.4 1.0
  3  CT  2  A3  C1'  2  0.0 12.0

[ bonds ]
  1 2 1

[ moleculetype ]
WAT 2

[ atoms ]
  1 OW 1 WAT O 1 -0.8 16.0

[ system ]
x
"""
text, itps = helper.add_posres(top, "apt1_04_posre-{mol}.itp", 1000.0)
assert list(itps) == ["apt1_04_posre-system1.itp"], itps
body = itps["apt1_04_posre-system1.itp"]
assert "     1     1  1000.0" in body and "     3     1" in body and "     2     1" not in body, body
assert text.index('#include "apt1_04_posre-system1.itp"') < text.index("WAT 2")
assert helper.ITP_PATTERN == "apt1_04_posre-{mol}_20261015-1432.itp", helper.ITP_PATTERN
assert helper.FORCE == 500.0 and isinstance(helper.FORCE, float)
print("ok")
)py";
    const Ran ran = runPython(TempDir(), driver, helper, "posre.py");
    EXPECT_EQ(ran.exitCode, 0) << ran.output;
    EXPECT_EQ(ran.output, "ok\n");
}

// WG-21 (MDATK 0.1.0): L-DNA residues are nucleic acid; every name recognised before is recognised as
// before. Run on a whole topology through the helper's command line, as the GROMACS script runs it.
TEST(GromacsHelpers, PosreRestrainsLDna) {
    if (!program("python3")) {
        GTEST_SKIP() << "no python3 on PATH";
    }
    Resolved r = step("gromacs", {}, Table{{"topology", Value("/x.parm7")}, {"coordinates", Value("/x.rst7")}});
    const std::string helper = generated(*r.plan)["apt1_01_posre_20261015-1432.py"];
    const std::string driver = std::string(kImportHelper) + R"py(
nucleic = ["A", "G5", "C3", "UN", "RA", "RG5", "DA", "DT3", "DCN", "LA", "LU5", "LC3", "LGN",
           "LDA", "LDC", "LDG", "LDT", "LDA5", "LDT3", "LDCN", "LDG3", "lda", " LDT ",
           "CH", "CH5", "CHN", "0A", "0U3", "0DA", "0DT"]  # WG-26: data/sources/ccd's other nucleotides
other = ["WAT", "HOH", "MG", "Na+", "LYS", "LEU", "LD", "LDX", "DX", "L", "D", "N", "ALA", "GLY"]
bad = [n for n in nucleic if not helper.is_nucleic(n)] + [n for n in other if helper.is_nucleic(n)]
assert not bad, bad
print("ok")
)py";
    const Ran names = runPython(TempDir(), driver, helper, "posre.py");
    EXPECT_EQ(names.exitCode, 0) << names.output;
    EXPECT_EQ(names.output, "ok\n");

    // the helper's command line on an L-DNA strand: every heavy atom restrained
    TempDir tmp;
    writeFile(tmp / "posre.py", helper);
    writeFile(tmp / "sys.top", "[ moleculetype ]\nLDNA 3\n\n[ atoms ]\n"
                               "  1  OH  1  LDA5  O5'  1 -0.6 16.0\n"
                               "  2  HO  1  LDA5  H5T  1  0.4 1.0\n"
                               "  3  CT  2  LDT3  C1'  2  0.0 12.0\n\n[ system ]\nx\n");
    const Ran ran = run({*program("python3"), "-I", "-B", "posre.py", "sys.top"}, tmp.path());
    EXPECT_EQ(ran.exitCode, 0) << ran.output;
    EXPECT_EQ(ran.output, "wrote apt1_01_posre-LDNA_20261015-1432.itp (2 atoms)\n");
    const std::string itp = readFile(tmp / "apt1_01_posre-LDNA_20261015-1432.itp");
    EXPECT_TRUE(contains(itp, "     1     1  1000.0  1000.0  1000.0\n     3     1  1000.0  1000.0  1000.0\n")) << itp;
    EXPECT_TRUE(contains(readFile(tmp / "sys.top"), "#ifdef POSRES\n#include \"apt1_01_posre-LDNA_20261015-1432.itp\"\n"));
    // WG-26: the .itp names MDBridge
    EXPECT_EQ(itp.rfind("; position restraints on nucleic-acid heavy atoms (written by MDBridge)\n", 0), 0u) << itp;
}

// ---- VMD --------------------------------------------------------------------------------------------------

TEST(Vmd, ScriptUsesGroups) {  // test_vmd_script_uses_groups
    TempDir tmp;
    Resolved r = step("vmd", Table{{"render", Value("movie")}},
                      Table{{"topology", Value("/d/dry.parm7")}, {"trajectory", Value("/d/a.nc;/d/b.nc")}},
                      core::pathToUtf8(tmp.path()), projectGroups(), 6);
    auto out = generated(*r.plan);
    const std::string& tcl = out["apt1_06_vmd_20261015-1432.tcl"];
    EXPECT_TRUE(contains(tcl, withAbsolute("mol new {/d/dry.parm7} type parm7 waitfor all", {"/d/dry.parm7"})));
    EXPECT_TRUE(contains(tcl, withAbsolute("mol addfile {/d/b.nc} type netcdf first 0 last -1 step 1 waitfor all", {"/d/b.nc"})));
    EXPECT_TRUE(contains(tcl, "color change rgb 23 0.165 0.471 0.839 ;# Aptamer"));
    EXPECT_TRUE(contains(tcl, "mol selection {resid 13 to 24}"));
    EXPECT_TRUE(contains(tcl, "render TachyonInternal"));
    EXPECT_TRUE(contains(tcl, "measure fit"));
    const std::string& sh = out["apt1_06_vmd_20261015-1432.sh"];
    EXPECT_TRUE(contains(sh, "vmd -dispdev text -e apt1_06_vmd_20261015-1432.tcl"));
    EXPECT_TRUE(contains(sh, "-c:v libx264"));
}

// residue_selection: ranges and numbers; chain qualifiers kept (GV-02, MDATK 0.0.10: 0.0.4.1 dropped
// them, so a group of chain A coloured the same numbers of every chain); a part that is not a number or
// range leaves the group out
TEST(Vmd, ResidueSelectionsOfGroups) {
    std::vector<core::ResidueGroup> groups;
    for (const auto& [name, residues] : std::vector<std::pair<std::string, std::string>>{
             {"one", "1-12, 20, A:30-40"}, {"neg", "-3--1,B:x:5"}, {"bad", "1-"}, {"letters", "A"}, {"empty", " , "},
             {"chain", "A:1-12"}, {"chains", "B:1:4 A:7, B:9"}, {"digits", "\xd9\xa1-\xd9\xa2"}}) {
        core::ResidueGroup g;
        g.name = name;
        g.residues = residues;
        g.color = "#000000";
        groups.push_back(g);
    }
    Resolved r = step("vmd", {}, Table{{"topology", Value("/d/dry.parm7")}}, "/tmp/mdatk-plan", groups);
    const std::string tcl = generated(*r.plan)["apt1_01_vmd_20261015-1432.tcl"];
    EXPECT_TRUE(contains(tcl, "mol selection {(resid 1 to 12 20) or (chain A and resid 30 to 40)}\n")) << tcl;
    EXPECT_TRUE(contains(tcl, "mol selection {resid -3 to -1 5}\n")) << tcl;
    EXPECT_TRUE(contains(tcl, "mol selection {chain A and resid 1 to 12}\n")) << tcl;
    EXPECT_TRUE(contains(tcl, "mol selection {(chain B and resid 1 to 4 9) or (chain A and resid 7)}\n")) << tcl;
    EXPECT_TRUE(contains(tcl, ";# chains\n\n")) << tcl;  // four groups drawn, the others left out
    EXPECT_FALSE(contains(tcl, "ColorID 27")) << tcl;
}

// GV-01: a residue-group colour that is not #rrggbb is grey (MDATK: grey for a wrong length, a
// Python ValueError for other text, which stopped the step's files)
TEST(Vmd, GroupColoursThatAreNotHexAreGrey) {
    std::vector<core::ResidueGroup> groups;
    for (const auto& [color, residues] : std::vector<std::pair<std::string, std::string>>{
             {"#2a78d6", "1"}, {"#abc", "2"}, {"red", "3"}, {"#zz0000", "4"}, {"", "5"}, {"##FF8000", "6"}}) {
        core::ResidueGroup g;
        g.name = "g" + residues;
        g.residues = residues;
        g.color = color;
        groups.push_back(g);
    }
    Resolved r = step("vmd", {}, Table{{"topology", Value("/d/dry.parm7")}}, "/tmp/mdatk-plan", groups);
    const std::string tcl = generated(*r.plan)["apt1_01_vmd_20261015-1432.tcl"];
    EXPECT_TRUE(contains(tcl, "color change rgb 23 0.165 0.471 0.839 ;# g1\n"
                              "color change rgb 24 0.500 0.500 0.500 ;# g2\n"
                              "color change rgb 25 0.500 0.500 0.500 ;# g3\n"
                              "color change rgb 26 0.500 0.500 0.500 ;# g4\n"
                              "color change rgb 27 0.533 0.533 0.533 ;# g5\n"
                              "color change rgb 28 1.000 0.502 0.000 ;# g6\n"))
        << tcl;
}

// WG-09 (MDATK 0.1.0): a movie is made of this run's frames only. The script runs with a stand-in vmd
// that renders two frames and an ffmpeg that lists the frames it joins.
TEST(Vmd, MovieRemovesTheFramesOfAnEarlierRun) {
    if (!program("bash")) {
        GTEST_SKIP() << "no bash";
    }
    TempDir tmp;
    const std::string root = core::pathToUtf8(tmp / "plan");
    Resolved r = step("vmd", Table{{"render", Value("movie")}},
                      Table{{"topology", Value("/d/dry.parm7")}, {"trajectory", Value("/d/a.nc")}}, root);
    ASSERT_TRUE(r.plan->write().skipped.empty());
    const fs::path folder = tmp / "plan" / "01_vmd";
    fs::create_directories(folder / "frames");
    writeFile(folder / "frames" / "frame.00007.tga", "old");  // an earlier run with more frames
    const fs::path bin = tmp / "bin";
    fs::create_directories(bin);
    writeFile(bin / "vmd", "#!/bin/bash\nmkdir -p frames\necho new > frames/frame.00000.tga\necho new > frames/frame.00001.tga\n");
    writeFile(bin / "ffmpeg", "#!/bin/bash\nls frames > \"${@: -1}\"\n");
    fs::permissions(bin / "vmd", fs::perms::owner_all);
    fs::permissions(bin / "ffmpeg", fs::perms::owner_all);
    auto env = process::childEnvironment();
    for (auto& [name, value] : env) {
        if (name == "PATH") {
            value = core::pathToUtf8(bin) + ":" + value;
        }
    }
    const Ran ran = run({*program("bash"), "apt1_01_vmd_20261015-1432.sh"}, folder, env);
    EXPECT_EQ(ran.exitCode, 0) << ran.output;
    EXPECT_EQ(readFile(folder / "apt1_01_movie_20261015-1432.mp4"), "frame.00000.tga\nframe.00001.tga\n");
}

// ---- every script of these step types passes bash -n, every helper py_compile ----------------------------

TEST(GromacsVmd, GeneratedScriptsPassSyntaxChecks) {  // test_all_generated_scripts_pass_bash_syntax_check
    if (!program("bash") || !program("python3")) {
        GTEST_SKIP() << "needs bash and python3";
    }
    const Table amber{{"topology", Value("/x.parm7")}, {"coordinates", Value("/x.rst7")}};
    const Table gromacs{{"topology", Value("/x y/sys.top")}, {"coordinates", Value("/x y/sys.gro")}};
    const Table vmd{{"topology", Value("/d/dry.parm7")}, {"trajectory", Value("/d/a.nc")}};
    const std::vector<std::tuple<std::string, Table, Table>> variants{
        {"gromacs", Table{}, amber},
        {"gromacs",
         Table{{"convert", Value("acpype")}, {"gmx_version", Value("2023")}, {"ntomp", Value(4)},
               {"extra_mdrun", Value("-pin on")}, {"separate_production", Value(false)}, {"conda_env", Value("gmx")},
               {"env_setup", Value("module load cuda")}},
         amber},
        {"gromacs", Table{{"convert", Value("none")}}, gromacs},
        {"vmd", Table{{"render", Value("movie")}, {"extra_tcl", Value("rotate y by 90\n")}}, vmd},
        {"vmd", Table{{"render", Value("snapshot")}, {"renderer", Value("snapshot")}}, vmd},
        {"vmd", Table{}, vmd}};
    int scripts = 0;
    int helpers = 0;
    for (const auto& [tool, settings, inputs] : variants) {
        TempDir tmp;
        Resolved r = step(tool, settings, inputs, core::pathToUtf8(tmp.path()), projectGroups());
        const wf::WriteReport report = r.plan->write();
        EXPECT_TRUE(report.skipped.empty());
        for (const std::string& path : report.written) {
            const std::string ext = fs::path(core::pathFromUtf8(path)).extension().string();
            if (ext == ".sh") {
                const Ran ran = run({*program("bash"), "-n", path});
                EXPECT_EQ(ran.exitCode, 0) << path << "\n" << ran.output;
                ++scripts;
            } else if (ext == ".py") {
                const Ran ran = run({*program("python3"), "-I", "-B", "-c",
                                     "import sys; compile(open(sys.argv[1]).read(), sys.argv[1], 'exec')", path});
                EXPECT_EQ(ran.exitCode, 0) << path << "\n" << ran.output;
                ++helpers;
            }
        }
    }
    EXPECT_EQ(scripts, 14);  // the step scripts (6), the production scripts (2) and the masters (6)
    EXPECT_EQ(helpers, 3);   // convert.py and posre.py, posre.py (acpype)
}

}  // namespace
