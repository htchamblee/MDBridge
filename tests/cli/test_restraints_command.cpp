// `mdbridge workflow restraints` (milestone 8 W0-B): the generated cases of tests/data/restraints
// (tests/parity/make_restraints_cases.py: MDATK's helix_dist and `workflow restraints` on RNA, DNA and
// L-DNA topologies, with WG-23 and WG-24), the pairs file of `--pairs` (D7) against what the helper
// text amber-restraints writes, also on every helper text of the recorded workflow cases, and the exit
// statuses (WG-24, usage errors).
#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "commands.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/restraints.hpp"
#include "mdbridge/workflow/rna.hpp"
#include "test_support.hpp"

namespace mdbridge {
namespace {

namespace fs = std::filesystem;
namespace rs = workflow::restraints;
using core::Array;
using core::Value;
using test::kData;

struct CommandRun {
    int exit = 0;
    std::string out;
    std::string err;
};

// The command line in `folder` (the working directory meanwhile).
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

const Value& cases() {
    static const Value all = core::parseJson(test::readFile(kData / "restraints" / "cases.json"), "cases.json");
    return all;
}

const Array& list(const Value& v, std::string_view key) {
    const Value* found = v.find(key);
    if (found == nullptr || found->get<Array>() == nullptr) {
        throw std::runtime_error("no list " + std::string(key));
    }
    return *found->get<Array>();
}

std::int64_t integer(const Value& v) {
    if (const auto* i = v.get<std::int64_t>()) {
        return *i;
    }
    throw std::runtime_error("not an integer");
}

double number(const Value& v) {
    if (const auto* d = v.get<double>()) {
        return *d;
    }
    return static_cast<double>(integer(v));
}

std::string text(const Value& v, std::string_view key) { return v.find(key)->stringOr(); }

std::vector<workflow::rna::TypedPair> pairsOf(const Value& c) {
    std::vector<workflow::rna::TypedPair> out;
    for (const Value& p : list(c, "pairs")) {
        const Array& a = *p.get<Array>();
        out.push_back({integer(a.at(0)), integer(a.at(1)), a.at(2).stringOr()});
    }
    return out;
}

rs::Settings settingsOf(const Value& c) {
    rs::Settings s;
    const Array& r = list(c, "r");
    const Array& rk = list(c, "rk");
    s.r1 = number(r.at(0)), s.r2 = number(r.at(1)), s.r3 = number(r.at(2)), s.r4 = number(r.at(3));
    s.rk2 = number(rk.at(0)), s.rk3 = number(rk.at(1));
    s.offset = integer(*c.find("offset"));
    return s;
}

// The run's result against an expectation {exit, stderr, dist (or null)[, pairs, restraints]}; the
// DISANG file is out.dist of `work`, which did not exist before the run.
void expectResult(const CommandRun& run, const fs::path& work, const Value& want, const std::string& name) {
    EXPECT_EQ(run.exit, integer(*want.find("exit"))) << name << ": " << run.err;
    EXPECT_EQ(run.err, text(want, "stderr")) << name;
    const Value& dist = *want.find("dist");
    if (dist.isNull()) {
        EXPECT_FALSE(fs::exists(work / "out.dist")) << name << ": WG-24 writes nothing";
        EXPECT_EQ(run.out, "") << name;
    } else {
        ASSERT_TRUE(fs::exists(work / "out.dist")) << name;
        EXPECT_EQ(test::readFile(work / "out.dist"), dist.stringOr()) << name;
        const Value json = core::parseJson(run.out, "stdout");
        EXPECT_EQ(integer(*json.find("pairs")), integer(*want.find("pairs"))) << name;
        EXPECT_EQ(integer(*json.find("restraints")), integer(*want.find("restraints"))) << name;
        EXPECT_EQ(fs::path(json.find("output")->stringOr()).filename(), "out.dist") << name;
    }
}

// The case's topology as top.parm7 of a fresh directory
void copyTopology(const Value& c, const fs::path& work) {
    fs::copy_file(kData / "restraints" / text(c, "topology"), work / "top.parm7");
}

// ---- the command with --sequence / --dotbracket ----------------------------------------------------------

TEST(RestraintsCases, CommandAsMdatkWithWg23AndWg24) {
    std::size_t dna = 0;
    for (const Value& c : list(cases(), "command")) {
        const std::string name = text(c, "name");
        test::TempDir work;
        copyTopology(c, work.path());
        std::vector<std::string> args{"workflow", "restraints", "--top", "top.parm7", "--sequence", text(c, "sequence"),
                                      "--dotbracket", text(c, "dotbracket")};
        for (const Value& option : list(c, "options")) {
            args.push_back(option.stringOr());
        }
        args.insert(args.end(), {"-o", "out.dist"});
        expectResult(runIn(work.path(), args), work.path(), c, name);
        dna += c.find("mdatk") != nullptr && integer(*c.find("exit")) == 0 ? 1 : 0;
    }
    EXPECT_GE(dna, 7u) << "the DNA / L-DNA cases that MDATK 0.0.4.1 refused (WG-23)";
}

// ---- --pairs on the generated fixtures ------------------------------------------------------------------------

// The pairs file of each case is the one the writer gives, and `--pairs` writes what the helper text
// (MDATK 0.0.16's helix_dist, the text amber-restraints writes) wrote from the same pairs.
TEST(RestraintsCases, PairsFileGivesTheHelpersText) {
    for (const Value& c : list(cases(), "pairs")) {
        const std::string name = text(c, "name");
        const std::vector<workflow::rna::TypedPair> pairs = pairsOf(c);
        const rs::Settings s = settingsOf(c);
        EXPECT_EQ(rs::pairsFileText(pairs, s, text(c, "source")), text(c, "pairs_file")) << name;
        const rs::PairsFile back = rs::parsePairsFile(text(c, "pairs_file"), "p.pairs");
        EXPECT_EQ(back.pairs, pairs) << name;
        EXPECT_EQ(rs::restraintWindow(back.settings), rs::restraintWindow(s)) << name;
        test::TempDir work;
        copyTopology(c, work.path());
        test::writeFile(work / "p.pairs", text(c, "pairs_file"));
        const CommandRun run = runIn(work.path(), {"workflow", "restraints", "--top", "top.parm7", "--pairs", "p.pairs",
                                                   "-o", "out.dist"});
        const Value& want = *c.find("command");
        expectResult(run, work.path(), want, name);
        const Value& helper = *c.find("helper");
        if (integer(*want.find("exit")) == 0) {
            EXPECT_EQ(want.find("dist")->stringOr(), helper.find("dist")->stringOr()) << name;
        }
    }
}

// Every helper text the recorded amber-restraints steps write (tests/data/workflow): its constants are
// the case's pairs file, and `--pairs` writes the file the helper wrote (WG-24 refuses the plans whose
// window is out of order or that have no pair; the helper wrote their file).
TEST(RestraintsCases, PairsFileOfTheRecordedStepsGivesTheHelpersText) {
    const Array& recorded = list(cases(), "recorded");
    EXPECT_GE(recorded.size(), 8u);
    for (const Value& c : recorded) {
        const std::string name = list(c, "cases").at(0).stringOr();
        const std::vector<workflow::rna::TypedPair> pairs = pairsOf(c);
        const rs::Settings s = settingsOf(c);
        // the constants of the recorded helper text, as embed writes them
        const std::string helper = test::readFile(kData / "workflow" / "texts" / (text(c, "helper_text") + ".txt"));
        std::string tuples;
        for (const workflow::rna::TypedPair& p : pairs) {
            tuples += (tuples.empty() ? "" : ", ") + ("(" + std::to_string(p.i) + ", " + std::to_string(p.j) + ", '" + p.type + "')");
        }
        EXPECT_NE(helper.find("\nPAIRS = [" + tuples + "]\n"), std::string::npos) << name;
        EXPECT_NE(helper.find("\nWINDOW = '" + rs::restraintWindow(s) + "'\n"), std::string::npos) << name;
        EXPECT_NE(helper.find("\nOFFSET = " + std::to_string(s.offset) + "\n"), std::string::npos) << name;
        EXPECT_NE(helper.find("Pairs come from: " + text(c, "source") + ".  Usage:"), std::string::npos) << name;
        EXPECT_EQ(rs::pairsFileText(pairs, s, text(c, "source")), text(c, "pairs_file")) << name;
        test::TempDir work;
        copyTopology(c, work.path());
        test::writeFile(work / "p.pairs", text(c, "pairs_file"));
        const CommandRun run = runIn(work.path(), {"workflow", "restraints", "--top", "top.parm7", "--pairs", "p.pairs",
                                                   "-o", "out.dist"});
        const Value& want = *c.find("command");
        expectResult(run, work.path(), want, name);
        if (integer(*want.find("exit")) == 0) {
            EXPECT_EQ(test::readFile(work / "out.dist"), c.find("helper")->find("dist")->stringOr()) << name;
        }
    }
}

// ---- exit statuses ----------------------------------------------------------------------------------------------

struct Work {
    test::TempDir dir;
    Work() { fs::copy_file(kData / "restraints" / "topologies" / "rna.parm7", dir / "top.parm7"); }
    CommandRun run(std::vector<std::string> args) const {
        args.insert(args.begin(), {"workflow", "restraints", "--top", "top.parm7"});
        return runIn(dir.path(), args);
    }
};

constexpr std::string_view kRna = "GCAUGGCAUC GAUGCCAUGC";
constexpr std::string_view kRnaPairs = "(((((((((( ))))))))))";

// WG-24: an error issue or nothing to restrain is status 1, and an existing file stays as it was
TEST(RestraintsCommand, RefusalsExitWith1AndLeaveTheFileAlone) {
    const Work w;
    test::writeFile(w.dir / "old.dist", "an earlier file\n");
    CommandRun r = w.run({"--sequence", std::string(kRna), "--dotbracket", std::string(kRnaPairs), "--r", "3", "2", "1",
                          "0", "-o", "old.dist"});
    EXPECT_EQ(r.exit, 1);
    EXPECT_EQ(r.err, "ERROR: restraint distances must satisfy r1 ≤ r2 ≤ r3 ≤ r4\n");
    EXPECT_EQ(r.out, "");
    EXPECT_EQ(test::readFile(w.dir / "old.dist"), "an earlier file\n");
    r = w.run({"--sequence", "GA", "--dotbracket", "()", "-o", "old.dist"});
    EXPECT_EQ(r.exit, 1);
    EXPECT_EQ(r.err, "INFO: 1 base pair(s) not restrained (GA)\n"
                     "ERROR: the secondary structure contains no restrainable base pairs\n");
    EXPECT_EQ(test::readFile(w.dir / "old.dist"), "an earlier file\n");
    // the same from a pairs file
    test::writeFile(w.dir / "none.pairs", "format 1\nr 2.3 2.7 3.2 3.7\nrk 10.0 10.0\noffset 0\n");
    r = w.run({"--pairs", "none.pairs", "-o", "old.dist"});
    EXPECT_EQ(r.exit, 1);
    EXPECT_EQ(r.err, "ERROR: the secondary structure contains no restrainable base pairs\n");
    test::writeFile(w.dir / "order.pairs", "format 1\nr 2.3 2.7 3.2 3.1\nrk 10.0 10.0\noffset 0\npair 1 20 GC\n");
    r = w.run({"--pairs", "order.pairs", "-o", "old.dist"});
    EXPECT_EQ(r.exit, 1);
    EXPECT_EQ(r.err, "ERROR: restraint distances must satisfy r1 ≤ r2 ≤ r3 ≤ r4\n");
    EXPECT_EQ(test::readFile(w.dir / "old.dist"), "an earlier file\n");
    // a skipped pair alone is no refusal (the G·A pair 1-20; the topology's residue 20 is not read)
    r = w.run({"--sequence", "GCAUGGCAUC GAUGCCAUGA", "--dotbracket", std::string(kRnaPairs), "-o", "new.dist"});
    EXPECT_EQ(r.exit, 0) << r.err;
    EXPECT_EQ(r.err, "INFO: 1 base pair(s) not restrained (GA)\n");
    EXPECT_TRUE(fs::exists(w.dir / "new.dist"));
}

TEST(RestraintsCommand, PairsFileProblemsExitWith1) {
    const Work w;
    CommandRun r = w.run({"--pairs", "missing.pairs"});
    EXPECT_EQ(r.exit, 1);
    EXPECT_EQ(r.err.rfind("error: ", 0), 0u) << r.err;
    EXPECT_NE(r.err.find("missing.pairs"), std::string::npos) << r.err;
    test::writeFile(w.dir / "bad.pairs", "format 1\nr 2.3 2.7 3.2 3.7\nrk 10.0 10.0\noffset 0\npair 1 20 GA\n");
    r = w.run({"--pairs", "bad.pairs"});
    EXPECT_EQ(r.exit, 1);
    EXPECT_EQ(r.err, "error: bad.pairs:5: pair type 'GA' cannot be restrained (GC, CG, AU, UA, GU, UG)\n");
    EXPECT_FALSE(fs::exists(w.dir / "helix.dist"));
}

// --pairs replaces --sequence, --dotbracket, --wobble, --r, --rk and --offset; without it the first two
// are needed (usage errors: status 2, as MDATK's argparse)
TEST(RestraintsCommand, UsageErrorsExitWith2) {
    const Work w;
    test::writeFile(w.dir / "p.pairs", "format 1\nr 2.3 2.7 3.2 3.7\nrk 10.0 10.0\noffset 0\npair 1 20 GC\n");
    EXPECT_EQ(w.run({}).exit, 2);
    EXPECT_EQ(w.run({"--sequence", "GC"}).exit, 2);
    EXPECT_EQ(w.run({"--dotbracket", "()"}).exit, 2);
    for (const std::vector<std::string>& extra : std::vector<std::vector<std::string>>{
             {"--sequence", "GC"}, {"--dotbracket", "()"}, {"--wobble"}, {"--offset", "1"},
             {"--r", "1", "2", "3", "4"}, {"--rk", "1", "2"}}) {
        std::vector<std::string> args{"--pairs", "p.pairs"};
        args.insert(args.end(), extra.begin(), extra.end());
        EXPECT_EQ(w.run(args).exit, 2) << extra.front();
    }
    EXPECT_FALSE(fs::exists(w.dir / "helix.dist"));
    const CommandRun ok = w.run({"--pairs", "p.pairs"});
    EXPECT_EQ(ok.exit, 0) << ok.err;
    EXPECT_TRUE(fs::exists(w.dir / "helix.dist"));  // the default output, as with --sequence
}

}  // namespace
}  // namespace mdbridge
