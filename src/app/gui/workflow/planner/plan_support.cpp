#include "gui/workflow/planner/plan_support.hpp"

#include "gui/tools/host.hpp"
#include "mdbridge/workflow/lua/user_steps.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <mutex>
#include <tuple>
#include <utility>

#include <QDesktopServices>
#include <QUrl>

#include "commands/commands.hpp"
#include "commands/pubchem.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "pubchem_qt.hpp"

namespace mdbridge::app::workflow_gui {

namespace wf = mdbridge::workflow;

const wf::Generators& bundledGenerators() { return tools::programGenerators(); }

core::Project withUserStepPaths(core::Project project, const std::filesystem::path& projectFile,
                                const wf::Generators& generators) {
    wf::lua::resolveUserStepPaths(project.workflow, projectFile, generators);
    return project;
}

wf::PlanOptions planOptions(const core::Project& project, const wf::Generators& generators,
                            const std::atomic<bool>* cancel) {
    wf::PlanOptions options;
    options.root = core::workflowDir(project);
    options.groups = project.groups;
    options.generators = &generators;
    options.mdbridge = wf::mdbridgeProgram();
    options.mdbridgeCommand = mdbridgeCommand();  // cluster mode (WG-31)
    options.limits.cancel = cancel;
    return options;
}

std::vector<AnalysisSource> analysisSources(const wf::Plan& plan, std::string_view nodeId) {
    std::vector<AnalysisSource> out;
    const wf::ResolvedStep* step = plan.step(nodeId);
    if (step == nullptr) return out;
    if (step->node.tool == "mdatk") {
        AnalysisSource source;
        source.label = "Analysis inputs";
        std::tie(source.topology, source.trajectories) = wf::analysisInputs(plan, nodeId);
        for (const auto& [key, value] : step->settings) {
            if (key == "clean" && value.get<bool>() != nullptr) source.clean = *value.get<bool>();
        }
        out.push_back(std::move(source));
        return out;
    }
    const auto oneOf = [](const std::string& kind, const auto& kinds) {
        return std::find(kinds.begin(), kinds.end(), kind) != kinds.end();
    };
    static constexpr std::array<std::string_view, 3> kTrajectoryKinds{"nc", "xtc", "dcd"};
    static constexpr std::array<std::string_view, 4> kTopologyKinds{"parm7", "top", "gro", "pdb"};
    const auto topologyPort = [&](const std::string& name) -> const wf::PortValue* {
        const wf::PortValue* value = wf::findPort(step->outputs, name);
        return value != nullptr && oneOf(value->kind, kTopologyKinds) && !value->paths.empty() ? value : nullptr;
    };
    for (const auto& [name, value] : step->outputs) {
        if (!oneOf(value.kind, kTrajectoryKinds) || value.paths.empty()) continue;
        AnalysisSource source;
        source.port = name;
        source.label = name;
        for (const core::Port& port : step->outputPorts) {
            if (port.name == name && !port.label.empty()) source.label = port.label;
        }
        for (const std::string& path : value.paths) source.trajectories.push_back(plan.nodePath(path));
        constexpr std::string_view kTrajectory = "trajectory";
        std::string prefix;
        if (name.size() > kTrajectory.size() && name.compare(name.size() - kTrajectory.size(), kTrajectory.size(), kTrajectory) == 0) {
            prefix = name.substr(0, name.size() - kTrajectory.size());
        }
        const wf::PortValue* top = topologyPort(prefix + "topology");
        if (top == nullptr) top = topologyPort("topology");
        for (const auto& output : step->outputs) {
            if (top == nullptr) top = topologyPort(output.first);
        }
        if (top == nullptr && step->ctx) {
            const wf::PortValue* read = step->ctx->value("topology");
            if (read != nullptr && !read->paths.empty()) top = read;
        }
        if (top != nullptr) source.topology = plan.nodePath(top->path());
        source.clean = prefix.empty();
        out.push_back(std::move(source));
    }
    return out;
}

bool mayUsePubchem(const wf::Plan& plan, const wf::Selection& ids) {
    for (const std::string& id : ids ? *ids : plan.stepIds()) {
        const wf::ResolvedStep* step = plan.step(id);
        if (step == nullptr || !step->generates() || !step->ok()) {
            continue;
        }
        const auto* lua = dynamic_cast<const wf::lua::LuaStep*>(step->generator);
        if (lua != nullptr && lua->origin() == wf::lua::StepOrigin::User) {
            return true;  // a user step: written on the job thread too (PL-11), whatever it does
        }
        if (lua == nullptr || lua->pubchemSetting().empty()) {
            continue;
        }
        for (const auto& [key, value] : step->settings) {
            if (key == lua->pubchemSetting() && value.get<bool>() != nullptr && *value.get<bool>()) {
                return true;
            }
        }
    }
    return false;
}

namespace {

OpenFolderFunction& openFolderFunction() {
    static OpenFolderFunction function;
    return function;
}

}  // namespace

OpenFolderFunction setOpenFolderFunction(OpenFolderFunction function) {
    OpenFolderFunction previous = std::move(openFolderFunction());
    openFolderFunction() = std::move(function);
    return previous;
}

bool openFolderInFileManager(const QString& folder) {
    if (const OpenFolderFunction& function = openFolderFunction()) {
        return function(folder);
    }
    return QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

}  // namespace mdbridge::app::workflow_gui
