#include "gui/tools/host.hpp"

#include <memory>
#include <string>

#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "pubchem.hpp"
#include "pubchem_qt.hpp"

namespace mdbridge::app::tools {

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

const workflow::Generators& Host::stepTypes() { return programGenerators(); }

}  // namespace mdbridge::app::tools
