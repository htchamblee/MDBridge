#pragma once
// The Project Planner (milestone 7 W3-B): MDATK v0.0.4.1's PlannerWindow (gui/planner.py:565-1056)
// as a widget for RNAdo's central area (MDATK 0.0.11 / 0.1.2: PlannerPanel behind gui/host.py):
//
//   toolbar      Add step (by category), Templates, Delete, Arrange, Zoom out / in, Fit, Save project,
//                Write all files, Run…, Open directory
//   naming bar   Project, Time stamp (and the stamp), New stamp, Step directories, Directory and Change…
//   canvas       the plan (PlannerCanvas) | details pane: title, description, Title, Step, the note's
//                text, Edit in wizard…, Write step, Run step…, Use for analysis (the analysis step) or
//                Analyse… (a step that makes a trajectory, milestone 9 wave R), the step's files,
//                its issues
//   status line  "<n> steps · <n> connections · <n> errors · <n> warnings · directory <plan directory>", or
//                the last action's message
//
// It knows its window only through tools::Host: the project is host.document(), and every plan edit
// is one undoable edit of the document's [workflow] (typing in a field is one step per burst), so
// undo / redo and the modified marker cover the plan (DIFFERENCES PL-01). Save project is
// host.saveProject(); Write all files / Run… resolve and write the plan with the workflow engine
// (workflow::Plan, the options of plan_support.hpp), logged as "workflow write" in the project's
// step log; Run… then starts the scripts that workflow::selectRun leaves (WG-02, WG-13) through
// host.runScripts. A plan whose steps may look compounds up on PubChem is written on the host's job
// thread, its Cancel stopping the generators (LUA-18, LUA-11). Messages go to host.appendLog /
// error / info, questions to host.prompter() (kind "errors": "yes" writes the other steps, "no").
//
// The controls are named "planner.<MDATK attribute>" (planner.project_entry, planner.d_name ...)
// for the tests, each with an accessible name and MDATK's tooltip.

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <QString>
#include <QTimer>
#include <QWidget>

#include "gui/workflow/planner/plan_support.hpp"
#include "gui/workflow/planner/planner_geometry.hpp"
#include "mdbridge/core/project.hpp"
#include "mdbridge/core/project_document.hpp"
#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/plan.hpp"

class QCheckBox;
class QLabel;
class QLineEdit;
class QMenu;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QSplitter;
class QTextEdit;
class QToolButton;
class QVBoxLayout;

namespace mdbridge::app::tools {
class Host;
}

namespace mdbridge::app::workflow_gui {

class PlannerCanvas;

class PlannerWidget : public QWidget {
    Q_OBJECT

public:
    // `generators`: the step types' generators (nullptr: the host's, host.stepTypes(): the open
    // project's registry, W3-D). The host must outlive the widget.
    explicit PlannerWidget(tools::Host& host, QWidget* parent = nullptr, const workflow::Generators* generators = nullptr);
    ~PlannerWidget() override;
    PlannerWidget(const PlannerWidget&) = delete;
    PlannerWidget& operator=(const PlannerWidget&) = delete;

    tools::Host& host() const { return m_host; }
    PlannerCanvas* canvas() const { return m_canvas; }
    QScrollArea* scrollArea() const { return m_scroll; }
    // The control "planner.<key>" (nullptr when there is none).
    QWidget* control(const QString& key) const;

    // ---- the plan ----
    // The document's workflow (paths as written).
    const core::WorkflowParams& workflow() const;
    const core::PlanNode* node(std::string_view id) const;
    // The plan as last resolved (nullptr when the project's paths cannot be resolved).
    const workflow::Plan* plan() const { return m_plan.get(); }
    // The plan directory (core::workflowDir of the resolved project).
    const std::string& planFolder() const { return m_planFolder; }
    // The status line and whether it shows an error.
    QString statusText() const;
    bool statusIsError() const { return m_statusError; }
    // The stamp the naming bar shows ("20261125-1200 (set on first write)", "" without a stamp).
    QString stampText() const;
    // Resolves and redraws now when a refresh is pending (typing waits 250 ms, as MDATK's).
    void settle();
    // A write on the host's job thread is going.
    bool writing() const { return m_writing; }

    // ---- the step types ----
    // The open project's step types and generators: everything the planner resolves, adds and lists
    // comes from here (the one seam for W3-D's per-project registry: host.stepTypes() at integration;
    // until then the constructor's registry, by default the bundled generators).
    const workflow::Generators& stepTypes() const;
    // The host's step types changed (another project's user steps, W3-D): the plan is resolved again.
    void stepTypesChanged();
    const core::StepType* findType(std::string_view tool) const;
    std::vector<std::pair<std::string, std::vector<const core::StepType*>>> typesByCategory() const;
    // workflow::stepTitle with these step types.
    std::string title(const core::PlanNode& node) const;

    // ---- what the canvas shows ----
    std::pair<std::vector<core::Port>, std::vector<core::Port>> ports(const core::PlanNode& node) const;
    BoxContent boxContent(const core::PlanNode& node) const;
    // "<source title>: <output>  →  <target title>: <input>"
    QString edgeText(const core::PlanEdge& edge) const;
    // The boxes in plan order, then the others (keyboard selection).
    std::vector<std::string> boxOrder() const;
    // A connection the box `nodeId` could make (the Connect submenus), with its menu text.
    struct Candidate {
        core::PlanEdge edge;
        QString text;
    };
    std::vector<Candidate> connectionCandidates(const std::string& nodeId) const;

    // ---- editing (each one undoable edit of the document) ----
    // add_step: the box at (x, y), else at the first free place on the left; Amber steps get the
    // project's Conda environment. Selects it; returns its id ("" when the step type is unknown).
    std::string addStep(const std::string& tool, std::optional<double> x = std::nullopt,
                        std::optional<double> y = std::nullopt);
    // add_template: the template's chain at the first free place, zoomed out when it does not fit.
    void addTemplate(const std::string& name);
    // delete_selected: the selected box (with its connections) or connection.
    void deleteSelected();
    void deleteEdge(const core::PlanEdge& edge);
    // duplicate: a copy 30 units down and right with the next step number.
    void duplicate(const std::string& nodeId);
    // arrange: columns by dependency depth, plan order within a column, each column spaced by its
    // boxes' heights (PL-03).
    void arrange();
    // A dragged box dropped at (x, y) (to the end of the plan's steps, drawn on top, as MDATK).
    void moveNode(const std::string& nodeId, double x, double y, bool toFront);
    // A box moved by the keyboard; a burst is one undo step until endKeyboardMove().
    void keyboardMove(const std::string& nodeId, double x, double y);
    void endKeyboardMove();
    // connect: the status line says why a connection is refused ("Cannot connect: ...").
    void connectPorts(const std::string& source, const std::string& output, const std::string& target,
                      const std::string& input);
    // new_stamp (WG-15: never the current stamp).
    void newStamp();
    // choose_folder: the plan directory from a directory dialog (forms::runFileDialog).
    void chooseFolder();

    // ---- view ----
    void zoomBy(double factor);
    // fit: the whole plan in view (zoom at most 1, at least 0.4); `onlyShrink`: only zoom out.
    void fit(bool onlyShrink = false);

    // ---- actions ----
    // write: the files of `ids` (all steps by default) after asking about steps with errors;
    // `run`: then the scripts through the host.
    void write(const workflow::Selection& ids = std::nullopt, bool run = false);
    // open_folder: the plan directory in the file manager (plan_support's seam).
    void openFolder();
    // use_for_analysis: the analysis step's topology and trajectories to the host.
    void useForAnalysis(const std::string& nodeId);
    // *Analyse…* (milestone 9 wave R, DIFFERENCES MW-03): the trajectory of output `port` of step `nodeId`
    // and its topology to the host (host.useForAnalysis: RNAdo opens the analysis window with them);
    // `port` "" asks which when the step makes several trajectories. False when nothing was given.
    bool analyse(const std::string& nodeId, const std::string& port = {});
    // The step's analysis sources (plan_support.hpp) in the plan as it is now.
    std::vector<AnalysisSource> analysisSourcesOf(const std::string& nodeId);
    // open_wizard: host.openWizard for a box that has one (not a note or an unknown step type).
    void openWizard(const std::string& nodeId);
    // _save: host.saveProject().
    void saveProject();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    // After each refresh (the plan resolved again, the status line and the details updated).
    void refreshed();
    // The status line changed (RNAdo may show it in its status bar, as MDATK 0.0.11 does).
    void statusChanged(const QString& text, bool error);

private:
    struct WriteResult;

    void buildToolbar(QVBoxLayout* outer);
    void buildNamingBar(QVBoxLayout* outer);
    QWidget* buildDetails();
    QPushButton* makeButton(const QString& key, const QString& text, const QString& tooltip);
    void fillAddMenu(QMenu* add);

    void onDocumentChange(const core::DocumentChange& change);
    void scheduleRefresh(int delayMs);
    void refresh();
    void updateStatus();
    void setStatus(const QString& text, bool error = false);
    void refreshNaming();
    void showDetails();
    void onNamingEdited(QWidget* which);
    void onDetailEdited(QWidget* which);
    // One edit of the plan (`change` edits the workflow); false when nothing changed or it threw
    // (`error` gets what() then).
    bool editWorkflow(const QString& label, const std::function<void(core::WorkflowParams&)>& change,
                      std::string* error = nullptr);
    // A typed value: setMerged under `key` (one undo step per burst), the refresh after 250 ms.
    void typedEdit(const std::string& key, const std::string& path, const core::Value& value, const QString& label);
    int nodeIndex(std::string_view id) const;
    std::pair<double, double> freeSpot() const;
    void finishWrite(const WriteResult& result, bool run);
    bool askAboutErrors(const workflow::Plan& plan, const workflow::Selection& ids);

    tools::Host& m_host;
    const workflow::Generators* m_generators = nullptr;
    core::ProjectDocument::ListenerId m_listener = 0;

    std::unique_ptr<workflow::Plan> m_plan;
    std::string m_planFolder;
    // per node id: what the box shows (rebuilt on every refresh)
    mutable std::vector<std::pair<std::string, BoxContent>> m_contents;

    QTimer m_refreshTimer;
    bool m_typing = false;      // inside typedEdit: the listener waits 250 ms
    bool m_keepStatus = false;  // a moved box keeps the status line's message (MDATK's changed(resolve=False))
    bool m_loading = false;     // the fields are being filled from the document
    bool m_writing = false;
    bool m_statusError = false;
    std::string m_detailsNode;  // whose fields the details pane shows

    PlannerCanvas* m_canvas = nullptr;
    QScrollArea* m_scroll = nullptr;
    QSplitter* m_splitter = nullptr;
    QLabel* m_status = nullptr;
    // naming bar
    QLineEdit* m_project = nullptr;
    QCheckBox* m_useStamp = nullptr;
    QLabel* m_stamp = nullptr;
    QCheckBox* m_stepFolders = nullptr;
    QCheckBox* m_clusterMode = nullptr;
    QLabel* m_folder = nullptr;
    // details
    QLabel* m_dTitle = nullptr;
    QLabel* m_dDesc = nullptr;
    QLineEdit* m_dName = nullptr;
    QSpinBox* m_dStep = nullptr;
    QPlainTextEdit* m_dNote = nullptr;
    QPushButton* m_dWizard = nullptr;
    QPushButton* m_dWrite = nullptr;
    QPushButton* m_dRun = nullptr;
    QPushButton* m_dUse = nullptr;
    QTextEdit* m_dFiles = nullptr;   // the step's inputs and outputs
    QTextEdit* m_dIssues = nullptr;  // its checks
};

}  // namespace mdbridge::app::workflow_gui
