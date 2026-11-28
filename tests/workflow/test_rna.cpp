// The RNA helpers of the generators (src/workflow/rna.cpp, a port of MDATK's rna.py) against MDATK
// v0.0.4.1 (tests/data/lua-api/rna_cases.json, tests/parity/make_lua_api_cases.py): sequences in every
// accepted form, dot-brackets, models, stems, pair classes, FASTA and secstruct texts, with MDBridge's
// improvements RNA-01 ... RNA-03 (docs/DIFFERENCES.md) where the case records MDATK's own result.

#include <cstdint>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "mdbridge/core/json.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/rna.hpp"
#include "test_support.hpp"

namespace {

using mdbridge::core::Array;
using mdbridge::core::Table;
using mdbridge::core::Value;
namespace rna = mdbridge::workflow::rna;
namespace test = mdbridge::test;

const Value& cases() {
    static const Value data = test::readJson(test::kData / "lua-api" / "rna_cases.json");
    return data;
}

const Array& group(const char* name) {
    return *cases().find(name)->get<Array>();
}

std::string str(const Value& value) {
    return value.stringOr();
}

std::int64_t integer(const Value& value) {
    return *value.get<std::int64_t>();
}

Value chainsValue(const std::vector<rna::Chain>& chains) {
    Array out;
    for (const rna::Chain& chain : chains) {
        out.emplace_back(Table{{"id", Value(chain.id)}, {"sequence", Value(chain.sequence)}, {"start", Value(chain.start)}});
    }
    return Value(out);
}

Value pairsValue(const std::vector<rna::Pair>& pairs) {
    Array out;
    for (const auto& [i, j] : pairs) {
        out.emplace_back(Array{Value(i), Value(j)});
    }
    return Value(out);
}

Value typedValue(const std::vector<rna::TypedPair>& pairs) {
    Array out;
    for (const rna::TypedPair& pair : pairs) {
        out.emplace_back(Array{Value(pair.i), Value(pair.j), Value(pair.type)});
    }
    return Value(out);
}

Value integers(const std::vector<std::int64_t>& values) {
    Array out(values.begin(), values.end());
    return Value(out);
}

TEST(Rna, ParseSequenceAsMdatk) {
    int improved = 0;
    for (const Value& c : group("parse_sequence")) {
        const std::string text = str(*c.find("text"));
        SCOPED_TRACE(text);
        if (c.find("mdatk") != nullptr) {
            ++improved;
        }
        if (const Value* error = c.find("error")) {
            try {
                rna::parseSequence(text);
                ADD_FAILURE() << "no error, expected: " << str(*error);
            } catch (const rna::RnaError& e) {
                EXPECT_EQ(e.what(), str(*error));
            }
            continue;
        }
        EXPECT_EQ(chainsValue(rna::parseSequence(text)), *c.find("result"));
    }
    EXPECT_EQ(improved, 4);  // RNA-01 twice, RNA-02 twice
}

TEST(Rna, StripSpacersAsMdatk) {
    for (const Value& c : group("strip_spacers")) {
        const rna::Stripped out = rna::stripSpacers(str(*c.find("text")));
        const Array& expected = *c.find("result")->get<Array>();
        EXPECT_EQ(out.text, str(expected[0])) << str(*c.find("text"));
        EXPECT_EQ(integers(out.spacers), expected[1]) << str(*c.find("text"));
    }
}

TEST(Rna, ParseDotbracketAsMdatk) {
    for (const Value& c : group("parse_dotbracket")) {
        const std::string text = str(*c.find("text"));
        SCOPED_TRACE(text);
        if (const Value* error = c.find("error")) {
            try {
                rna::parseDotbracket(text);
                ADD_FAILURE() << "no error, expected: " << str(*error);
            } catch (const rna::RnaError& e) {
                EXPECT_EQ(e.what(), str(*error));
            }
            continue;
        }
        const rna::DotBracket out = rna::parseDotbracket(text);
        const Value& expected = *c.find("result");
        EXPECT_EQ(out.dotbracket, str(*expected.find("dotbracket")));
        EXPECT_EQ(pairsValue(out.pairs), *expected.find("pairs"));
        EXPECT_EQ(integers(out.spacers), *expected.find("spacers"));
    }
}

TEST(Rna, ModelsAsMdatk) {
    for (const Value& c : group("models")) {
        const std::string sequence = str(*c.find("sequence"));
        const std::string dotbracket = str(*c.find("dotbracket"));
        SCOPED_TRACE(sequence + " / " + dotbracket);
        if (const Value* error = c.find("error")) {
            try {
                rna::buildModel(sequence, dotbracket);
                ADD_FAILURE() << "no error, expected: " << str(*error);
            } catch (const rna::RnaError& e) {
                EXPECT_EQ(e.what(), str(*error));
            }
            continue;
        }
        const rna::Model model = rna::buildModel(sequence, dotbracket);
        const Value& expected = *c.find("model");
        EXPECT_EQ(model.toValue(), expected);
        EXPECT_EQ(rna::Model::fromValue(expected), model);
        Array stems;
        for (const auto& stem : model.stems()) {
            stems.push_back(pairsValue(stem));
        }
        EXPECT_EQ(Value(stems), *c.find("stems"));
        for (const bool wobble : {false, true}) {
            const Value& classes = *c.find(wobble ? "classify_true" : "classify_false");
            if (const Value* error = classes.find("error")) {  // RNA-03: pairs without a sequence
                try {
                    rna::classifyPairs(model, wobble);
                    ADD_FAILURE() << "no error, expected: " << str(*error);
                } catch (const rna::RnaError& e) {
                    EXPECT_EQ(e.what(), str(*error));
                }
                continue;
            }
            const auto [keep, skip] = rna::classifyPairs(model, wobble);
            EXPECT_EQ(typedValue(keep), *classes.find("keep"));
            EXPECT_EQ(typedValue(skip), *classes.find("skip"));
        }
        EXPECT_EQ(rna::fastaText(model, "demo"), str(*c.find("fasta")));
        EXPECT_EQ(rna::secstructText(model), str(*c.find("secstruct")));
        EXPECT_EQ(model.split(model.sequence(), "&"), str(*c.find("split")));
        const Value& ranges = *c.find("ranges");
        std::vector<std::int64_t> numbers;
        for (const Value& n : *ranges.find("numbers")->get<Array>()) {
            numbers.push_back(integer(n));
        }
        EXPECT_EQ(model.ranges(numbers), str(*ranges.find("text")));
        std::vector<std::int64_t> all;
        for (std::int64_t r = 1; r <= model.length(); ++r) {
            all.push_back(r);
        }
        all.push_back(model.length() + 5);
        EXPECT_EQ(model.ranges(all), str(*c.find("ranges_all")));
    }
}

TEST(Rna, StemsAsMdatk) {
    for (const Value& c : group("stems")) {
        std::vector<rna::Pair> pairs;
        for (const Value& p : *c.find("pairs")->get<Array>()) {
            const Array& pair = *p.get<Array>();
            pairs.emplace_back(integer(pair[0]), integer(pair[1]));
        }
        Array stems;
        for (const auto& stem : rna::stems(pairs)) {
            stems.push_back(pairsValue(stem));
        }
        EXPECT_EQ(Value(stems), *c.find("stems"));
    }
}

TEST(Rna, HbondAtomsAsMdatk) {
    const Value& expected = group("hbond_atoms")[0];
    Array atoms;
    for (const rna::HbondType& type : rna::hbondAtoms()) {
        Array pairs;
        for (const auto& [a, b] : type.atoms) {
            pairs.emplace_back(Array{Value(std::string(a)), Value(std::string(b))});
        }
        atoms.emplace_back(Array{Value(std::string(type.type)), Value(pairs)});
    }
    EXPECT_EQ(Value(atoms), *expected.find("atoms"));
    Array canonical;
    for (const std::string_view type : rna::canonical()) {
        canonical.emplace_back(std::string(type));
    }
    EXPECT_EQ(Value(canonical), *expected.find("canonical"));
    Array wobble;
    for (const std::string_view type : rna::wobble()) {
        wobble.emplace_back(std::string(type));
    }
    EXPECT_EQ(Value(wobble), *expected.find("wobble"));
}

TEST(Rna, ModelAccessors) {
    const rna::Model model = rna::buildModel("A: GGCA B: UGCC", "((((&))))");
    EXPECT_EQ(model.sequence(), "GGCAUGCC");
    EXPECT_EQ(model.length(), 8);
    EXPECT_EQ(model.base(5), 'U');
    EXPECT_EQ(model.pairType(1, 8), "GC");
    EXPECT_EQ(model.chainOf(5).id, "B");
    EXPECT_THROW(model.chainOf(9), rna::RnaError);
    EXPECT_THROW(model.base(0), rna::RnaError);  // RNA-03 (rna.py: sequence[-1], the last base)
    EXPECT_THROW(model.base(9), rna::RnaError);
    EXPECT_THROW(rna::Model::fromValue(Value("x")), rna::RnaError);
    EXPECT_THROW(rna::Model::fromValue(Value(Table{{"pairs", Value(Array{Value(1)})}})), rna::RnaError);
}

}  // namespace
