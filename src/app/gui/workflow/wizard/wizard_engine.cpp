#include "gui/workflow/wizard/wizard_engine.hpp"

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <utility>

#include "mdbridge/core/errors.hpp"
#include "mdbridge/core/log.hpp"
#include "mdbridge/core/step_log.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/runner.hpp"
#include "pubchem_qt.hpp"

namespace mdbridge::app::wizard {

namespace wf = mdbridge::workflow;

std::string NodeLocation::path() const {
    return std::string(scratch ? "workflow.scratch." : "workflow.nodes.") + std::to_string(index);
}

std::optional<NodeLocation> locateNode(const core::WorkflowParams& workflow, std::string_view nodeId, bool standalone) {
    const std::vector<core::PlanNode>& list = standalone ? workflow.scratch : workflow.nodes;
    for (std::size_t k = 0; k < list.size(); ++k) {
        if (list[k].id == nodeId) {
            return NodeLocation{standalone, k};
        }
    }
    return std::nullopt;
}

const core::PlanNode* findNode(const core::WorkflowParams& workflow, std::string_view nodeId, bool standalone) {
    const std::optional<NodeLocation> at = locateNode(workflow, nodeId, standalone);
    if (!at) {
        return nullptr;
    }
    return &(standalone ? workflow.scratch : workflow.nodes)[at->index];
}

core::PlanNode* findNode(core::WorkflowParams& workflow, std::string_view nodeId, bool standalone) {
    const std::optional<NodeLocation> at = locateNode(workflow, nodeId, standalone);
    if (!at) {
        return nullptr;
    }
    return &(standalone ? workflow.scratch : workflow.nodes)[at->index];
}

std::string scratchId(std::string_view tool) { return "wizard-" + std::string(tool); }

core::Table normaliseKeeping(const core::StepType& type, const core::Table& settings,
                             const std::function<void(const std::string&)>& warn) {
    // unknown keys: the warning is the caller's (MDATK logs "ignoring unknown settings"); kept here
    core::Table out = type.normalise(settings, nullptr, [&](const std::string& message) {
        if (message.find("ignoring unknown settings") == std::string::npos && warn) {
            warn(message);
        }
    });
    for (const auto& [key, value] : settings) {
        const bool known = std::any_of(out.begin(), out.end(), [&](const auto& e) { return e.first == key; });
        if (!known) {
            out.emplace_back(key, value);
        }
    }
    return out;
}

const workflow::Generators& defaultGenerators() {
    static const wf::Generators registry = [] {
        wf::Generators loaded;
        wf::lua::LoadOptions options;
        const NetworkBackend network = qtNetworkBackend();
        if (network.get) {
            options.services.pubchem = [get = network.get](const std::string& id, double timeoutSeconds) {
                return fetchPubchemSmiles(id, timeoutSeconds, get);
            };
        }
        wf::lua::registerBuiltInSteps(loaded, options);
        return loaded;
    }();
    return registry;
}

bool mayLookUp(const workflow::Generators& generators, std::string_view tool, const core::Table& settings) {
    const auto* step = dynamic_cast<const wf::lua::LuaStep*>(generators.find(tool));
    if (step == nullptr || step->pubchemSetting().empty()) {
        return false;
    }
    for (const auto& [key, value] : settings) {
        if (key == step->pubchemSetting()) {
            const bool* on = value.get<bool>();
            return on != nullptr && *on;
        }
    }
    return false;
}

workflow::Plan makePlan(const PlanRequest& request, bool preview) {
    wf::PlanOptions options;
    options.root = core::workflowDir(request.project);
    options.groups = request.project.groups;
    options.generators = request.generators != nullptr ? request.generators : &defaultGenerators();
    options.mdbridge = request.mdbridge;
    options.preview = preview;
    options.limits = request.limits;
    const core::WorkflowParams& workflow = request.project.workflow;
    if (request.standalone) {
        const core::PlanNode* node = findNode(workflow, request.nodeId, true);
        if (node == nullptr) {
            throw std::out_of_range("the script wizard's settings of '" + request.nodeId + "' are gone");
        }
        return wf::singleStepPlan(workflow, *node, std::move(options));
    }
    return wf::Plan(workflow, std::move(options));
}

namespace {

std::string joined(const std::string& root, const std::string& folder) {
    // os.path.join(root, folder)
    if (root.empty()) {
        return folder;
    }
    const bool slash = root.back() == '/' || root.back() == '\\';
    return slash ? root + folder : root + "/" + folder;
}

}  // namespace

Preview preview(const PlanRequest& request) {
    Preview out;
    try {
        wf::Plan plan = makePlan(request, true);
        out.stamp = plan.stamp();
        out.root = plan.root();
        const wf::ResolvedStep* step = plan.step(request.nodeId);
        if (step == nullptr) {
            out.folder = joined(out.root, "");
            return out;
        }
        out.found = true;
        out.label = step->label;
        out.issues = step->issues;
        out.inputPorts = step->inputPorts;
        out.folder = joined(out.root, step->ctx ? step->ctx->folder : std::string());
        if (step->ok() && step->ctx) {
            out.files = plan.files(request.nodeId);
            const wf::ResolvedStep& after = plan.at(request.nodeId);
            if (!after.generateError.empty()) {
                out.issues.push_back(wf::makeIssue(wf::kError, "cannot generate the files: " + after.generateError));
            }
        }
        for (const auto& [port, value] : step->outputs) {
            out.outputs.push_back(PortFiles{port, value.paths, value.source, value.sourceLabel});
        }
        if (step->ctx) {
            for (const auto& [port, value] : step->ctx->inputs) {
                out.inputs.push_back(PortFiles{port, value.paths, value.source, value.sourceLabel});
            }
        }
    } catch (const std::exception& e) {
        out = Preview();
        out.error = e.what();
    }
    return out;
}

WriteResult write(const PlanRequest& request, const std::filesystem::path& projectFile, bool run) {
    WriteResult out;
    try {
        wf::Plan plan = makePlan(request, false);
        out.stamp = plan.stamp();
        const wf::ResolvedStep* step = plan.step(request.nodeId);
        if (step == nullptr || !step->ok()) {
            out.hadErrors = true;
            return out;
        }
        const std::string label = step->type != nullptr ? step->type->label : step->node.tool;
        const std::vector<std::string> ids{request.nodeId};
        core::logged(projectFile, "workflow write", "Script wizard: " + label, {}, [&](core::LogEntry& entry) {
            out.report = plan.write(ids, false);
            entry.files = out.report.written;
            entry.summary = std::to_string(out.report.written.size()) + " file(s) written";
        });
        out.written = true;
        if (run && out.report.skipped.empty()) {
            const wf::RunSelection selection = wf::selectRun(plan, ids, false);
            out.jobs = selection.jobs;
            out.separate = selection.separate;
        }
    } catch (const core::Cancelled&) {
        throw;
    } catch (const std::exception& e) {
        out.written = false;
        out.error = e.what();
    }
    return out;
}

std::string parentFolder(std::string_view path) {
#ifdef _WIN32
    const std::size_t cut = path.find_last_of("/\\");
#else
    const std::size_t cut = path.rfind('/');
#endif
    if (cut == std::string_view::npos) {
        return {};
    }
    return std::string(path.substr(0, cut == 0 ? 1 : cut));
}

}  // namespace mdbridge::app::wizard
