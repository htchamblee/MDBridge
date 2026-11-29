#include "gui/workflow/user_steps/user_steps_page.hpp"

#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QStringList>
#include <QStyle>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include "gui/display_path.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/workflow/lua/user_steps.hpp"

namespace mdbridge::app::user_steps {

namespace {

QString qt(const std::string& text) { return QString::fromStdString(text); }

QString joined(const std::vector<std::string>& items, const QString& separator) {
    QStringList out;
    for (const std::string& item : items) {
        out << qt(item);
    }
    return out.join(separator);
}

}  // namespace

UserStepsPage::UserStepsPage(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    m_intro = new QLabel(
        tr("User step types (.lua files) are read from these directories, the first one first: a step type "
           "defined in more than one of them is taken from the first. A file with an error is left out; "
           "the others load as usual."),
        this);
    m_intro->setWordWrap(true);
    layout->addWidget(m_intro);
    m_problems = new QLabel(this);
    m_problems->setWordWrap(true);
    m_problems->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_problems->setVisible(false);
    m_problems->setAccessibleName(tr("Problems of the directories"));
    layout->addWidget(m_problems);
    m_tree = new QTreeWidget(this);
    m_tree->setColumnCount(3);
    m_tree->setHeaderLabels({tr("Directory or file"), tr("Step types"), tr("Status")});
    m_tree->setAccessibleName(tr("User step files"));
    m_tree->setRootIsDecorated(true);
    m_tree->setUniformRowHeights(true);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tree->header()->setStretchLastSection(true);
    layout->addWidget(m_tree, 1);
    auto* buttons = new QHBoxLayout();
    buttons->addStretch(1);
    m_reload = new QPushButton(tr("Reload"), this);
    m_reload->setToolTip(tr("Read the directories again (after adding or changing a .lua file)"));
    m_reload->setVisible(false);
    connect(m_reload, &QPushButton::clicked, this, [this] {
        if (m_reloadFunction) {
            m_reloadFunction();
        }
    });
    buttons->addWidget(m_reload);
    layout->addLayout(buttons);
    setSteps(nullptr);
}

void UserStepsPage::setReload(std::function<void()> reload) {
    m_reloadFunction = std::move(reload);
    m_reload->setVisible(static_cast<bool>(m_reloadFunction));
}

void UserStepsPage::setSteps(const workflow::lua::ProjectSteps* steps) {
    m_tree->clear();
    if (steps == nullptr) {
        m_problems->setText(tr("No user steps are loaded."));
        m_problems->setVisible(true);
        return;
    }
    const QStyle* look = style();
    const QIcon errorIcon = look->standardIcon(QStyle::SP_MessageBoxCritical);
    const QIcon warningIcon = look->standardIcon(QStyle::SP_MessageBoxWarning);
    const std::vector<std::string>& problems = steps->dirProblems();
    m_problems->setText(problems.empty() ? QString() : joined(problems, QStringLiteral("\n")));
    m_problems->setVisible(!problems.empty());
    for (const workflow::lua::StepDir& folder : steps->folders()) {
        auto* item = new QTreeWidgetItem(m_tree);
        item->setText(0, gui::displayPath(folder.path));
        QString source = qt(std::string(workflow::lua::stepSourceLabel(folder.source)));
        if (!folder.listed.empty()) {
            source += QStringLiteral(" (") + qt(folder.listed) + QStringLiteral(")");
        }
        int count = 0;
        for (const workflow::lua::UserStepFile& file : steps->files()) {
            if (file.path.parent_path().lexically_normal() != folder.path.lexically_normal()) {
                continue;
            }
            ++count;
            auto* child = new QTreeWidgetItem(item);
            child->setText(0, qt(core::pathToUtf8(file.path.filename())));
            child->setToolTip(0, gui::displayPath(file.path));
            child->setText(1, file.steps.empty() ? tr("none") : joined(file.steps, QStringLiteral(", ")));
            QStringList lines;
            for (const std::string& e : file.errors) {
                lines << tr("error: %1").arg(gui::displayPathsIn(qt(e)));
            }
            for (const std::string& w : file.warnings) {
                lines << tr("warning: %1").arg(gui::displayPathsIn(qt(w)));
            }
            if (!file.errors.empty()) {
                child->setIcon(2, errorIcon);
                child->setText(2, lines.front());
            } else if (!file.warnings.empty()) {
                child->setIcon(2, warningIcon);
                child->setText(2, lines.front());
            } else {
                child->setText(2, tr("loaded (SHA-256 %1…)").arg(qt(file.sha256.substr(0, 12))));
            }
            child->setToolTip(2, lines.isEmpty() ? tr("SHA-256 %1").arg(qt(file.sha256)) : lines.join(QStringLiteral("\n")));
        }
        std::error_code error;
        const bool exists = std::filesystem::is_directory(folder.path, error);
        item->setText(2, source + QStringLiteral(": ") +
                             (!exists ? tr("no such directory") : count == 0 ? tr("no .lua files") : tr("%n file(s)", nullptr, count)));
        item->setExpanded(true);
    }
}

UserStepsDialog::UserStepsDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("User step types"));
    auto* layout = new QVBoxLayout(this);
    m_page = new UserStepsPage(this);
    layout->addWidget(m_page, 1);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(box);
    resize(760, 420);
}

}  // namespace mdbridge::app::user_steps
