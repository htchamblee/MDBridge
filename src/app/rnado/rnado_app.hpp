#pragma once
// RNAdo, MDBridge's main window (milestone 9 wave R, owner decision D5 (a); before: a program of its own,
// milestone 7 W3-A): `mdbridge gui [PROJECT]` (and the AppImage without a command, a project file given to
// it, links named `mdbridge-gui*`, the desktop entry, mdbridge-gui.exe on Windows) and its aliases
// `mdbridge rnado [PROJECT] [--open wizard|pdb|builder]` (the command line; since milestone 9 D15 no
// launcher of its own). `mdbridge rnado ACTION ...` is `mdbridge workflow ACTION ...` (cli.cpp);
// `mdbridge gui --analysis [PROJECT]` is the analysis window alone (gui/gui.hpp). The program has
// MDBridge's name, icon and desktop file however it was started (DIFFERENCES MW-01, MW-02).

#include <string>
#include <string_view>

#include "mdbridge/render/view.hpp"

namespace mdbridge::app {

// What `--open` opens next to the planner (0.1.2 rnado TOOLS).
inline constexpr std::string_view kRnadoTools[] = {"wizard", "pdb", "builder"};

struct RnadoOptions {
    std::string project;  // project file to open (UTF-8), "" for an empty plan
    std::string tool;     // --open: "wizard", "pdb" or "builder" ("" for none)
    // The 3D renderer of the analysis window opened from RNAdo (`--renderer`).
    render::Renderer renderer = render::Renderer::Auto;
    // Checks (smoke tests, support): save the window to this PNG once it is shown, print a JSON
    // report and quit; quit after this many seconds.
    std::string screenshot;
    double quitAfter = 0;
};

// Runs RNAdo's window; `argc` / `argv` go to QApplication (Qt's own options).
int runRnado(const RnadoOptions& options, int& argc, char** argv);

}  // namespace mdbridge::app
