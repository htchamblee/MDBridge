// The Lua API of the step generators, version 1 (src/workflow/lua/api.cpp, step.cpp; docs/specs/m7-plan.md
// 4.4, 4.5): the mdb.* functions against MDATK's texts (tests/data/lua-api), ctx, the records a generator
// returns, workflow::LuaStep and its registration, and the sandbox decisions of milestone 7 W1-B
// (DIFFERENCES LUA-03 ... LUA-08): pattern matching within the budget, empty tables, key order, the
// hash seed, print, rawset.

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include "mdbridge/core/hash.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/log.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/version.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/api.hpp"
#include "mdbridge/workflow/lua/convert.hpp"
#include "mdbridge/workflow/lua/host.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/rna.hpp"
#include "mdbridge/workflow/text.hpp"
#include "test_support.hpp"

namespace {

using mdbridge::core::Array;
using mdbridge::core::Table;
using mdbridge::core::Value;
using namespace mdbridge::workflow::lua;
namespace workflow = mdbridge::workflow;
namespace test = mdbridge::test;
namespace fs = std::filesystem;

// A state with the API.
struct Api {
    explicit Api(std::string file = "steps/api.lua", Options options = {}, ApiServices services = {})
        : state(std::move(file), std::move(options)) {
        installApi(state, std::move(services));
    }
    State state;

    std::vector<Value> eval(std::string_view source) {
        std::vector<Value> values;
        for (const Ref& ref : state.run(source)) {
            values.push_back(state.value(ref));
        }
        return values;
    }
    Value eval1(std::string_view source) {
        std::vector<Value> values = eval(source);
        return values.empty() ? Value() : values.front();
    }
    std::string str(std::string_view source) { return eval1(source).stringOr("<not a string>"); }
    Error error(std::string_view source) {
        try {
            state.run(source);
        } catch (const Error& e) {
            return e;
        }
        ADD_FAILURE() << "no error from: " << source;
        return Error(Error::Kind::Runtime, "", 0, "");
    }
};

const Value& data(const char* file) {
    static std::map<std::string, Value> loaded;
    auto it = loaded.find(file);
    if (it == loaded.end()) {
        it = loaded.emplace(file, test::readJson(test::kData / "lua-api" / file)).first;
    }
    return it->second;
}

const Array& group(const char* file, const char* name) {
    return *data(file).find(name)->get<Array>();
}

// A Lua string literal of `text` (long-bracket form needs a level that does not occur).
std::string luaString(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (byte < 32 || byte >= 127) {
            out += "\\" + std::to_string(static_cast<int>(byte));
            // a digit after a decimal escape would join it: escape digits that follow
        } else {
            out += c;
        }
    }
    // decimal escapes are at most 3 digits; pad them to 3 so that a following digit cannot join
    std::string padded;
    for (std::size_t i = 0; i < out.size(); ++i) {
        padded += out[i];
        if (out[i] == '\\' && i + 1 < out.size() && out[i + 1] >= '0' && out[i + 1] <= '9') {
            std::size_t j = i + 1;
            while (j < out.size() && j < i + 4 && out[j] >= '0' && out[j] <= '9') {
                ++j;
            }
            padded += std::string(3 - (j - i - 1), '0');
            padded += out.substr(i + 1, j - i - 1);
            i = j - 1;
        }
    }
    return padded + "\"";
}

// A tagged value of make_lua_api_cases.py as a Lua expression (floats exact, tuples and dicts kept).
std::string luaExpression(const Value& tagged) {
    if (tagged.isNull()) {
        return "mdb.null";
    }
    if (const bool* b = tagged.get<bool>()) {
        return *b ? "true" : "false";
    }
    if (const std::int64_t* n = tagged.get<std::int64_t>()) {
        return *n == std::numeric_limits<std::int64_t>::min() ? "math.mininteger" : std::to_string(*n);
    }
    if (const std::string* s = tagged.get<std::string>()) {
        return luaString(*s);
    }
    if (const Array* list = tagged.get<Array>()) {
        std::string out = "mdb.list{";
        for (const Value& item : *list) {
            out += luaExpression(item) + ", ";
        }
        return out + "}";
    }
    if (const Value* f = tagged.find("float")) {
        const std::string hex = f->stringOr();
        if (hex == "nan") {
            return "(0/0)";
        }
        if (hex == "inf") {
            return "math.huge";
        }
        if (hex == "-inf") {
            return "(-math.huge)";
        }
        if (hex == "0x0.0p+0") {
            return "0.0";
        }
        if (hex == "-0x0.0p+0") {
            return "(-0.0)";
        }
        return "(" + hex + ")";  // Lua reads hexadecimal floats exactly
    }
    if (const Value* t = tagged.find("tuple")) {
        std::string out = "mdb.tuple(";
        bool first = true;
        for (const Value& item : *t->get<Array>()) {
            out += (first ? "" : ", ") + luaExpression(item);
            first = false;
        }
        return out + ")";
    }
    if (const Value* d = tagged.find("dict")) {
        std::string out = "mdb.dict{";
        for (const Value& entry : *d->get<Array>()) {
            const Array& pair = *entry.get<Array>();
            out += "{" + luaString(pair[0].stringOr()) + ", " + luaExpression(pair[1]) + "}, ";
        }
        return out + "}";
    }
    ADD_FAILURE() << "untagged value " << mdbridge::core::toJson(tagged);
    return "nil";
}

std::vector<std::string> strings(const Value& v) {
    std::vector<std::string> out;
    for (const Value& s : *v.get<Array>()) {
        out.push_back(s.stringOr());
    }
    return out;
}

std::string masked(std::string text) {
    const std::string version = std::string(mdbridge::kName) + " " + mdbridge::kVersion;
    for (std::size_t at = text.find(version); at != std::string::npos; at = text.find(version, at)) {
        text.replace(at, version.size(), std::string(mdbridge::kName) + " <VERSION>");
    }
    return text;
}

workflow::StepContext demoContext() {
    workflow::PortValue structure;
    structure.paths = {(test::kData / "workflow" / "fixtures" / "d_duplex.pdb").string()};
    structure.kind = "pdb";
    structure.data = Table{{"chirality", Value("D")}, {"rna_model", workflow::rna::buildModel("GGCA UGCC", "((((&))))").toValue()}};
    structure.sourceLabel = "chosen file";
    workflow::PortValue silent;
    silent.paths = {"02_farfar2/demo_02_farfar2-r01_x.out", "02_farfar2/demo_02_farfar2-r02_x.out"};
    silent.kind = "silent";
    silent.source = "n2";
    silent.sourceLabel = "02 · FARFAR2";
    mdbridge::core::ResidueGroup group;
    group.name = "Aptamer";
    group.residues = "1-12";
    workflow::StepContext ctx("demo project", 3, "20261015-1432", "mine",
                              {{"structure", structure}, {"silent", silent}}, "/plan", true, "03 · Mine", "n3",
                              {group});
    ctx.today = "2026-10-15";
    return ctx;
}

// --- mdb.text -------------------------------------------------------------------------------------

TEST(LuaApiText, FormatAndReprAsPython) {
    Api api;
    const Array& rows = group("format_cases.json", "format");
    const std::vector<std::string> specs = strings(*rows[0].find("specs"));
    const std::vector<std::string> fields = strings(*rows[0].find("fields"));
    // every value with a few specs through Lua (the C++ side checks every spec: test_workflow_text.cpp)
    const std::vector<std::string> chosen = {"", "02d", ".6f", "g", ".8e", "<10s", ">5", ",", "%", "d"};
    int checked = 0;
    for (std::size_t r = 1; r < rows.size(); ++r) {
        const std::string value = luaExpression(*rows[r].find("value"));
        const Array& results = *rows[r].find("format")->get<Array>();
        for (const std::string& spec : chosen) {
            const std::size_t k = static_cast<std::size_t>(std::find(specs.begin(), specs.end(), spec) - specs.begin());
            ASSERT_LT(k, specs.size());
            const std::string source = "local ok, r = pcall(mdb.text.format, " + luaString(spec) + ", " + value +
                                       ")\nreturn ok and r or 'error: ' .. mdb.error_message(r)";
            const Value& want = results[k];
            const std::string expected =
                want.find("error") != nullptr ? "error: " + want.find("error")->stringOr() : want.stringOr();
            EXPECT_EQ(api.str(source), expected) << value << " with '" << spec << "'";
            ++checked;
        }
        const Array& converted = *rows[r].find("field")->get<Array>();
        for (std::size_t k = 0; k < 3; ++k) {  // !r !s !a
            const std::string source = "return mdb.text.format(" + luaString(fields[k]) + ", " + value + ")";
            EXPECT_EQ(api.str(source), converted[k].stringOr()) << value << " " << fields[k];
        }
        EXPECT_EQ(api.str("return mdb.text.repr(" + value + ")"), converted[0].stringOr()) << value;
        EXPECT_EQ(api.str("return mdb.text.str(" + value + ")"), converted[1].stringOr()) << value;
        EXPECT_EQ(api.str("return mdb.text.ascii(" + value + ")"), converted[2].stringOr()) << value;
    }
    EXPECT_GT(checked, 600);
}

TEST(LuaApiText, TuplesAndDictsInRepr) {
    Api api;
    EXPECT_EQ(api.str("return mdb.text.repr(mdb.tuple(1, 'a', 2.5))"), "(1, 'a', 2.5)");
    EXPECT_EQ(api.str("return mdb.text.repr(mdb.tuple(1))"), "(1,)");
    EXPECT_EQ(api.str("return mdb.text.repr(mdb.tuple())"), "()");
    EXPECT_EQ(api.str("return mdb.text.repr(mdb.tuple(nil, true))"), "(None, True)");
    EXPECT_EQ(api.str("local d = mdb.dict() d.zeta = 1 d.alpha = mdb.list{mdb.tuple('O6', 'N4')} return mdb.text.repr(d)"),
              "{'zeta': 1, 'alpha': [('O6', 'N4')]}");
    EXPECT_EQ(api.str("return mdb.text.repr({b = 1, a = 2})"), "{'a': 2, 'b': 1}");  // a plain table: sorted
    EXPECT_EQ(api.str("return mdb.text.repr({})"), "[]");
    EXPECT_EQ(api.str("return mdb.text.repr(mdb.dict())"), "{}");
    EXPECT_EQ(api.str("return mdb.text.format('', mdb.tuple(1.0, 2))"), "(1.0, 2)");
    EXPECT_EQ(api.str("return mdb.text.repr(mdb.rna.HBOND_ATOMS)"),
              "{'GC': [('O6', 'N4'), ('N1', 'N3'), ('N2', 'O2')], 'CG': [('N4', 'O6'), ('N3', 'N1'), ('O2', 'N2')], "
              "'AU': [('N1', 'N3'), ('N6', 'O4')], 'UA': [('N3', 'N1'), ('O4', 'N6')], 'GU': [('O6', 'N3'), "
              "('N1', 'O2')], 'UG': [('N3', 'O6'), ('O2', 'N1')]}");
    EXPECT_EQ(api.str("return mdb.text.repr(mdb.rna.CANONICAL)"), "('GC', 'CG', 'AU', 'UA')");
}

TEST(LuaApiText, BaseHelpersAsMdatk) {
    Api api;
    for (const Value& c : group("text_cases.json", "fortran_float")) {
        const std::string x = luaExpression(*c.find("x"));
        const std::string source = "local ok, r = pcall(mdb.text.fortran_float, " + x +
                                   ")\nreturn ok and r or 'error: ' .. mdb.error_message(r)";
        const std::string expected =
            c.find("error") != nullptr ? "error: " + c.find("error")->stringOr() : c.find("result")->stringOr();
        EXPECT_EQ(api.str(source), expected) << x;
    }
    for (const Value& c : group("text_cases.json", "shell_quote")) {
        EXPECT_EQ(api.str("return mdb.text.shell_quote(" + luaString(c.find("text")->stringOr()) + ")"),
                  c.find("result")->stringOr());
    }
    for (const Value& c : group("text_cases.json", "extra")) {
        const std::string t = luaString(c.find("text")->stringOr());
        EXPECT_EQ(api.eval1("return mdb.text.extra_lines(" + t + ")"), *c.find("lines"));
        EXPECT_EQ(api.eval1("return mdb.text.extra_flags(" + t + ")"), *c.find("flags"));
    }
    const auto flag = [](const Value& c, const char* key) {  // milestone 9 B1 (WG-45): a separately run script
        const Value* v = c.find(key);
        return v != nullptr && v->get<bool>() != nullptr && *v->get<bool>() ? std::string("true") : std::string("false");
    };
    for (const Value& c : group("text_cases.json", "env_lines")) {
        EXPECT_EQ(api.eval1("return mdb.text.env_lines({conda_env = " + luaString(c.find("conda_env")->stringOr()) +
                            ", env_setup = " + luaString(c.find("env_setup")->stringOr()) + ", conda_separate = " +
                            flag(c, "conda_separate") + "}, " + flag(c, "separate") + ")"),
                  *c.find("lines"));
    }
    for (const Value& c : group("text_cases.json", "script_header")) {
        std::string notes = "{";
        for (const std::string& note : strings(*c.find("notes"))) {
            notes += luaString(note) + ", ";
        }
        notes += "}";
        const Value lines = api.eval1(
            "return mdb.text.script_header(" + luaString(c.find("title")->stringOr()) + ", {project = " +
            luaString(c.find("project")->stringOr()) + ", step = " + std::to_string(*c.find("step")->get<std::int64_t>()) +
            ", today = '<DATE>'}, {conda_env = " + luaString(c.find("conda_env")->stringOr()) + ", env_setup = " +
            luaString(c.find("env_setup")->stringOr()) + "}, " + luaString(c.find("script")->stringOr()) + ", " +
            notes + ", " + flag(c, "separate") + ")");
        std::vector<std::string> got;
        for (const Value& line : *lines.get<Array>()) {
            got.push_back(masked(line.stringOr()));
        }
        EXPECT_EQ(got, strings(*c.find("lines")));
    }
    for (const Value& c : group("text_cases.json", "require_file")) {
        EXPECT_EQ(api.str("return mdb.text.require_file(" + luaString(c.find("path")->stringOr()) + ", " +
                          luaString(c.find("what")->stringOr()) + ")"),
                  c.find("line")->stringOr());
    }
    EXPECT_EQ(api.eval1("return mdb.text.splitlines('a\\r\\nb\\u{2028}c')"), Value(Array{Value("a"), Value("b"), Value("c")}));
    EXPECT_EQ(api.str("return mdb.text.strip('\\u{3000} x \\t')"), "x");
    EXPECT_EQ(api.str("return mdb.text.lower('\\u{130}AB')"), "i\xcc\x87" "ab");
    EXPECT_EQ(api.eval1("return mdb.text.utf8.len('H\\u{e9}lix')"), Value(5));
    EXPECT_EQ(api.str("return mdb.text.utf8.slice('H\\u{e9}lix', 1, 3)"), "\xc3\xa9l");
    EXPECT_EQ(api.str("return mdb.text.utf8.slice('H\\u{e9}lix', -2)"), "ix");
}

TEST(LuaApiText, HelpersAsEmbedWritesThem) {
    Api api;
    for (const Value& c : group("embed_cases.json", "embed")) {
        SCOPED_TRACE(c.find("helper")->stringOr());
        std::string imports = "{";
        for (const std::string& line : strings(*c.find("imports"))) {
            imports += luaString(line) + ", ";
        }
        imports += "}";
        const std::string source = "return mdb.helper(" + luaString(c.find("helper")->stringOr()) + ", " +
                                   luaExpression(*c.find("constants")) + ", " + luaString(c.find("call")->stringOr()) +
                                   ", " + luaString(c.find("doc")->stringOr()) + ", " + imports + ")";
        EXPECT_EQ(api.str(source), c.find("text")->stringOr());
    }
    // a plain table of constants is written in sorted order; an mdb.dict in its own
    EXPECT_NE(api.str("return mdb.helper('posre', {B = 1, A = 2}, 'main()', 'd')").find("A = 2\nB = 1\n"), std::string::npos);
    EXPECT_NE(api.str("return mdb.helper('posre', mdb.dict{{'B', 1}, {'A', 2}}, 'main()', 'd')").find("B = 1\nA = 2\n"),
              std::string::npos);
    const Error unknown = api.error("return mdb.helper('pdbtools', nil, 'main()', 'd')");
    EXPECT_EQ(unknown.message(), "unknown helper script 'pdbtools'");
}

// --- mdb.rna, mdb.mg, mdb.amber ---------------------------------------------------------------------

TEST(LuaApiRna, AsTheCppPort) {
    Api api;
    for (const Value& c : group("rna_cases.json", "models")) {
        if (c.find("error") != nullptr) {
            const std::string source = "local ok, e = pcall(mdb.rna.build_model, " + luaString(c.find("sequence")->stringOr()) +
                                       ", " + luaString(c.find("dotbracket")->stringOr()) +
                                       ")\nreturn e.type, mdb.error_message(e)";
            const std::vector<Value> out = api.eval(source);
            EXPECT_EQ(out.at(0), Value("ValueError"));
            EXPECT_EQ(out.at(1), *c.find("error"));
            continue;
        }
        const std::string build = "local m = mdb.rna.build_model(" + luaString(c.find("sequence")->stringOr()) + ", " +
                                  luaString(c.find("dotbracket")->stringOr()) + ")\n";
        EXPECT_EQ(api.eval1(build + "return m"), *c.find("model"));
        EXPECT_EQ(api.str(build + "return mdb.rna.fasta_text(m, 'demo')"), c.find("fasta")->stringOr());
        EXPECT_EQ(api.str(build + "return mdb.rna.secstruct_text(m)"), c.find("secstruct")->stringOr());
        EXPECT_EQ(api.str(build + "return mdb.rna.split(m, mdb.rna.sequence(m), '&')"), c.find("split")->stringOr());
        const Value& classes = *c.find("classify_false");
        if (classes.find("keep") != nullptr) {
            EXPECT_EQ(api.eval1(build + "local keep, skip = mdb.rna.classify_pairs(m, false) return keep"),
                      *classes.find("keep"));
            EXPECT_EQ(api.eval1(build + "local keep, skip = mdb.rna.classify_pairs(m, false) return skip"),
                      *classes.find("skip"));
        }
        Array stems;
        for (const Value& stem : *c.find("stems")->get<Array>()) {
            stems.push_back(stem);
        }
        EXPECT_EQ(api.eval1(build + "return mdb.rna.stems(m)"), Value(stems));
    }
    EXPECT_EQ(api.str("local keep = mdb.rna.classify_pairs(mdb.rna.build_model('GGAC GUUC', '(((( ))))'), true)\n"
                      "return mdb.text.repr(keep)"),
              "[(1, 8, 'GC'), (2, 7, 'GU'), (3, 6, 'AU'), (4, 5, 'CG')]");
    const std::vector<Value> db = api.eval("return mdb.rna.parse_dotbracket('((&..&))')");
    EXPECT_EQ(db.at(0), Value("((..))"));
    EXPECT_EQ(db.at(2), Value(Array{Value(2), Value(4)}));
    EXPECT_EQ(api.str("local m = mdb.rna.build_model('A: GGCA B: UGCC', '((((&))))')\n"
                      "return mdb.rna.ranges(m, {1, 2, 3, 6, 7, 8}) .. ' ' .. mdb.rna.chain_of(m, 6).id .. "
                      "mdb.rna.base(m, 5) .. mdb.rna.pair_type(m, 1, 8) .. mdb.rna.length(m)"),
              "A:1-3 B:6-8 BUGC8");
    EXPECT_EQ(api.str("local ok, e = pcall(mdb.rna.base, mdb.rna.build_model('ACGU'), 9) return mdb.error_message(e)"),
              "residue 9 is not in the sequence (4 residues)");
}

TEST(LuaApiTables, MgTextsAsMdatk) {
    Api api;
    for (const Value& c : group("mg_cases.json", "sets")) {
        const std::string args = luaString(c.find("model")->stringOr()) + ", " + luaString(c.find("water")->stringOr()) +
                                 ", " + luaString(c.find("water_label")->stringOr());
        const std::string chloride = *c.find("chloride")->get<bool>() ? "true" : "false";
        EXPECT_EQ(api.str("return mdb.mg.frcmod_text(" + args + ", " + chloride + ")"), c.find("frcmod")->stringOr());
        EXPECT_EQ(api.eval1("return mdb.mg.parmed_lines(" + args + ", 'demo_01_" + c.find("model")->stringOr() +
                            "Mg.frcmod', " + chloride + ")"),
                  *c.find("parmed"));
    }
    EXPECT_EQ(api.str("return mdb.mg.model_name('nano') .. ' ' .. mdb.mg.resource('micro', 'opc')"), "nanoMg mg_opc");
    EXPECT_EQ(api.str("local p = mdb.mg.set('micro', 'tip3p') return mdb.text.repr(p.ion) .. ' ' .. p.chloride .. ' ' "
                      ".. mdb.text.format('.8f', p.rmin_half) .. ' ' .. mdb.text.repr(p.rna.OS)"),
              "(0.101934, 235.804213166223) Mamatkulov-Schwierz (CXY) 0.57208523 (0.22860053125, 4.14425105946)");
    EXPECT_EQ(api.eval1("return mdb.mg.set('micro', 'none')"), Value());
    EXPECT_EQ(api.eval1("return #mdb.mg.sets()"), Value(14));
    EXPECT_EQ(api.str("local a, b = mdb.mg.amber_pair(0.25, 4.184) return mdb.text.format('.8f', a) .. ' ' .. "
                      "mdb.text.repr(b)"),
              "2.80615512 1.0");
}

TEST(LuaApiTables, AmberTablesAreReadOnlyInMdatksOrder) {
    Api api;
    EXPECT_EQ(api.str("local ids = {} for id, ff in pairs(mdb.amber.force_fields) do ids[#ids + 1] = id end "
                      "return table.concat(ids, ' ')"),
              "ol3cp ol3 ljbb roc yil shaw");
    EXPECT_EQ(api.str("return mdb.amber.waters.opc.box .. ' ' .. table.concat(mdb.amber.four_site_waters, ',')"),
              "OPCBOX opc,tip4pew,tip4pd,tip4p2005");
    EXPECT_EQ(api.str("return mdb.amber.nbfix19_lines[16]"), "addLJType @%NB,NC");  // AM-06: a third comment line
    EXPECT_EQ(api.error("mdb.amber.waters.opc.box = 'x'").message(), "attempt to modify a read-only table");
    EXPECT_EQ(api.eval1("return mdb.citations.has('ambertools'), mdb.citations.has('no such')"), Value(true));
    EXPECT_EQ(api.eval("return mdb.citations.has('no such')").at(0), Value(false));
    EXPECT_EQ(api.str("return table.concat(mdb.citations.helix_resources('wc', 'hoogsteen'), ' ')"),
              "arnott-arna pdb-4jrd pdb-triplexes");  // CH-23
    EXPECT_EQ(api.str("return table.concat(mdb.citations.helix_resources('wc'), ' ')"),
              "arnott-arna arna-crystal");  // CH-26
    EXPECT_EQ(api.eval1("return mdb.chem.protonated_cytidines('GAGG', 'auto', 'hoogsteen')"), Value(3));  // CH-24
    EXPECT_EQ(api.eval1("return mdb.chem.protonated_cytidines('GAGG', 'auto', 'hoogsteen', nil, 'auto', 'L')"),
              Value(0));
    EXPECT_EQ(api.eval1("return mdb.selections.parse_residue_ranges('1-40, A:50-60')"),
              Value(Array{Value(Table{{"chain", Value()}, {"first", Value(1)}, {"last", Value(40)}}),
                          Value(Table{{"chain", Value("A")}, {"first", Value(50)}, {"last", Value(60)}})}));
}

// --- the records, errors, ctx ------------------------------------------------------------------------

TEST(LuaApiRecords, IssueFilePort) {
    Api api;
    EXPECT_EQ(api.eval1("return mdb.issue('warning', 'a message', {'n', 'stages.0.dt'})"),
              Value(Table{{"level", Value("warning")}, {"message", Value("a message")},
                          {"keys", Value(Array{Value("n"), Value("stages.0.dt")})}}));
    EXPECT_EQ(api.eval1("return mdb.issue('info', 'x')"),
              Value(Table{{"level", Value("info")}, {"message", Value("x")}, {"keys", Value(Array{})}}));
    EXPECT_EQ(api.str("local ok, e = pcall(mdb.issue, 'fatal', 'x') return mdb.error_message(e)"),
              "unknown issue level 'fatal'");
    EXPECT_EQ(api.eval1("return mdb.file('a.sh', 'echo\\n', 'run', 'the script')"),
              Value(Table{{"name", Value("a.sh")}, {"content", Value("echo\n")}, {"role", Value("run")},
                          {"description", Value("the script")}}));
    EXPECT_EQ(api.eval1("return mdb.file('a.in', 'x').role"), Value("input"));
    EXPECT_EQ(api.str("local ok, e = pcall(mdb.file, 'a', 'x', 'script') return mdb.error_message(e)"),
              "unknown file role 'script' (run, run-separate, input or helper)");
    // LUA-04: an empty table given as data is an empty dict
    EXPECT_EQ(api.eval1("return mdb.port({'a.pdb'}, 'pdb', {})"),
              Value(Table{{"paths", Value(Array{Value("a.pdb")})}, {"kind", Value("pdb")}, {"data", Value(Table{})}}));
    EXPECT_EQ(api.eval1("return mdb.port('a.pdb', 'pdb', {hmr = true}).data"), Value(Table{{"hmr", Value(true)}}));
}

TEST(LuaApiRecords, ErrorsAreTablesWithPythonsMessage) {
    Api api("steps/errors.lua");
    EXPECT_EQ(api.eval("local ok, e = pcall(mdb.rna.parse_sequence, 'GGXA')\nreturn e.type, e.message, "
                       "mdb.error_message(e), mdb.error_message('plain')"),
              (std::vector<Value>{Value("ValueError"), Value("sequence contains characters other than A, C, G, U: X"),
                                  Value("sequence contains characters other than A, C, G, U: X"), Value("plain")}));
    // uncaught: the step's issue names the file and the line of the call
    const Error error = api.error("local x = 1\nmdb.rna.parse_dotbracket('(()')\n");
    EXPECT_EQ(error.kind(), Error::Kind::Runtime);
    EXPECT_EQ(error.line(), 2);
    EXPECT_EQ(error.issueText(),
              "internal error while checking this step: steps/errors.lua:2: unmatched '(' at position 1");
    EXPECT_EQ(api.str("local ok, e = pcall(mdb.chem.parse_ranges, 'C:x-y') return e.type"), "PDBError");
}

TEST(LuaApiContext, FieldsAndMethods) {
    Api api("steps/ctx.lua");
    const std::vector<Ref> module = api.state.run(R"lua(
        return function(s, ctx)
            local data = ctx.data("structure")
            local h = ctx.existing("structure")
            return {
                project = ctx.project, step = ctx.step, stamp = ctx.stamp, tag = ctx.tag, dir = ctx.dir,
                title = ctx.title, node_id = ctx.node_id, preview = ctx.preview, today = ctx.today,
                group = ctx.groups[1].name,
                name = ctx.name("helix", "pdb"), own = ctx:own("helix", "pdb"), from_own = ctx.from_own("x.txt"),
                has = ctx.has("structure"), has_not = ctx.has("map"),
                inp = ctx.inp("silent"), inps = ctx.inps("silent"), rel = ctx.rel("/abs/x"),
                source_label = ctx.source_label("silent"),
                value_kind = ctx.value("silent").kind, no_value = ctx.value("map") == nil,
                chirality = data.chirality, model_seq = mdb.rna.sequence(data.rna_model),
                existing = h ~= nil and h.path:sub(-12) or "none",
                missing = ctx.existing("silent") == nil,
                existing_path = ctx.existing_path(h.path) ~= nil,
                header = mdb.text.script_header("T", ctx, s, "x.sh")[3],
            }
        end
    )lua");
    workflow::StepContext ctx = demoContext();
    Value result;
    api.state.protect([&](lua_State* L) {
        api.state.push(L, module[0]);
        valueToLua(L, Value(Table{{"conda_env", Value("")}, {"env_setup", Value("")}}), Access::ReadOnly);
        CallContext call(L, ctx);
        call.push();
        lua_call(L, 2, 1);
        result = luaToValue(L, -1);
    });
    const auto get = [&](const char* key) { return *result.find(key); };
    EXPECT_EQ(get("project"), Value("demo-project"));
    EXPECT_EQ(get("step"), Value(3));
    EXPECT_EQ(get("dir"), Value("03_mine"));
    EXPECT_EQ(get("title"), Value("03 · Mine"));
    EXPECT_EQ(get("preview"), Value(false));
    EXPECT_EQ(get("group"), Value("Aptamer"));
    EXPECT_EQ(get("name"), Value("demo-project_03_helix_20261015-1432.pdb"));
    EXPECT_EQ(get("own"), Value("03_mine/demo-project_03_helix_20261015-1432.pdb"));
    EXPECT_EQ(get("from_own"), Value("03_mine/x.txt"));
    EXPECT_EQ(get("has"), Value(true));
    EXPECT_EQ(get("has_not"), Value(false));
    EXPECT_EQ(get("inp"), Value("../02_farfar2/demo_02_farfar2-r01_x.out"));
    EXPECT_EQ(get("inps").size(), 2u);
    EXPECT_EQ(get("rel"), Value("/abs/x"));
    EXPECT_EQ(get("source_label"), Value("02 · FARFAR2"));
    EXPECT_EQ(get("value_kind"), Value("silent"));
    EXPECT_EQ(get("no_value"), Value(true));
    EXPECT_EQ(get("chirality"), Value("D"));
    EXPECT_EQ(get("model_seq"), Value("GGCAUGCC"));
    EXPECT_EQ(get("existing"), Value("d_duplex.pdb"));
    EXPECT_EQ(get("missing"), Value(true));
    // LUA-17: the input lies outside the plan directory ("/plan"): ctx.existing gives its handle, existing_path not
    EXPECT_EQ(get("existing_path"), Value(false));
    EXPECT_EQ(masked(get("header").stringOr()), "# Project demo-project, step 03 - written by MDBridge <VERSION> on 2026-10-15.");
}

TEST(LuaApiContext, CtxCannotOutliveItsCall) {
    Api api("steps/keep.lua");
    const std::vector<Ref> module = api.state.run(R"lua(
        local kept
        return function(s, ctx) kept = ctx return ctx.step end, function() return kept.step end,
               function() return kept:own("x") end
    )lua");
    workflow::StepContext ctx = demoContext();
    api.state.protect([&](lua_State* L) {
        api.state.push(L, module[0]);
        lua_pushnil(L);
        CallContext call(L, ctx);
        call.push();
        lua_call(L, 2, 1);
        EXPECT_EQ(lua_tointeger(L, -1), 3);
    });
    for (std::size_t k = 1; k <= 2; ++k) {
        try {
            api.state.call(module[k], {});
            ADD_FAILURE() << "ctx was used after its call";
        } catch (const Error& e) {
            EXPECT_EQ(e.message(), "ctx is used after its call has returned");
        }
    }
}

TEST(LuaApiContext, FilesAndChem) {
    Api api("steps/chem.lua");
    const std::vector<Ref> module = api.state.run(R"lua(
        return function(s, ctx)
            local model = mdb.chem.read_model(ctx.existing("structure"), {scheme = "ccd"})
            local first = model.residues[1]
            local text = mdb.read_text(ctx.existing("structure"))
            return { n = #model.residues, chain = first.chain, name = first.name, base = first.nucleotide.base,
                     chirality = first.chirality, codes = mdb.chem.codes_in_model(model, false),
                     lines = #mdb.text.splitlines(text) > 10, lw = mdb.chem.lw_kind("GUc"),
                     helix = mdb.chem.helix_kind("wc"), complement = mdb.chem.complement("GGCAUC"),
                     variants = (function() local n = 0 for code, c in pairs(mdb.chem.components()) do
                                   if c.is_variant then n = n + 1 end end return n end)() }
        end
    )lua");
    workflow::StepContext ctx = demoContext();
    Value result;
    api.state.protect([&](lua_State* L) {
        api.state.push(L, module[0]);
        lua_pushnil(L);
        CallContext call(L, ctx);
        call.push();
        lua_call(L, 2, 1);
        result = luaToValue(L, -1);
    });
    EXPECT_EQ(*result.find("n"), Value(12));
    EXPECT_EQ(*result.find("chain"), Value("A"));
    EXPECT_EQ(*result.find("base"), Value("G"));
    EXPECT_EQ(*result.find("chirality"), Value("D"));
    EXPECT_EQ(*result.find("lines"), Value(true));
    EXPECT_EQ(*result.find("lw"), Value(2));
    EXPECT_EQ(*result.find("helix"), Value("A-form"));
    EXPECT_EQ(*result.find("complement"), Value("GAUGCC"));
    EXPECT_EQ(*result.find("variants"), Value(8));
    // mdb.read_text: UTF-8 with errors replaced, universal newlines
    const fs::path folder = fs::temp_directory_path() / "mdbridge_lua_api_read";
    fs::create_directories(folder);
    {
        std::ofstream out(folder / "x.txt", std::ios::binary);
        out << "a\r\nb\rc\n\xff";
    }
    workflow::StepContext local("p", 1, "", "t", {{"f", workflow::PortValue{{(folder / "x.txt").string()}, "text", {}, "", ""}}});
    const std::vector<Ref> reader = api.state.run("return function(s, ctx) return mdb.read_text(ctx.existing('f')) end");
    api.state.protect([&](lua_State* L) {
        api.state.push(L, reader[0]);
        lua_pushnil(L);
        CallContext call(L, local);
        call.push();
        lua_call(L, 2, 1);
        result = luaToValue(L, -1);
    });
    EXPECT_EQ(result, Value("a\nb\nc\n\xef\xbf\xbd"));
    fs::remove_all(folder);
}

TEST(LuaApiPubchem, OnlyWhenWrittenAndThroughTheProgram) {
    int calls = 0;
    ApiServices services;
    services.pubchem = [&calls](const std::string& id, double timeout) {
        ++calls;
        EXPECT_EQ(timeout, 7.0);
        if (id == "404") {
            throw std::runtime_error("PubChem has no compound '404'");
        }
        return std::string("C1=CC=CC=C1");
    };
    Api api("steps/pubchem.lua", {}, services);
    const std::vector<Ref> module = api.state.run(R"lua(
        return function(s, ctx)
            local ok, r = pcall(mdb.pubchem, s.id, 7)
            return ok and r or ("error: " .. mdb.error_message(r))
        end
    )lua");
    const auto run = [&](const char* id, bool preview) {
        workflow::StepContext ctx = demoContext();
        ctx.preview = preview;
        Value result;
        api.state.protect([&](lua_State* L) {
            api.state.push(L, module[0]);
            valueToLua(L, Value(Table{{"id", Value(id)}}), Access::ReadOnly);
            CallOptions options;
            options.pubchem = true;  // the step's setting asks (LUA-18)
            CallContext call(L, ctx, options);
            call.push();
            lua_call(L, 2, 1);
            result = luaToValue(L, -1);
        });
        return result.stringOr();
    };
    EXPECT_NE(run("2244", true).find("no network access while the files are previewed"), std::string::npos);
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(run("2244", false), "C1=CC=CC=C1");
    EXPECT_EQ(run("2244", false), "C1=CC=CC=C1");  // dictstep's _PUBCHEM: one lookup per id and timeout
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(run("404", false), "error: PubChem has no compound '404'");
    Api offline("steps/offline.lua");
    const std::vector<Ref> other = offline.state.run("return function(s, ctx) local ok, e = pcall(mdb.pubchem, '1') "
                                                     "return mdb.error_message(e) end");
    workflow::StepContext ctx = demoContext();
    Value result;
    offline.state.protect([&](lua_State* L) {
        offline.state.push(L, other[0]);
        lua_pushnil(L);
        CallOptions options;
        options.pubchem = true;
        CallContext call(L, ctx, options);
        call.push();
        lua_call(L, 2, 1);
        result = luaToValue(L, -1);
    });
    EXPECT_EQ(result, Value("PubChem lookups need the mdbridge program (this one was built without network access)"));
    EXPECT_NE(offline.error("return mdb.pubchem('1')").message().find("only within a step's call"), std::string::npos);
}

// --- LUA-03: pattern matching within the budget --------------------------------------------------------

TEST(LuaSandboxPatterns, PathologicalPatternsRunOutOfTime) {
    Options options;
    options.limits.instructions = 2'000'000;
    for (const char* source : {
             "return (('a'):rep(40)):find(('a*'):rep(40) .. 'b')",                  // exponential backtracking
             "return (('a'):rep(40)):match(('a-'):rep(30) .. 'b')",
             "return (('a'):rep(30)):gsub(('a?'):rep(30) .. ('a'):rep(30) .. 'x', '')",
             "for w in (('a'):rep(40)):gmatch(('a*'):rep(40) .. 'b') do end",
             "return (('a'):rep(1e6)):find(('a'):rep(5e5) .. 'b', 1, true)",       // a plain search, n * m
         }) {
        State state("steps/patterns.lua", options);
        try {
            state.run(source);
            ADD_FAILURE() << "no error from " << source;
        } catch (const Error& e) {
            EXPECT_EQ(e.kind(), Error::Kind::OutOfTime) << source << ": " << e.what();
            EXPECT_EQ(e.line(), 1) << source;
        }
    }
}

// The budgeted matcher gives what Lua 5.4.9's string library gives (results and errors).
TEST(LuaSandboxPatterns, ResultsAsLuasOwnMatcher) {
    const char* cases = R"lua(
        local s = "hello world from Lua 5.4: key = value; (a(b)c) [x] 0x1F  tail"
        local patterns = {"o", "l+", "l-o", "(%a+) (%a+)", "()ll()", "^hello", "tail$", "%d+%.%d+", "%b()",
            "%f[%a]%a+", "[%w_]+", "[^%s]+", "(%w+)%s*=%s*(%w+)", "x?y?z?", ".-:", "(h)(e)(l)(l)(o)", "%x+",
            "[%]]", "[a-c]+", "%s%s", "((a)b)", "", "a*", "o(.)%1?", "(l)%1", "[", "%", "(%a", "%b", "%f%a",
            "[a-", "%g+", "%p", "%c", "%u%l+", "[%a-]", "(()"}
        local out = {}
        for _, p in ipairs(patterns) do
            for _, init in ipairs({1, 5, -6, 100}) do
                local ok, a, b, c, d = pcall(string.find, s, p, init)
                out[#out + 1] = tostring(ok) .. "|" .. tostring(a) .. "|" .. tostring(b) .. "|" .. tostring(c) ..
                                "|" .. tostring(d)
                ok, a, b, c = pcall(string.match, s, p, init)
                out[#out + 1] = tostring(ok) .. "|" .. tostring(a) .. "|" .. tostring(b) .. "|" .. tostring(c)
            end
            local ok, r, n = pcall(string.gsub, s, p, "<%0>")
            out[#out + 1] = tostring(ok) .. "|" .. tostring(r) .. "|" .. tostring(n)
            ok, r, n = pcall(string.gsub, s, p, function(x) return x and x:upper() end, 3)
            out[#out + 1] = tostring(ok) .. "|" .. tostring(r) .. "|" .. tostring(n)
            ok, r, n = pcall(string.gsub, s, p, {o = "0", l = false})
            out[#out + 1] = tostring(ok) .. "|" .. tostring(r) .. "|" .. tostring(n)
            local words = {}
            ok, r = pcall(function() for a, b in string.gmatch(s, p) do words[#words + 1] = tostring(a) .. tostring(b) end end)
            out[#out + 1] = tostring(ok) .. "|" .. table.concat(words, ",") .. "|" .. tostring(r)
        end
        out[#out + 1] = tostring(string.find(s, "(", 1, true)) .. tostring(("a.b"):find(".", 1, true))
        out[#out + 1] = tostring(select(2, pcall(string.gsub, "x", "x", "%2")))
        return table.concat(out, "\n")
    )lua";
    // Lua's own string library in a plain state (the same chunk name, so that messages match)
    lua_State* L = luaL_newstate();
    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    lua_settop(L, 0);
    ASSERT_EQ(luaL_loadbufferx(L, cases, std::strlen(cases), "@steps/patterns.lua", "t"), LUA_OK);
    ASSERT_EQ(lua_pcall(L, 0, 1, 0), LUA_OK) << lua_tostring(L, -1);
    const std::string expected = lua_tostring(L, -1);
    lua_close(L);
    // tostring is outside the lint's view here: this is a test, not a generator
    State state("steps/patterns.lua");
    const std::vector<Ref> results = state.run(cases);
    EXPECT_EQ(state.value(results[0]).stringOr(), expected);
}

TEST(LuaSandboxPatterns, ClassesAreAscii) {
    State state("steps/classes.lua");
    const std::vector<Ref> results =
        state.run("return ('\\xe9t\\xe9'):match('%a+'), ('caf\\xc3\\xa9'):gsub('%W', '?'), ('\\xa0x'):find('%s')");
    ASSERT_EQ(results.size(), 3u);  // (gsub's count is cut: not the last expression)
    EXPECT_EQ(state.value(results[0]), Value("t"));
    EXPECT_EQ(state.value(results[1]), Value("caf??"));
    EXPECT_FALSE(results[2]);  // no match
}

// --- LUA-04 ... LUA-06: empty tables, key order, the hash seed -----------------------------------------------

TEST(LuaSandboxValues, EmptyTablesAndKeyOrder) {
    Api api;
    EXPECT_EQ(api.eval1("return {}"), Value(Array{}));  // nothing tells: an empty list
    EXPECT_EQ(api.eval1("return mdb.dict()"), Value(Table{}));
    EXPECT_EQ(api.eval1("return mdb.list{}"), Value(Array{}));
    // an mdb.dict keeps the order its keys were added in (Python's dict); a plain table is sorted by bytes
    EXPECT_EQ(api.eval1("local d = mdb.dict() d.nbfix = true d.hmr = false d.c4 = 1 return d"),
              Value(Table{{"nbfix", Value(true)}, {"hmr", Value(false)}, {"c4", Value(1)}}));
    EXPECT_EQ(api.eval1("return {nbfix = true, hmr = false, c4 = 1}"),
              Value(Table{{"c4", Value(1)}, {"hmr", Value(false)}, {"nbfix", Value(true)}}));
    // removing a key and adding it again puts it at the end, as in Python
    EXPECT_EQ(api.eval1("local d = mdb.dict{{'a', 1}, {'b', 2}, {'c', 3}} d.a = nil d.a = 4 d.b = 5 return d"),
              Value(Table{{"b", Value(5)}, {"c", Value(3)}, {"a", Value(4)}}));
    EXPECT_EQ(api.str("local d = mdb.dict{{'z', 1}, {'y', 2}} local ks = {} for k, v in pairs(d) do ks[#ks + 1] = k end "
                      "return table.concat(ks)"),
              "zy");
    // dict(view): a copy in the view's order, which then takes new keys at the end
    EXPECT_EQ(api.state.typeName(api.state.run("return mdb.dict")[0]), "function");
    EXPECT_EQ(api.str("local d = mdb.dict(mdb.amber.waters) d.extra = 1 local ks = {} "
                      "for k in pairs(d) do ks[#ks + 1] = k end return table.concat(ks, ' ')"),
              "spce tip3p opc opc3 tip4pew fb3 tip4pd tip4p2005 none extra");
    EXPECT_NE(api.error("local d = mdb.dict() d[1] = 2").message().find("mdb.dict keys are strings"), std::string::npos);
}

TEST(LuaSandboxValues, AGeneratorGivesTheSameBytesUnderTwoSeeds) {
    const char* source = R"lua(
        return { api = 1, version = "1", name = "seed-step", label = "Seed",
          sections = {{key = "main", title = "Main", options = {{key = "words", label = "Words", kind = "text",
                       default = "helix loop stem helix bulge"}}}},
          generate = function(s, ctx)
            local counts = mdb.dict()
            for _, w in ipairs(mdb.text.split(s.words)) do counts[w] = (counts[w] or 0) + 1 end
            local lines = {}
            for w, n in pairs(counts) do lines[#lines + 1] = w .. " = " .. mdb.text.format("d", n) end
            local sorted = {}
            for w, n in mdb.sorted_pairs({x = 1.5, b = 2.25, a = 0.1}) do
              sorted[#sorted + 1] = w .. " " .. mdb.text.repr(n) end
            return { mdb.file(ctx.name("seed", "txt"), table.concat(lines, "\n") .. "\n" .. table.concat(sorted, ";")
                     .. "\n" .. mdb.helper("posre", counts, "main()", "doc"), "input") }
          end }
    )lua";
    std::vector<std::string> texts;
    for (const unsigned int seed : {kDefaultHashSeed, 0x9e3779b9u}) {
        LoadOptions options;
        options.state.hashSeed = seed;
        const auto steps = loadStepFile("steps/seed.lua", source, options);
        ASSERT_EQ(steps.size(), 1u);
        const Table settings = steps[0]->declaredType()->defaults();
        const auto files = steps[0]->generate(settings, workflow::StepContext("p", 1, "s", "t"));
        ASSERT_EQ(files.size(), 1u);
        texts.push_back(files[0].content);
    }
    EXPECT_EQ(texts[0], texts[1]);
    EXPECT_EQ(texts[0].substr(0, 57), "helix = 2\nloop = 1\nstem = 1\nbulge = 1\na 0.1;b 2.25;x 1.5\n");
    EXPECT_NE(texts[0].find("helix = 2\nloop = 1\nstem = 1\nbulge = 1\n\n\nif __name__"), std::string::npos);
}

// --- LUA-07: print -------------------------------------------------------------------------------------------

TEST(LuaSandboxPrint, PrintGoesToTheLog) {
    std::vector<std::string> printed;
    Options options;
    options.print = [&printed](const std::string& file, int line, const std::string& text) {
        printed.push_back(file + ":" + std::to_string(line) + ": " + text);
    };
    State state("steps/print.lua", options);
    state.run("local x = 1\nprint('value', x, 2.5, nil, true)\n");
    EXPECT_EQ(printed, (std::vector<std::string>{"steps/print.lua:2: value\t1\t2.5\tnil\ttrue"}));
    printed.clear();
    state.run("for i = 1, 1000 do print(i) end");
    ASSERT_EQ(printed.size(), static_cast<std::size_t>(kMaxPrintLines) + 1);
    EXPECT_EQ(printed.back(), "steps/print.lua:1: ... (further output of print left out)");
    printed.clear();
    state.run("print('a new call has its own limit')");
    EXPECT_EQ(printed.size(), 1u);
    // the default: a warning of the program's log
    test::LogCapture capture;
    State plain("steps/plain.lua");
    plain.run("\nprint('hello')");
    EXPECT_EQ(capture.lines(), (std::vector<std::string>{"WARNING: steps/plain.lua:2: hello"}));
}

// --- LUA-08: rawset, rawget, rawlen, next --------------------------------------------------------------------

TEST(LuaSandboxRaw, RawFunctionsWorkAndKeepViewsReadOnly) {
    Api api;
    EXPECT_EQ(api.eval1("local t = setmetatable({}, {__newindex = function() error('no') end}) rawset(t, 'k', 3) "
                        "return rawget(t, 'k')"),
              Value(3));
    EXPECT_EQ(api.eval1("local mt = {} mt.__index = function(t, k) local v = k .. '!' rawset(t, k, v) return v end "
                        "local memo = setmetatable({}, mt) local a = memo.x return rawget(memo, 'x') .. rawlen('abc')"),
              Value("x!3"));
    EXPECT_EQ(api.error("rawset(mdb.amber.waters, 'x', 1)").message(), "attempt to modify a read-only table");
    EXPECT_EQ(api.eval1("return rawget(mdb.amber.waters.opc, 'box')"), Value("OPCBOX"));
    EXPECT_EQ(api.eval1("return rawlen(mdb.amber.nbfix19_lines)"), Value(24));  // AM-06: a third comment line
    EXPECT_EQ(api.eval1("return next(mdb.amber.waters) ~= nil, next({}) == nil"), Value(true));
    EXPECT_EQ(api.eval1("local d = mdb.dict() rawset(d, 'b', 1) rawset(d, 'a', 2) return d"),
              Value(Table{{"b", Value(1)}, {"a", Value(2)}}));
    EXPECT_EQ(api.eval1("return rawequal(mdb, mdb)"), Value(true));
}

// --- workflow::LuaStep ------------------------------------------------------------------------------------------

const char* kUserStep = R"lua(
return {
  api = 1, version = "2.1",
  name = "w1b-user-step", label = "User step", category = "Analysis", tag = "user",
  description = "Writes a user script. More text.", path_settings = {"input_file"},
  inputs = {{name = "structure", label = "Structure", kinds = {"pdb", "cif"}}},
  outputs = {{name = "out", label = "Out", kind = "pdb"}, {name = "log", label = "Log", kind = "text"}},
  sections = {
    {key = "main", title = "Main", options = {
      {key = "n", label = "Count", kind = "int", default = 2, minimum = 0},
      {key = "mode", label = "Mode", kind = "radio", default = "a", choices = {{"a", "Mode A"}, "b"}},
      {key = "input_file", label = "Input", kind = "file", default = ""},
      {key = "extra", label = "Extra", kind = "multiline", default = "", requires = {mode = "b"}}}},
    {key = "runs", title = "Runs", ["repeat"] = true, item_label = "name",
     options = {{key = "name", label = "Name", kind = "text", default = "run"}},
     templates = {{id = "first", label = "First", values = {name = "one"}}}, default_items = {"first"}},
  },
  references = {"doi:10.0/x"},
  check = function(s, ctx)
    local out = {}
    if s.n > 5 then out[#out + 1] = mdb.issue("warning", "many: " .. mdb.text.format("d", s.n), {"n"}) end
    if not ctx.has("structure") then out[#out + 1] = mdb.issue("error", "connect a structure", "input:structure") end
    return out
  end,
  output_values = function(s, ctx)
    -- a plain table: the plan gets the ports in their order (out, log), data {} an empty dict
    return { log = mdb.port({ctx.own("user", "log")}, "text"),
             out = mdb.port({ctx.own("model", "pdb")}, "pdb", {n = s.n, modes = mdb.list{}}) }
  end,
  generate = function(s, ctx)
    local lines = mdb.text.script_header("User step", ctx, s, ctx.name("user", "sh"))
    lines[#lines + 1] = "echo " .. mdb.text.shell_quote(ctx.inp("structure")) .. " " .. s.runs[1].name
    return { mdb.file(ctx.name("user", "sh"), table.concat(lines, "\n") .. "\n", "run", "the step") }
  end,
  describe = function(s) return "n = " .. mdb.text.format("d", s.n) end,
  resources = function(s) return {"amber"} end,
}
)lua";

TEST(LuaStep, AUserStepDeclaresItsSchemaAndRuns) {
    const auto steps = loadStepFile("/home/u/steps/user.lua", kUserStep);
    ASSERT_EQ(steps.size(), 1u);
    const LuaStep& step = *steps[0];
    EXPECT_EQ(step.name(), "w1b-user-step");
    EXPECT_EQ(step.file(), "/home/u/steps/user.lua");
    EXPECT_EQ(step.sha256(), mdbridge::core::sha256Hex(kUserStep));
    EXPECT_EQ(step.api(), 1);
    EXPECT_EQ(step.version(), "2.1");
    EXPECT_EQ(step.origin(), StepOrigin::User);
    EXPECT_EQ(step.references(), Value(Array{Value("doi:10.0/x")}));
    const mdbridge::core::StepType& type = *step.declaredType();
    EXPECT_EQ(type.tag, "user");
    EXPECT_EQ(type.pathSettings, std::vector<std::string>{"input_file"});
    ASSERT_EQ(type.inputs.size(), 1u);
    EXPECT_EQ(type.inputs[0].kinds, (std::vector<std::string>{"pdb", "cif"}));
    ASSERT_EQ(type.sections.size(), 2u);
    EXPECT_EQ(type.sections[0].options[1].choices[1].label, "b");
    EXPECT_EQ(type.sections[0].options[3].requirements.at(0).second, Value("b"));
    EXPECT_TRUE(type.sections[1].repeat);

    workflow::Generators registry;  // a project's (US-01)
    registerUserStep(steps[0], registry);
    EXPECT_EQ(mdbridge::core::findStepType("w1b-user-step"), nullptr);  // never the program's
    ASSERT_EQ(registry.findType("w1b-user-step"), step.declaredType());
    ASSERT_EQ(registry.find("w1b-user-step"), steps[0].get());
    EXPECT_FALSE(isBuiltInStepType("w1b-user-step"));
    std::vector<mdbridge::core::Issue> issues;
    const Table settings = registry.type("w1b-user-step").normalise(Table{{"n", Value(7)}}, &issues);
    EXPECT_TRUE(issues.empty());

    workflow::StepContext ctx = demoContext();
    const std::vector<workflow::Issue> found = step.check(settings, ctx);
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].level, "warning");
    EXPECT_EQ(found[0].message, "many: 7");
    EXPECT_EQ(found[0].keys, std::vector<std::string>{"n"});
    const std::vector<workflow::Issue> missing = step.check(settings, workflow::StepContext("p", 1, "s", "user"));
    ASSERT_EQ(missing.size(), 2u);
    EXPECT_EQ(missing[1].keys, std::vector<std::string>{"input:structure"});

    const workflow::PortValues outputs = step.outputValues(settings, ctx);
    ASSERT_EQ(outputs.size(), 2u);
    EXPECT_EQ(outputs[0].first, "out");
    EXPECT_EQ(outputs[0].second.paths, std::vector<std::string>{"03_mine/demo-project_03_model_20261015-1432.pdb"});
    EXPECT_EQ(outputs[0].second.data, (Table{{"modes", Value(Array{})}, {"n", Value(7)}}));
    EXPECT_EQ(outputs[1].first, "log");
    EXPECT_EQ(outputs[1].second.data, Table{});

    const std::vector<workflow::GeneratedFile> files = step.generate(settings, ctx);
    ASSERT_EQ(files.size(), 1u);
    EXPECT_EQ(files[0].name, "demo-project_03_user_20261015-1432.sh");
    EXPECT_EQ(files[0].role, "run");
    EXPECT_TRUE(files[0].executable());
    // the path as given, quoted where the shell needs it (on Windows its drive's ':' and the '\\')
    const std::string structure = (test::kData / "workflow" / "fixtures" / "d_duplex.pdb").string();
    EXPECT_NE(files[0].content.find("\necho " + workflow::text::shellQuote(structure) + " one\n"), std::string::npos)
        << files[0].content;
    EXPECT_EQ(step.describe(settings), "n = 7");
    EXPECT_EQ(step.resources(settings), std::vector<std::string>{"amber"});
    EXPECT_EQ(step.inputPorts(settings).size(), 1u);
    EXPECT_EQ(step.outputPorts(settings)[1].name, "log");

    // the same name again, or a built-in's, is refused (registry.register)
    const auto again = loadStepFile("/other/user.lua", kUserStep);
    try {
        registerUserStep(again[0], registry);
        ADD_FAILURE() << "a duplicate step was registered";
    } catch (const StepFileError& e) {
        EXPECT_STREQ(e.what(), "/other/user.lua: bad or duplicate tool name 'w1b-user-step'");
    }
    std::string builtIn = kUserStep;
    builtIn.replace(builtIn.find("w1b-user-step"), 13, "amber-md");
    const auto shadow = loadStepFile("/home/u/steps/amber.lua", builtIn);
    EXPECT_TRUE(isBuiltInStepType("amber-md"));
    try {
        registerUserStep(shadow[0], registry);
        ADD_FAILURE() << "a user step took a built-in name";
    } catch (const StepFileError& e) {
        EXPECT_STREQ(e.what(), "/home/u/steps/amber.lua: bad or duplicate tool name 'amber-md'");
    }
}

TEST(LuaStep, DescribeWithoutAFunctionIsTheFirstSentence) {
    const auto steps = loadStepFile("u.lua", "return {api = 1, version = '1', name = 'w1b-plain', "
                                             "description = 'Does a thing. Then more.'}");
    EXPECT_EQ(steps[0]->describe({}), "Does a thing");
    EXPECT_TRUE(steps[0]->check({}, workflow::StepContext()).empty());
    EXPECT_TRUE(steps[0]->resources({}).empty());
    EXPECT_EQ(steps[0]->declaredType()->tag, "w1b-plain");
}

TEST(LuaStep, FilesThatDoNotDeclareProperly) {
    const auto message = [](const char* source, StepOrigin origin = StepOrigin::User) -> std::string {
        LoadOptions options;
        options.origin = origin;
        try {
            loadStepFile("steps/bad.lua", source, options);
        } catch (const StepFileError& e) {
            return e.what();
        } catch (const Error& e) {
            return std::string("Error: ") + e.what();
        }
        return "(no error)";
    };
    EXPECT_EQ(message("return {version = '1', name = 'x'}"),
              "steps/bad.lua: the file declares no 'api' (the version of the Lua API it was written for: api = 1)");
    EXPECT_EQ(message("return {api = 2, version = '1', name = 'x'}"),
              "steps/bad.lua: the file needs version 2 of the Lua API; this MDBridge has version 1");
    EXPECT_EQ(message("return {api = 1, name = 'x'}"),
              "steps/bad.lua: the file declares no 'version' (a string, e.g. version = \"1.0\")");
    EXPECT_EQ(message("return {api = 1, version = '1'}"), "steps/bad.lua: a step without a 'name'");
    EXPECT_EQ(message("return 1"), "steps/bad.lua: a generator file returns one table (a step, or steps = {...})");
    EXPECT_EQ(message("return {api = 1, version = '1', name = 'x', check = 3}"),
              "steps/bad.lua: 'check' of step 'x' is not a function");
    EXPECT_EQ(message("return {api = 1, version = '1', name = 'x', sections = {{key = 'm', options = "
                      "{{key = 'k', kind = 'slider'}}}}}"),
              "steps/bad.lua: option 'k' of step 'x': unknown kind 'slider'");
    EXPECT_EQ(message("return {api = 1, version = '1', name = 'x', sections = {{key = 'm', options = "
                      "{{key = 'k', kind = 'choice'}}}}}"),
              "steps/bad.lua: option 'k' of step 'x': choice needs choices");
    EXPECT_EQ(message("return {api = 1, version = '1', name = 'x', inputs = {{name = 'a'}}}"),
              "steps/bad.lua: port 'a' (the inputs of step 'x'): no file kind (kinds = {...})");
    EXPECT_EQ(message("return {api = 1, version = '1', name = 'amber-md', label = 'x'}", StepOrigin::BuiltIn),
              "steps/bad.lua: the built-in step 'amber-md' takes its schema from MDBridge (D2): remove 'label'");
    EXPECT_EQ(message("return {api = 1, version = '1', name = 'x'"),
              "Error: steps/bad.lua:1: '}' expected near <eof>");
    // several steps in one file share its state
    const auto steps = loadStepFile("steps/two.lua", "local n = 0\nreturn {api = 1, version = '1', steps = {"
                                                     "{name = 'w1b-a', describe = function() n = n + 1 return 'a' .. n end},"
                                                     "{name = 'w1b-b', describe = function() n = n + 1 return 'b' .. n end}}}");
    ASSERT_EQ(steps.size(), 2u);
    EXPECT_EQ(steps[0]->describe({}), "a1");
    EXPECT_EQ(steps[1]->describe({}), "b2");
}

// WG-35 / LUA-22: mdb.ANY (MDATK 0.1.4's schema.ANY), an addition to API version 1: a requirement whose
// alternatives are tables of settings, one of which must hold
TEST(LuaStep, RequirementsWithAlternatives) {
    const auto steps = loadStepFile("u.lua", R"lua(
return {api = 1, version = "1", name = "w9a2-any", sections = {{key = "main", options = {
  {key = "kind", kind = "choice", default = "md", choices = {"md", "min"}},
  {key = "restart", kind = "radio", default = "auto", choices = {"auto", "new", "continue"}},
  {key = "ramp", kind = "bool", default = false},
  {key = "tempi", kind = "float", default = 0.0,
   requires = {kind = "md", [mdb.ANY] = {{restart = {"auto", "new"}}, {ramp = true}}}}}}}}
)lua");
    ASSERT_EQ(steps.size(), 1u);
    EXPECT_EQ(mdbridge::core::kAnyRequirement, "__any__");
    const mdbridge::core::Option& tempi = steps[0]->declaredType()->sections[0].options[3];
    const auto met = [&](const char* kind, const char* restart, bool ramp) {
        return mdbridge::core::requirementsMet(
            tempi.requirements, Table{{"kind", Value(kind)}, {"restart", Value(restart)}, {"ramp", Value(ramp)}});
    };
    EXPECT_TRUE(met("md", "auto", false));
    EXPECT_TRUE(met("md", "new", false));
    EXPECT_FALSE(met("md", "continue", false));
    EXPECT_TRUE(met("md", "continue", true));
    EXPECT_FALSE(met("min", "new", true));
    // what is not a list of alternatives is refused when the file loads
    const auto message = [](const char* condition) -> std::string {
        try {
            loadStepFile("steps/bad.lua", std::string("return {api = 1, version = '1', name = 'x', sections = {{key = "
                                                      "'m', options = {{key = 'k', kind = 'bool', requires = ") +
                                              condition + "}}}}}");
        } catch (const StepFileError& e) {
            return e.what();
        }
        return "(no error)";
    };
    const std::string refused = "steps/bad.lua: option 'k' of step 'x': 'requires' [mdb.ANY] is not a list of "
                                "alternatives (tables of settings)";
    EXPECT_EQ(message("{[mdb.ANY] = true}"), refused);
    EXPECT_EQ(message("{[mdb.ANY] = {}}"), refused);
    EXPECT_EQ(message("{[mdb.ANY] = {1, 2}}"), refused);
    EXPECT_EQ(message("{[mdb.ANY] = {{a = 1}, {}}}"), "(no error)");
}

// WG-41 / LUA-22: ctx.consumers (MDATK 0.1.4's StepContext.consumers), an addition to API version 1: the steps the
// step's outputs feed, each a copy {node_id, label, tool, input, output, settings}
TEST(LuaStep, ContextNamesTheStepsItsOutputsFeed) {
    const auto steps = loadStepFile("u.lua", R"lua(
return {api = 1, version = "1", name = "w9a2-consumers",
  check = function(s, ctx)
    local out = {}
    for _, port in ipairs({mdb.null, "pdb", "secstruct"}) do
      local found = port == mdb.null and ctx.consumers() or ctx.consumers(port)
      local names = {}
      for _, c in ipairs(found) do
        c.settings.strip_5p = "changed"  -- a copy
        names[#names + 1] = table.concat({c.node_id, c.label, c.tool, c.input, c.output,
                                          tostring(c.settings.strip_5p)}, "|")
      end
      out[#out + 1] = mdb.issue("info", table.concat(names, "; "))
    end
    local first = ctx.consumers("pdb")[1]
    out[#out + 1] = mdb.issue("info", tostring(first and first.settings.strip_5p))
    return out
  end}
)lua");
    workflow::StepContext ctx = demoContext();
    ctx.feeds = {workflow::Consumer{"n4", "04 · Amber · system build", "amber-build", "structure", "pdb",
                                    Table{{"strip_5p", Value(true)}}},
                 workflow::Consumer{"n5", "05 · SimRNA", "simrna", "secstruct", "secstruct", Table{}}};
    const std::vector<workflow::Issue> found = steps[0]->check({}, ctx);
    ASSERT_EQ(found.size(), 4u);
    EXPECT_EQ(found[0].message, "n4|04 · Amber · system build|amber-build|structure|pdb|changed; "
                                "n5|05 · SimRNA|simrna|secstruct|secstruct|changed");
    EXPECT_EQ(found[1].message, "n4|04 · Amber · system build|amber-build|structure|pdb|changed");
    EXPECT_EQ(found[2].message, "n5|05 · SimRNA|simrna|secstruct|secstruct|changed");
    EXPECT_EQ(found[3].message, "true");
    EXPECT_EQ(ctx.feeds[0].settings, (Table{{"strip_5p", Value(true)}}));
    // none without a plan
    const std::vector<workflow::Issue> none = steps[0]->check({}, workflow::StepContext("p", 1, "s", "x"));
    ASSERT_EQ(none.size(), 4u);
    EXPECT_EQ(none[0].message, "");
    EXPECT_EQ(none[3].message, "nil");
}

TEST(LuaStep, ErrorsOfACallBecomeTheStepsIssue) {
    const char* source = R"lua(
return { api = 1, version = "1", name = "w1b-errors",
  check = function(s, ctx)
    if s.mode == "loop" then while true do end end
    if s.mode == "value" then return {mdb.issue("error", "x"), function() end} end
    if s.mode == "level" then return {{level = "fatal", message = "x"}} end
    mdb.rna.parse_dotbracket("(()")
  end }
)lua";
    LoadOptions options;
    options.state.limits.instructions = 1'000'000;
    const auto steps = loadStepFile("steps/errors.lua", source, options);
    const auto what = [&](const char* mode) -> std::string {
        try {
            steps[0]->check(Table{{"mode", Value(mode)}}, workflow::StepContext());
        } catch (const GeneratorError& e) {
            return e.what();
        }
        return "(no error)";
    };
    EXPECT_EQ(what("loop"), "the generator ran out of time");
    EXPECT_EQ(what("value"), "steps/errors.lua: check's result[2]: cannot convert a function to a value");
    EXPECT_EQ(what("level"), "steps/errors.lua: check of step 'w1b-errors' returned an issue of unknown level 'fatal'");
    EXPECT_EQ(what("raise"), "steps/errors.lua:7: unmatched '(' at position 1");
}

TEST(LuaStep, BundledFilesAreCompiledIn) {
    // no bundled generator yet (milestone 7 wave 2 adds src/workflow/lua/steps/*.lua); registering them
    // is then a no-op
    for (const BundledFile& file : bundledFiles()) {
        EXPECT_EQ(file.name.substr(0, 6), "steps/");
    }
    workflow::Generators registry;
    registerBuiltInSteps(registry);
    EXPECT_EQ(registry.names().size(), bundledFiles().size() == 0 ? 0u : registry.names().size());
}

}  // namespace
