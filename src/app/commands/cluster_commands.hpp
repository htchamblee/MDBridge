#pragma once
// MDATK 0.1.0's `cluster` commands (milestone 9 C1; mdatk/cli.py cmd_cluster_list, cmd_cluster_learn of MDATK
// 0.1.4.1) on the cluster profiles of mdbridge/workflow/clusters.hpp:
//   cluster list [-v]              the profiles: GPU, queues, cushion, run speeds (-v: every run speed)
//   cluster learn PROFILE PATH...  adds the speeds of the finished GPU runs in PATH (.out / .log files, or
//                                  folders searched for them) to the profile and saves the profiles
// Output and exit status as MDATK's, with docs/DIFFERENCES.md CL-06 (a profiles file that cannot be read is
// an error, not "no profiles") and CL-07 (every engine named in the speed lines; the help names NAMD's logs).
// Internal to mdbridge::commands.

#include <memory>

#include "commands.hpp"

namespace CLI {
class App;
}

namespace mdbridge::app::detail {

class ClusterCommands {
public:
    // Adds `cluster` and its actions to `app`.
    explicit ClusterCommands(CLI::App& app);
    ~ClusterCommands();
    ClusterCommands(const ClusterCommands&) = delete;
    ClusterCommands& operator=(const ClusterCommands&) = delete;

    // `cluster` (or one of its actions) was given.
    bool parsed() const;
    // Runs the action given: its exit status (0; errors throw core::ValueError, printed by the caller as
    // "error: <message>"; `cluster` without an action prints its help and gives 2).
    int run(Console& console);

    struct Arguments;

private:
    std::unique_ptr<Arguments> m_args;
};

}  // namespace mdbridge::app::detail
