// chem::prepareForTleap (src/chem/prep.cpp), the Amber build's PDB preparation: every `prepare`
// case of tests/data/chem/prep_cases.json (tests/parity/make_prep_cases.py: MDATK v0.0.4.1's
// prep_pdb.prepare with WG-25's patches, tests/parity/improvements_prep.py) byte for byte, the
// counterpart of MDATK's tests/test_workflows.py::test_prep_pdb_script, and each WG-25 point on its
// own. The command (`mdbridge pdb prep`, its messages and status) is tests/cli/test_pdb_prep.cpp.

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "mdbridge/chem/prep.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/value.hpp"
#include "test_support.hpp"

using namespace mdbridge;
using namespace mdbridge::test;

namespace {

const core::Value& cases() {
    static const core::Value data = readJson(kData / "chem" / "prep_cases.json");
    return data;
}

const core::Array& list(const core::Value& v) { return *v.get<core::Array>(); }
const core::Array& items(std::string_view key) { return list(*cases().find(key)); }
std::int64_t integer(const core::Value& v) { return *v.get<std::int64_t>(); }
bool flag(const core::Value& v, std::string_view key) { return *v.find(key)->get<bool>(); }

std::string inputBytes(const core::Value& input) {
    if (const core::Value* hex = input.find("hex")) return fromHex(*hex->get<std::string>());
    return text(input, "text");
}

chem::PrepOptions optionsOf(const core::Value& o) {
    chem::PrepOptions options;
    options.stripH = flag(o, "strip_h");
    options.strip5p = flag(o, "strip_5p");
    options.gapTer = flag(o, "gap_ter");
    options.stripWater = flag(o, "strip_water");
    options.rename = flag(o, "rename");
    options.dropVirtual = flag(o, "drop_virtual");
    return options;
}

// prepare()'s stats dict: every key given; "virtual" only with drop_virtual (as MDATK 0.0.12)
void expectStats(const chem::PrepStats& got, const core::Value& want, const std::string& where) {
    const auto field = [&](std::string_view key) -> std::int64_t {
        const core::Value* v = want.find(key);
        return v ? integer(*v) : 0;
    };
    EXPECT_EQ(got.atoms, field("atoms")) << where;
    EXPECT_EQ(got.hydrogens, field("hydrogens")) << where;
    EXPECT_EQ(got.phosphates, field("phosphates")) << where;
    EXPECT_EQ(got.waters, field("waters")) << where;
    EXPECT_EQ(got.chains, field("chains")) << where;
    EXPECT_EQ(got.virtualAtoms, field("virtual")) << where;
    EXPECT_EQ(got.altlocs, field("altlocs")) << where;
    EXPECT_EQ(got.records, field("records")) << where;
    EXPECT_EQ(want.size(), 7u + (want.find("virtual") ? 1u : 0u)) << where;
}

std::size_t inputIndex(std::string_view name) {
    const core::Array& inputs = items("inputs");
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        if (text(inputs[i], "name") == name) return i;
    }
    ADD_FAILURE() << "no input " << name;
    return 0;
}

chem::PrepResult prepareInput(std::string_view name, const chem::PrepOptions& options = {}) {
    return chem::prepareForTleap(inputBytes(items("inputs")[inputIndex(name)]), options);
}

std::string joined(const chem::PrepResult& r) { return chem::prepText(r); }

}  // namespace

// every prepare() case: the text main() writes and the stats
TEST(PrepPdb, EveryCaseAsMdatkPreparesIt) {
    const core::Array& inputs = items("inputs");
    const core::Array& outputs = items("outputs");
    std::size_t count = 0;
    for (const core::Value& c : items("prepare")) {
        const core::Value& input = inputs[static_cast<std::size_t>(integer(*c.find("input")))];
        const std::string where = text(input, "name") + " " + core::pythonJsonCompact(*c.find("options"));
        const chem::PrepResult got = chem::prepareForTleap(inputBytes(input), optionsOf(*c.find("options")));
        EXPECT_EQ(chem::prepText(got), *outputs[static_cast<std::size_t>(integer(*c.find("output")))].get<std::string>())
            << where;
        expectStats(got.stats, *c.find("stats"), where);
        ++count;
    }
    EXPECT_GT(count, 900u);
}

// MDATK's own cases (the amber-build inputs, MDATK's builder helices with hydrogens and
// 5'-phosphates, test_prep_pdb_script's PDB) are prepared as 0.0.4.1 prepares them: no WG-25 point
// changes them (the generator stops otherwise; recorded here as no "mdatk" entry)
TEST(PrepPdb, MdatksOwnCasesAreUnchanged) {
    const std::int64_t mdatkCases = integer(*cases().find("mdatk_cases"));
    EXPECT_EQ(mdatkCases, 8);
    std::size_t seen = 0;
    for (const core::Value& c : items("prepare")) {
        if (integer(*c.find("input")) < mdatkCases) {
            EXPECT_EQ(c.find("mdatk"), nullptr);
            ++seen;
        }
    }
    EXPECT_GT(seen, 80u);
}

// MDATK v0.0.4.1 tests/test_workflows.py::test_prep_pdb_script (m8-test-audit part 1: prepare() run)
TEST(PrepPdb, MdatkTestPrepPdbScript) {
    const chem::PrepResult r = prepareInput("mdatk_test_prep_pdb_script");
    std::vector<std::string> names;
    int ters = 0;
    for (const std::string& line : r.lines) {
        if (line.rfind("ATOM", 0) == 0) names.push_back(line.substr(12, 4));
        if (line == "TER") ++ters;
    }
    EXPECT_EQ(names, (std::vector<std::string>{" O5'", " P  ", " O5'", " C1'", " C1'"}));
    EXPECT_EQ(ters, 3);
    EXPECT_EQ(r.lines.back(), "END");
    EXPECT_NE(joined(r).find(" G B   3"), std::string::npos);  // rG renamed
    EXPECT_EQ(r.stats.atoms, 5);
    EXPECT_EQ(r.stats.hydrogens, 1);
    EXPECT_EQ(r.stats.phosphates, 3);
    EXPECT_EQ(r.stats.waters, 1);
    EXPECT_EQ(r.stats.chains, 3);
    EXPECT_EQ(chem::prepSummary("out.pdb", r.stats),
              "out.pdb: 5 atoms in 3 chain(s); removed 1 hydrogens, 3 5'-phosphate atoms, 1 water atoms");
}

// WG-25 a (MDATK 0.0.13): a PO2 bridge at the start of its TER segment keeps its atoms; before,
// it was deleted as 5'-phosphate atoms and tleap built the strands unconnected
TEST(PrepPdb, PhosphateOnlyResiduesKeepTheirAtoms) {
    const chem::PrepResult r = prepareInput("phosphate_bridge");
    int po2 = 0;
    for (const std::string& line : r.lines) {
        if (line.size() > 20 && line.substr(17, 3) == "PO2") ++po2;
    }
    EXPECT_EQ(po2, 3);
    EXPECT_EQ(r.stats.phosphates, 3);  // the first strand's 5'-phosphate only
    // a phosphate ion as its own chain, before a strand: the strand's first nucleotide loses its P
    const chem::PrepResult ion = prepareInput("phosphate_ion");
    EXPECT_EQ(ion.stats.phosphates, 3);
    EXPECT_NE(joined(ion).find(" P   PO4 P   1"), std::string::npos);
    EXPECT_EQ(joined(ion).find(" P     G A   1"), std::string::npos);
}

// WG-25 b (MDATK 0.0.12): Rosetta's VRT / XXX removed before the chain logic, counted; kept on request
TEST(PrepPdb, RosettaVirtualResidues) {
    const chem::PrepResult r = prepareInput("vrt_mdatk_test");
    EXPECT_EQ(r.stats.virtualAtoms, 2);
    EXPECT_EQ(r.stats.atoms, 2);
    EXPECT_EQ(r.lines.size(), 4u);  // two atoms, TER, END: no TER of their own
    EXPECT_EQ(joined(r).find("VRT"), std::string::npos);
    EXPECT_EQ(chem::prepSummary("o.pdb", r.stats),
              "o.pdb: 2 atoms in 1 chain(s); removed 0 hydrogens, 1 5'-phosphate atoms, 0 water atoms, 2 atoms of "
              "Rosetta virtual residues");
    chem::PrepOptions keep;
    keep.dropVirtual = false;
    const chem::PrepResult kept = prepareInput("vrt_mdatk_test", keep);
    EXPECT_EQ(kept.stats.virtualAtoms, 0);
    EXPECT_NE(joined(kept).find("VRT"), std::string::npos);
}

// WG-25 c (MDATK 0.0.12) and g (MDBridge): what an output without atoms is
TEST(PrepPdb, NoAtomsSaysWhy) {
    EXPECT_EQ(chem::prepError("s.pdb", prepareInput("empty_slot")),
              "s.pdb is an empty slot of a model check (empty slot 2 of 3: only 1 models passed): no model to build");
    EXPECT_EQ(chem::prepError("e.pdb", prepareInput("empty_file")), "no atoms found in e.pdb");
    EXPECT_EQ(chem::prepError("h.pdb", prepareInput("all_hydrogens")),
              "no atoms left in h.pdb: all 2 atom records were removed (2 hydrogens, 0 5'-phosphate atoms, 0 water "
              "atoms)");
    EXPECT_FALSE(chem::prepError("x.pdb", prepareInput("mdatk_test_prep_pdb_script")).has_value());
}

// WG-25 d (MDBridge): SPC, OPC, T3P, TP3, OP3 ... are water too
TEST(PrepPdb, OtherWaterNames) {
    const chem::PrepResult r = prepareInput("waters");
    EXPECT_EQ(r.stats.waters, 22);
    EXPECT_EQ(r.stats.hydrogens, 0);
    EXPECT_EQ(r.stats.chains, 1);
}

// WG-25 e (MDBridge): an HG ion without an element column is no hydrogen; H5' still is
TEST(PrepPdb, MercuryIonIsNoHydrogen) {
    const std::string out = joined(prepareInput("ions_without_element"));
    EXPECT_NE(out.find("HETATM   20  HG   HG C   1"), std::string::npos);
    EXPECT_NE(out.find("HETATM   21  HF   HF C   2"), std::string::npos);
    EXPECT_EQ(out.find("H5'"), std::string::npos);
    EXPECT_EQ(out.find(" HG  CYS"), std::string::npos);  // cysteine's HG is a hydrogen
}

// WG-25 f (MDBridge, owner decision D5): the first alternate location stays, blanked
TEST(PrepPdb, FirstAlternateLocation) {
    const chem::PrepResult r = prepareInput("alternate_locations");
    EXPECT_EQ(r.stats.altlocs, 4);
    const std::string out = joined(r);
    EXPECT_NE(out.find("ATOM      5  C5'   G A   1       4.000   0.000   0.000  0.60"), std::string::npos);
    EXPECT_EQ(out.find("4.500"), std::string::npos);
    EXPECT_NE(out.find("ATOM     12  O5'   C A   2"), std::string::npos);
    EXPECT_EQ(out.find("ATOM     14"), std::string::npos);  // a B location without an A one
}

// i (MDATK 0.1.3, CH-24): the CCD's N3-protonated cytidine CH is kept, not renamed to C, and reported
TEST(PrepPdb, ProtonatedCytidinesAreKeptAndReported) {
    std::string pdb;
    int serial = 0;
    const auto atom = [&](const char* name, const char* res, char chain, int number, const char* element) {
        char line[96];
        ++serial;
        std::snprintf(line, sizeof line, "ATOM  %5d %-4s %3s %c%4d    %8.3f%8.3f%8.3f  1.00  0.00          %2s\n",
                      serial, name, res, chain, number, 1.0 * serial, 0.0, 0.0, element);
        pdb += line;
    };
    atom(" C1'", "G", 'A', 1, "C");
    for (int k = 1; k <= 10; ++k) {
        atom(" C1'", "CH", 'B', k, "C");
        atom(" HN3", "CH", 'B', k, "H");
    }
    atom(" C1'", "CH", ' ', 3, "C");
    const chem::PrepResult r = chem::prepareForTleap(pdb);
    EXPECT_EQ(r.protonated.size(), 11u);
    EXPECT_EQ(r.protonated.front(), "B:1");
    EXPECT_EQ(r.protonated.back(), "_:3");
    EXPECT_NE(joined(r).find(" C1'  CH B   1"), std::string::npos);  // not renamed
    EXPECT_EQ(r.stats.hydrogens, 10);
    EXPECT_EQ(chem::prepProtonatedWarning(r),
              "WARNING: kept 11 N3-protonated cytidine(s) CH (C+): B:1, B:2, B:3, B:4, B:5, B:6, B:7, B:8 ...; tleap "
              "needs a unit named CH (AmberTools' RNA libraries have none)");
    EXPECT_FALSE(chem::prepProtonatedWarning(prepareInput("waters")).has_value());
}
