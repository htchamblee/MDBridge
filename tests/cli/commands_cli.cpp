// `mdbridge_commands_cli`: the MDATK commands of the command line (app::runCoreCommandLine, every
// command of commands.cpp: demo, init, info, list, clean, analyze, export-pdb, render, charts,
// preview, citations, density, pdb, build, dict, workflow) without the Qt front end, for
// tests/parity/cli_parity.py on builds without Qt (MDBRIDGE_BUILD_APP=OFF); the commands that draw or
// fetch report what the program lacks. The `mdbridge` program offers the same commands.
// `--version` alone prints what the `mdbridge` program prints (the scripts' check, WG-30).
#include <cstring>
#include <iostream>

#include "commands.hpp"
#include "mdbridge/version.hpp"

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "--version") == 0) {
        std::cout << "mdbridge " << mdbridge::kVersion << " (reads MDATK " << mdbridge::kMdatkReference
                  << " project files)\n";
        return 0;
    }
    mdbridge::app::Console console = mdbridge::app::standardConsole();
    return mdbridge::app::runCoreCommandLine(argc, argv, console);
}
