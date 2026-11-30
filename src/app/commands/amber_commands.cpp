// MDBridge's `amber` commands: `amber cp-lib` and `amber tip4p2005` (amber_commands.hpp).
#include "amber_commands.hpp"

#include <memory>
#include <ostream>
#include <string>

#include <CLI/CLI.hpp>

#include "mdbridge/io/amber_helpers.hpp"

namespace mdbridge::app::detail {

struct AmberCommands::Arguments {
    CLI::App* amber = nullptr;
    CLI::App* cpLib = nullptr;
    CLI::App* tip4p2005 = nullptr;
    std::string amberhome;
    std::string cpOutput;
    std::string source;
    std::string tipOutput;
};

AmberCommands::AmberCommands(CLI::App& app) : m_args(std::make_unique<Arguments>()) {
    Arguments& a = *m_args;
    a.amber = app.add_subcommand("amber", "Amber force-field files for tleap made from AmberTools' own: the CP "
                                          "phosphate library and the TIP4P/2005 water box");
    a.amber->require_subcommand(0, 1);

    a.cpLib = a.amber->add_subcommand(
        "cp-lib", "write RNA_CP.lib, frcmod.cp and lj_1264_pol_cp.dat: AmberTools' RNA.lib and parm10.dat with the "
                  "CP phosphate oxygen types OP / OR (Steinbrecher, Latzer & Case 2012)");
    a.cpLib->add_option("amberhome", a.amberhome, "AmberTools' directory (reads dat/leap/lib/RNA.lib, "
                                                  "dat/leap/parm/parm10.dat and lj_1264_pol.dat)")
        ->required();
    a.cpLib->add_option("output_dir", a.cpOutput, "directory for the files (made if missing)")->required();

    a.tip4p2005 = a.amber->add_subcommand(
        "tip4p2005", "write tip4p2005box.off and frcmod.tip4p2005: the TIP4P/2005 water (Abascal & Vega 2005) from "
                     "AmberTools' TIP4P-Ew box");
    a.tip4p2005->add_option("source", a.source, "AmberTools' directory (reads dat/leap/lib/tip4pewbox.off), or "
                                                "the tip4pewbox.off file")
        ->required();
    a.tip4p2005->add_option("output_dir", a.tipOutput, "directory for the files (made if missing)")->required();
}

AmberCommands::~AmberCommands() = default;

bool AmberCommands::parsed() const { return m_args->amber->parsed(); }

int AmberCommands::run(Console& console) {
    const Arguments& a = *m_args;
    if (a.amber->get_subcommands().empty()) {
        console.out << a.amber->help();
        return 2;
    }
    const io::amber::HelperRun result =
        a.cpLib->parsed() ? io::amber::cp::run(a.amberhome, a.cpOutput) : io::amber::tip4p2005::run(a.source, a.tipOutput);
    console.out.flush();
    console.err << result.messages;
    console.err.flush();
    return result.status;
}

}  // namespace mdbridge::app::detail
