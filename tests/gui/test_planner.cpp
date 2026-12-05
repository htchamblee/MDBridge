// mdbridge_gui_planner_tests: the Project Planner (src/app/gui/workflow/planner, milestone 7 W3-B)
// hosted through tools::Host without RNAdo (a fake host and a small main window): the planner cases
// recorded from MDATK v0.0.4.1's GTK planner (tests/data/gui/workflow/planner_*, MDATK's
// test_workflow_gui.py scenarios; format in tests/data/README.md "gui") replayed through the widget
// with the same files, project, log, questions and snapshots; undo / redo of every kind of plan
// edit; the keyboard use of the canvas and the accessible names (WN-13, PL-06); Delete connection
// (PL-02); the template zoomed to fit, selecting a box keeps the scroll position and the canvas's
// focus, the wheel guards of the planner's value widgets (MDATK's test_workflow_gui.py and
// test_gui.py test_value_widgets_ignore_the_mouse_wheel); Arrange by height (PL-03); Open directory (PL-04); a write that looks compounds up on the
// host's job thread with Cancel (PL-07); Run… through host.runScripts with workflow::selectRun's
// jobs (PL-08); the boxes, labels and ports inside their boxes and the bars fitting the window at
// 100, 150 and 200 % (ctest gui.planner.scale150 / scale200) and screenshots (artifacts).
//
// The project files are compared with the lines `saved = ...` and a step log entry's `time = ...`
// masked: the cases' clock moves one second on every reading (MDATK's FixedDateTime), so those
// times count MDATK's readings; here the clock stands still at the case's start (the stamps, which
// are minutes, are unchanged by that). The plan's files are compared after workflow::
// maskVersionAndDates, as the cases were recorded (D11).

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMainWindow>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTest>
#include <QTextEdit>
#include <QToolButton>
#include <QTcpServer>
#include <QHostAddress>

#include "gui/dialogs/prompts.hpp"
#include "gui/forms/field_widgets.hpp"
#include "gui/jobs/job_runner.hpp"
#include "gui/tools/host.hpp"
#include "gui/workflow/planner/plan_support.hpp"
#include "gui/workflow/planner/planner_canvas.hpp"
#include "gui/workflow/planner/planner_geometry.hpp"
#include "gui/workflow/planner/planner_widget.hpp"
#include "gui_harness.hpp"
#include "mdbridge/core/clock.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_document.hpp"
#include "mdbridge/core/step_log.hpp"
#include "mdbridge/workflow/plan.hpp"
#include "mdbridge/workflow/runner.hpp"

namespace fs = std::filesystem;
using namespace mdbridge;
using app::workflow_gui::PlannerCanvas;
using app::workflow_gui::PlannerWidget;

namespace {

const fs::path kData = core::pathFromUtf8(MDBRIDGE_TEST_DATA);

fs::path shotDir() { return guitest::screenshotDir(core::pathFromUtf8(MDBRIDGE_GUI_SCREENSHOT_DIR)); }

std::string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

QString qs(const std::string& text) { return QString::fromStdString(text); }

// The questions and messages of the planner and its host: questions answered from the current
// action's "answers" (else the first choice) and recorded with their texts.
class Prompter : public app::Prompter {
public:
    QString ask(QWidget*, const app::Question& q) override {
        QString answer = q.choices.empty() ? QString() : q.choices.front().first;
        if (answers.isTable()) {
            if (const core::Value* given = answers.find(q.kind.toStdString())) {
                answer = qs(given->stringOr());
            }
        }
        questions.push_back(core::Value(core::Table{{"action", static_cast<std::int64_t>(action)},
                                                    {"kind", q.kind.toStdString()},
                                                    {"text", q.text.toStdString()},
                                                    {"detail", q.detail.toStdString()},
                                                    {"answer", answer.toStdString()}}));
        return answer;
    }
    void message(QWidget*, app::MessageKind kind, const QString& text, const QString& detail) override {
        dialogs.push_back(core::Value(core::Table{{"action", static_cast<std::int64_t>(action)},
                                                  {"kind", kind == app::MessageKind::Error ? "error" : "info"},
                                                  {"text", text.toStdString()},
                                                  {"detail", detail.toStdString()}}));
    }
    void printError(const QString&) override {}

    int action = -1;
    core::Value answers;
    core::Array questions;
    core::Array dialogs;
};

// A host that is not RNAdo (W3-A builds that): the document, a log, messages through the prompter,
// Save as the analysis window's, the analysis window's apply_inputs for Use for analysis (MDATK
// app.py:1611-1630), and the runs and wizards recorded.
class FakeHost : public app::tools::Host {
public:
    QWidget* window() override { return nullptr; }
    core::ProjectDocument& document() override { return m_document; }
    fs::path projectPath() const override { return m_document.path(); }
    void appendLog(const QString& text) override { log.push_back(text.toStdString()); }
    void error(const QString& text, const QString& detail) override {
        m_prompter.message(nullptr, app::MessageKind::Error, text, detail);
    }
    void info(const QString& text, const QString& detail) override {
        m_prompter.message(nullptr, app::MessageKind::Info, text, detail);
    }
    bool saveProject(bool) override {
        m_document.save();
        log.push_back("Saved project " + core::pathToUtf8(m_document.path()));
        return true;
    }
    app::Prompter& prompter() override { return m_prompter; }
    app::jobs::JobRunner& jobs() override { return m_jobs; }
    void withoutEdit(const std::function<void()>& change) override { change(); }
    bool runScripts(const app::tools::ScriptRunRequest& request, QWidget*,
                    std::function<void(const workflow::ScriptJob&, workflow::JobState)>,
                    std::function<void(app::tools::RunOutcome)> onFinished) override {
        runs.push_back(request);
        if (onFinished) onFinished(app::tools::RunOutcome::Succeeded);
        return !request.jobs.empty();
    }
    bool scriptsRunning() const override { return false; }
    void stopScripts() override {}
    void useForAnalysis(const std::string& topology, const std::vector<std::string>& trajectories, bool clean) override {
        m_document.edit("Use the plan's files", [&](core::Project& p) {
            p.inputs.topology = topology;
            p.inputs.trajectories = trajectories;
            if (clean) p.cleaning.enabled = true;
        });
        bool missing = !fs::exists(core::pathFromUtf8(topology));
        for (const std::string& t : trajectories) missing = missing || !fs::exists(core::pathFromUtf8(t));
        log.push_back("Analysis inputs from the plan: " + topology + " + " + std::to_string(trajectories.size()) +
                      " trajectory file(s)" + (missing ? " (not created yet - run the plan's scripts first)" : ""));
    }
    void openWizard(const std::string& nodeId) override { wizards.push_back(nodeId); }

    void open(const fs::path& path) {
        m_document.open(path);
        log.push_back("Opened project " + core::pathToUtf8(path));
    }
    Prompter& recorder() { return m_prompter; }

    std::vector<std::string> log;
    std::vector<app::tools::ScriptRunRequest> runs;
    std::vector<std::string> wizards;

private:
    core::ProjectDocument m_document;
    Prompter m_prompter;
    app::jobs::JobRunner m_jobs{[](const QString&) {}};
};

// The clock stands still at `start` (and durations are 0.0) while it lives.
class StillClock {
public:
    explicit StillClock(const core::DateTime& start)
        : m_previous(core::setClock(core::Clock{[start] { return start; }, [] { return 0.0; }})) {}
    ~StillClock() { core::setClock(m_previous); }
    StillClock(const StillClock&) = delete;
    StillClock& operator=(const StillClock&) = delete;

private:
    core::Clock m_previous;
};

core::DateTime caseClock() {
    core::DateTime t;
    t.year = 2026, t.month = 11, t.day = 25, t.hour = 12, t.minute = 0, t.second = 0;
    return t;
}

// The planner in a small main window (RNAdo's central area, W3-A).
struct Window {
    QMainWindow main;
    PlannerWidget* planner = nullptr;

    explicit Window(FakeHost& host, const workflow::Generators* generators = nullptr) {
        planner = new PlannerWidget(host, &main, generators);
        main.setCentralWidget(planner);
        main.setWindowTitle(QStringLiteral("Project Planner"));
        main.resize(1400, 860);  // MDATK's default size
        main.show();
        if (!QTest::qWaitForWindowExposed(&main)) qWarning("the window was not exposed");
        QCoreApplication::processEvents();
    }
    PlannerCanvas* canvas() const { return planner->canvas(); }
    QWidget* control(const char* key) const { return planner->control(QString::fromLatin1(key)); }
    void click(const char* key) const {
        auto* b = qobject_cast<QAbstractButton*>(control(key));
        if (!b) throw guitest::CaseError(std::string("no button planner.") + key);
        b->click();
        settle();
    }
    void settle() const {
        QCoreApplication::processEvents();
        planner->settle();
    }
    QPoint at(QPointF model) const { return canvas()->toWidget(model).toPoint(); }
    const core::PlanNode& node(const std::string& id) const {
        const core::PlanNode* n = planner->node(id);
        if (!n) throw guitest::CaseError("no step " + id);
        return *n;
    }
    QPointF port(const std::string& id, const std::string& port, bool output) const {
        const std::optional<QPointF> p = canvas()->portPosition(id, port, output);
        if (!p) throw guitest::CaseError("no port " + id + "." + port);
        return *p;
    }
    void drag(QPointF from, QPointF to) const {
        QTest::mousePress(canvas(), Qt::LeftButton, Qt::NoModifier, at(from));
        QTest::mouseMove(canvas(), at(to));
        QTest::mouseRelease(canvas(), Qt::LeftButton, Qt::NoModifier, at(to));
        settle();
    }
    void clickNode(const std::string& id) const {
        const core::PlanNode& n = node(id);
        QTest::mouseClick(canvas(), Qt::LeftButton, Qt::NoModifier, at(QPointF(n.x + 20, n.y + 10)));
        settle();
    }
    // An action of the canvas' context menu at `model`.
    void menu(QPointF model, const QString& name) const {
        std::unique_ptr<QMenu> m = canvas()->contextMenu(model);
        QAction* action = m->findChild<QAction*>(name);
        if (!action) throw guitest::CaseError("no menu item " + name.toStdString());
        action->trigger();
        settle();
    }
    void triggerAction(const QString& name) const {
        QAction* action = planner->findChild<QAction*>(name);
        if (!action) throw guitest::CaseError("no action " + name.toStdString());
        action->trigger();
        settle();
    }
};

int nodeIndex(const core::ProjectDocument& doc, const std::string& id) {
    const auto& nodes = doc.project().workflow.nodes;
    for (std::size_t k = 0; k < nodes.size(); ++k) {
        if (nodes[k].id == id) return static_cast<int>(k);
    }
    throw guitest::CaseError("no step " + id);
}

core::Value withPlaceholders(const core::Value& v, const fs::path& caseDir) {
    if (const std::string* s = v.get<std::string>()) return core::Value(guitest::placeholders(*s, caseDir, caseDir / "nowhere"));
    if (const core::Array* a = v.get<core::Array>()) {
        core::Array out;
        for (const core::Value& x : *a) out.push_back(withPlaceholders(x, caseDir));
        return core::Value(std::move(out));
    }
    if (const core::Table* t = v.get<core::Table>()) {
        core::Table out;
        for (const auto& [k, x] : *t) out.emplace_back(k, withPlaceholders(x, caseDir));
        return core::Value(std::move(out));
    }
    return v;
}

// WG-17's warning (a Windows path in a script for Linux / WSL) is Windows-only, and MDATK's cases
// were recorded on Linux, where the case directory's paths are no Windows paths: the planner's
// status without the `count` of them in its warnings ...
std::string withoutWindowsPathWarnings(std::string status, int count) {
    if (count == 0) return status;
    const std::string tail = " warnings · ";
    const std::size_t end = status.find(tail);
    if (end == std::string::npos) return status;
    std::size_t start = end;
    while (start > 0 && status[start - 1] >= '0' && status[start - 1] <= '9') --start;
    const int warnings = std::stoi(status.substr(start, end - start));
    return status.replace(start, end - start, std::to_string(warnings - count));
}

// ... and a plan file without them: their lines in a step's "Checks:", and the "Checks:" that has
// nothing else (with the blank line after it)
std::string withoutWindowsPathWarnings(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        const std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (line.find(workflow::kWindowsPathWarning) == std::string::npos) lines.push_back(line);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    std::string out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (lines[i] == "Checks:" && i + 1 < lines.size() && lines[i + 1].empty()) {
            ++i;  // and its blank line
            continue;
        }
        out += lines[i];
        if (i + 1 < lines.size()) out += '\n';
    }
    return out;
}

// MDATK's wf_snapshot of the planner (make_gui_cases.py)
core::Value plannerSnapshot(const PlannerWidget& p) {
    const core::WorkflowParams& wf = p.workflow();
    core::Array nodes, edges, issues;
    int windowsPathWarnings = 0;
    for (const core::PlanNode& n : wf.nodes) {
        nodes.emplace_back(core::Array{n.id, n.tool, n.step, n.title, n.x, n.y});
    }
    for (const core::PlanEdge& e : wf.edges) edges.emplace_back(core::Array{e.source, e.output, e.target, e.input});
    if (const workflow::Plan* plan = p.plan()) {
        for (const auto& [id, issue] : plan->allIssues()) {
            if (issue.message.find(workflow::kWindowsPathWarning) != std::string::npos) {  // WG-17's Windows-only warning: MDATK's cases were recorded on Linux
                ++windowsPathWarnings;
                continue;
            }
            const workflow::ResolvedStep* step = id.empty() ? nullptr : plan->step(id);
            issues.emplace_back(core::Array{step ? step->label : std::string("plan"), issue.level, issue.message});
        }
    }
    return core::Value(core::Table{
        {"open", true},
        {"nodes", std::move(nodes)},
        {"edges", std::move(edges)},
        {"issues", std::move(issues)},
        {"naming", core::Table{{"project", wf.project_name},
                               {"stamp", wf.stamp},
                               {"use_stamp", wf.use_stamp},
                               {"step_dirs", wf.step_dirs},
                               {"shown", p.stampText().toStdString()}}},
        {"status", withoutWindowsPathWarnings(p.statusText().toStdString(), windowsPathWarnings)}});
}

// A project file as compared: the lines `saved = ...` and `time = ...` masked (the clock's readings,
// see the top), and arrays on one line (the writer puts an array on several lines when it is longer
// than 88 characters, so whether it does depends on the length of the case directory's path).
std::string maskTimes(const std::string& text) {
    std::istringstream in(text);
    std::string line, out;
    std::string array;  // an array being joined: "key = [a, b"
    bool first = true;
    while (std::getline(in, line)) {
        if (!array.empty()) {
            if (line == "]") {
                out += array + "]\n";
                array.clear();
                continue;
            }
            std::string item = line.substr(line.find_first_not_of(' '));
            if (!item.empty() && item.back() == ',') item.pop_back();
            array += (first ? "" : ", ") + item;
            first = false;
            continue;
        }
        if (line.size() > 4 && line.compare(line.size() - 4, 4, " = [") == 0 && line[0] != '#') {
            array = line;
            first = true;
            continue;
        }
        if (line.rfind("saved = ", 0) == 0 || line.rfind("time = ", 0) == 0) line = line.substr(0, line.find('=')) + "= <TIME>";
        out += line + "\n";
    }
    return out + array;
}

// ---- replaying a recorded case ----------------------------------------------------------------

struct Replay {
    guitest::GuiCase c;
    QTemporaryDir tmp;
    fs::path dir;
    FakeHost host;
    std::optional<Window> window;
    core::Array snapshots;
    std::vector<std::string> skipped;  // what this replay leaves to others (the wizard's snapshot)
    std::vector<double> templateZooms;  // the canvas's zoom after each template

    explicit Replay(const std::string& name) {
        const fs::path cases = kData / "gui";
        c = guitest::loadCase(cases / (name + ".json"), cases);
        dir = core::pathFromUtf8(tmp.path().toStdString());
        guitest::prepareCase(c, kData, dir);
    }

    void run() {
        const fs::path cwd = fs::current_path();
        fs::current_path(dir);
        const StillClock clock(c.clock.value_or(caseClock()));
        if (!c.start.empty()) host.open(dir / core::pathFromUtf8(c.start));
        host.log.clear();  // the case's log starts after the start (MDATK's "... ready." left out)
        int k = 0;
        for (const core::Value& a : c.actions) {
            host.recorder().action = k;
            const core::Value* answers = a.find("answers");
            host.recorder().answers = answers ? *answers : core::Value();
            try {
                act(a, k);
            } catch (const std::exception& e) {
                fs::current_path(cwd);
                throw guitest::CaseError("action " + std::to_string(k) + " (" + a.find("action")->stringOr() + "): " + e.what());
            }
            ++k;
        }
        if (window) window->settle();
        fs::current_path(cwd);
    }

    void act(const core::Value& a, int k) {
        const std::string what = a.find("action")->stringOr();
        const auto text = [&](const char* key) { return a.find(key) ? a.find(key)->stringOr() : std::string(); };
        const auto number = [&](const core::Value* v) {
            if (const double* d = v->get<double>()) return *d;
            return static_cast<double>(*v->get<std::int64_t>());
        };
        if (what == "wf.planner.open") {
            window.emplace(host);
            return;
        }
        if (what == "snapshot") {
            core::Table rec{{"action", static_cast<std::int64_t>(k)}};
            if (const core::Value* keys = a.find("keys"); keys && keys->size() > 0) {
                core::Table values;
                for (const core::Value& key : *keys->get<core::Array>()) {
                    values.emplace_back(key.stringOr(), withPlaceholders(host.document().get(key.stringOr()), dir));
                }
                rec.emplace_back("values", core::Value(std::move(values)));
            }
            if (const core::Value* spec = a.find("workflow")) {
                core::Table wfRec;
                if (const core::Value* pl = spec->find("planner"); pl && pl->get<bool>() && *pl->get<bool>()) {
                    wfRec.emplace_back("planner", withPlaceholders(plannerSnapshot(*window->planner), dir));
                }
                if (spec->find("wizard")) skipped.push_back("snapshot " + std::to_string(k) + ": the wizard's (W3-C)");
                rec.emplace_back("workflow", core::Value(std::move(wfRec)));
            }
            snapshots.emplace_back(std::move(rec));
            return;
        }
        if (what == "save") {
            if (window) window->settle();
            host.saveProject(false);
            if (window) window->settle();
            return;
        }
        if (what == "open") {
            host.open(dir / core::pathFromUtf8(text("path")));
            if (window) window->settle();
            return;
        }
        Window& w = *window;
        const core::ProjectDocument& doc = host.document();
        if (what == "wf.planner.template") {
            w.triggerAction(QStringLiteral("planner.template.") + qs(text("name")));
            templateZooms.push_back(w.canvas()->zoom());
        } else if (what == "wf.planner.add") {  // MDATK's add_step at a place: the canvas menu there
            w.menu(QPointF(number(a.find("x")), number(a.find("y"))), QStringLiteral("planner.menu.add.") + qs(text("tool")));
        } else if (what == "wf.planner.connect") {
            const core::Array& s = *a.find("source")->get<core::Array>();
            const core::Array& t = *a.find("target")->get<core::Array>();
            w.drag(w.port(s[0].stringOr(), s[1].stringOr(), true), w.port(t[0].stringOr(), t[1].stringOr(), false));
        } else if (what == "wf.planner.move") {
            const core::PlanNode& n = w.node(text("node"));
            const core::Array& by = *a.find("by")->get<core::Array>();
            const QPointF from(n.x + 20, n.y + 10);
            w.drag(from, from + QPointF(number(&by[0]), number(&by[1])));
        } else if (what == "wf.planner.files") {  // the wizard's Files page (W3-C) sets them
            std::string path = text("path");
            const std::string marker = "{case_dir}";
            path.replace(path.find(marker), marker.size(), core::pathToUtf8(dir));
            host.document().set("workflow.nodes." + std::to_string(nodeIndex(doc, text("node"))) + ".files." + text("port"),
                                core::Value(path));
        } else if (what == "wf.planner.settings") {  // the wizard's forms (W3-C) set them
            const int i = nodeIndex(doc, text("node"));
            host.document().edit("Settings", [&](core::Project& p) {
                for (const auto& [key, value] : *a.find("values")->get<core::Table>()) {
                    bool set = false;
                    for (auto& [k2, v2] : p.workflow.nodes[static_cast<std::size_t>(i)].settings) {
                        if (k2 == key) v2 = value, set = true;
                    }
                    if (!set) p.workflow.nodes[static_cast<std::size_t>(i)].settings.emplace_back(key, value);
                }
            });
        } else if (what == "wf.planner.select") {
            w.clickNode(text("node"));
        } else if (what == "wf.planner.delete") {
            w.click("delete");
        } else if (what == "wf.planner.note") {
            w.clickNode(text("node"));
            auto* note = qobject_cast<QPlainTextEdit*>(w.control("d_note"));
            note->setFocus();
            QTest::keyClicks(note, qs(text("text")));
        } else if (what == "wf.planner.details") {
            w.clickNode(text("node"));
            guitest::typeField(w.control("d_name"), qs(text("title")));
            guitest::setField(w.control("d_step"), *a.find("step"));
        } else if (what == "wf.planner.write") {
            w.click("write");
        } else if (what == "wf.planner.wizard") {
            const core::PlanNode& n = w.node(text("node"));
            QTest::mouseDClick(w.canvas(), Qt::LeftButton, Qt::NoModifier, w.at(QPointF(n.x + 20, n.y + 10)));
            if (host.wizards.empty() || host.wizards.back() != text("node")) throw guitest::CaseError("the wizard was not opened");
        } else if (what == "wf.wizard.title") {  // the wizard's Title (W3-C)
            host.document().set("workflow.nodes." + std::to_string(nodeIndex(doc, text("node"))) + ".title",
                                core::Value(text("text")));
        } else if (what == "wf.planner.use_for_analysis") {
            const core::PlanNode& n = w.node(text("node"));
            w.menu(QPointF(n.x + 20, n.y + 10), QStringLiteral("planner.menu.use_for_analysis"));
        } else if (what == "wf.planner.new_stamp") {
            w.click("new_stamp");
        } else if (what == "wf.planner.naming") {
            if (a.find("project")) guitest::typeField(w.control("project_entry"), qs(text("project")));
            if (a.find("stamp")) guitest::setField(w.control("stamp_check"), *a.find("stamp"));
            if (a.find("folders")) guitest::setField(w.control("folders_check"), *a.find("folders"));
        } else {
            throw guitest::CaseError("unknown action " + what);
        }
        w.settle();
    }

    // Every mismatch with the case's expectations, one per line.
    std::string check() {
        std::string problems;
        std::set<std::string> expectedPlanFiles;
        for (const auto& [name, source] : c.expected) {
            const fs::path written = dir / core::pathFromUtf8(name);
            if (name.rfind("plans/", 0) == 0) expectedPlanFiles.insert(name);
            if (!fs::exists(written)) {
                problems += name + ": was not written\n";
                continue;
            }
            std::string actual = guitest::normalise(readFile(written), dir);
            std::string expected = guitest::normalise(readFile(kData / core::pathFromUtf8(source)), {});
            if (name.ends_with(".toml")) {
                actual = maskTimes(actual);
                expected = maskTimes(expected);
            } else {
                actual = withoutWindowsPathWarnings(workflow::maskVersionAndDates(actual));
            }
            if (const std::string d = guitest::compareText(actual, expected); !d.empty()) problems += name + ": " + d + "\n";
        }
        if (fs::exists(dir / "plans")) {  // and nothing else was written there
            for (const auto& entry : fs::recursive_directory_iterator(dir / "plans")) {
                if (!entry.is_regular_file()) continue;
                const std::string name = fs::relative(entry.path(), dir).generic_string();
                if (!expectedPlanFiles.count(name)) problems += name + ": written, not expected\n";
            }
        }
        if (c.log) {
            std::vector<std::string> got;
            for (const std::string& l : host.log) got.push_back(guitest::placeholders(l, dir, dir / "nowhere"));
            if (got != *c.log) {
                problems += "log: expected\n";
                for (const std::string& l : *c.log) problems += "  " + l + "\n";
                problems += "got\n";
                for (const std::string& l : got) problems += "  " + l + "\n";
            }
        }
        const core::Value* questions = c.outcome.find("questions");
        const core::Array none;
        const core::Array& wantQuestions = questions ? *questions->get<core::Array>() : none;
        const core::Array& gotQuestions = host.recorder().questions;
        if (!guitest::sameValue(core::Value(wantQuestions), core::Value(gotQuestions))) {
            problems += "questions differ: got " + std::to_string(gotQuestions.size()) + ", expected " +
                        std::to_string(wantQuestions.size()) + "\n";
            for (const core::Value& q : gotQuestions) problems += "  got " + q.find("detail")->stringOr() + "\n";
        }
        const core::Value* dialogs = c.outcome.find("dialogs");
        const core::Array& wantDialogs = dialogs ? *dialogs->get<core::Array>() : none;
        const core::Array& gotDialogs = host.recorder().dialogs;
        if (!guitest::sameValue(core::Value(wantDialogs), core::Value(gotDialogs))) {
            problems += "dialogs differ: got " + std::to_string(gotDialogs.size()) + "\n";
            for (const core::Value& d : gotDialogs) problems += "  " + d.find("text")->stringOr() + ": " + d.find("detail")->stringOr() + "\n";
        }
        if (const core::Value* snaps = c.outcome.find("snapshots")) {
            for (const core::Value& want : *snaps->get<core::Array>()) {
                const std::int64_t action = *want.find("action")->get<std::int64_t>();
                const core::Value* got = nullptr;
                for (const core::Value& s : snapshots) {
                    if (*s.find("action")->get<std::int64_t>() == action) got = &s;
                }
                if (!got) {
                    problems += "snapshot " + std::to_string(action) + ": not taken\n";
                    continue;
                }
                if (const core::Value* values = want.find("values"); values && !guitest::sameValue(*values, *got->find("values"))) {
                    problems += "snapshot " + std::to_string(action) + ": values differ\n";
                }
                const core::Value* wantPlanner = want.path({"workflow", "planner"});
                const core::Value* gotPlanner = got->path({"workflow", "planner"});
                if (wantPlanner && (!gotPlanner || !guitest::sameValue(*wantPlanner, *gotPlanner))) {
                    problems += "snapshot " + std::to_string(action) + ": the planner differs\n";
                    for (const char* key : {"nodes", "edges", "issues", "naming", "status"}) {
                        const core::Value* a = wantPlanner->find(key);
                        const core::Value* b = gotPlanner ? gotPlanner->find(key) : nullptr;
                        if (!b || !guitest::sameValue(*a, *b)) {
                            problems += std::string("  ") + key + ": expected " + core::toJson(*a) + "\n    got " +
                                        (b ? core::toJson(*b) : std::string("nothing")) + "\n";
                        }
                    }
                }
            }
        }
        return problems;
    }
};

QString accessibleNameOf(QWidget* w) {
    QAccessibleInterface* iface = QAccessible::queryAccessibleInterface(w);
    return iface ? iface->text(QAccessible::Name).trimmed() : QString();
}

// A project in a directory of its own: the default project saved there, the current directory.
struct Fixture {
    QTemporaryDir tmp;
    fs::path dir, cwd;
    FakeHost host;
    std::optional<StillClock> clock;
    std::optional<Window> window;

    Fixture() {
        dir = core::pathFromUtf8(tmp.path().toStdString());
        cwd = fs::current_path();
        fs::current_path(dir);
        clock.emplace(caseClock());
        fs::copy_file(kData / "gui/workflow/planner_template_connect_write/in/p.mdatk.toml", dir / "p.mdatk.toml");
        fs::copy_file(kData / "workflow/fixtures/d_duplex.pdb", dir / "model.pdb");
        host.open(dir / "p.mdatk.toml");
        window.emplace(host);
    }
    ~Fixture() {
        window.reset();
        fs::current_path(cwd);
    }
    PlannerWidget& planner() { return *window->planner; }
    core::ProjectDocument& doc() { return host.document(); }
    const core::WorkflowParams& wf() { return doc().project().workflow; }
    // The amber template with a structure and a secondary structure: no errors
    void amberPlan() {
        window->triggerAction(QStringLiteral("planner.template.amber"));
        doc().set("workflow.nodes.0.files.structure", core::Value(core::pathToUtf8(dir / "model.pdb")));
        doc().edit("Settings", [](core::Project& p) {
            p.workflow.nodes[1].settings.emplace_back("sequence", "GGGCAC GUGCCC");
            p.workflow.nodes[1].settings.emplace_back("dotbracket", "(((((( ))))))");
        });
        window->settle();
    }
};

}  // namespace

class PlannerTests : public QObject {
    Q_OBJECT

private slots:
    // ---- the recorded cases ----
    void recordedCases_data() {
        QTest::addColumn<QString>("name");
        for (const char* name : {"planner_template_connect_write", "planner_delete_and_roundtrip", "planner_naming_and_errors"}) {
            QTest::newRow(name) << QStringLiteral("workflow/%1").arg(QLatin1String(name));
        }
    }
    void recordedCases() {
        QFETCH(QString, name);
        Replay replay(name.toStdString());
        replay.run();
        if (replay.window) {
            guitest::saveScreenshot(&replay.window->main, shotDir(),
                                    "planner-" + name.section(QLatin1Char('/'), 1).toStdString());
        }
        const std::string problems = replay.check();
        for (const std::string& s : replay.skipped) qInfo("not compared: %s", s.c_str());
        if (!problems.empty()) QFAIL(problems.c_str());
        if (name.endsWith(QStringLiteral("planner_template_connect_write"))) {
            QVERIFY(!replay.templateZooms.empty());
            QVERIFY2(replay.templateZooms[0] < 1.0, qPrintable(QString::number(replay.templateZooms[0])));  // zoomed to fit
        }
    }

    // ---- test_workflow_gui.py test_selecting_a_step_keeps_the_scroll_position ----
    void selectingAStepKeepsTheScrollPosition() {
        Fixture f;
        Window& w = *f.window;
        w.main.resize(1100, 600);
        w.main.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w.main));
        std::vector<std::string> ids;
        for (int k = 0; k < 6; ++k) {
            w.menu(QPointF(60 + 500 * (k % 3), 60 + 450 * k), QStringLiteral("planner.menu.add.note"));
            ids.push_back(f.wf().nodes.back().id);
        }
        QCOMPARE(f.wf().nodes.size(), std::size_t{6});
        QTest::qWait(100);
        QScrollBar* h = f.planner().scrollArea()->horizontalScrollBar();
        QScrollBar* v = f.planner().scrollArea()->verticalScrollBar();
        QVERIFY2(v->maximum() > 1500, qPrintable(QString::number(v->maximum())));  // upper > page size + 1500
        const double zoom = w.canvas()->zoom();
        for (const std::size_t k : {std::size_t{4}, std::size_t{5}, std::size_t{2}}) {  // the first click focuses the canvas
            const core::PlanNode node = w.node(ids[k]);
            h->setValue(std::min(static_cast<int>(node.x * zoom - 40), h->maximum()));
            v->setValue(static_cast<int>(node.y * zoom - 40));
            QTest::qWait(50);
            const std::pair<int, int> before{h->value(), v->value()};
            QTest::mouseClick(w.canvas(), Qt::LeftButton, Qt::NoModifier, w.at(QPointF(node.x + 30, node.y + 15)));
            w.settle();
            QTest::qWait(50);
            QCOMPARE(w.canvas()->selectedNode(), ids[k]);
            QCOMPARE((std::pair<int, int>{h->value(), v->value()}), before);
        }
        QVERIFY(w.canvas()->hasFocus());  // the Delete key still reaches the canvas
    }

    // ---- test_gui.py test_value_widgets_ignore_the_mouse_wheel: the planner window ----
    void valueWidgetsIgnoreTheMouseWheel() {
        Fixture f;
        Window& w = *f.window;
        w.triggerAction(QStringLiteral("planner.template.amber"));
        w.clickNode("n2");  // the details of a step shown
        QStringList missing;
        int seen = 0;
        for (QWidget* c : w.main.findChildren<QWidget*>()) {
            const bool value = qobject_cast<QAbstractSpinBox*>(c) || qobject_cast<QComboBox*>(c) ||
                               (qobject_cast<QAbstractSlider*>(c) && !qobject_cast<QScrollBar*>(c));
            if (!value) continue;
            ++seen;
            if (!app::forms::hasWheelGuard(c)) {
                missing << QStringLiteral("%1 '%2'").arg(QLatin1String(c->metaObject()->className()), c->objectName());
            }
        }
        QVERIFY2(seen > 0, "no value widgets in the planner");
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QLatin1Char('\n'))));
    }

    // ---- undo / redo (PL-01) ----
    void everyEditIsUndoable() {
        Fixture f;
        Window& w = *f.window;
        QVERIFY(!f.doc().isModified());
        w.triggerAction(QStringLiteral("planner.template.amber"));
        QCOMPARE(f.wf().nodes.size(), std::size_t{4});
        QVERIFY(f.doc().isModified());
        QCOMPARE(QString::fromStdString(f.doc().undoLabel()), QStringLiteral("Add template"));
        f.doc().undo();
        w.settle();
        QVERIFY(f.wf().nodes.empty());
        QVERIFY(!f.doc().isModified());
        QCOMPARE(f.planner().statusText().left(31), QStringLiteral("0 steps · 0 connections · 0 err"));
        f.doc().redo();
        w.settle();
        QCOMPARE(f.wf().nodes.size(), std::size_t{4});
        QCOMPARE(f.wf().edges.size(), std::size_t{6});

        // a connection dragged, undone
        w.menu(QPointF(900, 420), QStringLiteral("planner.menu.add.vmd"));
        const std::string vmd = f.wf().nodes.back().id;
        w.drag(w.port("n1", "pdb", true), w.port(vmd, "topology", false));
        QCOMPARE(f.wf().edges.size(), std::size_t{7});
        QCOMPARE(QString::fromStdString(f.doc().undoLabel()), QStringLiteral("Connect"));
        f.doc().undo();
        w.settle();
        QCOMPARE(f.wf().edges.size(), std::size_t{6});

        // a move: position and order back
        const core::PlanNode before = w.node("n3");
        w.drag(QPointF(before.x + 20, before.y + 10), QPointF(before.x + 120, before.y + 60));
        QCOMPARE(w.node("n3").x, before.x + 100);
        QCOMPARE(f.wf().nodes.back().id, std::string("n3"));
        f.doc().undo();
        w.settle();
        QCOMPARE(w.node("n3").x, before.x);
        QCOMPARE(f.wf().nodes[2].id, std::string("n3"));

        // a title typed is one step; the step number another
        w.clickNode("n2");
        guitest::typeField(w.control("d_name"), QStringLiteral("Helix restraints"));
        w.settle();
        QCOMPARE(w.node("n2").title, std::string("Helix restraints"));
        QCOMPARE(QString::fromStdString(f.doc().undoLabel()), QStringLiteral("Set the step's title"));
        f.doc().undo();
        w.settle();
        QCOMPARE(w.node("n2").title, std::string());
        QCOMPARE(qobject_cast<QLineEdit*>(w.control("d_name"))->text(), QString());  // the field follows

        // naming bar
        guitest::typeField(w.control("project_entry"), QStringLiteral("my plan"));
        w.settle();
        QCOMPARE(f.wf().project_name, std::string("my plan"));
        f.doc().undo();
        w.settle();
        QCOMPARE(f.wf().project_name, std::string("apt1"));
        QCOMPARE(qobject_cast<QLineEdit*>(w.control("project_entry"))->text(), QStringLiteral("apt1"));
        guitest::setField(w.control("folders_check"), core::Value(false));
        QVERIFY(!f.wf().step_dirs);
        f.doc().undo();
        w.settle();
        QVERIFY(f.wf().step_dirs);
        QVERIFY(qobject_cast<QCheckBox*>(w.control("folders_check"))->isChecked());
        // cluster mode (milestone 8 W1-D, WG-31): off by default, an undoable edit of the plan setting
        QVERIFY(!qobject_cast<QCheckBox*>(w.control("cluster_check"))->isChecked());
        QVERIFY(!f.wf().cluster_mode.has_value());
        guitest::setField(w.control("cluster_check"), core::Value(true));
        QCOMPARE(f.wf().cluster_mode.value_or(false), true);
        f.doc().undo();
        w.settle();
        QVERIFY(!f.wf().cluster_mode.value_or(false));
        QVERIFY(!qobject_cast<QCheckBox*>(w.control("cluster_check"))->isChecked());

        // delete a box and its connections, then undo
        w.clickNode("n3");
        w.click("delete");
        QVERIFY(f.planner().node("n3") == nullptr);
        QCOMPARE(f.wf().edges.size(), std::size_t{1});
        f.doc().undo();
        w.settle();
        QVERIFY(f.planner().node("n3") != nullptr);
        QCOMPARE(f.wf().edges.size(), std::size_t{6});

        // New stamp, Arrange, Duplicate
        w.click("new_stamp");
        QCOMPARE(f.wf().stamp, std::string("20261125-1201"));  // WG-15: not the stamp shown before
        f.doc().undo();
        w.settle();
        QCOMPARE(f.wf().stamp, std::string());
        w.click("arrange");
        QCOMPARE(QString::fromStdString(f.doc().undoLabel()), QStringLiteral("Arrange"));
        f.doc().undo();
        w.menu(QPointF(w.node("n1").x + 20, w.node("n1").y + 10), QStringLiteral("planner.menu.duplicate"));
        QCOMPARE(f.wf().nodes.back().x, w.node("n1").x + 30);
        QCOMPARE(f.wf().nodes.back().step, std::int64_t{5});  // after vmd's 4
        QCOMPARE(f.planner().canvas()->selectedNode(), f.wf().nodes.back().id);
        f.doc().undo();
        w.settle();
        QVERIFY(f.planner().canvas()->selectedNode().empty());  // the box is gone: so is the selection
    }

    // ---- PL-02: Delete connection deletes only the connection ----
    void deleteConnectionKeepsTheSelectedBox() {
        Fixture f;
        Window& w = *f.window;
        w.triggerAction(QStringLiteral("planner.template.amber"));
        w.clickNode("n2");
        QCOMPARE(f.planner().canvas()->selectedNode(), std::string("n2"));
        // the middle of the connection n1 topology -> n3 topology
        const QPointF a = w.port("n1", "topology", true), b = w.port("n3", "topology", false);
        const app::workflow_gui::Curve curve = app::workflow_gui::edgeCurve(a, b);
        const QPointF mid = 0.125 * curve.p0 + 0.375 * curve.p1 + 0.375 * curve.p2 + 0.125 * curve.p3;
        std::unique_ptr<QMenu> m = f.planner().canvas()->contextMenu(mid);
        QVERIFY(f.planner().canvas()->selectedNode().empty());
        QVERIFY(f.planner().canvas()->selectedEdge().has_value());
        m->findChild<QAction*>(QStringLiteral("planner.menu.delete_connection"))->trigger();
        w.settle();
        QCOMPARE(f.wf().nodes.size(), std::size_t{4});
        QCOMPARE(f.wf().edges.size(), std::size_t{5});
    }

    // ---- the keyboard (PL-06, WN-13) ----
    void keyboardUseOfTheCanvas() {
        Fixture f;
        Window& w = *f.window;
        w.triggerAction(QStringLiteral("planner.template.amber"));
        w.menu(QPointF(900, 420), QStringLiteral("planner.menu.add.vmd"));
        const std::string vmd = f.wf().nodes.back().id;
        PlannerCanvas* canvas = w.canvas();
        canvas->setFocus();
        QVERIFY(canvas->hasFocus());
        const auto key = [&](Qt::Key k, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            QTest::keyClick(canvas, k, mods);
            w.settle();
        };
        key(Qt::Key_Escape);
        QVERIFY(canvas->selectedNode().empty());
        key(Qt::Key_Home);  // the first box in plan order
        QCOMPARE(canvas->selectedNode(), std::string("n1"));
        QVERIFY(accessibleNameOf(canvas) == QStringLiteral("Plan canvas"));
        QVERIFY(canvas->accessibleDescription().startsWith(QStringLiteral("Selected step: 01 · Amber · system build")));
        key(Qt::Key_Down);  // the box below
        QCOMPARE(canvas->selectedNode(), std::string("n2"));
        key(Qt::Key_End);
        const std::string last = f.planner().boxOrder().back();
        QCOMPARE(canvas->selectedNode(), last);
        key(Qt::Key_Home);
        key(Qt::Key_Right);  // n2 (below right) or n3 (right): the one more nearly to the right
        QCOMPARE(canvas->selectedNode(), std::string("n3"));
        // Shift+arrows move it; a burst is one undo step
        const double x = w.node("n3").x, y = w.node("n3").y;
        key(Qt::Key_Right, Qt::ShiftModifier);
        key(Qt::Key_Right, Qt::ShiftModifier);
        key(Qt::Key_Down, Qt::ShiftModifier | Qt::ControlModifier);
        QCOMPARE(w.node("n3").x, x + 20);
        QCOMPARE(w.node("n3").y, y + 50);
        QCOMPARE(f.wf().nodes[2].id, std::string("n3"));  // the keyboard keeps the order
        f.doc().undo();
        w.settle();
        QCOMPARE(w.node("n3").x, x);
        QCOMPARE(w.node("n3").y, y);
        // Enter opens the wizard
        canvas->selectNode("n3");
        key(Qt::Key_Return);
        QCOMPARE(f.host.wizards, std::vector<std::string>{"n3"});
        // Page Down selects a connection, Delete deletes it
        key(Qt::Key_PageDown);
        QVERIFY(canvas->selectedEdge().has_value());
        QVERIFY(canvas->selectedNode().empty());
        QCOMPARE(canvas->selectedEdge()->target, f.wf().edges.front().target);
        QVERIFY(canvas->accessibleDescription().startsWith(QStringLiteral("Selected connection: ")));
        key(Qt::Key_PageDown);
        QCOMPARE(canvas->selectedEdge()->input, f.wf().edges[1].input);
        key(Qt::Key_Delete);
        QCOMPARE(f.wf().edges.size(), std::size_t{5});
        // connect from the menu (the Menu key opens it at the selection)
        canvas->selectNode("n1");
        const QPointF centre = canvas->nodeRect(w.node("n1")).center();
        std::unique_ptr<QMenu> menu = canvas->contextMenu(centre);
        QVERIFY(menu->findChild<QMenu*>(QStringLiteral("planner.menu.connect_output")) != nullptr);
        const QString name = QStringLiteral("planner.menu.connect.n1.pdb.%1.topology").arg(qs(vmd));
        QAction* connectAction = menu->findChild<QAction*>(name);
        QVERIFY2(connectAction != nullptr, qPrintable(name));
        QVERIFY(menu->findChild<QAction*>(QStringLiteral("planner.menu.connect.n1.coordinates.%1.topology").arg(qs(vmd))) ==
                nullptr);  // rst7 is no topology: not offered
        connectAction->trigger();
        w.settle();
        QCOMPARE(f.wf().edges.back().source, std::string("n1"));
        QCOMPARE(f.wf().edges.back().target, vmd);
        // + and - zoom
        const double zoom = canvas->zoom();
        key(Qt::Key_Minus);
        QVERIFY(canvas->zoom() < zoom);
        key(Qt::Key_Plus);
        QVERIFY(std::abs(canvas->zoom() - zoom) < 1e-9);
        // Delete deletes the selected box
        canvas->selectNode(vmd);
        key(Qt::Key_Delete);
        QVERIFY(f.planner().node(vmd) == nullptr);
    }

    void everyControlIsNamedAndReachable() {
        Fixture f;
        Window& w = *f.window;
        w.triggerAction(QStringLiteral("planner.template.amber"));
        w.clickNode("n2");
        QList<QWidget*> focusable;
        for (QWidget* c : w.main.findChildren<QWidget*>()) {
            // (a spin box's text part takes the focus through the spin box, its focus proxy)
            if ((c->focusPolicy() & Qt::TabFocus) && c->isVisibleTo(&w.main) && c->isEnabled()) focusable << c;
        }
        QVERIFY(focusable.contains(w.canvas()));
        for (QWidget* c : focusable) {
            QVERIFY2(!accessibleNameOf(c).isEmpty(),
                     qPrintable(QStringLiteral("%1 '%2' has no accessible name").arg(QLatin1String(c->metaObject()->className()), c->objectName())));
        }
        // Tab goes round all of them, the toolbar first, the canvas before the details
        qobject_cast<QWidget*>(w.control("add_step"))->setFocus();
        QList<QWidget*> order;
        for (int k = 0; k < focusable.size() + 5; ++k) {
            QWidget* now = QApplication::focusWidget();
            if (now == nullptr || order.contains(now)) break;
            order << now;
            QTest::keyClick(now, Qt::Key_Tab);
        }
        for (QWidget* c : focusable) {
            if (c->focusProxy() != nullptr) continue;
            QVERIFY2(order.contains(c), qPrintable(QStringLiteral("'%1' is not reached with Tab").arg(c->objectName())));
        }
        QVERIFY(order.indexOf(w.canvas()) > order.indexOf(w.control("folders_check")));
        QVERIFY(order.indexOf(w.canvas()) < order.indexOf(w.control("d_name")));
    }

    // ---- what is drawn fits (also at 150 and 200 %) ----
    void boxesAndBarsFit() {
        Fixture f;
        Window& w = *f.window;
        w.triggerAction(QStringLiteral("planner.template.amber"));
        int k = 0;
        for (const core::StepType& t : core::stepTypes()) {  // every step type once, side by side
            w.menu(QPointF(1300 + 260.0 * (k % 4), 40 + 320.0 * (k / 4)), QStringLiteral("planner.menu.add.") + qs(t.name));
            ++k;
        }
        f.doc().set("workflow.nodes.1.title", core::Value(std::string(120, 'W')));  // a long title is elided
        for (const core::PlanNode& n : f.wf().nodes) {
            const app::workflow_gui::BoxLayout box = w.canvas()->boxLayout(n);
            const QRectF inside = box.box.adjusted(-0.5, -0.5, 0.5, 0.5);
            const QString where = qs(n.id + " " + n.tool);
            QVERIFY2(inside.contains(box.titleRect), qPrintable(where + ": the title"));
            if (box.note) {
                for (const QRectF& r : box.noteLineRects) QVERIFY2(inside.contains(r), qPrintable(where + ": a note line"));
                continue;
            }
            QVERIFY2(box.titleRect.right() <= box.statusCentre.x() - box.statusRadius, qPrintable(where + ": title over the dot"));
            QVERIFY2(inside.contains(box.descriptionRect), qPrintable(where + ": the box text"));
            for (std::size_t i = 0; i < box.ports.size(); ++i) {
                const app::workflow_gui::PortItem& p = box.ports[i];
                QVERIFY2(inside.contains(p.labelRect), qPrintable(where + ": label " + qs(p.name)));
                QVERIFY2(p.labelRect.top() >= box.descriptionRect.bottom() - 1.0, qPrintable(where + ": label over the box text"));
                for (std::size_t j = i + 1; j < box.ports.size(); ++j) {
                    QVERIFY2(!p.labelRect.intersects(box.ports[j].labelRect),
                             qPrintable(where + ": labels " + qs(p.name) + " and " + qs(box.ports[j].name)));
                }
                // the label keeps clear of the port circles of its row
                QVERIFY2(std::abs(p.labelRect.left() - box.box.left()) >= app::workflow_gui::kPortRadius &&
                             std::abs(box.box.right() - p.labelRect.right()) >= app::workflow_gui::kPortRadius,
                         qPrintable(where + ": label on a port"));
            }
        }
        // the bars: every control whole and inside the window, the details inside their pane
        for (const char* bar : {"toolbar", "naming"}) {
            QWidget* b = w.control(bar);
            for (QWidget* c : b->findChildren<QWidget*>()) {
                if (!c->isVisibleTo(b) || qobject_cast<QMenu*>(c)) continue;
                const QRect r(c->mapTo(&w.main, QPoint(0, 0)), c->size());
                QVERIFY2(w.main.rect().contains(r), qPrintable(c->objectName() + QStringLiteral(" leaves the window")));
                if (qobject_cast<QAbstractButton*>(c)) {
                    QVERIFY2(c->width() >= c->sizeHint().width(), qPrintable(c->objectName() + QStringLiteral(" is cut")));
                }
            }
        }
        w.clickNode("n3");
        auto* details = qobject_cast<QScrollArea*>(w.control("details"));
        for (QWidget* c : details->widget()->findChildren<QWidget*>()) {
            if (!c->isVisibleTo(details) || c->parentWidget() == nullptr) continue;
            const QRect r(c->mapTo(details->viewport(), QPoint(0, 0)), c->size());
            QVERIFY2(r.right() <= details->viewport()->width(), qPrintable(c->objectName() + QStringLiteral(" is wider than the details")));
            if (qobject_cast<QAbstractButton*>(c)) {
                QVERIFY2(c->width() >= c->sizeHint().width(), qPrintable(c->objectName() + QStringLiteral(" is cut")));
            }
        }
    }

    void screenshots() {
        const int pct = static_cast<int>(std::lround(qApp->devicePixelRatio() * 100));
        const std::string suffix = "-" + std::to_string(pct);
        Fixture f;
        Window& w = *f.window;
        guitest::saveScreenshot(&w.main, shotDir(), "planner-empty" + suffix);
        f.amberPlan();
        w.menu(QPointF(880, 300), QStringLiteral("planner.menu.add.vmd"));
        const std::string vmd = f.wf().nodes.back().id;
        w.drag(w.port("n1", "pdb", true), w.port(vmd, "topology", false));
        w.menu(QPointF(40, 420), QStringLiteral("planner.menu.add.note"));
        w.clickNode(f.wf().nodes.back().id);
        auto* note = qobject_cast<QPlainTextEdit*>(w.control("d_note"));
        note->setFocus();
        QTest::keyClicks(note, QStringLiteral("check the Mg count"));
        QTest::keyClick(note, Qt::Key_Return);
        QTest::keyClicks(note, QStringLiteral("and the box size"));
        w.settle();
        w.clickNode("n3");
        w.canvas()->setFocus();
        w.settle();
        guitest::saveScreenshot(&w.main, shotDir(), "planner-plan" + suffix);
        w.click("write");
        guitest::saveScreenshot(&w.main, shotDir(), "planner-written" + suffix);
        w.canvas()->setZoom(2.0);
        w.settle();
        w.canvas()->ensureNodeVisible("n3");
        w.settle();
        guitest::saveScreenshot(&w.main, shotDir(), "planner-zoom200" + suffix);
        w.main.resize(900, 700);  // the bars wrap
        w.settle();
        guitest::saveScreenshot(&w.main, shotDir(), "planner-narrow" + suffix);
    }

    // ---- PL-03: Arrange spaces each column by its boxes' heights ----
    void arrangeKeepsBoxesApart() {
        // MDATK 0.0.4.1's rows are 200 units apart, more than any of its own boxes needs (at most 126
        // units tall); a step type with many ports (a user step, D8) is taller: a VMD step with eight
        // outputs here (the other step types without generators: their schemas)
        class ManyOutputs : public workflow::Generator {
        public:
            ManyOutputs() : workflow::Generator("vmd") {}
            std::vector<core::Port> outputPorts(const core::Table&) const override {
                std::vector<core::Port> out;
                for (int k = 0; k < 8; ++k) out.push_back(core::Port{"image" + std::to_string(k), "Image", {"image"}, false, false, ""});
                return out;
            }
        };
        workflow::Generators registry;
        registry.add(std::make_shared<ManyOutputs>());
        Fixture f;
        f.window.reset();
        f.window.emplace(f.host, &registry);
        Window& w = *f.window;
        for (int k = 0; k < 3; ++k) w.triggerAction(QStringLiteral("planner.add_step.vmd"));
        w.triggerAction(QStringLiteral("planner.add_step.amber-md"));
        const double tall = w.canvas()->nodeRect(f.wf().nodes.front()).height();
        QVERIFY2(tall + 20 > 200, "taller than a row of 0.0.4.1's Arrange");
        w.click("arrange");
        for (const core::PlanNode& a : f.wf().nodes) {
            for (const core::PlanNode& b : f.wf().nodes) {
                if (&a == &b) continue;
                QVERIFY2(!w.canvas()->nodeRect(a).adjusted(0, 0, 0, 20).intersects(w.canvas()->nodeRect(b)),
                         qPrintable(qs(a.id + " and " + b.id + " are closer than 20 units")));
            }
        }
        // a column of MDATK's own boxes keeps 0.0.4.1's 200-unit rows
        f.window.reset();
        f.doc().newProject();
        f.window.emplace(f.host);
        for (const char* tool : {"amber-md", "phenix-rsr", "gromacs"}) {
            f.window->triggerAction(QStringLiteral("planner.add_step.") + QLatin1String(tool));
        }
        f.window->click("arrange");
        QCOMPARE(f.wf().nodes[0].y, 40.0);
        QCOMPARE(f.wf().nodes[1].y, 240.0);
        QCOMPARE(f.wf().nodes[2].y, 440.0);
    }

    // ---- PL-04: Open directory ----
    void openFolderSaysWhatHappened() {
        Fixture f;
        Window& w = *f.window;
        std::vector<QString> opened;
        bool succeed = true;
        const app::workflow_gui::OpenFolderFunction previous =
            app::workflow_gui::setOpenFolderFunction([&](const QString& folder) {
                opened.push_back(folder);
                return succeed;
            });
        w.click("open_folder");  // nothing written yet
        QCOMPARE(f.host.recorder().dialogs.size(), std::size_t{1});
        QCOMPARE(qs(f.host.recorder().dialogs.back().find("text")->stringOr()), QStringLiteral("Nothing written yet"));
        QVERIFY(opened.empty());
        f.amberPlan();
        w.click("write");
        w.click("open_folder");
        QCOMPARE(opened.size(), std::size_t{1});
        QCOMPARE(opened.back(), qs(f.planner().planFolder()));
        succeed = false;
        w.click("open_folder");
        QCOMPARE(qs(f.host.recorder().dialogs.back().find("text")->stringOr()), QStringLiteral("Could not open the directory"));
        app::workflow_gui::setOpenFolderFunction(previous);
    }

    // ---- PL-08: Run… writes, then runs what workflow::selectRun leaves ----
    void runStartsTheScriptsOfStepsWithoutErrors() {
        Fixture f;
        Window& w = *f.window;
        w.triggerAction(QStringLiteral("planner.template.amber"));  // 01 and 02 have errors, 03 reads from them
        f.host.recorder().answers = core::Value(core::Table{{"errors", "yes"}});
        w.click("run");
        QCOMPARE(f.host.runs.size(), std::size_t{1});
        QVERIFY(f.host.runs.back().jobs.empty());  // WG-02: nothing that reads from a step with errors
        const auto has = [&](const std::string& start) {
            return std::any_of(f.host.log.begin(), f.host.log.end(), [&](const std::string& l) { return l.rfind(start, 0) == 0; });
        };
        QVERIFY(has("Project Planner: 01 · Amber · system build was not written and is not run: Starting structure"));
        QVERIFY(has("Project Planner: 03 · Amber · MD stages: not started (it reads from a step with errors)"));
        f.doc().undo();  // the stamp the write fixed
        f.doc().undo();
        w.settle();
        f.amberPlan();
        w.click("run");
        QCOMPARE(f.host.runs.size(), std::size_t{2});
        const app::tools::ScriptRunRequest& run = f.host.runs.back();
        QCOMPARE(run.jobs.size(), std::size_t{3});
        QCOMPARE(run.jobs[0].nodeId, std::string("n1"));
        QCOMPARE(run.jobs[2].nodeId, std::string("n3"));
        for (const workflow::ScriptJob& job : run.jobs) QVERIFY2(fs::exists(core::pathFromUtf8(job.path)), job.path.c_str());
        QCOMPARE(run.separate.size(), std::size_t{1});  // the production script, never started
        QVERIFY(run.separate[0].find("amber-prod") != std::string::npos);
        QCOMPARE(f.planner().statusText(), QStringLiteral("The scripts finished"));
        // Run step… of one step
        w.clickNode("n2");
        w.click("d_run");
        QCOMPARE(f.host.runs.back().jobs.size(), std::size_t{1});
        QCOMPARE(f.host.runs.back().jobs[0].nodeId, std::string("n2"));
        // the write is in the step log
        const core::Array log = core::readLog(f.doc().path());
        QVERIFY(!log.empty());
        QCOMPARE(log.back().find("step")->stringOr(), std::string("workflow write"));
    }

    // ---- PL-07: a plan that looks compounds up is written on the job thread; Cancel stops it ----
    void pubchemWritesRunOnTheJobThread() {
        QTcpServer silent;  // accepts and never answers: a lookup waits for its timeout
        QVERIFY(silent.listen(QHostAddress::LocalHost));
        qputenv("MDBRIDGE_PUBCHEM_URL", QStringLiteral("http://127.0.0.1:%1").arg(silent.serverPort()).toUtf8());
        Fixture f;
        Window& w = *f.window;
        w.menu(QPointF(40, 40), QStringLiteral("planner.menu.add.restraint-dicts"));
        f.doc().edit("Settings", [](core::Project& p) {
            for (auto& [key, value] : p.workflow.nodes[0].settings) {
                if (key == "codes_mode") value = core::Value("list");
                if (key == "codes") value = core::Value("XYZ");
                if (key == "pubchem_fetch") value = core::Value(true);
                if (key == "pubchem_ids") value = core::Value("XYZ = 2244");
                if (key == "pubchem_timeout") value = core::Value(1.0);
            }
        });
        w.settle();
        QVERIFY(f.planner().plan() != nullptr);
        const workflow::ResolvedStep* step = f.planner().plan()->step(f.wf().nodes[0].id);
        QVERIFY(step != nullptr);
        QVERIFY2(step->ok(), step->issues.empty() ? "" : step->issues.front().message.c_str());
        QVERIFY(app::workflow_gui::mayUsePubchem(*f.planner().plan()));
        // written in the background, the window answering meanwhile
        std::vector<app::jobs::JobOutcome> outcomes;
        QObject::connect(&f.host.jobs(), &app::jobs::JobRunner::finished,
                         [&](app::jobs::JobOutcome o) { outcomes.push_back(o); });
        w.click("write");
        QVERIFY(f.host.jobs().running());
        QVERIFY(f.planner().writing());
        QVERIFY(silent.waitForNewConnection(30000));
        QVERIFY(f.host.jobs().waitForFinished(std::chrono::seconds(60)));
        QCoreApplication::processEvents();
        QCOMPARE(outcomes.size(), std::size_t{1});
        QCOMPARE(outcomes.back(), app::jobs::JobOutcome::Succeeded);
        QVERIFY(!f.planner().writing());
        QVERIFY(std::any_of(f.host.log.begin(), f.host.log.end(),
                            [](const std::string& l) { return l.rfind("Project Planner: Wrote ", 0) == 0; }));
        const std::string script = readFile(f.dir / "plans/apt1_workflow/01_dicts/apt1_01_dicts_20261125-1200.sh");
        QVERIFY(script.find("WARNING: PubChem 2244 for XYZ not used: PubChem did not answer within 1 s") != std::string::npos);
        // Cancel while the lookup waits: the generators stop, the step log says cancelled
        const std::size_t lines = f.host.log.size();
        w.click("write");
        QVERIFY(f.host.jobs().running());
        QVERIFY(silent.waitForNewConnection(30000));  // the lookup has started (the first one's connection was taken)
        QVERIFY(f.host.jobs().cancel());
        QVERIFY(f.host.jobs().waitForFinished(std::chrono::seconds(60)));
        QCoreApplication::processEvents();
        QCOMPARE(outcomes.size(), std::size_t{2});
        QCOMPARE(outcomes.back(), app::jobs::JobOutcome::Cancelled);
        QCOMPARE(f.host.log.size(), lines);  // nothing reported as written
        QVERIFY(!f.planner().writing());
        QCOMPARE(core::readLog(f.doc().path()).back().find("status")->stringOr(), std::string("cancelled"));
        qunsetenv("MDBRIDGE_PUBCHEM_URL");
    }

    void useForAnalysisNeedsATopology() {
        Fixture f;
        Window& w = *f.window;
        w.menu(QPointF(40, 40), QStringLiteral("planner.menu.add.mdatk"));
        const core::PlanNode& n = f.wf().nodes.back();
        QCOMPARE(qs(core::stepType(n.tool).label), QStringLiteral("MDBridge analysis"));
        w.menu(QPointF(n.x + 20, n.y + 10), QStringLiteral("planner.menu.use_for_analysis"));
        QCOMPARE(qs(f.host.recorder().dialogs.back().find("text")->stringOr()), QStringLiteral("No topology"));
        QVERIFY(f.doc().project().inputs.topology.empty());
    }
};

int main(int argc, char** argv) {
    const QByteArray platform = qgetenv("MDBRIDGE_GUI_TEST_PLATFORM");
    qputenv("QT_QPA_PLATFORM", platform.isEmpty() ? QByteArray("offscreen") : platform);
    QLocale::setDefault(QLocale::c());
    QApplication app(argc, argv);
    QApplication::setStyle(QStringLiteral("Fusion"));
    guitest::useBundledFont();
    PlannerTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "test_planner.moc"
