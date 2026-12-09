// mdbridge_gui_wizard_tests: the script wizard (src/app/gui/workflow/wizard, milestone 7 W3-C) hosted
// by a stand-in for RNAdo through tools::Host: MDATK's two wizard tests replayed from their recorded
// GUI cases (tests/data/gui/workflow/wizard_every_tool, wizard_stage_editor: the snapshots, the
// files written and the project saved), the planner step's wizard of planner_template_connect_write,
// every step type's form building, previewing and writing what the plan engine writes for it
// (tests/data/workflow/cases), the record editor's operations and their undo, opening without an
// edit (Host::withoutEdit), the live preview off the interface thread (typed text included, never a
// PubChem lookup), a step that looks compounds up written as a job, Write and run, the Checks list
// selecting fields, Open directory, following the planner's edits, the keyboard and accessibility rules,
// and screenshots at the scale of the run (ctest gui.wizard.scale150 / scale200; artifacts). Qt
// Test, offscreen.

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <string>
#include <thread>
#include <vector>

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QTreeWidget>
#include <QWheelEvent>

#include "gui/dialogs/prompts.hpp"
#include "gui/forms/field_widgets.hpp"
#include "gui/jobs/job_runner.hpp"
#include "gui/tools/host.hpp"
#include "gui/workflow/wizard/option_fields.hpp"
#include "gui/workflow/wizard/option_form.hpp"
#include "gui/workflow/wizard/record_editor.hpp"
#include "gui/workflow/wizard/wizard_engine.hpp"
#include "gui/workflow/wizard/wizard_window.hpp"
#include "gui_harness.hpp"
#include "mdbridge/core/clock.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_document.hpp"
#include "mdbridge/core/project_file.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/plan.hpp"
#include "mdbridge/workflow/runner.hpp"

namespace fs = std::filesystem;
using namespace mdbridge;
using app::wizard::WizardWindow;
using core::Value;

namespace {

const fs::path kData = core::pathFromUtf8(MDBRIDGE_TEST_DATA);

fs::path shotDir() { return guitest::screenshotDir(core::pathFromUtf8(MDBRIDGE_GUI_SCREENSHOT_DIR)); }

std::string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

QString qs(const std::string& s) { return QString::fromStdString(s); }

// The project file clock standing at `at` (thread-safe: the preview reads it on a worker thread).
class ConstantClock {
public:
    explicit ConstantClock(const core::DateTime& at) {
        m_previous = core::setClock(core::Clock{[at] { return at; }, [] { return 0.0; }});
    }
    ~ConstantClock() { core::setClock(m_previous); }
    ConstantClock(const ConstantClock&) = delete;
    ConstantClock& operator=(const ConstantClock&) = delete;

private:
    core::Clock m_previous;
};

core::DateTime at(int y, int mo, int d, int h, int mi) {
    core::DateTime t;
    t.year = y;
    t.month = mo;
    t.day = d;
    t.hour = h;
    t.minute = mi;
    return t;
}

// RNAdo as the tests see it: a document of its own, the log, the messages, a job runner, the runs
// asked for, and whether changes happen inside withoutEdit.
class FakeHost : public app::tools::Host {
public:
    FakeHost() {
        m_listener = m_document.addListener([this](const core::DocumentChange& change) {
            if (change.kind == core::DocumentChange::Kind::Edit) {
                (m_inside > 0 ? editsInside : editsOutside) += 1;
            }
        });
    }
    ~FakeHost() override { m_document.removeListener(m_listener); }
    QWidget* window() override { return nullptr; }
    core::ProjectDocument& document() override { return m_document; }
    fs::path projectPath() const override { return m_document.path(); }
    void appendLog(const QString& text) override { log << text; }
    void error(const QString& text, const QString& detail) override { errors << text + QStringLiteral(": ") + detail; }
    void info(const QString& text, const QString& detail) override { log << text + detail; }
    bool saveProject(bool) override {
        m_document.save();
        return true;
    }
    app::Prompter& prompter() override { return m_prompter; }
    app::jobs::JobRunner& jobs() override { return m_jobs; }
    void withoutEdit(const std::function<void()>& change) override {
        ++withoutEditCalls;
        ++m_inside;
        change();
        --m_inside;
    }
    bool runScripts(const app::tools::ScriptRunRequest& request, QWidget*,
                    std::function<void(const workflow::ScriptJob&, workflow::JobState)>,
                    std::function<void(app::tools::RunOutcome)>) override {
        runs.push_back(request);
        return true;
    }
    bool scriptsRunning() const override { return false; }
    void stopScripts() override {}
    void useForAnalysis(const std::string&, const std::vector<std::string>&, bool) override {}
    void openWizard(const std::string&) override {}

    QStringList log;
    QStringList errors;
    QStringList jobLog;
    std::vector<app::tools::ScriptRunRequest> runs;
    int withoutEditCalls = 0;
    int editsInside = 0;
    int editsOutside = 0;

private:
    core::ProjectDocument m_document;
    core::ProjectDocument::ListenerId m_listener = 0;
    guitest::RecordingPrompter m_prompter;
    app::jobs::JobRunner m_jobs{[this](const QString& line) { jobLog << line; }};
    int m_inside = 0;
};

// The wizard, deleted at the end of the test (it deletes itself when closed).
struct Wizard {
    QPointer<WizardWindow> w;
    explicit Wizard(WizardWindow* window) : w(window) {
        w->show();
        if (!QTest::qWaitForWindowExposed(w.data())) qWarning("the wizard was not exposed");
        settle();
    }
    ~Wizard() { delete w.data(); }
    WizardWindow* operator->() const { return w.data(); }
    WizardWindow& operator*() const { return *w; }
    void settle() const {
        if (w && !w->waitForPreview()) qWarning("the preview did not settle");
    }
};

const core::PlanNode* nodeOf(FakeHost& host, const WizardWindow& w) {
    return app::wizard::findNode(host.document().project().workflow, w.nodeId(), w.standalone());
}

// An option's editor (the widget a user types into).
QWidget* editorOf(const WizardWindow& w, const std::string& section, const std::string& key) {
    app::forms::FieldWidget* f = w.field(section, key);
    if (!f) qWarning("no field %s.%s", section.c_str(), key.c_str());
    return f ? f->editor() : nullptr;
}

// Enters `value` into an option as a user would (MDATK's setter + change: wf.wizard.set).
void enter(WizardWindow& w, const std::string& section, const std::string& key, const Value& value) {
    app::forms::FieldWidget* f = w.field(section, key);
    if (f == nullptr) throw guitest::CaseError("no field " + section + "." + key);
    if (auto* radio = dynamic_cast<app::wizard::RadioOptionField*>(f)) {
        for (QRadioButton* b : radio->buttons()) {
            if (b->property("mdbridgeChoice").toString() == qs(value.stringOr())) QTest::keyClick(b, Qt::Key_Space);
        }
        return;
    }
    f->editor()->setFocus();
    guitest::setField(f->editor(), value);
}

void typeInto(QWidget* widget, const QString& text) { guitest::typeField(widget, text); }

// ---- the recorded cases ----------------------------------------------------------------------

// `v` without the Null entries of its tables: a project holds no Null (an unset optional is no
// entry), so a record's unset options are missing in the document and Null in the defaults.
Value withoutNulls(const Value& v) {
    if (const core::Array* a = v.get<core::Array>()) {
        core::Array out;
        for (const Value& item : *a) out.push_back(withoutNulls(item));
        return Value(std::move(out));
    }
    if (const core::Table* t = v.get<core::Table>()) {
        core::Table out;
        for (const auto& [k, item] : *t) {
            if (!item.isNull()) out.emplace_back(k, withoutNulls(item));
        }
        return Value(std::move(out));
    }
    return v;
}

// The snapshot MDATK's harness takes of a wizard (make_gui_cases.py wf_snapshot).
Value snapshotOf(FakeHost& host, const WizardWindow& w, const Value& spec, const fs::path& caseDir) {
    const core::PlanNode* n = nodeOf(host, w);
    core::Table rec;
    rec.emplace_back("open", Value(true));
    rec.emplace_back("tool", Value(w.tool()));
    rec.emplace_back("pages", Value(static_cast<std::int64_t>(w.pages()->count())));
    const core::Table defaults = w.stepType().normalise({}, nullptr, [](const std::string&) {});
    core::Table changed;
    for (const auto& [key, value] : n->settings) {
        const Value* d = nullptr;
        for (const auto& [k, v] : defaults) {
            if (k == key) d = &v;
        }
        if (d == nullptr || !guitest::sameValue(withoutNulls(value), withoutNulls(*d))) changed.emplace_back(key, value);
    }
    rec.emplace_back("changed", Value(changed));
    rec.emplace_back("files_in", Value(n->files));
    core::Array issues;
    for (const core::Issue& i : w.issues()) {
        if (i.message.find(workflow::kWindowsPathWarning) != std::string::npos) continue;  // WG-17's Windows-only warning: MDATK's cases were recorded on Linux
        issues.push_back(Value(core::Array{Value(i.level), Value(guitest::placeholders(i.message, caseDir, {}))}));
    }
    rec.emplace_back("issues", Value(issues));
    core::Array files;
    for (const workflow::GeneratedFile& f : w.files()) files.push_back(Value(f.name));
    rec.emplace_back("files", Value(files));
    rec.emplace_back("write", Value(w.button(QStringLiteral("write"))->isEnabled()));
    rec.emplace_back("run", Value(w.button(QStringLiteral("run"))->isEnabled()));
    rec.emplace_back("status", Value(w.statusText().toStdString()));
    rec.emplace_back("title", Value(n->title));
    rec.emplace_back("step", Value(n->step));
    const auto fieldsOf = [&](const char* what, auto test) {
        if (const Value* keys = spec.find(what)) {
            core::Table out;
            for (const Value& k : *keys->get<core::Array>()) {
                const std::string key = k.stringOr();
                const std::size_t dot = key.find('.');
                app::forms::FieldWidget* f = w.field(key.substr(0, dot), key.substr(dot + 1));
                out.emplace_back(key, Value(f != nullptr && test(f)));
            }
            rec.emplace_back(what, Value(out));
        }
    };
    fieldsOf("sensitive", [](QWidget* f) { return f->isEnabled(); });
    fieldsOf("visible", [](QWidget* f) { return !f->isHidden(); });
    if (const Value* preview = spec.find("preview"); preview && preview->get<bool>() && *preview->get<bool>()) {
        rec.emplace_back("preview", Value(core::Table{
                                        {"file", Value(w.previewFile().toStdString())},
                                        {"text", Value(workflow::maskVersionAndDates(w.previewText().toStdString()))}}));
    }
    return Value(rec);
}

// The time lines of a project file ("saved = ...", a log entry's "time = ..."): the harness's clock
// counts MDATK's clock readings, which differ from MDBridge's (a preview on every change); the
// values are not what the wizard decides.
std::string maskTimes(const std::string& text) {
    // line by line (std::regex::multiline is not in MSVC's library)
    static const std::regex line(R"((saved|time) = \d{4}-\d\d-\d\dT\d\d:\d\d:\d\d(\r?))");
    std::string out;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = text.find('\n', start);
        const std::size_t stop = end == std::string::npos ? text.size() : end;
        const std::string piece = text.substr(start, stop - start);
        out += std::regex_match(piece, line) ? std::regex_replace(piece, line, "$1 = <TIME>$2") : piece;
        if (end == std::string::npos) break;
        out += '\n';
        start = end + 1;
    }
    return out;
}

#ifdef _WIN32
// Hand-picked paths "/x/..." are drive-relative on Windows: the plan makes them "C:/x/..."
std::string undrive(const std::string& text) {
    static const std::regex drive(R"([A-Za-z]:[\\/]x[\\/])");
    return std::regex_replace(text, drive, "/x/");
}

// Every "D:/" of an absolute path the plan wrote from a recorded case's POSIX path, as "/" (after any
// character that is no letter, digit or '_': a space, a quote, '=', '(', Tcl's '{')
std::string undriveAll(const std::string& text) {
    static const std::regex drive("(^|[^A-Za-z0-9_])[A-Za-z]:/");
    return std::regex_replace(text, drive, "$1/");
}
#endif

struct CaseReplay {
    guitest::GuiCase c;
    QTemporaryDir tmp;
    fs::path caseDir;
    FakeHost host;
    std::unique_ptr<Wizard> wizard;
    core::Array snapshots;  // {action, workflow: {wizard}}
    std::string problems;

    explicit CaseReplay(const std::string& name)
        : c(guitest::loadCase(kData / "gui" / "workflow" / (name + ".json"), kData / "gui")) {
        caseDir = core::pathFromUtf8(tmp.path().toStdString());
        guitest::prepareCase(c, kData, caseDir);
        host.document().open(caseDir / c.start);
    }

    WizardWindow& w() { return *wizard->w; }

    void run(std::size_t upTo = static_cast<std::size_t>(-1)) {
        for (std::size_t k = 0; k < c.actions.size() && k < upTo; ++k) {
            const Value& a = c.actions[k];
            const std::string what = a.find("action")->stringOr();
            try {
                act(static_cast<int>(k), what, a);
            } catch (const std::exception& e) {
                problems += "action " + std::to_string(k) + " (" + what + "): " + e.what() + "\n";
                return;
            }
        }
    }

    void act(int k, const std::string& what, const Value& a) {
        const auto text = [&](const char* key) { return a.find(key)->stringOr(); };
        if (what == "wf.wizard.open") {
            wizard = std::make_unique<Wizard>(new WizardWindow(host));
            w().selectTool(text("tool"));
        } else if (what == "wf.wizard.tool") {
            w().selectTool(text("tool"));
        } else if (what == "wf.wizard.set") {
            enter(w(), text("section"), text("key"), *a.find("value"));
        } else if (what == "wf.wizard.input") {
            app::wizard::InputFileField* f = w().inputField(text("port"));
            if (f == nullptr) throw guitest::CaseError("no input field " + text("port"));
            typeInto(f->lineEdit(), qs(text("path")));
        } else if (what == "wf.wizard.title") {
            auto* title = w().findChild<QLineEdit*>(qs(w().nodePath() + ".title"));
            if (title == nullptr) throw guitest::CaseError("no title field");
            typeInto(title, qs(text("text")));
        } else if (what == "wf.wizard.write") {
            QTest::mouseClick(w().button(QStringLiteral("write")), Qt::LeftButton);
        } else if (what == "wf.wizard.defaults") {
            QTest::mouseClick(w().button(QStringLiteral("defaults")), Qt::LeftButton);
        } else if (what == "wf.wizard.records") {
            app::wizard::RecordEditor* r = w().records(text("section"));
            if (r == nullptr) throw guitest::CaseError("no records " + text("section"));
            const std::string what2 = text("do");
            if (what2 == "select") {
                const int index = static_cast<int>(*a.find("index")->get<std::int64_t>());
                r->list()->setCurrentItem(r->list()->topLevelItem(index));
            } else if (what2 == "add") {
                for (QAction* action : r->templatesMenu()->actions()) {
                    if (action->data().toString() == qs(text("template"))) action->trigger();
                }
            } else if (what2 == "duplicate" || what2 == "remove") {
                QTest::mouseClick(r->button(qs(what2)), Qt::LeftButton);
            } else if (what2 == "move") {
                const auto by = *a.find("by")->get<std::int64_t>();
                for (std::int64_t n = 0; n < std::abs(by); ++n) {
                    QTest::mouseClick(r->button(by < 0 ? QStringLiteral("up") : QStringLiteral("down")), Qt::LeftButton);
                }
            }
        } else if (what == "snapshot") {
            const Value* spec = a.find("workflow");
            const Value got = snapshotOf(host, w(), *spec, caseDir);
            snapshots.push_back(Value(core::Table{{"action", Value(static_cast<std::int64_t>(k))},
                                                  {"workflow", Value(core::Table{{"wizard", got}})}}));
        } else if (what == "save") {
            host.saveProject(false);
        } else {
            throw guitest::CaseError("unknown action");
        }
        if (wizard) wizard->settle();
    }

    // The snapshots recorded from MDATK (the first `count`, or all).
    std::string compareSnapshots(std::size_t count = static_cast<std::size_t>(-1)) const {
        const core::Array& want = *c.outcome.find("snapshots")->get<core::Array>();
        std::string out;
        for (std::size_t k = 0; k < want.size() && k < count; ++k) {
            if (k >= snapshots.size()) {
                out += "snapshot " + std::to_string(k) + " missing\n";
                continue;
            }
            Value got = snapshots[k];
#ifdef _WIN32
            got = core::parseJson(undrive(core::toJson(got, -1)), "snapshot");
#endif
            if (!guitest::sameValue(want[k], got)) {
                out += "snapshot " + std::to_string(k) + ":\n  expected " + core::toJson(want[k], -1) + "\n  got      " +
                       core::toJson(got, -1) + "\n";
            }
        }
        return out;
    }

    // The files of `expected` as the case has them (times of project files masked, see maskTimes).
    std::string compareFiles() const {
        std::string out;
        for (const auto& [name, source] : c.expected) {
            const fs::path file = caseDir / core::pathFromUtf8(name);
            if (!fs::exists(file)) {
                out += name + ": not written\n";
                continue;
            }
            std::string got = guitest::normalise(readFile(file), caseDir);
            std::string want = guitest::normalise(readFile(kData / core::pathFromUtf8(source)), {});
            if (name.ends_with(".mdatk.toml")) {
                got = maskTimes(got);
                want = maskTimes(want);
            } else {
                got = workflow::maskVersionAndDates(got);
            }
            if (const std::string diff = guitest::compareText(got, want); !diff.empty()) out += name + ": " + diff + "\n";
        }
        return out;
    }
};

// ---- the plan engine's cases (tests/data/workflow/cases) ----------------------------------------

struct EngineCase {
    std::string tool;
    std::string name;
    Value workflow;  // the case's workflow
    Value written;   // result.write.written: plan-relative path -> {text, mode}; Null: none recorded
    core::Table fill;  // settings that clear the case's errors (a step type without an error-free case)
};

// The first case of each generating step type that is one step with hand-picked inputs, no
// fixtures, no errors and written.
std::vector<EngineCase> engineCases() {
    std::vector<EngineCase> out;
    for (const core::StepType& type : core::stepTypes()) {
        if (!type.generates) continue;
        const fs::path file = kData / "workflow" / "cases" / (type.name + ".json");
        const Value all = core::parseJson(readFile(file), core::pathToUtf8(file));
        std::optional<EngineCase> fallback;
        for (const Value& c : *all.find("cases")->get<core::Array>()) {
            const Value& w = *c.find("workflow");
            const Value* fixtures = c.find("fixtures");
            const Value* steps = c.find("result")->find("steps");
            const Value* write = c.find("result")->find("write");
            if (w.find("nodes")->size() != 1 || w.find("edges")->size() != 0 || (fixtures && fixtures->size() != 0) ||
                write == nullptr) {
                continue;
            }
            const Value* x = steps->find("x");
            if (x == nullptr || !*x->find("ok")->get<bool>()) {
                if (!fallback) {  // RNAMake has no case without errors: its bp settings typed
                    EngineCase e{type.name, c.find("name")->stringOr(), w, Value(), {}};
                    for (const Value& issue : *c.find("result")->find("issues")->get<core::Array>()) {
                        const core::Array& i = *issue.get<core::Array>();
                        if (i[1].stringOr() == "error" && i[3].size() == 1) {
                            e.fill.emplace_back((*i[3].get<core::Array>())[0].stringOr(), Value(e.fill.empty() ? "A222-A251" : "A223-A250"));
                        }
                    }
                    fallback = e;
                }
                continue;
            }
            out.push_back(EngineCase{type.name, c.find("name")->stringOr(), w, *write->find("written"), {}});
            fallback.reset();
            break;
        }
        if (fallback) out.push_back(*fallback);
    }
    return out;
}

std::string caseText(const std::string& id) { return readFile(kData / "workflow" / "texts" / (id + ".txt")); }

std::string replaceAll(std::string text, const std::string& from, const std::string& to) {
    for (std::size_t at = text.find(from); !from.empty() && at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

// A PubChem stand-in: what it was asked, on which thread.
struct FakePubchem {
    std::mutex mutex;
    std::vector<std::pair<std::string, std::thread::id>> calls;
};

FakePubchem& fakePubchem() {
    static FakePubchem f;
    return f;
}

const workflow::Generators& stubbedGenerators() {
    static const workflow::Generators registry = [] {
        workflow::Generators g;
        workflow::lua::LoadOptions options;
        options.services.pubchem = [](const std::string& id, double) {
            FakePubchem& f = fakePubchem();
            const std::lock_guard<std::mutex> lock(f.mutex);
            f.calls.emplace_back(id, std::this_thread::get_id());
            return std::string("C1=NC(=C2C(=N1)N(C=N2)[C@@H]3[C@H]([C@H]([C@@H](O3)CO)O)O)N");
        };
        workflow::lua::registerBuiltInSteps(g, options);
        return g;
    }();
    return registry;
}

// A generator whose files take a while (the responsiveness test): amber-md's schema, a sleep.
class SlowGenerator : public workflow::Generator {
public:
    SlowGenerator() : Generator("amber-md") {}
    std::vector<workflow::GeneratedFile> generate(const core::Table&, const workflow::StepContext& ctx) const override {
        std::this_thread::sleep_for(std::chrono::milliseconds(800));
        workflow::GeneratedFile f;
        f.name = ctx.name("slow", "sh");
        f.content = "#!/bin/bash\necho slow\n";
        f.role = std::string(workflow::kRoleRun);
        return {f};
    }
};

QString accessibleNameOf(QWidget* w) {
    QAccessibleInterface* iface = QAccessible::queryAccessibleInterface(w);
    return iface ? iface->text(QAccessible::Name).trimmed() : QString();
}

bool isControl(QWidget* w) {
    return qobject_cast<QAbstractButton*>(w) || qobject_cast<QComboBox*>(w) || qobject_cast<QLineEdit*>(w) ||
           qobject_cast<QAbstractSpinBox*>(w) || qobject_cast<QPlainTextEdit*>(w) || qobject_cast<QTreeWidget*>(w) ||
           qobject_cast<QListWidget*>(w);
}

// A new project saved in a directory of its own, its output directory "out" there (a new project's
// default is relative to the current directory).
struct Project {
    QTemporaryDir tmp;
    fs::path dir;
    explicit Project(FakeHost& host) {
        dir = core::pathFromUtf8(tmp.path().toStdString());
        host.document().saveAs(dir / "p.mdatk.toml");
        host.document().set("output.out_dir", Value(std::string("out")));
    }
};

}  // namespace

class WizardTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void standaloneWizardEveryTool();
    void wizardStageEditor();
    void plannerStepWizard();
    void everyStepTypeBuildsPreviewsAndWrites();
    void recordEditorOperations();
    void openingIsNoEditAndEditsUndo();
    void optionalNumbersKeepEveryDigit();
    void refusedTextIsFlaggedNotStored();
    void typedTextIsPreviewedBeforeItIsStored();
    void previewStaysResponsive();
    void pubchemStepWritesOnTheJobThread();
    void writeAndRunHandsTheScriptsToTheHost();
    void checksSelectTheirField();
    void openFolder();
    void followsThePlannersEdits();
    void laterSettingsAreKept();
    void tempiGreyedWhileAStageContinuesVelocities();
    void stageEditorOffersTheDryAndScriptOptionsOfMdStages();
    void feedingStepsCheckAgain();
    void oneWizardPerStep();
    void everyControlIsNamedAndReachable();
    void valueWidgetsIgnoreTheMouseWheel();
    void pagesFitTheWindow();
    void screenshots();
};

void WizardTests::initTestCase() {
    app::forms::setFileDialogFunction([](QWidget*, const app::forms::FileDialogRequest&) { return QStringList(); });
}

// MDATK tests/test_workflow_gui.py::test_standalone_wizard_every_tool
void WizardTests::standaloneWizardEveryTool() {
    const ConstantClock clock(at(2026, 11, 25, 12, 0));
    CaseReplay replay("wizard_every_tool");
#ifdef _WIN32
    // the hand-picked inputs /x/... are drive-relative on Windows (WG-17 warns about them): the
    // snapshots before them, every step type, the engine and the scratch settings saved are compared
    replay.run(31);
    QVERIFY2(replay.problems.empty(), replay.problems.c_str());
    const std::string snaps = replay.compareSnapshots(15);
    QVERIFY2(snaps.empty(), snaps.c_str());
#else
    replay.run();
    QVERIFY2(replay.problems.empty(), replay.problems.c_str());
    const std::string snaps = replay.compareSnapshots();
    QVERIFY2(snaps.empty(), snaps.c_str());
    const std::string files = replay.compareFiles();
    QVERIFY2(files.empty(), files.c_str());
    // the log line of the write (the case's first; the second is the analysis window's save)
    QCOMPARE(replay.host.log.size(), 1);
    QCOMPARE(guitest::placeholders(replay.host.log.front().toStdString(), replay.caseDir, {}), (*replay.c.log)[0]);
    QVERIFY(replay.host.errors.isEmpty());
#endif
}

// MDATK tests/test_workflow_gui.py::test_wizard_stage_editor
void WizardTests::wizardStageEditor() {
    const ConstantClock clock(at(2026, 11, 25, 12, 0));
    CaseReplay replay("wizard_stage_editor");
    replay.run();
    QVERIFY2(replay.problems.empty(), replay.problems.c_str());
    const std::string snaps = replay.compareSnapshots();
    QVERIFY2(snaps.empty(), snaps.c_str());
    const std::string files = replay.compareFiles();
    QVERIFY2(files.empty(), files.c_str());
    // MDATK's test: the radio row hidden for the minimisation record comes back with its buttons
    app::wizard::RecordEditor* stages = replay.w().records("stages");
    stages->select(2);
    auto* ensemble = dynamic_cast<app::wizard::RadioOptionField*>(replay.w().field("stages", "ensemble"));
    QVERIFY(ensemble != nullptr && !ensemble->isHidden());
    for (QRadioButton* b : ensemble->buttons()) QVERIFY(b->isVisibleTo(ensemble));
}

// planner_template_connect_write's step n3 in its wizard (the planner's actions through the plan
// engine on the document, as W3-B's planner makes them)
void WizardTests::plannerStepWizard() {
    const ConstantClock clock(at(2026, 11, 25, 12, 0));
    CaseReplay replay("planner_template_connect_write");
    core::ProjectDocument& doc = replay.host.document();
    const workflow::Generators& gens = app::wizard::defaultGenerators();
    const std::string caseDir = core::pathToUtf8(replay.caseDir);
    for (std::size_t k = 0; k < replay.c.actions.size(); ++k) {
        const Value& a = replay.c.actions[k];
        const std::string what = a.find("action")->stringOr();
        const auto text = [&](const char* key) { return a.find(key)->stringOr(); };
        if (what == "wf.planner.template") {
            doc.edit("template", [&](core::Project& p) { workflow::applyTemplate(p.workflow, text("name"), 40.0, 40.0, &gens); });
        } else if (what == "wf.planner.add") {
            doc.edit("add", [&](core::Project& p) {
                workflow::addNode(p.workflow, text("tool"), static_cast<double>(*a.find("x")->get<std::int64_t>()),
                                  static_cast<double>(*a.find("y")->get<std::int64_t>()));
            });
        } else if (what == "wf.planner.connect") {
            const core::Array& s = *a.find("source")->get<core::Array>();
            const core::Array& t = *a.find("target")->get<core::Array>();
            try {
                doc.edit("connect", [&](core::Project& p) {
                    workflow::connect(p.workflow, s[0].stringOr(), s[1].stringOr(), t[0].stringOr(), t[1].stringOr(), &gens);
                });
            } catch (const std::exception&) {  // the wrong kind is refused, as the planner refuses it
            }
        } else if (what == "wf.planner.files") {
            doc.edit("files", [&](core::Project& p) {
                for (core::PlanNode& n : p.workflow.nodes) {
                    if (n.id == text("node")) n.files.emplace_back(text("port"), Value(replaceAll(text("path"), "{case_dir}", caseDir)));
                }
            });
        } else if (what == "wf.planner.settings") {
            doc.edit("settings", [&](core::Project& p) {
                for (core::PlanNode& n : p.workflow.nodes) {
                    if (n.id != text("node")) continue;
                    for (const auto& [key, value] : *a.find("values")->get<core::Table>()) {
                        bool set = false;
                        for (auto& [k2, v2] : n.settings) {
                            if (k2 == key) {
                                v2 = value;
                                set = true;
                            }
                        }
                        if (!set) n.settings.emplace_back(key, value);
                    }
                }
            });
        } else if (what == "wf.planner.wizard") {
            replay.wizard = std::make_unique<Wizard>(new WizardWindow(replay.host, text("node")));
            QVERIFY(!replay.w().standalone());
            QVERIFY(replay.w().toolList() == nullptr);  // no tool list for a planner step
            QVERIFY(!replay.w().button(QStringLiteral("change_folder")));
        } else if (what == "snapshot" && replay.wizard) {
            const Value got = snapshotOf(replay.host, replay.w(), *a.find("workflow"), replay.caseDir);
            const core::Array& want = *replay.c.outcome.find("snapshots")->get<core::Array>();
            for (const Value& snap : want) {
                if (*snap.find("action")->get<std::int64_t>() != static_cast<std::int64_t>(k)) continue;
                const Value* expected = snap.find("workflow")->find("wizard");
                QVERIFY(expected != nullptr);
                QVERIFY2(guitest::sameValue(*expected, got),
                         ("expected " + core::toJson(*expected, -1) + "\ngot      " + core::toJson(got, -1)).c_str());
            }
            // the connected inputs say where their files come from
            QVERIFY(replay.w().inputField("topology") == nullptr);
            QVERIFY2(replay.w().connectedText("topology").startsWith(QStringLiteral("connected: 01_amber-build/")),
                     qPrintable(replay.w().connectedText("topology")));
            QVERIFY(replay.w().connectedText("topology").contains(QStringLiteral("(from 01 · Amber · system build)")));
        } else if (what == "wf.wizard.title") {
            auto* title = replay.w().findChild<QLineEdit*>(qs(replay.w().nodePath() + ".title"));
            QVERIFY(title != nullptr);
            typeInto(title, qs(text("text")));
            replay.wizard->settle();
            QCOMPARE(qs(nodeOf(replay.host, replay.w())->title), qs(text("text")));
            break;  // the rest is the planner's
        }
    }
    QVERIFY(replay.wizard != nullptr);
}

// Every step type that writes files: its form (a page per section, a field per option), its
// preview and its written files equal to the plan engine's recorded case
void WizardTests::everyStepTypeBuildsPreviewsAndWrites() {
    const ConstantClock clock(at(2026, 10, 15, 14, 32));
    const std::vector<EngineCase> cases = engineCases();
    QCOMPARE(cases.size(), std::size_t{13});
    FakeHost host;
    const Project project(host);
    const fs::path root = project.dir / "plan";
    host.document().edit("naming", [&](core::Project& p) {
        p.workflow.project_name = "golden";
        p.workflow.stamp = "20261015-1432";
        p.workflow.out_dir = core::pathToUtf8(root);
    });
    Wizard w(new WizardWindow(host));
    for (const EngineCase& c : cases) {
        const QString where = qs(c.tool + " (" + c.name + ")");
        w->selectTool(c.tool);
        w.settle();
        QCOMPARE(w->tool(), c.tool);
        const core::StepType& type = w->stepType();
        QCOMPARE(w->pages()->count(), 1 + static_cast<int>(type.sections.size()));
        for (const core::Section& section : type.sections) {
            QVERIFY2(w->pageOf(section.key) > 0, qPrintable(where));
            if (section.repeat) {
                QVERIFY2(w->records(section.key) != nullptr, qPrintable(where));
                QVERIFY(w->records(section.key)->count() == static_cast<int>(section.defaultRecords().size()));
            }
            for (const core::Option& o : section.options) {
                QVERIFY2(w->field(section.key, o.key) != nullptr, qPrintable(where + " " + qs(o.key)));
            }
        }
        // the case's settings and inputs, as the planner would set them
        const Value& n = (*c.workflow.find("nodes")->get<core::Array>())[0];
        host.document().edit("case", [&](core::Project& p) {
            core::PlanNode* node = app::wizard::findNode(p.workflow, w->nodeId(), true);
            for (const auto& [key, value] : *n.find("settings")->get<core::Table>()) {
                bool set = false;
                for (auto& [k2, v2] : node->settings) {
                    if (k2 == key) {
                        v2 = value;
                        set = true;
                    }
                }
                if (!set) node->settings.emplace_back(key, value);
            }
            for (const auto& [key, value] : c.fill) {
                for (auto& [k2, v2] : node->settings) {
                    if (k2 == key) v2 = value;
                }
            }
            node->files = *n.find("files")->get<core::Table>();
            node->step = *n.find("step")->get<std::int64_t>();
        });
        w.settle();
        for (const core::Issue& i : w->issues()) QVERIFY2(i.level != "error", qPrintable(where + ": " + qs(i.message)));
        QVERIFY2(w->button(QStringLiteral("write"))->isEnabled(), qPrintable(where));
        QVERIFY2(!w->files().empty() && !w->previewText().isEmpty(), qPrintable(where));
        QVERIFY(w->previewFile() == qs(w->files().back().name));
        QTest::mouseClick(w->button(QStringLiteral("write")), Qt::LeftButton);
        w.settle();
        QVERIFY2(host.errors.isEmpty(), qPrintable(host.errors.join(QLatin1Char('\n'))));
        std::size_t compared = 0;
        if (c.written.isNull()) {  // no recorded files: the files written are the preview's
            for (const workflow::GeneratedFile& f : w->files()) {
                const fs::path file = core::pathFromUtf8(w->folderText().toStdString()) / core::pathFromUtf8(f.name);
                QVERIFY2(fs::exists(file), qPrintable(where + " " + qs(f.name)));
                QCOMPARE(qs(readFile(file)), qs(f.content));
                ++compared;
            }
        }
        for (const auto& [rel, entry] : c.written.isNull() ? core::Table() : *c.written.get<core::Table>()) {
            if (rel.find('/') == std::string::npos) continue;  // the master script and the summary
            const fs::path file = root / core::pathFromUtf8(rel);
            QVERIFY2(fs::exists(file), qPrintable(where + " " + qs(rel)));
            std::string got = replaceAll(workflow::maskVersionAndDates(readFile(file)), core::pathToUtf8(root), "<ROOT>");
#ifdef _WIN32
            // the plan writes absolute paths with '/' and the drive first (WP-03): the directory in that form,
            // and the cases' hand-picked POSIX paths ("/golden/...") as "D:/golden/..."
            got = replaceAll(got, root.generic_string(), "<ROOT>");
            got = undriveAll(got);
#endif
            const std::string diff = guitest::compareText(got, caseText(entry.find("text")->stringOr()));
            QVERIFY2(diff.empty(), qPrintable(where + " " + qs(rel) + ": " + qs(diff)));
            ++compared;
        }
        QVERIFY2(compared == w->files().size(), qPrintable(where));
    }
    // a scratch record per step type, the one used last last
    QCOMPARE(host.document().project().workflow.scratch.size(), cases.size());
    QCOMPARE(qs(host.document().project().workflow.scratch.back().tool), qs(cases.back().tool));
    // the stand-alone wizard reopens on it
    Wizard again(new WizardWindow(host));
    QCOMPARE(again->tool(), cases.back().tool);
}

// RecordEditor: add from a template, duplicate, remove, move, each one undo step; the list's texts
void WizardTests::recordEditorOperations() {
    FakeHost host;
    Wizard w(new WizardWindow(host));
    w->selectTool("amber-md");
    w.settle();
    app::wizard::RecordEditor* r = w->records("stages");
    QVERIFY(r != nullptr);
    const int n = r->count();
    QCOMPARE(n, 6);
    QCOMPARE(r->current(), 0);
    QCOMPARE(r->list()->topLevelItem(0)->text(1), QStringLiteral("min1  (min)"));
    QCOMPARE(r->list()->topLevelItem(2)->text(1), QStringLiteral("heat  (md)"));
    core::ProjectDocument& doc = host.document();
    r->select(1);
    QString prodFree;
    for (QAction* a : r->templatesMenu()->actions()) {
        if (a->data().toString() == QStringLiteral("prod-free")) {
            prodFree = a->text();
            a->trigger();
        }
    }
    QVERIFY(!prodFree.isEmpty());
    QCOMPARE(r->count(), n + 1);
    QCOMPARE(r->current(), 2);  // after the selected record
    QCOMPARE(qs(doc.undoLabel()), QStringLiteral("Add ") + prodFree);
    QTest::mouseClick(r->button(QStringLiteral("duplicate")), Qt::LeftButton);
    QCOMPARE(r->count(), n + 2);
    QCOMPARE(r->current(), 3);
    const core::Table copy = *r->records()[3].get<core::Table>();
    QCOMPARE(qs(copy.front().second.stringOr()), qs(r->records()[2].find("name")->stringOr() + "-copy"));
    QTest::mouseClick(r->button(QStringLiteral("up")), Qt::LeftButton);
    QCOMPARE(r->current(), 2);
    QCOMPARE(qs(r->records()[2].find("name")->stringOr()), qs(copy.front().second.stringOr()));
    QTest::mouseClick(r->button(QStringLiteral("down")), Qt::LeftButton);
    QCOMPARE(r->current(), 3);
    QTest::mouseClick(r->button(QStringLiteral("remove")), Qt::LeftButton);
    QCOMPARE(r->count(), n + 1);
    QCOMPARE(r->current(), 3);
    // past the ends nothing happens
    r->select(0);
    QTest::mouseClick(r->button(QStringLiteral("up")), Qt::LeftButton);
    QCOMPARE(r->current(), 0);
    // the form is the selected record's
    QVERIFY(r->form() != nullptr);
    QCOMPARE(qs(r->form()->prefix()), qs(w->nodePath() + ".settings.stages.0"));
    // each operation was one undo step: undo them all (remove, down, up, duplicate, add)
    for (int k = 0; k < 5; ++k) doc.undo();
    w.settle();
    QCOMPARE(r->count(), n);
    QCOMPARE(r->list()->topLevelItemCount(), n);
    doc.redo();
    w.settle();
    QCOMPARE(r->count(), n + 1);
    // removing every record leaves the form insensitive
    while (r->count() > 0) {
        r->select(0);
        r->remove();
    }
    QCOMPARE(r->current(), -1);
    QVERIFY(r->form() == nullptr || !r->form()->isEnabled());
}

// 0.0.11: opening the wizard and choosing a tool are no edit (Host::withoutEdit); what the user
// enters is one undo step each, and an undo shows the old value again
void WizardTests::openingIsNoEditAndEditsUndo() {
    FakeHost host;
    Wizard w(new WizardWindow(host));
    w->selectTool("gromacs");
    w->selectTool("vmd");
    w.settle();
    QVERIFY(host.withoutEditCalls >= 3);
    QCOMPARE(host.editsOutside, 0);
    QVERIFY(host.editsInside > 0);
    w->selectTool("amber-md");
    w.settle();
    enter(*w, "engine", "engine", Value("pmemd.MPI"));
    w.settle();
    QCOMPARE(host.editsOutside, 1);
    const core::PlanNode* n = nodeOf(host, *w);
    QCOMPARE(qs(n->settings.front().first), QStringLiteral("amber_version"));
    auto* nproc = w->field("engine", "nproc");
    QVERIFY(nproc->isEnabled());  // requires engine pmemd.MPI
    QVERIFY(!w->field("engine", "gpu")->isEnabled());
    enter(*w, "engine", "nproc", Value(std::int64_t{16}));
    w.settle();
    QCOMPARE(host.editsOutside, 2);
    QCOMPARE(qobject_cast<QAbstractSpinBox*>(nproc->editor())->findChild<QLineEdit*>()->text(), QStringLiteral("16"));
    host.document().undo();
    w.settle();
    QCOMPARE(qobject_cast<QAbstractSpinBox*>(nproc->editor())->findChild<QLineEdit*>()->text(), QStringLiteral("8"));
    host.document().undo();
    w.settle();
    QVERIFY(!w->field("engine", "nproc")->isEnabled());  // pmemd.cuda again
    // Defaults is the user's edit
    enter(*w, "engine", "engine", Value("pmemd"));
    w.settle();
    QTest::mouseClick(w->button(QStringLiteral("defaults")), Qt::LeftButton);
    w.settle();
    QCOMPARE(host.editsOutside, 4);
    app::forms::FieldWidget* engine = w->field("engine", "engine");
    QVERIFY(engine != nullptr);
    QCOMPARE(engine->displayedText(), QStringLiteral("pmemd.cuda"));
}

// MDATK-BUG-002 (0.1.2): an optional number keeps every digit; "" unsets it
void WizardTests::optionalNumbersKeepEveryDigit() {
    FakeHost host;
    Wizard w(new WizardWindow(host));
    w->selectTool("phenix-rsr");
    w.settle();
    std::string section, key;
    for (const core::Section& s : w->stepType().sections) {
        for (const core::Option& o : s.options) {
            if (o.optional && o.kind == core::OptionKind::Float && key.empty()) {
                section = s.key;
                key = o.key;
            }
        }
    }
    QVERIFY(!key.empty());
    QWidget* box = editorOf(*w, section, key);
    QVERIFY(box != nullptr);
    typeInto(box, QStringLiteral("3.14159265"));
    w.settle();
    for (const auto& [k, value] : nodeOf(host, *w)->settings) {
        if (k == key) QCOMPARE(*value.get<double>(), 3.14159265);
    }
    QCOMPARE(box->findChild<QLineEdit*>()->text(), QStringLiteral("3.14159265"));
    typeInto(box, QString());
    w.settle();
    bool present = false;
    for (const auto& [k, value] : nodeOf(host, *w)->settings) {
        if (k == key) present = !value.isNull();
    }
    QVERIFY(!present);  // unset: the step's default (None)
}

// Text an option cannot take is flagged with Option::coerce's message and never stored (AP-10);
// Esc shows the stored value again
void WizardTests::refusedTextIsFlaggedNotStored() {
    FakeHost host;
    Wizard w(new WizardWindow(host));
    w->selectTool("amber-md");
    w.settle();
    w->records("stages")->select(2);
    app::forms::FieldWidget* f = w->field("stages", "nstlim");
    const int edits = host.editsOutside;
    typeInto(f->editor(), QStringLiteral("2.5"));
    w.settle();
    QCOMPARE(host.editsOutside, edits);
    QVERIFY2(f->flag().first.contains(QStringLiteral("expected an integer")), qPrintable(f->flag().first));
    QCOMPARE(f->displayedText(), QStringLiteral("2.5"));
    QTest::keyClick(f->editor(), Qt::Key_Escape);
    QCOMPARE(f->displayedText(), QStringLiteral("25000"));
    QVERIFY(f->flag().first.isEmpty());
}

// The preview follows typed text before it is stored (MDATK stores every key); the step's
// settings stay as they are until the field is left
void WizardTests::typedTextIsPreviewedBeforeItIsStored() {
    FakeHost host;
    Wizard w(new WizardWindow(host));
    w->selectTool("structure-builder");
    w.settle();
    QVERIFY(std::any_of(w->issues().begin(), w->issues().end(), [](const core::Issue& i) { return i.message == "enter the sequence"; }));
    std::string section;
    for (const core::Section& s : w->stepType().sections) {
        if (s.option("sequence") != nullptr) section = s.key;
    }
    QWidget* seq = editorOf(*w, section, "sequence");
    QVERIFY(seq != nullptr);
    seq->setFocus();
    QTest::keyClicks(seq, QStringLiteral("GGCAUGCC"));
    w.settle();
    QVERIFY(std::none_of(w->issues().begin(), w->issues().end(), [](const core::Issue& i) { return i.level == "error"; }));
    QVERIFY(!w->files().empty());
    for (const auto& [k, value] : nodeOf(host, *w)->settings) {
        if (k == "sequence") QCOMPARE(qs(value.stringOr()), QString());  // not stored yet
    }
    QTest::keyClick(seq, Qt::Key_Return);
    w.settle();
    for (const auto& [k, value] : nodeOf(host, *w)->settings) {
        if (k == "sequence") QCOMPARE(qs(value.stringOr()), QStringLiteral("GGCAUGCC"));
    }
}

// The preview is computed off the interface thread: the event loop runs while a slow generator
// works, and a newer change replaces a computation still running
void WizardTests::previewStaysResponsive() {
    workflow::Generators slow;
    slow.add(std::make_shared<SlowGenerator>());
    FakeHost host;
    host.document().edit("inputs", [](core::Project& p) {
        core::PlanNode& n = workflow::scratchNode(p.workflow, "amber-md");
        n.files = {{"topology", Value("/x/a.parm7")}, {"coordinates", Value("/x/a.rst7")}, {"restraints", Value("/x/h.dist")}};
    });
    auto* window = new WizardWindow(host, {}, nullptr, &slow);
    window->show();
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTest::qWait(WizardWindow::kPreviewDelayMs + 50);
    QVERIFY(window->previewPending());
    int ticks = 0;
    QTimer ticker;
    QObject::connect(&ticker, &QTimer::timeout, [&] { ++ticks; });
    ticker.start(20);
    QElapsedTimer clock;
    clock.start();
    QVERIFY(window->waitForPreview(20000));
    QVERIFY2(ticks >= 10, qPrintable(QStringLiteral("%1 timer ticks in %2 ms").arg(ticks).arg(clock.elapsed())));
    QCOMPARE(window->files().size(), std::size_t{1});
    // two changes in a row: one preview shown, of the last
    int shown = 0;
    QObject::connect(window, &WizardWindow::previewShown, [&] { ++shown; });
    enter(*window, "engine", "engine", Value("pmemd"));
    QTest::qWait(WizardWindow::kPreviewDelayMs + 100);
    enter(*window, "engine", "engine", Value("pmemd.MPI"));
    QVERIFY(window->waitForPreview(20000));
    QCOMPARE(shown, 1);
    delete window;
}

// LUA-18: a step whose generator looks compounds up on PubChem is written as a job of the host,
// off the interface thread; its preview never looks up
void WizardTests::pubchemStepWritesOnTheJobThread() {
    const ConstantClock clock(at(2026, 11, 25, 12, 0));
    FakeHost host;
    const Project project(host);
    {
        const std::lock_guard<std::mutex> lock(fakePubchem().mutex);
        fakePubchem().calls.clear();
    }
    Wizard w(new WizardWindow(host, {}, nullptr, &stubbedGenerators()));
    w->selectTool("restraint-dicts");
    w.settle();
    host.document().edit("pubchem", [&](core::Project& p) {
        core::PlanNode* n = app::wizard::findNode(p.workflow, w->nodeId(), true);
        n->files = {{"structure", Value("/golden/inputs/structure.pdb")}};
        for (auto& [k, v] : n->settings) {
            if (k == "pubchem_fetch") v = Value(true);
            if (k == "pubchem_ids") v = Value("0A5 = 101");
        }
    });
    w.settle();
    QVERIFY(w->previewText().contains(QStringLiteral("fetched when the files are written")) ||
            std::any_of(w->files().begin(), w->files().end(), [](const workflow::GeneratedFile& f) {
                return f.content.find("fetched when the files are written") != std::string::npos;
            }));
    {
        const std::lock_guard<std::mutex> lock(fakePubchem().mutex);
        QVERIFY(fakePubchem().calls.empty());  // the preview looked nothing up
    }
    QVERIFY(app::wizard::mayLookUp(stubbedGenerators(), "restraint-dicts", nodeOf(host, *w)->settings));
    QTest::mouseClick(w->button(QStringLiteral("write")), Qt::LeftButton);
    QVERIFY(w->busy());
    QVERIFY(!w->button(QStringLiteral("write"))->isEnabled());
    QVERIFY(QTest::qWaitFor([&] { return !w->busy(); }, 60000));
    w.settle();
    {
        const std::lock_guard<std::mutex> lock(fakePubchem().mutex);
        QCOMPARE(fakePubchem().calls.size(), std::size_t{1});
        QCOMPARE(qs(fakePubchem().calls.front().first), QStringLiteral("101"));
        QVERIFY(fakePubchem().calls.front().second != std::this_thread::get_id());
    }
    QVERIFY2(host.errors.isEmpty(), qPrintable(host.errors.join(QLatin1Char('\n'))));
    QVERIFY(host.log.last().startsWith(QStringLiteral("Wizard wrote ")));
    QVERIFY(host.jobLog.join(QLatin1Char('\n')).contains(QStringLiteral("Script wizard: writing")));
    // the step log has the write
    const core::Array log = core::readLog(project.dir / "p.mdatk.toml");
    QVERIFY(!log.empty());
    QCOMPARE(qs(log.back().find("title")->stringOr()), QStringLiteral("Script wizard: ") + qs(w->stepType().label));
}

// Write and run…: the files written, then the step's scripts handed to Host::runScripts
void WizardTests::writeAndRunHandsTheScriptsToTheHost() {
    const ConstantClock clock(at(2026, 11, 25, 12, 0));
    FakeHost host;
    const Project project(host);
    host.document().edit("inputs", [](core::Project& p) {
        core::PlanNode& n = workflow::scratchNode(p.workflow, "amber-md");
        n.files = {{"topology", Value("/x/a.parm7")}, {"coordinates", Value("/x/a.rst7")}, {"restraints", Value("/x/h.dist")}};
    });
    Wizard w(new WizardWindow(host));
    QCOMPARE(w->tool(), std::string("amber-md"));
    QVERIFY(w->button(QStringLiteral("run"))->isEnabled());
    QStringList written;
    QObject::connect(w.w, &WizardWindow::filesWritten, [&](const QStringList& files) { written = files; });
    QTest::mouseClick(w->button(QStringLiteral("run")), Qt::LeftButton);
    w.settle();
    QCOMPARE(written.size(), 8);
    QCOMPARE(host.runs.size(), std::size_t{1});
    const app::tools::ScriptRunRequest& run = host.runs.front();
    QCOMPARE(run.jobs.size(), std::size_t{1});
    QVERIFY(qs(run.jobs.front().path).endsWith(QStringLiteral("01_amber-md/project_01_amber-md_20261125-1200.sh")));
    QCOMPARE(run.separate.size(), std::size_t{1});  // the production script, run separately
    QVERIFY(qs(run.separate.front()).endsWith(QStringLiteral("project_01_amber-prod_20261125-1200.sh")));
    // the first write fixed the stamp (an edit of the plan: saved with the project)
    QCOMPARE(qs(host.document().project().workflow.stamp), QStringLiteral("20261125-1200"));
    QVERIFY(w->stampText() == QStringLiteral("20261125-1200"));
}

// Clicking an issue selects its page, record and field (MDATK _on_issue)
void WizardTests::checksSelectTheirField() {
    FakeHost host;
    Wizard w(new WizardWindow(host));
    w->selectTool("amber-md");
    w.settle();
    // an input's issue: the Files page and the port's field
    w->pages()->setCurrentIndex(2);
    int row = -1;
    for (int k = 0; k < w->checksList()->count(); ++k) {
        if (w->checksList()->item(k)->data(Qt::UserRole).toStringList().value(0) == QStringLiteral("input:topology")) row = k;
    }
    QVERIFY(row >= 0);
    QTest::mouseClick(w->checksList()->viewport(), Qt::LeftButton, {},
                      w->checksList()->visualItemRect(w->checksList()->item(row)).center());
    QCOMPARE(w->pages()->currentIndex(), 0);
    // a record's issue (dt 0.004 without SHAKE): the stage selected
    w->records("stages")->select(3);
    enter(*w, "stages", "dt", Value(0.004));
    enter(*w, "stages", "shake", Value(false));
    w.settle();
    w->records("stages")->select(0);
    w->pages()->setCurrentIndex(0);
    row = -1;
    for (int k = 0; k < w->checksList()->count(); ++k) {
        if (w->checksList()->item(k)->text().contains(QStringLiteral("needs SHAKE"))) row = k;
    }
    QVERIFY(row >= 0);
    QVERIFY(!w->button(QStringLiteral("write"))->isEnabled());
    w->activateIssue(row);
    QCOMPARE(w->pages()->currentIndex(), w->pageOf("stages"));
    QCOMPARE(w->records("stages")->current(), 3);
    // the field is marked in its level's colour and carries the message
    app::forms::FieldWidget* dt = w->field("stages", "dt");
    QVERIFY(dt->flag().first.contains(QStringLiteral("SHAKE")) || w->field("stages", "shake")->flag().first.contains(QStringLiteral("SHAKE")));
    QVERIFY(w->checksTabText().startsWith(QStringLiteral("Checks (")));
}

// Open directory: the step directory once written, else the plan directory; a message when neither exists
void WizardTests::openFolder() {
    const ConstantClock clock(at(2026, 11, 25, 12, 0));
    FakeHost host;
    const Project project(host);
    Wizard w(new WizardWindow(host));
    QStringList opened;
    w->setUrlOpener([&](const QUrl& url) {
        opened << url.toLocalFile();
        return true;
    });
    QTest::mouseClick(w->button(QStringLiteral("open_folder")), Qt::LeftButton);
    QCOMPARE(opened.size(), 0);
    QCOMPARE(host.errors.size(), 1);
    QVERIFY(host.errors.front().startsWith(QStringLiteral("Nothing written yet: ")));
    QVERIFY(host.errors.front().endsWith(QStringLiteral("does not exist yet; write the files first.")));
    fs::create_directories(project.dir / "out" / "project_workflow" / "01_amber-md");
    w->setUrlOpener([&](const QUrl& url) {
        opened << url.toLocalFile();
        return false;
    });
    QTest::mouseClick(w->button(QStringLiteral("open_folder")), Qt::LeftButton);
    QCOMPARE(opened.size(), 1);
    QVERIFY(opened.front().endsWith(QStringLiteral("project_workflow/01_amber-md")));
    QVERIFY(host.errors.last().startsWith(QStringLiteral("Could not open the directory")));
}

// A planner step's wizard follows the planner: a title typed there, a connection made, the step
// moving in the plan, the step deleted (the wizard closes)
void WizardTests::followsThePlannersEdits() {
    FakeHost host;
    core::ProjectDocument& doc = host.document();
    doc.edit("plan", [](core::Project& p) {
        workflow::addNode(p.workflow, "note", 40, 40);
        workflow::addNode(p.workflow, "amber-build", 40, 240);
        workflow::addNode(p.workflow, "amber-md", 300, 240);
    });
    const std::string md = doc.project().workflow.nodes[2].id;
    auto* window = new WizardWindow(host, md);
    QPointer<WizardWindow> w(window);
    window->show();
    QVERIFY(window->waitForPreview());
    QCOMPARE(qs(window->nodePath()), QStringLiteral("workflow.nodes.2"));
    QVERIFY(window->inputField("topology") != nullptr);
    doc.edit("title", [&](core::Project& p) { p.workflow.nodes[2].title = "Production"; });
    QVERIFY(window->waitForPreview());
    auto* title = window->findChild<QLineEdit*>(qs(window->nodePath() + ".title"));
    QCOMPARE(title->text(), QStringLiteral("Production"));
    doc.edit("connect", [&](core::Project& p) {
        workflow::connect(p.workflow, p.workflow.nodes[1].id, "topology", md, "topology", &app::wizard::defaultGenerators());
    });
    QVERIFY(window->waitForPreview());
    QVERIFY(window->inputField("topology") == nullptr);
    QVERIFY(window->connectedText("topology").startsWith(QStringLiteral("connected: ")));
    // the note deleted: the step is node 1 now
    doc.edit("delete", [&](core::Project& p) { workflow::removeNode(p.workflow, p.workflow.nodes[0].id); });
    QVERIFY(window->waitForPreview());
    QCOMPARE(qs(window->nodePath()), QStringLiteral("workflow.nodes.1"));
    title = window->findChild<QLineEdit*>(qs(window->nodePath() + ".title"));
    QVERIFY(title != nullptr && title->isVisibleTo(window));
    QCOMPARE(title->text(), QStringLiteral("Production"));
    enter(*window, "engine", "engine", Value("pmemd"));
    QCOMPARE(qs(doc.project().workflow.nodes[1].settings[1].second.stringOr()), QStringLiteral("pmemd"));
    doc.edit("delete", [&](core::Project& p) { workflow::removeNode(p.workflow, md); });
    QVERIFY(QTest::qWaitFor([&] { return w.isNull(); }, 5000));
    QVERIFY(host.log.last().contains(QStringLiteral("no longer in the plan")));
}

// WG-36, MDATK 0.1.4 tests/test_workflow_gui.py::test_tempi_is_greyed_out_when_a_stage_continues_the_velocities:
// tempi is used only for new velocities or as the start of a ramp, so it is greyed out on a stage that continues
// them; the default heat stage takes new velocities, the equilibration and production stages continue them
void WizardTests::tempiGreyedWhileAStageContinuesVelocities() {
    FakeHost host;
    core::ProjectDocument& doc = host.document();
    doc.edit("plan", [](core::Project& p) { workflow::addNode(p.workflow, "amber-md", 300, 100); });
    Wizard w(new WizardWindow(host, doc.project().workflow.nodes[0].id));
    app::wizard::RecordEditor* stages = w->records("stages");
    QVERIFY(stages != nullptr);
    const core::Array records = stages->records();
    std::vector<std::string> names;
    std::vector<std::string> restarts;
    for (const Value& r : records) {
        names.push_back(r.find("name")->stringOr());
        if (r.find("kind")->stringOr() == "md") restarts.push_back(r.find("restart")->stringOr());
    }
    QCOMPARE(restarts, (std::vector<std::string>{"new", "continue", "continue", "continue"}));
    const auto at = [&](const std::string& name) {
        return static_cast<int>(std::find(names.begin(), names.end(), name) - names.begin());
    };
    for (const auto& [name, sensitive] : {std::pair<std::string, bool>{"heat", true}, {"eq", false}, {"prod", false}}) {
        stages->select(at(name));
        QApplication::processEvents();
        app::forms::FieldWidget* tempi = w->field("stages", "tempi");
        QVERIFY(tempi != nullptr);
        QVERIFY2(tempi->isEnabled() == sensitive, name.c_str());
    }
    // a continued stage whose temperature is ramped starts the ramp at tempi: enabled again
    enter(*w, "stages", "ramp", Value(true));
    QApplication::processEvents();
    QVERIFY(w->field("stages", "tempi")->isEnabled());
}

// test_wizard_stage_editor_offers_the_dry_and_script_options_of_md_stages (MDATK 0.0.13; milestone 9 B1, WG-42): the
// stage editor offers 'Run in the separate script', 'Pass the trajectory on', 'Dry trajectory label' and 'Dry PDB of its
// last frame' for MD stages (hidden for a minimisation), the label's help names the reserved labels, and a label the
// check refuses is an error of that stage's field until it is fixed
void WizardTests::stageEditorOffersTheDryAndScriptOptionsOfMdStages() {
    FakeHost host;
    core::ProjectDocument& doc = host.document();
    doc.edit("plan", [](core::Project& p) { workflow::addNode(p.workflow, "amber-md", 300, 100); });
    Wizard w(new WizardWindow(host, doc.project().workflow.nodes[0].id));
    app::wizard::RecordEditor* stages = w->records("stages");
    QVERIFY(stages != nullptr);
    const std::vector<std::string> added{"separate", "export", "dry", "dry_pdb"};
    stages->select(0);  // a minimisation stage: MD-only options hidden
    QApplication::processEvents();
    for (const std::string& key : added) {
        app::forms::FieldWidget* f = w->field("stages", key);
        QVERIFY2(f != nullptr, key.c_str());
        QVERIFY2(f->isHidden(), key.c_str());
    }
    const core::Array records = stages->records();
    int k = 0;
    while (k < static_cast<int>(records.size()) && records[static_cast<std::size_t>(k)].find("kind")->stringOr() != "md") ++k;
    QVERIFY(k < static_cast<int>(records.size()));
    stages->select(k);
    QApplication::processEvents();
    for (const std::string& key : added) {
        QVERIFY2(!w->field("stages", key)->isHidden() && w->field("stages", key)->isEnabled(), key.c_str());
    }
    bool named = false;  // the reserved labels are named
    for (const QLabel* label : w->findChildren<QLabel*>()) {
        if (label->text().startsWith(QStringLiteral("Dry trajectory label"))) named = named || label->toolTip().contains(QStringLiteral("pdb_"));
    }
    QVERIFY(named);
    enter(*w, "stages", "separate", Value("yes"));
    enter(*w, "stages", "dry", Value("bad label"));
    w.settle();
    const auto record = [&]() {
        for (const auto& [key, value] : nodeOf(host, *w)->settings) {
            if (key == "stages") return (*value.get<core::Array>())[static_cast<std::size_t>(k)];
        }
        return Value();
    };
    QCOMPARE(record().find("separate")->stringOr(), std::string("yes"));
    QCOMPARE(record().find("dry")->stringOr(), std::string("bad label"));
    const auto dryErrors = [&]() {
        std::vector<core::Issue> out;
        for (const core::Issue& i : w->issues()) {
            if (i.message.find("dry label") != std::string::npos) out.push_back(i);
        }
        return out;
    };
    QVERIFY(!dryErrors().empty());
    const std::string key = "stages." + std::to_string(k) + ".dry";
    for (const core::Issue& i : dryErrors()) QVERIFY(std::find(i.keys.begin(), i.keys.end(), key) != i.keys.end());
    enter(*w, "stages", "dry", Value("relax1"));
    w.settle();
    QCOMPARE(record().find("dry")->stringOr(), std::string("relax1"));
    QVERIFY(dryErrors().empty());
}

// WG-41 (MDATK 0.1.4 planner._wizard_changed): a step's checks read the steps its outputs feed
// (StepContext.consumers), so the open wizard of a step that feeds another one checks again when the other step's
// settings change (MDBridge: every open wizard follows every change of the plan)
void WizardTests::feedingStepsCheckAgain() {
    FakeHost host;
    core::ProjectDocument& doc = host.document();
    doc.edit("plan", [](core::Project& p) {
        workflow::addNode(p.workflow, "amber-build", 40, 40);
        workflow::addNode(p.workflow, "amber-md", 300, 40);
        workflow::connect(p.workflow, p.workflow.nodes[0].id, "topology", p.workflow.nodes[1].id, "topology",
                          &app::wizard::defaultGenerators());
    });
    Wizard feeding(new WizardWindow(host, doc.project().workflow.nodes[0].id));
    QVERIFY(!feeding->previewPending());
    QSignalSpy shown(feeding.w.data(), &WizardWindow::previewShown);
    doc.edit("engine", [](core::Project& p) {
        for (auto& [key, value] : p.workflow.nodes[1].settings) {
            if (key == "engine") value = Value("pmemd");
        }
    });
    QVERIFY(feeding->previewPending());
    feeding.settle();
    QCOMPARE(shown.count(), 1);
}

// WZ-06 (PRJ-09): settings a later MDATK wrote into a step (keys its step type does not know) stay,
// after the step type's own, when the wizard opens the step, through an edit and through *Defaults*;
// v0.0.4.1's wizard normalised them away when it opened the step
void WizardTests::laterSettingsAreKept() {
    FakeHost host;
    core::ProjectDocument& doc = host.document();
    doc.edit("plan", [](core::Project& p) {
        workflow::addNode(p.workflow, "amber-md", 40, 40);
        p.workflow.nodes[0].settings.emplace_back("later_budget", Value(std::int64_t{4}));
        p.workflow.nodes[0].settings.emplace_back("later_note", Value("kept"));
    });
    const std::string id = doc.project().workflow.nodes[0].id;
    // the later keys, in their order, at the end of the step's settings
    const auto laterAtTheEnd = [&] {
        const core::Table& settings = doc.project().workflow.nodes[0].settings;
        if (settings.size() < 3) return false;
        const auto& budget = settings[settings.size() - 2];
        const auto& note = settings.back();
        return budget.first == "later_budget" && budget.second == Value(std::int64_t{4}) &&
               note.first == "later_note" && note.second == Value("kept");
    };
    Wizard w(new WizardWindow(host, id));
    QVERIFY(w->field("engine", "engine") != nullptr);  // the step type's own settings filled in
    QVERIFY(doc.project().workflow.nodes[0].settings.size() > 3);
    QVERIFY(laterAtTheEnd());
    enter(*w, "engine", "engine", Value("pmemd"));
    w.settle();
    QVERIFY(laterAtTheEnd());
    QTest::mouseClick(w->button(QStringLiteral("defaults")), Qt::LeftButton);
    w.settle();
    QCOMPARE(w->field("engine", "engine")->displayedText(), QStringLiteral("pmemd.cuda"));
    QVERIFY(laterAtTheEnd());
    host.document().undo();  // the defaults undone: the edit's value back, the later keys still there
    w.settle();
    QCOMPARE(w->field("engine", "engine")->displayedText(), QStringLiteral("pmemd"));
    QVERIFY(laterAtTheEnd());
}

// WizardWindows (Host::openWizard): one wizard per step and one stand-alone, shown again when open
void WizardTests::oneWizardPerStep() {
    FakeHost host;
    host.document().edit("plan", [](core::Project& p) { workflow::addNode(p.workflow, "vmd", 40, 40); });
    const std::string id = host.document().project().workflow.nodes.front().id;
    QPointer<WizardWindow> closed;
    {
        app::wizard::WizardWindows windows(host);
        WizardWindow* alone = windows.open();
        WizardWindow* step = windows.open(id);
        QVERIFY(alone != step && alone->standalone() && !step->standalone());
        QCOMPARE(windows.open(id), step);
        QCOMPARE(windows.find({}), alone);
        QVERIFY(alone->waitForPreview() && step->waitForPreview());
        step->close();  // deleted when closed
        QVERIFY(QTest::qWaitFor([&] { return windows.find(id) == nullptr; }, 5000));
        QVERIFY(windows.open(id) != nullptr);
        closed = alone;
    }
    QVERIFY(closed.isNull());  // the registry closes its windows with it
}

// Every control has an accessible name and Tab reaches the fields of every page
void WizardTests::everyControlIsNamedAndReachable() {
    FakeHost host;
    Wizard w(new WizardWindow(host));
    w->selectTool("amber-build");
    w.settle();
    QStringList unnamed;
    for (int page = 0; page < w->pages()->count(); ++page) {
        w->pages()->setCurrentIndex(page);
        QApplication::processEvents();
        for (QWidget* c : w->findChildren<QWidget*>()) {
            if (!isControl(c) || !c->isVisibleTo(w.w)) continue;
            if (accessibleNameOf(c).isEmpty() && qobject_cast<QAbstractButton*>(c) == nullptr) {
                unnamed << QStringLiteral("%1 '%2'").arg(QString::fromLatin1(c->metaObject()->className()), c->objectName());
            }
            if (auto* b = qobject_cast<QAbstractButton*>(c); b && b->text().isEmpty() && accessibleNameOf(b).isEmpty()) {
                unnamed << QStringLiteral("button '%1'").arg(b->objectName());
            }
            if (c->isEnabled() && c->focusPolicy() == Qt::NoFocus && qobject_cast<QLineEdit*>(c)) {
                unnamed << QStringLiteral("%1 takes no focus").arg(c->objectName());
            }
        }
    }
    QVERIFY2(unnamed.isEmpty(), qPrintable(unnamed.join(QLatin1Char('\n'))));
}

// test_gui.py test_value_widgets_ignore_the_mouse_wheel, the step wizard (amber-build): every spin
// box, combo box and slider of every page has the wheel guard, and a wheel over one changes nothing
void WizardTests::valueWidgetsIgnoreTheMouseWheel() {
    FakeHost host;
    Wizard w(new WizardWindow(host));
    w->selectTool("amber-build");
    w.settle();
    QStringList missing;
    int seen = 0;
    QAbstractSpinBox* spin = nullptr;
    for (int page = 0; page < w->pages()->count(); ++page) {
        w->pages()->setCurrentIndex(page);
        QApplication::processEvents();
        for (QWidget* c : w->findChildren<QWidget*>()) {
            const bool value = qobject_cast<QAbstractSpinBox*>(c) || qobject_cast<QComboBox*>(c) ||
                               (qobject_cast<QAbstractSlider*>(c) && !qobject_cast<QScrollBar*>(c));
            if (!value) continue;
            ++seen;
            if (!app::forms::hasWheelGuard(c)) {
                missing << QStringLiteral("page %1: %2 '%3'").arg(page).arg(QLatin1String(c->metaObject()->className()), c->objectName());
            }
            if (spin == nullptr && c->isVisibleTo(w.w) && c->isEnabled()) spin = qobject_cast<QAbstractSpinBox*>(c);
        }
    }
    QVERIFY2(seen > 5, qPrintable(QString::number(seen)));
    QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QLatin1Char('\n'))));
    QVERIFY(spin != nullptr);
    for (int page = 0; page < w->pages()->count(); ++page) {
        if (w->pages()->widget(page)->isAncestorOf(spin)) w->pages()->setCurrentIndex(page);
    }
    QApplication::processEvents();
    const QString before = spin->text();
    const QPointF at(spin->width() / 2.0, spin->height() / 2.0);
    QWheelEvent e(at, spin->mapToGlobal(at), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(spin, &e);
    QCOMPARE(spin->text(), before);
}

// Nothing is cut off: the labels and buttons of every page at least their minimum size, inside the
// window (also at 150 % and 200 %: ctest gui.wizard.scale150 / scale200)
void WizardTests::pagesFitTheWindow() {
    FakeHost host;
    Wizard w(new WizardWindow(host));
    QStringList overflows;
    for (const char* tool : {"amber-md", "amber-build", "farfar2", "gromacs", "phenix-rsr", "restraint-dicts"}) {
        w->selectTool(tool);
        w.settle();
        for (int page = 0; page < w->pages()->count(); ++page) {
            w->pages()->setCurrentIndex(page);
            QTest::qWait(30);
            QWidget* body = w->pages()->currentWidget();
            for (QWidget* child : body->findChildren<QWidget*>()) {
                if (!child->isVisibleTo(body) || child->inherits("QLineEditIconButton")) continue;
                const auto* label = qobject_cast<QLabel*>(child);
                const bool text = qobject_cast<QAbstractButton*>(child) || (label && !label->wordWrap() && !label->text().isEmpty());
                if (text && (child->width() < child->minimumSizeHint().width() || child->height() < child->minimumSizeHint().height())) {
                    overflows << QStringLiteral("%1 page %2: %3 '%4' is %5 x %6 px, less than %7 x %8")
                                     .arg(QString::fromLatin1(tool))
                                     .arg(page)
                                     .arg(QString::fromLatin1(child->metaObject()->className()), child->objectName())
                                     .arg(child->width())
                                     .arg(child->height())
                                     .arg(child->minimumSizeHint().width())
                                     .arg(child->minimumSizeHint().height());
                }
                // inside the scroll area that shows it (the pages scroll vertically only)
                for (QWidget* up = child->parentWidget(); up != nullptr && up != body->parentWidget(); up = up->parentWidget()) {
                    auto* scroll = qobject_cast<QScrollArea*>(up);
                    if (scroll == nullptr) continue;
                    const int right = child->mapTo(scroll->viewport(), QPoint(child->width(), 0)).x();
                    if ((text || qobject_cast<QLineEdit*>(child)) && right > scroll->viewport()->width()) {
                        overflows << QStringLiteral("%1 page %2: %3 '%4' ends at %5 px of %6")
                                         .arg(QString::fromLatin1(tool))
                                         .arg(page)
                                         .arg(QString::fromLatin1(child->metaObject()->className()), child->objectName())
                                         .arg(right)
                                         .arg(scroll->viewport()->width());
                    }
                    break;
                }
            }
        }
    }
    for (QPushButton* b : w->findChildren<QPushButton*>()) {
        if (b->isVisibleTo(w.w) && b->width() < b->minimumSizeHint().width()) overflows << b->objectName() + QStringLiteral(" is cut off");
    }
    QVERIFY2(overflows.isEmpty(), qPrintable(overflows.join(QLatin1Char('\n'))));
}

void WizardTests::screenshots() {
    const ConstantClock clock(at(2026, 11, 25, 12, 0));
    const QByteArray factor = qgetenv("QT_SCALE_FACTOR");
    const std::string suffix = factor.isEmpty() ? std::string("-100") : "-" + std::to_string(static_cast<int>(factor.toDouble() * 100));
    FakeHost host;
    host.document().edit("inputs", [](core::Project& p) {
        core::PlanNode& n = workflow::scratchNode(p.workflow, "amber-md");
        n.files = {{"topology", Value("/x/sys.parm7")}, {"coordinates", Value("/x/sys.rst7")}};
    });
    Wizard w(new WizardWindow(host));
    w->selectTool("amber-md");
    w.settle();
    const auto shot = [&](const std::string& name) {
        QTest::qWait(50);
        qInfo("screenshot %s", core::pathToUtf8(guitest::saveScreenshot(w.w, shotDir(), "wizard-" + name + suffix)).c_str());
    };
    shot("amber-md-files");
    w->pages()->setCurrentIndex(w->pageOf("engine"));
    shot("amber-md-engine");
    w->pages()->setCurrentIndex(w->pageOf("stages"));
    w->records("stages")->select(2);
    shot("amber-md-stages");
    w->bottomTabs()->setCurrentIndex(1);
    shot("amber-md-preview");
    w->selectTool("amber-build");
    w.settle();
    w->pages()->setCurrentIndex(1);
    shot("amber-build");
    // a planner step's wizard
    host.document().edit("plan", [](core::Project& p) { workflow::addNode(p.workflow, "gromacs", 40, 40); });
    Wizard step(new WizardWindow(host, host.document().project().workflow.nodes.front().id));
    step->pages()->setCurrentIndex(step->pageOf("stages"));
    QTest::qWait(50);
    qInfo("screenshot %s", core::pathToUtf8(guitest::saveScreenshot(step.w, shotDir(), "wizard-gromacs-step" + suffix)).c_str());
}

int main(int argc, char** argv) {
    const QByteArray platform = qgetenv("MDBRIDGE_GUI_TEST_PLATFORM");
    qputenv("QT_QPA_PLATFORM", platform.isEmpty() ? QByteArray("offscreen") : platform);
    QLocale::setDefault(QLocale::c());
    QApplication app(argc, argv);
    QApplication::setStyle(QStringLiteral("Fusion"));
    guitest::useBundledFont();
    WizardTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "test_wizard.moc"
