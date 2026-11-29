#include "rnado/plan_jobs.hpp"

#include <memory>
#include <string>

#include "gui/tools/host.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "pubchem.hpp"
#include "pubchem_qt.hpp"

namespace mdbridge::app::rnado {

const workflow::Generators& programGenerators() { return tools::programGenerators(); }

workflow::PlanOptions planOptions(const core::Project& project, const core::Reporter* reporter,
                                  const workflow::Generators& generators) {
    workflow::PlanOptions options;
    options.root = core::workflowDir(project);
    options.groups = project.groups;
    options.generators = &generators;
    options.mdbridge = workflow::mdbridgeProgram();
    if (reporter != nullptr) {
        options.limits.cancel = reporter->cancelFlag();
    }
    return options;
}

}  // namespace mdbridge::app::rnado
