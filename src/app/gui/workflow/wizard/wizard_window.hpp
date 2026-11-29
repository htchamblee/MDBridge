#pragma once
// The script wizard (milestone 7 W3-C; MDATK v0.0.4.1 gui/wizard.py WizardWindow, with the fixes of
// docs/DIFFERENCES.md "Script wizard", WZ-xx): a window that edits and writes one step of the
// project's plan, knowing its host only through tools::Host (RNAdo, owner decision D7; tests use any
// object that implements it).
//
// Stand-alone (node id ""): a list of the step types that write files on the left; each step type's
// settings are kept in the project's [workflow] scratch area (workflow::scratchNode), the step
// type used last is last there and the wizard reopens on it. From the planner (*Edit in wizard…*,
// a node id): the step's type is fixed and its inputs come from the plan's connections.
//
// The window: the step type's label and description, the naming row (project name, step number,
// title, time stamp with New, the directory with Change…; the project name, time stamp and directory only
// stand-alone), a tab per page (Files: the input ports, with the file chosen for each port no
// connection feeds, and the files the step produces; one tab per section of the schema: an
// OptionForm, or a RecordEditor for a repeated section), Checks (the step's issues; clicking one
// selects its field) and Preview (every file the step writes, generated from the settings as they
// are, typed text included), the status line ("8 files · 0 errors · 3 warnings") and the buttons
// Defaults, Write and run…, Write files, Open directory, Close.
//
// Everything the user changes is an edit of the host's document (one undo step each, the modified
// marker: forms::FieldWidget); opening the wizard and choosing a step type fill in the step's
// defaults through Host::withoutEdit (MDATK 0.0.11: no change of the plan). The window follows
// every change of the document (undo, the planner's edits, another program's plan): its fields show
// the document's values, and a step whose place in the plan moved is shown at its new place.
//
// The preview is computed on a worker thread 250 ms after the last change (StepContext::preview: no
// PubChem lookups), never inside the event loop; a newer change cancels a computation still
// running. Write files resolves the plan again and writes the step (no master script) with a step
// log entry; a step whose generator may look compounds up on PubChem (LUA-18) is written as a job of
// the host (Host::jobs: its progress and Cancel). Write and run… then runs the step's main script
// through Host::runScripts.

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QWidget>

#include "gui/background.hpp"
#include "gui/workflow/wizard/wizard_engine.hpp"
#include "mdbridge/core/project_document.hpp"
#include "mdbridge/core/step_types.hpp"

class QComboBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSplitter;
class QTabWidget;
class QTreeWidget;
class QVBoxLayout;
class QGridLayout;

namespace mdbridge::workflow {
class Generators;
}

namespace mdbridge::app::forms {
class FieldWidget;
class FormContext;
}

namespace mdbridge::app::tools {
class Host;
}

namespace mdbridge::app::wizard {

class ElidedText;
class InputFileField;
class OptionForm;
class RecordEditor;

class WizardWindow : public QWidget {
    Q_OBJECT

public:
    // `nodeId` "": stand-alone on the step type used last (Amber MD the first time), else the plan's
    // step `nodeId`. The window stays above `parent` (default: host.window()) and is deleted when
    // closed. `generators`: the step types' generators (default: defaultGenerators(), the bundled
    // ones); they must outlive the window.
    explicit WizardWindow(tools::Host& host, const std::string& nodeId = {}, QWidget* parent = nullptr,
                          const workflow::Generators* generators = nullptr);
    ~WizardWindow() override;
    WizardWindow(const WizardWindow&) = delete;
    WizardWindow& operator=(const WizardWindow&) = delete;

    tools::Host& host() const { return m_host; }
    bool standalone() const { return m_standalone; }
    // The node edited ("wizard-<tool>" stand-alone) and its step type.
    const std::string& nodeId() const { return m_nodeId; }
    const std::string& tool() const { return m_type.name; }
    const core::StepType& stepType() const { return m_type; }
    // Where the node is in the document now ("" when it is gone).
    std::string nodePath() const;

    // Stand-alone: shows the settings of step type `name` (MDATK select_tool; an unknown one or one
    // that writes no files: Amber MD). No edit of the plan (Host::withoutEdit).
    void selectTool(const std::string& name);

    // ---- the pages ----
    QTabWidget* pages() const { return m_pages; }
    // The page of section `key` (-1: none); the Files page is 0.
    int pageOf(const std::string& sectionKey) const;
    OptionForm* form(const std::string& sectionKey) const;
    RecordEditor* records(const std::string& sectionKey) const;
    // The widget that edits option `key` of section `sectionKey` (a repeated section: of its
    // selected record), its field widget, null when there is none.
    forms::FieldWidget* field(const std::string& sectionKey, const std::string& key) const;
    // The Files page's field of input port `port` (null when a connection feeds it) and the text
    // shown for a connected port.
    InputFileField* inputField(const std::string& port) const;
    QString connectedText(const std::string& port) const;
    QString outputsText() const;
    QTreeWidget* toolList() const { return m_tools; }

    // ---- checks, preview, status ----
    // The issues listed (errors, then warnings, then infos).
    const std::vector<core::Issue>& issues() const { return m_issues; }
    QListWidget* checksList() const { return m_checks; }
    // Checks and Preview.
    QTabWidget* bottomTabs() const { return m_bottom; }
    QString checksTabText() const;
    // The files the preview has (Write writes them), and the file shown.
    const std::vector<workflow::GeneratedFile>& files() const { return m_files; }
    QString previewFile() const;
    QString previewText() const;
    void showPreviewFile(const QString& name);
    QString statusText() const;
    QString stampText() const;
    QString folderText() const;
    QPushButton* button(const QString& which) const;  // write, run, defaults, open_folder, close, new_stamp, change_folder

    // ---- the actions ----
    // Clicking issue `row` of the Checks list: its field's page, record and field (MDATK _on_issue).
    void activateIssue(int row);
    // Write files / Write and run….
    void writeFiles(bool run = false);
    // Defaults: the step type's default settings (one undo step).
    void resetDefaults();
    void openFolder();
    // New: a new time stamp (WG-15: never the current one).
    void newStamp();
    // Change…: the directory of the generated steps (stand-alone).
    void chooseFolder();

    // A write job is running.
    bool busy() const { return m_writing; }
    // The preview waits for its delay or is being computed.
    bool previewPending() const;
    // Computes a pending preview now and waits until it is shown (tests; MDATK's tests wait out the
    // 250 ms timer): false when it was not shown within `timeoutMs`.
    bool waitForPreview(int timeoutMs = 60000);

    // How Open directory opens the directory (QDesktopServices::openUrl by default; tests record).
    using UrlOpener = std::function<bool(const QUrl& url)>;
    void setUrlOpener(UrlOpener opener);

    // The delay between the last change and the preview (MDATK: 250 ms).
    static constexpr int kPreviewDelayMs = 250;

signals:
    // A preview was shown (checks, files, buttons up to date).
    void previewShown();
    // Write files ended: the files written (none when nothing was written).
    void filesWritten(const QStringList& files);

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    struct PortRow {
        std::string name, label;
        std::vector<std::string> kinds;
        bool optional = false, multiple = false, connected = false;
        bool operator==(const PortRow&) const = default;
    };

    core::ProjectDocument& document() const;
    // The step types (generators and schemas) the wizard works with: the one seam for the open
    // project's registry (W3-D): the generators given to the constructor, else host.stepTypes().
    const workflow::Generators& stepTypes() const;
    const core::StepType* findType(std::string_view name) const;
    std::vector<std::pair<std::string, std::vector<const core::StepType*>>> typesByCategory() const;
    const core::PlanNode* node() const;
    std::optional<NodeLocation> location() const;
    void buildChrome();
    QWidget* buildToolList();
    QWidget* buildHeader();
    QWidget* buildBottom();
    QWidget* buildActions();
    void loadNode();
    void buildNaming();
    void buildPages();
    QWidget* buildFilesPage();
    void fillInputs();
    std::vector<PortRow> portRows() const;
    std::map<std::string, std::string> connectedSources() const;
    void onDocumentChanged(const core::DocumentChange& change);
    void syncForms();
    void schedulePreview(int delayMs = kPreviewDelayMs);
    void startPreview();
    PlanRequest request(bool withTyped) const;
    void applyTyped(core::Project& project) const;
    void showPreview(const Preview& preview);
    void showIssues();
    void showCurrentFile();
    void updateButtons();
    void finishWrite(const WriteResult& result, bool run);
    void focusField(const std::string& sectionKey, const std::string& key);

    tools::Host& m_host;
    const workflow::Generators* m_generators = nullptr;
    bool m_standalone = true;
    std::string m_nodeId;
    core::StepType m_type;
    std::optional<NodeLocation> m_location;
    std::unique_ptr<forms::FormContext> m_context;

    QWidget* m_body = nullptr;
    QTreeWidget* m_tools = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_descLabel = nullptr;
    QGridLayout* m_namingGrid = nullptr;
    QWidget* m_namingRow = nullptr;
    QPointer<QWidget> m_projectField;
    QPointer<QWidget> m_stepField;
    QPointer<QWidget> m_titleField;
    QPointer<QWidget> m_stampField;
    QLabel* m_stampLabel = nullptr;
    ElidedText* m_folderText = nullptr;
    QTabWidget* m_pages = nullptr;
    QSplitter* m_split = nullptr;
    bool m_sized = false;
    QTabWidget* m_bottom = nullptr;
    QListWidget* m_checks = nullptr;
    QComboBox* m_previewCombo = nullptr;
    QPlainTextEdit* m_preview = nullptr;
    QLabel* m_status = nullptr;
    std::map<QString, QPushButton*> m_buttons;

    // the pages of the current node
    std::map<std::string, QPointer<OptionForm>> m_forms;
    std::map<std::string, QPointer<RecordEditor>> m_records;
    std::map<std::string, int> m_sectionPages;
    QWidget* m_inputsBox = nullptr;
    QGridLayout* m_inputsGrid = nullptr;
    QLabel* m_outputsLabel = nullptr;
    std::map<std::string, QPointer<InputFileField>> m_inputFields;
    std::map<std::string, QPointer<QLabel>> m_connectedLabels;
    std::vector<PortRow> m_portsShown;
    std::vector<core::Port> m_ports;

    // the preview
    QTimer m_timer;
    Background m_background{this};
    bool m_running = false;
    bool m_again = false;
    std::shared_ptr<std::atomic<bool>> m_cancel;
    Preview m_shown;
    bool m_hasPreview = false;
    std::vector<core::Issue> m_issues;
    std::vector<workflow::GeneratedFile> m_files;

    bool m_loading = false;
    bool m_writing = false;
    bool m_reloadQueued = false;
    UrlOpener m_opener;
};

// The open wizards of a host: one per step and one stand-alone, shown again when it is open
// (Host::openWizard).
class WizardWindows {
public:
    explicit WizardWindows(tools::Host& host, const workflow::Generators* generators = nullptr)
        : m_host(host), m_generators(generators) {}
    ~WizardWindows();
    WizardWindows(const WizardWindows&) = delete;
    WizardWindows& operator=(const WizardWindows&) = delete;

    // Opens the wizard of `nodeId` ("" stand-alone), or shows and raises the open one.
    WizardWindow* open(const std::string& nodeId = {});
    // The open wizard of `nodeId` (null when none is open).
    WizardWindow* find(const std::string& nodeId) const;

private:
    tools::Host& m_host;
    const workflow::Generators* m_generators;
    std::map<std::string, QPointer<WizardWindow>> m_windows;
};

}  // namespace mdbridge::app::wizard
