#pragma once
// The RNAdo program (milestone 7 W3-A): `mdbridge rnado [PROJECT] [--open wizard|pdb|builder]`, the
// AppImage's `rnado` action and links named `rnado*` (packaging/linux/AppRun), and rnado-gui.exe on
// Windows. `mdbridge rnado ACTION ...` is `mdbridge workflow ACTION ...` (cli.cpp).

#include <string>

namespace mdbridge::app {

struct RnadoOptions {
    std::string project;  // project file to open (UTF-8), "" for an empty plan
    std::string tool;     // --open: "wizard", "pdb" or "builder" ("" for none)
    // Checks (smoke tests, support): save the window to this PNG once it is shown, print a JSON
    // report and quit; quit after this many seconds.
    std::string screenshot;
    double quitAfter = 0;
};

// Runs RNAdo's window; `argc` / `argv` go to QApplication (Qt's own options).
int runRnado(const RnadoOptions& options, int& argc, char** argv);

}  // namespace mdbridge::app
