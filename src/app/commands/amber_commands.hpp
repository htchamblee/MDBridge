#pragma once
// MDBridge's `amber` commands (milestone 8 W0-D, docs/specs/m8-plan.md section 2 and D7): the Amber
// preparation helpers of MDATK's amber-build as subcommands, on the Amber file layer of io
// (mdbridge/io/amber_helpers.hpp):
//   amber cp-lib AMBERHOME OUTPUT_DIR                   MDATK's cp-lib.py (cp_retype): RNA_CP.lib, frcmod.cp
//                                                       and lj_1264_pol_cp.dat
//   amber tip4p2005 AMBERHOME|tip4pewbox.off OUTPUT_DIR  MDATK's tip4p2005.py: tip4p2005box.off and
//                                                       frcmod.tip4p2005
// Each prints the helper's line on standard error ("<OUTPUT_DIR>: ... written", "ERROR: <message>") and
// exits as it does (0, 1); the files are the helper's byte for byte (docs/DIFFERENCES.md AM-04, AM-05).
// Internal to mdbridge::commands.

#include <memory>

#include "commands.hpp"

namespace CLI {
class App;
}

namespace mdbridge::app::detail {

class AmberCommands {
public:
    // Adds `amber` and its actions to `app`.
    explicit AmberCommands(CLI::App& app);
    ~AmberCommands();
    AmberCommands(const AmberCommands&) = delete;
    AmberCommands& operator=(const AmberCommands&) = delete;

    // `amber` (or one of its actions) was given.
    bool parsed() const;
    // Runs the action given: its exit status (0, 1; `amber` without an action prints its help and gives 2).
    int run(Console& console);

    struct Arguments;

private:
    std::unique_ptr<Arguments> m_args;
};

}  // namespace mdbridge::app::detail
