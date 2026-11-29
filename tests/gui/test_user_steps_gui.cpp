// User step types in the interface (milestone 7 W3-D; DIFFERENCES US-03, US-04): the settings page
// lists the directories in their order, each file with its step types and errors, and the directories'
// problems; the prompt about paths outside the project directory (owner decision of 2026-11-29) asks
// through the Prompter, chooses another location through the file dialog and applies it to the
// document as one undo step, and asks nothing for a project opened from here before. A screenshot of
// the page (artifact). Qt Test, offscreen.

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <QApplication>
#include <QDir>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>

#include "gui/dialogs/prompts.hpp"
#include "gui/display_path.hpp"
#include "gui/forms/field_widgets.hpp"
#include "gui/workflow/user_steps/outside_paths_prompt.hpp"
#include "gui/workflow/user_steps/user_steps_page.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project_document.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/lua/user_steps.hpp"
#include "mdbridge/workflow/outside_paths.hpp"

namespace fs = std::filesystem;
using namespace mdbridge;

namespace {

void put(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string generic(const fs::path& p) { return fs::absolute(p).lexically_normal().generic_string(); }

const std::string kGood = "return {api = 1, version = '1', name = 'us-good', label = 'Good', category = 'Analysis'}\n";

// Answers by question kind (in turn when a kind has several answers); records what was asked.
class AnsweringPrompter : public app::Prompter {
public:
    std::map<QString, std::vector<QString>> answers;
    std::vector<app::Question> asked;
    QString ask(QWidget*, const app::Question& question) override {
        asked.push_back(question);
        std::vector<QString>& queue = answers[question.kind];
        if (queue.empty()) {
            return question.choices.front().first;
        }
        QString answer = queue.front();
        queue.erase(queue.begin());
        return answer;
    }
    void message(QWidget*, app::MessageKind, const QString&, const QString&) override {}
    void printError(const QString&) override {}
};

const workflow::Generators& builtIns() {
    static const std::unique_ptr<workflow::Generators> loaded = [] {
        auto g = std::make_unique<workflow::Generators>();
        workflow::lua::registerBuiltInSteps(*g);
        return g;
    }();
    return *loaded;
}

}  // namespace

class UserStepsGuiTest : public QObject {
    Q_OBJECT

private slots:
    void pageListsFoldersFilesAndProblems() {
        QTemporaryDir dir;
        const fs::path root = core::pathFromUtf8(dir.path().toStdString());
        put(root / "proj" / "steps" / "good.lua", kGood);
        put(root / "proj" / "steps" / "bad.lua", "return {");
        put(root / "user" / "other.lua", kGood);  // the same name again: taken from the project
        std::vector<workflow::lua::StepDir> folders{
            {root / "proj" / "steps", workflow::lua::StepSource::ProjectSteps, {}},
            {root / "proj" / "missing", workflow::lua::StepSource::ProjectDir, "missing"},
            {root / "user", workflow::lua::StepSource::UserDir, {}}};
        const workflow::lua::ProjectSteps steps(builtIns(), folders);
        app::user_steps::UserStepsPage page;
        page.resize(760, 360);
        page.setSteps(&steps);
        QTreeWidget* tree = page.tree();
        QCOMPARE(tree->topLevelItemCount(), 3);
        QTreeWidgetItem* project = tree->topLevelItem(0);
        QCOMPARE(project->text(2), QStringLiteral("the project's steps directory: 2 file(s)"));
        QCOMPARE(project->childCount(), 2);
        QCOMPARE(project->child(0)->text(0), QStringLiteral("bad.lua"));
        QVERIFY(project->child(0)->text(2).startsWith(QStringLiteral("error: ")));
        QCOMPARE(project->child(1)->text(1), QStringLiteral("us-good"));
        QVERIFY2(project->child(1)->text(2).startsWith(QStringLiteral("warning: the step type 'us-good' is defined in "
                                                                       "more than one place")),
                 qPrintable(project->child(1)->text(2)));
        QCOMPARE(tree->topLevelItem(1)->text(2), QStringLiteral("a directory the project lists (missing): no such directory"));
        QCOMPARE(tree->topLevelItem(2)->child(0)->text(1), QStringLiteral("none"));
        QVERIFY(!page.problems()->isHidden());
        QVERIFY(page.problems()->text().contains(QStringLiteral("does not exist")));
        // Reload
        QVERIFY(page.reloadButton()->isHidden());
        int reloads = 0;
        page.setReload([&reloads] { ++reloads; });
        QVERIFY(!page.reloadButton()->isHidden());
        QTest::mouseClick(page.reloadButton(), Qt::LeftButton);
        QCOMPARE(reloads, 1);
        // a clean load: no problems shown, "loaded"
        put(root / "clean" / "good.lua", kGood);
        const workflow::lua::ProjectSteps clean(builtIns(), {{root / "clean", workflow::lua::StepSource::UserDir, {}}});
        page.setSteps(&clean);
        QVERIFY(page.problems()->isHidden());
        QVERIFY(tree->topLevelItem(0)->child(0)->text(2).startsWith(QStringLiteral("loaded (SHA-256 ")));
        page.setSteps(nullptr);
        QCOMPARE(tree->topLevelItemCount(), 0);
        page.setSteps(&steps);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        const QString shots = QStringLiteral(MDBRIDGE_GUI_SCREENSHOT_DIR);
        QDir().mkpath(shots);
        page.grab().save(shots + QStringLiteral("/user-steps-page.png"));
        app::user_steps::UserStepsDialog dialog;
        QCOMPARE(dialog.windowTitle(), QStringLiteral("User step types"));
        QVERIFY(dialog.page() != nullptr);
    }

    void promptAcceptsOrChoosesAnotherLocation() {
        QTemporaryDir dir;
        const fs::path root = core::pathFromUtf8(dir.path().toStdString());
        const fs::path file = root / "proj" / "p.mdatk.toml";
        const std::string elsewhere = generic(root / "elsewhere");
        put(file, "format = \"mdatk-project\"\n\n[workflow]\nproject_name = \"p\"\nout_dir = \"" + elsewhere +
                      "/plan\"\n\n[[workflow.nodes]]\nid = \"in\"\ntool = \"input-file\"\nstep = 0\n"
                      "[workflow.nodes.settings]\npath = \"" + elsewhere + "/top.parm7\"\nkind = \"parm7\"\n");
        core::ProjectDocument document;
        document.open(file);
        const std::unique_ptr<workflow::lua::ProjectSteps> steps =
            workflow::lua::loadProjectSteps(builtIns(), file, document.project().workflow);
        // not opened from another place: nothing is asked
        AnsweringPrompter known;
        QVERIFY(app::user_steps::checkPathsAtOpen(nullptr, known, document, steps->generators(), false).empty());
        QVERIFY(known.asked.empty());
        // from another place: the warning names both paths; review: keep the plan directory, choose a file
        const std::string chosen = generic(root / "proj" / "inputs" / "top.parm7");
        app::forms::FileDialogFunction previous =
            app::forms::setFileDialogFunction([&chosen](QWidget*, const app::forms::FileDialogRequest& request) {
                return request.mode == app::forms::PathMode::OpenFile ? QStringList{QString::fromStdString(chosen)}
                                                                      : QStringList{};
            });
        AnsweringPrompter prompter;
        prompter.answers[QStringLiteral("outside-paths")] = {QStringLiteral("review")};
        prompter.answers[QStringLiteral("outside-path")] = {QStringLiteral("accept"), QStringLiteral("choose")};
        const std::vector<app::user_steps::PathChoice> choices =
            app::user_steps::checkPathsAtOpen(nullptr, prompter, document, steps->generators(), true);
        app::forms::setFileDialogFunction(previous);
        QCOMPARE(prompter.asked.size(), std::size_t{3});
        QCOMPARE(prompter.asked[0].kind, QStringLiteral("outside-paths"));
        // the warning shows the paths with the platform's separators (WN-12)
        QVERIFY(prompter.asked[0].detail.contains(app::gui::displayPath(core::pathFromUtf8(elsewhere + "/plan"))));
        QVERIFY(prompter.asked[0].detail.contains(app::gui::displayPath(core::pathFromUtf8(elsewhere + "/top.parm7"))));
        QVERIFY(prompter.asked[0].text.contains(QStringLiteral("2 path(s)")));
        QCOMPARE(prompter.asked[2].path, QString::fromStdString(elsewhere + "/top.parm7"));
        QCOMPARE(prompter.asked[2].choices.size(), std::size_t{2});
        QCOMPARE(choices.size(), std::size_t{2});
        QVERIFY(choices[0].replacement.empty());
        QCOMPARE(QString::fromStdString(choices[1].replacement), QString::fromStdString(chosen));
        // applied as one undo step, written relative to the project directory
        QCOMPARE(QString::fromStdString(document.project().workflow.out_dir), QString::fromStdString(elsewhere + "/plan"));
        const auto pathSetting = [&document] {
            const core::Value settings(document.project().workflow.nodes[0].settings);
            const core::Value* path = settings.find("path");
            return path != nullptr ? QString::fromStdString(path->stringOr()) : QString();
        };
        QCOMPARE(pathSetting(), QStringLiteral("inputs/top.parm7"));
        QVERIFY(document.isModified());
        document.undo();
        QCOMPARE(pathSetting(), QString::fromStdString(elsewhere + "/top.parm7"));
        // "Use them as written": one question, nothing changes
        AnsweringPrompter accepting;
        accepting.answers[QStringLiteral("outside-paths")] = {QStringLiteral("accept")};
        const auto kept = app::user_steps::checkPathsAtOpen(nullptr, accepting, document, steps->generators(), true);
        QCOMPARE(accepting.asked.size(), std::size_t{1});
        QCOMPARE(kept.size(), std::size_t{2});
        QVERIFY(kept[1].replacement.empty());
    }
};

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    UserStepsGuiTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_user_steps_gui.moc"
