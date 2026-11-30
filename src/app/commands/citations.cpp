// What a project cites: the settings' references and the run-time ones of its cached results.
#include "citations.hpp"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mdbridge/analysis/cache.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/lua/user_steps.hpp"
#include "mdbridge/workflow/outside_paths.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace mdbridge::app {

namespace fs = std::filesystem;
namespace wf = mdbridge::workflow;
using core::Table;
using core::Value;

namespace {

// The time each plan operation of a citation listing may take (the planner's kInteractiveSeconds,
// PL-11: About runs on the interface thread; the built-in steps take milliseconds).
constexpr double kCitationSeconds = 10.0;

bool contains(const std::vector<std::string>& items, const std::string& item) {
    return std::find(items.begin(), items.end(), item) != items.end();
}

std::string text(std::string_view view) { return std::string(view); }

core::Array textArray(const std::vector<std::string>& items) {
    core::Array out;
    for (const std::string& s : items) {
        out.emplace_back(s);
    }
    return out;
}

}  // namespace

const wf::Generators& citationStepTypes() {
    static const std::unique_ptr<const wf::Generators> registry = [] {
        auto loaded = std::make_unique<wf::Generators>();
        wf::lua::registerBuiltInSteps(*loaded, wf::lua::LoadOptions{});  // no services: no PubChem transport
        return std::unique_ptr<const wf::Generators>(std::move(loaded));
    }();
    return *registry;
}

std::vector<std::vector<std::string>> planStepResources(const core::Project& project,
                                                        const wf::Generators& stepTypes) {
    std::vector<std::vector<std::string>> out;
    if (project.workflow.nodes.empty()) {  // project_resources: `if plan is None and project.workflow.nodes`
        return out;
    }
    try {
        wf::PlanOptions options;
        options.root = core::workflowDir(project);
        options.groups = project.groups;
        options.generators = &stepTypes;
        options.preview = true;  // never a network lookup (LUA-18); nothing is written
        options.limits.seconds = kCitationSeconds;
        const wf::Plan plan(project.workflow, options);
        for (const std::string& id : plan.order()) {
            if (plan.at(id).generates()) {
                out.push_back(plan.stepResources(id));
            }
        }
    } catch (const std::exception&) {  // a plan that cannot be resolved counts as none
        out.clear();
    }
    return out;
}

std::vector<std::string> projectResourceIds(const core::Project& project, const wf::Generators& stepTypes) {
    return core::citations::projectResources(project, planStepResources(project, stepTypes));
}

std::vector<std::string> projectResourceIds(const core::Project& project, const fs::path& projectFile,
                                            const StepTypeOptions& options) {
    if (options.userStepsLeftOut != nullptr) {
        *options.userStepsLeftOut = false;
    }
    if (project.workflow.nodes.empty()) {
        return core::citations::projectResources(project, {});
    }
    std::unique_ptr<wf::lua::ProjectSteps> steps;
    try {
        steps = wf::lua::loadProjectSteps(citationStepTypes(), projectFile, project.workflow,
                                          options.load != nullptr ? *options.load : wf::lua::LoadOptions{});
    } catch (const std::exception& e) {  // as RNAdo: the built-in step types alone
        if (options.messages != nullptr) {
            options.messages->push_back(std::string("error: the user step types could not be loaded: ") + e.what());
        }
    }
    if (!steps || steps->steps().empty()) {
        return projectResourceIds(project, citationStepTypes());
    }
    if (options.messages != nullptr) {  // what the workflow commands print (US-03)
        for (const std::string& line : steps->messages()) {
            options.messages->push_back(line);
        }
    }
    core::Project resolved = project;
    // US-04: the paths outside the project directory of a project opened from another place, found with
    // the built-in generators only (no user step runs); a project they cannot be checked for counts as
    // unreviewed
    bool unreviewed = false;
    try {
        wf::lua::resolveUserStepPaths(resolved.workflow, projectFile, steps->generators());  // US-02
        if (wf::openedFromAnotherPlace(projectFile)) {
            const std::vector<wf::OutsidePath> outside = wf::outsidePaths(resolved, projectFile, steps->generators());
            unreviewed = !outside.empty();
            if (!options.leaveOutUnreviewedUserSteps && options.messages != nullptr) {  // as the workflow commands
                for (const wf::OutsidePath& path : outside) {
                    options.messages->push_back(wf::outsidePathWarning(path, projectFile));
                }
            }
        }
    } catch (const std::exception&) {
        unreviewed = true;
    }
    if (unreviewed && options.leaveOutUnreviewedUserSteps) {  // nobody was asked: the built-in step types only
        if (options.userStepsLeftOut != nullptr) {
            *options.userStepsLeftOut = true;
        }
        return projectResourceIds(project, citationStepTypes());
    }
    return projectResourceIds(resolved, steps->generators());
}

namespace {

// The citations of a project whose resources are `resources`.
ProjectCitations citationsOf(const core::Project& project, const std::vector<std::string>& resources) {
    namespace cit = core::citations;
    ProjectCitations out;
    out.groups = cit::grouped(resources);
    out.settingsKeys = cit::keysFor(resources);
    try {
        const analysis::CacheStore cache(core::cacheDir(project));
        const std::optional<Value> manifest = cache.readManifest();
        const Value* entries = manifest && manifest->isTable() ? manifest->find("entries") : nullptr;
        if (entries && entries->isArray()) {
            for (const Value& entry : *entries->get<core::Array>()) {
                const Value* name = entry.isTable() ? entry.find("name") : nullptr;
                const Value* key = entry.isTable() ? entry.find("key") : nullptr;
                const std::optional<analysis::CachedResult> cached =
                    name && key && name->isString() && key->isString()
                        ? cache.loadResult(*name->get<std::string>(), *key->get<std::string>())
                        : std::nullopt;
                if (!cached) {  // an incomplete cache records nothing
                    out.cacheKeys.clear();
                    break;
                }
                for (const auto& [field, value] : cached->result.meta) {
                    if (field != "citation_keys" || !value.isArray()) {
                        continue;
                    }
                    for (const Value& item : *value.get<core::Array>()) {
                        if (const std::string* k = item.get<std::string>(); k && !contains(out.cacheKeys, *k)) {
                            out.cacheKeys.push_back(*k);
                        }
                    }
                }
            }
        }
    } catch (const std::exception&) {  // an unreadable manifest: no run-time keys
        out.cacheKeys.clear();
    }
    out.keys = cit::withRunKeys(out.settingsKeys, out.cacheKeys);
    for (const std::string& k : out.keys) {
        if (!contains(out.settingsKeys, k)) {
            out.runOnly.push_back(k);
        }
    }
    return out;
}

}  // namespace

ProjectCitations projectCitations(const core::Project& project, const fs::path& projectFile,
                                  const StepTypeOptions& options) {
    bool leftOut = false;
    StepTypeOptions own = options;
    own.userStepsLeftOut = &leftOut;
    ProjectCitations out = citationsOf(project, projectResourceIds(project, projectFile, own));
    out.userStepsLeftOut = leftOut;
    if (options.userStepsLeftOut != nullptr) {
        *options.userStepsLeftOut = leftOut;
    }
    return out;
}

ProjectCitations projectCitations(const core::Project& project, const wf::Generators& stepTypes) {
    return citationsOf(project, projectResourceIds(project, stepTypes));
}

std::string citationText(const ProjectCitations& c) {
    const std::string note = c.userStepsLeftOut ? "\n" + std::string(kUserStepsNotCited) + "\n" : std::string();
    if (c.keys.empty()) {
        return "This project uses no external resource with a reference yet.\n" + note;
    }
    std::string out = "Resources this project uses (" + std::to_string(c.keys.size()) +
                      " references; each generated script lists only its own):\n\n";
    for (const auto& [res, refs] : c.groups) {
        if (refs.empty()) {
            continue;
        }
        out += text(res.name) + (res.note.empty() ? "" : " - " + text(res.note)) + "\n";
        for (const core::citations::Reference& r : refs) {
            out += "    " + text(r.text) + "\n";
        }
        out += "\n";
    }
    if (!c.runOnly.empty()) {
        out += "Recorded by the cached results of the last run:\n";
        for (const core::citations::Reference& r : core::citations::references(c.runOnly)) {
            out += "    " + text(r.text) + "\n";
        }
        out += "\n";
    }
    if (c.userStepsLeftOut) {  // after the blank line that ends the last block
        out += std::string(kUserStepsNotCited) + "\n";
    }
    return out;
}

Value citationJson(const ProjectCitations& c) {
    core::Array resources;
    for (const auto& [res, refs] : c.groups) {
        std::vector<std::string> keys;
        for (const std::string_view k : res.keys) {
            keys.push_back(text(k));
        }
        resources.emplace_back(Table{{"id", text(res.id)},
                                     {"name", text(res.name)},
                                     {"note", text(res.note)},
                                     {"keys", textArray(keys)}});
    }
    return Table{{"keys", textArray(c.keys)},
                 {"settings_keys", textArray(c.settingsKeys)},
                 {"run_keys", textArray(c.cacheKeys)},
                 {"resources", std::move(resources)}};
}

}  // namespace mdbridge::app
