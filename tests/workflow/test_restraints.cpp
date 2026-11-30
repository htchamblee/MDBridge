// The helix restraints' core (src/workflow/restraints.cpp; milestone 8 W0-B): WG-23's base letters
// (MDATK 0.0.16 helix_dist.base_letter / same_base) and the pairs file of `workflow restraints --pairs`
// (D7): its writer, its reader and their messages. The command and the generated cases of
// tests/data/restraints are in tests/cli/test_restraints_command.cpp; the restraints of the Amber step
// in test_amber.cpp.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "../core/test_support.hpp"
#include "mdbridge/core/errors.hpp"
#include "mdbridge/workflow/restraints.hpp"
#include "mdbridge/workflow/rna.hpp"

namespace {

namespace rs = mdbridge::workflow::restraints;
namespace rna = mdbridge::workflow::rna;
using mdbridge::test::kData;

TEST(RestraintsWg23, BaseLettersOfRnaDnaAndLDna) {
    for (const auto& [label, letter] : std::vector<std::pair<std::string, std::string>>{
             // RNA as before (MDATK 0.0.4.1)
             {"G", "G"}, {"G5", "G"}, {"G3", "G"}, {"RG", "G"}, {"LG", "G"}, {"GN", "G"}, {"LU3", "U"}, {" c ", "C"},
             {"N", "N"}, {"WAT", "WAT"}, {"RN", "R"}, {"MG", "MG"},
             // DNA: T stays T
             {"DA5", "A"}, {"DT", "T"}, {"DT3", "T"}, {"DGN", "G"}, {"dc", "C"},
             // L-DNA: 0.0.4.1 gave DG for LDG (one prefix); every prefix goes (0.0.16)
             {"LDG", "G"}, {"LDG5", "G"}, {"LDA3", "A"}, {"LDTN", "T"}, {"LDC", "C"}}) {
        EXPECT_EQ(rs::baseLetter(label), letter) << label;
    }
}

TEST(RestraintsWg23, SameBaseMatchesTWithU) {
    EXPECT_TRUE(rs::sameBase("T", "U"));
    EXPECT_TRUE(rs::sameBase("U", "T"));
    EXPECT_TRUE(rs::sameBase("G", "G"));
    EXPECT_FALSE(rs::sameBase("G", "C"));
    EXPECT_FALSE(rs::sameBase("TT", "U"));
    EXPECT_FALSE(rs::sameBase("MG", "G"));
}

// A DNA topology's A·T pairs are restrained (0.0.4.1: "residue 14 is DT in the topology but the
// secondary structure expects U")
TEST(RestraintsWg23, DnaTopology) {
    const rs::Parm7Names names = rs::readParm7Names((kData / "restraints" / "topologies" / "dna.parm7").string());
    const rna::Model model = rna::buildModel("GCATGCAT ATGCATGC", "(((((((( ))))))))");
    const auto [pairs, issues] = rs::restraintPairs(model, rs::Settings{});
    EXPECT_TRUE(issues.empty());
    ASSERT_EQ(pairs.size(), 8u);
    EXPECT_EQ(pairs[2], (rna::TypedPair{3, 14, "AU"}));
    const std::string text = rs::restraintText(names, pairs, rs::restraintWindow(rs::Settings{}), 0);
    EXPECT_NE(text.find("# 3 N1 -- 14 N3\n"), std::string::npos) << text;
    EXPECT_NE(text.find("# 3 N6 -- 14 O4\n"), std::string::npos) << text;
}

// ---- the pairs file --------------------------------------------------------------------------------------------

rs::Settings window(double r1, double r2, double r3, double r4, double rk2, double rk3, std::int64_t offset) {
    rs::Settings s;
    s.r1 = r1, s.r2 = r2, s.r3 = r3, s.r4 = r4, s.rk2 = rk2, s.rk3 = rk3, s.offset = offset;
    return s;
}

TEST(RestraintsPairsFile, WriterLayout) {
    const std::vector<rna::TypedPair> pairs{{1, 12, "GC"}, {2, 11, "GU"}, {3, 10, "AU"}};
    EXPECT_EQ(rs::pairsFileText(pairs, rs::Settings{}, "typed secondary structure"),
              "# Helix restraint pairs: mdbridge workflow restraints --top TOPOLOGY --pairs THIS_FILE -o OUTPUT.dist\n"
              "# Pairs come from: typed secondary structure\n"
              "format 1\n"
              "r 2.3 2.7 3.2 3.7\n"
              "rk 10.0 10.0\n"
              "offset 0\n"
              "pair 1 12 GC\n"
              "pair 2 11 GU\n"
              "pair 3 10 AU\n");
    // no source: no second comment; a source's line breaks become spaces
    EXPECT_EQ(rs::pairsFileText({}, window(1, 2, 3, 4, 5, 6, -3)),
              "# Helix restraint pairs: mdbridge workflow restraints --top TOPOLOGY --pairs THIS_FILE -o OUTPUT.dist\n"
              "format 1\nr 1.0 2.0 3.0 4.0\nrk 5.0 6.0\noffset -3\n");
    EXPECT_NE(rs::pairsFileText({}, rs::Settings{}, "a\nb\rc").find("# Pairs come from: a b c\n"), std::string::npos);
}

// Every number reads back as itself, so the window is the plan's to the last digit
TEST(RestraintsPairsFile, RoundTrip) {
    const std::vector<rna::TypedPair> pairs{{1, 24, "GC"}, {2, 23, "CG"}, {3, 22, "AU"}, {4, 21, "UA"}, {5, 20, "GU"},
                                            {6, 19, "UG"}};
    for (const rs::Settings& s : {rs::Settings{}, window(1e-05, 0.1 + 0.2, 1e+16, 1.7976931348623157e308, 0.0, -0.0, 7),
                                  window(2.25, 3.125, 3.1415926535897931, 4.0, 1e-300, 5e-324, -999999999),
                                  window(-1.5, -1.0, 0.0, 1.0, 32.0, 0.5, 999999999)}) {
        const std::string text = rs::pairsFileText(pairs, s, "x");
        const rs::PairsFile back = rs::parsePairsFile(text, "p.pairs");
        EXPECT_EQ(back.pairs, pairs);
        EXPECT_EQ(back.settings.r1, s.r1);
        EXPECT_EQ(back.settings.r2, s.r2);
        EXPECT_EQ(back.settings.r3, s.r3);
        EXPECT_EQ(back.settings.r4, s.r4);
        EXPECT_EQ(back.settings.rk2, s.rk2);
        EXPECT_EQ(back.settings.rk3, s.rk3);
        EXPECT_EQ(back.settings.offset, s.offset);
        EXPECT_EQ(rs::restraintWindow(back.settings), rs::restraintWindow(s));
        EXPECT_EQ(rs::pairsFileText(back.pairs, back.settings, "x"), text);
    }
}

TEST(RestraintsPairsFile, ReaderTakesCommentsBlankLinesTabsCrLfAndABom) {
    const rs::PairsFile f = rs::parsePairsFile("\xEF\xBB\xBF# a comment\r\n\r\n  # another\r\nformat\t1\r\noffset  2\r\n"
                                               "pair 3 9 CG\r\nrk 1 2\r\n\tr 1 2 3 4   \r\npair 4 8 UG",
                                               "p.pairs");
    EXPECT_EQ(f.pairs, (std::vector<rna::TypedPair>{{3, 9, "CG"}, {4, 8, "UG"}}));
    EXPECT_EQ(rs::restraintWindow(f.settings), "r1=1.0, r2=2.0, r3=3.0, r4=4.0, rk2=1.0, rk3=2.0,");
    EXPECT_EQ(f.settings.offset, 2);
    EXPECT_EQ(rs::parsePairsFile("format 1\nr 1 2 3 4\nrk 1 2\noffset +0\n", "p").pairs.size(), 0u);
}

TEST(RestraintsPairsFile, ReaderMessages) {
    const std::string head = "format 1\nr 2.3 2.7 3.2 3.7\nrk 10.0 10.0\noffset 0\n";
    for (const auto& [content, message] : std::vector<std::pair<std::string, std::string>>{
             {"", "p.pairs: not a pairs file (no 'format 1' record)"},
             {"# only a comment\n\n", "p.pairs: not a pairs file (no 'format 1' record)"},
             {"r 1 2 3 4\n", "p.pairs:1: the first record must be 'format 1', not 'r'"},
             {"format 2\n", "p.pairs:1: format '2' is not known (this program reads format 1)"},
             {"format\n", "p.pairs:1: format takes the format's version (1), got 0 values"},
             {"format 1\nformat 1\n", "p.pairs:2: format is given twice (first on line 1)"},
             {"format 1\nr 1 2 3\n", "p.pairs:2: r takes 4 numbers (R1 R2 R3 R4), got 3 values"},
             {"format 1\nrk 1\n", "p.pairs:2: rk takes 2 numbers (RK2 RK3), got 1 value"},
             {"format 1\nr 1 2 x 4\n", "p.pairs:2: 'x' is not a number"},
             {"format 1\nr 1 2 nan 4\n", "p.pairs:2: 'nan' is not a finite number"},
             {"format 1\nrk inf 4\n", "p.pairs:2: 'inf' is not a finite number"},
             {"format 1\noffset 1.5\n", "p.pairs:2: offset '1.5' is not a whole number of at most 9 digits"},
             {"format 1\noffset 1234567890\n", "p.pairs:2: offset '1234567890' is not a whole number of at most 9 digits"},
             {"format 1\noffset 1\n\noffset 2\n", "p.pairs:4: offset is given twice (first on line 2)"},
             {head + "pair 1 2\n", "p.pairs:5: pair takes I J TYPE, got 2 values"},
             {head + "pair 0 2 GC\n", "p.pairs:5: '0' is not a sequence position (1, 2, ... up to 9 digits)"},
             {head + "pair 1 -2 GC\n", "p.pairs:5: '-2' is not a sequence position (1, 2, ... up to 9 digits)"},
             {head + "pair 3 3 GC\n", "p.pairs:5: position 3 cannot pair with itself"},
             {head + "pair 1 2 GA\n", "p.pairs:5: pair type 'GA' cannot be restrained (GC, CG, AU, UA, GU, UG)"},
             {head + "pair 1 2 gc\n", "p.pairs:5: pair type 'gc' cannot be restrained (GC, CG, AU, UA, GU, UG)"},
             {head + "wobble 1\n", "p.pairs:5: unknown record 'wobble' (format, r, rk, offset, pair)"},
             {"format 1\nrk 1 2\noffset 0\n", "p.pairs: the 'r' record is missing"},
             {"format 1\nr 1 2 3 4\noffset 0\n", "p.pairs: the 'rk' record is missing"},
             {"format 1\nr 1 2 3 4\nrk 1 2\n", "p.pairs: the 'offset' record is missing"}}) {
        try {
            rs::parsePairsFile(content, "p.pairs");
            ADD_FAILURE() << "no error for " << content;
        } catch (const mdbridge::core::ValueError& e) {
            EXPECT_EQ(std::string(e.what()), message) << content;
        }
    }
    EXPECT_THROW(rs::readPairsFile("/no/such/file.pairs"), std::filesystem::filesystem_error);
}

// The writer refuses what the reader would not take back
TEST(RestraintsPairsFile, WriterRefusesWhatCannotBeReadBack) {
    const auto message = [](const std::vector<rna::TypedPair>& pairs, const rs::Settings& s) {
        try {
            rs::pairsFileText(pairs, s);
        } catch (const mdbridge::core::ValueError& e) {
            return std::string(e.what());
        }
        return std::string("no error");
    };
    EXPECT_EQ(message({}, window(std::nan(""), 2, 3, 4, 5, 6, 0)), "r1: expected a finite number, got nan");
    EXPECT_EQ(message({}, window(1, 2, 3, 4, 5, std::numeric_limits<double>::infinity(), 0)),
              "rk3: expected a finite number, got inf");
    EXPECT_EQ(message({}, window(1, 2, 3, 4, 5, 6, 1000000000)), "offset 1000000000 is out of range (at most 9 digits)");
    EXPECT_EQ(message({{1, 1, "GC"}}, rs::Settings{}), "pair 1 1: positions must be two different numbers from 1 to 999999999");
    EXPECT_EQ(message({{0, 4, "GC"}}, rs::Settings{}), "pair 0 4: positions must be two different numbers from 1 to 999999999");
    EXPECT_EQ(message({{1, 4, "GA"}}, rs::Settings{}), "pair 1 4: type 'GA' cannot be restrained (GC, CG, AU, UA, GU, UG)");
}

TEST(RestraintsPairsFile, IssuesOfThePairsAndWindow) {
    std::vector<mdbridge::workflow::Issue> issues = rs::restraintIssues({}, window(3, 2, 1, 0, 1, 1, 0));
    ASSERT_EQ(issues.size(), 2u);
    EXPECT_EQ(issues[0].level, "warning");
    EXPECT_EQ(issues[0].message, rs::kNoRestrainablePairs);
    EXPECT_EQ(issues[1].level, "error");
    EXPECT_EQ(issues[1].message, "restraint distances must satisfy r1 ≤ r2 ≤ r3 ≤ r4");
    const std::vector<rna::TypedPair> one{{1, 2, "GC"}};
    EXPECT_TRUE(rs::restraintIssues(one, window(3, 3, 3, 3, 1, 1, 0)).empty());
}

}  // namespace
