#pragma once
// The workflow tools' windows of a host (milestone 6 W3-B, D1; milestone 7 W3-A): the PDB clean-up
// and the structure builder, one window of each (shown again when it is open, as MDATK's
// open_pdb_tools / open_builder), each knowing its host only through tools::Host (MDATK 0.1.2's
// gui/host.py). Owner decision 4 of wave 3: they are in RNAdo only (rnado/rnado_window.hpp hosts
// them with rnado/rnado_host.hpp); the analysis window no longer opens them.

#include <memory>

#include <QPointer>

#include "gui/tools/host.hpp"

namespace mdbridge::app::tools {

class BuilderWindow;
class PdbToolsWindow;

class ToolWindows {
public:
    // The windows are children of host->window(); they are closed (deleted) with this object,
    // before the host.
    explicit ToolWindows(std::unique_ptr<Host> host);
    ~ToolWindows();
    ToolWindows(const ToolWindows&) = delete;
    ToolWindows& operator=(const ToolWindows&) = delete;

    Host& host() const { return *m_host; }

    // Opens the window (a new one, or the open one shown and raised) and returns it.
    PdbToolsWindow* openPdbTools();
    BuilderWindow* openBuilder();
    // Closes the open windows (a running build is cancelled and waited for); the host stays.
    void closeAll();
    // The open windows (null once closed).
    PdbToolsWindow* pdbTools() const;
    BuilderWindow* builder() const;

private:
    std::unique_ptr<Host> m_host;
    QPointer<PdbToolsWindow> m_pdbTools;
    QPointer<BuilderWindow> m_builder;
};

}  // namespace mdbridge::app::tools
