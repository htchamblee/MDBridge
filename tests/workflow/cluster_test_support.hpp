#pragma once
// What the tests of the cluster profiles share (test_cluster_profiles.cpp, tests/cli/test_cluster_commands.cpp):
// the record of MDATK 0.1.4.1 (tests/parity/make_cluster_cases.py), its byte strings, run logs as MDATK's tests
// write them, modification times and the environment.

#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <sys/utime.h>
#else
#include <utime.h>
#endif

#include "../core/test_support.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/text.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/clusters.hpp"

namespace mdbridge::test::cluster {

namespace fs = std::filesystem;
namespace clusters = mdbridge::workflow::clusters;
using core::Array;
using core::Table;
using core::Value;

inline const Value& record() {
    static const Value data =
        core::parseJson(readFile(kData / "mdatk-0.1.4.1" / "clusters" / "cluster_cases.json"), "cluster_cases.json");
    return data;
}

inline const Value& at(const Value& v, std::string_view key) {
    const Value* found = v.find(key);
    if (!found) throw std::runtime_error("no entry " + std::string(key));
    return *found;
}
inline const Array& list(const Value& v, std::string_view key) { return *at(v, key).get<Array>(); }
inline std::string str(const Value& v, std::string_view key) { return at(v, key).stringOr(); }
inline double num(const Value& v) {
    if (const double* d = v.get<double>()) return *d;
    return static_cast<double>(*v.get<std::int64_t>());
}
inline double num(const Value& v, std::string_view key) { return num(at(v, key)); }

// A text the record holds as latin-1 code points (the bytes of a file), as bytes.
inline std::string latin1(std::string_view text) {
    std::string out;
    for (const char32_t c : core::decodeUtf8(text)) out += static_cast<char>(static_cast<unsigned char>(c));
    return out;
}

// The bytes of a stored log ({"text": ...} or {"bytes": latin-1}).
inline std::string logBytes(const Value& stored) {
    if (const Value* b = stored.find("bytes")) return latin1(b->stringOr());
    return at(stored, "text").stringOr();
}

inline void setModified(const fs::path& path, std::int64_t seconds) {
#ifdef _WIN32
    struct __utimbuf64 times {seconds, seconds};
    _wutime64(path.c_str(), &times);
#else
    struct utimbuf times {static_cast<std::time_t>(seconds), static_cast<std::time_t>(seconds)};
    utime(path.c_str(), &times);
#endif
}

inline void writeLog(const fs::path& path, std::string_view bytes, std::int64_t mtime) {
    fs::create_directories(path.parent_path());
    writeFile(path, bytes);
    setModified(path, mtime);
}

inline void setEnv(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

// The per-user settings directories in `config` (XDG_CONFIG_HOME, and APPDATA for Windows) while it lives.
class ConfigHome {
public:
    explicit ConfigHome(const fs::path& config) {
        for (const char* name : {"XDG_CONFIG_HOME", "APPDATA"}) {
            const char* old = std::getenv(name);  // NOLINT: read once, before the change
            m_saved.push_back(old ? std::optional<std::string>(old) : std::nullopt);
            setEnv(name, core::pathToUtf8(config));
        }
    }
    ~ConfigHome() {
        const char* names[] = {"XDG_CONFIG_HOME", "APPDATA"};
        for (std::size_t i = 0; i < m_saved.size(); ++i) setEnv(names[i], m_saved[i].value_or(""));
    }
    ConfigHome(const ConfigHome&) = delete;
    ConfigHome& operator=(const ConfigHome&) = delete;

private:
    std::vector<std::optional<std::string>> m_saved;
};

// A profile of the record (dataclasses.asdict of MDATK's ClusterProfile).
inline clusters::Queue queueOf(const Value& v) {
    clusters::Queue q;
    q.name = str(v, "name");
    q.maxHours = num(v, "max_hours");
    q.directives = str(v, "directives");
    return q;
}
inline clusters::Benchmark benchmarkOf(const Value& v) {
    clusters::Benchmark b;
    b.gpu = str(v, "gpu");
    b.atoms = *at(v, "atoms").get<std::int64_t>();
    b.dt = num(v, "dt");
    b.sPerNs = num(v, "s_per_ns");
    b.when = str(v, "when");
    b.source = str(v, "source");
    b.engine = str(v, "engine");
    return b;
}
inline clusters::Profile profileOf(const Value& v) {
    clusters::Profile p;
    p.name = str(v, "name");
    p.header = str(v, "header");
    p.gpu = str(v, "gpu");
    p.queues.clear();
    for (const Value& q : list(v, "queues")) p.queues.push_back(queueOf(q));
    p.cushion = num(v, "cushion");
    p.timeDirective = str(v, "time_directive");
    p.submit = str(v, "submit");
    for (const Value& b : list(v, "benchmarks")) p.benchmarks.push_back(benchmarkOf(b));
    p.moduleAmber = str(v, "module_amber");
    p.moduleOpenmm = str(v, "module_openmm");
    p.moduleGromacs = str(v, "module_gromacs");
    p.moduleNamd = str(v, "module_namd");
    return p;
}

// MDATK's tests/test_cluster_profiles.py pmemd_out: a pmemd.cuda .out file's text.
inline std::string pmemdOut(const std::string& gpu = "NVIDIA A100-SXM4-40GB", int natom = 50000, double dt = 0.004,
                            double sPerNs = 160.0, bool finished = true) {
    char natomText[16];
    std::snprintf(natomText, sizeof natomText, "%8d", natom);
    char dtText[32];
    std::snprintf(dtText, sizeof dtText, "%.5f", dt);
    char speedText[32];
    std::snprintf(speedText, sizeof speedText, "%.2f", sPerNs);
    std::string text = " Amber 24 PMEMD\n|------------------- GPU DEVICE INFO --------------------\n";
    text += gpu.empty() ? "\n" : "|                         CUDA Device Name: " + gpu + "\n";
    text += "\n NATOM  = " + std::string(natomText) + " NTYPES =      18 NBONH =   47000 MBONA  =    2400\n"
            "Molecular dynamics:\n     nstlim  =   5000000, nscm    =      1000, nrespa  =         1\n"
            "     t       =   0.00000, dt      =   " + std::string(dtText) + ", vlimit  =  -1.00000\n\n"
            "|     Average timings for last    5000 steps:\n"
            "|         Elapsed(s) =      10.00 Per Step(ms) =       2.00\n"
            "|             ns/day =      99.00   seconds/ns =     999.00\n";
    if (finished) {
        text += "|     Average timings for all steps:\n|         Elapsed(s) =    3200.00 Per Step(ms) =       0.64\n"
                "|             ns/day =     540.00   seconds/ns =     " + std::string(speedText) +
                "\n|  Final Performance Info:\n";
    }
    return text;
}

// MDATK's tests/test_cluster_profiles.py grace
inline clusters::Profile grace() {
    clusters::Profile p;
    p.name = "Grace";
    p.header = "#SBATCH --nodes=1\n#SBATCH --time=12:00:00\n#SBATCH --gres=gpu:a100:1\n#SBATCH --output={job_name}.%j\nmodule purge";
    p.moduleAmber = "module load Amber/24";
    p.gpu = "A100";
    p.queues = {clusters::Queue{"long", 168.0, "#SBATCH --partition=long", {}},
                clusters::Queue{"gpu", 48.0, "#SBATCH --partition=gpu", {}}};
    clusters::Benchmark b;
    b.gpu = "NVIDIA A100-SXM4-40GB";
    b.atoms = 50000;
    b.dt = 0.004;
    b.sPerNs = 160.0;
    b.when = "2026-11-12";
    b.source = "/x/a.out";
    p.benchmarks = {b};
    return p;
}

// Text with LF line ends (files written on Windows have CR LF).
inline std::string unixLines(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
        out += text[i];
    }
    return out;
}

inline std::string replaceAll(std::string text, std::string_view from, std::string_view to) {
    if (from.empty()) return text;
    for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

}  // namespace mdbridge::test::cluster
