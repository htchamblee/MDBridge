#include "rnado/plan_jobs.hpp"

#include <memory>
#include <string>

#include "mdbridge/core/project.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "pubchem.hpp"
#include "pubchem_qt.hpp"

namespace mdbridge::app::rnado {

const workflow::Generators& programGenerators() {
    static const std::unique_ptr<workflow::Generators> registry = [] {
        auto loaded = std::make_unique<workflow::Generators>();
        workflow::lua::LoadOptions options;
        const NetworkBackend network = qtNetworkBackend();
        if (network.get) {
            const HttpGet get = network.get;
            options.services.pubchem = [get](const std::string& id, double timeoutSeconds) {
                return fetchPubchemSmiles(id, timeoutSeconds, get);
            };
        }
        workflow::lua::registerBuiltInSteps(*loaded, options);
        return loaded;
    }();
    return *registry;
}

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
