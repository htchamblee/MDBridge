// `mdbridge pdb prep INPUT OUTPUT [--keep-5p] [--no-gap-ter] [--keep-water] [--keep-virtual]
// [--keep-h] [--no-rename]` (src/app/commands/chem_commands.cpp), the command that replaces the
// amber-build step's prep.py (docs/specs/m8-plan.md D7, DIFFERENCES WG-25): every `main` case of
// tests/data/chem/prep_cases.json (tests/parity/make_prep_cases.py: MDATK v0.0.4.1's
// prep_pdb.main with WG-25's patches) run in an empty directory, with its status, its stderr and
// the file it writes byte for byte. The library is tests/chem/test_prep.cpp.

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

#include "commands.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/value.hpp"
#include "test_support.hpp"

namespace mdbridge {
namespace {

namespace fs = std::filesystem;
using test::kData;

const core::Value& cases() {
    static const core::Value data = test::readJson(kData / "chem" / "prep_cases.json");
    return data;
}

const core::Array& list(const core::Value& v) { return *v.get<core::Array>(); }
std::int64_t integer(const core::Value& v) { return *v.get<std::int64_t>(); }

struct PrepRun {
    int exit = 0;
    std::string out, err;
};

PrepRun runIn(const fs::path& folder, const std::vector<std::string>& args) {
    std::vector<const char*> argv{"mdbridge"};
    for (const std::string& a : args) argv.push_back(a.c_str());
    std::ostringstream out, err;
    app::Console console{out, err, false};
    const fs::path previous = fs::current_path();
    fs::current_path(folder);
    PrepRun run;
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

TEST(PdbPrepCommand, EveryCaseAsMdatkRunsIt) {
    const core::Array& inputs = list(*cases().find("inputs"));
    const core::Array& outputs = list(*cases().find("outputs"));
    std::size_t count = 0;
    for (const core::Value& c : list(*cases().find("main"))) {
        const std::string name = test::text(c, "name");
        test::TempDir dir;
        const core::Value& input = *c.find("input");
        if (!input.isNull()) {
            const core::Value& in = inputs[static_cast<std::size_t>(integer(input))];
            const core::Value* hex = in.find("hex");
            test::writeFile(dir / "in.pdb", hex ? test::fromHex(*hex->get<std::string>()) : test::text(in, "text"));
        }
        fs::create_directory(dir / "dir.pdb");
        fs::create_directory(dir / "outdir");
        std::vector<std::string> args{"pdb", "prep"};
        for (const core::Value& a : list(*c.find("args"))) args.push_back(*a.get<std::string>());
        for (const core::Value& f : list(*c.find("flags"))) args.push_back(*f.get<std::string>());
        const PrepRun run = runIn(dir.path(), args);
        EXPECT_EQ(run.exit, integer(*c.find("exit"))) << name;
        EXPECT_EQ(run.err, test::text(c, "stderr")) << name;
        EXPECT_EQ(run.out, "") << name;
        const fs::path written = dir.path() / core::pathFromUtf8(*list(*c.find("args"))[1].get<std::string>());
        const core::Value& output = *c.find("output");
        if (output.isNull()) {
            EXPECT_FALSE(fs::is_regular_file(written)) << name;
        } else {
            ASSERT_TRUE(fs::is_regular_file(written)) << name;
            EXPECT_EQ(test::readFile(written), *outputs[static_cast<std::size_t>(integer(output))].get<std::string>())
                << name;
        }
        ++count;
    }
    EXPECT_GT(count, 80u);
}

// WG-25 h: prep.py gave a traceback for an output it could not write; the command says why
TEST(PdbPrepCommand, UnwritableOutputIsAnError) {
    for (const core::Value& c : list(*cases().find("main"))) {
        if (test::text(c, "name") == "output_missing_directory") {
            EXPECT_EQ(test::text(c, "stderr"), "ERROR: [Errno 2] No such file or directory: 'nodir/out.pdb'\n");
            EXPECT_NE(c.path({"mdatk", "crash"}), nullptr);
        }
    }
}

// the arguments are the command line's (CLI11): a missing OUTPUT is a usage error, status 2
TEST(PdbPrepCommand, UsageErrors) {
    test::TempDir dir;
    test::writeFile(dir / "in.pdb", "END\n");
    EXPECT_EQ(runIn(dir.path(), {"pdb", "prep", "in.pdb"}).exit, 2);
    EXPECT_EQ(runIn(dir.path(), {"pdb", "prep", "in.pdb", "out.pdb", "--strip-everything"}).exit, 2);
    EXPECT_FALSE(fs::exists(dir / "out.pdb"));
}

}  // namespace
}  // namespace mdbridge
