#include "gui/workflow/user_steps/outside_paths_prompt.hpp"

#include <QObject>
#include <QString>
#include <QStringList>

#include "gui/dialogs/prompts.hpp"
#include "gui/display_path.hpp"
#include "gui/forms/field_widgets.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/core/project_document.hpp"

namespace mdbridge::app::user_steps {

namespace {

QString qt(const std::string& text) { return QString::fromStdString(text); }

QString usesText(const workflow::OutsidePath& path) {
    QStringList lines;
    for (const workflow::OutsideUse& use : path.uses) {
        lines << QStringLiteral("  ") + gui::displayPathsIn(qt(use.label));
    }
    return lines.join(QStringLiteral("\n"));
}

bool isPlanFolder(const workflow::OutsidePath& path) {
    for (const workflow::OutsideUse& use : path.uses) {
        if (use.kind == workflow::OutsideKind::PlanFolder) {
            return true;
        }
    }
    return false;
}

}  // namespace

std::vector<PathChoice> askAboutOutsidePaths(QWidget* parent, Prompter& prompter,
                                             const std::vector<workflow::OutsidePath>& paths,
                                             const std::filesystem::path& projectFile) {
    std::vector<PathChoice> choices;
    if (paths.empty()) {
        return choices;
    }
    for (const workflow::OutsidePath& path : paths) {
        choices.push_back(PathChoice{path.path, {}});
    }
    const QString folder = gui::displayPath(projectFile.parent_path());
    QStringList all;
    for (const workflow::OutsidePath& path : paths) {
        all << gui::displayPath(qt(path.absolute)) + QStringLiteral("\n") + usesText(path);
    }
    Question warning;
    warning.kind = QStringLiteral("outside-paths");
    warning.path = gui::displayPath(projectFile);
    warning.title = QObject::tr("Paths outside the project folder");
    warning.text = QObject::tr("This project was opened from another place, and its plan uses %n path(s) outside "
                               "its folder %1. The plan's steps, also steps that come with the project, can "
                               "read the files there. Use each path only if you trust the project.",
                               nullptr, static_cast<int>(paths.size()))
                       .arg(folder);
    warning.detail = all.join(QStringLiteral("\n\n"));
    warning.choices = {{QStringLiteral("review"), QObject::tr("Choose for each…")},
                       {QStringLiteral("accept"), QObject::tr("Use them as written")}};
    warning.defaultId = QStringLiteral("review");
    if (prompter.ask(parent, warning) != QStringLiteral("review")) {
        return choices;
    }
    for (std::size_t i = 0; i < paths.size(); ++i) {
        const workflow::OutsidePath& path = paths[i];
        Question question;
        question.kind = QStringLiteral("outside-path");
        question.path = qt(path.path);
        question.title = QObject::tr("Path outside the project folder");
        question.text = QObject::tr("%1 is outside the project folder. Use it as written, or choose another "
                                    "location?")
                            .arg(gui::displayPath(qt(path.absolute)));
        question.detail = usesText(path);
        question.choices = {{QStringLiteral("accept"), QObject::tr("Use as written")}};
        if (path.replaceable) {
            question.choices.emplace_back(QStringLiteral("choose"), QObject::tr("Choose another location…"));
        }
        if (prompter.ask(parent, question) != QStringLiteral("choose") || !path.replaceable) {
            continue;
        }
        forms::FileDialogRequest request;
        request.mode = isPlanFolder(path) ? forms::PathMode::Folder : forms::PathMode::OpenFile;
        request.title = isPlanFolder(path) ? QObject::tr("Choose the folder") : QObject::tr("Choose the file");
        request.start = gui::displayPath(projectFile.parent_path());
        const QStringList picked = forms::runFileDialog(parent, request);
        if (!picked.isEmpty() && !picked.front().isEmpty()) {
            choices[i].replacement = picked.front().toStdString();
        }
    }
    return choices;
}

std::vector<PathChoice> checkPathsAtOpen(QWidget* parent, Prompter& prompter, core::ProjectDocument& document,
                                         const workflow::Generators& generators,
                                         const std::vector<std::filesystem::path>& recent) {
    if (!document.hasPath() || !workflow::openedFromAnotherPlace(document.path(), recent)) {
        return {};
    }
    const std::vector<workflow::OutsidePath> paths = workflow::outsidePaths(document.project(), document.path(), generators);
    std::vector<PathChoice> choices = askAboutOutsidePaths(parent, prompter, paths, document.path());
    bool any = false;
    for (const PathChoice& choice : choices) {
        any = any || !choice.replacement.empty();
    }
    if (any) {
        const std::filesystem::path file = document.path();
        document.edit(QObject::tr("Choose other locations").toStdString(), [&](core::Project& project) {
            for (const PathChoice& choice : choices) {
                if (!choice.replacement.empty()) {
                    const std::string text = forms::pickedPathText(document, qt(choice.replacement)).toStdString();
                    workflow::replaceOutsidePath(project, choice.path, text, generators, file);
                }
            }
        });
    }
    return choices;
}

}  // namespace mdbridge::app::user_steps
