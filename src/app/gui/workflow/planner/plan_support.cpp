#include "gui/workflow/planner/plan_support.hpp"

#include "gui/tools/host.hpp"
#include "mdbridge/workflow/lua/user_steps.hpp"

#include <memory>
#include <mutex>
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
