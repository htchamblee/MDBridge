// The workflow generators' tables (tables.hpp) and mg_params.py's frcmod / ParmEd texts.

#include "mdbridge/workflow/tables.hpp"

#include <algorithm>
#include <stdexcept>

#include "mdbridge/core/json.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/text.hpp"

namespace mdbridge::workflow::tables {

namespace data {
#include "tables.inc"
}  // namespace data

std::span<const ForceField> forceFields() { return data::kForceFields; }
std::span<const Water> waters() { return data::kWaters; }
std::string_view defaultStrip() { return data::kDefaultStrip; }
std::string_view solventMask() { return data::kSolventMask; }
std::span<const LjPair> nbfixPairs() { return data::kNbfixPairs; }
std::span<const std::string_view> nbfix19Lines() { return data::kNbfix19Lines; }
std::span<const std::string_view> bph0Lines() { return data::kBph0Lines; }
std::span<const std::string_view> lrnaNote() { return data::kLrnaNote; }
std::span<const HbondAtoms> hbondAtoms() { return data::kHbondAtoms; }
std::span<const std::string_view> canonicalPairs() { return data::kCanonicalPairs; }
std::span<const std::string_view> wobblePairs() { return data::kWobblePairs; }
std::span<const MgModel> mgModels() { return data::kMgModels; }
std::span<const MgCitation> mgCitations() { return data::kMgCitations; }
std::span<const MgResource> mgResources() { return data::kMgResources; }
std::span<const MgSet> mgSets() { return data::kMgSets; }

std::span<const MgPair> mgRnaPairs(const MgSet& set) {
    return std::span<const MgPair>(data::kMgRnaPairs).subspan(set.first_pair, set.pair_count);
}

const MgSet* findMgSet(std::string_view model, std::string_view water) {
    for (const MgSet& set : data::kMgSets) {
        if (set.model == model && set.water == water) {
            return &set;
        }
    }
    return nullptr;
}

std::optional<std::string_view> mgModelName(std::string_view model) {
    for (const MgModel& entry : data::kMgModels) {
        if (entry.id == model) {
            return entry.name;
        }
    }
    return std::nullopt;
}

std::optional<std::string_view> mgCitation(std::string_view water) {
    for (const MgCitation& entry : data::kMgCitations) {
        if (entry.water == water) {
            return entry.text;
        }
    }
    return std::nullopt;
}

std::optional<std::string_view> mgResource(std::string_view model, std::string_view water) {
    for (const MgResource& entry : data::kMgResources) {
        if (entry.model == model && entry.water == water) {
            return entry.resource;
        }
    }
    return std::nullopt;
}

// MgSet.rmin_half: self.ion[0] * 10.0 * TWO_SIXTH / 2.0, evaluated left to right as Python does
double mgRminHalf(const MgSet& set) {
    return set.ion_sigma_nm * 10.0 * kTwoSixth / 2.0;
}

double mgEpsKcal(const MgSet& set) {
    return set.ion_epsilon_kj / kKjPerKcal;
}

std::pair<double, double> amberPair(double sigmaNm, double epsilonKj) {
    return {sigmaNm * 10.0 * kTwoSixth, epsilonKj / kKjPerKcal};
}

namespace {

const MgSet& setOf(std::string_view model, std::string_view water) {
    const MgSet* set = findMgSet(model, water);
    if (set == nullptr) {
        throw std::out_of_range("no Mg2+ set " + std::string(model) + " / " + std::string(water));
    }
    return *set;
}

std::string repr(double x) {
    return core::pythonFloatRepr(x);
}

std::string fixed8(double x) {
    return text::format(core::Value(x), ".8f");
}

std::string required(std::optional<std::string_view> text, std::string_view what) {
    if (!text) {
        throw std::out_of_range("no Mg2+ " + std::string(what));
    }
    return std::string(*text);
}

}  // namespace

std::string mgFrcmodText(std::string_view model, std::string_view water, std::string_view waterLabel, bool chloride) {
    const MgSet& p = setOf(model, water);
    const double clRmin = p.chloride_sigma_nm * 10.0 * kTwoSixth / 2.0;
    const double clEps = p.chloride_epsilon_kj / kKjPerKcal;
    std::string out = required(mgModelName(model), "model " + std::string(model)) + " Mg2+ for " +
                      std::string(waterLabel) + " water (" + required(mgCitation(water), "citation") + "); sigma " +
                      repr(p.ion_sigma_nm) + " nm, epsilon " + repr(p.ion_epsilon_kj) + " kJ/mol";
    if (chloride) {
        out += "; Cl- " + std::string(p.chloride) + ": sigma " + repr(p.chloride_sigma_nm) + " nm, epsilon " +
               repr(p.chloride_epsilon_kj) + " kJ/mol";
    }
    out += "\nMASS\nMg2+ 24.305\n";
    if (chloride) {
        out += "Cl-  35.45\n";
    }
    out += "\nNONB\n  Mg2+     " + fixed8(mgRminHalf(p)) + "  " + fixed8(mgEpsKcal(p)) + "\n";
    if (chloride) {
        out += "  Cl-      " + fixed8(clRmin) + "  " + fixed8(clEps) + "\n";
    }
    return out + "\n";
}

std::vector<std::string> mgParmedLines(std::string_view model, std::string_view water, std::string_view waterLabel,
                                       std::string_view frcmod, bool chloride) {
    const MgSet& p = setOf(model, water);
    const std::string name = required(mgModelName(model), "model " + std::string(model));
    std::vector<std::string> lines = {
        "#",
        "# " + name + " Mg2+ for " + std::string(waterLabel) + " water: " + required(mgCitation(water), "citation"),
        "# The ion's own Lennard-Jones terms come from " + std::string(frcmod) + " (Mg2+-water follows the",
        "# Lorentz-Berthelot rule); below are the authors' explicit Mg2+-RNA pair terms for every",
        "# parmBSC0chiOL3 atom type, converted from",
        "# " + std::string(p.source),
        "# (Rmin_ij = 2^(1/6) sigma_ij, epsilon in kcal/mol).  They come after every addLJType,",
        "# which would reset the pair terms of the atoms it moves to a new type."};
    const std::span<const MgPair> pairs = mgRnaPairs(p);
    for (const MgPair& pair : pairs) {
        const auto [rmin, e] = amberPair(pair.sigma_nm, pair.epsilon_kj);
        std::string mask;
        for (const char c : pair.rna_type) {  // N* is a type name, not a wildcard
            if (c == '*') {
                mask += '\\';
            }
            mask += c;
        }
        lines.push_back("changeLJPair :MG @%" + mask + " " + fixed8(rmin) + " " + fixed8(e));
    }
    lines.emplace_back("# phosphate oxygens retyped by the CP correction (O2 -> OP, OS -> OR) get the O2 / OS terms;");
    lines.emplace_back("# ParmEd skips these two lines when no atom has those types");
    for (const auto& [type, source] : {std::pair<std::string_view, std::string_view>{"OP", "O2"}, {"OR", "OS"}}) {
        const auto found = std::find_if(pairs.begin(), pairs.end(),
                                        [source = source](const MgPair& pair) { return pair.rna_type == source; });
        if (found == pairs.end()) {
            throw std::out_of_range("the Mg2+ set has no " + std::string(source) + " pair");  // p.rna[src]: KeyError
        }
        const auto [rmin, e] = amberPair(found->sigma_nm, found->epsilon_kj);
        lines.push_back("changeLJPair :MG @%" + std::string(type) + " " + fixed8(rmin) + " " + fixed8(e));
    }
    if (chloride) {
        const auto [rmin, e] = amberPair(p.mg_cl_sigma_nm, p.mg_cl_epsilon_kj);
        lines.push_back("# Mg2+-Cl- pair term (optimised with the " + std::string(p.chloride) + " Cl- model)");
        lines.push_back("changeLJPair :MG :Cl- " + fixed8(rmin) + " " + fixed8(e));
    }
    return lines;
}

}  // namespace mdbridge::workflow::tables
