// Cluster profiles: a port of MDATK 0.1.4.1's mdatk/clusters.py (clusters.hpp; docs/DIFFERENCES.md CL-01 ...
// CL-07). The run logs are scanned by hand where MDATK uses regular expressions (re.M and re.S patterns over
// whole logs, which std::regex can neither anchor per line portably nor run over megabytes without deep
// recursion); each scanner says which pattern it follows.
#include "mdbridge/workflow/clusters.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <regex>
#include <span>
#include <system_error>
#include <utility>

#include <sys/stat.h>
#include <sys/types.h>

#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/settings.hpp"
#include "mdbridge/core/text.hpp"
#include "mdbridge/core/toml_writer.hpp"
#include "mdbridge/workflow/text.hpp"

namespace mdbridge::workflow::clusters {

namespace fs = std::filesystem;
using core::Array;
using core::Table;
using core::Value;

namespace {

constexpr std::size_t npos = std::string_view::npos;

// ---------------------------------------------------------------------------- Python's values

// bool(value) of a TOML value
bool truthy(const Value& value) {
    switch (value.type()) {
        case Value::Type::Null: return false;
        case Value::Type::Bool: return *value.get<bool>();
        case Value::Type::Int: return *value.get<std::int64_t>() != 0;
        case Value::Type::Float: return *value.get<double>() != 0.0;
        case Value::Type::String: return !value.get<std::string>()->empty();
        case Value::Type::Array: return !value.get<Array>()->empty();
        case Value::Type::Table: return !value.get<Table>()->empty();
        case Value::Type::DateTime: return true;
    }
    return true;
}

// float(value); nullopt where Python raises (TypeError, ValueError)
std::optional<double> toFloat(const Value& value) {
    if (const bool* b = value.get<bool>()) return *b ? 1.0 : 0.0;
    if (const std::int64_t* i = value.get<std::int64_t>()) return static_cast<double>(*i);
    if (const double* d = value.get<double>()) return *d;
    if (const std::string* s = value.get<std::string>()) return core::tryPythonFloat(*s);
    return std::nullopt;
}

// clusters._positive: a finite number above zero (never a bool)
std::optional<double> positive(const Value* value) {
    if (!value || value->get<bool>()) return std::nullopt;
    const std::optional<double> v = toFloat(*value);
    if (!v || !std::isfinite(*v) || *v <= 0) return std::nullopt;
    return v;
}

std::string textOf(const Value* value) { return value ? core::pythonStr(*value) : std::string(); }

const Value* entry(const Table& table, std::string_view key) {
    for (const auto& [k, v] : table) {
        if (k == key) return &v;
    }
    return nullptr;
}

bool known(std::string_view key, std::span<const std::string_view> names) {
    return std::find(names.begin(), names.end(), key) != names.end();
}

Table extras(const Table& table, std::span<const std::string_view> names) {
    Table out;
    for (const auto& [k, v] : table) {
        if (!known(k, names)) out.emplace_back(k, v);
    }
    return out;
}

// the tables of a list entry (a file edited by hand may hold anything)
std::vector<const Table*> rows(const Table& data, std::string_view key) {
    std::vector<const Table*> out;
    const Value* value = entry(data, key);
    const Array* items = value ? value->get<Array>() : nullptr;
    if (!items) return out;
    for (const Value& item : *items) {
        if (const Table* t = item.get<Table>()) out.push_back(t);
    }
    return out;
}

Queue queueFrom(const Table& data) {
    Queue q;
    if (const Value* v = entry(data, "name")) q.name = textOf(v);
    if (const Value* v = entry(data, "directives")) q.directives = textOf(v);
    q.maxHours = positive(entry(data, "max_hours")).value_or(Queue{}.maxHours);
    static constexpr std::array<std::string_view, 3> names{"name", "max_hours", "directives"};
    q.extra = extras(data, names);
    return q;
}

std::optional<Benchmark> benchmarkFrom(const Table& data) {
    const std::optional<double> atoms = positive(entry(data, "atoms"));
    const std::optional<double> dt = positive(entry(data, "dt"));
    const std::optional<double> sPerNs = positive(entry(data, "s_per_ns"));
    const Value* gpu = entry(data, "gpu");
    if (!gpu || !atoms || !dt || !sPerNs || *atoms < 1 || *atoms >= 9.0e18) return std::nullopt;
    Benchmark b;
    b.gpu = textOf(gpu);
    b.atoms = static_cast<std::int64_t>(*atoms);  // int(): towards zero
    b.dt = *dt;
    b.sPerNs = *sPerNs;
    b.when = textOf(entry(data, "when"));
    b.source = textOf(entry(data, "source"));
    const Value* engine = entry(data, "engine");
    b.engine = engine && truthy(*engine) ? textOf(engine) : std::string("pmemd");  // older files: pmemd.cuda runs
    if (!knownEngine(b.engine)) b.engine = "pmemd";
    static constexpr std::array<std::string_view, 7> names{"gpu", "atoms", "dt", "s_per_ns", "when", "source", "engine"};
    b.extra = extras(data, names);
    return b;
}

constexpr std::array<std::string_view, 12> kProfileKeys{
    "name", "header", "gpu", "queues", "cushion", "time_directive", "submit", "benchmarks",
    "module_amber", "module_openmm", "module_gromacs", "module_namd"};
constexpr std::array<std::string_view, 1> kFileKeys{"profile"};

Profile profileFrom(const Table& data) {
    Profile p;
    const auto str = [&](std::string_view key, std::string& field) {
        if (const Value* v = entry(data, key)) field = textOf(v);
    };
    str("name", p.name);
    str("header", p.header);
    str("gpu", p.gpu);
    str("time_directive", p.timeDirective);
    str("submit", p.submit);
    str("module_amber", p.moduleAmber);
    str("module_openmm", p.moduleOpenmm);
    str("module_gromacs", p.moduleGromacs);
    str("module_namd", p.moduleNamd);
    if (const Value* v = entry(data, "cushion")) p.cushion = clampCushion(*v);
    p.queues.clear();
    for (const Table* q : rows(data, "queues")) p.queues.push_back(queueFrom(*q));
    if (p.queues.empty()) p.queues.emplace_back();
    for (const Table* b : rows(data, "benchmarks")) {
        if (std::optional<Benchmark> bench = benchmarkFrom(*b)) p.benchmarks.push_back(std::move(*bench));
    }
    p.extra = extras(data, kProfileKeys);
    return p;
}

void append(Table& table, const Table& more) { table.insert(table.end(), more.begin(), more.end()); }

Value queueValue(const Queue& q) {
    Table t{{"name", Value(q.name)}, {"max_hours", Value(q.maxHours)}, {"directives", Value(q.directives)}};
    append(t, q.extra);
    return Value(std::move(t));
}

Value benchmarkValue(const Benchmark& b) {
    Table t{{"gpu", Value(b.gpu)},       {"atoms", Value(b.atoms)},   {"dt", Value(b.dt)},
            {"s_per_ns", Value(b.sPerNs)}, {"when", Value(b.when)}, {"source", Value(b.source)},
            {"engine", Value(b.engine)}};
    append(t, b.extra);
    return Value(std::move(t));
}

// dataclasses.asdict(profile): the fields in their order, then the kept entries
Value profileValue(const Profile& p) {
    Array queues;
    for (const Queue& q : p.queues) queues.push_back(queueValue(q));
    Array benchmarks;
    for (const Benchmark& b : p.benchmarks) benchmarks.push_back(benchmarkValue(b));
    Table t{{"name", Value(p.name)},
            {"header", Value(p.header)},
            {"gpu", Value(p.gpu)},
            {"queues", Value(std::move(queues))},
            {"cushion", Value(p.cushion)},
            {"time_directive", Value(p.timeDirective)},
            {"submit", Value(p.submit)},
            {"benchmarks", Value(std::move(benchmarks))},
            {"module_amber", Value(p.moduleAmber)},
            {"module_openmm", Value(p.moduleOpenmm)},
            {"module_gromacs", Value(p.moduleGromacs)},
            {"module_namd", Value(p.moduleNamd)}};
    append(t, p.extra);
    return Value(std::move(t));
}

// ---------------------------------------------------------------------------- text scanning

bool space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v' || (c >= '\x1c' && c <= '\x1f');
}
bool digit(char c) { return c >= '0' && c <= '9'; }

std::size_t skipSpace(std::string_view t, std::size_t p) {
    while (p < t.size() && space(t[p])) ++p;
    return p;
}

std::size_t skipDigits(std::string_view t, std::size_t p) {
    while (p < t.size() && digit(t[p])) ++p;
    return p;
}

// [0-9.]+ ; npos when none
std::size_t plainNumber(std::string_view t, std::size_t p) {
    std::size_t q = p;
    while (q < t.size() && (digit(t[q]) || t[q] == '.')) ++q;
    return q == p ? npos : q;
}

// [0-9.]+(?:[eE][-+]?\d+)? greedy; `withExponent` false: the form without the exponent (backtracking)
std::size_t number(std::string_view t, std::size_t p, bool withExponent = true) {
    const std::size_t q = plainNumber(t, p);
    if (q == npos || !withExponent) return q;
    if (q < t.size() && (t[q] == 'e' || t[q] == 'E')) {
        std::size_t r = q + 1;
        if (r < t.size() && (t[r] == '+' || t[r] == '-')) ++r;
        const std::size_t s = skipDigits(t, r);
        if (s > r) return s;
    }
    return q;
}

bool startsAt(std::string_view t, std::size_t p, std::string_view what) { return t.substr(p, what.size()) == what; }

// the (begin, end) of every line (end: before its '\n')
std::vector<std::pair<std::size_t, std::size_t>> lineSpans(std::string_view t) {
    std::vector<std::pair<std::size_t, std::size_t>> out;
    std::size_t begin = 0;
    while (begin <= t.size()) {
        const std::size_t end = t.find('\n', begin);
        out.emplace_back(begin, end == npos ? t.size() : end);
        if (end == npos) break;
        begin = end + 1;
    }
    return out;
}

std::string_view slice(std::string_view t, std::size_t begin, std::size_t end) { return t.substr(begin, end - begin); }

// Python's text mode with errors="replace": UTF-8 (U+FFFD for what is not), universal newlines
std::string readLogText(const fs::path& path, bool& ok) {
    std::ifstream in(path, std::ios::binary);
    ok = static_cast<bool>(in);
    if (!ok) return {};
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) {
        ok = false;
        return {};
    }
    const std::string decoded = core::encodeUtf8(core::decodeUtf8(bytes));
    std::string out;
    out.reserve(decoded.size());
    for (std::size_t i = 0; i < decoded.size(); ++i) {
        if (decoded[i] == '\r') {
            out += '\n';
            if (i + 1 < decoded.size() && decoded[i + 1] == '\n') ++i;
        } else {
            out += decoded[i];
        }
    }
    return out;
}

// os.path.getmtime as a local date (datetime.date.fromtimestamp(...).isoformat())
std::optional<std::string> modifiedDate(const fs::path& path) {
#ifdef _WIN32
    struct _stat64 st {};
    if (_wstat64(path.c_str(), &st) != 0) return std::nullopt;
    const std::time_t seconds = static_cast<std::time_t>(st.st_mtime);
    std::tm local{};
    if (localtime_s(&local, &seconds) != 0) return std::nullopt;
#else
    struct stat st {};
    if (::stat(path.c_str(), &st) != 0) return std::nullopt;
    const std::time_t seconds = st.st_mtime;
    std::tm local{};
    if (!localtime_r(&seconds, &local)) return std::nullopt;
#endif
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%04d-%02d-%02d", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
    return std::string(buffer);
}

// os.path.abspath
std::string absolutePath(const fs::path& path) {
#ifdef _WIN32
    std::error_code ec;
    const fs::path full = fs::absolute(path, ec);
    return core::pathToUtf8((ec ? path : full).lexically_normal());
#else
    return core::posixpath::abspath(core::pathToUtf8(path), core::currentDirectory());
#endif
}

// a log's date and absolute path; nullopt when its date cannot be read (OSError)
std::optional<Benchmark> stamped(Benchmark b, const fs::path& path) {
    const std::optional<std::string> when = modifiedDate(path);
    if (!when) return std::nullopt;
    b.when = *when;
    b.source = absolutePath(path);
    if (!(b.sPerNs > 0 && b.atoms > 0 && b.dt > 0)) return std::nullopt;
    return b;
}

// the byte offset of the first `count` characters (code points) of UTF-8 text
std::size_t characters(std::string_view t, std::size_t count) {
    std::size_t p = 0;
    for (std::size_t n = 0; p < t.size() && n < count; ++n) {
        ++p;
        while (p < t.size() && (static_cast<unsigned char>(t[p]) & 0xC0) == 0x80) ++p;
    }
    return p;
}

// ---- pmemd (clusters._GPU, _NATOM, _DT, _DT_RUN, _ALL)

// CUDA Device Name:\s*(.+)  then .strip()
std::optional<std::string> pmemdGpu(std::string_view t) {
    constexpr std::string_view key = "CUDA Device Name:";
    for (std::size_t at = t.find(key); at != npos; at = t.find(key, at + 1)) {
        const std::size_t from = at + key.size();
        const std::size_t p = skipSpace(t, from);
        if (p < t.size()) {  // a non-blank character: the rest of its line
            const std::size_t end = std::min(t.find('\n', p), t.size());
            return core::pythonStrip(slice(t, p, end));
        }
        // \s* gives back a blank that is no line break: .+ matches it, and strip() leaves nothing
        for (std::size_t q = p; q > from; --q) {
            if (t[q - 1] != '\n') return std::string();
        }
    }
    return std::nullopt;
}

// NATOM\s*=\s*(\d+)
std::optional<std::string> pmemdNatom(std::string_view t) {
    for (std::size_t at = t.find("NATOM"); at != npos; at = t.find("NATOM", at + 1)) {
        std::size_t p = skipSpace(t, at + 5);
        if (p >= t.size() || t[p] != '=') continue;
        p = skipSpace(t, p + 1);
        const std::size_t end = skipDigits(t, p);
        if (end > p) return std::string(slice(t, p, end));
    }
    return std::nullopt;
}

bool wordCharacterBefore(std::string_view t, std::size_t p) {
    if (p == 0) return false;
    const unsigned char c = static_cast<unsigned char>(t[p - 1]);
    if (c >= 0x80) {  // the last character before p
        std::size_t start = p - 1;
        while (start > 0 && (static_cast<unsigned char>(t[start]) & 0xC0) == 0x80) --start;
        const std::u32string decoded = core::decodeUtf8(slice(t, start, p));
        return !decoded.empty() && core::isPythonWordCharacter(decoded.back());
    }
    return std::isalnum(c) != 0 || c == '_';
}

// \bdt\s*=\s*([0-9.]+(?:[eE][-+]?\d+)?)
std::optional<std::string> pmemdDt(std::string_view t) {
    for (std::size_t at = t.find("dt"); at != npos; at = t.find("dt", at + 1)) {
        if (wordCharacterBefore(t, at)) continue;
        std::size_t p = skipSpace(t, at + 2);
        if (p >= t.size() || t[p] != '=') continue;
        p = skipSpace(t, p + 1);
        const std::size_t end = number(t, p);
        if (end != npos) return std::string(slice(t, p, end));
    }
    return std::nullopt;
}

// ^\s*t\s*=\s*[-+0-9.]+\s*,\s*dt\s*=\s*([0-9.]+)   (re.M): the time step pmemd reports
std::optional<std::string> pmemdRunDt(std::string_view t) {
    for (const auto& [begin, end] : lineSpans(t)) {
        (void)end;
        std::size_t p = skipSpace(t, begin);
        if (p >= t.size() || t[p] != 't') continue;
        p = skipSpace(t, p + 1);
        if (p >= t.size() || t[p] != '=') continue;
        p = skipSpace(t, p + 1);
        const std::size_t q = p;
        while (p < t.size() && (digit(t[p]) || t[p] == '.' || t[p] == '-' || t[p] == '+')) ++p;
        if (p == q) continue;
        p = skipSpace(t, p);
        if (p >= t.size() || t[p] != ',') continue;
        p = skipSpace(t, p + 1);
        if (!startsAt(t, p, "dt")) continue;
        p = skipSpace(t, p + 2);
        if (p >= t.size() || t[p] != '=') continue;
        p = skipSpace(t, p + 1);
        const std::size_t stop = plainNumber(t, p);
        if (stop != npos) return std::string(slice(t, p, stop));
    }
    return std::nullopt;
}

// Average timings for all steps:.*?seconds/ns\s*=\s*([0-9.]+)   (re.S, findall): the last
std::optional<std::string> pmemdAllSteps(std::string_view t) {
    constexpr std::string_view head = "Average timings for all steps:";
    constexpr std::string_view unit = "seconds/ns";
    std::optional<std::string> last;
    std::size_t from = 0;
    while (true) {
        const std::size_t at = t.find(head, from);
        if (at == npos) break;
        bool matched = false;
        for (std::size_t u = t.find(unit, at + head.size()); u != npos; u = t.find(unit, u + 1)) {
            std::size_t p = skipSpace(t, u + unit.size());
            if (p >= t.size() || t[p] != '=') continue;
            p = skipSpace(t, p + 1);
            const std::size_t end = plainNumber(t, p);
            if (end == npos) continue;
            last = std::string(slice(t, p, end));
            from = end;
            matched = true;
            break;
        }
        if (!matched) from = at + 1;
    }
    return last;
}

// ---- OpenMM (clusters._OMM_*)

constexpr std::string_view kOpenmm = "MDATK-OpenMM";
constexpr std::string_view kOpenmmFinished = "MDATK-OpenMM: run finished";

// the lines that start with `prefix` (re.M ^prefix): the position after the prefix
std::vector<std::size_t> afterPrefix(std::string_view t, std::string_view prefix) {
    std::vector<std::size_t> out;
    for (const auto& [begin, end] : lineSpans(t)) {
        if (startsAt(t, begin, prefix) && begin + prefix.size() <= end) out.push_back(begin + prefix.size());
    }
    return out;
}

// ^prefix\s*(\S+)
std::optional<std::string> firstToken(std::string_view t, std::string_view prefix) {
    for (std::size_t at : afterPrefix(t, prefix)) {
        const std::size_t p = skipSpace(t, at);
        std::size_t q = p;
        while (q < t.size() && !space(t[q])) ++q;
        if (q > p) return std::string(slice(t, p, q));
    }
    return std::nullopt;
}

// ^prefix\s*(.+?)\s*$
std::optional<std::string> restOfLine(std::string_view t, std::string_view prefix) {
    for (std::size_t at : afterPrefix(t, prefix)) {
        const std::size_t p = skipSpace(t, at);
        if (p >= t.size()) continue;
        const std::size_t end = std::min(t.find('\n', p), t.size());
        std::size_t stop = end;
        while (stop > p + 1 && space(t[stop - 1])) --stop;
        return std::string(slice(t, p, stop));
    }
    return std::nullopt;
}

// ^prefix\s*(\d+)
std::optional<std::string> firstDigits(std::string_view t, std::string_view prefix) {
    for (std::size_t at : afterPrefix(t, prefix)) {
        const std::size_t p = skipSpace(t, at);
        const std::size_t end = skipDigits(t, p);
        if (end > p) return std::string(slice(t, p, end));
    }
    return std::nullopt;
}

// ^prefix\s*([0-9.]+(?:[eE][-+]?\d+)?)
std::optional<std::string> firstNumber(std::string_view t, std::string_view prefix) {
    for (std::size_t at : afterPrefix(t, prefix)) {
        const std::size_t p = skipSpace(t, at);
        const std::size_t end = number(t, p);
        if (end != npos) return std::string(slice(t, p, end));
    }
    return std::nullopt;
}

// ^MDATK-OpenMM speed:.*?=\s*(number)\s*s/ns   (findall)
std::vector<std::string> openmmSpeeds(std::string_view t) {
    std::vector<std::string> out;
    constexpr std::string_view prefix = "MDATK-OpenMM speed:";
    for (const auto& [begin, end] : lineSpans(t)) {
        if (!startsAt(t, begin, prefix)) continue;
        for (std::size_t eq = t.find('=', begin + prefix.size()); eq != npos && eq < end; eq = t.find('=', eq + 1)) {
            const std::size_t p = skipSpace(t, eq + 1);
            bool found = false;
            for (bool exponent : {true, false}) {
                const std::size_t stop = number(t, p, exponent);
                if (stop == npos) break;
                if (startsAt(t, skipSpace(t, stop), "s/ns")) {
                    out.emplace_back(slice(t, p, stop));
                    found = true;
                    break;
                }
            }
            if (found) break;
        }
    }
    return out;
}

bool lineStartsWithAndContains(std::string_view t, std::string_view prefix, std::string_view inside,
                               bool wordBoundary) {
    for (const auto& [begin, end] : lineSpans(t)) {
        if (!startsAt(t, begin, prefix) || begin + prefix.size() > end) continue;
        const std::size_t after = begin + prefix.size();
        if (wordBoundary && after < end) {  // \b after AMOEBA: no word character follows
            const std::u32string next = core::decodeUtf8(slice(t, after, std::min(end, after + 4)));
            if (!next.empty() && core::isPythonWordCharacter(next.front())) continue;
        }
        if (inside.empty() || slice(t, after, end).find(inside) != npos) return true;
    }
    return false;
}

// ---- NAMD (clusters._NAMD*)

// binding to CUDA device \d+ on [^:]*:\s*'([^']+)'
std::optional<std::string> namdGpu(std::string_view t) {
    constexpr std::string_view key = "binding to CUDA device ";
    for (std::size_t at = t.find(key); at != npos; at = t.find(key, at + 1)) {
        std::size_t p = at + key.size();
        const std::size_t d = skipDigits(t, p);
        if (d == p || !startsAt(t, d, " on ")) continue;
        const std::size_t colon = t.find(':', d + 4);
        if (colon == npos) continue;
        p = skipSpace(t, colon + 1);
        if (p >= t.size() || t[p] != '\'') continue;
        const std::size_t close = t.find('\'', p + 1);
        if (close == npos || close == p + 1) continue;
        return std::string(slice(t, p + 1, close));
    }
    return std::nullopt;
}

// ^Info:\s+(\d+)\s+ATOMS\s*$
std::optional<std::string> namdAtoms(std::string_view t) {
    for (const auto& [begin, end] : lineSpans(t)) {
        if (!startsAt(t, begin, "Info:")) continue;
        std::size_t p = begin + 5;
        if (p >= t.size() || !space(t[p])) continue;
        p = skipSpace(t, p);
        const std::size_t d = skipDigits(t, p);
        if (d == p || d >= t.size() || !space(t[d])) continue;
        const std::size_t a = skipSpace(t, d);
        if (!startsAt(t, a, "ATOMS")) continue;
        const std::size_t after = a + 5;
        const std::size_t lineEnd = std::min(t.find('\n', after), t.size());
        bool blank = true;
        for (std::size_t i = after; i < lineEnd; ++i) blank = blank && space(t[i]);
        if (blank) return std::string(slice(t, p, d));
    }
    return std::nullopt;
}

// ^Info:\s+TIMESTEP\s+(number)
std::optional<std::string> namdTimestep(std::string_view t) {
    for (const auto& [begin, end] : lineSpans(t)) {
        (void)end;
        if (!startsAt(t, begin, "Info:")) continue;
        std::size_t p = begin + 5;
        if (p >= t.size() || !space(t[p])) continue;
        p = skipSpace(t, p);
        if (!startsAt(t, p, "TIMESTEP")) continue;
        p += 8;
        if (p >= t.size() || !space(t[p])) continue;
        p = skipSpace(t, p);
        const std::size_t stop = number(t, p);
        if (stop != npos) return std::string(slice(t, p, stop));
    }
    return std::nullopt;
}

// ^TCL: Running for (\d+) steps   (findall)
std::vector<std::string> namdRuns(std::string_view t) {
    std::vector<std::string> out;
    constexpr std::string_view prefix = "TCL: Running for ";
    for (std::size_t at : afterPrefix(t, prefix)) {
        const std::size_t d = skipDigits(t, at);
        if (d > at && startsAt(t, d, " steps")) out.emplace_back(slice(t, at, d));
    }
    return out;
}

// ^Info: Benchmark time:.*?(number)\s+days/ns   (findall)
std::vector<std::string> namdBenchmarks(std::string_view t) {
    std::vector<std::string> out;
    constexpr std::string_view prefix = "Info: Benchmark time:";
    for (const auto& [begin, end] : lineSpans(t)) {
        if (!startsAt(t, begin, prefix)) continue;
        for (std::size_t p = begin + prefix.size(); p < end; ++p) {
            bool found = false;
            for (bool exponent : {true, false}) {
                const std::size_t stop = number(t, p, exponent);
                if (stop == npos) break;
                if (stop < t.size() && space(t[stop]) && startsAt(t, skipSpace(t, stop), "days/ns")) {
                    out.emplace_back(slice(t, p, stop));
                    found = true;
                    break;
                }
            }
            if (found) break;
        }
    }
    return out;
}

// ^WallClock:\s*([0-9.]+)   (findall)
std::vector<std::string> namdWallClocks(std::string_view t) {
    std::vector<std::string> out;
    for (std::size_t at : afterPrefix(t, "WallClock:")) {
        const std::size_t p = skipSpace(t, at);
        const std::size_t stop = plainNumber(t, p);
        if (stop != npos) out.emplace_back(slice(t, p, stop));
    }
    return out;
}

bool namdLog(std::string_view t) {  // ^Info: NAMD \d   in the first 20000 characters
    const std::string_view head = t.substr(0, characters(t, 20000));
    for (std::size_t at : afterPrefix(head, "Info: NAMD ")) {
        if (at < head.size() && digit(head[at])) return true;
    }
    return false;
}

// ---- walking folders

bool regularFile(const fs::path& path) {
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}

bool endsWith(const std::string& name, std::string_view suffix) {
    return name.size() >= suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// os.walk(top) with the folders `superseded` left out, top-down, each folder's names sorted (CL-04)
void walk(const fs::path& folder, std::vector<fs::path>& found) {
    std::error_code ec;
    fs::directory_iterator it(folder, ec);
    if (ec) return;
    std::vector<std::pair<std::string, fs::path>> files;
    std::vector<std::pair<std::string, fs::path>> folders;
    for (; it != fs::directory_iterator(); it.increment(ec)) {
        if (ec) break;
        const fs::path& path = it->path();
        const std::string name = core::pathToUtf8(path.filename());
        std::error_code kindEc;
        if (it->is_directory(kindEc)) {
            std::error_code linkEc;
            if (name != "superseded" && !it->is_symlink(linkEc)) folders.emplace_back(name, path);
        } else {
            files.emplace_back(name, path);
        }
    }
    std::sort(files.begin(), files.end());
    std::sort(folders.begin(), folders.end());
    for (const auto& [name, path] : files) {
        if ((endsWith(name, ".out") || endsWith(name, ".log")) && regularFile(path)) found.push_back(path);
    }
    for (const auto& [name, path] : folders) walk(path, found);
}

// the position of the first byte of `bytes` that starts no valid UTF-8 sequence (npos: none)
std::size_t firstInvalidUtf8(std::string_view bytes) {
    std::size_t i = 0;
    while (i < bytes.size()) {
        const unsigned char c = static_cast<unsigned char>(bytes[i]);
        std::size_t length = 0;
        char32_t code = 0;
        if (c < 0x80) {
            ++i;
            continue;
        }
        if (c >= 0xC2 && c <= 0xDF) {
            length = 2;
            code = c & 0x1Fu;
        } else if (c >= 0xE0 && c <= 0xEF) {
            length = 3;
            code = c & 0x0Fu;
        } else if (c >= 0xF0 && c <= 0xF4) {
            length = 4;
            code = c & 0x07u;
        } else {
            return i;
        }
        if (i + length > bytes.size()) return i;
        for (std::size_t k = 1; k < length; ++k) {
            const unsigned char next = static_cast<unsigned char>(bytes[i + k]);
            if ((next & 0xC0) != 0x80) return i;
            code = (code << 6) | (next & 0x3Fu);
        }
        if ((length == 3 && (code < 0x800 || (code >= 0xD800 && code <= 0xDFFF))) ||
            (length == 4 && (code < 0x10000 || code > 0x10FFFF))) {
            return i;
        }
        i += length;
    }
    return npos;
}

std::string thousands(std::int64_t n) { return text::format(Value(n), ","); }
std::string general(double x) { return text::format(Value(x), "g"); }

}  // namespace

// ---------------------------------------------------------------------------- model

bool knownEngine(std::string_view engine) {
    return std::find(std::begin(kEngines), std::end(kEngines), engine) != std::end(kEngines);
}

std::string_view engineLabel(std::string_view engine) {
    if (engine == "openmm") return "OpenMM";
    if (engine == "openmm-amoeba") return "OpenMM AMOEBA";
    if (engine == "namd") return "NAMD";
    if (engine == "openmm-gb") return "OpenMM GB";
    if (engine == "openmm-amoeba-gk") return "OpenMM AMOEBA GK";
    return {};
}

bool Benchmark::sameRun(const Benchmark& other) const {
    return gpu == other.gpu && atoms == other.atoms && dt == other.dt && sPerNs == other.sPerNs &&
           when == other.when && source == other.source && engine == other.engine;
}

std::string_view moduleLabel(std::string_view key) {
    for (const ModuleFamily& family : kModules) {
        if (family.key == key) return family.label;
    }
    return {};
}

const std::string* Profile::module(std::string_view key) const {
    if (key == "amber") return &moduleAmber;
    if (key == "openmm") return &moduleOpenmm;
    if (key == "gromacs") return &moduleGromacs;
    if (key == "namd") return &moduleNamd;
    return nullptr;
}

std::string* Profile::module(std::string_view key) {
    return const_cast<std::string*>(static_cast<const Profile*>(this)->module(key));
}

std::vector<std::string> Profile::moduleLines(std::string_view key) const {
    std::vector<std::string> out;
    const std::string* value = module(key);
    if (!value) return out;
    for (const std::string& part : core::pythonSplitlines(*value)) {
        std::size_t begin = 0;
        while (begin <= part.size()) {
            const std::size_t end = std::min(part.find(';', begin), part.size());
            std::string line = core::pythonStrip(slice(part, begin, end));
            if (!line.empty()) out.push_back(std::move(line));
            begin = end + 1;
        }
    }
    return out;
}

std::vector<Benchmark> Profile::speeds(std::string_view engine) const {
    const std::string want = core::pythonLower(core::pythonStrip(gpu));
    std::vector<Benchmark> out;
    for (const Benchmark& b : benchmarks) {
        if ((want.empty() || core::pythonLower(b.gpu).find(want) != npos) && (engine.empty() || b.engine == engine)) {
            out.push_back(b);
        }
    }
    return out;
}

std::vector<std::string> headerModuleLines(std::string_view header) {
    static const std::regex loadPattern(R"(^\s*(module|ml)\s+(load|add|swap)\b|^\s*ml\s+[A-Za-z])",
                                 std::regex::ECMAScript | std::regex::icase);
    std::vector<std::string> out;
    for (const std::string& line : core::pythonSplitlines(header)) {
        if (std::regex_search(line, loadPattern, std::regex_constants::match_continuous)) {
            out.push_back(core::pythonStrip(line));
        }
    }
    return out;
}

// ---------------------------------------------------------------------------- the file

fs::path profilesPath() { return core::userSettingsPath().parent_path() / "clusters.toml"; }

ProfilesFile readProfiles(const fs::path& path) {
    const fs::path target = path.empty() ? profilesPath() : path;
    ProfilesFile file;
    std::error_code ec;
    if (!fs::exists(target, ec)) return file;
    const std::string shown = core::pathToUtf8(target);
    std::ifstream in(target, std::ios::binary);
    if (!in) {
        const int error = errno;
        file.unreadable = core::pythonOsErrorText(std::error_code(error ? error : EACCES, std::generic_category()),
                                                  target);
        return file;
    }
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) {
        file.unreadable = "it cannot be read";
        return file;
    }
    if (const std::size_t bad = firstInvalidUtf8(bytes); bad != npos) {  // tomllib decodes the file as UTF-8
        char buffer[96];
        std::snprintf(buffer, sizeof buffer, "it is not UTF-8 text (byte 0x%02x at position %zu)",
                      static_cast<unsigned char>(bytes[bad]), bad);
        file.unreadable = buffer;
        return file;
    }
    Value data;
    try {
        data = core::parseToml(bytes, shown);
    } catch (const std::exception& error) {
        std::string reason = error.what();
        if (reason.starts_with(shown + ": ")) reason.erase(0, shown.size() + 2);
        file.unreadable = reason;
        return file;
    }
    const Table* top = data.get<Table>();
    if (!top) return file;
    if (const Value* listed = entry(*top, "profile"); listed && !listed->isArray()) {
        file.unreadable = "its 'profile' is not a list of tables ([[profile]])";
        return file;
    }
    for (const Table* p : rows(*top, "profile")) {
        const Value* name = entry(*p, "name");
        if (name && truthy(*name)) file.profiles.push_back(profileFrom(*p));
    }
    file.extra = extras(*top, kFileKeys);
    return file;
}

std::vector<Profile> loadProfiles(const fs::path& path) { return readProfiles(path).profiles; }

std::string profilesText(const ProfilesFile& file) {
    Array profiles;
    for (const Profile& p : file.profiles) profiles.push_back(profileValue(p));
    Table data{{"profile", Value(std::move(profiles))}};
    append(data, file.extra);
    return core::dumpToml(Value(std::move(data)), {},
                          {"Molecular Dynamic Analysis Tool Kit (MDATK) cluster profiles (RNAdo: menu > Cluster "
                           "profiles…). A step's Cluster job section names",
                           "one; its job script takes the header, a queue and a wall time estimated from the speeds "
                           "below."});
}

void saveProfiles(const ProfilesFile& file, const fs::path& path) {
    const fs::path target = path.empty() ? profilesPath() : path;
    if (target.has_parent_path()) fs::create_directories(target.parent_path());
    std::string bytes = profilesText(file);
#ifdef _WIN32  // Python's text mode
    std::string crlf;
    crlf.reserve(bytes.size() + bytes.size() / 20);
    for (char c : bytes) {
        if (c == '\n') crlf += '\r';
        crlf += c;
    }
    bytes = std::move(crlf);
#endif
    core::writeFileAtomically(target, bytes);
}

void saveProfiles(const std::vector<Profile>& profiles, const fs::path& path) {
    ProfilesFile file;
    file.profiles = profiles;
    saveProfiles(file, path);
}

const Profile* find(std::string_view name, const std::vector<Profile>& profiles) {
    const std::string wanted = core::pythonStrip(name);
    for (const Profile& p : profiles) {
        if (p.name == wanted) return &p;
    }
    return nullptr;
}

Profile* find(std::string_view name, std::vector<Profile>& profiles) {
    return const_cast<Profile*>(find(name, static_cast<const std::vector<Profile>&>(profiles)));
}

double clampCushion(double value) {
    if (std::isnan(value)) value = 10.0;
    return std::min(std::max(value, kCushionMin), kCushionMax);
}

double clampCushion(const Value& value) { return clampCushion(toFloat(value).value_or(10.0)); }

// ---------------------------------------------------------------------------- speeds from run logs

std::string openmmEngine(std::string_view t) {
    if (lineStartsWithAndContains(t, "MDATK-OpenMM system: AMOEBA", "generalized Kirkwood", true)) {
        return "openmm-amoeba-gk";
    }
    if (lineStartsWithAndContains(t, "MDATK-OpenMM system: AMOEBA", "", false)) return "openmm-amoeba";
    if (lineStartsWithAndContains(t, "MDATK-OpenMM system: ", "generalized Born", false)) return "openmm-gb";
    return "openmm";
}

std::optional<Benchmark> parseOpenmmLog(std::string_view t, const fs::path& path) {
    if (t.find(kOpenmmFinished) == npos) return std::nullopt;
    const std::optional<std::string> platform = firstToken(t, "MDATK-OpenMM platform:");
    const std::optional<std::string> device = restOfLine(t, "MDATK-OpenMM device:");
    const std::optional<std::string> atoms = firstDigits(t, "MDATK-OpenMM atoms:");
    const std::optional<std::string> dt = firstNumber(t, "MDATK-OpenMM dt_ps:");
    const std::vector<std::string> speeds = openmmSpeeds(t);
    if (!platform || !device || !atoms || !dt || speeds.empty()) return std::nullopt;
    if (*platform != "CUDA" && *platform != "OpenCL" && *platform != "HIP") return std::nullopt;
    const std::optional<std::int64_t> n = core::tryPythonInt(*atoms);
    const std::optional<double> step = core::tryPythonFloat(*dt);
    const std::optional<double> rate = core::tryPythonFloat(speeds.back());
    if (!n || !step || !rate) return std::nullopt;
    Benchmark b;
    b.gpu = *device;
    b.atoms = *n;
    b.dt = *step;
    b.sPerNs = *rate;
    b.engine = openmmEngine(t);
    return stamped(std::move(b), path);
}

std::optional<Benchmark> parseNamdLog(std::string_view t, const fs::path& path) {
    const std::optional<std::string> gpu = namdGpu(t);
    const std::optional<std::string> atoms = namdAtoms(t);
    const std::optional<std::string> dt = namdTimestep(t);
    const std::vector<std::string> runs = namdRuns(t);
    const std::vector<std::string> wall = namdWallClocks(t);
    if (!gpu || !atoms || !dt || runs.empty() || wall.empty()) return std::nullopt;
    const std::optional<double> timestep = core::tryPythonFloat(*dt);
    const std::optional<std::int64_t> n = core::tryPythonInt(*atoms);
    if (!timestep || !n) return std::nullopt;
    const double dtPs = *timestep / 1000.0;
    double sPerNs = 0.0;
    const std::vector<std::string> bench = namdBenchmarks(t);
    if (!bench.empty()) {
        const std::optional<double> days = core::tryPythonFloat(bench.back());
        if (!days) return std::nullopt;
        sPerNs = *days * 86400.0;
    } else {
        std::int64_t steps = 0;
        for (const std::string& r : runs) {
            const std::optional<std::int64_t> k = core::tryPythonInt(r);
            if (!k) return std::nullopt;
            steps += *k;
        }
        const std::optional<double> wallClock = core::tryPythonFloat(wall.back());
        if (!wallClock) return std::nullopt;
        const double ns = static_cast<double>(steps) * dtPs / 1000.0;
        sPerNs = ns > 0 ? *wallClock / ns : 0.0;
    }
    Benchmark b;
    b.gpu = core::pythonStrip(*gpu);
    b.atoms = *n;
    b.dt = dtPs;
    b.sPerNs = sPerNs;
    b.engine = "namd";
    return stamped(std::move(b), path);
}

std::optional<Benchmark> parseOut(const fs::path& path) {
    bool ok = false;
    const std::string t = readLogText(path, ok);
    if (!ok) return std::nullopt;
    if (t.starts_with(kOpenmm)) return parseOpenmmLog(t, path);
    if (namdLog(t)) return parseNamdLog(t, path);
    const std::optional<std::string> gpu = pmemdGpu(t);
    const std::optional<std::string> natom = pmemdNatom(t);
    const std::optional<std::string> timing = pmemdAllSteps(t);
    if (!gpu || !natom || !timing) return std::nullopt;
    std::optional<std::string> dt = pmemdRunDt(t);
    if (!dt) dt = pmemdDt(t);
    const std::optional<double> rate = core::tryPythonFloat(*timing);
    const std::optional<std::int64_t> n = core::tryPythonInt(*natom);
    const std::optional<double> step = dt ? core::tryPythonFloat(*dt) : std::optional<double>(0.002);
    if (!rate || !n || !step) return std::nullopt;
    Benchmark b;
    b.gpu = *gpu;
    b.atoms = *n;
    b.dt = *step;
    b.sPerNs = *rate;
    return stamped(std::move(b), path);
}

std::vector<fs::path> outFiles(const std::vector<fs::path>& paths) {
    std::vector<fs::path> found;
    for (const fs::path& p : paths) {
        std::error_code ec;
        if (fs::is_regular_file(p, ec)) {
            found.push_back(p);
        } else if (fs::is_directory(p, ec)) {
            walk(p, found);
        }
    }
    return found;
}

std::vector<Benchmark> learn(Profile& profile, const std::vector<fs::path>& paths) {
    std::vector<Benchmark> added;
    for (const fs::path& path : outFiles(paths)) {
        std::optional<Benchmark> bench = parseOut(path);
        if (!bench) continue;
        const bool already = std::any_of(profile.benchmarks.begin(), profile.benchmarks.end(),
                                         [&](const Benchmark& b) { return b.sameRun(*bench); });
        std::erase_if(profile.benchmarks, [&](const Benchmark& b) { return b.source == bench->source; });
        profile.benchmarks.push_back(*bench);
        if (!already) added.push_back(std::move(*bench));
    }
    if (profile.benchmarks.size() > kMaxBenchmarks) {
        profile.benchmarks.erase(profile.benchmarks.begin(),
                                 profile.benchmarks.end() - static_cast<std::ptrdiff_t>(kMaxBenchmarks));
    }
    return added;
}

// ---------------------------------------------------------------------------- wall time

std::optional<Speed> speed(const Profile& profile, std::int64_t atoms, double dt, std::string_view engine) {
    std::vector<Benchmark> runs = profile.speeds(engine);
    if (runs.empty() || atoms <= 0 || dt <= 0) return std::nullopt;
    const double n = static_cast<double>(atoms);
    std::stable_sort(runs.begin(), runs.end(), [&](const Benchmark& a, const Benchmark& b) {
        return std::abs(std::log(n / static_cast<double>(a.atoms))) < std::abs(std::log(n / static_cast<double>(b.atoms)));
    });
    if (runs.size() > kNearest) runs.resize(kNearest);
    std::vector<double> scaled;
    for (const Benchmark& b : runs) scaled.push_back(b.sPerNs * (n / static_cast<double>(b.atoms)) * (b.dt / dt));
    std::sort(scaled.begin(), scaled.end());
    const std::size_t mid = scaled.size() / 2;
    const double value = scaled.size() % 2 ? scaled[mid] : (scaled[mid - 1] + scaled[mid]) / 2;
    return Speed{value, std::move(runs)};
}

std::pair<Queue, int> queueFor(const Profile& profile, double seconds) {
    std::vector<Queue> queues = profile.queues;
    if (queues.empty()) queues.emplace_back();  // CL-05: MDATK raised IndexError
    std::stable_sort(queues.begin(), queues.end(), [](const Queue& a, const Queue& b) { return a.maxHours < b.maxHours; });
    for (const Queue& q : queues) {
        if (seconds <= q.maxHours * 3600) return {q, 1};
    }
    const Queue& longest = queues.back();
    const double jobs = std::ceil(seconds / (longest.maxHours * 3600));
    return {longest, static_cast<int>(std::max(1.0, std::min(jobs, 1.0e9)))};
}

std::optional<Estimate> estimate(const Profile& profile, std::int64_t atoms, const std::vector<MdStage>& md,
                                 int minimisations, std::string_view engine) {
    double totalNs = 0.0;
    double mdSeconds = 0.0;
    std::vector<Benchmark> used;
    for (const MdStage& stage : md) {
        std::optional<Speed> got = speed(profile, atoms, stage.dt, engine);
        if (!got) return std::nullopt;
        mdSeconds += stage.ns * got->secondsPerNs;
        totalNs += stage.ns;
        used = std::move(got->runs);
    }
    const double overhead = (kOverheadMin + kPerMinStage * minimisations) * 60;
    const double cushion = clampCushion(profile.cushion);
    const double raw = (mdSeconds + overhead) * (1 + cushion / 100);
    const double seconds = std::ceil(raw / (kRoundMin * 60)) * kRoundMin * 60;
    const auto [queue, jobs] = queueFor(profile, seconds);
    const double rate = totalNs != 0.0 ? mdSeconds / totalNs : 0.0;
    const std::string gpu = used.empty() ? profile.gpu : used.front().gpu;
    const std::string_view label = engineLabel(engine);
    const std::string what = label.empty() ? std::string() : std::string(label) + " on ";
    std::string sizes;
    for (const Benchmark& b : used) sizes += (sizes.empty() ? "" : ", ") + thousands(b.atoms);
    std::string basis = thousands(atoms) + " atoms, " + general(totalNs) + " ns at " + text::format(Value(rate), ".1f") +
                        " s/ns (" + what + gpu + "; from " + std::to_string(used.size()) + " earlier run" +
                        (used.size() != 1 ? "s" : "") + " of " + sizes + " atoms) + " + general(overhead / 60) +
                        " min, + " + general(cushion) + "% = " + hms(seconds);
    if (jobs > 1) {
        basis += ": over the longest queue (" + queue.name + ", " + general(queue.maxHours) + " h): " +
                 std::to_string(jobs) + " jobs in a row";
        return Estimate{queue.maxHours * 3600, queue, jobs, std::move(basis)};
    }
    return Estimate{seconds, queue, 1, std::move(basis)};
}

namespace {
// whole minutes rounded up; a limit in hours times 3600 may come a hair above its whole seconds
std::int64_t minutesOf(double seconds) {
    return static_cast<std::int64_t>(std::ceil(core::pythonRound(seconds, 3) / 60));
}
std::string twoDigits(std::int64_t n) { return (n < 10 ? "0" : "") + std::to_string(n); }
}  // namespace

std::string hms(double seconds) {
    const std::int64_t minutes = minutesOf(seconds);
    return std::to_string(minutes / 60) + ":" + twoDigits(minutes % 60) + ":00";
}

std::string timeLine(const Profile& profile, std::string_view scheduler, double seconds) {
    const std::int64_t minutes = minutesOf(seconds);
    std::string line = core::pythonStrip(profile.timeDirective);
    if (line.empty()) {
        if (scheduler == "Slurm") line = "#SBATCH --time={time}";
        else if (scheduler == "PBS / Torque") line = "#PBS -l walltime={time}";
        else if (scheduler == "LSF") line = "#BSUB -W {hhmm}";
        else if (scheduler == "Grid Engine") line = "#$ -l h_rt={time}";
    }
    const std::pair<std::string_view, std::string> values[] = {
        {"{time}", hms(seconds)},
        {"{hhmm}", std::to_string(minutes / 60) + ":" + twoDigits(minutes % 60)},
        {"{minutes}", std::to_string(minutes)}};
    for (const auto& [key, value] : values) {
        std::string out;
        std::size_t from = 0;
        for (std::size_t at = line.find(key); at != npos; at = line.find(key, from)) {
            out.append(line, from, at - from);
            out += value;
            from = at + key.size();
        }
        out.append(line, from, npos);
        line = std::move(out);
    }
    return line;
}

bool isTimeLine(std::string_view line) {
    static const std::regex timeLinePattern(R"(^\s*(#SBATCH\s+(--time[= ]|-t\s*\d)|#PBS\s+-l\s+walltime|#BSUB\s+-W\s|#\$\s+-l\s+h_rt))");
    const std::string copy(line);
    return std::regex_search(copy, timeLinePattern, std::regex_constants::match_continuous);
}

std::pair<std::vector<std::string>, std::vector<std::string>> withoutTime(const std::vector<std::string>& lines) {
    static const std::regex resourcePattern(R"(^(\s*(?:#PBS|#\$)\s+-l\s+)(\S+)\s*$)");
    std::vector<std::string> keep;
    std::vector<std::string> dropped;
    for (const std::string& ln : lines) {
        std::smatch m;
        std::vector<std::string> items;
        if (std::regex_search(ln, m, resourcePattern)) {
            const std::string list = m[2].str();
            std::size_t begin = 0;
            while (begin <= list.size()) {
                const std::size_t end = std::min(list.find(',', begin), list.size());
                items.push_back(list.substr(begin, end - begin));
                begin = end + 1;
            }
        }
        std::vector<std::string> times;
        std::vector<std::string> others;
        for (const std::string& x : items) {
            (x.starts_with("walltime=") || x.starts_with("h_rt=") ? times : others).push_back(x);
        }
        const auto joined = [](const std::vector<std::string>& parts) {
            std::string out;
            for (const std::string& part : parts) out += (out.empty() ? "" : ",") + part;
            return out;
        };
        if (!times.empty() && times.size() < items.size()) {
            keep.push_back(m[1].str() + joined(others));
            dropped.push_back(joined(times) + " (of " + core::pythonStrip(ln) + ")");
        } else {
            (!times.empty() || isTimeLine(ln) ? dropped : keep).push_back(ln);
        }
    }
    return {std::move(keep), std::move(dropped)};
}

Profile graceExample() {
    Profile p;
    p.name = "New cluster";
    p.header = "#SBATCH --nodes=1\n#SBATCH --ntasks=1\n#SBATCH --mem=8G\n#SBATCH --gres=gpu:a100:1\n"
               "#SBATCH --output={job_name}.%j\n\nmodule purge";
    p.gpu = "A100";
    p.queues = {Queue{"gpu", 48.0, "#SBATCH --partition=gpu", {}}, Queue{"long", 168.0, "#SBATCH --partition=long", {}}};
    p.moduleAmber = "module load GCC/13.2.0 OpenMPI/4.1.6 Amber/24-NCCL-2.20.5-CUDA-12.4.1";
    p.moduleOpenmm = "module load GCC/13.2.0 OpenMPI/4.1.6 OpenMM/8.3.1-CUDA-12.2.0";
    p.moduleGromacs = "module load GROMACS/2024.4-CUDA-12.4.1";
    p.moduleNamd = "module load NAMD/3.0.1-muliticore-CUDA";
    return p;
}

std::optional<std::int64_t> atomsIn(const fs::path& path) {
    const std::string name = core::pathToUtf8(path);
    const bool parm = endsWith(name, ".parm7") || endsWith(name, ".prmtop");
    const bool gro = endsWith(name, ".gro");
    const bool pdb = endsWith(name, ".pdb");
    if (!parm && !gro && !pdb) return std::nullopt;
    bool ok = false;
    const std::string t = readLogText(path, ok);
    if (!ok) return std::nullopt;
    const auto firstWord = [](std::string_view line) -> std::optional<std::int64_t> {
        const std::size_t begin = skipSpace(line, 0);
        std::size_t end = begin;
        while (end < line.size() && !space(line[end])) ++end;
        if (end == begin) return std::nullopt;  // IndexError
        return core::tryPythonInt(slice(line, begin, end));
    };
    const auto all = lineSpans(t);
    if (parm) {
        bool seen = false;
        for (const auto& [begin, end] : all) {
            const std::string_view line = slice(t, begin, end);
            if (line.starts_with("%FLAG POINTERS")) {
                seen = true;
            } else if (seen && !line.starts_with("%")) {
                return firstWord(line);
            }
        }
        return std::nullopt;
    }
    if (gro) {
        if (all.size() < 2) return std::nullopt;
        return firstWord(slice(t, all[1].first, all[1].second));
    }
    std::int64_t count = 0;
    for (const auto& [begin, end] : all) {
        const std::string_view line = slice(t, begin, end);
        if (line.starts_with("ATOM") || line.starts_with("HETATM")) ++count;
    }
    if (count == 0) return std::nullopt;
    return count;
}

}  // namespace mdbridge::workflow::clusters
