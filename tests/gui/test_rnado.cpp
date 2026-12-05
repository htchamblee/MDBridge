// mdbridge_gui_rnado_tests: RNAdo, the workflow planner as a program of its own (src/app/rnado,
// milestone 7 W3-A; MDATK 0.0.11's rnado.py, logpanel.py, launch.py and projectui.py with their
// release-review fixes, 0.1.2 where it fixed them): the window (header, menu, shortcuts, status bar,
// the planner's slot), the host (runScripts with its confirmation, the output log's step marks and
// status lines, the step log, Cancel, closing during a run, withoutEdit, useForAnalysis, the plan
// job helper), the output log panel (Step, Last run, bounded under 10^6 lines, `seq 1 1000000` run
// from RNAdo), both programs on one project file (the plan's acceptance: the analysis window and
// RNAdo in one process keep each other's changes, group renames followed), *Use the plan's files*,
// and the analysis window's *Open in RNAdo…* with a stand-in RNAdo program. Qt Test, offscreen.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QLabel>
#include <QMenu>
#include <QComboBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QProgressBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QStatusBar>
#include <QTest>
#include <QTextBlock>
#include <QTextDocument>
#include <QThread>
#include <QTimer>
#include <QToolButton>

#include "cli.hpp"
#include "gui/dialogs/prompts.hpp"
#include "gui/display_path.hpp"
#include "gui/forms/field_widgets.hpp"
#include "gui/jobs/job_runner.hpp"
#include "gui/jobs/log_view.hpp"
#include "gui/main_window.hpp"
#include "gui/pages/input_page.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_document.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/step_log.hpp"
#include "rnado/co_editing.hpp"
#include "rnado/launch.hpp"
#include "rnado/log_panel.hpp"
#include "gui/workflow/planner/planner_widget.hpp"
#include "mdbridge/workflow/runner.hpp"
#include "rnado/plan_jobs.hpp"
#include "rnado/rnado_window.hpp"
#include "time_scale.hpp"

using namespace std::chrono_literals;
namespace fs = std::filesystem;
namespace core = mdbridge::core;
namespace app = mdbridge::app;
namespace workflow = mdbridge::workflow;
using app::rnado::OutputLogPanel;
using app::rnado::RnadoWindow;

namespace {

const fs::path kData = MDBRIDGE_TEST_DATA;

QString qs(const fs::path& p) { return QString::fromStdString(core::pathToUtf8(p)); }
QString shown(const fs::path& p) { return app::gui::displayPath(p); }

void writeFile(const fs::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    out << text;
}

// Runs need bash (workflow::runnerProblem(): Windows, D12): there RNAdo writes the scripts and says where
// to run them (runsWithoutBashSayWhere), so the tests that run scripts are skipped.
#define SKIP_WITHOUT_BASH()                                                                        \
    do {                                                                                           \
        if (workflow::runnerProblem()) QSKIP("scripts run with bash (D12: written here, run on Linux)"); \
    } while (0)

// The questions and messages, answered from a table (kind -> choice id; "cancel" when none).
class Answers : public app::Prompter {
public:
    QString ask(QWidget*, const app::Question& q) override {
        const auto it = answers.find(q.kind);
        QString answer = it != answers.end() ? it->second : QStringLiteral("cancel");
        asked.push_back(q.kind + QLatin1Char(':') + answer);
        questions.push_back(q);
        return answer;
    }
    void message(QWidget*, app::MessageKind kind, const QString& text, const QString& detail) override {
        messages.push_back((kind == app::MessageKind::Error ? QStringLiteral("error: ") : QStringLiteral("info: ")) + text +
                           (detail.isEmpty() ? QString() : QStringLiteral(" | ") + detail));
    }
    void printError(const QString& line) override { stderrLines.push_back(line); }
    QString lastMessage() const { return messages.isEmpty() ? QString() : messages.back(); }

    std::map<QString, QString> answers;
    QStringList asked;
    std::vector<app::Question> questions;
    QStringList messages;
    QStringList stderrLines;
};

// RNAdo's window on a saved default project in a directory of its own.
struct Fixture {
    QTemporaryDir tmp;
    fs::path dir;
    fs::path project;
    Answers prompter;
    std::unique_ptr<RnadoWindow> rnado;

    Fixture() {
        dir = core::pathFromUtf8(tmp.path().toStdString());
        project = dir / "p.mdatk.toml";
        fs::copy_file(kData / "projects/default.mdatk.toml", project);
        rnado = std::make_unique<RnadoWindow>();
        rnado->setPrompter(&prompter);
        rnado->resize(1200, 800);
        rnado->show();
        if (!QTest::qWaitForWindowExposed(rnado.get())) qWarning("the window was not exposed");
        if (!rnado->openPath(project)) qWarning("the project did not open");
    }
    ~Fixture() {
        rnado->setPrompter(nullptr);
        rnado.reset();
    }
    // The panel's lines as "[NN] text" (marked) or "text".
    QStringList lines() const {
        rnado->logPanel()->flush();
        QStringList out;
        for (const OutputLogPanel::Line& l : rnado->logPanel()->records()) out << l.mark + l.text;
        return out;
    }
    const OutputLogPanel::Line* line(const QString& text) const {
        rnado->logPanel()->flush();
        for (const OutputLogPanel::Line& l : rnado->logPanel()->records()) {
            if (l.text == text) return &l;
        }
        return nullptr;
    }
    workflow::ScriptJob job(std::int64_t step, const std::string& title, const std::string& name, const std::string& body) {
        writeFile(dir / name, body);
        return workflow::ScriptJob{"", step, title, core::pathToUtf8(dir / name), {}};
    }
};

// The longest time the event loop went without running a 5 ms timer while `busy()` holds.
template <class Busy>
double longestStallSeconds(Busy busy, std::chrono::seconds limit = 120s) {
    QElapsedTimer clock;
    clock.start();
    qint64 last = 0;
    qint64 longest = 0;
    QTimer beat;
    beat.setInterval(5);
    QObject::connect(&beat, &QTimer::timeout, [&] {
        const qint64 now = clock.nsecsElapsed();
        longest = std::max(longest, now - last);
        last = now;
    });
    beat.start();
    while (busy() && clock.elapsed() < std::chrono::milliseconds(limit).count()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }
    longest = std::max(longest, clock.nsecsElapsed() - last);
    return static_cast<double>(longest) / 1e9;
}

core::PlanNode noteNode(const std::string& id, const std::string& text) {
    core::PlanNode n;
    n.id = id;
    n.tool = "note";
    n.settings = core::Table{{"text", text}};
    return n;
}

std::string noteText(const core::Project& project, const std::string& id) {
    for (const core::PlanNode& n : project.workflow.nodes) {
        if (n.id != id) continue;
        for (const auto& [key, value] : n.settings) {
            if (key == "text") return value.stringOr();
        }
    }
    return "<none>";
}

std::vector<std::string> namesOf(const core::Project& project) {
    std::vector<std::string> out;
    for (const core::ResidueGroup& g : project.groups) out.push_back(g.name);
    return out;
}

// The plan of `project` as read from the file (paths as written).
core::Project onDisk(const fs::path& project) { return core::loadProject(project); }

}  // namespace

class RnadoTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void layoutMenuAndShortcuts();
    void saveWritesOnlyThePlan();
    void newCloseAndSaveAs();
    void withoutEditLeavesNoUnsavedChange();
    void runScriptsMarksEveryLine();
    void aFailedScriptAndTheStepsNotStarted();
    void confirmationAndRefusals();
    void cancelAndClosingDuringARun();
    void logPanelStepFilterAndLastRun();
    void logPanelStaysBounded();
    void aMillionLinesFromAScript();
    void bothProgramsOnOneFile();
    void aPlanSavedMeanwhileIsAskedAbout();
    void useThePlansFiles();
    void useForAnalysisSavesThePlanFirst();
    void planJobsRunOnTheJobThread();
    void launchCommands();
    void openInRnadoStartsTheProgram();
    void groupRenamesWorkedOut();
    void rnadoActionsAreTheWorkflowCommands();
    void startWithABrokenFile();
    void runsWithoutBashSayWhere();
    void projectStepTypesAndOutsidePaths();
    void continueAction();
    void screenshots();

private:
    QTemporaryDir m_config;
};

void RnadoTests::initTestCase() {
    QVERIFY(m_config.isValid());
    qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
    qputenv("APPDATA", m_config.path().toUtf8());
    qputenv("MDBRIDGE_SHELL_ENV", "0");  // the scripts' environment is the test's own (WR-03)
}

// 0.0.11's chrome: header bar, menu, shortcuts, status bar with progress and Cancel, the planner's slot
void RnadoTests::layoutMenuAndShortcuts() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    for (const char* name : {"header.open", "header.save", "header.wizard", "header.pdb_tools", "header.builder",
                             "header.menu", "output", "progress", "status.cancel", "status.line", "planner"}) {
        QVERIFY2(w.findChild<QWidget*>(QString::fromLatin1(name)), name);
    }
    QStringList menu;
    for (QAction* a : w.mainMenu()->actions()) menu << (a->isSeparator() ? QStringLiteral("-") : a->text());
    QCOMPARE(menu, (QStringList{"New project", "Open project…", "Save", "Save as…", "Close project", "-", "Script wizard…",
                                "PDB clean-up…", "Structure builder…", "User step types…", "Continue…", "-", "Show the output log",
                                "Project log…", "-", "About RNAdo"}));
    const std::vector<std::pair<const char*, QKeySequence>> keys{
        {"new", QKeySequence(Qt::CTRL | Qt::Key_N)},
        {"open", QKeySequence(Qt::CTRL | Qt::Key_O)},
        {"save", QKeySequence(Qt::CTRL | Qt::Key_S)},
        {"save_as", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S)},
        {"wizard", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_W)},
    };
    for (const auto& [name, key] : keys) {
        QAction* a = w.action(QString::fromLatin1(name));
        QVERIFY2(a, name);
        QCOMPARE(a->shortcut(), key);
    }
    QCOMPARE(w.logPanel()->foldAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_L));
    QVERIFY(w.actions().contains(w.logPanel()->foldAction()));
    w.toggleLog();
    QVERIFY(!w.logPanel()->expanded());
    w.showLog();
    QVERIFY(w.logPanel()->expanded());
    QCOMPARE(w.findChild<QProgressBar*>(QStringLiteral("progress"))->format(), QStringLiteral("Idle"));
    QVERIFY(!w.action(QStringLiteral("cancel"))->isEnabled());
    QCOMPARE(w.windowTitle(), shown(f.project) + QStringLiteral("[*] - RNAdo"));
    QVERIFY(f.lines().front().startsWith(QStringLiteral("RNAdo ")));
    QCOMPARE(f.lines().back(), QStringLiteral("Opened project ") + shown(f.project));
    // the planner's slot holds W3-B's planner, its status line in the status bar
    QCOMPARE(w.plannerWidget()->objectName(), QStringLiteral("planner"));
    QVERIFY(!w.findChild<QWidget*>(QStringLiteral("planner.placeholder")));
    w.setStatusLine(QStringLiteral("3 steps, 2 connections"));
    QCOMPARE(w.statusLine()->text(), QStringLiteral("3 steps, 2 connections"));
    // the script wizard (W3-C) opens through the host, here replaced by a recording opener
    std::string opened = "-";
    w.setWizardOpener([&opened](const std::string& node) { opened = node; });
    w.host().openWizard("n3");
    QCOMPARE(opened, std::string("n3"));
    w.action(QStringLiteral("wizard"))->trigger();
    QCOMPARE(opened, std::string());
    // recent projects in the Open drop-down
    auto* openMenu = w.findChild<QMenu*>(QStringLiteral("menu.open"));
    QVERIFY(openMenu);
    QMetaObject::invokeMethod(openMenu, "aboutToShow");
    QVERIFY(openMenu->findChild<QAction*>(QStringLiteral("recent:0")));
    QCOMPARE(openMenu->findChild<QAction*>(QStringLiteral("recent:0"))->toolTip(), shown(f.project));
}

// RNAdo's Save writes only [workflow]: the file's analysis settings stay as the file has them
void RnadoTests::saveWritesOnlyThePlan() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    {  // another program changes the notes after RNAdo opened the file
        core::Project other = onDisk(f.project);
        other.notes = "the analysis window's";
        core::saveProject(f.project, other);
    }
    QVERIFY(!w.planChanged());
    w.document().edit("Add step", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n1", "hello")); });
    QVERIFY(w.planChanged());
    QVERIFY(w.isWindowModified());
    QVERIFY(w.saveProject());
    QVERIFY(!w.planChanged());
    QVERIFY(!w.isWindowModified());
    QVERIFY(!w.document().isModified());
    const core::Project saved = onDisk(f.project);
    QCOMPARE(noteText(saved, "n1"), std::string("hello"));
    QCOMPARE(saved.notes, std::string("the analysis window's"));  // taken, never overwritten
    QCOMPARE(w.document().project().notes, std::string("the analysis window's"));
    QVERIFY(f.lines().contains(QStringLiteral("Saved the plan to ") + shown(f.project)));
    QVERIFY(f.prompter.asked.isEmpty());
    // undo still undoes the plan edit
    QVERIFY(w.document().canUndo());
}

void RnadoTests::newCloseAndSaveAs() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    w.document().edit("Add step", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n1", "x")); });
    f.prompter.answers[QStringLiteral("unsaved")] = QStringLiteral("cancel");
    w.newProject();
    QCOMPARE(w.projectFile(), f.project);  // cancelled
    f.prompter.answers[QStringLiteral("unsaved")] = QStringLiteral("discard");
    w.closeProject();
    QVERIFY(w.projectFile().empty());
    QCOMPARE(f.lines().back(), QStringLiteral("Closed p.mdatk.toml: empty plan (unsaved)."));
    QCOMPARE(w.windowTitle(), QStringLiteral("unsaved project[*] - RNAdo"));
    // an unsaved plan: Save asks for a file and writes a complete project
    w.document().edit("Add step", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n2", "y")); });
    const fs::path target = f.dir / "new.mdatk.toml";
    const auto previous = app::forms::setFileDialogFunction(
        [&target](QWidget*, const app::forms::FileDialogRequest& request) {
            if (request.mode != app::forms::PathMode::SaveFile) return QStringList();
            return QStringList{qs(target)};
        });
    QVERIFY(w.saveProject());
    app::forms::setFileDialogFunction(previous);
    QCOMPARE(w.projectFile(), target);
    QCOMPARE(noteText(onDisk(target), "n2"), std::string("y"));
    QVERIFY(!w.planChanged());
    // the project log without a file / with one
    f.prompter.messages.clear();
    w.showProjectLog();
    QVERIFY(f.lines().contains(QStringLiteral("Nothing has been run in this project yet.")));
}

// 0.1.2 without_edit: a wizard filling in defaults leaves no unsaved change and no undo step
void RnadoTests::withoutEditLeavesNoUnsavedChange() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    QVERIFY(!w.document().canUndo());
    w.host().withoutEdit([&w] { w.document().edit("Defaults", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n1", "d")); }); });
    QCOMPARE(noteText(w.document().project(), "n1"), std::string("d"));
    QVERIFY(!w.planChanged());
    QVERIFY(!w.document().isModified());
    QVERIFY(!w.document().canUndo());
    // after a user's edit the change stays an edit of the plan, still without its own undo step
    w.document().edit("Mine", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n2", "m")); });
    w.host().withoutEdit([&w] { w.document().set("workflow.nodes.0.settings.text", std::string("d2")); });
    QVERIFY(w.planChanged());
    QCOMPARE(w.document().undoLabel(), std::string("Mine"));
}

// runScripts: one at a time through workflow::runJobs, every script line marked with its step,
// standard error apart, start / finished lines, the step log, onState / onFinished on the
// interface thread
void RnadoTests::runScriptsMarksEveryLine() {
    SKIP_WITHOUT_BASH();
    Fixture f;
    RnadoWindow& w = *f.rnado;
    app::tools::ScriptRunRequest request;
    request.jobs = {f.job(3, "first", "a.sh", "echo out1\necho err1 >&2\nsleep 0.1\necho ERROR: bad thing\n"),
                    f.job(4, "second", "b.sh", "echo two\n")};
    f.prompter.answers[QStringLiteral("run")] = QStringLiteral("run");
    std::vector<std::pair<std::string, workflow::JobState>> states;
    bool onUiThread = true;
    std::optional<app::tools::RunOutcome> outcome;
    QSignalSpy finished(&w, &RnadoWindow::scriptsFinished);
    w.logPanel()->setExpanded(false);
    QVERIFY(w.host().runScripts(
        request, nullptr,
        [&](const workflow::ScriptJob& job, workflow::JobState state) {
            onUiThread = onUiThread && QThread::currentThread() == qApp->thread();
            states.emplace_back(job.title, state);
        },
        [&](app::tools::RunOutcome o) {
            onUiThread = onUiThread && QThread::currentThread() == qApp->thread();
            outcome = o;
        }));
    QVERIFY(w.logPanel()->expanded());  // unfolds for a run
    QVERIFY(w.scriptsRunning());
    QVERIFY(w.host().scriptsRunning());
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 60000);
    QVERIFY(!w.scriptsRunning());
    QCOMPARE(outcome, std::optional<app::tools::RunOutcome>(app::tools::RunOutcome::Succeeded));
    QVERIFY(onUiThread);
    QCoreApplication::processEvents();
    QCOMPARE(states.size(), std::size_t{6});  // queued, running, ok for each
    QCOMPARE(states.back(), std::make_pair(std::string("second"), workflow::JobState::Ok));
    // the confirmation lists the scripts
    QCOMPARE(f.prompter.asked, QStringList{QStringLiteral("run:run")});
    QVERIFY(f.prompter.questions.back().detail.contains(QStringLiteral("• step 03 (first): a.sh")));
    QVERIFY(f.prompter.questions.back().detail.contains(QStringLiteral("Each run is logged in p.mdatk.toml.")));
    const QStringList lines = f.lines();
    for (const char* expected : {"==== step 03: first - bash a.sh", "[03] out1", "[03] err1", "[03] ERROR: bad thing",
                                 "==== step 03: first - finished (a.sh)", "==== step 04: second - bash b.sh", "[04] two",
                                 "==== step 04: second - finished (b.sh)", "Run finished: 2 script(s) ok, 0 waiting, 0 not started"}) {
        QVERIFY2(lines.contains(QString::fromUtf8(expected)), expected);
    }
    QCOMPARE(f.line(QStringLiteral("err1"))->kind, OutputLogPanel::Kind::Stderr);
    QCOMPARE(f.line(QStringLiteral("err1"))->step, std::optional<int>(3));
    QCOMPARE(f.line(QStringLiteral("out1"))->kind, OutputLogPanel::Kind::Out);
    QCOMPARE(f.line(QStringLiteral("==== step 04: second - finished (b.sh)"))->kind, OutputLogPanel::Kind::Status);
    QCOMPARE(f.line(QStringLiteral("==== step 04: second - finished (b.sh)"))->step, std::optional<int>(4));
    QVERIFY(f.prompter.messages.contains(QStringLiteral("info: Scripts finished | 2 script(s) finished")));
    // the step log: one entry per script, the output unmarked
    const core::Array log = core::readLog(f.project);
    QCOMPARE(log.size(), std::size_t{2});
    QCOMPARE(log[0].find("output")->stringOr(), std::string("out1\nerr1\nERROR: bad thing"));
    // the format of ERROR lines: bold red (0.1.2 Line.tag)
    const QTextDocument* doc = w.logPanel()->textView()->document();
    bool boldRed = false;
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        if (!b.text().endsWith(QStringLiteral("ERROR: bad thing"))) continue;
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (fragment.text().startsWith(QStringLiteral("ERROR")) && fragment.charFormat().fontWeight() == QFont::Bold) boldRed = true;
        }
    }
    QVERIFY(boldRed);
}

void RnadoTests::aFailedScriptAndTheStepsNotStarted() {
    SKIP_WITHOUT_BASH();
    Fixture f;
    RnadoWindow& w = *f.rnado;
    app::tools::ScriptRunRequest request;
    request.jobs = {f.job(1, "first", "a.sh", "echo fine\n"), f.job(2, "second", "b.sh", "echo broken >&2\nexit 3\n"),
                    f.job(3, "third", "c.sh", "touch never.txt\n")};
    f.prompter.answers[QStringLiteral("run")] = QStringLiteral("run");
    std::optional<app::tools::RunOutcome> outcome;
    QSignalSpy finished(&w, &RnadoWindow::scriptsFinished);
    QVERIFY(w.host().runScripts(request, nullptr, {}, [&](app::tools::RunOutcome o) { outcome = o; }));
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 60000);
    QCOMPARE(outcome, std::optional<app::tools::RunOutcome>(app::tools::RunOutcome::Failed));
    const QStringList lines = f.lines();
    for (const char* expected : {"==== step 02: second - failed (b.sh)", "==== step 03: third - not started (step 02 did not succeed)",
                                 "[02] ERROR: b.sh (step 02) exited with status 3", "Run stopped: b.sh (step 02) exited with status 3"}) {
        QVERIFY2(lines.contains(QString::fromUtf8(expected)), qPrintable(lines.join(QLatin1Char('\n'))));
    }
    QVERIFY(!fs::exists(f.dir / "never.txt"));
    QVERIFY(f.prompter.lastMessage().startsWith(QStringLiteral("error: Running generated scripts failed")));
}

void RnadoTests::confirmationAndRefusals() {
    SKIP_WITHOUT_BASH();
    Fixture f;
    RnadoWindow& w = *f.rnado;
    // nothing to run
    QVERIFY(!w.host().runScripts({}, nullptr));
    QCOMPARE(f.prompter.lastMessage(),
             QStringLiteral("error: No scripts to run | None of the selected steps has a script to run here."));
    // declined
    app::tools::ScriptRunRequest request;
    request.jobs = {f.job(5, "md", "main.sh", "echo main\n")};
    request.separate = {core::pathToUtf8(f.dir / "prod.sh")};
    request.withSeparate = {request.jobs[0], f.job(5, "md (production)", "prod.sh", "echo prod\n")};
    QVERIFY(!w.host().runScripts(request, nullptr));
    QCOMPARE(f.prompter.asked.back(), QStringLiteral("run:cancel"));
    const app::Question& q = f.prompter.questions.back();
    QCOMPARE(q.text, QStringLiteral("Run 1 generated script(s)?"));
    QVERIFY(q.detail.contains(QStringLiteral("1 script(s) marked 'run separately'")));
    QVERIFY(q.detail.contains(QStringLiteral("• prod.sh")));
    QCOMPARE(q.choices.size(), std::size_t{3});
    QCOMPARE(q.choices[1].first, QStringLiteral("run_separate"));
    // with the separate scripts
    f.prompter.answers[QStringLiteral("run")] = QStringLiteral("run_separate");
    QSignalSpy finished(&w, &RnadoWindow::scriptsFinished);
    QVERIFY(w.host().runScripts(request, nullptr));
    // a second run while one goes is refused
    QVERIFY(!w.host().runScripts(request, nullptr));
    QCOMPARE(f.prompter.lastMessage(),
             QStringLiteral("error: Scripts are still running | Wait for them to finish, or cancel them first."));
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 60000);
    QVERIFY(f.lines().contains(QStringLiteral("[05] prod")));
    // an unsaved project: the runs are not logged, and the confirmation says so
    f.prompter.answers[QStringLiteral("unsaved")] = QStringLiteral("discard");
    w.closeProject();
    f.prompter.answers[QStringLiteral("run")] = QStringLiteral("cancel");
    QVERIFY(!w.host().runScripts(request, nullptr));
    QVERIFY(f.prompter.questions.back().detail.contains(QStringLiteral("The project has not been saved, so the runs are not logged")));
}

// Cancel / stopScripts stop the running script (its process group); closing during a run asks first
void RnadoTests::cancelAndClosingDuringARun() {
    SKIP_WITHOUT_BASH();
    Fixture f;
    RnadoWindow& w = *f.rnado;
    app::tools::ScriptRunRequest request;
    request.jobs = {f.job(1, "slow", "slow.sh", "echo started\nsleep 60\n"), f.job(2, "after", "after.sh", "echo after\n")};
    f.prompter.answers[QStringLiteral("run")] = QStringLiteral("run");
    std::optional<app::tools::RunOutcome> outcome;
    QSignalSpy finished(&w, &RnadoWindow::scriptsFinished);
    QVERIFY(w.host().runScripts(request, nullptr, {}, [&](app::tools::RunOutcome o) { outcome = o; }));
    QTRY_VERIFY_WITH_TIMEOUT(f.lines().contains(QStringLiteral("[01] started")), 30000);
    QVERIFY(w.action(QStringLiteral("cancel"))->isEnabled());
    QElapsedTimer clock;
    clock.start();
    w.host().stopScripts();
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 30000);
    QVERIFY(clock.elapsed() < 15000);
    QCOMPARE(outcome, std::optional<app::tools::RunOutcome>(app::tools::RunOutcome::Cancelled));
    const QStringList lines = f.lines();
    QVERIFY(lines.contains(QStringLiteral("==== step 01: slow - cancelled (slow.sh)")));
    QVERIFY(lines.contains(QStringLiteral("==== step 02: after - not started (the run was cancelled)")));
    QVERIFY(lines.contains(QStringLiteral("Stopping every running script …")));
    QCOMPARE(core::readLog(f.project).back().find("status")->stringOr(), std::string("cancelled"));
    // closing during a run: "Cancel" keeps the window and the run, "Stop them and close" stops them
    QSignalSpy again(&w, &RnadoWindow::scriptsFinished);
    QVERIFY(w.host().runScripts(request, nullptr));
    QTRY_VERIFY_WITH_TIMEOUT(f.lines().count(QStringLiteral("[01] started")) == 2, 30000);
    f.prompter.answers[QStringLiteral("running")] = QStringLiteral("cancel");
    QVERIFY(!w.close());
    QVERIFY(w.scriptsRunning());
    QCOMPARE(f.prompter.asked.back(), QStringLiteral("running:cancel"));
    QCOMPARE(f.prompter.questions.back().detail, QStringLiteral("Closing RNAdo stops them."));
    f.prompter.answers[QStringLiteral("running")] = QStringLiteral("stop");
    QVERIFY(w.close());
    QVERIFY(!w.scriptsRunning());
    QCOMPARE(again.size(), 1);
}

// 0.1.2 logpanel: Step filters, Last run shows the selected step's stored log
void RnadoTests::logPanelStepFilterAndLastRun() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    OutputLogPanel& log = *w.logPanel();
    log.clear();
    log.feedScript(QStringLiteral("==== step 01: a - bash a.sh"));
    log.feedScript(QStringLiteral("[01] one"));
    log.feedScript(QStringLiteral("[02] two"), true);
    log.feed(QStringLiteral("a message"));
    log.flush();
    QCOMPARE(log.records().size(), std::size_t{4});
    QCOMPARE(log.stepBox()->count(), 3);  // All steps, step 01, step 02 (seen in the output)
    log.setFilter(2);
    QCOMPARE(log.text(), QStringLiteral("[02] two\n"));
    QCOMPARE(log.subtitle()->text(), QStringLiteral("step 02: 1 line(s) of 4"));
    log.setFilter(std::nullopt);
    QCOMPARE(log.shownLines(), 4);
    // the plan's steps with their titles are offered
    w.document().edit("Add", [](core::Project& p) {
        core::PlanNode n;
        n.id = "n1";
        n.tool = "amber-build";
        n.step = 7;
        p.workflow.nodes.push_back(n);
    });
    QVERIFY(log.stepBox()->findData(QStringLiteral("07")) >= 0);
    // Last run: the step log's entry
    QVERIFY(!log.storedAction()->isEnabled());
    core::logged(f.project, "07", "Amber · system build", {}, [](core::LogEntry& entry) {
        entry.command = "bash build.sh";
        entry.folder = "/plan/07";
        entry.output = "built it";
        entry.summary = "exit status 0";
    });
    log.selectStep(7, QStringLiteral("Amber · system build"));
    QVERIFY(log.storedAction()->isEnabled());
    log.setShowStored(true);
    const QString text = log.text();
    QVERIFY2(text.startsWith(QStringLiteral("Step 07 · Amber · system build · ok · started ")), qPrintable(text));
    QVERIFY(text.contains(QStringLiteral("$ bash build.sh   (in /plan/07)")));
    QVERIFY(text.contains(QStringLiteral("\nbuilt it\n")));
    QCOMPARE(log.subtitle()->text(), QStringLiteral("last run of step 07 · Amber · system build"));
    QVERIFY(!log.stepBox()->isEnabled());
    log.selectStep(3);
    QCOMPARE(log.text(), QStringLiteral("Step 03 has no stored run in the project's step log yet.\n"));
    log.selectStep(std::nullopt);  // back to the live lines
    QVERIFY(!log.showingStored());
    QCOMPARE(log.shownLines(), 4);
    // save and clear
    const fs::path saved = f.dir / "out.txt";
    QCOMPARE(log.saveAs(qs(saved)), qs(saved));
    log.clear();
    QCOMPARE(log.records().size(), std::size_t{0});
}

// a flood of 10^6 lines from a thread: bounded batches, a note per step of the lines skipped, the
// event loop never stalls
void RnadoTests::logPanelStaysBounded() {
    OutputLogPanel log;
    log.resize(800, 400);
    log.show();
    QVERIFY(QTest::qWaitForWindowExposed(&log));
    std::atomic<bool> done{false};
    const auto sink = log.scriptSink();
    std::thread writer([&done, sink] {
        for (int i = 0; i < 1000000; ++i) sink(QStringLiteral("[03] line %1").arg(i));
        done = true;
    });
    std::size_t largest = 0;
    QTimer watch;
    connect(&watch, &QTimer::timeout, this, [&] { largest = std::max(largest, log.records().size()); });
    watch.start(1);
    const double stall = longestStallSeconds([&done] { return !done.load(); });
    writer.join();
    log.flush();
    qInfo("10^6 lines into the output log: longest stall %.3f s, at most %zu lines kept", stall, largest);
    // about 0.1 s here alone; a marked line is two fragments (the grey mark, the text), twice the
    // work of jobs::LogView's lines (0.2 s there), and loaded test machines need the margin
    QVERIFY2(stall < 0.3 * mdbridge::test::timeScale(), qPrintable(QString::number(stall)));
    QVERIFY(largest <= static_cast<std::size_t>(OutputLogPanel::MaxLines));
    QVERIFY(log.shownLines() <= OutputLogPanel::MaxLines);
    QCOMPARE(log.records().back().text, QStringLiteral("line 999999"));
    bool note = false;
    for (const OutputLogPanel::Line& l : log.records()) {
        note = note || (l.mark == QStringLiteral("[03] ") && l.text.contains(QStringLiteral("line(s) not shown")));
    }
    QVERIFY(note);
}

// MDATK 0.0.11's review: `seq 1 1000000` run from RNAdo cannot stall the window, and Cancel is handled
void RnadoTests::aMillionLinesFromAScript() {
    SKIP_WITHOUT_BASH();
    Fixture f;
    RnadoWindow& w = *f.rnado;
    app::tools::ScriptRunRequest request;
    request.jobs = {f.job(1, "chatty", "seq.sh", "seq 1 1000000\n")};
    f.prompter.answers[QStringLiteral("run")] = QStringLiteral("run");
    QSignalSpy finished(&w, &RnadoWindow::scriptsFinished);
    QElapsedTimer clock;
    clock.start();
    QVERIFY(w.host().runScripts(request, nullptr));
    const double stall = longestStallSeconds([&finished] { return finished.isEmpty(); });
    qInfo("seq 1 1000000 from RNAdo: %.2f s, longest stall %.3f s", static_cast<double>(clock.elapsed()) / 1000.0, stall);
    QCOMPARE(finished.size(), 1);
    QVERIFY2(stall < 0.3 * mdbridge::test::timeScale(), qPrintable(QString::number(stall)));
    w.logPanel()->flush();
    QVERIFY(w.logPanel()->records().size() <= static_cast<std::size_t>(OutputLogPanel::MaxLines));
    QVERIFY(f.lines().contains(QStringLiteral("[01] 1000000")));
}

// The plan's acceptance: both programs on one file in one process keep each other's changes
void RnadoTests::bothProgramsOnOneFile() {
    Fixture f;
    RnadoWindow& rnado = *f.rnado;
    app::MainWindow analysis(mdbridge::render::Renderer::Software);
    analysis.setPrompter(&f.prompter);
    analysis.show();
    QVERIFY(analysis.openPath(f.project, false));
    QCOMPARE(namesOf(analysis.document().project()), (std::vector<std::string>{"Aptamer", "Target"}));

    // RNAdo saves a plan: only [workflow]; the analysis window, with an unsaved edit, takes it over
    rnado.document().edit("Add", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n1", "see group:Aptamer")); });
    QVERIFY(rnado.saveProject());
    analysis.document().set("notes", std::string("analysis notes"));
    analysis.checkDisk();
    QVERIFY(!analysis.externalChangeShown());
    QCOMPARE(noteText(analysis.document().project(), "n1"), std::string("see group:Aptamer"));
    QVERIFY(analysis.document().isModified());  // the notes, not the plan taken over

    // RNAdo saves again before the analysis window looks; the analysis window renames a group and saves:
    // its notes and rename, RNAdo's newest plan with the rename replayed on it, under one lock
    rnado.document().edit("Add", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n2", "group:Aptamer too")); });
    QVERIFY(rnado.saveProject());
    analysis.document().renameGroup("Aptamer", "Apt");
    QVERIFY(analysis.save());
    core::Project disk = onDisk(f.project);
    QCOMPARE(disk.notes, std::string("analysis notes"));
    QCOMPARE(namesOf(disk), (std::vector<std::string>{"Apt", "Target"}));
    QCOMPARE(noteText(disk, "n1"), std::string("see group:Apt"));
    QCOMPARE(noteText(disk, "n2"), std::string("group:Apt too"));

    // RNAdo notices: takes the analysis settings, its plan without unsaved edits reloaded; no bar
    rnado.checkDisk();
    QVERIFY(!rnado.changeBarShown());
    QVERIFY(!rnado.planChanged());
    QCOMPARE(rnado.document().project().notes, std::string("analysis notes"));
    QCOMPARE(noteText(rnado.document().project(), "n2"), std::string("group:Apt too"));

    // both edit at once: RNAdo's unsaved plan follows the analysis window's rename, no conflict
    rnado.document().edit("Add", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n3", "on group:Target")); });
    analysis.document().renameGroup("Target", "Tgt");
    analysis.document().set("notes", std::string("analysis notes 2"));
    QVERIFY(analysis.save());
    rnado.checkDisk();
    QVERIFY(!rnado.changeBarShown());
    QVERIFY(rnado.planChanged());
    QCOMPARE(noteText(rnado.document().project(), "n3"), std::string("on group:Tgt"));
    QVERIFY(rnado.saveProject());
    QVERIFY(f.prompter.asked.isEmpty());  // nothing to ask: a plan changed only by renames is no conflict
    disk = onDisk(f.project);
    QCOMPARE(noteText(disk, "n3"), std::string("on group:Tgt"));
    QCOMPARE(disk.notes, std::string("analysis notes 2"));
    QCOMPARE(namesOf(disk), (std::vector<std::string>{"Apt", "Tgt"}));

    // the analysis window takes RNAdo's newest plan; saving without edits writes nothing older back
    analysis.checkDisk();
    QCOMPARE(noteText(analysis.document().project(), "n3"), std::string("on group:Tgt"));
    QVERIFY(!analysis.document().isModified());
    QVERIFY(analysis.save());
    QCOMPARE(noteText(onDisk(f.project), "n3"), std::string("on group:Tgt"));
    // undo in the analysis window does not bring RNAdo's old plan back
    while (analysis.document().canUndo()) analysis.document().undo();
    QCOMPARE(noteText(analysis.document().project(), "n3"), std::string("on group:Tgt"));
    analysis.setPrompter(nullptr);
}

// RNAdo with unsaved plan edits when another program saved a different plan: the bar, then Save asks
void RnadoTests::aPlanSavedMeanwhileIsAskedAbout() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    w.document().edit("Add", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("mine", "mine")); });
    core::editProjectWorkflow(f.project, [](core::WorkflowParams& wf) { wf.nodes.push_back(noteNode("theirs", "theirs")); });
    w.checkDisk();
    QVERIFY(w.changeBarShown());
    QVERIFY(w.changeBarText().startsWith(QStringLiteral("Another program saved a different plan in p.mdatk.toml.")));
    // Save asks: Cancel saves nothing
    f.prompter.answers[QStringLiteral("plan_changed")] = QStringLiteral("cancel");
    QVERIFY(!w.saveProject());
    QCOMPARE(noteText(onDisk(f.project), "theirs"), std::string("theirs"));
    // Replace with mine
    f.prompter.answers[QStringLiteral("plan_changed")] = QStringLiteral("replace");
    QVERIFY(w.saveProject());
    QCOMPARE(noteText(onDisk(f.project), "mine"), std::string("mine"));
    QCOMPARE(noteText(onDisk(f.project), "theirs"), std::string("<none>"));
    QVERIFY(!w.changeBarShown());
    // their plan again; Keep mine makes it the base: saving replaces it without asking
    w.document().edit("Edit", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("mine2", "m2")); });
    core::editProjectWorkflow(f.project, [](core::WorkflowParams& wf) { wf.nodes.push_back(noteNode("theirs2", "t2")); });
    w.checkDisk();
    QVERIFY(w.changeBarShown());
    w.keepMyPlan();
    QVERIFY(!w.changeBarShown());
    const qsizetype asked = f.prompter.asked.size();
    QVERIFY(w.saveProject());
    QCOMPARE(f.prompter.asked.size(), asked);
    QCOMPARE(noteText(onDisk(f.project), "theirs2"), std::string("<none>"));
    // without unsaved edits a newer plan is simply reloaded
    core::editProjectWorkflow(f.project, [](core::WorkflowParams& wf) { wf.nodes.push_back(noteNode("theirs3", "t3")); });
    w.checkDisk();
    QVERIFY(!w.changeBarShown());
    QCOMPARE(noteText(w.document().project(), "theirs3"), std::string("t3"));
    QVERIFY(f.lines().back().startsWith(QStringLiteral("Reloaded the plan: another program saved")));
    // Reload it on the bar
    w.document().edit("Edit", [](core::Project& p) { p.workflow.nodes.clear(); });
    core::editProjectWorkflow(f.project, [](core::WorkflowParams& wf) { wf.nodes.push_back(noteNode("theirs4", "t4")); });
    w.checkDisk();
    QVERIFY(w.changeBarShown());
    w.reloadPlanFromDisk();
    QVERIFY(!w.changeBarShown());
    QVERIFY(!w.planChanged());
    QCOMPARE(noteText(w.document().project(), "theirs4"), std::string("t4"));
}

// The analysis window's *Use the plan's files*: the analysis step's inputs from the plan RNAdo saved
void RnadoTests::useThePlansFiles() {
    Fixture f;
    const std::string top = core::pathToUtf8(f.dir / "sys.parm7");
    const std::string traj = core::pathToUtf8(f.dir / "md.nc");
    writeFile(f.dir / "sys.parm7", "x");
    app::MainWindow analysis(mdbridge::render::Renderer::Software);
    analysis.setPrompter(&f.prompter);
    QVERIFY(analysis.openPath(f.project, false));
    QVERIFY(!analysis.usePlanInputs());
    QCOMPARE(f.prompter.lastMessage().section(QLatin1Char('|'), 0, 0).trimmed(),
             QStringLiteral("error: The plan has no MDBridge analysis step"));
    // RNAdo saves a plan with an analysis step fed by two existing files
    f.rnado->document().edit("Plan", [&](core::Project& p) {
        core::PlanNode a;
        a.id = "n1";
        a.tool = "input-file";
        a.settings = core::Table{{"path", top}, {"kind", std::string("parm7")}};
        core::PlanNode b;
        b.id = "n2";
        b.tool = "input-file";
        b.step = 2;
        b.settings = core::Table{{"path", traj}, {"kind", std::string("nc")}};
        core::PlanNode m;
        m.id = "n3";
        m.tool = "mdatk";
        m.step = 3;
        p.workflow.nodes = {a, b, m};
        p.workflow.edges = {core::PlanEdge{"n1", "file", "n3", "topology", {}}, core::PlanEdge{"n2", "file", "n3", "trajectory", {}}};
    });
    QVERIFY(f.rnado->saveProject());
    // the input page's button and the RNAdo menu's entry
    auto* input = analysis.findChild<app::pages::InputPage*>();
    QVERIFY(input && input->usePlanFilesButton());
    input->usePlanFilesButton()->click();
    QCOMPARE(analysis.document().project().inputs.topology, std::string("sys.parm7"));  // relative inside the project (FW-08)
    QCOMPARE(analysis.document().project().inputs.trajectories, std::vector<std::string>{"md.nc"});
    QVERIFY(analysis.document().project().cleaning.enabled);
    analysis.logView()->flush();
    QVERIFY(analysis.logView()->text().contains(
        QStringLiteral("Analysis inputs from the plan: %1 + 1 trajectory file(s) (not created yet - run the plan's scripts first)")
            .arg(shown(core::pathFromUtf8(top)))));
    QCOMPARE(analysis.document().undoLabel(), std::string("Use the plan's files"));
    // several analysis steps: asked which
    f.rnado->document().edit("Second", [](core::Project& p) {
        core::PlanNode m;
        m.id = "n4";
        m.tool = "mdatk";
        m.step = 4;
        p.workflow.nodes.push_back(m);
    });
    QVERIFY(f.rnado->saveProject());
    f.prompter.answers[QStringLiteral("analysis_step")] = QStringLiteral("cancel");
    QVERIFY(!analysis.usePlanInputs());
    QCOMPARE(f.prompter.questions.back().choices.size(), std::size_t{3});
    f.prompter.answers[QStringLiteral("analysis_step")] = QStringLiteral("n4");
    QVERIFY(!analysis.usePlanInputs());  // n4 has no topology
    QVERIFY(f.prompter.lastMessage().startsWith(QStringLiteral("error: No topology")));
    f.prompter.answers[QStringLiteral("analysis_step")] = QStringLiteral("n3");
    QVERIFY(analysis.action(QStringLiteral("use_plan_files")));
    analysis.action(QStringLiteral("use_plan_files"))->trigger();
    QCOMPARE(f.prompter.asked.back(), QStringLiteral("analysis_step:n3"));
    analysis.setPrompter(nullptr);
}

// RNAdo's useForAnalysis saves the plan first (asking), then says how to take the files
void RnadoTests::useForAnalysisSavesThePlanFirst() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    w.document().edit("Add", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n1", "x")); });
    w.host().useForAnalysis("/data/sys.parm7", {"/data/a.nc", "/data/b.nc"}, true);
    QCOMPARE(f.prompter.asked.back(), QStringLiteral("save_for_analysis:cancel"));
    QVERIFY(w.planChanged());
    f.prompter.answers[QStringLiteral("save_for_analysis")] = QStringLiteral("save");
    w.host().useForAnalysis("/data/sys.parm7", {"/data/a.nc", "/data/b.nc"}, true);
    QVERIFY(!w.planChanged());
    const QString message = f.prompter.lastMessage();
    QVERIFY2(message.startsWith(QStringLiteral("info: Files for the MDBridge analysis | Topology: ")), qPrintable(message));
    QVERIFY(message.contains(QStringLiteral("Trajectories: 2 file(s)\nCleaning with cpptraj: on")));
    QVERIFY(message.contains(QStringLiteral("(mdbridge gui p.mdatk.toml) choose Input & cleaning → 'Use the plan's files'")));
}

// plans whose generators look compounds up run on the host's job thread, the limits' Cancel the job's
void RnadoTests::planJobsRunOnTheJobThread() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    const core::Reporter reporter;
    const workflow::PlanOptions options = app::rnado::planOptions(w.document().resolvedProject(), reporter);
    QCOMPARE(options.limits.cancel, reporter.cancelFlag());
    QCOMPARE(options.generators, &app::rnado::programGenerators());
    QCOMPARE(options.root, core::workflowDir(w.document().resolvedProject()));
    w.document().edit("Add", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n1", "x")); });
    std::atomic<bool> onWorker{false};
    std::atomic<bool> cancelWired{false};
    std::optional<std::size_t> steps;
    QSignalSpy finished(&w.jobRunner(), &app::jobs::JobRunner::finished);
    QVERIFY(app::rnado::runPlanJob(
        w.host(), QStringLiteral("Checking the plan"), w.document().resolvedProject(),
        [&](workflow::Plan& plan, const core::Reporter& r) {
            onWorker = QThread::currentThread() != qApp->thread();
            cancelWired = r.cancelFlag() != nullptr && !r.cancelled();
            return plan.stepIds().size();
        },
        [&](std::size_t n) { steps = n; }));
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 30000);
    QVERIFY(onWorker);
    QVERIFY(cancelWired);
    QCOMPARE(steps, std::optional<std::size_t>(1));
}

// 0.1.2 launch.py: how RNAdo is started from the analysis window
void RnadoTests::launchCommands() {
    using app::rnado::LaunchEnvironment;
    using app::rnado::LaunchMode;
    LaunchEnvironment e;
    e.executable = "/opt/mdbridge/bin/mdbridge";
    QCOMPARE(app::rnado::launchMode(e), LaunchMode::Program);
    e.appimage = "/home/u/MDBridge.AppImage";
    e.appdir = "/tmp/.mount_MDBxyz";
    QCOMPARE(app::rnado::launchMode(e), LaunchMode::Program);  // a terminal started from another AppImage
    e.executable = "/tmp/.mount_MDBxyz/usr/bin/mdbridge";
    QCOMPARE(app::rnado::launchMode(e), LaunchMode::AppImage);
    e.extractAndRun = true;
    QCOMPARE(app::rnado::launchMode(e), LaunchMode::AppImageExtracted);
    e.extractAndRun = false;
    e.appdirMounted = false;
    QCOMPARE(app::rnado::launchMode(e), LaunchMode::AppImageExtracted);

    const fs::path project = "/data/p.mdatk.toml";
    auto c = app::rnado::rnadoCommand(project, "wizard", LaunchMode::AppImage, e);
    QCOMPARE(c.argv, (std::vector<std::string>{"/home/u/MDBridge.AppImage", "rnado", core::pathToUtf8(fs::absolute(project)), "--open", "wizard"}));
    const auto value = [](const app::rnado::LaunchCommand& command, const std::string& name) {
        for (const auto& [n, v] : command.environment) {
            if (n == name) return std::optional<std::string>(v);
        }
        return std::optional<std::string>();
    };
    QCOMPARE(value(c, "APPIMAGE_EXTRACT_AND_RUN"), std::optional<std::string>());
    c = app::rnado::rnadoCommand(project, {}, LaunchMode::AppImageExtracted, e);
    QCOMPARE(value(c, "APPIMAGE_EXTRACT_AND_RUN"), std::optional<std::string>("1"));
    QCOMPARE(value(c, "NO_CLEANUP"), std::optional<std::string>("1"));
    c = app::rnado::rnadoCommand({}, "builder", LaunchMode::Program, e);
#ifdef _WIN32
    QCOMPARE(c.argv.front(), core::pathToUtf8(fs::path(e.executable).parent_path() / "rnado-gui.exe"));
#else
    QCOMPARE(c.argv, (std::vector<std::string>{e.executable, "rnado", "--open", "builder"}));
#endif
    QVERIFY_THROWS_EXCEPTION(std::invalid_argument, app::rnado::rnadoCommand(project, "planner", LaunchMode::Program, e));
    c.argv = {"/a b/x", "it's"};
    QCOMPARE(QString::fromStdString(c.text()), QStringLiteral("'/a b/x' 'it'\"'\"'s'"));
}

// *Open in RNAdo…* with a stand-in RNAdo program: saves first (asking), starts it on the file, the start
// watched (an early error status is shown instead of "Started RNAdo")
void RnadoTests::openInRnadoStartsTheProgram() {
#ifdef _WIN32
    QSKIP("the stand-in RNAdo is a shell script");
#else
    Fixture f;
    const fs::path args = f.dir / "args.txt";
    const fs::path good = f.dir / "fake-rnado";
    writeFile(good, "#!/bin/sh\nprintf '%s\\n' \"$@\" > \"" + core::pathToUtf8(args) + "\"\n"
                    "echo \"qpa=${QT_QPA_PLATFORM-unset}\" >> \"" + core::pathToUtf8(args) + "\"\nsleep 6\n");
    fs::permissions(good, fs::perms::owner_all, fs::perm_options::add);
    const fs::path bad = f.dir / "broken-rnado";
    writeFile(bad, "#!/bin/sh\nexit 3\n");
    fs::permissions(bad, fs::perms::owner_all, fs::perm_options::add);

    app::MainWindow analysis(mdbridge::render::Renderer::Software);
    analysis.setPrompter(&f.prompter);
    QVERIFY(analysis.openPath(f.project, false));
    analysis.document().set("notes", std::string("unsaved"));
    app::rnado::setRnadoProgramForTests({core::pathToUtf8(good)});
    // unsaved changes: asked first; Cancel starts nothing
    QVERIFY(!analysis.openInRnado(QStringLiteral("wizard")));
    QCOMPARE(f.prompter.asked.back(), QStringLiteral("rnado_save:cancel"));
    f.prompter.answers[QStringLiteral("rnado_save")] = QStringLiteral("save");
    analysis.action(QStringLiteral("rnado_wizard"))->trigger();
    QVERIFY(!analysis.document().isModified());
    QCOMPARE(onDisk(f.project).notes, std::string("unsaved"));
    QTRY_VERIFY_WITH_TIMEOUT(fs::exists(args), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(analysis.statusBar()->currentMessage().startsWith(QStringLiteral("Started RNAdo")), 10000);
    std::ifstream in(args);
    std::stringstream text;
    text << in.rdbuf();
    QCOMPARE(QString::fromStdString(text.str()),
             qs(fs::absolute(f.project)) + QStringLiteral("\n--open\nwizard\nqpa=") +
                 QString::fromLocal8Bit(qgetenv("QT_QPA_PLATFORM").isNull() ? QByteArray("unset") : qgetenv("QT_QPA_PLATFORM")) +
                 QStringLiteral("\n"));
    analysis.logView()->flush();
    QVERIFY(analysis.logView()->text().contains(QStringLiteral("Started RNAdo (the script wizard) on ") + shown(f.project)));
    // a program that ends with an error status at once: the error instead of "Started RNAdo"
    app::rnado::setRnadoProgramForTests({core::pathToUtf8(bad)});
    QVERIFY(analysis.openInRnado());
    QTRY_VERIFY_WITH_TIMEOUT(f.prompter.lastMessage().startsWith(QStringLiteral("error: RNAdo did not start")), 10000);
    QVERIFY(f.prompter.lastMessage().contains(QStringLiteral("(exit status 3)")));
    QCOMPARE(analysis.statusBar()->currentMessage(), QStringLiteral("RNAdo did not start"));
    // a program that cannot start at all
    app::rnado::setRnadoProgramForTests({core::pathToUtf8(f.dir / "missing")});
    QVERIFY(!analysis.openInRnado());
    QVERIFY(f.prompter.lastMessage().startsWith(QStringLiteral("error: Could not start RNAdo")));
    app::rnado::setRnadoProgramForTests({});
    analysis.setPrompter(nullptr);
#endif
}

// 0.1.2 group_renames: what another program renamed, worked out from the groups before and after
void RnadoTests::groupRenamesWorkedOut() {
    using app::coedit::groupRenames;
    const auto g = [](const char* name, const char* residues) {
        core::ResidueGroup r;
        r.name = name;
        r.residues = residues;
        return r;
    };
    // renamed in place (same residues)
    auto r = groupRenames({g("A", "1-5"), g("B", "6-9")}, {g("A2", "1-5"), g("B", "6-9")});
    QCOMPARE(r.size(), std::size_t{1});
    QCOMPARE(r[0], (app::coedit::GroupRename{"A", "A2", {"A", "B"}}));
    // renamed in its row with other residues
    r = groupRenames({g("A", "1-5"), g("B", "6-9")}, {g("X", "1-7"), g("B", "6-9")});
    QCOMPARE(r.size(), std::size_t{1});
    QCOMPARE(r[0].to, std::string("X"));
    // removed and another added at the end: no rename
    r = groupRenames({g("A", "1-5"), g("B", "6-9")}, {g("B", "6-9"), g("C", "10-12")});
    QVERIFY(r.empty());
    // two renames in a row
    r = groupRenames({g("A", "1-5"), g("B", "6-9")}, {g("A1", "1-5"), g("B1", "6-9")});
    QCOMPARE(r.size(), std::size_t{2});
    QCOMPARE(r[1], (app::coedit::GroupRename{"B", "B1", {"A1", "B"}}));
    core::WorkflowParams wf;
    wf.nodes.push_back(noteNode("n", "group:A and group:B"));
    const core::WorkflowParams renamed = app::coedit::renamedWorkflow(wf, r);
    core::Project p;
    p.workflow = renamed;
    QCOMPARE(noteText(p, "n"), std::string("group:A1 and group:B1"));
}

// `mdbridge rnado ACTION ...` is `mdbridge workflow ACTION ...`: the same code, the same output
void RnadoTests::rnadoActionsAreTheWorkflowCommands() {
#ifdef _WIN32
    // cliMain parses the process's own command line on Windows (CLI11's ensure_utf8 reads it in UTF-16),
    // so the arguments cannot be given in-process; the rewrite is the same code on every platform
    QSKIP("cliMain reads this process's own command line on Windows");
#endif
    QTemporaryDir tmp;
    const fs::path project = core::pathFromUtf8(tmp.path().toStdString()) / "p.mdatk.toml";
    fs::copy_file(kData / "projects/default.mdatk.toml", project);
    const auto run = [](std::vector<std::string> args) {
        std::vector<char*> argv;
        for (std::string& a : args) argv.push_back(a.data());
        std::ostringstream out;
        std::streambuf* previous = std::cout.rdbuf(out.rdbuf());
        const int code = app::cliMain(static_cast<int>(argv.size()), argv.data());
        std::cout.rdbuf(previous);
        return std::make_pair(code, out.str());
    };
    for (const std::vector<std::string>& tail :
         {std::vector<std::string>{"tools"}, {"tools", "amber-md"}, {"check", "-p", core::pathToUtf8(project)},
          {"template"}}) {
        std::vector<std::string> viaRnado{"mdbridge", "rnado"};
        std::vector<std::string> viaWorkflow{"mdbridge", "workflow"};
        viaRnado.insert(viaRnado.end(), tail.begin(), tail.end());
        viaWorkflow.insert(viaWorkflow.end(), tail.begin(), tail.end());
        const auto [codeR, textR] = run(viaRnado);
        const auto [codeW, textW] = run(viaWorkflow);
        QCOMPARE(codeR, codeW);
        QCOMPARE(QString::fromStdString(textR), QString::fromStdString(textW));
        QVERIFY2(!textW.empty(), tail.front().c_str());
    }
}

// `rnado PROJECT` with a file that does not load: MDATK's stderr line, the log says it (no terminal
// shows stderr when started from the applications menu), an empty unsaved plan
void RnadoTests::startWithABrokenFile() {
    Answers prompter;
    RnadoWindow w;
    w.setPrompter(&prompter);
    const fs::path broken = kData / "projects/broken.mdatk.toml";
    QVERIFY(!w.startWith(broken));
    QCOMPARE(prompter.stderrLines.size(), 1);
    QVERIFY(prompter.stderrLines.front().startsWith(QStringLiteral("warning: could not load ")));
    w.logPanel()->flush();
    QVERIFY(w.logPanel()->text().contains(QStringLiteral("This is an empty, unsaved plan instead.")));
    QVERIFY(w.projectFile().empty());
    QVERIFY(prompter.messages.isEmpty());
    w.setPrompter(nullptr);
}

// RNAdo's window and its output log after a run, for review (artifacts; also at 150 % and 200 %:
// ctest gui.rnado.scale150 / scale200)
// W3-D wired into RNAdo: a project's own step types (its steps/ directory) are loaded when it opens and
// listed by the planner, and dropped when another project opens (US-01); a project opened from another
// place (its file is not where it was last saved, or it has no record of that: written by MDATK) with a
// path outside its directory is asked about first (US-04, owner decision 7).
void RnadoTests::projectStepTypesAndOutsidePaths() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    QVERIFY(w.stepTypes().findType("example-rmsd") == nullptr);
    QTemporaryDir otherTmp, elsewhereTmp;
    const fs::path other = core::pathFromUtf8(otherTmp.path().toStdString());
    const std::string elsewhere = core::pathFromUtf8(elsewhereTmp.path().toStdString()).generic_string();
    fs::create_directories(other / "steps");
    fs::copy_file(fs::path(MDBRIDGE_SOURCE_DIR) / "docs" / "user-steps" / "example-rmsd.lua",
                  other / "steps" / "example-rmsd.lua");
    std::ifstream in(kData / "projects/default.mdatk.toml", std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::string from = "out_dir = \"MDATK_output\"";
    QVERIFY(text.find(from) != std::string::npos);
    text.replace(text.find(from), from.size(), "out_dir = \"" + elsewhere + "/out\"");
    const fs::path project = other / "q.mdatk.toml";
    writeFile(project, text);

    f.prompter.answers[QStringLiteral("outside-paths")] = QStringLiteral("accept");
    QVERIFY(w.openPath(project));
    QVERIFY2(f.prompter.asked.contains(QStringLiteral("outside-paths:accept")), qPrintable(f.prompter.asked.join(", ")));
    QVERIFY(f.prompter.questions.back().detail.contains(shown(core::pathFromUtf8(elsewhere + "/out"))));
    QVERIFY(w.stepTypes().findType("example-rmsd") != nullptr);
    QVERIFY(w.host().stepTypes().findType("example-rmsd") != nullptr);
    auto* planner = qobject_cast<app::workflow_gui::PlannerWidget*>(w.plannerWidget());
    QVERIFY(planner);
    bool listed = false;
    for (const auto& [category, types] : planner->typesByCategory()) {
        for (const core::StepType* t : types) listed = listed || t->name == "example-rmsd";
    }
    QVERIFY(listed);

    // not saved yet: opened again, it is still from another place (no record of where it was saved)
    f.prompter.asked.clear();
    QVERIFY(w.openPath(f.project));
    QVERIFY(w.stepTypes().findType("example-rmsd") == nullptr);
    QVERIFY(w.openPath(project));
    QVERIFY(f.prompter.asked.contains(QStringLiteral("outside-paths:accept")));
    // saved here: opened again, no question; another project drops the step type
    QVERIFY(core::recordedSavedPath(project) == std::nullopt);
    QVERIFY(w.saveProject());
    QCOMPARE(QString::fromStdString(core::recordedSavedPath(project).value_or("")),
             QString::fromStdString(fs::absolute(project).lexically_normal().generic_string()));
    f.prompter.asked.clear();
    QVERIFY(w.openPath(f.project));
    QVERIFY(w.openPath(project));
    QVERIFY2(!f.prompter.asked.contains(QStringLiteral("outside-paths:accept")), qPrintable(f.prompter.asked.join(", ")));
    QVERIFY(w.stepTypes().findType("example-rmsd") != nullptr);
    // a copy in another directory: asked again
    const fs::path copy = other / "copy" / "q.mdatk.toml";
    fs::create_directories(copy.parent_path());
    fs::create_directories(copy.parent_path() / "steps");
    fs::copy_file(project, copy);
    QVERIFY(w.openPath(copy));
    QVERIFY(f.prompter.asked.contains(QStringLiteral("outside-paths:accept")));
    w.newProject();
    QVERIFY(w.stepTypes().findType("example-rmsd") == nullptr);
}

// Without bash (Windows, D12) a run is not started: RNAdo says the scripts were written and where
// they are, and runs nothing (runnerProblem's text).
void RnadoTests::runsWithoutBashSayWhere() {
    const std::optional<std::string> problem = workflow::runnerProblem();
    if (!problem) QSKIP("bash runs the scripts here");
    Fixture f;
    RnadoWindow& w = *f.rnado;
    app::tools::ScriptRunRequest request;
    request.jobs = {f.job(1, "Amber · system build", "a.sh", "echo building\n")};
    f.prompter.answers[QStringLiteral("run")] = QStringLiteral("run");
    QVERIFY(!w.host().runScripts(request, nullptr));
    QVERIFY(!w.scriptsRunning());
    QVERIFY2(f.prompter.lastMessage().startsWith(QStringLiteral("info: Scripts written, not run | ") +
                                                QString::fromStdString(*problem)),
             qPrintable(f.prompter.lastMessage()));
    QVERIFY(f.prompter.lastMessage().contains(QStringLiteral("a.sh")));  // the script, as the window shows paths
    QVERIFY(!f.prompter.asked.contains(QStringLiteral("run:run")));
}

// Continue… (cluster mode, WG-32): the action in the menu, a tarball that is no return tarball refused
// with a message (the round trip itself: ClusterMode.StagesRoundTripThroughContinue)
void RnadoTests::continueAction() {
    Fixture f;
    QAction* action = f.rnado->findChild<QAction*>(QStringLiteral("action.continue"));
    QVERIFY(action != nullptr);
    QVERIFY(action->text().startsWith(QStringLiteral("Continue")));
    writeFile(f.dir / "x.tar.gz", "not a tarball");
    QVERIFY(!f.rnado->continueFrom(f.dir / "x.tar.gz"));
    QVERIFY(f.prompter.lastMessage().startsWith(QStringLiteral("error: Could not continue from")));
}

void RnadoTests::screenshots() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    app::tools::ScriptRunRequest request;
    request.jobs = {f.job(1, "Amber · system build", "a.sh", "echo building\necho 'WARNING: a note' >&2\n"),
                    f.job(2, "Amber · MD", "b.sh", "echo 'ERROR: no pmemd' >&2\nexit 1\n")};
    f.prompter.answers[QStringLiteral("run")] = QStringLiteral("run");
    if (!workflow::runnerProblem()) {  // a run's lines in the log (Windows: written, not run, D12)
        QSignalSpy finished(&w, &RnadoWindow::scriptsFinished);
        QVERIFY(w.host().runScripts(request, nullptr));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 60000);
    }
    w.logPanel()->flush();
    QTest::qWait(100);
    const fs::path dir = MDBRIDGE_GUI_SCREENSHOT_DIR;
    std::error_code ec;
    fs::create_directories(dir, ec);
    const QByteArray scale = qgetenv("QT_SCALE_FACTOR");
    const QString suffix = scale.isEmpty() ? QString() : QStringLiteral("-%1").arg(qRound(scale.toDouble() * 100));
    const QString file = qs(dir / ("rnado-window" + suffix.toStdString() + ".png"));
    QVERIFY(w.grab().save(file));
    // the header's buttons fit (nothing cut off at 150 / 200 %)
    for (const char* name : {"header.open", "header.save", "header.wizard", "header.pdb_tools", "header.builder", "header.menu"}) {
        auto* b = w.findChild<QToolButton*>(QString::fromLatin1(name));
        QVERIFY2(b && b->isVisible() && b->width() >= b->sizeHint().width() - 1, name);
    }
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    RnadoTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "test_rnado.moc"
