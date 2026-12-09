// MDATK's `cluster list` and `cluster learn` (cluster_commands.hpp).
#include "cluster_commands.hpp"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

#include <CLI/CLI.hpp>

#include "mdbridge/core/errors.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/workflow/clusters.hpp"
#include "mdbridge/workflow/text.hpp"

namespace mdbridge::app::detail {

namespace clusters = workflow::clusters;

namespace {

std::string g(double x) { return workflow::text::format(core::Value(x), "g"); }

// the engine of a run speed after its GPU (CL-07: MDATK 0.1.4.1 named OpenMM's alone)
std::string engineNote(const clusters::Benchmark& b) {
    const std::string_view label = clusters::engineLabel(b.engine);
    return label.empty() ? std::string() : " (" + std::string(label) + ")";
}

std::string speedLine(const clusters::Benchmark& b) {
    return b.gpu + engineNote(b) + "  " + workflow::text::format(core::Value(b.atoms), ",") + " atoms  dt " + g(b.dt) +
           "  " + g(b.sPerNs) + " s/ns  " + b.source;
}

// the profiles file, or an error naming why it cannot be read (CL-06)
clusters::ProfilesFile readOrThrow() {
    clusters::ProfilesFile file = clusters::readProfiles();
    if (!file.unreadable.empty()) {
        throw core::ValueError("cannot read the cluster profiles " + core::pathToUtf8(clusters::profilesPath()) +
                               ": " + file.unreadable);
    }
    return file;
}

}  // namespace

struct ClusterCommands::Arguments {
    CLI::App* cluster = nullptr;
    CLI::App* list = nullptr;
    CLI::App* learn = nullptr;
    bool verbose = false;
    std::string profile;
    std::vector<std::string> paths;
};

ClusterCommands::ClusterCommands(CLI::App& app) : m_args(std::make_unique<Arguments>()) {
    Arguments& a = *m_args;
    a.cluster = app.add_subcommand("cluster", "cluster profiles for the steps' cluster job scripts (kept on this "
                                              "computer, edited in RNAdo: menu > Cluster profiles…)");
    a.cluster->require_subcommand(0, 1);
    a.list = a.cluster->add_subcommand("list", "the profiles: GPU, queues, cushion, run speeds");
    a.list->add_flag("-v,--verbose", a.verbose, "also every run speed");
    a.learn = a.cluster->add_subcommand("learn", "add the speeds of finished pmemd.cuda, OpenMM and NAMD GPU runs "
                                                 "(their .out and .log files) to a profile");
    a.learn->add_option("profile", a.profile, "the profile's name")->required();
    a.learn->add_option("paths", a.paths, ".out / .log files, or folders searched for them (superseded/ left out)")
        ->required();
}

ClusterCommands::~ClusterCommands() = default;

bool ClusterCommands::parsed() const { return m_args->cluster->parsed(); }

int ClusterCommands::run(Console& console) {
    const Arguments& a = *m_args;
    if (a.list->parsed()) {
        const clusters::ProfilesFile file = readOrThrow();
        if (file.profiles.empty()) {
            console.out << "no cluster profiles yet (" << core::pathToUtf8(clusters::profilesPath())
                        << "): RNAdo menu > Cluster profiles…\n";
            return 0;
        }
        for (const clusters::Profile& p : file.profiles) {
            std::vector<clusters::Queue> queues = p.queues;
            std::stable_sort(queues.begin(), queues.end(),
                             [](const clusters::Queue& x, const clusters::Queue& y) { return x.maxHours < y.maxHours; });
            std::string listed;
            for (const clusters::Queue& q : queues) listed += (listed.empty() ? "" : ", ") + q.name + " (≤ " + g(q.maxHours) + " h)";
            console.out << p.name << ": GPU " << (p.gpu.empty() ? std::string("any") : p.gpu) << ", queues " << listed
                        << ", cushion " << g(p.cushion) << "%, " << p.speeds().size() << " run speed(s) on its GPU ("
                        << p.benchmarks.size() << " in all)\n";
            if (a.verbose) {
                for (const clusters::Benchmark& b : p.benchmarks) console.out << "    " << b.when << "  " << speedLine(b) << '\n';
            }
        }
        return 0;
    }
    if (a.learn->parsed()) {
        clusters::ProfilesFile file = readOrThrow();
        clusters::Profile* profile = clusters::find(a.profile, file.profiles);
        if (!profile) {
            std::string names;
            for (const clusters::Profile& p : file.profiles) names += (names.empty() ? "" : ", ") + p.name;
            throw core::ValueError("no cluster profile " + core::pythonRepr(core::Value(a.profile)) + " (there are: " +
                                   (names.empty() ? std::string("none") : names) + ")");
        }
        std::vector<std::filesystem::path> paths;
        for (const std::string& p : a.paths) paths.push_back(core::pathFromUtf8(p));
        const std::vector<clusters::Benchmark> added = clusters::learn(*profile, paths);
        clusters::saveProfiles(file);
        for (const clusters::Benchmark& b : added) console.out << speedLine(b) << '\n';
        console.out << added.size() << " run speed(s) added to " << profile->name << " (" << profile->speeds().size()
                    << " on its GPU)\n";
        return 0;
    }
    console.out << a.cluster->help();
    return 2;
}

}  // namespace mdbridge::app::detail
