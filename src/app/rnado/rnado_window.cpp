#include "rnado/rnado_window.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <exception>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>

#include <QAction>
#include <QClipboard>
#include <QCloseEvent>
#include <QEvent>
#include <QFileSystemWatcher>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QMetaObject>
#include <QPalette>
#include <QProgressBar>
#include <QPushButton>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include "citations.hpp"
#include "gui/analysis_shell.hpp"
#include "gui/dialogs/prompts.hpp"
#include "gui/dialogs/text_dialog.hpp"
#include "gui/display_path.hpp"
#include "gui/forms/field_spec.hpp"
#include "gui/forms/field_widgets.hpp"
#include "gui/jobs/job_runner.hpp"
#include "gui/main_window.hpp"
#include "gui/settings/settings_window.hpp"
#include "gui/tools/tool_windows.hpp"
#include "gui/workflow/planner/planner_widget.hpp"
#include "gui/workflow/user_steps/outside_paths_prompt.hpp"
#include "gui/workflow/user_steps/user_steps_page.hpp"
#include "gui/workflow/wizard/wizard_window.hpp"
#include "mdbridge/core/citations.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/log.hpp"
#include "mdbridge/core/naming.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/project_document.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/settings.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/version.hpp"
#include "commands/commands.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/workflow/cluster.hpp"
#include "mdbridge/workflow/lua/user_steps.hpp"
#include "mdbridge/workflow/outside_paths.hpp"
#include "mdbridge/workflow/runner.hpp"
#include "pubchem.hpp"
#include "pubchem_qt.hpp"
#include "rnado/log_panel.hpp"
#include "rnado/rnado_host.hpp"

namespace mdbridge::app::rnado {

namespace fs = std::filesystem;

namespace {

constexpr int kLogHeight = 230;        // the output log panel's first height (0.1.2 LOG_HEIGHT)
constexpr int kDiskCheckDelayMs = 300;  // after a file-watcher event (0.1.2 WATCH_DELAY_MS)
constexpr int kRecoveryMs = 2 * 60 * 1000;            // D6: a recovery copy every 2 minutes (as the analysis window)
constexpr auto kLiveRecovery = std::chrono::seconds(150);  // younger copies belong to a window still open
constexpr const char* kProjectSuffix = ".mdatk.toml";

QString qs(const std::string& text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }
std::string utf8(const QString& text) { return forms::toStdString(text); }
QString display(const fs::path& path) { return gui::displayPath(path); }
fs::path toPath(const QString& file) { return core::pathFromUtf8(utf8(file)); }
QString describe(const std::exception& e) { return QString::fromUtf8(e.what()); }
QString stepNumber(std::int64_t step) { return qs(core::stepLabel(step)); }

std::string entryText(const core::Value& entry, std::string_view key) {
    const core::Value* v = entry.find(key);
    if (!v || v->isNull()) return {};
    if (const auto* s = v->get<std::string>()) return *s;
    if (const auto* t = v->get<core::DateTime>()) {
        std::string text = t->isoformat();
        if (text.size() > 10 && text[10] == 'T') text[10] = ' ';
        return text;
    }
    if (const auto* i = v->get<std::int64_t>()) return std::to_string(*i);
    if (const auto* d = v->get<double>()) return QString::number(*d, 'f', 1).toStdString();
    return {};
}

double entryNumber(const core::Value& entry, std::string_view key) {
    const core::Value* v = entry.find(key);
    if (!v) return 0.0;
    if (const auto* d = v->get<double>()) return *d;
    if (const auto* i = v->get<std::int64_t>()) return static_cast<double>(*i);
    return 0.0;
}

}  // namespace

// ---- construction ------------------------------------------------------------------------------

RnadoWindow::RnadoWindow(QWidget* parent) : QMainWindow(parent), m_prompter(&defaultPrompter()) {
    setObjectName(QStringLiteral("rnadoWindow"));
    resize(1400, 920);
    m_log = new OutputLogPanel;
    m_log->setStoredLog([this](int step, const QString& title) { return storedLog(step, title); });
    m_jobs = new jobs::JobRunner(m_log->sink(), this);
    // closing during a run (0.0.11: "Scripts are still running", "Closing RNAdo stops them.")
    m_jobs->setAsker([this](QWidget*, jobs::CloseQuestion question, const QString& title) {
        if (question == jobs::CloseQuestion::JobRunning) {
            const bool scripts = m_running;
            const QString answer =
                ask(QStringLiteral("running"), display(projectFile()),
                    scripts ? tr("Scripts are still running") : tr("A job is still running"),
                    scripts ? tr("Scripts are still running") : tr("%1 is still running.").arg(title),
                    scripts ? tr("Closing RNAdo stops them.") : tr("Closing cancels it and waits until it has stopped."),
                    {{QStringLiteral("cancel"), tr("Cancel")},
                     {QStringLiteral("stop"), scripts ? tr("Stop them and close") : tr("Cancel it and close")}},
                    QStringLiteral("cancel"));
            return answer == QLatin1String("stop") ? jobs::CloseAnswer::Close : jobs::CloseAnswer::Cancel;
        }
        const QString answer = ask(QStringLiteral("not_stopped"), display(projectFile()), tr("The job has not stopped yet"),
                                   tr("%1 has not stopped yet.").arg(title),
                                   tr("It may still be finishing or removing the files it writes. Closing now can "
                                      "leave incomplete files behind."),
                                   {{QStringLiteral("wait"), tr("Keep waiting")},
                                    {QStringLiteral("close"), tr("Close anyway")},
                                    {QStringLiteral("cancel"), tr("Cancel")}});
        if (answer == QLatin1String("wait")) return jobs::CloseAnswer::KeepWaiting;
        return answer == QLatin1String("close") ? jobs::CloseAnswer::Close : jobs::CloseAnswer::Cancel;
    });
    connect(m_jobs, &jobs::JobRunner::errorReported, this, [this](const QString& text, const QString& detail) {
        prompter().message(this, MessageKind::Error, gui::displayPathsIn(text), gui::displayPathsIn(detail));
    });

    createActions();
    createHeader();

    auto* central = new QWidget(this);
    central->setObjectName(QStringLiteral("central"));
    auto* outer = new QVBoxLayout(central);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    outer->addWidget(createChangeBar());
    outer->addWidget(createSettingsBar());
    m_split = new QSplitter(Qt::Vertical, central);
    m_split->setObjectName(QStringLiteral("split"));
    m_split->setChildrenCollapsible(false);
    auto* placeholder = new QLabel(tr("The plan canvas is not part of this build yet: the script wizard, the PDB "
                                      "clean-up and the structure builder are in the header bar."),
                                   m_split);
    placeholder->setObjectName(QStringLiteral("planner.placeholder"));
    placeholder->setAlignment(Qt::AlignCenter);
    placeholder->setWordWrap(true);
    placeholder->setEnabled(false);
    m_planner = placeholder;
    m_split->addWidget(m_planner);
    m_split->addWidget(m_log);
    m_split->setStretchFactor(0, 1);
    m_split->setStretchFactor(1, 0);
    m_split->setSizes({920 - kLogHeight - 140, kLogHeight});
    outer->addWidget(m_split, 1);
    setCentralWidget(central);
    createStatusBar();
    addAction(m_log->foldAction());  // Ctrl+L
    connect(m_log, &OutputLogPanel::expandedChanged, this, [this](bool on) {
        if (on) {
            m_log->setMaximumHeight(QWIDGETSIZE_MAX);
            if (!m_splitSizes.isEmpty()) m_split->setSizes(m_splitSizes);
        } else {
            m_splitSizes = m_split->sizes();
            m_log->setMaximumHeight(m_log->minimumSizeHint().height());  // the header alone
        }
    });

    m_tools = std::make_unique<tools::ToolWindows>(std::make_unique<RnadoHost>(*this));
    m_shell = std::make_unique<RnadoAnalysisShell>(*this);  // the analysis window's view of RNAdo (wave R)
    m_recoveryTimer = new QTimer(this);
    m_recoveryTimer->setInterval(kRecoveryMs);
    connect(m_recoveryTimer, &QTimer::timeout, this, &RnadoWindow::writeRecoveryNow);
    m_recoveryTimer->start();
    m_watcher = new QFileSystemWatcher(this);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this,
            [this] { QTimer::singleShot(kDiskCheckDelayMs, this, &RnadoWindow::checkDisk); });
    m_document.addListener([this](const core::DocumentChange& change) {
        updateTitle();
        if (change.kind == core::DocumentChange::Kind::Replaced || change.affects("workflow")) updateSteps();
    });
    // the plan canvas (W3-B) and the script wizards (W3-C) on this window's host (wave-3 integration)
    auto* planner = new workflow_gui::PlannerWidget(host());
    connect(planner, &workflow_gui::PlannerWidget::statusChanged, this,
            [this](const QString& text, bool) { setStatusLine(text); });
    setPlannerWidget(planner);
    m_wizards = std::make_unique<wizard::WizardWindows>(host());
    setWizardOpener([this](const std::string& nodeId) {
        if (m_wizards) m_wizards->open(nodeId);
    });
    adopt({}, std::nullopt);
    reloadSteps(false);  // the user's own step types (no project yet)
    appendLog(tr("%1 %2 (%3) ready. Everything runs on this computer.")
                  .arg(QString::fromLatin1(kTitle), QString::fromLatin1(kVersion), tr(kTagline)));
}

RnadoWindow::~RnadoWindow() {
    if (m_settingsWindow) {  // saves what can be saved (a window destroyed without being asked to close)
        m_settingsWindow->closeWindow();
        delete m_settingsWindow.data();
    }
    // the analysis window, the wizards and the planner use the document (a member): they go before it
    delete m_analysis.data();
    m_wizards.reset();
    delete m_planner;
    m_planner = nullptr;
    m_tools.reset();  // the tool windows close first (a running build is cancelled and waited for)
    if (m_jobs->running()) m_jobs->stop(m_jobs->stopWait());  // a run's scripts are stopped
}

QAction* RnadoWindow::makeAction(const QString& name, const QString& text, const QKeySequence& key, const QString& tip) {
    auto* a = new QAction(text, this);
    a->setObjectName(QStringLiteral("action.") + name);
    if (!key.isEmpty()) a->setShortcut(key);
    if (!tip.isEmpty()) a->setToolTip(tip);
    a->setStatusTip(tip);
    addAction(a);
    m_actions[a->objectName()] = a;
    return a;
}

QAction* RnadoWindow::action(const QString& name) const {
    const auto it = m_actions.find(name.startsWith(QLatin1String("action.")) ? name : QStringLiteral("action.") + name);
    return it == m_actions.end() ? nullptr : it->second;
}

void RnadoWindow::createActions() {
    connect(makeAction(QStringLiteral("new"), tr("New project"), QKeySequence(Qt::CTRL | Qt::Key_N),
                       tr("Start an empty plan, tied to no project file (Ctrl+N)")),
            &QAction::triggered, this, &RnadoWindow::newProject);
    connect(makeAction(QStringLiteral("open"), tr("Open project…"), QKeySequence(Qt::CTRL | Qt::Key_O),
                       tr("Open a project file (Ctrl+O)")),
            &QAction::triggered, this, &RnadoWindow::chooseAndOpen);
    connect(makeAction(QStringLiteral("browse"), tr("Browse…"), {}, tr("Choose a project file")), &QAction::triggered,
            this, &RnadoWindow::chooseAndOpen);
    connect(makeAction(QStringLiteral("save"), tr("Save"), QKeySequence(Qt::CTRL | Qt::Key_S),
                       tr("Save the project (Ctrl+S): the plan, and the analysis settings when they were changed "
                          "here; otherwise the analysis settings in the file stay as they are")),
            &QAction::triggered, this, [this] { saveProject(false); });
    connect(makeAction(QStringLiteral("save_as"), tr("Save as…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S),
                       tr("Save the project to a new file (Ctrl+Shift+S)")),
            &QAction::triggered, this, [this] { saveProject(true); });
    connect(makeAction(QStringLiteral("close_project"), tr("Close project"), {},
                       tr("Close the project and return to an empty, unsaved plan (asks first when the plan has "
                          "unsaved changes)")),
            &QAction::triggered, this, &RnadoWindow::closeProject);
    connect(makeAction(QStringLiteral("analysis"), tr("Analysis…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A),
                       tr("The analysis window on this project: inputs, cleaning, analyses, the figure and its video "
                          "(Ctrl+Shift+A)")),
            &QAction::triggered, this, [this] { openAnalysis(); });
    connect(makeAction(QStringLiteral("wizard"), tr("Script wizard…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_W),
                       tr("Write control files and scripts for one program (Ctrl+Shift+W)")),
            &QAction::triggered, this, [this] { openWizard(); });
    connect(makeAction(QStringLiteral("pdb_tools"), tr("PDB clean-up…"), {},
                       tr("Repair, rename (D/L-RNA naming schemes), re-chain and renumber PDB files")),
            &QAction::triggered, this, &RnadoWindow::openPdbTools);
    connect(makeAction(QStringLiteral("builder"), tr("Structure builder…"), {},
                       tr("Ideal A-form helices (D / L), base mutations and rigid-body fits into a density map")),
            &QAction::triggered, this, &RnadoWindow::openBuilder);
    connect(makeAction(QStringLiteral("user_steps"), tr("User step types…"), {},
                       tr("Your own .lua step types: where they are read from, and their errors")),
            &QAction::triggered, this, &RnadoWindow::showUserSteps);
    connect(makeAction(QStringLiteral("continue"), tr("Continue…"), {},
                       tr("Cluster mode: run MDBridge's part of a step from the return tarball of its cluster stage "
                          "and write the upload tarball for the next stage")),
            &QAction::triggered, this, &RnadoWindow::chooseAndContinue);
    connect(makeAction(QStringLiteral("settings"), tr("Settings…"), QKeySequence(Qt::CTRL | Qt::Key_Comma),
                       tr("Settings of this computer: cluster profiles (Ctrl+,)")),
            &QAction::triggered, this, [this] { openSettings(); });
    connect(makeAction(QStringLiteral("cluster_profiles"), tr("Cluster profiles…"), {},
                       tr("The cluster profiles the MD steps' cluster jobs use: header, modules, GPU, queues and run "
                          "speeds (the Settings window's Clusters page)")),
            &QAction::triggered, this, [this] { openSettings(QString::fromLatin1(settings::kClustersPage)); });
    connect(makeAction(QStringLiteral("show_log"), tr("Show the output log"), {},
                       tr("Unfold the output log with its live lines (Ctrl+L folds it)")),
            &QAction::triggered, this, &RnadoWindow::showLog);
    connect(makeAction(QStringLiteral("project_log"), tr("Project log…"), {}, tr("The steps run in this project")),
            &QAction::triggered, this, &RnadoWindow::showProjectLog);
    connect(makeAction(QStringLiteral("citations"), tr("Citations…"), {},
                       tr("The references of the resources this project uses")),
            &QAction::triggered, this, &RnadoWindow::showCitations);
    connect(makeAction(QStringLiteral("export_citations"), tr("Export citations (BibTeX)…"), {},
                       tr("Write the references of what the project uses as a BibTeX file")),
            &QAction::triggered, this, &RnadoWindow::exportCitations);
    connect(makeAction(QStringLiteral("about"), tr("About RNAdo"), {}, tr("About RNAdo and MDBridge, and what to cite")),
            &QAction::triggered, this, &RnadoWindow::showAbout);
    QAction* cancelAction = makeAction(QStringLiteral("cancel"), tr("Cancel"), {}, tr("Stop the running scripts"));
    connect(cancelAction, &QAction::triggered, this, &RnadoWindow::cancel);
    m_jobs->addStoppable(cancelAction);
}

void RnadoWindow::createHeader() {
    auto* bar = new QToolBar(tr("Project"), this);
    bar->setObjectName(QStringLiteral("header"));
    bar->setMovable(false);
    bar->setFloatable(false);
    bar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    const auto button = [&](const char* name, const QString& text, const QString& tip) {
        auto* b = new QToolButton(bar);
        b->setObjectName(QStringLiteral("header.") + QString::fromLatin1(name));
        b->setText(text);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::TabFocus);
        QAction* a = action(QString::fromLatin1(name));
        connect(b, &QToolButton::clicked, a, &QAction::trigger);
        return b;
    };
    QToolButton* open = button("open", tr("Open"), tr("Open a project file (Ctrl+O); the arrow: recent projects, or browse"));
    m_openMenu = new QMenu(open);
    m_openMenu->setObjectName(QStringLiteral("menu.open"));
    m_openMenu->setToolTipsVisible(true);
    connect(m_openMenu, &QMenu::aboutToShow, this, &RnadoWindow::fillOpenMenu);
    open->setMenu(m_openMenu);
    open->setPopupMode(QToolButton::MenuButtonPopup);
    bar->addWidget(open);
    bar->addWidget(button("save", tr("Save"), action(QStringLiteral("save"))->toolTip()));
    auto* spacer = new QWidget(bar);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    bar->addWidget(spacer);
    bar->addWidget(button("analysis", tr("Analysis"), action(QStringLiteral("analysis"))->toolTip()));
    bar->addWidget(button("wizard", tr("Script wizard"), action(QStringLiteral("wizard"))->toolTip()));
    bar->addWidget(button("pdb_tools", tr("PDB clean-up"), action(QStringLiteral("pdb_tools"))->toolTip()));
    bar->addWidget(button("builder", tr("Structure builder"), action(QStringLiteral("builder"))->toolTip()));

    auto* menuButton = new QToolButton(bar);
    menuButton->setObjectName(QStringLiteral("header.menu"));
    menuButton->setText(tr("Menu"));
    menuButton->setIcon(QIcon::fromTheme(QStringLiteral("open-menu-symbolic")));
    menuButton->setAccessibleName(tr("Main menu"));
    menuButton->setToolTip(tr("New, open, save, the analysis window, tools, citations, About RNAdo"));
    menuButton->setPopupMode(QToolButton::InstantPopup);
    menuButton->setFocusPolicy(Qt::TabFocus);
    m_menu = new QMenu(menuButton);
    m_menu->setObjectName(QStringLiteral("menu.main"));
    m_menu->setToolTipsVisible(true);
    for (const char* name : {"new", "open", "save", "save_as", "close_project", "", "analysis", "wizard", "pdb_tools",
                             "builder", "user_steps", "continue", "", "settings", "cluster_profiles", "", "show_log", "project_log", "", "citations",
                             "export_citations", "about"}) {
        if (*name == '\0') m_menu->addSeparator();
        else m_menu->addAction(action(QString::fromLatin1(name)));
    }
    menuButton->setMenu(m_menu);
    bar->addWidget(menuButton);
    addToolBar(Qt::TopToolBarArea, bar);
}

QWidget* RnadoWindow::createChangeBar() {
    m_changeBar = new QFrame(this);
    m_changeBar->setObjectName(QStringLiteral("change"));
    m_changeBar->setFrameShape(QFrame::StyledPanel);
    m_changeBar->setAutoFillBackground(true);
    QPalette palette = m_changeBar->palette();
    palette.setColor(QPalette::Window, palette.color(QPalette::ToolTipBase));
    palette.setColor(QPalette::WindowText, palette.color(QPalette::ToolTipText));
    m_changeBar->setPalette(palette);
    auto* layout = new QHBoxLayout(m_changeBar);
    layout->setContentsMargins(8, 4, 8, 4);
    m_changeText = new QLabel(m_changeBar);
    m_changeText->setObjectName(QStringLiteral("change.text"));
    m_changeText->setWordWrap(true);
    layout->addWidget(m_changeText, 1);
    auto* reload = new QPushButton(tr("Reload it"), m_changeBar);
    reload->setObjectName(QStringLiteral("change.reload"));
    reload->setToolTip(tr("Read the plan the other program saved (your unsaved changes to the plan are lost)"));
    connect(reload, &QPushButton::clicked, this, &RnadoWindow::reloadPlanFromDisk);
    layout->addWidget(reload);
    auto* keep = new QPushButton(tr("Keep mine"), m_changeBar);
    keep->setObjectName(QStringLiteral("change.keep"));
    keep->setToolTip(tr("Go on with your plan; saving replaces the one the other program saved"));
    connect(keep, &QPushButton::clicked, this, &RnadoWindow::keepMyPlan);
    layout->addWidget(keep);
    m_changeBar->hide();
    return m_changeBar;
}

QWidget* RnadoWindow::createSettingsBar() {
    m_settingsBar = new QFrame(this);
    m_settingsBar->setObjectName(QStringLiteral("settings_change"));
    m_settingsBar->setFrameShape(QFrame::StyledPanel);
    m_settingsBar->setAutoFillBackground(true);
    QPalette palette = m_settingsBar->palette();
    palette.setColor(QPalette::Window, palette.color(QPalette::ToolTipBase));
    palette.setColor(QPalette::WindowText, palette.color(QPalette::ToolTipText));
    m_settingsBar->setPalette(palette);
    auto* layout = new QHBoxLayout(m_settingsBar);
    layout->setContentsMargins(8, 4, 8, 4);
    m_settingsText = new QLabel(m_settingsBar);
    m_settingsText->setObjectName(QStringLiteral("settings_change.text"));
    m_settingsText->setWordWrap(true);
    layout->addWidget(m_settingsText, 1);
    auto* reload = new QPushButton(tr("Reload them"), m_settingsBar);
    reload->setObjectName(QStringLiteral("settings_change.reload"));
    reload->setToolTip(tr("Take the analysis settings the other program saved (your unsaved changes to them are lost)"));
    connect(reload, &QPushButton::clicked, this, &RnadoWindow::reloadSettingsFromDisk);
    layout->addWidget(reload);
    auto* keep = new QPushButton(tr("Keep mine"), m_settingsBar);
    keep->setObjectName(QStringLiteral("settings_change.keep"));
    keep->setToolTip(tr("Go on with the settings shown; saving replaces the other program's"));
    connect(keep, &QPushButton::clicked, this, &RnadoWindow::keepMySettings);
    layout->addWidget(keep);
    m_settingsBar->hide();
    return m_settingsBar;
}

QWidget* RnadoWindow::createStatusBar() {
    QStatusBar* bar = statusBar();
    bar->setObjectName(QStringLiteral("statusbar"));
    m_statusLine = new QLabel(bar);
    m_statusLine->setObjectName(QStringLiteral("status.line"));
    m_statusLine->setTextFormat(Qt::PlainText);
    bar->addWidget(m_statusLine, 1);
    m_progress = new QProgressBar(bar);
    m_progress->setObjectName(QStringLiteral("progress"));
    m_progress->setRange(0, 1000);
    m_progress->setValue(0);
    m_progress->setTextVisible(true);
    m_progress->setFixedWidth(300);
    m_progress->setFormat(m_jobs->statusText());
    bar->addPermanentWidget(m_progress);
    auto* cancelButton = new QToolButton(bar);
    cancelButton->setObjectName(QStringLiteral("status.cancel"));
    cancelButton->setDefaultAction(action(QStringLiteral("cancel")));
    cancelButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    bar->addPermanentWidget(cancelButton);
    connect(m_jobs, &jobs::JobRunner::statusChanged, this, [this](double fraction, const QString& text) {
        m_progress->setValue(static_cast<int>(fraction * 1000.0));
        m_progress->setFormat(text);
    });
    return bar;
}

void RnadoWindow::fillOpenMenu() {
    m_openMenu->clear();
    const std::vector<fs::path> recent = core::recentProjects();
    if (!recent.empty()) {
        QAction* head = m_openMenu->addAction(tr("Recent projects"));
        head->setEnabled(false);
        int n = 0;
        for (const fs::path& path : recent) {
            QAction* item = m_openMenu->addAction(display(path.filename()));
            item->setObjectName(QStringLiteral("recent:%1").arg(n++));
            item->setToolTip(display(path));
            item->setData(qs(core::pathToUtf8(path)));
            connect(item, &QAction::triggered, this, [this, path] { openPath(path); });
        }
        m_openMenu->addSeparator();
    }
    m_openMenu->addAction(action(QStringLiteral("browse")));
}

void RnadoWindow::setPrompter(Prompter* prompter) { m_prompter = prompter ? prompter : &defaultPrompter(); }

void RnadoWindow::setPlannerWidget(QWidget* planner) {
    if (!planner || planner == m_planner) return;
    const QList<int> sizes = m_split->sizes();
    QWidget* old = m_split->replaceWidget(0, planner);
    m_planner = planner;
    delete old;
    m_split->setSizes(sizes);
}

void RnadoWindow::setStatusLine(const QString& text) { m_statusLine->setText(text); }

QString RnadoWindow::ask(const QString& kind, const QString& path, const QString& title, const QString& text,
                         const QString& detail, const std::vector<std::pair<QString, QString>>& choices,
                         const QString& defaultId) {
    Question q;
    q.kind = kind;
    q.path = path;
    q.title = title;
    q.text = gui::displayPathsIn(text);
    q.detail = gui::displayPathsIn(detail);
    q.choices = choices;
    q.defaultId = defaultId;
    return prompter().ask(this, q);
}

// ---- log and messages ------------------------------------------------------------------------------

void RnadoWindow::appendLog(const QString& text) { m_log->feed(text); }

void RnadoWindow::showError(const QString& text, const QString& detail) {
    appendLog(QStringLiteral("ERROR: ") + text + (detail.isEmpty() ? QString() : QStringLiteral(": ") + detail));
    prompter().message(this, MessageKind::Error, gui::displayPathsIn(text), gui::displayPathsIn(detail));
}

void RnadoWindow::showInfo(const QString& text, const QString& detail) {
    appendLog(text + (detail.isEmpty() ? QString() : QStringLiteral(": ") + detail));
    prompter().message(this, MessageKind::Info, gui::displayPathsIn(text), gui::displayPathsIn(detail));
}

void RnadoWindow::showStatus(const QString& text, int timeoutMs) { statusBar()->showMessage(gui::displayPathsIn(text), timeoutMs); }

void RnadoWindow::showLog() {
    m_log->showLive();
    m_log->setExpanded(true);
}

void RnadoWindow::toggleLog() { m_log->setExpanded(!m_log->expanded()); }

QString RnadoWindow::storedLog(int step, const QString& title) const {
    const fs::path file = projectFile();
    if (file.empty()) return tr("The project has not been saved yet, so nothing has been logged.");
    const std::string number = core::stepLabel(step);
    std::vector<const core::Value*> entries;
    const core::Array log = core::readLog(file);
    for (const core::Value& e : log) {
        if (entryText(e, "step") == number) entries.push_back(&e);
    }
    if (entries.empty()) return QString();
    const core::Value* e = entries.back();
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
        if (qs(entryText(**it, "title")) == title) {
            e = *it;
            break;
        }
    }
    const auto field = [e](std::string_view key, const char* missing) {
        const std::string text = entryText(*e, key);
        return text.empty() ? QString::fromLatin1(missing) : qs(text);
    };
    QStringList lines;
    lines << tr("Step %1 · %2 · %3 · started %4 · %5 s")
                 .arg(field("step", "?"), field("title", ""), field("status", "?"), field("time", "?"))
                 .arg(entryNumber(*e, "duration_s"), 0, 'f', 1);
    if (const std::string command = entryText(*e, "command"); !command.empty()) {
        const std::string folder = entryText(*e, "folder");
        lines << QStringLiteral("$ ") + qs(command) + (folder.empty() ? QString() : tr("   (in %1)").arg(qs(folder)));
    }
    if (const std::string summary = entryText(*e, "summary"); !summary.empty()) lines << qs(summary);
    lines << QString();
    const std::string output = entryText(*e, "output");
    lines << (output.empty() ? tr("(no output stored)") : qs(output));
    return lines.join(QLatin1Char('\n'));
}

void RnadoWindow::showProjectLog() {
    const fs::path file = projectFile();
    if (file.empty()) {
        showInfo(tr("The project has no file yet"), tr("Save the project; the steps you run are then logged in it."));
        return;
    }
    QStringList lines;
    for (const core::Value& e : core::readLog(file)) {
        lines << qs(entryText(e, "time")) + QStringLiteral("  ") + qs(entryText(e, "step").empty() ? "?" : entryText(e, "step")) +
                     QStringLiteral("  [") + qs(entryText(e, "status").empty() ? "?" : entryText(e, "status")) +
                     QStringLiteral("]  ") + qs(entryText(e, "title"));
        if (const std::string summary = entryText(e, "summary"); !summary.empty()) lines << QStringLiteral("    ") + qs(summary);
    }
    m_log->feed(tr("Project log:") + QLatin1Char('\n') +
                (lines.isEmpty() ? tr("Nothing has been run in this project yet.") : lines.join(QLatin1Char('\n'))));
    showLog();
}

void RnadoWindow::showAbout() {
    core::Project project;
    try {
        project = m_document.resolvedProject();
    } catch (const std::exception&) {
        project = m_document.project();
    }
    const QString text = qs(citationText(projectCitations(project, stepTypes())));  // its step types (CIT-07)
    // the wordmark with dark letters, or with light ones on a dark palette (W3-F's two lockups)
    const QPalette colours = palette();
    const bool dark = colours.color(QPalette::Window).lightness() < colours.color(QPalette::WindowText).lightness();
    QString heading =
        tr("<p align=\"center\"><img src=\":/mdbridge/icons/rnado-wordmark.png\" width=\"520\"></p>"
           "<p align=\"center\"><big><b>%1</b></big> %2 · %3</p>"
           "<p>Plans the steps from sequence to MD ensemble (Rosetta FARFAR2, SimRNA, RNAMake, Amber, GROMACS, VMD, "
           "refinement), writes their control files and scripts with consistent names, and runs them on request. Part "
           "of MDBridge; everything runs on this computer. Copyright © 2026 the MDBridge author. All rights "
           "reserved.</p>")
            .arg(QString::fromLatin1(kTitle), QString::fromLatin1(kVersion), tr(kTagline).toHtmlEscaped());
    if (dark) heading.replace(QStringLiteral("rnado-wordmark.png"), QStringLiteral("rnado-wordmark-dark.png"));
    auto* dialog = new TextDialog(this, tr("About RNAdo"), heading, text, false);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->addButton(QStringLiteral("bibtex"), tr("Export BibTeX…"), [this] { exportCitations(); });
    dialog->open();
}

// The analysis window's Citations… and Export citations (BibTeX)…, RNAdo's since wave R (one shell): the
// references of the project with its step types (CIT-07)
void RnadoWindow::showCitations() {
    if (m_analysis) m_analysis->formContext().commitPendingEdits();
    core::Project project;
    try {
        project = m_document.resolvedProject();
    } catch (const std::exception&) {
        project = m_document.project();
    }
    const auto citations = std::make_shared<ProjectCitations>(projectCitations(project, stepTypes()));
    const QString text = qs(citationText(*citations));
    auto* dialog = new TextDialog(this, tr("Citations"),
                                  tr("<p>What to cite for the resources this project uses (and, after a run, the ones "
                                     "its results record).</p>"),
                                  text, false);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->addButton(QStringLiteral("copy"), tr("Copy"), [text] { QGuiApplication::clipboard()->setText(text); });
    dialog->addButton(QStringLiteral("copy_json"), tr("Copy as JSON"), [citations] {
        QGuiApplication::clipboard()->setText(qs(core::toJson(citationJson(*citations), 2)));
    });
    dialog->addButton(QStringLiteral("bibtex"), tr("Export BibTeX…"), [this] { exportCitations(); });
    dialog->open();
}

void RnadoWindow::exportCitations() {
    if (m_analysis) m_analysis->formContext().commitPendingEdits();
    core::Project project;
    try {
        project = m_document.resolvedProject();
    } catch (const std::exception&) {
        project = m_document.project();
    }
    const ProjectCitations citations = projectCitations(project, stepTypes());
    if (citations.keys.empty()) {
        showInfo(tr("Nothing to cite yet"), tr("The project uses no external resource with a reference."));
        return;
    }
    std::string base = m_document.hasPath() ? m_document.folder() : project.output.out_dir;
    std::error_code ec;
    if (base.empty() || !fs::is_directory(core::pathFromUtf8(base), ec)) base = m_document.folder();
    // TERM-04: MDBridge_citations.bib without a project name (MDATK: MDATK_citations.bib)
    const std::string name = project.workflow.project_name.empty() ? "MDBridge" : project.workflow.project_name;
    forms::FileDialogRequest request;
    request.mode = forms::PathMode::SaveFile;
    request.title = tr("Export citations (BibTeX)");
    request.start = qs(core::pathToUtf8(core::pathFromUtf8(base) / core::pathFromUtf8(name + "_citations.bib")));
    request.filters = {tr("BibTeX files (*.bib)")};
    const QStringList picked = forms::runFileDialog(this, request);
    if (picked.isEmpty() || picked.front().isEmpty()) return;
    const fs::path path = toPath(picked.front());
    {
        std::ofstream out(path, std::ios::binary);
        out << core::citations::bibtex(citations.keys);
        if (!out) {
            showError(tr("Could not write the BibTeX file"),
                      tr("%1: %2").arg(display(path), qs(std::generic_category().message(errno))));
            return;
        }
    }
    appendLog(tr("Wrote %1 references to %2").arg(citations.keys.size()).arg(display(path)));
}

// ---- the project -----------------------------------------------------------------------------------

fs::path RnadoWindow::projectFile() const { return m_document.isParamsLog() ? fs::path() : m_document.path(); }

bool RnadoWindow::planChanged() const { return coedit::workflowData(m_document.project()) != m_memWorkflow; }

bool RnadoWindow::settingsChanged() const { return coedit::otherData(m_document.project()) != m_memOther; }

void RnadoWindow::updateTitle() {
    QString name;
    if (m_document.isParamsLog()) {
        name = tr("%1 (settings of a run, unsaved)").arg(display(m_document.path().filename()));
    } else if (m_document.hasPath()) {
        name = display(m_document.path());
    } else {
        name = tr("unsaved project");
    }
    setWindowTitle(tr("%1[*] - RNAdo").arg(name));
    setWindowModified(unsaved());
}

void RnadoWindow::updateSteps() {
    std::vector<std::pair<int, QString>> steps;
    for (const core::PlanNode& node : m_document.project().workflow.nodes) {
        const core::StepType* type = core::findStepType(node.tool);
        if (type == nullptr || !type->generates) continue;  // 0.1.2 checkable
        steps.emplace_back(static_cast<int>(node.step), qs(workflow::stepTitle(node)));
    }
    m_log->setSteps(steps);
}

void RnadoWindow::watch() {
    if (!m_watcher->files().isEmpty()) m_watcher->removePaths(m_watcher->files());
    const fs::path file = projectFile();
    std::error_code ec;
    if (!file.empty() && fs::exists(file, ec)) m_watcher->addPath(qs(core::pathToUtf8(file)));
}

void RnadoWindow::hideChangeBar() { m_changeBar->hide(); }

bool RnadoWindow::changeBarShown() const { return !m_changeBar->isHidden(); }

QString RnadoWindow::changeBarText() const { return m_changeText->text(); }

bool RnadoWindow::settingsBarShown() const { return !m_settingsBar->isHidden(); }

QString RnadoWindow::settingsBarText() const { return m_settingsText->text(); }

void RnadoWindow::adopt(const fs::path& path, std::optional<coedit::DiskState> state) {
    m_disk = std::move(state);
    std::error_code ec;
    if (!m_disk && !path.empty() && fs::is_regular_file(path, ec)) {
        try {  // what the file holds (the document may already differ from it)
            m_disk = coedit::DiskState::read(path).first;
        } catch (const std::exception& e) {
            core::logWarning("could not read " + core::pathToUtf8(path) + ": " + e.what());
        }
    }
    m_memWorkflow = coedit::workflowData(m_document.project());
    m_memOther = coedit::otherData(m_document.project());
    m_offeredOther.reset();
    watch();
    hideChangeBar();
    m_settingsBar->hide();
    updateTitle();
    updateSteps();
}

bool RnadoWindow::confirmDiscard() {
    if (m_analysis) m_analysis->formContext().commitPendingEdits();  // the analysis window's typed text
    if (!unsaved()) return true;
    const QString answer = ask(QStringLiteral("unsaved"), display(projectFile()), tr("Unsaved changes"),
                               settingsChanged() ? tr("Save the changes to the project?") : tr("Save the changes to the plan?"),
                               tr("Your changes are lost if you do not save them."),
                               {{QStringLiteral("save"), tr("Save")},
                                {QStringLiteral("discard"), tr("Don't save")},
                                {QStringLiteral("cancel"), tr("Cancel")}});
    if (answer == QLatin1String("save")) return saveProject(false);
    if (answer != QLatin1String("discard")) return false;
    dropRecovery();
    return true;
}

// ---- the project's life: the one place each (milestone 7 integration: W3-D's project steps are
// loaded in loadProject after the document is opened and before any plan is resolved, and dropped in
// clearProject and when another project is loaded)

void RnadoWindow::loadProject(const fs::path& path, std::vector<std::string>* warnings, bool remember) {
    std::optional<coedit::DiskState> state = coedit::DiskState::read(path).first;  // throws: nothing changed
    // US-04: read before anything saves the file (Save records its path)
    const bool elsewhere = workflow::openedFromAnotherPlace(path);
    const bool another = !m_document.hasPath() || m_document.path() != path;
    if (another) closeWizards();
    // until the project's own step types are loaded, its plan resolves with the built-ins alone: no
    // step type of the project open before runs on this one's files (US-01)
    m_steps.reset();
    try {
        m_document.open(path, warnings);
    } catch (...) {
        reloadSteps(false);  // the project still open keeps its step types
        throw;
    }
    if (m_document.isParamsLog()) {
        state.reset();  // replaying a run: Save must not overwrite the log
    } else if (remember) {
        core::addRecent(path);
    }
    if (another) dropRecovery();
    adopt(projectFile(), std::move(state));
    reloadSteps(another && elsewhere);
}

void RnadoWindow::clearProject() {
    dropRecovery();
    closeWizards();
    m_steps.reset();
    m_document.newProject();
    adopt({}, std::nullopt);
    reloadSteps(false);
}

void RnadoWindow::closeWizards() { m_wizards = std::make_unique<wizard::WizardWindows>(host()); }

const workflow::Generators& RnadoWindow::stepTypes() const {
    return m_steps ? m_steps->generators() : tools::programGenerators();
}

void RnadoWindow::reloadSteps(bool checkPaths) {
    m_steps.reset();
    workflow::lua::LoadOptions options;  // the user steps' mdb.pubchem as the built-ins' (LUA-18)
    const NetworkBackend network = qtNetworkBackend();
    if (network.get) {
        options.services.pubchem = [get = network.get](const std::string& id, double timeoutSeconds) {
            return fetchPubchemSmiles(id, timeoutSeconds, get);
        };
    }
    const fs::path file = m_document.hasPath() ? m_document.path() : fs::path();
    try {
        m_steps = workflow::lua::loadProjectSteps(tools::programGenerators(), file, m_document.project().workflow, options);
    } catch (const std::exception& e) {
        appendLog(tr("ERROR: The user step types could not be loaded: %1").arg(QString::fromStdString(e.what())));
    }
    if (m_steps) {
        for (const std::string& line : m_steps->messages()) appendLog(QString::fromStdString(line));
        // US-04: before any plan resolves with these steps, the paths outside the project directory of a
        // project opened from another place
        if (checkPaths && !file.empty() && !m_document.isParamsLog()) {
            user_steps::checkPathsAtOpen(this, prompter(), m_document, m_steps->generators(), true);
        }
    }
    if (auto* planner = qobject_cast<workflow_gui::PlannerWidget*>(m_planner)) planner->stepTypesChanged();
}

void RnadoWindow::showUserSteps() {
    user_steps::UserStepsDialog dialog(this);
    dialog.page()->setSteps(m_steps.get());
    dialog.page()->setReload([this, &dialog] {
        reloadSteps(false);
        dialog.page()->setSteps(m_steps.get());
    });
    dialog.exec();
}

bool RnadoWindow::startWith(const fs::path& path) {
    try {
        std::vector<std::string> warnings;
        loadProject(path, &warnings, true);
        for (const std::string& warning : warnings) std::cerr << "WARNING: " << warning << '\n';
    } catch (const std::exception& e) {
        const QString reason = describe(e);
        prompter().printError(QStringLiteral("warning: could not load %1: %2").arg(qs(core::pathToUtf8(path)), reason));
        // started from the applications menu no terminal shows the warning
        appendLog(QStringLiteral("ERROR: Could not open %1: %2\nThis is an empty, unsaved plan instead.")
                      .arg(display(path), reason));
        return false;
    }
    if (coedit::holdsAnalysisOnly(m_document.project(), m_document.isParamsLog())) openAnalysis();  // wave R
    return true;
}

bool RnadoWindow::openTool(const QString& name) {
    if (name == QLatin1String("wizard")) openWizard();
    else if (name == QLatin1String("pdb")) openPdbTools();
    else if (name == QLatin1String("builder")) openBuilder();
    else return false;
    return true;
}

void RnadoWindow::newProject() {
    if (!confirmDiscard()) return;
    clearProject();
    appendLog(tr("New project (unsaved)."));
}

void RnadoWindow::closeProject() {
    if (!confirmDiscard()) return;
    const fs::path file = projectFile();
    clearProject();
    appendLog(file.empty() ? tr("Closed the plan: empty plan (unsaved).")
                           : tr("Closed %1: empty plan (unsaved).").arg(display(file.filename())));
}

void RnadoWindow::chooseAndOpen() {
    forms::FileDialogRequest request;
    request.mode = forms::PathMode::OpenFile;
    request.title = tr("Open project");
    request.start = qs(m_document.folder());
    request.filters = {forms::nameFilter(forms::projectFiles()), forms::nameFilter(forms::runLogFiles()), tr("All files (*)")};
    const QStringList picked = forms::runFileDialog(this, request);
    if (!picked.isEmpty() && !picked.front().isEmpty()) openPath(toPath(picked.front()));
}

void RnadoWindow::chooseAndContinue() {
    forms::FileDialogRequest request;
    request.mode = forms::PathMode::OpenFile;
    request.title = tr("Continue: the return tarball of a cluster stage");
    request.start = qs(m_document.folder());
    request.filters = {tr("Return tarballs (*_stage*-return*.tar.gz)"), tr("All files (*)")};
    const QStringList picked = forms::runFileDialog(this, request);
    if (!picked.isEmpty() && !picked.front().isEmpty()) continueFrom(toPath(picked.front()));
}

bool RnadoWindow::continueFrom(const fs::path& tarball) {
    // cluster mode (WG-32): the open project's plan directory, else the one above the tarball
    std::string root;
    if (!m_document.path().empty()) {
        try {
            root = core::workflowDir(m_document.resolvedProject());
        } catch (const std::exception&) {
            root.clear();
        }
        std::error_code ec;
        if (!root.empty() && !fs::is_directory(core::pathFromUtf8(root), ec)) root.clear();
    }
    try {
        workflow::cluster::ContinueResult r = workflow::cluster::continueStage(core::pathToUtf8(tarball), root, mdbridgeCommand());
        appendLog(tr("Continue: %1 checked and unpacked into %2").arg(display(tarball), qs(r.root)));
        for (const std::string& label : r.ran) appendLog(tr("ran %1").arg(qs(label)));
        if (!r.messages.empty()) appendLog(qs(core::pythonRstrip(r.messages)));
        appendLog(tr("wrote %1\nNext: copy it into the cluster's %2 and run there: bash %3 (stage %4 of %5)")
                      .arg(qs(r.upload), qs(r.folder.empty() ? std::string(".") : r.folder),
                           qs(core::posixpath::basename(r.nextScript)))
                      .arg(r.stage + 1)
                      .arg(r.stages));
        showLog();
        return true;
    } catch (const std::exception& e) {
        showError(tr("Could not continue from %1").arg(display(tarball)), describe(e));
        return false;
    }
}

bool RnadoWindow::openPath(const fs::path& path) {
    if (!confirmDiscard()) return false;
    std::vector<std::string> warnings;
    try {
        loadProject(path, &warnings, true);
    } catch (const std::exception& e) {
        showError(tr("Could not open %1").arg(display(path)), describe(e));
        return false;
    }
    for (const std::string& warning : warnings) appendLog(QStringLiteral("WARNING: ") + qs(warning));
    if (m_document.isParamsLog()) {
        appendLog(tr("Loaded the settings of the run logged in %1 (save them as a project to keep them)").arg(display(path)));
    } else {
        appendLog(tr("Opened project %1").arg(display(path)));
    }
    if (coedit::holdsAnalysisOnly(m_document.project(), m_document.isParamsLog())) openAnalysis();  // wave R
    return true;
}

fs::path RnadoWindow::askSavePath() {
    const std::string& name = m_document.project().workflow.project_name;
    forms::FileDialogRequest request;
    request.mode = forms::PathMode::SaveFile;
    request.title = tr("Save project");
    request.start = qs(core::pathToUtf8(core::pathFromUtf8(m_document.folder()) /
                                        core::pathFromUtf8((name.empty() || name == "project" ? std::string("rnado") : name) +
                                                           kProjectSuffix)));
    request.filters = {forms::nameFilter(forms::projectFiles())};
    request.confirmOverwrite = false;  // asked below, about the final name (AP-11)
    const QStringList picked = forms::runFileDialog(this, request);
    if (picked.isEmpty() || picked.front().isEmpty()) return {};
    QString file = picked.front();
    if (!file.endsWith(QLatin1String(".toml"))) file += QLatin1String(kProjectSuffix);
    const fs::path path = toPath(file);
    std::error_code ec;
    if (fs::exists(path, ec) &&
        ask(QStringLiteral("overwrite"), display(path), tr("Replace the file"), tr("Replace %1?").arg(display(path.filename())),
            tr("%1 exists already. Saving replaces it.").arg(display(path)),
            {{QStringLiteral("replace"), tr("Replace")}, {QStringLiteral("cancel"), tr("Cancel")}},
            QStringLiteral("cancel")) != QLatin1String("replace")) {
        return {};
    }
    return path;
}

bool RnadoWindow::saveProject(bool saveAs) {
    if (m_analysis && !m_analysis->commitForSave()) return false;  // the analysis window's typed text (wave R)
    const fs::path file = projectFile();
    std::error_code ec;
    if (saveAs || file.empty() || !fs::is_regular_file(file, ec)) {
        const fs::path path = askSavePath();
        if (path.empty()) return false;
        if (m_disk && m_disk->changed()) {  // the newest analysis settings of the file this project came from
            try {
                auto [state, disk] = coedit::DiskState::read(m_disk->path);
                takeNewerOther(state, disk);
            } catch (const std::exception&) {
            }
        }
        std::optional<coedit::DiskState> state;
        try {
            if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
            m_document.saveAs(path);
            state = coedit::DiskState::read(path).first;
        } catch (const std::exception& e) {
            showError(tr("Could not save the project"), describe(e));
            return false;
        }
        core::addRecent(path);
        dropRecovery();
        const bool moved = file.empty() || file.parent_path() != path.parent_path();
        adopt(path, std::move(state));
        if (moved) reloadSteps(false);  // the project's steps/ directory is the new one's (W3-D)
        appendLog(tr("Saved project %1").arg(display(path)));
        return true;
    }
    // the analysis window changed the analysis settings: the whole project (wave R)
    if (settingsChanged()) return saveWhole(file);
    // Save: only the plan into the open file; after any question re-read, compare and write under the
    // file's lock, so a plan or settings another program saved while the question was open are not
    // overwritten unseen (0.0.11's review fix)
    std::optional<std::pair<core::Value, std::vector<core::ResidueGroup>>> agreedPlan;
    std::optional<coedit::DiskState> written;
    for (int attempt = 0; attempt < coedit::kSaveAttempts && !written; ++attempt) {
        coedit::DiskState state;
        core::Project disk;
        try {
            std::tie(state, disk) = coedit::DiskState::read(file);
        } catch (const std::exception& e) {
            showError(tr("Could not read %1").arg(display(file)), describe(e));
            return false;
        }
        takeNewerOther(state, disk);  // renamed groups first: a plan renamed only is no conflict
        const core::Value base = m_disk ? m_disk->workflow : state.workflow;
        if (!coedit::samePlan(state.workflow, base, file) && !agreed(agreedPlan, state, disk)) {
            // another program saved a plan since RNAdo read the file
            if (!planChanged()) {
                reopen(file);
                appendLog(tr("Nothing to save: reloaded the plan another program saved in %1").arg(display(file)));
                return true;
            }
            const QString answer =
                ask(QStringLiteral("plan_changed"), display(file), tr("Another program changed the plan in this project file"),
                    tr("Another program changed the plan in this project file"),
                    tr("%1 holds a plan saved after RNAdo read it. Replace it with yours, or reload it (your unsaved "
                       "changes are lost)?")
                        .arg(display(file)),
                    {{QStringLiteral("cancel"), tr("Cancel")},
                     {QStringLiteral("reload"), tr("Reload theirs")},
                     {QStringLiteral("replace"), tr("Replace with mine")}},
                    QStringLiteral("cancel"));
            if (answer == QLatin1String("reload")) {
                reloadPlanFromDisk();
                return false;
            }
            if (answer != QLatin1String("replace")) return false;
            agreedPlan = std::make_pair(state.workflow, disk.groups);
        }
        try {
            const core::ProjectFileLock lock(file);
            auto [now, current] = coedit::DiskState::read(file);
            takeNewerOther(now, current);
            const core::Value nowBase = m_disk ? m_disk->workflow : now.workflow;
            if (!coedit::samePlan(now.workflow, nowBase, file) && !agreed(agreedPlan, now, current)) continue;  // a newer plan: ask about it
            const core::WorkflowParams mine = m_document.project().workflow;
            core::editProjectWorkflow(file, [&mine](core::WorkflowParams& workflow) { workflow = mine; });
            written = coedit::DiskState::read(file).first;  // what was merged and written
        } catch (const std::exception& e) {
            showError(tr("Could not save the plan"), describe(e));
            return false;
        }
    }
    if (!written) {
        showError(tr("Could not save the plan"), tr("Other programs kept saving %1; try again.").arg(display(file)));
        return false;
    }
    m_disk = std::move(written);
    m_memWorkflow = coedit::workflowData(m_document.project());
    m_memOther = coedit::otherData(m_document.project());
    m_document.markSaved();
    hideChangeBar();
    dropRecovery();
    core::addRecent(file);
    appendLog(tr("Saved the plan to %1").arg(display(file)));
    updateTitle();
    return true;
}

// The whole project when the analysis settings changed here (the analysis window in this process): as
// the analysis window alone saves (0.1.2 save_project: the questions first, then re-read, merge and
// write under the file's lock), with the plan's questions of the Save above.
bool RnadoWindow::saveWhole(const fs::path& file) {
    std::optional<core::Value> agreedOther = m_offeredOther;  // the other program's settings saving replaces
    std::optional<std::pair<core::Value, std::vector<core::ResidueGroup>>> agreedPlan;
    const auto newerOther = [&](const coedit::DiskState& state) {
        const core::Value& base = m_disk ? m_disk->other : state.other;
        return state.other != base && !(agreedOther && state.other == *agreedOther);
    };
    const auto newerPlan = [&](const coedit::DiskState& state, const core::Project& disk) {
        const core::Value& base = m_disk ? m_disk->workflow : state.workflow;
        return !coedit::samePlan(state.workflow, base, file) && !agreed(agreedPlan, state, disk);
    };
    std::optional<coedit::DiskState> written;
    for (int attempt = 0; attempt < coedit::kSaveAttempts && !written; ++attempt) {
        coedit::DiskState state;
        core::Project disk;
        try {
            std::tie(state, disk) = coedit::DiskState::read(file);
        } catch (const std::exception& e) {
            showError(tr("Could not read %1").arg(display(file)), describe(e));
            return false;
        }
        if (newerOther(state)) {
            if (ask(QStringLiteral("external"), display(file), tr("Another program changed the analysis settings in this project file"),
                    tr("Another program changed the analysis settings in this project file"),
                    tr("%1 was saved with other analysis settings after RNAdo read it. Replace them with yours?")
                        .arg(display(file)),
                    {{QStringLiteral("replace"), tr("Replace them")}, {QStringLiteral("cancel"), tr("Cancel")}},
                    QStringLiteral("cancel")) != QLatin1String("replace")) {
                return false;
            }
            agreedOther = state.other;
        }
        if (newerPlan(state, disk)) {
            if (!planChanged()) {  // their plan with my settings: nothing of the plan to ask about
                m_document.adopt([&disk](core::Project& p) { p.workflow = disk.workflow; });
                m_memWorkflow = coedit::workflowData(m_document.project());
                appendLog(tr("Kept the plan another program saved in %1").arg(display(file.filename())));
            } else {
                const QString answer =
                    ask(QStringLiteral("plan_changed"), display(file), tr("Another program changed the plan in this project file"),
                        tr("Another program changed the plan in this project file"),
                        tr("%1 holds a plan saved after RNAdo read it. Replace it with yours, or reload it (your unsaved "
                           "changes to the plan are lost)?")
                            .arg(display(file)),
                        {{QStringLiteral("cancel"), tr("Cancel")},
                         {QStringLiteral("reload"), tr("Reload theirs")},
                         {QStringLiteral("replace"), tr("Replace with mine")}},
                        QStringLiteral("cancel"));
                if (answer == QLatin1String("reload")) {
                    reloadPlanFromDisk();
                    return false;
                }
                if (answer != QLatin1String("replace")) return false;
            }
            agreedPlan = std::make_pair(state.workflow, disk.groups);
        }
        try {
            const core::ProjectFileLock lock(file);
            auto [now, current] = coedit::DiskState::read(file);
            if (newerOther(now) || newerPlan(now, current)) continue;  // saved again meanwhile: ask about that
            m_document.save();  // the step log is kept
            written = coedit::DiskState::read(file).first;
        } catch (const std::exception& e) {
            showError(tr("Could not save the project"), describe(e));
            return false;
        }
    }
    if (!written) {
        showError(tr("Could not save the project"), tr("Other programs kept saving %1; try again.").arg(display(file)));
        return false;
    }
    m_disk = std::move(written);
    m_memWorkflow = coedit::workflowData(m_document.project());
    m_memOther = coedit::otherData(m_document.project());
    m_offeredOther.reset();
    hideChangeBar();
    m_settingsBar->hide();
    dropRecovery();
    core::addRecent(file);
    appendLog(tr("Saved project %1").arg(display(file)));
    updateTitle();
    return true;
}

// ---- co-editing ------------------------------------------------------------------------------------

void RnadoWindow::takeOther(const core::Project& disk) {
    const std::vector<coedit::GroupRename> renames = coedit::groupRenames(m_document.project().groups, disk.groups);
    // the settings besides the plan as the file has them now; residue groups another program renamed
    // are renamed in every state of the plan, in the plan last read and in the saved one, so a plan
    // that differs from the file's only by those renames is no conflict
    m_document.adopt([&](core::Project& p) {
        core::Project next = disk;
        next.workflow = coedit::renamedWorkflow(std::move(p.workflow), renames);
        p = std::move(next);
    });
    if (!renames.empty()) {
        m_memWorkflow = coedit::renamedData(m_memWorkflow, renames);
        if (m_disk) m_disk->workflow = coedit::renamedData(m_disk->workflow, renames);
        appendLog(tr("Residue groups renamed by another program, followed in the plan: %1").arg(qs(coedit::renamesText(renames))));
    }
    m_memOther = coedit::otherData(m_document.project());  // taken: no unsaved change of the settings
    updateSteps();
    updateTitle();
}

void RnadoWindow::takeNewerOther(const coedit::DiskState& state, const core::Project& disk) {
    if (!m_disk) return;
    const bool newer = state.other != m_disk->other;
    if (settingsChanged()) {
        // the analysis window has unsaved settings (wave R): offered on the bar, as the analysis window does
        if (newer && !(m_offeredOther && state.other == *m_offeredOther)) {
            m_offeredOther = state.other;
            const QString what = tr("Another program saved other analysis settings in %1.").arg(display(state.path.filename()));
            m_settingsText->setText(what + QLatin1Char(' ') +
                                    tr("Reload them (your unsaved changes to them are lost), or keep yours (saving "
                                       "replaces them)?"));
            m_settingsBar->show();
            appendLog(what);
        }
        return;
    }
    if (!newer && !m_offeredOther) return;
    takeOther(disk);
    m_disk->other = state.other;
    m_offeredOther.reset();
    m_settingsBar->hide();
    appendLog(tr("%1 changed on disk: took its new analysis settings (residue groups, directories)")
                  .arg(display(state.path.filename())));
}

bool RnadoWindow::agreed(const std::optional<std::pair<core::Value, std::vector<core::ResidueGroup>>>& agreedPlan,
                         const coedit::DiskState& state, const core::Project& disk) const {
    if (!agreedPlan) return false;
    return state.workflow == coedit::renamedData(agreedPlan->first, coedit::groupRenames(agreedPlan->second, disk.groups));
}

// The file's plan as RNAdo's (it counts as saved): the document read again, the undo of the old plan gone.
void RnadoWindow::reopen(const fs::path& path) {
    try {
        loadProject(path, nullptr, false);
    } catch (const std::exception& e) {
        showError(tr("Could not read %1").arg(display(path)), describe(e));
    }
}

void RnadoWindow::checkDisk() {
    if (!m_disk || !m_disk->changed()) return;
    coedit::DiskState state;
    core::Project disk;
    try {
        std::tie(state, disk) = coedit::DiskState::read(m_disk->path);
    } catch (const std::exception& e) {  // e.g. a text editor left it half-written: look again later
        core::logWarning("could not re-read " + core::pathToUtf8(m_disk->path) + ": " + e.what());
        return;
    }
    std::error_code ec;
    if (!m_watcher->files().contains(qs(core::pathToUtf8(state.path))) && fs::exists(state.path, ec)) {
        m_watcher->addPath(qs(core::pathToUtf8(state.path)));  // an atomic save replaced the file watched
    }
    takeNewerOther(state, disk);
    if (coedit::samePlan(state.workflow, m_disk->workflow, state.path)) {  // also when the plan changed only by group renames
        m_disk = state;
        return;
    }
    if (!planChanged()) {
        takePlan(state, disk);
        appendLog(tr("Reloaded the plan: another program saved %1").arg(display(state.path)));
        return;
    }
    // both changed: the stamp is taken (no new question at every activation), the old plan stays the base
    m_disk = coedit::DiskState{state.path, state.stamp, m_disk->workflow, state.other};
    m_changeText->setText(tr("Another program saved a different plan in %1. Reload it (your unsaved changes to the plan "
                             "are lost), or keep yours (saving replaces it)?")
                              .arg(display(state.path.filename())));
    m_changeBar->show();
}

void RnadoWindow::takePlan(const coedit::DiskState& state, const core::Project& disk) {
    if (!settingsChanged()) {
        reopen(state.path);
        return;
    }
    // the analysis window's unsaved settings stay: the file's plan taken into the document (wave R)
    m_document.adopt([&disk](core::Project& p) { p.workflow = disk.workflow; });
    m_memWorkflow = coedit::workflowData(m_document.project());
    if (m_disk) {
        m_disk->workflow = state.workflow;
        m_disk->stamp = state.stamp;
    }
    hideChangeBar();
    updateSteps();
    updateTitle();
}

void RnadoWindow::reloadPlanFromDisk() {
    if (!m_disk) return;
    const fs::path path = m_disk->path;
    try {
        auto [state, disk] = coedit::DiskState::read(path);
        takePlan(state, disk);
    } catch (const std::exception& e) {
        showError(tr("Could not read %1").arg(display(path)), describe(e));
        return;
    }
    appendLog(tr("Reloaded the plan from %1").arg(display(path)));
}

void RnadoWindow::reloadSettingsFromDisk() {
    m_settingsBar->hide();
    if (!m_disk) return;
    const fs::path path = m_disk->path;
    try {
        auto [state, disk] = coedit::DiskState::read(path);
        takeOther(disk);  // into every undo state: undo does not bring the discarded settings back
        m_disk->other = state.other;
        m_offeredOther.reset();
    } catch (const std::exception& e) {
        showError(tr("Could not read %1").arg(display(path)), describe(e));
        return;
    }
    appendLog(tr("Reloaded the analysis settings another program saved in %1").arg(display(path)));
}

void RnadoWindow::keepMySettings() {
    m_settingsBar->hide();
    if (!m_disk) return;
    try {  // theirs becomes the base: saving replaces it without asking again
        auto [state, disk] = coedit::DiskState::read(m_disk->path);
        m_disk->other = state.other;
        m_offeredOther.reset();
    } catch (const std::exception& e) {
        showError(tr("Could not read %1").arg(display(m_disk->path)), describe(e));
        return;
    }
    appendLog(tr("Kept your analysis settings; saving replaces the other program's"));
}

void RnadoWindow::keepMyPlan() {
    hideChangeBar();
    if (!m_disk) return;
    try {  // their plan becomes the base: saving replaces it without asking again
        auto [state, disk] = coedit::DiskState::read(m_disk->path);
        takeNewerOther(state, disk);
        m_disk = state;
    } catch (const std::exception&) {
        return;
    }
    appendLog(tr("Kept your plan; saving replaces the one the other program saved"));
}

void RnadoWindow::withoutEdit(const std::function<void()>& change) {
    const bool planUnedited = !planChanged();
    const bool settingsUnedited = !settingsChanged();
    m_document.withoutEdit(change);
    if (planUnedited) m_memWorkflow = coedit::workflowData(m_document.project());
    if (settingsUnedited) m_memOther = coedit::otherData(m_document.project());
    updateTitle();
}

// ---- the tools -------------------------------------------------------------------------------------

tools::Host& RnadoWindow::host() const { return m_tools->host(); }

void RnadoWindow::openWizard(const std::string& nodeId) {
    if (m_wizardOpener) {
        m_wizardOpener(nodeId);
        return;
    }
    // provisional until the coordinator wires in W3-C's wizard window (setWizardOpener)
    showInfo(tr("The script wizard is not part of this build yet"),
             tr("It comes with the plan canvas; the PDB clean-up and the structure builder work."));
}

void RnadoWindow::openPdbTools() { m_tools->openPdbTools(); }

void RnadoWindow::openBuilder() { m_tools->openBuilder(); }

// The analysis window, a module in this process on this document (milestone 9 wave R, MW-01 ... MW-03)
MainWindow* RnadoWindow::openAnalysis() {
    if (!m_analysis) {
        auto* created = new MainWindow(m_renderer, *m_shell, this);
        created->setAttribute(Qt::WA_DeleteOnClose);
        m_analysis = created;
        appendLog(tr("Opened the analysis window"));
    }
    m_analysis->show();
    m_analysis->raise();
    m_analysis->activateWindow();
    return m_analysis.data();
}

MainWindow* RnadoWindow::analysisWindow() const { return m_analysis.data(); }

// Analyse… / Use for analysis: the files into the analysis window's inputs, one undo step there (its
// applyInputs); nothing to save first, the analysis window works on this document (0.1.2 saved the plan
// and told the user to take the files in the other program)
void RnadoWindow::useForAnalysis(const std::string& topology, const std::vector<std::string>& trajectories, bool clean) {
    if (MainWindow* analysis = openAnalysis()) analysis->applyInputs(topology, trajectories, clean);
}

// ---- recovery copies (D6; the analysis window's, RNAdo's since wave R) -------------------------------

void RnadoWindow::writeRecoveryNow() {
    if (!unsaved()) return;
    try {
        const fs::path file = core::writeRecovery(m_document);
        if (!m_recoveryFile.empty() && m_recoveryFile != file) core::removeRecovery(m_recoveryFile);
        m_recoveryFile = file;
    } catch (const std::exception& e) {
        core::logWarning(std::string("could not write a recovery copy: ") + e.what());
    }
}

void RnadoWindow::dropRecovery() {
    if (!m_recoveryFile.empty()) {
        core::removeRecovery(m_recoveryFile);
        m_recoveryFile.clear();
    }
}

void RnadoWindow::offerRecoveries() {
    const auto now = fs::file_time_type::clock::now();
    for (const core::RecoveryFile& r : core::findRecoveries()) {
        if (r.file == m_recoveryFile) continue;
        std::error_code ec;
        const auto writtenAt = fs::last_write_time(r.file, ec);
        if (!ec && now - writtenAt < kLiveRecovery) continue;  // probably another window's, still open
        const QString what = r.original.empty() ? tr("a new project") : display(r.original);
        std::string saved = r.saved.isoformat();
        if (saved.size() > 10 && saved[10] == 'T') saved[10] = ' ';
        const QString when = qs(saved);
        const QString answer = ask(QStringLiteral("recover"), display(r.original), tr("Recover unsaved changes"),
                                   tr("MDBridge kept a copy of the unsaved changes of %1.").arg(what),
                                   tr("The copy was written at %1 by a window that was not closed normally.").arg(when),
                                   {{QStringLiteral("recover"), tr("Recover")},
                                    {QStringLiteral("discard"), tr("Discard the copy")},
                                    {QStringLiteral("later"), tr("Not now")}});
        if (answer == QLatin1String("discard")) {
            core::removeRecovery(r.file);
            continue;
        }
        if (answer != QLatin1String("recover")) continue;
        if (!confirmDiscard()) return;
        try {
            std::vector<std::string> warnings;
            closeWizards();
            m_steps.reset();
            core::openRecovery(m_document, r, &warnings);
            for (const std::string& warning : warnings) appendLog(QStringLiteral("WARNING: ") + qs(warning));
        } catch (const std::exception& e) {
            reloadSteps(false);
            showError(tr("Could not recover %1").arg(display(r.file)), describe(e));
            continue;
        }
        // the base is the file as saved (its plan and settings), so the recovered changes count as unsaved
        adopt(projectFile(), std::nullopt);
        if (m_disk) {
            m_memWorkflow = m_disk->workflow;
            m_memOther = m_disk->other;
        } else {
            const core::Project defaults{};
            m_memWorkflow = coedit::workflowData(defaults);
            m_memOther = coedit::otherData(defaults);
        }
        reloadSteps(false);
        updateTitle();
        core::removeRecovery(r.file);
        m_recoveryFile.clear();
        writeRecoveryNow();
        appendLog(tr("Recovered the unsaved changes of %1 (copy of %2).").arg(what, when));
        if (coedit::holdsAnalysisOnly(m_document.project(), m_document.isParamsLog()) || settingsChanged()) openAnalysis();
        return;
    }
}

// ---- running scripts ------------------------------------------------------------------------------

namespace {

// What the runner's threads share with the interface thread during one run.
struct RunShared {
    std::mutex mutex;
    std::vector<bool> started;
    std::size_t done = 0;
    std::size_t total = 0;
    std::optional<std::int64_t> failedStep;
};

}  // namespace

bool RnadoWindow::runScripts(const tools::ScriptRunRequest& request, QWidget* parent,
                             std::function<void(const workflow::ScriptJob& job, workflow::JobState state)> onState,
                             std::function<void(tools::RunOutcome outcome)> onFinished) {
    if (request.jobs.empty()) {
        showError(tr("No scripts to run"), tr("None of the selected steps has a script to run here."));
        return false;
    }
    if (const std::optional<std::string> problem = workflow::runnerProblem()) {
        // Windows (D12) or no bash: the scripts are written, they run elsewhere
        QStringList paths;
        for (std::size_t k = 0; k < request.jobs.size() && k < 20; ++k) paths << qs(request.jobs[k].path);
        showInfo(tr("Scripts written, not run"), qs(*problem) + tr("\n\nScripts:\n") + paths.join(QLatin1Char('\n')));
        return false;
    }
    if (m_jobs->running()) {
        showError(tr("Scripts are still running"), tr("Wait for them to finish, or cancel them first."));
        return false;
    }
    // the confirmation (0.1.2 confirm_run with one script at a time)
    QStringList lines;
    for (const workflow::ScriptJob& job : request.jobs) {
        lines << tr("• step %1 (%2): %3").arg(stepNumber(job.step), qs(job.title), qs(core::pathBasename(job.path)));
    }
    QString detail = lines.join(QLatin1Char('\n'));
    detail += tr("\n\nThe scripts run one after the other on this computer; a failure stops the steps that depend on it, "
                 "Cancel stops the running script. Their output appears in the output log, each line marked with its "
                 "step number.");
    if (!request.separate.empty()) {
        detail += tr("\n\n%1 script(s) marked 'run separately' (e.g. production) are not started: until they have "
                     "finished, their step waits and the steps that read from it do not start.")
                      .arg(request.separate.size());
        for (const std::string& s : request.separate) detail += QStringLiteral("\n• ") + qs(core::pathBasename(s));
    }
    const fs::path file = projectFile();
    if (!file.empty()) {
        detail += tr("\n\nEach run is logged in %1.").arg(display(file.filename()));
    } else {
        detail += tr("\n\nThe project has not been saved, so the runs are not logged (save it first to keep a log).");
    }
    std::vector<std::pair<QString, QString>> choices{{QStringLiteral("run"), tr("Run")}};
    if (!request.separate.empty() && !request.withSeparate.empty()) {
        choices.emplace_back(QStringLiteral("run_separate"),
                             tr("Also run the scripts marked 'run separately' here, each after its step's main script"));
    }
    choices.emplace_back(QStringLiteral("cancel"), tr("Cancel"));
    Question q;
    q.kind = QStringLiteral("run");
    q.path = display(file);
    q.title = tr("Run generated scripts");
    q.text = tr("Run %1 generated script(s)?").arg(request.jobs.size());
    q.detail = gui::displayPathsIn(detail);
    q.choices = choices;
    const QString answer = prompter().ask(parent ? parent : this, q);
    if (answer != QLatin1String("run") && answer != QLatin1String("run_separate")) return false;
    const std::vector<workflow::ScriptJob> toRun =
        answer == QLatin1String("run_separate") ? request.withSeparate : request.jobs;

    showLog();
    auto shared = std::make_shared<RunShared>();
    shared->total = toRun.size();
    shared->started.assign(toRun.size(), false);
    const QPointer<RnadoWindow> guard(this);
    workflow::RunnerOptions options;
    options.project = file;
    options.onLine = [sink = m_log->scriptSink(false)](const std::string& line) { sink(qs(line)); };
    options.onStderr = [sink = m_log->scriptSink(true)](const std::string& line) { sink(qs(line)); };
    options.stepMarks = true;
    const auto feed = m_log->scriptSink(false);
    auto stateCallback = std::make_shared<std::function<void(const workflow::ScriptJob&, workflow::JobState)>>(std::move(onState));
    auto finishedCallback = std::make_shared<std::function<void(tools::RunOutcome)>>(std::move(onFinished));

    m_running = true;
    // the end of the run, whichever way it ends (the runner's finished signal follows every outcome)
    auto connection = std::make_shared<QMetaObject::Connection>();
    *connection = connect(m_jobs, &jobs::JobRunner::finished, this, [this, connection, finishedCallback](jobs::JobOutcome outcome) {
        disconnect(*connection);
        m_running = false;
        const tools::RunOutcome result = outcome == jobs::JobOutcome::Succeeded ? tools::RunOutcome::Succeeded
                                         : outcome == jobs::JobOutcome::Cancelled ? tools::RunOutcome::Cancelled
                                                                                  : tools::RunOutcome::Failed;
        if (*finishedCallback) (*finishedCallback)(result);
        emit scriptsFinished(result);
    });

    const auto work = [toRun, options, shared, feed, guard, stateCallback](const core::Reporter& reporter) mutable {
        options.cancelled = [&reporter] { return reporter.cancelled(); };
        options.onState = [&](std::size_t index, const workflow::ScriptJob& job, workflow::JobState state) {
            const QString name = qs(core::pathBasename(job.path));
            const QString head = QStringLiteral("==== step %1: %2 - ").arg(stepNumber(job.step), qs(job.title));
            bool counted = false;
            {
                const std::lock_guard<std::mutex> lock(shared->mutex);
                switch (state) {
                case workflow::JobState::Running:
                    shared->started[index] = true;
                    break;
                case workflow::JobState::Ok:
                    feed(head + QStringLiteral("finished (%1)").arg(name));
                    counted = true;
                    break;
                case workflow::JobState::Failed:
                    shared->failedStep = job.step;
                    feed(head + QStringLiteral("failed (%1)").arg(name));
                    counted = true;
                    break;
                case workflow::JobState::Cancelled:
                    feed(head + (shared->started[index] ? QStringLiteral("cancelled (%1)").arg(name)
                                                        : QStringLiteral("not started (the run was cancelled)")));
                    counted = true;
                    break;
                case workflow::JobState::Skipped:
                    // after a failure; one the runner did not start because a step it reads from waits has its
                    // line from the runner (WG-46)
                    if (shared->failedStep) {
                        feed(head + QStringLiteral("not started (step %1 did not succeed)").arg(stepNumber(*shared->failedStep)));
                    }
                    counted = true;
                    break;
                case workflow::JobState::Waiting:  // the runner's line says what it waits for (WG-46)
                    counted = true;
                    break;
                case workflow::JobState::Queued:
                    break;
                }
                if (counted) ++shared->done;
            }
            if (counted) {
                const std::size_t n = shared->done;
                reporter.progress(static_cast<double>(n) / static_cast<double>(shared->total),
                                  std::to_string(n) + " of " + std::to_string(shared->total) + " script(s) done");
            }
            if (*stateCallback && guard) {
                const workflow::ScriptJob copy = job;
                QMetaObject::invokeMethod(guard.data(), [guard, stateCallback, copy, state] {
                    if (guard && *stateCallback) (*stateCallback)(copy, state);
                }, Qt::QueuedConnection);
            }
        };
        try {
            return workflow::runJobs(toRun, options);
        } catch (const workflow::ScriptFailed& failed) {
            const QString mark = shared->failedStep ? QStringLiteral("[%1] ").arg(stepNumber(*shared->failedStep)) : QString();
            feed(mark + QStringLiteral("ERROR: ") + qs(failed.what()));
            throw;
        }
    };
    const auto done = [this](const std::vector<workflow::ScriptResult>& results) {
        std::size_t ok = 0;
        std::size_t waiting = 0;
        std::size_t skipped = 0;
        QStringList waits;
        for (const workflow::ScriptResult& r : results) {
            ok += r.state == workflow::JobState::Ok ? 1 : 0;
            skipped += r.state == workflow::JobState::Skipped ? 1 : 0;
            if (r.state == workflow::JobState::Waiting) {
                ++waiting;
                QStringList names;
                for (const std::string& s : r.job.separate) names << qs(s);
                // MDATK 0.0.10 / 0.1.4.1 jobs.waiting_text
                waits << tr("Step %1 (%2) is complete once its separately run script has finished: run %3 (e.g. on a "
                            "cluster), then the step again.")
                             .arg(stepNumber(r.job.step), qs(r.job.title),
                                  names.isEmpty() ? tr("it") : names.join(QStringLiteral(", ")));
            }
        }
        appendLog(tr("Run finished: %1 script(s) ok, %2 waiting, %3 not started").arg(ok).arg(waiting).arg(skipped));
        if (!waits.isEmpty()) {  // not a failure: the user runs those scripts, then the step again
            QString text = waits.join(QLatin1Char('\n'));
            if (skipped > 0) {
                text += tr("\n\n%1 script(s) of the steps that read from it were not started.").arg(skipped);
            }
            showInfo(tr("Waiting for separately run scripts"), text);
            return;
        }
        showInfo(tr("Scripts finished"), tr("%1 script(s) finished").arg(results.size()));
    };
    const auto failed = [this](const jobs::JobFailure& failure) { appendLog(tr("Run stopped: %1").arg(failure.message)); };
    appendLog(tr("Running %1 script(s)%2")
                  .arg(toRun.size())
                  .arg(file.empty() ? QString() : tr("; each run is logged in %1").arg(display(file.filename()))));
    if (!m_jobs->start(tr("Running generated scripts"), work, done, failed)) {
        disconnect(*connection);
        m_running = false;
        return false;
    }
    return true;
}

void RnadoWindow::cancel() { m_jobs->cancel(); }

void RnadoWindow::stopScripts() {
    if (m_jobs->running()) {
        appendLog(tr("Stopping every running script …"));
        m_jobs->cancel();
    }
}

// ---- closing -------------------------------------------------------------------------------------

void RnadoWindow::closeEvent(QCloseEvent* event) {
    if (!m_jobs->confirmClose(this)) {  // a run asks first and its scripts are stopped
        event->ignore();
        return;
    }
    if (m_analysis && !m_analysis->close()) {  // its job and its invalid typed text ask first (wave R)
        event->ignore();
        return;
    }
    if (m_settingsWindow && !m_settingsWindow->closeWindow()) {  // saved first; a page it cannot save keeps RNAdo
        m_settingsWindow->show();
        m_settingsWindow->raise();
        event->ignore();
        return;
    }
    if (!confirmDiscard()) {
        event->ignore();
        return;
    }
    dropRecovery();
    // the tool windows and the wizards close with RNAdo; their host stays, as the planner holds it
    closeWizards();
    m_tools->closeAll();
    event->accept();
}

settings::SettingsWindow* RnadoWindow::openSettings(const QString& page) {
    if (!m_settingsWindow) {
        m_settingsWindow = new settings::SettingsWindow(this, [this](const QString& line) { appendLog(line); });
        m_settingsWindow->setAttribute(Qt::WA_DeleteOnClose);
    }
    if (!page.isEmpty()) m_settingsWindow->showPage(page);
    m_settingsWindow->show();
    m_settingsWindow->raise();
    m_settingsWindow->activateWindow();
    return m_settingsWindow;
}

settings::SettingsWindow* RnadoWindow::settingsWindow() const { return m_settingsWindow; }

void RnadoWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::ActivationChange && isActiveWindow()) {
        QTimer::singleShot(0, this, &RnadoWindow::checkDisk);
    }
}

}  // namespace mdbridge::app::rnado
