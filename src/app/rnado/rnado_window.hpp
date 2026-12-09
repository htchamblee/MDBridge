#pragma once
// RNAdo, MDBridge's workflow planner and, since milestone 9 wave R, its main window (owner decision D5
// (a) of milestone 9; docs/DIFFERENCES.md MW-01; before: a program of its own, milestone 7 W3-A, owner
// decision D7 and the wave-3 decisions; MDATK 0.0.11 gui/rnado.py with its release-review fixes, 0.1.2
// where it fixed them). `mdbridge gui`, the desktop entry, the AppImage and mdbridge-gui.exe open it;
// `mdbridge rnado` is an alias on the command line (milestone 9 D15 removed its launchers).
//
//   header      Open (+ drop-down: recent projects, Browse…), Save, Analysis, Script wizard, PDB
//               clean-up, Structure builder, the menu (New project, Open project…, Save, Save as…,
//               Close project, Analysis…, the three tools, User step types…, Continue…, Settings…, Cluster
//               profiles…, Show the output log, Project log…, Citations…, Export citations (BibTeX)…, About
//               RNAdo)
//   change bars another program saved a different plan: Reload it / Keep mine; other analysis
//               settings while the analysis window has unsaved ones: Reload them / Keep mine
//   central     the planner above the output log panel (rnado/log_panel.hpp; folded with Ctrl+L)
//   status bar  the planner's status line, the progress bar, Cancel (the host's jobs::JobRunner)
// Shortcuts: Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S, Ctrl+Shift+A (analysis), Ctrl+Shift+W (script
// wizard), Ctrl+L (log), Ctrl+, (settings).
//
// The Settings window (milestone 9 C1, D16: gui/settings/settings_window.hpp) is RNAdo's: *Settings…* opens it,
// *Cluster profiles…* (MDATK 0.1.0's menu item) on its Clusters page; closing RNAdo saves it first, and a page
// that cannot be saved as it is keeps RNAdo open (MDATK 0.1.4.1's test_closing_rnado_saves_the_cluster_profiles).
//
// The analysis window is a module (wave R): *Analysis…*, *Analyse…* on a step's trajectory (the host's
// useForAnalysis) and a project file that holds analysis settings only open it, in this process on
// this window's document (gui/analysis_shell.hpp; rnado_host.hpp implements the shell). The project is
// then one document edited by both windows: its unsaved changes are the plan's (planChanged()) and the
// analysis settings' (settingsChanged()); Save writes only [workflow] while the analysis settings have
// no unsaved change (core::editProjectWorkflow, so MDATK's analysis window, or a second MDBridge, on
// the same file keeps its settings), else the whole project, asking first when another program saved
// other analysis settings meanwhile (rnado/co_editing.hpp: the file-watching path stays for them).
// Recovery copies of unsaved changes (D6) are written and offered here.
//
// The window is the tools' host (tools::Host, rnado/rnado_host.hpp): the planner, the script wizard
// (W3-C, setWizardOpener()), the PDB clean-up and the structure builder (owner decision 4: they are
// in RNAdo only) know it only through that interface. Questions and messages go through
// prompter(), file dialogs through forms::runFileDialog, so tests answer them.

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QMainWindow>
#include <QPointer>
#include <QString>

#include "gui/tools/host.hpp"
#include "mdbridge/render/view.hpp"
#include "mdbridge/core/project_document.hpp"
#include "mdbridge/core/value.hpp"
#include "rnado/co_editing.hpp"

class QAction;
class QFileSystemWatcher;
class QFrame;
class QLabel;
class QMenu;
class QProgressBar;
class QSplitter;
class QTimer;
class QToolButton;

namespace mdbridge::workflow::lua {
class ProjectSteps;
}

namespace mdbridge::app {

class AnalysisShell;
class MainWindow;
class Prompter;

namespace settings {
class SettingsWindow;
}

namespace jobs {
class JobRunner;
}

namespace tools {
class ToolWindows;
}

namespace wizard {
class WizardWindows;
}

namespace rnado {

class OutputLogPanel;

inline constexpr const char* kTitle = "RNAdo";
inline constexpr const char* kTagline = "MDBridge's workflow planner";

class RnadoWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit RnadoWindow(QWidget* parent = nullptr);
    ~RnadoWindow() override;

    // ---- start-up (`mdbridge rnado [PROJECT] [--open TOOL]`) ----

    // Opens the project named on the command line; when it does not load, says so on stderr
    // (`warning: could not load <path>: <reason>`) and in the log, with an empty unsaved plan. A file
    // that holds analysis settings only (holdsAnalysisOnly) opens the analysis window as well.
    bool startWith(const std::filesystem::path& path);
    // Offers the recovery copies of a session that ended without saving (D6), newest first.
    void offerRecoveries();
    // Writes the recovery copy of the unsaved changes now (the timer's work, every 2 minutes), and the
    // copy written ("" when none).
    void writeRecoveryNow();
    const std::filesystem::path& recoveryFile() const { return m_recoveryFile; }
    // The 3D renderer of the analysis window opened from here (`--renderer`).
    void setAnalysisRenderer(render::Renderer renderer) { m_renderer = renderer; }
    // `--open NAME`: "wizard", "pdb" or "builder" (kRnadoTools); false for another name.
    bool openTool(const QString& name);

    // ---- the user's actions ----

    void newProject();                                   // Ctrl+N
    void chooseAndOpen();                                // Ctrl+O
    bool openPath(const std::filesystem::path& path);
    // Continue… (cluster mode, WG-32): `mdbridge workflow continue` on a return tarball, into the open
    // project's plan directory (else the one above the tarball); the result in the log, an error in a
    // message box. False when it failed.
    void chooseAndContinue();
    bool continueFrom(const std::filesystem::path& tarball);
    // Save (Ctrl+S): only the plan goes into the open project file; Save as (Ctrl+Shift+S) or a
    // project without a file writes a complete project file. False when nothing was saved.
    bool saveProject(bool saveAs = false);
    void closeProject();
    // *Analysis…* (Ctrl+Shift+A): the analysis window on this project, opened (or raised).
    MainWindow* openAnalysis();
    // The analysis window while it is open (null otherwise).
    MainWindow* analysisWindow() const;
    void openWizard(const std::string& nodeId = {});    // Ctrl+Shift+W
    void openPdbTools();
    void openBuilder();
    void showLog();         // the output log unfolded with its live lines
    void toggleLog();       // Ctrl+L
    void showProjectLog();  // the step log in the output log
    void showAbout();
    void showCitations();     // the project's references (the analysis window's, wave R)
    void exportCitations();   // ... as a BibTeX file
    void cancel();          // the status bar's Cancel
    // The project file changed on disk (file watcher, activation): take the analysis settings,
    // reload the plan when it has no unsaved edits, otherwise offer to (the change bar).
    void checkDisk();
    // The change bar's buttons.
    void reloadPlanFromDisk();
    void keepMyPlan();
    // The settings bar's buttons (another program saved other analysis settings while the analysis
    // settings have unsaved changes here).
    void reloadSettingsFromDisk();
    void keepMySettings();

    // ---- the host's services (rnado_host.cpp forwards to these) ----

    tools::Host& host() const;
    tools::ToolWindows& toolWindows() const { return *m_tools; }
    core::ProjectDocument& document() { return m_document; }
    // The project file whose step log records the runs ("" for an unsaved plan or a parameter log).
    std::filesystem::path projectFile() const;
    void appendLog(const QString& text);
    void showError(const QString& text, const QString& detail = QString());
    void showInfo(const QString& text, const QString& detail = QString());
    void showStatus(const QString& text, int timeoutMs = 0);
    Prompter& prompter() const { return *m_prompter; }
    void setPrompter(Prompter* prompter);  // null: the default dialogs
    jobs::JobRunner& jobRunner() const { return *m_jobs; }
    void withoutEdit(const std::function<void()>& change);
    bool runScripts(const tools::ScriptRunRequest& request, QWidget* parent,
                    std::function<void(const workflow::ScriptJob& job, workflow::JobState state)> onState,
                    std::function<void(tools::RunOutcome outcome)> onFinished);
    bool scriptsRunning() const { return m_running; }
    void stopScripts();
    // Opens the analysis window with these inputs (its applyInputs: one undo step; wave R).
    void useForAnalysis(const std::string& topology, const std::vector<std::string>& trajectories, bool clean);
    // The open project's step types (W3-D): the built-ins and the user steps of its directories, the
    // user's settings and config directory (workflow::lua::loadProjectSteps); the built-ins alone while
    // a project is being opened.
    const workflow::Generators& stepTypes() const;
    const workflow::lua::ProjectSteps* projectSteps() const { return m_steps.get(); }
    // *User step types…*: the directories and files the project's user steps come from, with their errors,
    // and *Reload* (W3-D's UserStepsDialog).
    void showUserSteps();
    // *Settings…* (Ctrl+,): the Settings window, opened (or raised) on the page `page` ("" the one it shows);
    // *Cluster profiles…* opens it on the Clusters page.
    settings::SettingsWindow* openSettings(const QString& page = QString());
    // The Settings window while it is open (null otherwise).
    settings::SettingsWindow* settingsWindow() const;

    // ---- what the coordinator wires in (W3-B, W3-C) ----

    // The planner (W3-B's widget taking host()) in the central area, above the log; replaces the
    // placeholder (the window takes ownership).
    void setPlannerWidget(QWidget* planner);
    QWidget* plannerWidget() const { return m_planner; }
    // Opens W3-C's script wizard on step `nodeId` ("" stand-alone); until set, openWizard says the
    // wizard is not part of this build.
    void setWizardOpener(std::function<void(const std::string& nodeId)> opener) { m_wizardOpener = std::move(opener); }
    // The planner's status line in the status bar (steps, connections, errors, directory).
    void setStatusLine(const QString& text);
    QLabel* statusLine() const { return m_statusLine; }

    // ---- state ----

    // The plan has edits that are not saved (0.1.2 plan_changed: compared with the plan as last
    // loaded or saved).
    bool planChanged() const;
    // The analysis settings (everything but the plan) have edits that are not saved: the analysis
    // window's, in this process (wave R).
    bool settingsChanged() const;
    bool unsaved() const { return planChanged() || settingsChanged(); }
    OutputLogPanel* logPanel() const { return m_log; }
    QAction* action(const QString& name) const;  // "action.save", "save", "wizard", ...
    QMenu* mainMenu() const { return m_menu; }
    bool changeBarShown() const;
    QString changeBarText() const;
    bool settingsBarShown() const;
    QString settingsBarText() const;
    // The stored log of the last run of `step` (the one titled `title` when there are several), as
    // *Last run* shows it ("" when none).
    QString storedLog(int step, const QString& title) const;
    // The project file as last read or written here (none for an unsaved plan).
    const std::optional<coedit::DiskState>& diskState() const { return m_disk; }

signals:
    // A run started by runScripts has ended (after onFinished).
    void scriptsFinished(mdbridge::app::tools::RunOutcome outcome);

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    QAction* makeAction(const QString& name, const QString& text, const QKeySequence& key, const QString& tip);
    void createActions();
    void createHeader();
    QWidget* createChangeBar();
    QWidget* createSettingsBar();
    QWidget* createStatusBar();
    void fillOpenMenu();
    void updateTitle();
    void updateSteps();
    // The one place a project file becomes RNAdo's project (start, open, the plan reloaded): the
    // file's state read, the document opened, the recent list (`remember`). Throws what
    // DiskState::read / ProjectDocument::open throw; nothing changed then.
    void loadProject(const std::filesystem::path& path, std::vector<std::string>* warnings, bool remember);
    // The one place RNAdo's project becomes an empty unsaved plan (New project, Close project).
    void clearProject();
    void adopt(const std::filesystem::path& path, std::optional<coedit::DiskState> state);
    // Loads the user steps of the open project again (W3-D), the planner resolving with them; with
    // `checkPaths`, first asks about paths outside the project directory of a project opened from
    // another place (loadProject: workflow::openedFromAnotherPlace; user_steps::checkPathsAtOpen).
    void reloadSteps(bool checkPaths);
    // The project's wizards are closed (another project, or none, becomes RNAdo's).
    void closeWizards();
    void watch();
    bool confirmDiscard();  // unsaved plan edits: Save / Don't save / Cancel (true: go on)
    std::filesystem::path askSavePath();
    QString ask(const QString& kind, const QString& path, const QString& title, const QString& text,
                const QString& detail, const std::vector<std::pair<QString, QString>>& choices,
                const QString& defaultId = QString());
    // co-editing (0.1.2 rnado.py)
    void takeOther(const core::Project& disk);
    void takeNewerOther(const coedit::DiskState& state, const core::Project& disk);
    bool agreed(const std::optional<std::pair<core::Value, std::vector<core::ResidueGroup>>>& agreedPlan,
                const coedit::DiskState& state, const core::Project& disk) const;
    void reopen(const std::filesystem::path& path);
    // The file's plan as RNAdo's: reopen() when nothing else is unsaved, else the plan taken into the
    // document (adopt), so the analysis window's unsaved settings stay.
    void takePlan(const coedit::DiskState& state, const core::Project& disk);
    void hideChangeBar();
    // Save of the whole project (the analysis settings changed here): asks, merges, writes under the lock.
    bool saveWhole(const std::filesystem::path& file);
    void dropRecovery();

    core::ProjectDocument m_document;
    std::unique_ptr<tools::ToolWindows> m_tools;
    std::unique_ptr<workflow::lua::ProjectSteps> m_steps;  // the open project's step types (W3-D)
    std::unique_ptr<wizard::WizardWindows> m_wizards;       // the script wizards (W3-C)
    Prompter* m_prompter = nullptr;
    std::map<QString, QAction*> m_actions;
    QMenu* m_menu = nullptr;
    QMenu* m_openMenu = nullptr;
    QSplitter* m_split = nullptr;
    QWidget* m_planner = nullptr;
    OutputLogPanel* m_log = nullptr;
    QList<int> m_splitSizes;
    jobs::JobRunner* m_jobs = nullptr;
    QLabel* m_statusLine = nullptr;
    QProgressBar* m_progress = nullptr;
    QFrame* m_changeBar = nullptr;
    QLabel* m_changeText = nullptr;
    QFileSystemWatcher* m_watcher = nullptr;
    std::function<void(const std::string&)> m_wizardOpener;
    std::optional<coedit::DiskState> m_disk;  // the project file as last read or written
    core::Value m_memWorkflow;                // the plan as last loaded or saved
    core::Value m_memOther;                   // the analysis settings as last loaded, taken or saved
    std::optional<core::Value> m_offeredOther;  // other settings the settings bar offered (saving replaces them)
    QFrame* m_settingsBar = nullptr;
    QLabel* m_settingsText = nullptr;
    std::unique_ptr<AnalysisShell> m_shell;   // the analysis window's view of this window
    QPointer<MainWindow> m_analysis;          // the analysis window while open
    QPointer<settings::SettingsWindow> m_settingsWindow;  // the Settings window while open (C1)
    render::Renderer m_renderer = render::Renderer::Auto;
    QTimer* m_recoveryTimer = nullptr;
    std::filesystem::path m_recoveryFile;
    bool m_running = false;                   // a run of runScripts is going
    bool m_closing = false;
};

}  // namespace rnado
}  // namespace mdbridge::app
