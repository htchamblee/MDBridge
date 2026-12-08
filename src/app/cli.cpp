#include "cli.hpp"

#include <algorithm>
#include <exception>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <CLI/CLI.hpp>

#ifdef _WIN32
#include <windows.h>
#endif

#include "commands.hpp"
#include "fonts_command.hpp"
#include "gui/gui.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/render/vulkan_probe.hpp"
#include "mdbridge/version.hpp"
#include "loaded_libraries.hpp"
#include "project_summary.hpp"
#include "pubchem_qt.hpp"
#include "render_backend_qt.hpp"
#include "rnado/rnado_app.hpp"
#include "video/encoder.hpp"
#include "video/probe.hpp"

namespace mdbridge::app {

namespace {

const char* kDescription = "MDBridge: analysis and visualisation of MD trajectories of RNA systems (successor of MDATK)";

std::string versionText(const char* program) {
    return std::string(program) + " " + kVersion + " (reads MDATK " + kMdatkReference + " project files)";
}

const char* kRendererHelp = "3D view of the analysis window: auto (Vulkan 1.3 when available), vulkan or software";

// `mdbridge gui [PROJECT]` and mdbridge-gui.exe: RNAdo, the main window (milestone 9 wave R, owner
// decision D5 (a)); `--analysis`: the analysis window alone, with its checks (--preview-screenshot,
// --screenshot-frames, --script and --script-output need it; --screenshot is the 3D view's with it and
// RNAdo's window's without it).
struct GuiArguments {
    GuiOptions options;
    std::string tool;
    std::string renderer = "auto";
    bool analysis = false;
};

void addGuiOptions(CLI::App& command, GuiArguments& args) {
    command.add_option("project", args.options.project,
                       "project file to open (.mdatk.toml, or a run's MDATK_params_log.toml)");
    CLI::Option* analysis =
        command.add_flag("--analysis", args.analysis, "the analysis window alone, without RNAdo (the main window)");
    command.add_option("--open", args.tool, "open a tool next to the plan: wizard, pdb (the PDB clean-up) or builder")
        ->check(CLI::IsMember({"wizard", "pdb", "builder"}))
        ->excludes(analysis);
    command.add_option("--renderer", args.renderer, kRendererHelp)
        ->check(CLI::IsMember({"auto", "vulkan", "software"}))
        ->capture_default_str();
    command.add_option("--screenshot", args.options.screenshot,
                       "check: save the window to this PNG once it is shown (with --analysis: the 3D view, once the "
                       "project's structure and preview are loaded and a few frames drawn), print a JSON report and "
                       "quit");
    command.add_option("--preview-screenshot", args.options.previewScreenshot,
                       "check: with --analysis and --screenshot, also save the figure preview to this PNG")
        ->needs(analysis);
    command.add_option("--screenshot-frames", args.options.screenshotFrames,
                       "frames to render before --screenshot (with --analysis)")
        ->check(CLI::PositiveNumber)
        ->capture_default_str()
        ->needs(analysis);
    command.add_option("--quit-after", args.options.quitAfter, "check: quit after this many seconds")
        ->check(CLI::NonNegativeNumber);
    CLI::Option* script =
        command.add_option("--script", args.options.script,
                           "check: with --analysis, run this action script (JSON) in the window, print a report and quit")
            ->needs(analysis);
    command.add_option("--script-output", args.options.scriptOutput,
                       "check: with --script, the directory for its screenshots (default: the script's directory)")
        ->needs(script);
    script->excludes("--screenshot");
}

// `mdbridge rnado [PROJECT] [--open TOOL]` and rnado-gui.exe (milestone 7 W3-A): since wave R aliases
// of `mdbridge gui` (RNAdo's name and icon)
void addRnadoOptions(CLI::App& command, RnadoOptions& options, std::string& renderer) {
    command.add_option("project", options.project, "project file to open (.mdatk.toml, or a run's MDATK_params_log.toml)");
    command.add_option("--open", options.tool, "open a tool next to the plan: wizard, pdb (the PDB clean-up) or builder")
        ->check(CLI::IsMember({"wizard", "pdb", "builder"}));
    command.add_option("--renderer", renderer, kRendererHelp)
        ->check(CLI::IsMember({"auto", "vulkan", "software"}))
        ->capture_default_str();
    command.add_option("--screenshot", options.screenshot,
                       "check: save the window to this PNG once it is shown, print a JSON report and quit");
    command.add_option("--quit-after", options.quitAfter, "check: quit after this many seconds")->check(CLI::NonNegativeNumber);
}

int startRnado(RnadoOptions& options, const std::string& renderer, int& argc, char** argv) {
    options.renderer = *render::rendererFromName(renderer);
    return runRnado(options, argc, argv);
}

// `mdbridge rnado ACTION ...` is `mdbridge workflow ACTION ...` (MDATK 0.0.11's `rnado ACTION`): the
// same code, the same output
bool isWorkflowAction(std::string_view word) {
    for (std::string_view action : {"tools", "check", "write", "run", "generate", "template", "restraints"}) {
        if (word == action) return true;
    }
    return false;
}

int startGui(GuiArguments& args, int& argc, char** argv) {
    args.options.renderer = *render::rendererFromName(args.renderer);
    if (args.analysis) return runGui(args.options, argc, argv);  // Qt reads its own options (-platform ...) from argv
    RnadoOptions rnado;
    rnado.project = args.options.project;
    rnado.tool = args.tool;
    rnado.renderer = args.options.renderer;
    rnado.asMdbridge = true;
    rnado.screenshot = args.options.screenshot;
    rnado.quitAfter = args.options.quitAfter;
    return runRnado(rnado, argc, argv);
}

int projectShow(const std::string& file, bool json) {
    try {
        const OpenedProject project = openProject(core::pathFromUtf8(file));
        if (json) {
            std::cout << core::toJson(projectData(project)) << '\n';
            return 0;
        }
        const std::vector<SummaryRow> rows = summarize(project);
        std::size_t width = 0;
        for (const SummaryRow& row : rows) {
            width = std::max(width, row.label.size());
        }
        for (const SummaryRow& row : rows) {
            std::cout << row.label << std::string(width + 2 - row.label.size(), ' ') << row.value << '\n';
        }
        return 0;
    } catch (const core::ProjectError& error) {
        std::cerr << "mdbridge: " << error.what() << '\n';
        return 1;
    }
}

int graphics(bool json) {
    const render::VulkanReport report = render::probeVulkan();
    const std::string required = std::to_string(render::kVulkanMajor) + "." + std::to_string(render::kVulkanMinor);
    if (json) {
        core::Array devices;
        for (const render::VulkanDevice& d : report.devices) {
            devices.push_back(core::Table{{"name", d.name},
                                          {"type", d.type},
                                          {"api_version", render::vulkanVersionText(d.apiVersion)},
                                          {"meets_minimum", d.meetsMinimum()}});
        }
        core::Table data{
            {"required", required},
            {"loader_found", report.loaderFound},
            {"loader_version", report.loaderFound ? core::Value(render::vulkanVersionText(report.loaderVersion)) : core::Value()},
            {"devices", devices},
            {"renderer", report.usable() ? "vulkan" : "software"},
            {"device", report.usable() ? core::Value(report.devices[static_cast<std::size_t>(report.chosen)].name) : core::Value()},
            {"problem", report.problem},
        };
#if defined(__linux__)
        core::Array libraries;  // which copies the AppImage uses (packaging/smoke_test.py)
        for (const std::string& lib : loadedLibraries()) libraries.push_back(lib);
        data.emplace_back("libraries", std::move(libraries));
#endif
        std::cout << core::toJson(core::Value(std::move(data))) << '\n';
        return 0;
    }
    std::cout << "Vulkan loader  "
              << (report.loaderFound ? "found, Vulkan " + render::vulkanVersionText(report.loaderVersion) : "not found")
              << '\n';
    for (std::size_t i = 0; i < report.devices.size(); ++i) {
        const render::VulkanDevice& d = report.devices[i];
        std::cout << (i ? "               " : "Devices        ") << d.name << " (" << d.type << ", Vulkan "
                  << render::vulkanVersionText(d.apiVersion) << ")"
                  << (static_cast<int>(i) == report.chosen ? "  <- 3D view" : d.meetsMinimum() ? "" : "  needs Vulkan " + required)
                  << '\n';
    }
    if (report.usable()) {
        std::cout << "3D view        Vulkan " << required << " on "
                  << report.devices[static_cast<std::size_t>(report.chosen)].name
                  << " (where the display supports Vulkan; otherwise the software view)\n";
    } else {
        std::cout << "3D view        software view: " << report.problem << '\n';
    }
    return 0;
}

// `probe-video FILE`: what a written video holds, read back with the bundled FFmpeg libraries
// (demuxing only), as JSON; the smoke test checks the videos of `render` with it on machines
// without ffprobe
int probeVideoCommand(const std::string& file) {
    try {
        const render::video::VideoProbe p = render::video::probeVideo(core::pathFromUtf8(file));
        const core::Value data = core::Table{
            {"format", p.format},
            {"video_streams", p.videoStreams},
            {"audio_streams", p.audioStreams},
            {"other_streams", p.otherStreams},
            {"codec", p.codec},
            {"pix_fmt", p.pixelFormat},
            {"width", p.width},
            {"height", p.height},
            {"r_frame_rate", std::to_string(p.frameRateNum) + "/" + std::to_string(p.frameRateDen)},
            {"time_base", std::to_string(p.timeBaseNum) + "/" + std::to_string(p.timeBaseDen)},
            {"duration", p.durationSeconds},
            {"nb_frames", p.nbFrames},
            {"packets", p.packets},
            {"keyframes", p.keyframes},
            {"color_space", p.colorSpace},
            {"color_range", p.colorRange},
            {"faststart", p.moovBeforeMdat},
        };
        std::cout << core::toJson(data) << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "mdbridge: " << error.what() << '\n';
        return 1;
    }
}

}  // namespace

int cliMain(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    CLI::App app(kDescription, "mdbridge");
    char** utf8 = app.ensure_utf8(argv);
    static char workflowWord[] = "workflow";
    if (argc >= 3 && std::string_view(utf8[1]) == "rnado" && isWorkflowAction(utf8[2])) {
        utf8[1] = workflowWord;
    }
    app.set_version_flag("--version", versionText("mdbridge"));
    app.require_subcommand(0, 1);
    app.footer("Without a command the AppImage starts the interface (RNAdo). Licence: all rights reserved (see LICENSE).");

    GuiArguments guiArgs;
    CLI::App* gui = app.add_subcommand(
        "gui", "start the interface: RNAdo, the main window (planner, analysis window, tools); --analysis: the "
               "analysis window alone");
    addGuiOptions(*gui, guiArgs);

    RnadoOptions rnadoOptions;
    std::string rnadoRenderer = "auto";
    CLI::App* rnadoCommand = app.add_subcommand(
        "rnado", "start RNAdo, as `gui` does (`rnado ACTION ...` is `workflow ACTION ...`: tools, check, write, run, "
                 "generate, template, restraints)");
    addRnadoOptions(*rnadoCommand, rnadoOptions, rnadoRenderer);

    CLI::App* project = app.add_subcommand("project", "project files (.mdatk.toml)");
    project->require_subcommand(1);
    CLI::App* show = project->add_subcommand("show", "summarise a project file (--json: everything read from it)");
    std::string file;
    bool showJson = false;
    show->add_option("file", file, "project file, or a run's MDATK_params_log.toml")->required();
    show->add_flag("--json", showJson, "print the header, settings and step log as JSON");

    CLI::App* graphicsCommand =
        app.add_subcommand("graphics", "the 3D view's renderer: Vulkan " + std::to_string(render::kVulkanMajor) + "." +
                                           std::to_string(render::kVulkanMinor) + " devices or the software view");
    bool graphicsJson = false;
    graphicsCommand->add_flag("--json", graphicsJson, "print the report as JSON");

    CLI::App* fontsCmd = app.add_subcommand(
        "fonts", "the bundled fonts (IBM Plex): metrics and a text image drawn without a display (check)");
    bool fontsJson = false;
    std::string fontsRender;
    fontsCmd->add_flag("--json", fontsJson, "print the report as JSON");
    fontsCmd->add_option("--render", fontsRender, "write the text image to this PNG file");

    CLI::App* probeVideoCmd =
        app.add_subcommand("probe-video", "what a video file holds (streams, size, frames, codec), as JSON (check)");
    std::string probeFile;
    probeVideoCmd->add_option("file", probeFile, "video file (.mp4)")->required();

    const RenderBackend renderBackend = qtRenderBackend(argv[0]);
    // dict pubchem and the restraint dictionaries of workflow write (D7, LUA-18)
    const NetworkBackend networkBackend = qtNetworkBackend();
    // demo, init, info, list, clean, analyze, export-pdb, render, charts, preview, citations,
    // density info / fit / simulate, pdb, build, dict, workflow
    CoreCommands mdatkCommands(app, &renderBackend, &networkBackend);
    mdatkCommands.setArguments(std::vector<std::string>(utf8 + std::min(argc, 1), utf8 + argc));

    try {
        app.parse(argc, utf8);
    } catch (const CLI::ParseError& error) {
        const int code = app.exit(error);
        return code == 0 ? 0 : 2;  // usage errors exit with 2, as MDATK's (argparse)
    }
    if (gui->parsed()) {
        return startGui(guiArgs, argc, argv);
    }
    if (rnadoCommand->parsed()) {
        return startRnado(rnadoOptions, rnadoRenderer, argc, argv);
    }
    if (show->parsed()) {
        return projectShow(file, showJson);
    }
    if (graphicsCommand->parsed()) {
        return graphics(graphicsJson);
    }
    if (fontsCmd->parsed()) {
        return fontsCommand(argv[0], fontsJson, fontsRender);
    }
    if (probeVideoCmd->parsed()) {
        return probeVideoCommand(probeFile);
    }
    Console console = standardConsole();
    if (const std::optional<int> code = mdatkCommands.run(console)) {
        return *code;
    }
    std::cout << app.help();
    return 0;
}

int guiEntryMain(int argc, char** argv) {
    CLI::App app(kDescription, "mdbridge-gui");
    char** utf8 = app.ensure_utf8(argv);
    app.set_version_flag("--version", versionText("mdbridge-gui"));
    GuiArguments guiArgs;
    addGuiOptions(app, guiArgs);
    try {
        app.parse(argc, utf8);
    } catch (const CLI::ParseError& error) {
        return app.exit(error);
    }
    return startGui(guiArgs, argc, argv);
}

int rnadoEntryMain(int argc, char** argv) {
    CLI::App app("RNAdo, MDBridge's workflow planner and main window", "rnado-gui");
    char** utf8 = app.ensure_utf8(argv);
    app.set_version_flag("--version", versionText("rnado-gui"));
    RnadoOptions options;
    std::string renderer = "auto";
    addRnadoOptions(app, options, renderer);
    try {
        app.parse(argc, utf8);
    } catch (const CLI::ParseError& error) {
        return app.exit(error);
    }
    return startRnado(options, renderer, argc, argv);
}

}  // namespace mdbridge::app
