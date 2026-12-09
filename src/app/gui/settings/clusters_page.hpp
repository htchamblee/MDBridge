#pragma once
// The Settings window's Clusters page: the cluster profiles of <config>/mdatk/clusters.toml (shared with MDATK,
// D9; mdbridge/workflow/clusters.hpp) as MDATK 0.1.4.1's *Cluster profiles…* window edits them
// (mdatk/gui/clusterdialog.py): the profiles listed with New, Duplicate and Delete; the selected one's name, GPU,
// cushion, wall-time line and submit command; its job header, module lines per program and queues on tabs; its
// run speeds with *Learn from runs…* and *Remove*. The names are checked before saving (none empty, none twice,
// every profile a queue); a profiles file that cannot be read is reported, its profiles not shown, and kept as
// clusters.toml.unreadable when the page saves (never replaced unseen). Entries MDATK does not know are kept
// (CL-01). docs/DIFFERENCES.md CL-08 for what differs from MDATK's window.

#include <filesystem>
#include <optional>
#include <vector>

#include <QString>
#include <QStringList>

#include "gui/settings/settings_window.hpp"
#include "mdbridge/workflow/clusters.hpp"

class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QTabWidget;
class QTableWidget;
class QTableWidgetItem;

namespace mdbridge::app::settings {

class CellDelegate;

class ClustersPage : public SettingsPage {
    Q_OBJECT

public:
    // `path`: the profiles file (empty: workflow::clusters::profilesPath()); `log`: where "Cluster profiles saved:
    // ..." goes.
    explicit ClustersPage(std::filesystem::path path = {}, SettingsLog log = {}, QWidget* parent = nullptr);

    QString key() const override { return QString::fromLatin1(kClustersPage); }
    QString title() const override { return tr("Clusters"); }
    void store() override { storeCurrent(); }
    bool dirty() const override { return m_dirty; }
    bool save() override;

    // ---- MDATK's actions ----
    void newProfile();   // a new profile (TAMU HPRC Grace's starting point)
    void duplicate();    // a copy of the selected profile after it, "<name> copy"
    void deleteProfile();
    void addQueue();
    void removeQueue();  // the selected queue
    // The speeds of the finished GPU runs in `folder` (empty: a folder dialog) added to the selected profile.
    std::vector<workflow::clusters::Benchmark> learnFromFolder(const QString& folder = {});
    void removeSpeeds();  // the selected run speeds
    // Why the profiles cannot be saved as they are ("" none): a profile without a name, names used twice, a
    // profile without a queue.
    QStringList problems() const;

    // ---- state ----
    const std::vector<workflow::clusters::Profile>& profiles() const { return m_file.profiles; }
    std::optional<int> current() const { return m_current; }
    QString unreadable() const { return QString::fromStdString(m_file.unreadable); }
    QString statusText() const;
    std::filesystem::path target() const;

    QListWidget* profileList() const { return m_list; }
    QWidget* editor() const { return m_editor; }
    QLineEdit* nameEdit() const { return m_name; }
    QLineEdit* gpuEdit() const { return m_gpu; }
    QDoubleSpinBox* cushionBox() const { return m_cushion; }
    QLineEdit* timeDirectiveEdit() const { return m_timeDirective; }
    QLineEdit* submitEdit() const { return m_submit; }
    QPlainTextEdit* headerEdit() const { return m_header; }
    QLineEdit* moduleEdit(const QString& key) const;
    QTabWidget* tabs() const { return m_tabs; }
    QTableWidget* queueTable() const { return m_queues; }
    QTableWidget* speedTable() const { return m_speeds; }

private:
    void fillList();
    void select(int index);
    void onRow(int row);
    void loadCurrent();
    void storeCurrent();
    void fillSpeeds(const workflow::clusters::Profile& p);
    void appendQueue(const workflow::clusters::Queue& q);
    void queueEdited(QTableWidgetItem* item);
    void commitQueueEditor();
    void changed();
    void sensitive();
    QString unique(const QString& name) const;

    std::filesystem::path m_path;
    SettingsLog m_log;
    workflow::clusters::ProfilesFile m_file;
    std::vector<core::Table> m_queueExtras;  // the kept entries of the queues shown, row by row (CL-01)
    std::optional<int> m_current;
    bool m_dirty = false;
    bool m_loading = false;

    QListWidget* m_list = nullptr;
    QWidget* m_editor = nullptr;
    QLineEdit* m_name = nullptr;
    QLineEdit* m_gpu = nullptr;
    QDoubleSpinBox* m_cushion = nullptr;
    QLineEdit* m_timeDirective = nullptr;
    QLineEdit* m_submit = nullptr;
    QPlainTextEdit* m_header = nullptr;
    std::vector<std::pair<QString, QLineEdit*>> m_modules;
    QTabWidget* m_tabs = nullptr;
    QTableWidget* m_queues = nullptr;
    CellDelegate* m_queueCells = nullptr;  // commits a queue cell still being edited
    QTableWidget* m_speeds = nullptr;
    QLabel* m_speedNote = nullptr;
    QLabel* m_status = nullptr;
};

}  // namespace mdbridge::app::settings
