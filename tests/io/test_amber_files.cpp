// The Amber file layer (src/io/amber_*.cpp; milestone 8 W0-D): OFF libraries and parameter files as text,
// and MDATK's cp-lib.py / tip4p2005.py (cp_retype, tip4p2005) in C++, against MDATK's functions run on
// synthetic AmberTools files (tests/parity/make_amber_cases.py, tests/data/amber), with the constants
// checked against data/sources/nbfix. AmberToolsFiles.* runs on a real AmberTools installation when
// MDBRIDGE_TEST_AMBERHOME (or MDATK's MDATK_TEST_AMBERHOME) names one, as MDATK's
// test_cp_retype_helper_on_ambertools does; otherwise it is skipped.
#include <gtest/gtest.h>

#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "amber_cases.hpp"
#include "mdbridge/core/errors.hpp"
#include "mdbridge/io/amber_helpers.hpp"
#include "mdbridge/io/amber_off.hpp"
#include "mdbridge/io/amber_parm.hpp"
#include "test_support.hpp"

namespace mdbridge {
namespace {

namespace fs = std::filesystem;
namespace amber = io::amber;

// ---- the OFF and parameter-file layer ----------------------------------------------------------------

TEST(AmberOff, SectionsFieldsAndQuotedRows) {
    const std::string text = "before the index\n!!index array str\n \"A\"\n!entry.A.unit.atoms table  str name\n"
                             " \"OP1\" \"O2\" 0 1 131072 2 8 -0.776000\r\n!entry.A.unit.atomspertinfo table\n";
    const std::vector<amber::OffSection> sections = amber::offSections(text);
    ASSERT_EQ(sections.size(), 3u);
    EXPECT_EQ(sections[0].header, "!!index array str");
    EXPECT_EQ(sections[0].lines, std::vector<std::string>{" \"A\""});
    EXPECT_EQ(amber::offHeaderWord(sections[1].header), "!entry.A.unit.atoms");
    EXPECT_EQ(amber::offField(sections[1].header), "atoms");
    EXPECT_EQ(amber::offField("!!index array str"), "!!index");
    EXPECT_TRUE(amber::offIsAtomTable(sections[1].header));
    EXPECT_TRUE(amber::offIsAtomTable(sections[2].header));
    EXPECT_FALSE(amber::offIsAtomTable("!entry.A.unit.positions table  dbl x"));
    const std::vector<std::string> parts = amber::offSplitQuoted(sections[1].lines[0]);
    ASSERT_EQ(parts.size(), 5u);
    EXPECT_EQ(parts[1], "OP1");
    EXPECT_EQ(parts[3], "O2");
    EXPECT_EQ(amber::offJoinQuoted(parts), sections[1].lines[0]);
    EXPECT_EQ(amber::offText(sections), "!!index array str\n \"A\"\n!entry.A.unit.atoms table  str name\n"
                                        " \"OP1\" \"O2\" 0 1 131072 2 8 -0.776000\n!entry.A.unit.atomspertinfo table\n");
}

TEST(AmberParm, TermColumnsAndGroups) {
    EXPECT_EQ(amber::termTypes("OS-P   230.0    1.610", amber::TermKind::Bond), (std::vector<std::string>{"OS", "P"}));
    EXPECT_EQ(amber::termTypes("X -CT-OS-X    3    1.15", amber::TermKind::Dihedral),
              (std::vector<std::string>{"X", "CT", "OS", "X"}));
    EXPECT_EQ(amber::termKey({"OR", "P"}), "OR-P ");
    EXPECT_EQ(amber::termKey({"X", "CT", "OR", "X"}), "X -CT-OR-X ");
    EXPECT_EQ(amber::termKeyWidth(amber::TermKind::Angle), 8u);
    EXPECT_EQ(amber::termSectionName(amber::TermKind::Improper), "IMPROPER");
    const std::vector<std::string> lines{"OS-P -OS-CT   1    0.25    0.0   -3.", "OS-P -OS-CT   1    1.20    0.0    2.",
                                         "CT-OS-CT-OS   1    0.10    0.0    1.", "OS-P -OS-CT   1    9.99    0.0    1."};
    const std::vector<amber::TermGroup> dihedrals = amber::groupTerms(lines, amber::TermKind::Dihedral);
    ASSERT_EQ(dihedrals.size(), 3u);  // only consecutive lines with the same types belong together
    EXPECT_EQ(dihedrals[0].lines.size(), 2u);
    EXPECT_EQ(amber::groupTerms(lines, amber::TermKind::Improper).size(), 4u);
}

TEST(AmberParm, BlocksOfAParmFile) {
    const std::string text = "title\nC  12.01\nO2 16.00\n\nC   H   O2\nC -O2  656.0    1.250\n  \nC -C -O2  70.0  117.0\n\n"
                             "X -C -O2-X    2    5.40   180.0   2.\n\n\nX -O2-C -O2  10.5  180.  2.\n\nMOD4      RE\nEND\n";
    const amber::ParmBlocks blocks = amber::readParmBlocks(text);
    EXPECT_EQ(blocks.mass, (std::vector<std::string>{"C  12.01", "O2 16.00"}));
    EXPECT_EQ(blocks.hydrophilic, "C   H   O2");
    EXPECT_EQ(blocks.bond, std::vector<std::string>{"C -O2  656.0    1.250"});
    EXPECT_EQ(blocks.terms(amber::TermKind::Angle), std::vector<std::string>{"C -C -O2  70.0  117.0"});
    EXPECT_EQ(blocks.dihedral.size(), 1u);
    EXPECT_EQ(blocks.improper.size(), 1u);
    ASSERT_EQ(blocks.rest.size(), 1u);
    EXPECT_EQ(blocks.rest[0], (std::vector<std::string>{"MOD4      RE", "END"}));
    // AM-04: too few blocks are named (MDATK: "list index out of range")
    try {
        amber::readParmBlocks("title\nC  12.01\n\nC   H\nC -C  1.0  1.0\n");
        FAIL() << "no error";
    } catch (const core::ValueError& error) {
        EXPECT_STREQ(error.what(), "parm10.dat: 2 of the blocks MASS, BOND, ANGLE, DIHE and IMPROPER (separated by "
                                   "blank lines) found; not an Amber parm*.dat file");
    }
    EXPECT_THROW(amber::readParmBlocks(""), core::ValueError);
}

// ---- the published numbers: data/sources/nbfix ------------------------------------------------------

std::vector<std::map<std::string, std::string>> tsv(const fs::path& path) {
    std::istringstream in(test::readFile(path));
    std::vector<std::map<std::string, std::string>> rows;
    std::vector<std::string> header;
    for (std::string line; std::getline(in, line);) {
        std::vector<std::string> cells;
        std::istringstream fields(line);
        for (std::string cell; std::getline(fields, cell, '\t');) {
            cells.push_back(cell);
        }
        if (header.empty()) {
            header = cells;
            continue;
        }
        std::map<std::string, std::string> row;
        for (std::size_t i = 0; i < header.size() && i < cells.size(); ++i) {
            row[header[i]] = cells[i];
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

TEST(AmberConstants, CpTypesAreTheSources) {
    const auto rows = tsv(fs::path(MDBRIDGE_SOURCE_DIR) / "data" / "sources" / "nbfix" / "cp_types.tsv");
    const auto types = amber::cp::cpTypes();
    ASSERT_EQ(rows.size(), types.size());
    for (std::size_t i = 0; i < rows.size(); ++i) {
        SCOPED_TRACE(rows[i].at("type"));
        EXPECT_EQ(types[i].type, rows[i].at("type"));
        EXPECT_EQ(types[i].replaces, rows[i].at("replaces"));
        EXPECT_EQ(types[i].rminHalf, std::stod(rows[i].at("rmin_half_angstrom")));
        EXPECT_EQ(types[i].epsilon, std::stod(rows[i].at("epsilon_kcal_per_mol")));
        EXPECT_EQ(types[i].mass, rows[i].at("mass"));
        EXPECT_EQ(types[i].polarizability, rows[i].at("polarizability"));
    }
}

TEST(AmberConstants, Tip4p2005IsTheSource) {
    const auto rows = tsv(fs::path(MDBRIDGE_SOURCE_DIR) / "data" / "sources" / "nbfix" / "tip4p2005.tsv");
    const amber::tip4p2005::Model& m = amber::tip4p2005::model();
    const std::map<std::string, double> ours{{"epsilon_over_k", m.epsilonOverK}, {"sigma", m.sigma},
                                             {"q_h", m.chargeH},                 {"d_om", m.distanceOM},
                                             {"r_oh", m.distanceOH},             {"hoh_angle", m.angleHOH},
                                             {"gas_constant", m.gasConstant}};
    ASSERT_EQ(rows.size(), ours.size());
    for (const auto& row : rows) {
        SCOPED_TRACE(row.at("parameter"));
        EXPECT_EQ(ours.at(row.at("parameter")), std::stod(row.at("value")));
    }
}

// ---- MDATK's helpers on the synthetic files ----------------------------------------------------------

TEST(AmberHelpers, PolTableAsMdatk) {
    // MDATK's test_amber_1264_with_cp_library_and_two_pass_ranges
    const std::string pol = amber::cp::polTable("O2    0.569    x\nOS    0.637    y\n");
    EXPECT_NE(pol.find("OP    0.569"), std::string::npos);
    EXPECT_NE(pol.find("OR    0.637"), std::string::npos);
    const core::Value& cases = *test::amber::cases().find("pol_table");
    ASSERT_GT(cases.size(), 10u);
    for (const core::Value& c : *cases.get<core::Array>()) {
        const std::string input = c.find("input")->stringOr();
        EXPECT_EQ(amber::cp::polTable(input), c.find("output")->stringOr()) << input;
    }
}

TEST(AmberHelpers, MatchMdatk) {
    const std::vector<test::amber::Case> all = test::amber::amberCases();
    ASSERT_GE(all.size(), 40u);
    for (const test::amber::Case& c : all) {
        test::amber::checkCase(c, [](const std::string& command, const std::vector<std::string>& args) {
            const amber::HelperRun run = command == "cp-lib" ? amber::cp::run(args.at(0), args.at(1))
                                                             : amber::tip4p2005::run(args.at(0), args.at(1));
            return std::pair<int, std::string>(run.status, run.messages);
        });
    }
}

TEST(AmberHelpers, WrittenFilesAreListed) {
    test::TempDir tmp;
    const std::string out = test::amber::generic(tmp.path() / "out");
    const amber::HelperRun run = amber::cp::run(test::amber::generic(test::amber::kAmberData / "fixtures" / "full"), out);
    ASSERT_EQ(run.status, 0) << run.messages;
    EXPECT_EQ(run.written, (std::vector<std::string>{out + "/RNA_CP.lib", out + "/frcmod.cp", out + "/lj_1264_pol_cp.dat"}));
    EXPECT_EQ(amber::cp::amberFiles().size(), 3u);
    EXPECT_EQ(amber::tip4p2005::amberFiles(), std::vector<std::string>{"dat/leap/lib/tip4pewbox.off"});
    EXPECT_EQ(amber::tip4p2005::boxPath("x.off"), "x.off");
}

TEST(AmberHelpers, Tip4p2005Frcmod) {
    const std::string frcmod = amber::tip4p2005::frcmodText();
    EXPECT_NE(frcmod.find("OW-EP   553.000   0.1546\n"), std::string::npos);
    EXPECT_NE(frcmod.find("HW-HW   553.0     1.5139\n"), std::string::npos);
    EXPECT_NE(frcmod.find("  OW       1.772873  0.185207\n"), std::string::npos);
}

// ---- a real AmberTools installation (optional) -------------------------------------------------------

std::string amberhome() {
    for (const char* name : {"MDBRIDGE_TEST_AMBERHOME", "MDATK_TEST_AMBERHOME"}) {
        if (const char* value = std::getenv(name); value && *value) {
            return value;
        }
    }
    return {};
}

TEST(AmberToolsFiles, CpRetypeHelperOnAmberTools) {
    // MDATK's test_cp_retype_helper_on_ambertools
    const std::string home = amberhome();
    if (home.empty() || !fs::is_regular_file(fs::path(home) / "dat" / "leap" / "lib" / "RNA.lib")) {
        GTEST_SKIP() << "AmberTools data not available (set MDBRIDGE_TEST_AMBERHOME)";
    }
    test::TempDir tmp;
    const amber::HelperRun run = amber::cp::run(home, test::amber::generic(tmp.path()));
    ASSERT_EQ(run.status, 0) << run.messages;
    const std::string text = test::readFile(tmp / "RNA_CP.lib");
    EXPECT_NE(text.find("\"OP1\" \"OP\""), std::string::npos);
    EXPECT_NE(text.find("\"O5'\" \"OR\""), std::string::npos);
    EXPECT_NE(text.find("\"O4'\" \"OS\""), std::string::npos);
    EXPECT_NE(text.find("\"O5'\" \"OH\""), std::string::npos);  // 5'-terminal hydroxyl untouched
    const std::string frc = test::readFile(tmp / "frcmod.cp");
    EXPECT_NE(frc.find("OP-P   525.0    1.480"), std::string::npos);
    EXPECT_NE(frc.find("OR-P   230.0    1.610"), std::string::npos);
    EXPECT_NE(frc.find("  OP       1.7493  0.2100"), std::string::npos);
    EXPECT_NE(frc.find("  OR       1.7718  0.1700"), std::string::npos);
}

TEST(AmberToolsFiles, Tip4p2005OnAmberTools) {
    const std::string home = amberhome();
    if (home.empty() || !fs::is_regular_file(fs::path(home) / "dat" / "leap" / "lib" / "tip4pewbox.off")) {
        GTEST_SKIP() << "AmberTools data not available (set MDBRIDGE_TEST_AMBERHOME)";
    }
    test::TempDir tmp;
    const amber::HelperRun run = amber::tip4p2005::run(home, test::amber::generic(tmp.path()));
    ASSERT_EQ(run.status, 0) << run.messages;
    const std::string box = test::readFile(tmp / "tip4p2005box.off");
    EXPECT_EQ(box.rfind("!!index array str\n \"TIP4P2005BOX\"\n \"TIP4P2005\"\n", 0), 0u);
    EXPECT_NE(box.find(" \"H1\" \"HW\" 0 1 131072 2 1 0.556400\n"), std::string::npos);
    EXPECT_NE(box.find(" \"EPW\" \"EP\" 0 1 131072 4 0 -1.112800\n"), std::string::npos);
}

}  // namespace
}  // namespace mdbridge
