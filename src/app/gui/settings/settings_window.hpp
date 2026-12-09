#pragma once
// The Settings window (owner decision D16 of milestone 9, docs/specs/m9-plan.md section 6.1; docs/DIFFERENCES.md
// CL-08): what describes this computer and its user, never what changes results, so a project writes the same
// scripts on any machine. Opened from RNAdo's menu (*Settings…*, Ctrl+,; one shell, D5); *Cluster profiles…*, the
// menu item of MDATK 0.1.0, opens it on its Clusters page.
//
//   left    the pages (a list; one entry per page)
//   right   the page shown
//   bottom  Save (every page with unsaved edits) and Close
//
// Pages: Clusters (settings::ClustersPage, wave C1). The plan's other pages (Programs, Conda environments, User
// step folders, Running, Appearance) are added to makePages() in settings_window.cpp as they come; a page is a
// SettingsPage: its key, its title, whether it has unsaved edits and how it saves them. Closing the window (also
// with RNAdo) saves every page; a page that cannot save as it is (its status says why) keeps the window open on
// that page, as MDATK's Cluster profiles window does.

#include <functional>
#include <vector>

#include <QString>
#include <QStringList>
#include <QWidget>

class QListWidget;
class QPushButton;
class QStackedWidget;

namespace mdbridge::app::settings {

// The key of the Clusters page.
inline constexpr const char* kClustersPage = "clusters";

class SettingsPage : public QWidget {
    Q_OBJECT

public:
    using QWidget::QWidget;

    virtual QString key() const = 0;    // "clusters": the page's object name is "settings.<key>"
    virtual QString title() const = 0;  // its entry in the list
    // Takes what is being typed (a table cell still open, a number not yet entered) into the page's values.
    virtual void store() {}
    // Edits that are not saved yet.
    virtual bool dirty() const = 0;
    // Saves the page's values; false when it cannot as they are (the page says why).
    virtual bool save() = 0;
};

// What the pages tell their host: a line for the program's log.
using SettingsLog = std::function<void(const QString& line)>;

class SettingsWindow : public QWidget {
    Q_OBJECT

public:
    explicit SettingsWindow(QWidget* parent = nullptr, SettingsLog log = {});

    QStringList pageKeys() const;
    SettingsPage* page(const QString& key) const;
    SettingsPage* currentPage() const;
    // Shows the page `key` (the first for an unknown key).
    void showPage(const QString& key);
    // Save: every page with unsaved edits; false when one could not save (it is shown).
    bool saveAll();
    // Closes the window, saving first; false when it stays open (a page could not save).
    bool closeWindow();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void addPage(SettingsPage* page);

    QListWidget* m_list = nullptr;
    QStackedWidget* m_stack = nullptr;
    std::vector<SettingsPage*> m_pages;
};

}  // namespace mdbridge::app::settings
