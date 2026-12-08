#pragma once
// RNAdo as the tools' host (milestone 7 W3-A; MDATK 0.1.2 gui/host.py, implemented by rnado.py's
// window): the planner (W3-B), the script wizard (W3-C), the PDB clean-up and the structure builder
// use RNAdo only through tools::Host; this forwards to the window. RnadoAnalysisShell is RNAdo as the
// shell of the analysis window (milestone 9 wave R, gui/analysis_shell.hpp), forwarding the same way.

#include "gui/analysis_shell.hpp"
#include "gui/tools/host.hpp"

namespace mdbridge::app::rnado {

class RnadoWindow;

class RnadoHost : public tools::Host {
public:
    explicit RnadoHost(RnadoWindow& window) : m_window(window) {}

    QWidget* window() override;
    core::ProjectDocument& document() override;
    std::filesystem::path projectPath() const override;
    void appendLog(const QString& text) override;
    void error(const QString& text, const QString& detail = QString()) override;
    void info(const QString& text, const QString& detail = QString()) override;
    bool saveProject(bool saveAs = false) override;
    Prompter& prompter() override;
    jobs::JobRunner& jobs() override;
    void withoutEdit(const std::function<void()>& change) override;
    bool runScripts(const tools::ScriptRunRequest& request, QWidget* parent,
                    std::function<void(const workflow::ScriptJob& job, workflow::JobState state)> onState = {},
                    std::function<void(tools::RunOutcome outcome)> onFinished = {}) override;
    bool scriptsRunning() const override;
    void stopScripts() override;
    void useForAnalysis(const std::string& topology, const std::vector<std::string>& trajectories,
                        bool clean = true) override;
    void openWizard(const std::string& nodeId = {}) override;
    const workflow::Generators& stepTypes() override;

private:
    RnadoWindow& m_window;
};

class RnadoAnalysisShell : public AnalysisShell {
public:
    explicit RnadoAnalysisShell(RnadoWindow& window) : m_window(window) {}

    core::ProjectDocument& document() override;
    QWidget* shellWindow() override;
    Prompter& prompter() override;
    std::function<void(const QString&)> logSink() override;
    void showLog() override;
    bool saveProject(bool saveAs) override;
    void newProject() override;
    void closeProject() override;
    void chooseAndOpen() override;
    bool openPath(const std::filesystem::path& path) override;
    void checkDisk() override;
    void showProjectLog() override;
    void showAbout() override;
    void showCitations() override;
    void exportCitations() override;

private:
    RnadoWindow& m_window;
};

}  // namespace mdbridge::app::rnado
