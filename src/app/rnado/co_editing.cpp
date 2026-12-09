#include "rnado/co_editing.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <map>
#include <string>
#include <system_error>

#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_document.hpp"
#include "mdbridge/core/project_file.hpp"

namespace mdbridge::app::coedit {

namespace fs = std::filesystem;

FileStamp fileStamp(const fs::path& path) {
    std::error_code ec;
    if (path.empty() || !fs::is_regular_file(path, ec)) return std::nullopt;
    const auto time = fs::last_write_time(path, ec);
    if (ec) return std::nullopt;
    const auto size = fs::file_size(path, ec);
    if (ec) return std::nullopt;
    return std::make_pair(static_cast<std::int64_t>(time.time_since_epoch().count()), size);
}

core::Value workflowData(const core::Project& project) {
    const core::Value plain = core::toPlain(project);
    const core::Value* workflow = plain.find("workflow");
    return workflow ? *workflow : core::Value();
}

bool samePlan(const core::Value& a, const core::Value& b, const fs::path& file) {
    if (a == b) return true;
    std::error_code ec;
    fs::path dir = fs::absolute(file, ec).parent_path();
    if (ec) dir = file.parent_path();
    const std::string base = core::pathToUtf8(dir);
    try {
        const core::Project left = core::projectFromPlain(core::Value(core::Table{{"workflow", a}}), base);
        const core::Project right = core::projectFromPlain(core::Value(core::Table{{"workflow", b}}), base);
        return workflowData(left) == workflowData(right);
    } catch (const std::exception&) {
        return false;
    }
}

core::Value otherData(const core::Project& project) {
    core::Value plain = core::toPlain(project);
    if (auto* table = plain.get<core::Table>()) {
        table->erase(std::remove_if(table->begin(), table->end(), [](const auto& entry) { return entry.first == "workflow"; }),
                     table->end());
    }
    // the version of the file it was read from is part of what a save writes (PRJ-09)
    return core::Value(core::Table{{"settings", std::move(plain)}, {"mdatk_version", project.mdatkVersion}});
}

DiskState DiskState::of(const fs::path& path, const core::Project& project, FileStamp stamp) {
    return DiskState{path, stamp, workflowData(project), otherData(project)};
}

std::pair<DiskState, core::Project> DiskState::read(const fs::path& path) {
    const FileStamp stamp = fileStamp(path);
    const core::ProjectFile file = core::readProject(path);
    std::vector<std::string> warnings;  // the unknown keys: said when the window opened the file
    core::Project project = core::projectFromPlain(file.settings, {}, &warnings);
    const core::Value* version = file.header.find("mdatk_version");
    project.mdatkVersion = version && version->isString() ? version->stringOr() : std::string();
    DiskState state = of(path, project, stamp);
    return {std::move(state), std::move(project)};
}

bool DiskState::changed() const { return fileStamp(path) != stamp; }

std::vector<GroupRename> groupRenames(const std::vector<core::ResidueGroup>& before,
                                      const std::vector<core::ResidueGroup>& after) {
    std::vector<std::string> oldNames;
    for (const core::ResidueGroup& g : before) oldNames.push_back(g.name);
    const auto isNew = [&](const std::string& name) {
        return std::none_of(before.begin(), before.end(), [&](const core::ResidueGroup& g) { return g.name == name; });
    };
    const auto isKept = [&](const std::string& name) {
        return std::any_of(after.begin(), after.end(), [&](const core::ResidueGroup& h) { return h.name == name; });
    };
    std::vector<std::size_t> gone;
    for (std::size_t k = 0; k < before.size(); ++k) {
        if (!isKept(before[k].name)) gone.push_back(k);
    }
    std::vector<std::size_t> added;
    for (std::size_t j = 0; j < after.size(); ++j) {
        if (isNew(after[j].name)) added.push_back(j);
    }
    const auto key = [](const core::ResidueGroup& g) { return std::make_pair(g.residues, g.selection); };
    std::map<std::size_t, std::size_t> pairs;  // index in before -> index in after
    for (std::size_t k : gone) {
        std::vector<std::size_t> same;
        for (std::size_t j : added) {
            if (key(after[j]) == key(before[k])) same.push_back(j);
        }
        const auto twins = std::count_if(gone.begin(), gone.end(), [&](std::size_t i) { return key(before[i]) == key(before[k]); });
        if (same.size() == 1 && twins == 1) {
            pairs[k] = same.front();
            added.erase(std::find(added.begin(), added.end(), same.front()));
        }
    }
    for (std::size_t k : gone) {
        // renamed in its row, residues edited as well
        if (pairs.count(k) == 0 && std::find(added.begin(), added.end(), k) != added.end()) {
            pairs[k] = k;
            added.erase(std::find(added.begin(), added.end(), k));
        }
    }
    std::vector<GroupRename> out;
    std::vector<std::string> names = oldNames;
    for (const auto& [k, j] : pairs) {
        const std::string& from = before[k].name;
        const std::string& to = after[j].name;
        out.push_back(GroupRename{from, to, names});
        for (std::string& n : names) {
            if (n == from) n = to;
        }
    }
    return out;
}

void renameGroupsIn(core::WorkflowParams& workflow, const std::vector<GroupRename>& renames) {
    for (const GroupRename& r : renames) {
        core::Project scratch;
        scratch.groups.clear();
        for (const std::string& name : r.names) {
            core::ResidueGroup g;
            g.name = name;
            scratch.groups.push_back(g);
        }
        scratch.workflow = workflow;
        try {
            core::renameGroup(scratch, r.from, r.to);
        } catch (const std::exception&) {  // the group or its new name does not fit any more
            continue;
        }
        workflow = std::move(scratch.workflow);
    }
}

core::WorkflowParams renamedWorkflow(core::WorkflowParams workflow, const std::vector<GroupRename>& renames) {
    renameGroupsIn(workflow, renames);
    return workflow;
}

core::Value renamedData(const core::Value& data, const std::vector<GroupRename>& renames) {
    if (renames.empty()) return data;
    core::Project project;
    try {
        project = core::projectFromPlain(core::Value(core::Table{{"workflow", data}}));
    } catch (const std::exception&) {
        return data;
    }
    renameGroupsIn(project.workflow, renames);
    return workflowData(project);
}

std::string renamesText(const std::vector<GroupRename>& renames) {
    std::string text;
    for (const GroupRename& r : renames) {
        if (!text.empty()) text += ", ";
        text += r.from + " → " + r.to;
    }
    return text;
}

bool holdsAnalysisOnly(const core::Project& project, bool paramsLog) {
    if (paramsLog) return true;
    return project.workflow.nodes.empty() && (!project.inputs.topology.empty() || !project.inputs.trajectories.empty());
}

}  // namespace mdbridge::app::coedit
