#include "mdbridge/core/key_versions.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>
#include <vector>

#include "mdbridge/core/project.hpp"
#include "mdbridge/version.hpp"

namespace mdbridge::core {

namespace {

// D3 (PRJ-15): the keys MDBridge writes that MDATK v0.0.4.1 lacks under that name. Sources: MDATK
// 0.1.4.1's CHANGELOG.md (the release that names each key first) and config.py / workflows of 0.1.1 and
// 0.1.4.1, whose keys tests/data/key-versions records (make_key_sets.py). A key MDBridge starts to
// write needs an entry here unless MDATK v0.0.4.1 has it: KeyVersions.EveryWrittenKeyHasAVersion fails
// otherwise. Keep tests/parity/improvements_versions.py LATER_KEYS the same.
constexpr std::array kKeyVersions{
    // TERM-02: MDATK's step_folders (v0.0.4.1 config.py WorkflowParams), written under MDBridge's name
    KeyVersion{"workflow.step_dirs", "0.0.4.1", "step_folders", "v0.0.4.1 config.py WorkflowParams; TERM-02"},
    KeyVersion{"workflow.supersede_runs", "0.0.12", "",
               "CHANGELOG 0.0.12, *Move completed runs aside* (workflow.supersede_runs); PRJ-09"},
    KeyVersion{"workflow.parallel", "0.0.7", "", "CHANGELOG 0.0.7, workflow.parallel, default 1; PRJ-09"},
    KeyVersion{"workflow.cpu_cores", "0.0.12", "",
               "CHANGELOG 0.0.12, two budgets instead of Parallel (workflow.cpu_cores); PRJ-09"},
    KeyVersion{"workflow.gpus", "0.0.12", "",
               "CHANGELOG 0.0.12, two budgets instead of Parallel (workflow.gpus); PRJ-09"},
    KeyVersion{"workflow.last_node", "0.0.13", "", "CHANGELOG 0.0.13, [workflow] last_node; PRJ-09"},
    KeyVersion{"workflow.user_step_dirs", "", "", "MDBridge's own (US-02)"},
    KeyVersion{"workflow.cluster_mode", "", "", "MDBridge's own (WG-31)"},
    KeyVersion{"workflow.nodes.adopted", "0.0.10", "", "CHANGELOG 0.0.10, *Use this run* (adopted); PRJ-09"},
    KeyVersion{"workflow.nodes.dir_tag", "0.0.13", "folder_tag",
               "CHANGELOG 0.0.13, folder_tag of a [[workflow.nodes]] entry; PRJ-09, TERM-02"},
    KeyVersion{"workflow.scratch.adopted", "0.0.10", "", "CHANGELOG 0.0.10, *Use this run* (adopted); PRJ-09"},
    KeyVersion{"workflow.scratch.dir_tag", "0.0.13", "folder_tag",
               "CHANGELOG 0.0.13, folder_tag of a step; PRJ-09, TERM-02"},
    KeyVersion{"amber-build:drop_virtual", "0.0.12", "",
               "CHANGELOG 0.0.12, Amber build: *Remove Rosetta virtual residues (VRT/XXX)*; WG-29"},
    KeyVersion{"amber-build:pbradii", "0.1.4", "", "CHANGELOG 0.1.4, *GB radii (PBRadii)*; WG-37"},
    KeyVersion{"input-file:kind=dcd", "0.1.4", "", "CHANGELOG 0.1.4, new file kind dcd; WG-39"},
    KeyVersion{"input-file:kind=state", "0.1.4", "", "CHANGELOG 0.1.4, new file kind state; WG-39"},
    KeyVersion{"amber-md:waiting_exit", "0.0.13", "",
               "CHANGELOG 0.0.13, Amber MD: *While the separate script has not finished*; WG-44"},
    KeyVersion{"amber-md:conda_separate", "0.0.13", "",
               "CHANGELOG 0.0.13, *Conda in the separate script on a cluster too*; WG-45"},
    KeyVersion{"amber-md:stages.separate", "0.0.13", "",
               "CHANGELOG 0.0.13, stage option *Run in the separate script*; WG-42"},
    KeyVersion{"amber-md:stages.export", "0.0.13", "",
               "CHANGELOG 0.0.13, stage option *Pass the trajectory on*; WG-42"},
    KeyVersion{"amber-md:stages.dry", "0.0.13", "", "CHANGELOG 0.0.13, stage option *Dry trajectory label*; WG-42"},
    KeyVersion{"amber-md:stages.dry_pdb", "0.0.13", "",
               "CHANGELOG 0.0.13, stage option *Dry PDB of its last frame*; WG-42"},
    KeyVersion{"gromacs:waiting_exit", "0.0.13", "",
               "CHANGELOG 0.0.13, GROMACS: *While the separate script has not finished*; WG-44"},
    KeyVersion{"gromacs:conda_separate", "0.0.13", "",
               "CHANGELOG 0.0.13, *Conda in the separate script on a cluster too*; WG-45"},
};

// A version as comparable parts: per '.'-separated component its leading number (-1: none) and the
// rest; empty when the text has no leading number at all
std::vector<std::pair<long long, std::string>> versionParts(std::string_view text) {
    std::vector<std::pair<long long, std::string>> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find('.', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string_view part = text.substr(start, end - start);
        std::size_t digits = 0;
        while (digits < part.size() && digits < 15 && part[digits] >= '0' && part[digits] <= '9') {
            ++digits;
        }
        const long long number = digits ? std::stoll(std::string(part.substr(0, digits))) : -1;
        if (out.empty() && number < 0) {
            return {};
        }
        out.emplace_back(number, std::string(part.substr(digits)));
        start = end + 1;
    }
    return out;
}

class Required {
public:
    std::string version = kMdatkReference;

    void key(std::string_view name) {
        const KeyVersion* entry = keyVersion(name);
        if (entry && !entry->version.empty() && laterMdatkVersion(entry->version, version)) {
            version = std::string(entry->version);
        }
    }

    void table(const Value& value, const std::string& path) {
        const Table* items = value.get<Table>();
        if (!items) {
            return;
        }
        for (const auto& [name, item] : *items) {
            const std::string at = path.empty() ? name : path + "." + name;
            key(at);
            if (at == "workflow.nodes" || at == "workflow.scratch") {
                nodes(item, at);
            } else {
                any(item, at);
            }
        }
    }

private:
    void any(const Value& value, const std::string& path) {
        if (value.isTable()) {
            table(value, path);
        } else if (const Array* items = value.get<Array>()) {
            for (const Value& item : *items) {  // list items left out of the path
                any(item, path);
            }
        }
    }

    void nodes(const Value& value, const std::string& path) {
        const Array* list = value.get<Array>();
        if (!list) {
            any(value, path);
            return;
        }
        for (const Value& node : *list) {
            const Table* fields = node.get<Table>();
            if (!fields) {
                continue;
            }
            const Value* tool = node.find("tool");
            const std::string type = tool && tool->isString() ? tool->stringOr() : std::string();
            for (const auto& [name, item] : *fields) {
                const std::string at = path + "." + name;
                key(at);
                if (name == "settings") {
                    settings(item, type);
                } else {
                    any(item, at);
                }
            }
        }
    }

    // the settings of a step: its options, the records of a repeated section, the values of each
    void settings(const Value& value, const std::string& type) {
        const Table* items = value.get<Table>();
        if (!items || type.empty()) {
            return;
        }
        for (const auto& [name, item] : *items) {
            setting(type + ":" + name, item);
            if (const Array* records = item.get<Array>()) {
                for (const Value& record : *records) {
                    if (const Table* fields = record.get<Table>()) {
                        for (const auto& [field, entry] : *fields) {
                            setting(type + ":" + name + "." + field, entry);
                        }
                    }
                }
            }
        }
    }

    void setting(const std::string& name, const Value& value) {
        key(name);
        if (value.isString()) {
            key(name + "=" + value.stringOr());
        }
    }
};

}  // namespace

std::span<const KeyVersion> keyVersions() { return kKeyVersions; }

const KeyVersion* keyVersion(std::string_view key) {
    const auto it = std::find_if(kKeyVersions.begin(), kKeyVersions.end(),
                                 [key](const KeyVersion& entry) { return entry.key == key; });
    return it == kKeyVersions.end() ? nullptr : &*it;
}

std::string requiredMdatkVersion(const Value& plain) {
    Required required;
    required.table(plain, {});
    return required.version;
}

std::string requiredMdatkVersion(const Project& project) { return requiredMdatkVersion(toPlain(project)); }

bool laterMdatkVersion(std::string_view version, std::string_view than) {
    const auto a = versionParts(version);
    const auto b = versionParts(than);
    return !a.empty() && !b.empty() && a > b;
}

}  // namespace mdbridge::core
