#pragma once
// The settings page of user step types (milestone 7 W3-D; owner decision D8; DIFFERENCES US-03):
// the directories the open project's user steps are read from, in their order of precedence, each .lua
// file found there with the step types it gave, and its errors and warnings. Self-contained: RNAdo or
// the planner shows it in its settings or in a dialog (UserStepsDialog) for the project's
// workflow::lua::ProjectSteps, and gives it a reload function (the project's steps loaded again).

#include <functional>

#include <QDialog>
#include <QWidget>

class QLabel;
class QPushButton;
class QTreeWidget;

namespace mdbridge::workflow::lua {
class ProjectSteps;
}

namespace mdbridge::app::user_steps {

class UserStepsPage : public QWidget {
public:
    explicit UserStepsPage(QWidget* parent = nullptr);

    // Shows `steps` (nullptr: none loaded; the page then says so). The page keeps no pointer.
    void setSteps(const workflow::lua::ProjectSteps* steps);
    // *Reload* calls `reload` (which loads the project's steps again and calls setSteps); without
    // one the button is hidden.
    void setReload(std::function<void()> reload);

    // For tests: the list (top level: the directories, with where they come from and how many files in
    // the status column; their children: the files; columns: name, step types, status) and the
    // problems above it.
    QTreeWidget* tree() const { return m_tree; }
    QLabel* problems() const { return m_problems; }
    QPushButton* reloadButton() const { return m_reload; }

private:
    QLabel* m_intro = nullptr;
    QLabel* m_problems = nullptr;
    QTreeWidget* m_tree = nullptr;
    QPushButton* m_reload = nullptr;
    std::function<void()> m_reloadFunction;
};

// The page in a dialog with *Close* (title "User step types").
class UserStepsDialog : public QDialog {
public:
    explicit UserStepsDialog(QWidget* parent = nullptr);
    UserStepsPage* page() const { return m_page; }

private:
    UserStepsPage* m_page = nullptr;
};

}  // namespace mdbridge::app::user_steps
