// mdbridge_gui_rnado_tests: RNAdo, the workflow planner and main window (src/app/rnado, milestone 7
// W3-A, milestone 9 wave R; MDATK 0.0.11's rnado.py, logpanel.py and projectui.py with their
// release-review fixes, 0.1.2 where it fixed them): the window (header, menu, shortcuts, status bar,
// the planner's slot), the host (runScripts with its confirmation, the output log's step marks and
// status lines, the step log, Cancel, closing during a run, withoutEdit, useForAnalysis, the plan
// job helper), the output log panel (Step, Last run, bounded under 10^6 lines, `seq 1 1000000` run
// from RNAdo), the analysis window as RNAdo's module (wave R: one document in one process, Save of the
// plan or of the whole project, Analyse… on a step's trajectory, a project of analysis settings only,
// closing, recovery copies, citations), a second program on the same project file (the file-watching
// path: a stand-alone analysis window, MDATK's analysis window for RNAdo, keep each other's changes,
// group renames followed), *Use the plan's files*, and what `mdbridge gui`, `gui --analysis` and
// `rnado` start (the program run). Qt Test, offscreen.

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
#include <QProcess>
#include <QPushButton>
#include <QProgressBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QStatusBar>
#include <QTest>
#include <QTextBlock>
#include <QTextDocument>
#include <QThread>
#include <QPointer>
#include <QTimer>
#include <QToolButton>

#include "cli.hpp"
#include "gui/dialogs/prompts.hpp"
#include "gui/dialogs/text_dialog.hpp"
#include "gui/display_path.hpp"
#include "gui/forms/field_widgets.hpp"
#include "gui/jobs/job_runner.hpp"
#include "gui/jobs/log_view.hpp"
#include "gui/main_window.hpp"
#include "gui/pages/input_page.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_document.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/step_log.hpp"
#include "rnado/co_editing.hpp"
#include "gui/workflow/planner/planner_canvas.hpp"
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
        workflow::ScriptJob out;
        out.step = step;
        out.title = title;
        out.path = core::pathToUtf8(dir / name);
        return out;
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
    void runScriptsWaitingAndTheSeparateScriptsOption();
    void cancelAndClosingDuringARun();
    void logPanelStepFilterAndLastRun();
    void logPanelStaysBounded();
    void aMillionLinesFromAScript();
    void aSecondProgramOnTheSameFile();
    void aPlanSavedMeanwhileIsAskedAbout();
    void aPlanResavedWithResolvedPathsIsTheSamePlan();
    void analysisWindowIsAModule();
    void analysisSettingsSavedMeanwhile();
    void closingWithTheAnalysisWindow();
    void analysisOnlyProjectOpensTheAnalysisWindow();
    void analyseAStepsTrajectory();
    void useThePlansFiles();
    void useForAnalysisOpensTheAnalysisWindow();
    void recoveryCopies();
    void citations();
    void planJobsRunOnTheJobThread();
    void launchDispatch();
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
    for (const char* name : {"header.open", "header.save", "header.analysis", "header.wizard", "header.pdb_tools",
                             "header.builder", "header.menu", "output", "progress", "status.cancel", "status.line", "planner"}) {
        QVERIFY2(w.findChild<QWidget*>(QString::fromLatin1(name)), name);
    }
    QStringList menu;
    for (QAction* a : w.mainMenu()->actions()) menu << (a->isSeparator() ? QStringLiteral("-") : a->text());
    QCOMPARE(menu, (QStringList{"New project", "Open project…", "Save", "Save as…", "Close project", "-", "Analysis…",
                                "Script wizard…", "PDB clean-up…", "Structure builder…", "User step types…", "Continue…", "-",
                                "Settings…", "Cluster profiles…", "-", "Show the output log", "Project log…", "-", "Citations…", "Export citations (BibTeX)…",
                                "About RNAdo"}));
    const std::vector<std::pair<const char*, QKeySequence>> keys{
        {"new", QKeySequence(Qt::CTRL | Qt::Key_N)},
        {"open", QKeySequence(Qt::CTRL | Qt::Key_O)},
        {"save", QKeySequence(Qt::CTRL | Qt::Key_S)},
        {"save_as", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S)},
        {"analysis", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A)},
        {"wizard", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_W)},
        {"settings", QKeySequence(Qt::CTRL | Qt::Key_Comma)},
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

// test_run_scripts_waiting_and_the_separate_scripts_option (MDATK 0.0.10 / 0.0.13; milestone 9 B1, WG-46): a step whose
// main script waits for its separately run script (exit status 75) is no failure: the run ends with "Waiting for
// separately run scripts" naming that script; with "Also run the scripts marked 'run separately'" the separate
// script runs after the main script, which then runs again and completes the step
void RnadoTests::runScriptsWaitingAndTheSeparateScriptsOption() {
    SKIP_WITHOUT_BASH();
    Fixture f;
    RnadoWindow& w = *f.rnado;
    workflow::ScriptJob main = f.job(1, "md", "main.sh", "cd \"$(dirname \"$0\")\"\nif [ -f prod.done ]; then exit 0; fi\nexit 75\n");
    workflow::ScriptJob separate = f.job(1, "md", "prod.sh", "cd \"$(dirname \"$0\")\"\ntouch prod.done\n");
    main.nodeId = separate.nodeId = "md";
    main.separate = separate.separate = {separate.path};
    separate.role = "run-separate";
    workflow::ScriptJob again = main;
    again.again = true;
    app::tools::ScriptRunRequest request;
    request.jobs = {main};
    request.separate = {separate.path};
    request.withSeparate = {main, separate, again};
    std::vector<workflow::JobState> seen;
    std::optional<app::tools::RunOutcome> outcome;
    QSignalSpy finished(&w, &RnadoWindow::scriptsFinished);
    f.prompter.answers[QStringLiteral("run")] = QStringLiteral("run");
    QVERIFY(w.host().runScripts(request, nullptr, [&](const workflow::ScriptJob&, workflow::JobState s) { seen.push_back(s); },
                                [&](app::tools::RunOutcome o) { outcome = o; }));
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 60000);
    QCOMPARE(outcome, std::optional<app::tools::RunOutcome>(app::tools::RunOutcome::Succeeded));
    QTRY_VERIFY(std::find(seen.begin(), seen.end(), workflow::JobState::Waiting) != seen.end());
    QVERIFY2(f.prompter.lastMessage().startsWith(QStringLiteral("info: Waiting for separately run scripts | Step 01 (md) is "
                                                                "complete once its separately run script has finished: run ")),
             qPrintable(f.prompter.lastMessage()));
    QVERIFY(f.prompter.lastMessage().contains(QStringLiteral("prod.sh")));
    QVERIFY(f.lines().contains(QStringLiteral("Run finished: 0 script(s) ok, 1 waiting, 0 not started")));
    QVERIFY(f.lines().contains(QStringLiteral("==== step 01: md - waiting for a separately run script: prod.sh")));
    QVERIFY(!fs::exists(f.dir / "prod.done"));
    QCOMPARE(core::readLog(f.project).back().find("status")->stringOr(), std::string("waiting"));
    // "Also run the scripts marked 'run separately'": the separate script runs, then the main script again
    seen.clear();
    f.prompter.answers[QStringLiteral("run")] = QStringLiteral("run_separate");
    QVERIFY(w.host().runScripts(request, nullptr, [&](const workflow::ScriptJob&, workflow::JobState s) { seen.push_back(s); }));
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 2, 60000);
    QVERIFY2(f.prompter.lastMessage().startsWith(QStringLiteral("info: Scripts finished")), qPrintable(f.prompter.lastMessage()));
    QVERIFY(fs::exists(f.dir / "prod.done"));
    QTRY_VERIFY(std::count(seen.begin(), seen.end(), workflow::JobState::Ok) == 3);
    QVERIFY(f.lines().contains(QStringLiteral("Run finished: 3 script(s) ok, 0 waiting, 0 not started")));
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

// The file-watching path (milestone 7's acceptance, kept by wave R for MDATK's analysis window or a
// second MDBridge on the same file): RNAdo and a stand-alone analysis window, each with its own
// document, keep each other's changes
void RnadoTests::aSecondProgramOnTheSameFile() {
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
// Another program that reads and saves the file writes the plan's paths resolved (relative ones made
// absolute; on Windows also normalised, with backslashes): the same plan, so neither a change bar nor a
// question on Save (found on Windows CI).
void RnadoTests::aPlanResavedWithResolvedPathsIsTheSamePlan() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    writeFile(f.dir / "sys.parm7", "x");
    const std::string unresolved = "sub/../sys.parm7";  // relative to the project file
    w.document().edit("Plan", [&](core::Project& p) {
        core::PlanNode a;
        a.id = "t";
        a.tool = "input-file";
        a.settings = core::Table{{"path", unresolved}, {"kind", std::string("parm7")}};
        p.workflow.nodes.push_back(a);
    });
    QVERIFY(w.saveProject());
    w.document().edit("Add", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n", "b")); });
    core::saveProject(f.project, onDisk(f.project));  // another program: read (paths resolved) and saved
    {
        std::ifstream in(f.project, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        QVERIFY(text.find("sub/../sys.parm7") == std::string::npos);  // written resolved
    }
    w.checkDisk();
    QVERIFY(!w.changeBarShown());  // with unsaved plan edits: no "another program saved a different plan"
    const qsizetype asked = f.prompter.asked.size();
    QVERIFY2(w.saveProject(), qPrintable(f.prompter.asked.join(QStringLiteral("; "))));
    QCOMPARE(f.prompter.asked.size(), asked);
    QCOMPARE(noteText(onDisk(f.project), "n"), std::string("b"));
}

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

// RNAdo's useForAnalysis (the planner's Use for analysis / Analyse…) opens the analysis window with the
// files: one undo step there, nothing saved, nothing asked (wave R; 0.1.2 saved the plan and said how to
// take the files in the other program)
void RnadoTests::useForAnalysisOpensTheAnalysisWindow() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    w.document().edit("Add", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n1", "x")); });
    QVERIFY(!w.analysisWindow());
    const std::string top = core::pathToUtf8(f.dir / "sys.parm7");
    const std::string a = core::pathToUtf8(f.dir / "a.nc");
    const std::string elsewhere = core::pathToUtf8(fs::absolute(f.dir / ".." / "b.nc").lexically_normal());
    w.host().useForAnalysis(top, {a, elsewhere}, true);
    app::MainWindow* analysis = w.analysisWindow();
    QVERIFY(analysis);
    QVERIFY(analysis->isVisible());
    QVERIFY(f.prompter.asked.isEmpty());
    QVERIFY(w.planChanged());  // nothing saved
    const core::Project& p = w.document().project();
    QCOMPARE(p.inputs.topology, std::string("sys.parm7"));  // relative inside the project directory (FW-08)
    QCOMPARE(p.inputs.trajectories, (std::vector<std::string>{"a.nc", elsewhere}));
    QVERIFY(p.cleaning.enabled);
    QCOMPARE(w.document().undoLabel(), std::string("Use the plan's files"));
    QVERIFY(w.settingsChanged());
    QVERIFY(f.lines().contains(QStringLiteral("Analysis inputs from the plan: %1 + 2 trajectory file(s) (not created yet - run the "
                                             "plan's scripts first)")
                                   .arg(shown(core::pathFromUtf8(top)))));
    // the same window again, not a second one
    w.host().useForAnalysis(top, {a}, false);
    QCOMPARE(w.analysisWindow(), analysis);
    QCOMPARE(w.document().project().inputs.trajectories, std::vector<std::string>{"a.nc"});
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

// ---- the analysis window as RNAdo's module (milestone 9 wave R, DIFFERENCES MW-01 ... MW-04) -----------

// One document in one process: the analysis window opened from RNAdo edits RNAdo's document; the program's
// parts (project log, citations, About, the log, the questions, Open / New / Save) are RNAdo's
void RnadoTests::analysisWindowIsAModule() {
    Fixture f;
    RnadoWindow& rnado = *f.rnado;
    rnado.action(QStringLiteral("analysis"))->trigger();
    app::MainWindow* analysis = rnado.analysisWindow();
    QVERIFY(analysis);
    QVERIFY(analysis->shell() != nullptr);
    QVERIFY(analysis->isWindow());
    QCOMPARE(&analysis->document(), &rnado.document());
    QCOMPARE(analysis->windowTitle(), shown(f.project) + QStringLiteral("[*] - MDBridge analysis"));
    QVERIFY(f.lines().contains(QStringLiteral("Opened the analysis window")));
    // one shell: no RNAdo menu (Open in RNAdo… went), the project log, the citations and About are RNAdo's
    QVERIFY(!analysis->findChild<QWidget*>(QStringLiteral("header.rnado")));
    QVERIFY(!analysis->action(QStringLiteral("rnado")));
    QStringList menu;
    for (QAction* a : analysis->findChild<QMenu*>(QStringLiteral("menu.main"))->actions()) {
        if (!a->isSeparator()) menu << a->objectName();
    }
    QCOMPARE(menu, (QStringList{"action.new", "action.close_project", "action.create_demo", "action.use_plan_files",
                                "action.graphics", "action.quit"}));
    // the log is RNAdo's: lines go there, Ctrl+L shows it
    QVERIFY(analysis->logView()->isHidden());
    QCOMPARE(analysis->action(QStringLiteral("show_log"))->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_L));
    rnado.logPanel()->setExpanded(false);
    analysis->action(QStringLiteral("show_log"))->trigger();
    QVERIFY(rnado.logPanel()->expanded());
    analysis->appendLog(QStringLiteral("a line of the analysis window"));
    QVERIFY(f.lines().contains(QStringLiteral("a line of the analysis window")));
    // the questions and messages are RNAdo's (its prompter)
    analysis->showInfo(QStringLiteral("Hello"), QStringLiteral("there"));
    QCOMPARE(f.prompter.lastMessage(), QStringLiteral("info: Hello | there"));

    // an edit in one window is the other's at once; RNAdo tells the plan's from the settings'
    rnado.document().edit("Add", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n1", "a")); });
    QCOMPARE(noteText(analysis->document().project(), "n1"), std::string("a"));
    QVERIFY(rnado.planChanged());
    QVERIFY(!rnado.settingsChanged());
    analysis->document().set("notes", std::string("analysis notes"));
    QVERIFY(rnado.settingsChanged());
    QVERIFY(rnado.isWindowModified());
    QVERIFY(analysis->isWindowModified());

    // Use the plan's files: the plan RNAdo has open, saved or not
    writeFile(f.dir / "sys.parm7", "x");
    rnado.document().edit("Plan", [&](core::Project& p) {
        core::PlanNode a;
        a.id = "t";
        a.tool = "input-file";
        a.settings = core::Table{{"path", core::pathToUtf8(f.dir / "sys.parm7")}, {"kind", std::string("parm7")}};
        core::PlanNode m;
        m.id = "m";
        m.tool = "mdatk";
        m.step = 2;
        p.workflow.nodes.push_back(a);
        p.workflow.nodes.push_back(m);
        p.workflow.edges.push_back(core::PlanEdge{"t", "file", "m", "topology", {}});
    });
    QVERIFY(analysis->usePlanInputs());
    QCOMPARE(rnado.document().project().inputs.topology, std::string("sys.parm7"));

    // Save in the analysis window: RNAdo saves the whole project (the settings changed here)
    QVERIFY(analysis->save());
    core::Project disk = onDisk(f.project);
    QCOMPARE(disk.notes, std::string("analysis notes"));
    QVERIFY(core::pathFromUtf8(disk.inputs.topology) == f.dir / "sys.parm7");  // resolved when read
    QCOMPARE(noteText(disk, "n1"), std::string("a"));
    QVERIFY(!rnado.unsaved());
    QVERIFY(!rnado.document().isModified());
    QVERIFY(!analysis->isWindowModified());
    QVERIFY(f.lines().contains(QStringLiteral("Saved project ") + shown(f.project)));
    QVERIFY(f.prompter.asked.isEmpty());

    // one undo history
    analysis->document().set("notes", std::string("changed"));
    QVERIFY(rnado.settingsChanged());
    analysis->action(QStringLiteral("undo"))->trigger();
    QCOMPARE(rnado.document().project().notes, std::string("analysis notes"));
    QVERIFY(!rnado.settingsChanged());

    // without unsaved settings, Save writes only the plan: what another program saved there stays
    {
        core::Project other = onDisk(f.project);
        other.notes = "theirs";
        core::saveProject(f.project, other);
    }
    rnado.document().edit("Add", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n9", "b")); });
    QVERIFY2(rnado.saveProject(), qPrintable(QStringLiteral("asked: ") + f.prompter.asked.join(QStringLiteral("; ")) +
                                             QStringLiteral(" | messages: ") + f.prompter.messages.join(QStringLiteral("; "))));
    QCOMPARE(onDisk(f.project).notes, std::string("theirs"));
    QCOMPARE(noteText(onDisk(f.project), "n9"), std::string("b"));
    QCOMPARE(analysis->document().project().notes, std::string("theirs"));  // taken

    // New project in the analysis window is RNAdo's
    analysis->action(QStringLiteral("new"))->trigger();
    QVERIFY(rnado.projectFile().empty());
    QVERIFY(analysis->document().path().empty());
    QCOMPARE(rnado.analysisWindow(), analysis);  // it stays open, on the new project
}

// The file-watching path while the analysis window has unsaved settings: another program's settings are
// offered on a bar (Reload them / Keep mine), Save asks before it replaces settings saved meanwhile, and
// a plan another program saved is taken without losing the unsaved settings
void RnadoTests::analysisSettingsSavedMeanwhile() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    app::MainWindow* analysis = w.openAnalysis();
    const auto theirs = [&f](const std::string& notes) {
        core::Project other = onDisk(f.project);
        other.notes = notes;
        core::saveProject(f.project, other);
    };
    analysis->document().set("notes", std::string("mine"));
    theirs("theirs");
    w.checkDisk();
    QVERIFY(w.settingsBarShown());
    QVERIFY(w.settingsBarText().startsWith(QStringLiteral("Another program saved other analysis settings in p.mdatk.toml.")));
    QCOMPARE(w.document().project().notes, std::string("mine"));
    // saving replaces them, as the bar says: nothing asked
    QVERIFY(w.saveProject());
    QVERIFY(f.prompter.asked.isEmpty());
    QCOMPARE(onDisk(f.project).notes, std::string("mine"));
    QVERIFY(!w.settingsBarShown());
    // saved again before RNAdo looked: Save asks
    analysis->document().set("notes", std::string("mine2"));
    theirs("theirs2");
    f.prompter.answers[QStringLiteral("external")] = QStringLiteral("cancel");
    QVERIFY(!w.saveProject());
    QCOMPARE(onDisk(f.project).notes, std::string("theirs2"));
    f.prompter.answers[QStringLiteral("external")] = QStringLiteral("replace");
    QVERIFY(w.saveProject());
    QCOMPARE(onDisk(f.project).notes, std::string("mine2"));
    // Reload them
    analysis->document().set("notes", std::string("mine3"));
    theirs("theirs3");
    w.checkDisk();
    QVERIFY(w.settingsBarShown());
    w.reloadSettingsFromDisk();
    QCOMPARE(w.document().project().notes, std::string("theirs3"));
    QVERIFY(!w.settingsChanged());
    QVERIFY(!w.settingsBarShown());
    // Keep mine: saving replaces theirs without asking
    analysis->document().set("notes", std::string("mine4"));
    theirs("theirs4");
    w.checkDisk();
    QVERIFY(w.settingsBarShown());
    w.keepMySettings();
    const qsizetype asked = f.prompter.asked.size();
    QVERIFY(w.saveProject());
    QCOMPARE(f.prompter.asked.size(), asked);
    QCOMPARE(onDisk(f.project).notes, std::string("mine4"));
    // a plan another program saved while the settings are unsaved here: taken, the settings stay
    analysis->document().set("notes", std::string("mine5"));
    core::editProjectWorkflow(f.project, [](core::WorkflowParams& wf) { wf.nodes.push_back(noteNode("theirs", "t")); });
    w.checkDisk();
    QVERIFY(!w.changeBarShown());
    QCOMPARE(noteText(w.document().project(), "theirs"), std::string("t"));
    QCOMPARE(w.document().project().notes, std::string("mine5"));
    QVERIFY(!w.planChanged());
    QVERIFY(w.settingsChanged());
    QVERIFY(w.saveProject());
    QCOMPARE(onDisk(f.project).notes, std::string("mine5"));
    QCOMPARE(noteText(onDisk(f.project), "theirs"), std::string("t"));
}

// Closing the analysis window keeps the project open in RNAdo (nothing asked); RNAdo asks when it closes,
// and closes the analysis window first
void RnadoTests::closingWithTheAnalysisWindow() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    QPointer<app::MainWindow> analysis = w.openAnalysis();
    analysis->document().set("notes", std::string("unsaved"));
    QVERIFY(analysis->close());
    QVERIFY(f.prompter.asked.isEmpty());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!analysis);
    QVERIFY(!w.analysisWindow());
    QVERIFY(w.settingsChanged());  // the change stays in RNAdo's document
    f.prompter.answers[QStringLiteral("unsaved")] = QStringLiteral("cancel");
    QVERIFY(!w.close());
    QCOMPARE(f.prompter.asked.back(), QStringLiteral("unsaved:cancel"));
    QCOMPARE(f.prompter.questions.back().text, QStringLiteral("Save the changes to the project?"));
    // closing RNAdo closes the analysis window first, then asks about the project
    analysis = w.openAnalysis();
    QVERIFY(analysis->isVisible());
    f.prompter.answers[QStringLiteral("unsaved")] = QStringLiteral("discard");
    QVERIFY(w.close());
    QVERIFY(!analysis || !analysis->isVisible());
}

// A project file that holds analysis settings only opens the analysis window with RNAdo
void RnadoTests::analysisOnlyProjectOpensTheAnalysisWindow() {
    using app::coedit::holdsAnalysisOnly;
    core::Project p;
    QVERIFY(!holdsAnalysisOnly(p, false));  // the defaults: an empty plan, nothing to analyse
    QVERIFY(holdsAnalysisOnly(p, true));    // a run's parameter log
    p.inputs.trajectories = {"md.nc"};
    QVERIFY(holdsAnalysisOnly(p, false));
    p.workflow.nodes.push_back(noteNode("n1", "a plan"));
    QVERIFY(!holdsAnalysisOnly(p, false));

    Fixture f;
    QVERIFY(!f.rnado->analysisWindow());  // the default project: RNAdo alone
    core::Project analysisOnly = onDisk(f.project);
    analysisOnly.inputs.topology = "sys.parm7";
    core::saveProject(f.dir / "a.mdatk.toml", analysisOnly);
    QVERIFY(f.rnado->openPath(f.dir / "a.mdatk.toml"));
    QVERIFY(f.rnado->analysisWindow());
    QCOMPARE(&f.rnado->analysisWindow()->document(), &f.rnado->document());
    // at the start too: a run's parameter log (`mdbridge gui MDATK_params_log.toml`)
    RnadoWindow other;
    other.setPrompter(&f.prompter);
    QVERIFY(other.startWith(kData / "projects/MDATK_params_log.toml"));
    QVERIFY(other.analysisWindow());
    other.setPrompter(nullptr);
}

// *Analyse…* on a step's trajectory (Amber MD here): the trajectory port and its topology into the
// analysis window; with a dry trajectory as well, the menu has one item per trajectory and the details
// pane's button asks which
void RnadoTests::analyseAStepsTrajectory() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    const fs::path project = f.dir / "full.mdatk.toml";
    fs::copy_file(kData / "projects/full.mdatk.toml", project);
    QVERIFY(w.openPath(project));
    auto* planner = qobject_cast<app::workflow_gui::PlannerWidget*>(w.plannerWidget());
    QVERIFY(planner);
    QVERIFY(planner->analysisSourcesOf("n1").empty());  // the Amber build makes no trajectory
    QVERIFY(planner->analysisSourcesOf("n3").empty());  // a note
    const std::vector<app::workflow_gui::AnalysisSource> sources = planner->analysisSourcesOf("n2");
    QCOMPARE(sources.size(), std::size_t{1});
    QCOMPARE(sources[0].port, std::string("trajectory"));
    QCOMPARE(sources[0].label, std::string("Trajectory"));
    QVERIFY(QString::fromStdString(sources[0].topology).endsWith(QStringLiteral(".parm7")));
    QVERIFY(!sources[0].trajectories.empty());
    QVERIFY(QString::fromStdString(sources[0].trajectories.front()).endsWith(QStringLiteral(".nc")));
    QVERIFY(sources[0].clean);
    const auto same = [](const std::string& a, const std::string& b) {
        return core::pathFromUtf8(a).lexically_normal() == core::pathFromUtf8(b).lexically_normal();
    };
    const core::PlanNode n2 = w.document().project().workflow.nodes.at(1);
    QCOMPARE(n2.id, std::string("n2"));
    {
        std::unique_ptr<QMenu> menu = planner->canvas()->contextMenu(QPointF(n2.x + 20, n2.y + 10));
        QAction* analyse = menu->findChild<QAction*>(QStringLiteral("planner.menu.analyse"));
        QVERIFY(analyse);
        QCOMPARE(analyse->text(), QStringLiteral("Analyse…"));
        analyse->trigger();
    }
    QVERIFY(w.analysisWindow());
    core::Project resolved = w.document().resolvedProject();
    QVERIFY(same(resolved.inputs.topology, sources[0].topology));
    QCOMPARE(resolved.inputs.trajectories.size(), sources[0].trajectories.size());
    QVERIFY(same(resolved.inputs.trajectories.front(), sources[0].trajectories.front()));
    QVERIFY(resolved.cleaning.enabled);
    // the dry trajectory as well: two sources, asked which
    QVERIFY(w.document().set("workflow.nodes.1.settings.dry_traj", true));
    const std::vector<app::workflow_gui::AnalysisSource> two = planner->analysisSourcesOf("n2");
    QCOMPARE(two.size(), std::size_t{2});
    QCOMPARE(two[1].port, std::string("dry_trajectory"));
    QCOMPARE(two[1].label, std::string("Dry trajectory"));
    QVERIFY(QString::fromStdString(two[1].topology).contains(QStringLiteral("dry")));
    QVERIFY(!two[1].clean);
    {
        std::unique_ptr<QMenu> menu = planner->canvas()->contextMenu(QPointF(n2.x + 20, n2.y + 10));
        QVERIFY(menu->findChild<QAction*>(QStringLiteral("planner.menu.analyse:trajectory")));
        QAction* dry = menu->findChild<QAction*>(QStringLiteral("planner.menu.analyse:dry_trajectory"));
        QVERIFY(dry);
        QCOMPARE(dry->text(), QStringLiteral("Analyse: Dry trajectory…"));
    }
    f.prompter.answers[QStringLiteral("analyse_port")] = QStringLiteral("cancel");
    QVERIFY(!planner->analyse("n2"));
    f.prompter.answers[QStringLiteral("analyse_port")] = QStringLiteral("dry_trajectory");
    QVERIFY(planner->analyse("n2"));
    QCOMPARE(f.prompter.asked.back(), QStringLiteral("analyse_port:dry_trajectory"));
    resolved = w.document().resolvedProject();
    QVERIFY(same(resolved.inputs.topology, two[1].topology));
    QVERIFY(same(resolved.inputs.trajectories.front(), two[1].trajectories.front()));
}

// Recovery copies (D6) of the project's unsaved changes, the plan's and the analysis window's, are
// RNAdo's: written, dropped by Save, offered by the next RNAdo
void RnadoTests::recoveryCopies() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    app::MainWindow* analysis = w.openAnalysis();
    analysis->document().set("notes", std::string("unsaved notes"));
    analysis->writeRecoveryNow();
    QVERIFY(analysis->recoveryFile().empty());  // the analysis window keeps none of its own
    w.writeRecoveryNow();
    QVERIFY(!w.recoveryFile().empty());
    QVERIFY(fs::exists(w.recoveryFile()));
    const fs::path first = w.recoveryFile();
    QVERIFY(w.saveProject());
    QVERIFY(w.recoveryFile().empty());
    QVERIFY(!fs::exists(first));
    // a session that ends without saving; the next RNAdo offers its copy
    analysis->document().set("notes", std::string("lost notes"));
    w.document().edit("Add", [](core::Project& p) { p.workflow.nodes.push_back(noteNode("n1", "lost step")); });
    w.writeRecoveryNow();
    const fs::path copy = w.recoveryFile();
    fs::last_write_time(copy, fs::file_time_type::clock::now() - std::chrono::hours(1));  // not a window still open
    RnadoWindow next;
    next.setPrompter(&f.prompter);
    f.prompter.answers[QStringLiteral("recover")] = QStringLiteral("recover");
    next.offerRecoveries();
    QCOMPARE(next.projectFile(), f.project);
    QCOMPARE(next.document().project().notes, std::string("lost notes"));
    QCOMPARE(noteText(next.document().project(), "n1"), std::string("lost step"));
    QVERIFY(next.planChanged());
    QVERIFY(next.settingsChanged());
    QVERIFY(next.analysisWindow());  // the recovered analysis settings are shown
    QVERIFY(next.logPanel()->text().contains(QStringLiteral("Recovered the unsaved changes of ")));
    f.prompter.answers[QStringLiteral("unsaved")] = QStringLiteral("discard");
    QVERIFY(next.close());
    QVERIFY(!fs::exists(copy));  // discarded
    next.setPrompter(nullptr);
}

// Citations… and Export citations (BibTeX)… are RNAdo's (the analysis window's go there)
void RnadoTests::citations() {
    Fixture f;
    RnadoWindow& w = *f.rnado;
    w.action(QStringLiteral("citations"))->trigger();
    QList<app::TextDialog*> dialogs = w.findChildren<app::TextDialog*>();
    QVERIFY(!dialogs.isEmpty());
    QCOMPARE(dialogs.back()->windowTitle(), QStringLiteral("Citations"));
    QVERIFY(dialogs.back()->findChild<QPushButton*>(QStringLiteral("dialog.bibtex")));
    dialogs.back()->close();
    app::MainWindow* analysis = w.openAnalysis();
    const qsizetype before = w.findChildren<app::TextDialog*>().size();
    analysis->action(QStringLiteral("citations"))->trigger();
    QVERIFY(!analysis->lastDialog());
    QVERIFY(w.findChildren<app::TextDialog*>().size() > before);
    const fs::path bib = f.dir / "refs.bib";
    const auto previous = app::forms::setFileDialogFunction(
        [&bib](QWidget*, const app::forms::FileDialogRequest&) { return QStringList{qs(bib)}; });
    w.exportCitations();
    app::forms::setFileDialogFunction(previous);
    if (fs::exists(bib)) {
        std::ifstream in(bib);
        std::stringstream text;
        text << in.rdbuf();
        QVERIFY(text.str().find('@') != std::string::npos);
        QVERIFY(f.lines().back().startsWith(QStringLiteral("Wrote ")));
    } else {
        QVERIFY(f.prompter.lastMessage().startsWith(QStringLiteral("info: Nothing to cite yet")));
    }
}

// What the programs start (milestone 9 wave R): `mdbridge gui` is RNAdo (with the analysis window for a
// project of analysis settings only), `rnado` its alias, `gui --analysis` the analysis window alone; the
// analysis window's checks need --analysis. Since milestone 9 D15 (one launcher) RNAdo has MDBridge's
// name and desktop file however it is started, `rnado` included. The program itself is run (offscreen).
void RnadoTests::launchDispatch() {
    QTemporaryDir tmp;
    const fs::path dir = core::pathFromUtf8(tmp.path().toStdString());
    const fs::path project = dir / "p.mdatk.toml";
    fs::copy_file(kData / "projects/default.mdatk.toml", project);
    core::Project analysisOnly = core::loadProject(project);
    analysisOnly.inputs.topology = "sys.parm7";
    const fs::path analysisProject = dir / "a.mdatk.toml";
    core::saveProject(analysisProject, analysisOnly);
    struct Result {
        int code = -1;
        QString out;
        QString err;
        core::Value report;
    };
    const auto run = [](const QString& program, const QStringList& args) {
        QProcess process;
        process.start(program, args);
        Result r;
        if (!process.waitForFinished(300000)) {
            process.kill();
            process.waitForFinished();
            r.err = QStringLiteral("timed out");
            return r;
        }
        r.code = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
        r.out = QString::fromUtf8(process.readAllStandardOutput());
        r.err = QString::fromUtf8(process.readAllStandardError());
        const QStringList lines = r.out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
            if (it->startsWith(QLatin1Char('{'))) {
                r.report = core::parseJson(it->toStdString(), "report");
                break;
            }
        }
        return r;
    };
    const auto text = [](const Result& r, std::string_view key) {
        const core::Value* v = r.report.find(key);
        return v ? QString::fromStdString(v->stringOr()) : QString();
    };
    const auto flag = [](const Result& r, std::string_view key) {
        const core::Value* v = r.report.find(key);
        return v && v->get<bool>() && *v->get<bool>();
    };
    const QString png = qs(dir / "shot.png");
    // RNAdo's window: the programs that open the interface
    const auto checkRnado = [&](const QString& program, const QStringList& before, const fs::path& file, bool analysis) {
        QStringList args = before;
        args << qs(file) << QStringLiteral("--screenshot") << png;
        const Result r = run(program, args);
        QVERIFY2(r.code == 0, qPrintable(args.join(QLatin1Char(' ')) + QStringLiteral(": ") + r.err));
        QCOMPARE(text(r, "program"), QStringLiteral("rnado"));
        QVERIFY2(text(r, "title").contains(QString::fromStdString(core::pathToUtf8(file.filename()))) &&
                     text(r, "title").endsWith(QStringLiteral(" - RNAdo")),
                 qPrintable(text(r, "title")));
        QCOMPARE(flag(r, "analysis_window"), analysis);
        QCOMPARE(text(r, "application"), QStringLiteral("MDBridge"));
        QCOMPARE(text(r, "desktop_file"), QStringLiteral("mdbridge"));
    };
#ifdef MDBRIDGE_PROGRAM
    const QString mdbridge = QStringLiteral(MDBRIDGE_PROGRAM);
    checkRnado(mdbridge, {QStringLiteral("gui")}, project, false);
    checkRnado(mdbridge, {QStringLiteral("gui")}, analysisProject, true);
    checkRnado(mdbridge, {QStringLiteral("rnado")}, project, false);
    if (QTest::currentTestFailed()) return;
    // the analysis window alone, with its checks
    const fs::path script = dir / "open.json";
    writeFile(script, R"({"format": "mdbridge-gui-script", "version": 1, "actions": [{"action": "wait"}]})");
    const Result alone = run(mdbridge, {QStringLiteral("gui"), QStringLiteral("--analysis"), qs(project), QStringLiteral("--renderer"),
                                        QStringLiteral("software"), QStringLiteral("--script"), qs(script)});
    QVERIFY2(alone.code == 0, qPrintable(alone.err));
    QVERIFY(flag(alone, "ok"));
    QVERIFY(core::pathFromUtf8(text(alone, "project").toStdString()) == project);
    // the analysis window's checks need --analysis; --open is RNAdo's
    Result refused = run(mdbridge, {QStringLiteral("gui"), qs(project), QStringLiteral("--script"), qs(script)});
    QCOMPARE(refused.code, 2);
    QVERIFY2(refused.err.contains(QStringLiteral("--analysis")), qPrintable(refused.err));
    refused = run(mdbridge, {QStringLiteral("gui"), QStringLiteral("--analysis"), QStringLiteral("--open"), QStringLiteral("wizard")});
    QCOMPARE(refused.code, 2);
#else
    QSKIP("the program is not part of this build");
#endif
#if defined(MDBRIDGE_GUI_PROGRAM)
    // Windows: mdbridge-gui.exe (the Start menu's MDBridge, the one launcher) opens RNAdo
    checkRnado(QStringLiteral(MDBRIDGE_GUI_PROGRAM), {}, project, false);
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
    for (const char* name : {"header.open", "header.save", "header.analysis", "header.wizard", "header.pdb_tools", "header.builder",
                             "header.menu"}) {
        auto* b = w.findChild<QToolButton*>(QString::fromLatin1(name));
        QVERIFY2(b && b->isVisible() && b->width() >= b->sizeHint().width() - 1, name);
    }
    // the analysis window as RNAdo's module (wave R), for review
    app::MainWindow* analysis = w.openAnalysis();
    QVERIFY(QTest::qWaitForWindowExposed(analysis));
    QTest::qWait(100);
    QVERIFY(analysis->grab().save(qs(dir / ("rnado-analysis-window" + suffix.toStdString() + ".png"))));
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    RnadoTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "test_rnado.moc"
