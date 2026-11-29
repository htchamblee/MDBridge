// Absolute paths outside the project directory (US-04). See outside_paths.hpp.
#include "mdbridge/workflow/outside_paths.hpp"

#include <algorithm>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/text.hpp"
#include "mdbridge/core/value.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace mdbridge::workflow {

namespace fs = std::filesystem;

namespace {

std::string repr(std::string_view text) { return core::pythonRepr(core::Value(std::string(text))); }

bool sameName(const fs::path& a, const fs::path& b) {
#ifdef _WIN32
    std::string x = a.generic_string(), y = b.generic_string();
    if (x.size() != y.size()) {
        return false;
    }
    for (std::size_t i = 0; i < x.size(); ++i) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(x[i]) != lower(y[i])) {
            return false;
        }
    }
    return true;
#else
    return a == b;
#endif
}

fs::path absoluteNormal(const fs::path& path) {
    std::error_code error;
    const fs::path absolute = fs::absolute(path, error);
    return (error ? path : absolute).lexically_normal();
}

fs::path projectFolder(const fs::path& projectFile) { return absoluteNormal(projectFile).parent_path(); }

// A place of the project that holds a path
struct Place {
    OutsideKind kind;
    std::string nodeId;
    std::string key;
    std::string label;
};

using Visit = std::function<void(const Place& place, std::string& value)>;

std::string portLabel(const core::StepType* type, const std::string& port, bool input) {
    if (type != nullptr) {
        for (const core::Port& p : input ? type->inputs : type->outputs) {
            if (p.name == port && !p.label.empty()) {
                return p.label;
            }
        }
    }
    return port;
}

// The label of an output port for the step's settings (Generator::outputPorts)
std::string outputLabel(const ResolvedStep& step, const std::string& port) {
    for (const core::Port& p : step.outputPorts) {
        if (p.name == port && !p.label.empty()) {
            return p.label;
        }
    }
    return port;
}

std::string optionLabel(const core::Option& option) { return option.label.empty() ? option.key : option.label; }

// Calls `visit` for every path value of the project (see outsidePaths), which it may change.
void walk(core::Project& project, const Generators& generators, const Visit& visit) {
    core::WorkflowParams& w = project.workflow;
    if (!w.out_dir.empty()) {
        visit(Place{OutsideKind::PlanFolder, {}, "workflow.out_dir", "the plan directory (workflow.out_dir)"}, w.out_dir);
    } else if (!project.output.out_dir.empty()) {
        visit(Place{OutsideKind::PlanFolder, {}, "output.out_dir", "the output directory, which holds the plan directory"},
              project.output.out_dir);
    }
    const auto nodes = [&](std::vector<core::PlanNode>& list, const std::string& where, bool scratch) {
        for (std::size_t i = 0; i < list.size(); ++i) {
            core::PlanNode& node = list[i];
            const core::StepType* type = generators.findType(node.tool);
            const std::string at = where + "." + std::to_string(i);
            const std::string title =
                scratch ? "the script wizard's " + (type != nullptr ? type->label : node.tool) : stepTitle(node, &generators);
            for (auto& [port, value] : node.files) {
                std::string* text = value.get<std::string>();
                if (text == nullptr) {
                    continue;
                }
                const Place place{OutsideKind::HandPicked, node.id, at + ".files." + port,
                                  title + ": the hand-picked input " + repr(portLabel(type, port, true))};
                std::string joined;
                bool changed = false;
                for (std::size_t start = 0; start <= text->size();) {
                    const std::size_t end = std::min(text->find(';', start), text->size());
                    std::string piece = core::pythonStrip(std::string_view(*text).substr(start, end - start));
                    if (!piece.empty()) {
                        const std::string was = piece;
                        visit(place, piece);
                        changed = changed || piece != was;
                        joined += (joined.empty() ? "" : ";") + piece;
                    }
                    start = end + 1;
                }
                if (changed) {
                    *text = joined;
                }
            }
            if (type == nullptr) {
                continue;
            }
            const auto setting = [&](const std::string& label, std::string& text, const std::string& keyPath) {
                if (!core::pythonStrip(text).empty()) {
                    visit(Place{OutsideKind::FileSetting, node.id, keyPath, title + ": the setting " + repr(label)}, text);
                }
            };
            std::vector<std::string> keys = type->pathSettings;
            for (const core::Section& section : type->sections) {
                for (const core::Option& option : section.options) {
                    if (!section.repeat && option.kind == core::OptionKind::File &&
                        std::find(keys.begin(), keys.end(), option.key) == keys.end()) {
                        keys.push_back(option.key);
                    }
                }
            }
            for (const std::string& key : keys) {
                const core::Option* option = type->flatOption(key);
                for (auto& [name, value] : node.settings) {
                    if (name == key) {
                        if (std::string* text = value.get<std::string>()) {
                            setting(option != nullptr ? optionLabel(*option) : key, *text, at + ".settings." + key);
                        }
                        break;
                    }
                }
            }
            for (const core::Section& section : type->sections) {
                if (!section.repeat) {
                    continue;
                }
                for (auto& [name, value] : node.settings) {
                    core::Array* records = name == section.key ? value.get<core::Array>() : nullptr;
                    if (records == nullptr) {
                        continue;
                    }
                    for (std::size_t r = 0; r < records->size(); ++r) {
                        core::Table* record = (*records)[r].get<core::Table>();
                        if (record == nullptr) {
                            continue;
                        }
                        for (const core::Option& option : section.options) {
                            if (option.kind != core::OptionKind::File) {
                                continue;
                            }
                            for (auto& [field, fieldValue] : *record) {
                                std::string* text = field == option.key ? fieldValue.get<std::string>() : nullptr;
                                if (text != nullptr) {
                                    setting(optionLabel(option), *text,
                                            at + ".settings." + section.key + "." + std::to_string(r) + "." + option.key);
                                }
                            }
                        }
                    }
                }
            }
        }
    };
    nodes(w.nodes, "workflow.nodes", false);
    nodes(w.scratch, "workflow.scratch", true);
}

bool isAbsolute(std::string_view path) { return core::pathFromUtf8(path).is_absolute(); }

std::string normalText(std::string_view path) { return core::pathToUtf8(core::pathFromUtf8(path).lexically_normal()); }

// `path` as loadProject resolves it against the project directory `base` ("" stays ""; "~" expanded)
std::string resolved(const std::string& path, const std::string& base) {
    const std::string stripped = core::pythonStrip(path);
    return stripped.empty() ? std::string() : core::resolvePath(stripped, base);
}

}  // namespace

bool insideFolder(std::string_view path, const fs::path& folder) {
    const fs::path p = core::pathFromUtf8(path);
    if (!p.is_absolute()) {
        return true;
    }
    const fs::path a = p.lexically_normal();
    const fs::path b = folder.lexically_normal();
    auto ai = a.begin();
    for (const fs::path& part : b) {
        if (part.empty()) {  // a trailing separator
            continue;
        }
        while (ai != a.end() && ai->empty()) {
            ++ai;
        }
        if (ai == a.end() || !sameName(*ai, part)) {
            return false;
        }
        ++ai;
    }
    return true;
}

std::vector<OutsidePath> outsidePaths(const core::Project& project, const fs::path& projectFile,
                                      const Generators& generators) {
    std::vector<OutsidePath> out;
    if (projectFile.empty()) {
        return out;
    }
    const fs::path folder = projectFolder(projectFile);
    const std::string base = core::pathToUtf8(folder);
    std::map<std::string, std::size_t, std::less<>> index;
    const auto add = [&](const std::string& path, OutsideUse use, bool replaceable) {
        const std::string absolute = resolved(path, base);
        if (absolute.empty() || !isAbsolute(absolute) || insideFolder(absolute, folder)) {
            return;
        }
        const std::string key = normalText(absolute);
        auto it = index.find(key);
        if (it == index.end()) {
            it = index.emplace(key, out.size()).first;
            out.push_back(OutsidePath{path, absolute, {}, false});
        }
        OutsidePath& entry = out[it->second];
        for (const OutsideUse& u : entry.uses) {
            if (u.key == use.key) {
                return;
            }
        }
        entry.uses.push_back(std::move(use));
        entry.replaceable = entry.replaceable || replaceable;
    };
    core::Project copy = project;
    walk(copy, generators, [&](const Place& place, std::string& value) {
        add(value, OutsideUse{place.kind, place.nodeId, place.key, place.label}, true);
    });
    // the paths the built-in steps pass on (no user step runs: it would get the handles first)
    Generators builtIns;
    for (const std::string& name : generators.names()) {
        std::shared_ptr<const Generator> g = generators.findShared(name);
        if (g && !g->ownType()) {
            builtIns.add(g);
        }
    }
    std::map<std::string, std::size_t, std::less<>> nodeIndex;
    for (std::size_t i = 0; i < project.workflow.nodes.size(); ++i) {
        nodeIndex.emplace(project.workflow.nodes[i].id, i);
    }
    try {
        core::Project absolute = project;  // paths as loadProject reads them
        core::resolvePaths(absolute, base);
        PlanOptions options;
        options.root = core::workflowDir(absolute);
        options.groups = absolute.groups;
        options.generators = &builtIns;
        options.preview = true;
        const Plan plan(absolute.workflow, options);
        for (const std::string& id : plan.allStepIds()) {
            const ResolvedStep* step = plan.step(id);
            if (step == nullptr) {
                continue;
            }
            const auto at = nodeIndex.find(id);
            const std::string where = at != nodeIndex.end() ? "workflow.nodes." + std::to_string(at->second) : id;
            for (const auto& [port, value] : step->outputs) {
                for (const std::string& path : value.paths) {
                    add(path,
                        OutsideUse{OutsideKind::PortPath, id, where + " output " + repr(port),
                                   step->label + ": the output " + repr(outputLabel(*step, port))},
                        false);
                }
            }
        }
    } catch (const std::exception&) {  // a plan that cannot be resolved: its other paths are listed
    }
    return out;
}

bool openedFromAnotherPlace(const fs::path& projectFile, const std::optional<std::string>& recorded) {
    if (projectFile.empty()) {
        return false;
    }
    if (!recorded || recorded->empty()) {
        return true;
    }
    const fs::path file = absoluteNormal(projectFile);
    const fs::path saved = absoluteNormal(core::pathFromUtf8(*recorded));
    if (sameName(saved, file)) {
        return false;
    }
    std::error_code error;
    return !(fs::equivalent(saved, file, error) && !error);
}

bool openedFromAnotherPlace(const fs::path& projectFile) {
    return openedFromAnotherPlace(projectFile, projectFile.empty() ? std::nullopt : core::recordedSavedPath(projectFile));
}

std::vector<std::string> replaceOutsidePath(core::Project& project, std::string_view path, const std::string& replacement,
                                            const Generators& generators, const fs::path& projectFile) {
    std::vector<std::string> changed;
    const std::string base = projectFile.empty() ? std::string() : core::pathToUtf8(projectFolder(projectFile));
    const std::string wanted = normalText(resolved(std::string(path), base));
    walk(project, generators, [&](const Place& place, std::string& value) {
        if (!value.empty() && normalText(resolved(value, base)) == wanted) {
            value = replacement;
            if (changed.empty() || changed.back() != place.key) {
                changed.push_back(place.key);
            }
        }
    });
    return changed;
}

std::string outsidePathWarning(const OutsidePath& path, const fs::path& projectFile) {
    std::string labels;
    for (const OutsideUse& use : path.uses) {
        labels += (labels.empty() ? "" : "; ") + use.label;
    }
    return "warning: " + path.absolute + " is outside the project directory " + core::pathToUtf8(projectFolder(projectFile)) +
           " and the plan's steps can read it: " + labels +
           " (keep it if you trust the project, or choose another location in the planner)";
}

}  // namespace mdbridge::workflow
