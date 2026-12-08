#include "rnado/rnado_host.hpp"

#include <utility>

#include "rnado/log_panel.hpp"
#include "rnado/rnado_window.hpp"

namespace mdbridge::app::rnado {

QWidget* RnadoHost::window() { return &m_window; }

core::ProjectDocument& RnadoHost::document() { return m_window.document(); }

std::filesystem::path RnadoHost::projectPath() const { return m_window.projectFile(); }

void RnadoHost::appendLog(const QString& text) { m_window.appendLog(text); }

void RnadoHost::error(const QString& text, const QString& detail) { m_window.showError(text, detail); }

void RnadoHost::info(const QString& text, const QString& detail) { m_window.showInfo(text, detail); }

bool RnadoHost::saveProject(bool saveAs) { return m_window.saveProject(saveAs); }

Prompter& RnadoHost::prompter() { return m_window.prompter(); }

jobs::JobRunner& RnadoHost::jobs() { return m_window.jobRunner(); }

void RnadoHost::withoutEdit(const std::function<void()>& change) { m_window.withoutEdit(change); }

bool RnadoHost::runScripts(const tools::ScriptRunRequest& request, QWidget* parent,
                           std::function<void(const workflow::ScriptJob&, workflow::JobState)> onState,
                           std::function<void(tools::RunOutcome)> onFinished) {
    return m_window.runScripts(request, parent, std::move(onState), std::move(onFinished));
}

bool RnadoHost::scriptsRunning() const { return m_window.scriptsRunning(); }

void RnadoHost::stopScripts() { m_window.stopScripts(); }

void RnadoHost::useForAnalysis(const std::string& topology, const std::vector<std::string>& trajectories, bool clean) {
    m_window.useForAnalysis(topology, trajectories, clean);
}

void RnadoHost::openWizard(const std::string& nodeId) { m_window.openWizard(nodeId); }

const workflow::Generators& RnadoHost::stepTypes() { return m_window.stepTypes(); }

// ---- the analysis window's shell (milestone 9 wave R) ----

core::ProjectDocument& RnadoAnalysisShell::document() { return m_window.document(); }

QWidget* RnadoAnalysisShell::shellWindow() { return &m_window; }

Prompter& RnadoAnalysisShell::prompter() { return m_window.prompter(); }

std::function<void(const QString&)> RnadoAnalysisShell::logSink() { return m_window.logPanel()->sink(); }

void RnadoAnalysisShell::showLog() {
    m_window.showLog();
    m_window.raise();
    m_window.activateWindow();
}

bool RnadoAnalysisShell::saveProject(bool saveAs) { return m_window.saveProject(saveAs); }

void RnadoAnalysisShell::newProject() { m_window.newProject(); }

void RnadoAnalysisShell::closeProject() { m_window.closeProject(); }

void RnadoAnalysisShell::chooseAndOpen() { m_window.chooseAndOpen(); }

bool RnadoAnalysisShell::openPath(const std::filesystem::path& path) { return m_window.openPath(path); }

void RnadoAnalysisShell::checkDisk() { m_window.checkDisk(); }

void RnadoAnalysisShell::showProjectLog() {
    m_window.showProjectLog();
    m_window.raise();
}

void RnadoAnalysisShell::showAbout() { m_window.showAbout(); }

void RnadoAnalysisShell::showCitations() { m_window.showCitations(); }

void RnadoAnalysisShell::exportCitations() { m_window.exportCitations(); }

}  // namespace mdbridge::app::rnado
