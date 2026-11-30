// tip4p2005.py of MDATK 0.0.4.1 (MDATK's own code, ported; unchanged to 0.1.2): the TIP4P/2005 water box and
// frcmod for tleap (amber_helpers.hpp), with AM-05. Compiled without contraction into fused multiply-adds,
// so the M sites are Python's doubles.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "amber_text.hpp"
#include "mdbridge/core/errors.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/io/amber_helpers.hpp"
#include "mdbridge/io/amber_off.hpp"

namespace mdbridge::io::amber::tip4p2005 {

namespace {

using detail::U32;
using detail::toU32;
using detail::toUtf8;
namespace text = detail::amber;

// data/sources/nbfix/tip4p2005.tsv (Abascal & Vega, J. Chem. Phys. 123, 234505 (2005), Table I and section
// II; the gas constant of the helper), checked by tests/io/test_amber_files.cpp
constexpr Model kModel{93.2, 3.1589, 0.5564, 0.1546, 0.9572, 104.52, 1.987204e-3};

constexpr double kDegToRad = 3.141592653589793 / 180.0;  // CPython's math.radians: x * (pi / 180)

double radians(double degrees) { return degrees * kDegToRad; }

std::string fixed(double x, int precision) { return detail::fixed(x, 0, precision); }

// sum() of three floats as CPython 3.12 and later adds them (the start 0 plus the first, then Neumaier's
// compensated summation); Python 3.13 runs MDATK's helper in the parity cases
double pythonSum(const double (&values)[3]) {
    double sum = 0.0 + values[0];
    double c = 0.0;
    for (int i = 1; i < 3; ++i) {
        const double x = values[i];
        const double t = sum + x;
        if (std::fabs(sum) >= std::fabs(x)) {
            c += (sum - t) + x;
        } else {
            c += (x - t) + sum;
        }
        sum = t;
    }
    if (c != 0.0 && std::isfinite(c)) {
        sum += c;
    }
    return sum;
}

using Vec = std::vector<double>;

std::string position(const Vec& p) { return " " + fixed(p[0], 6) + " " + fixed(p[1], 6) + " " + fixed(p[2], 6); }

// The (Rmin/2 in Å, epsilon in kcal/mol) of OW
std::pair<double, double> nonbond() {
    return {kModel.sigma * std::pow(2.0, 1.0 / 6.0) / 2.0, kModel.epsilonOverK * kModel.gasConstant};
}

// _single_unit: the one-molecule unit TIP4P2005, laid out like T4E in AmberTools' solvents.lib
std::vector<std::string> singleUnit() {
    const double half = radians(kModel.angleHOH) / 2.0;
    const double r = kModel.distanceOH;
    const double d = kModel.distanceOM;
    const std::vector<Vec> pos{{0.0, 0.0, 0.0},
                               {r, 0.0, 0.0},
                               {r * std::cos(2.0 * half), r * std::sin(2.0 * half), 0.0},
                               {d * std::cos(half), d * std::sin(half), 0.0}};
    const std::string e = "!entry." + std::string(kUnit) + ".unit";
    const std::string qh = fixed(kModel.chargeH, 6);
    std::vector<std::string> out{
        e + ".atoms table  str name  str type  int typex  int resx  int flags  int seq  int elmnt  dbl chg",
        R"( "O" "OW" 0 1 131072 1 8 0.0)",
        R"( "H1" "HW" 0 1 131072 2 1 )" + qh,
        R"( "H2" "HW" 0 1 131072 3 1 )" + qh,
        R"( "EPW" "EP" 0 1 131072 4 0 )" + fixed(-2.0 * kModel.chargeH, 6),
        e + ".atomspertinfo table  str pname  str ptype  int ptypex  int pelmnt  dbl pchg",
        R"( "O" "OW" 0 -1 0.0)", R"( "H1" "HW" 0 -1 0.0)", R"( "H2" "HW" 0 -1 0.0)", R"( "EPW" "EP" 0 -1 0.0)",
        e + ".boundbox array dbl", " -1.000000", " 0.0", " 0.0", " 0.0", " 0.0",
        e + ".childsequence single int", " 2",
        e + ".connect array int", " 0", " 0",
        e + ".connectivity table  int atom1x  int atom2x  int flags",
        " 1 4 1", " 2 1 1", " 2 3 1", " 3 1 1",
        e + ".hierarchy table  str abovetype  int abovex  str belowtype  int belowx",
        R"( "U" 0 "R" 1)", R"( "R" 1 "A" 1)", R"( "R" 1 "A" 2)", R"( "R" 1 "A" 3)", R"( "R" 1 "A" 4)",
        e + ".name single str", " \"" + std::string(kUnit) + "\"",
        e + ".positions table  dbl x  dbl y  dbl z"};
    for (const Vec& p : pos) {
        out.push_back(position(p));
    }
    out.push_back(e + ".residueconnect table  int c1x  int c2x  int c3x  int c4x  int c5x  int c6x");
    out.emplace_back(" 0 0 0 0 0 0");
    out.push_back(e + ".residues table  str name  int seq  int childseq  int startatomx  str restype  int imagingx");
    out.emplace_back(R"( "WAT" 1 5 1 "w" 1)");
    out.push_back(e + ".residuesPdbSequenceNumber array int");
    out.emplace_back(" 0");
    out.push_back(e + ".solventcap array dbl");
    out.insert(out.end(), {" -1.000000", " 0.0", " 0.0", " 0.0", " 0.0"});
    out.push_back(e + ".velocities table  dbl x  dbl y  dbl z");
    out.insert(out.end(), 4, " 0.0 0.0 0.0");
    return out;
}

[[noreturn]] void refuse(const std::string& message) { throw core::ValueError(message); }

// The line with its last word (before any trailing white space) replaced: MDATK's re.sub(r"\S+$", ...),
// which kept the old word when the line ends in white space (AM-05)
std::string replaceLastWord(const std::string& line, const std::string& word) {
    const U32 s = toU32(line);
    std::size_t end = s.size();
    while (end > 0 && detail::isSpace(s[end - 1])) {
        --end;
    }
    std::size_t start = end;
    while (start > 0 && !detail::isSpace(s[start - 1])) {
        --start;
    }
    if (start == end) {
        return line;
    }
    return toUtf8(s.substr(0, start)) + word + toUtf8(s.substr(end));
}

}  // namespace

const Model& model() { return kModel; }

std::string frcmodText() {
    const auto [rminHalf, eps] = nonbond();
    const double hoh = kModel.angleHOH;
    const double rhh = 2.0 * kModel.distanceOH * std::sin(radians(hoh) / 2.0);
    // the zero-force-constant angles only satisfy tleap; their values are the real geometry
    const std::vector<std::string> lines{
        "TIP4P/2005 water (Abascal & Vega, J. Chem. Phys. 123, 234505 (2005)), frcmod.tip4pew layout",
        "MASS",
        "OW    16.0",
        "HW     1.008   0.000",
        "EP     0.0",
        "",
        "BOND",
        "OW-EP   553.000   " + fixed(kModel.distanceOM, 4),
        "OW-HW   553.0     " + fixed(kModel.distanceOH, 4),
        "HW-HW   553.0     " + fixed(rhh, 4),
        "",
        "ANGLE",
        "HW-OW-EP    0.0       " + fixed(hoh / 2.0, 2),
        "HW-OW-HW    100.      " + fixed(hoh, 2),
        "HW-HW-OW      0.      " + fixed((180.0 - hoh) / 2.0, 2),
        "",
        "DIHE",
        "X -HW-OW-X    2       0.0         0.0         1.0",
        "",
        "NONBON",
        "  OW       " + fixed(rminHalf, 6) + "  " + fixed(eps, 6),
        "  HW          0.0000  0.0000",
        "  EP       1.0       0.0",
        "",
        ""};
    std::string out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        out += (i > 0 ? "\n" : "") + lines[i];
    }
    return out;
}

std::string libraryText(std::string_view tip4pewboxText) {
    const std::vector<OffSection> secs = offSections(tip4pewboxText);
    if (secs.empty() || toUtf8(detail::strip(toU32(secs[0].header))) != "!!index array str" ||
        secs[0].lines.size() != 1 || toUtf8(detail::strip(toU32(secs[0].lines[0]))) != "\"TIP4PEWBOX\"") {
        refuse("not AmberTools' tip4pewbox.off (expected the single unit TIP4PEWBOX)");
    }
    std::map<std::string, const std::vector<std::string>*> body;  // field -> lines (a later section wins)
    for (std::size_t i = 1; i < secs.size(); ++i) {
        body[offField(secs[i].header)] = &secs[i].lines;
    }
    // AM-05: the tables the helper reads are there, their rows readable (MDATK: KeyError, IndexError)
    const auto table = [&body](const std::string& field) -> const std::vector<std::string>& {
        const auto it = body.find(field);
        if (it == body.end()) {
            refuse("TIP4PEWBOX has no " + field + " table");
        }
        return *it->second;
    };
    const std::vector<std::string>& atoms = table("atoms");
    std::vector<std::string> names;
    for (std::size_t k = 0; k < atoms.size(); ++k) {
        const std::vector<U32> words = detail::split(toU32(atoms[k]));
        if (words.empty()) {
            refuse("TIP4PEWBOX atoms table: line " + std::to_string(k + 1) + " is empty");
        }
        names.push_back(toUtf8(text::stripChar(words[0], U'"')));
    }
    static const std::vector<std::string> kWater{"O", "H1", "H2", "EPW"};
    bool ordered = !names.empty() && names.size() % 4 == 0;
    for (std::size_t i = 0; ordered && i < names.size(); i += 4) {
        ordered = std::equal(kWater.begin(), kWater.end(), names.begin() + static_cast<std::ptrdiff_t>(i));
    }
    if (!ordered) {
        refuse("unexpected atom order in TIP4PEWBOX (want O, H1, H2, EPW per water)");
    }
    const std::vector<std::string>& positions = table("positions");
    std::vector<Vec> pos;
    for (std::size_t k = 0; k < positions.size(); ++k) {
        Vec p;
        for (const U32& word : detail::split(toU32(positions[k]))) {
            p.push_back(core::pythonFloat(toUtf8(word)));  // Python's "could not convert string to float: 'x'"
        }
        if (p.size() != 3) {  // MDATK: "not enough values to unpack (expected 3, got 2)" (AM-05)
            refuse("TIP4PEWBOX positions table: line " + std::to_string(k + 1) + " has " + std::to_string(p.size()) +
                   " numbers, expected x y z");
        }
        pos.push_back(std::move(p));
    }
    if (pos.size() != names.size()) {
        refuse("TIP4PEWBOX atom and position counts differ");
    }
    // _m_site: M at d_OM from O along the bisector of the unit O-H vectors
    for (std::size_t i = 0; i < pos.size(); i += 4) {
        double u1[3];
        double u2[3];
        for (int k = 0; k < 3; ++k) {
            u1[k] = pos[i + 1][static_cast<std::size_t>(k)] - pos[i][static_cast<std::size_t>(k)];
            u2[k] = pos[i + 2][static_cast<std::size_t>(k)] - pos[i][static_cast<std::size_t>(k)];
        }
        const double n1 = std::sqrt(pythonSum({u1[0] * u1[0], u1[1] * u1[1], u1[2] * u1[2]}));
        const double n2 = std::sqrt(pythonSum({u2[0] * u2[0], u2[1] * u2[1], u2[2] * u2[2]}));
        const std::string degenerate = "TIP4PEWBOX water " + std::to_string(i / 4 + 1) +
                                       ": an O-H vector or the H-O-H bisector has zero length, so the M site "
                                       "cannot be placed";  // MDATK: ZeroDivisionError (AM-05)
        if (n1 == 0.0 || n2 == 0.0) {
            refuse(degenerate);
        }
        double bis[3];
        for (int k = 0; k < 3; ++k) {
            bis[k] = u1[k] / n1 + u2[k] / n2;
        }
        const double nb = std::sqrt(pythonSum({bis[0] * bis[0], bis[1] * bis[1], bis[2] * bis[2]}));
        if (nb == 0.0) {
            refuse(degenerate);
        }
        Vec m(3);
        for (int k = 0; k < 3; ++k) {
            m[static_cast<std::size_t>(k)] = pos[i][static_cast<std::size_t>(k)] + kModel.distanceOM * bis[k] / nb;
        }
        pos[i + 3] = std::move(m);
    }
    const std::string qh = fixed(kModel.chargeH, 6);
    const std::map<std::string, std::string> charge{{"H1", qh}, {"H2", qh}, {"EPW", fixed(-2.0 * kModel.chargeH, 6)}};
    std::vector<std::string> out{"!!index array str", " \"" + std::string(kBoxUnit) + "\"",
                                 " \"" + std::string(kUnit) + "\""};
    const std::string from = "!entry.TIP4PEWBOX.";
    for (std::size_t i = 1; i < secs.size(); ++i) {
        const OffSection& sec = secs[i];
        const std::string field = offField(sec.header);
        std::string head = sec.header;
        if (const std::size_t at = head.find(from); at != std::string::npos) {
            head.replace(at, from.size(), "!entry." + std::string(kBoxUnit) + ".");
        }
        out.push_back(std::move(head));
        if (field == "atoms") {  // zip(names, lines)
            for (std::size_t k = 0; k < sec.lines.size() && k < names.size(); ++k) {
                const auto it = charge.find(names[k]);
                out.push_back(replaceLastWord(sec.lines[k], it == charge.end() ? "0.0" : it->second));
            }
        } else if (field == "positions") {
            for (const Vec& p : pos) {
                out.push_back(position(p));
            }
        } else {
            out.insert(out.end(), sec.lines.begin(), sec.lines.end());
        }
    }
    for (std::string& line : singleUnit()) {
        out.push_back(std::move(line));
    }
    std::string result;
    for (const std::string& line : out) {
        result += line;
        result += '\n';
    }
    return result;
}

std::string boxPath(std::string_view source) {
    const std::string src(source);
    if (!text::isDirectory(src)) {
        return src;
    }
    return text::joinPath(text::joinPath(text::joinPath(text::joinPath(src, "dat"), "leap"), "lib"), "tip4pewbox.off");
}

std::vector<std::string> amberFiles() { return {"dat/leap/lib/tip4pewbox.off"}; }

HelperRun run(std::string_view source, std::string_view outputDir) {
    HelperRun result;
    const std::string out(outputDir);
    const std::string src = boxPath(source);
    try {
        const std::string box = libraryText(toUtf8(text::readText(src)));
        text::makedirs(out);
        for (const auto& [name, body] : {std::pair<std::string, std::string>{"tip4p2005box.off", box},
                                         std::pair<std::string, std::string>{"frcmod.tip4p2005", frcmodText()}}) {
            const std::string path = text::joinPath(out, name);
            text::writeText(path, body);
            result.written.push_back(path);
        }
    } catch (const text::FileError& error) {
        result.status = 1;
        result.messages = std::string("ERROR: ") + error.what() + "\n";
        return result;
    } catch (const core::ValueError& error) {
        result.status = 1;
        result.messages = std::string("ERROR: ") + error.what() + "\n";
        return result;
    }
    result.messages = out + ": tip4p2005box.off (" + std::string(kBoxUnit) + ", " + std::string(kUnit) +
                      ") and frcmod.tip4p2005 written from " + src + "\n";
    return result;
}

}  // namespace mdbridge::io::amber::tip4p2005
