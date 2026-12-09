#include "gui/workflow/planner/planner_widget.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <exception>
#include <map>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <utility>

#include <QAbstractTextDocumentLayout>
#include <QCheckBox>
#include <QEvent>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QTextDocument>
#include <QTextEdit>
#include <QToolButton>
#include <QVBoxLayout>

#include "gui/dialogs/prompts.hpp"
#include "gui/display_path.hpp"
#include "gui/forms/field_widgets.hpp"
#include "gui/forms/flow_layout.hpp"
#include "gui/jobs/job_runner.hpp"
#include "gui/tools/host.hpp"
#include "gui/workflow/planner/plan_support.hpp"
#include "gui/workflow/planner/planner_canvas.hpp"
#include "mdbridge/core/errors.hpp"
#include "mdbridge/core/clock.hpp"
#include "mdbridge/core/step_log.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/text.hpp"
#include "mdbridge/workflow/runner.hpp"

namespace mdbridge::app::workflow_gui {

namespace wf = mdbridge::workflow;

namespace {

constexpr int kTypingDelayMs = 250;  // MDATK's schedule_resolve
constexpr int kDetailsWidth = 360;   // MDATK: the details pane's set_size_request(360, -1)

QString qs(const std::string& text) { return QString::fromStdString(text); }
std::string ss(const QString& text) { return text.toStdString(); }

// A label that never asks for more width than it gets: its text elided (the full text in text()
// and the tooltip), as GTK's ellipsized labels (the naming bar's directory: the start elided).
class ElidedLabel : public QLabel {
public:
    ElidedLabel(Qt::TextElideMode mode, QWidget* parent) : QLabel(parent), m_mode(mode) {
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        setTextFormat(Qt::PlainText);
    }
    QSize minimumSizeHint() const override { return {fontMetrics().averageCharWidth() * 8, QLabel::minimumSizeHint().height()}; }
    QSize sizeHint() const override {
        const QSize full = QLabel::sizeHint();
        return {std::min(full.width(), m_preferredWidth > 0 ? m_preferredWidth : full.width()), full.height()};
    }
    void setPreferredWidth(int width) { m_preferredWidth = width; }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        const QRect r = contentsRect();
        painter.setPen(palette().color(foregroundRole()));
        painter.drawText(r, alignment().toInt() | Qt::TextSingleLine,
                         fontMetrics().elidedText(text(), m_mode, r.width()));
    }

private:
    Qt::TextElideMode m_mode;
    int m_preferredWidth = 0;
};

// Read-only text that wraps anywhere (long paths) and is as tall as its text (MDATK's selectable
// labels with Pango.WrapMode.CHAR).
class WrappedText : public QTextEdit {
public:
    explicit WrappedText(QWidget* parent) : QTextEdit(parent) {
        setReadOnly(true);
        setFrameShape(QFrame::NoFrame);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        viewport()->setAutoFillBackground(false);
        setAutoFillBackground(false);
        setTabChangesFocus(true);
        document()->setDocumentMargin(0);
        connect(document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, this,
                [this](const QSizeF&) { fitHeight(); });
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QTextEdit::resizeEvent(event);
        fitHeight();
    }

private:
    void fitHeight() {
        document()->setTextWidth(viewport()->width());
        const int h = toPlainText().isEmpty() ? 0 : static_cast<int>(std::ceil(document()->size().height())) + 2;
        if (h != height()) {
            setFixedHeight(h);
        }
    }
};

QWidget* labelled(const QString& text, QWidget* field, QWidget* parent) {
    auto* box = new QWidget(parent);
    auto* row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    auto* label = new QLabel(text, box);
    label->setBuddy(field);
    row->addWidget(label);
    field->setParent(box);
    row->addWidget(field, 1);
    return box;
}

std::string joinPaths(const std::vector<std::string>& paths) {
    std::string out;
    for (std::size_t k = 0; k < paths.size() && k < 2; ++k) {
        out += (k ? ", " : "") + paths[k];
    }
    return out + (paths.size() > 2 ? " …" : "");
}

}  // namespace

// What a write gave (on the job thread for a plan that looks compounds up).
struct PlannerWidget::WriteResult {
    bool ok = false;
    QString error;
    wf::WriteReport report;
    bool run = false;
    wf::RunSelection selection;
};

namespace {

// write() of MDATK's planner without the questions: the files of `ids`, logged as "workflow
// write"; with `run`, the selection workflow::selectRun leaves (WG-02, WG-13) of the steps written.
// core::Cancelled propagates (a cancelled job); other errors are the result's.
void writeFiles(wf::Plan& plan, const wf::Selection& ids, bool run, const std::filesystem::path& project,
                const std::atomic<bool>* cancel, bool& ok, QString& error, wf::WriteReport& report,
                wf::RunSelection& selection) {
    try {
        core::logged(project, "workflow write", "Generated the plan's files", {}, [&](core::LogEntry& entry) {
            report = plan.write(ids);
            entry.folder = report.root;
            entry.files = report.written;
            entry.summary = std::to_string(report.written.size()) + " file(s) written, " +
                            std::to_string(report.skipped.size()) + " step(s) skipped";
            if (cancel != nullptr && cancel->load()) {
                throw core::Cancelled("the plan's files were not all written (cancelled)");
            }
        });
        if (run) {
            std::vector<std::string> written;  // ids (or the plan's order) without the skipped steps
            for (const std::string& id : ids ? *ids : plan.order()) {
                const bool skipped = std::any_of(report.skipped.begin(), report.skipped.end(),
                                                 [&](const auto& entry) { return entry.first == id; });
                if (!skipped) {
                    written.push_back(id);
                }
            }
            selection = wf::selectRun(plan, written, true);
        }
        ok = true;
    } catch (const core::Cancelled&) {
        throw;
    } catch (const std::exception& e) {
        ok = false;
        error = QString::fromStdString(e.what());
    }
}

}  // namespace

// ---- construction -----------------------------------------------------------------------------

PlannerWidget::PlannerWidget(tools::Host& host, QWidget* parent, const wf::Generators* generators)
    : QWidget(parent), m_host(host), m_generators(generators) {
    setObjectName(QStringLiteral("planner"));
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    buildToolbar(outer);
    buildNamingBar(outer);
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setObjectName(QStringLiteral("planner.paned"));
    m_splitter->setChildrenCollapsible(false);
    m_scroll = new QScrollArea(m_splitter);
    m_scroll->setObjectName(QStringLiteral("planner.scroller"));
    m_scroll->setWidgetResizable(false);
    m_scroll->setFocusPolicy(Qt::NoFocus);
    m_canvas = new PlannerCanvas(*this);
    m_scroll->setWidget(m_canvas);
    m_scroll->viewport()->installEventFilter(this);  // the canvas fills the visible area
    m_splitter->addWidget(m_scroll);
    m_splitter->addWidget(buildDetails());
    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 0);
    m_splitter->setSizes({1020, kDetailsWidth + 20});
    outer->addWidget(m_splitter, 1);
    auto* status = new ElidedLabel(Qt::ElideMiddle, this);
    m_status = status;
    m_status->setObjectName(QStringLiteral("planner.status"));
    m_status->setAccessibleName(QStringLiteral("Planner status"));
    m_status->setContentsMargins(10, 4, 10, 6);
    outer->addWidget(m_status);

    m_refreshTimer.setSingleShot(true);
    connect(&m_refreshTimer, &QTimer::timeout, this, [this] { refresh(); });
    connect(m_canvas, &PlannerCanvas::selectionChanged, this, [this] { showDetails(); });
    m_listener = m_host.document().addListener([this](const core::DocumentChange& change) { onDocumentChange(change); });
    refresh();
}

PlannerWidget::~PlannerWidget() { m_host.document().removeListener(m_listener); }

bool PlannerWidget::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_scroll->viewport() && event->type() == QEvent::Resize) {
        m_canvas->updateSize();
    }
    return QWidget::eventFilter(watched, event);
}

QPushButton* PlannerWidget::makeButton(const QString& key, const QString& text, const QString& tooltip) {
    auto* b = new QPushButton(text, this);
    b->setObjectName(QStringLiteral("planner.") + key);
    b->setToolTip(tooltip);
    b->setAccessibleName(QString(text).remove(QStringLiteral("…")));
    b->setAutoDefault(false);
    return b;
}

QWidget* PlannerWidget::control(const QString& key) const {
    const QList<QWidget*> found = findChildren<QWidget*>(QStringLiteral("planner.") + key);
    return found.size() == 1 ? found.front() : nullptr;
}

// ---- the step types (one seam: W3-D's per-project registry, host.stepTypes() at integration) ----

// the generators given to the constructor, else the host's: the open project's registry (W3-D)
const wf::Generators& PlannerWidget::stepTypes() const {
    return m_generators != nullptr ? *m_generators : m_host.stepTypes();
}

void PlannerWidget::stepTypesChanged() { refresh(); }

const core::StepType* PlannerWidget::findType(std::string_view tool) const {
    return stepTypes().findType(tool);
}

std::vector<std::pair<std::string, std::vector<const core::StepType*>>> PlannerWidget::typesByCategory() const {
    return stepTypes().types().byCategory();
}

std::string PlannerWidget::title(const core::PlanNode& node) const {
    return wf::stepTitle(node, &stepTypes());
}

void PlannerWidget::fillAddMenu(QMenu* add) {
    add->clear();
    for (QMenu* old : add->findChildren<QMenu*>(Qt::FindDirectChildrenOnly)) {  // the category menus
        delete old;
    }
    for (const auto& [category, types] : typesByCategory()) {
        QMenu* sub = add->addMenu(qs(category));
        sub->setToolTipsVisible(true);
        for (const core::StepType* t : types) {
            const std::string tool = t->name;
            QAction* action = sub->addAction(qs(t->label));
            action->setObjectName(QStringLiteral("planner.add_step.") + qs(tool));
            action->setToolTip(qs(t->description));
            connect(action, &QAction::triggered, this, [this, tool] { addStep(tool); });
        }
    }
}

void PlannerWidget::buildToolbar(QVBoxLayout* outer) {
    auto* bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("planner.toolbar"));
    auto* flow = new forms::FlowLayout(bar, 6, 4);
    flow->setContentsMargins(6, 6, 6, 6);

    auto menuButton = [bar, flow](const QString& key, const QString& text, const QString& tooltip) {
        auto* b = new QToolButton(bar);
        b->setObjectName(QStringLiteral("planner.") + key);
        b->setText(text);
        b->setToolTip(tooltip);
        b->setAccessibleName(text);
        b->setPopupMode(QToolButton::InstantPopup);
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        b->setFocusPolicy(Qt::StrongFocus);
        auto* menu = new QMenu(b);
        menu->setToolTipsVisible(true);
        b->setMenu(menu);
        flow->addWidget(b);
        return menu;
    };
    QMenu* add = menuButton(QStringLiteral("add_step"), QStringLiteral("Add step"),
                            QStringLiteral("Add a box for one program (placed at the top left; drag it anywhere)"));
    fillAddMenu(add);
    // the step types are the open project's (W3-D: its user steps too): the menu follows them
    connect(add, &QMenu::aboutToShow, this, [this, add] { fillAddMenu(add); });
    QMenu* templates = menuButton(QStringLiteral("templates"), QStringLiteral("Templates"),
                                  QStringLiteral("Add a pre-connected chain of steps"));
    for (const wf::PlanTemplate& t : wf::planTemplates()) {
        const std::string name = t.name;
        QAction* action = templates->addAction(qs(t.label));
        action->setObjectName(QStringLiteral("planner.template.") + qs(name));
        connect(action, &QAction::triggered, this, [this, name] { addTemplate(name); });
    }
    const auto button = [this, flow](const QString& key, const QString& text, const QString& tooltip, auto slot) {
        QPushButton* b = makeButton(key, text, tooltip);
        flow->addWidget(b);
        connect(b, &QPushButton::clicked, this, slot);
        return b;
    };
    button(QStringLiteral("delete"), QStringLiteral("Delete"),
           QStringLiteral("Delete the selected box or connection (Del)"), [this] { deleteSelected(); });
    button(QStringLiteral("arrange"), QStringLiteral("Arrange"),
           QStringLiteral("Lay the boxes out left to right in plan order"), [this] { arrange(); });
    button(QStringLiteral("zoom_out"), QStringLiteral("Zoom out"), QStringLiteral("Zoom out (Ctrl+wheel)"),
           [this] { zoomBy(0.85); });
    button(QStringLiteral("zoom_in"), QStringLiteral("Zoom in"), QStringLiteral("Zoom in (Ctrl+wheel)"),
           [this] { zoomBy(1 / 0.85); });
    button(QStringLiteral("fit"), QStringLiteral("Fit"), QStringLiteral("Zoom so that the whole plan is visible"),
           [this] { fit(); });
    button(QStringLiteral("save"), QStringLiteral("Save project"),
           QStringLiteral("Save the plan with the other settings (Ctrl+S in the main window)"), [this] { saveProject(); });
    QPushButton* writeAll = button(QStringLiteral("write"), QStringLiteral("Write all files"),
                                   QStringLiteral("Write every step's files, a master script and a plan summary"),
                                   [this] { write(); });
    QFont bold = writeAll->font();  // MDATK's suggested-action button
    bold.setBold(true);
    writeAll->setFont(bold);
    button(QStringLiteral("run"), QStringLiteral("Run…"),
           QStringLiteral("Write every step's files, then run the main scripts in plan order on this computer (scripts "
                          "marked 'run separately', e.g. production runs, are not started); each run is logged in the "
                          "project file"),
           [this] { write(std::nullopt, true); });
    button(QStringLiteral("open_folder"), QStringLiteral("Open directory"), QStringLiteral("Open the plan directory"),
           [this] { openFolder(); });
    outer->addWidget(bar);
}

void PlannerWidget::buildNamingBar(QVBoxLayout* outer) {
    auto* bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("planner.naming"));
    auto* flow = new forms::FlowLayout(bar, 10, 4);
    flow->setContentsMargins(6, 0, 6, 6);

    m_project = new QLineEdit(bar);
    m_project->setObjectName(QStringLiteral("planner.project_entry"));
    m_project->setPlaceholderText(QStringLiteral("project"));
    m_project->setToolTip(QStringLiteral("The <project> part of every file name"));
    m_project->setAccessibleName(QStringLiteral("Project"));
    m_project->setFixedWidth(m_project->fontMetrics().averageCharWidth() * 16 + 12);
    flow->addWidget(labelled(QStringLiteral("Project"), m_project, bar));
    connect(m_project, &QLineEdit::textEdited, this, [this] { onNamingEdited(m_project); });

    auto* stampGroup = new QWidget(bar);
    auto* stampRow = new QHBoxLayout(stampGroup);
    stampRow->setContentsMargins(0, 0, 0, 0);
    stampRow->setSpacing(6);
    m_useStamp = new QCheckBox(QStringLiteral("Time stamp"), stampGroup);
    m_useStamp->setObjectName(QStringLiteral("planner.stamp_check"));
    m_useStamp->setToolTip(
        QStringLiteral("Append one time stamp per plan to every file name (<project>_<step>_<tool>_<time>.<ext>)"));
    stampRow->addWidget(m_useStamp);
    m_stamp = new QLabel(stampGroup);
    m_stamp->setObjectName(QStringLiteral("planner.stamp_label"));
    m_stamp->setTextInteractionFlags(Qt::TextSelectableByMouse);
    stampRow->addWidget(m_stamp);
    QPushButton* stampButton = makeButton(QStringLiteral("new_stamp"), QStringLiteral("New stamp"),
                                          QStringLiteral("Start a new time stamp (files written before keep their names)"));
    stampButton->setParent(stampGroup);
    stampRow->addWidget(stampButton);
    flow->addWidget(stampGroup);
    connect(m_useStamp, &QCheckBox::toggled, this, [this] { onNamingEdited(m_useStamp); });
    connect(stampButton, &QPushButton::clicked, this, [this] { newStamp(); });

    m_stepFolders = new QCheckBox(QStringLiteral("Step directories"), bar);
    m_stepFolders->setObjectName(QStringLiteral("planner.folders_check"));
    m_stepFolders->setToolTip(QStringLiteral("Write each step into its own directory, e.g. 03_amber-build/"));
    flow->addWidget(m_stepFolders);
    connect(m_stepFolders, &QCheckBox::toggled, this, [this] { onNamingEdited(m_stepFolders); });
    // cluster mode (milestone 8 W1-D, D12, WG-31): no script calls MDBridge
    m_clusterMode = new QCheckBox(QStringLiteral("Cluster mode"), bar);
    m_clusterMode->setObjectName(QStringLiteral("planner.cluster_check"));
    m_clusterMode->setToolTip(QStringLiteral(
        "The scripts run on a cluster without MDBridge: its part runs when the plan is written, or the step stops "
        "after a cluster stage for Continue... on this machine (the summary says what runs where)"));
    flow->addWidget(m_clusterMode);
    connect(m_clusterMode, &QCheckBox::toggled, this, [this] { onNamingEdited(m_clusterMode); });

    auto* folderGroup = new QWidget(bar);
    auto* folderRow = new QHBoxLayout(folderGroup);
    folderRow->setContentsMargins(0, 0, 0, 0);
    folderRow->setSpacing(6);
    folderRow->addWidget(new QLabel(QStringLiteral("Directory"), folderGroup));
    auto* folder = new ElidedLabel(Qt::ElideLeft, folderGroup);
    folder->setPreferredWidth(folder->fontMetrics().averageCharWidth() * 60);
    m_folder = folder;
    m_folder->setObjectName(QStringLiteral("planner.folder_label"));
    m_folder->setAccessibleName(QStringLiteral("Plan directory"));
    folderRow->addWidget(m_folder, 1);
    QPushButton* change = makeButton(QStringLiteral("change_folder"), QStringLiteral("Change…"),
                                     QStringLiteral("Directory that receives the plan"));
    change->setAccessibleName(QStringLiteral("Change the plan directory"));
    change->setParent(folderGroup);
    folderRow->addWidget(change);
    folderGroup->setMinimumWidth(folder->minimumSizeHint().width() + change->sizeHint().width() + 60);
    folderGroup->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    flow->addWidget(folderGroup);
    connect(change, &QPushButton::clicked, this, [this] { chooseFolder(); });
    outer->addWidget(bar);
}

QWidget* PlannerWidget::buildDetails() {
    auto* scroll = new QScrollArea(m_splitter);
    scroll->setObjectName(QStringLiteral("planner.details"));
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->setMinimumWidth(kDetailsWidth);
    auto* body = new QWidget(scroll);
    body->setObjectName(QStringLiteral("planner.details.body"));
    auto* box = new QVBoxLayout(body);
    box->setContentsMargins(8, 8, 8, 8);
    box->setSpacing(6);

    m_dTitle = new QLabel(body);
    m_dTitle->setObjectName(QStringLiteral("planner.d_title"));
    m_dTitle->setTextFormat(Qt::RichText);
    m_dTitle->setWordWrap(true);
    box->addWidget(m_dTitle);
    m_dDesc = new QLabel(body);
    m_dDesc->setObjectName(QStringLiteral("planner.d_desc"));
    m_dDesc->setTextFormat(Qt::PlainText);
    m_dDesc->setWordWrap(true);
    m_dDesc->setForegroundRole(QPalette::PlaceholderText);
    box->addWidget(m_dDesc);

    auto* form = new QFormLayout();
    form->setContentsMargins(0, 0, 0, 0);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_dName = new QLineEdit(body);
    m_dName->setObjectName(QStringLiteral("planner.d_name"));
    m_dName->setPlaceholderText(QStringLiteral("(tool name)"));
    m_dName->setToolTip(QStringLiteral("Title shown on the box"));
    m_dName->setAccessibleName(QStringLiteral("Title"));
    form->addRow(QStringLiteral("Title"), m_dName);
    m_dStep = new QSpinBox(body);
    m_dStep->setObjectName(QStringLiteral("planner.d_step"));
    m_dStep->setRange(1, 99);
    m_dStep->setToolTip(QStringLiteral("Step number: the <step> part of file names and the directory"));
    m_dStep->setAccessibleName(QStringLiteral("Step"));
    if (auto* text = m_dStep->findChild<QLineEdit*>()) {  // the spin box's text part too (WN-13)
        text->setAccessibleName(QStringLiteral("Step"));
    }
    forms::guardWheel(m_dStep);
    form->addRow(QStringLiteral("Step"), m_dStep);
    box->addLayout(form);
    connect(m_dName, &QLineEdit::textEdited, this, [this] { onDetailEdited(m_dName); });
    connect(m_dStep, &QSpinBox::valueChanged, this, [this] { onDetailEdited(m_dStep); });

    m_dNote = new QPlainTextEdit(body);
    m_dNote->setObjectName(QStringLiteral("planner.d_note"));
    m_dNote->setAccessibleName(QStringLiteral("Note text"));
    m_dNote->setMinimumHeight(120);
    m_dNote->setTabChangesFocus(true);
    m_dNote->setVisible(false);
    box->addWidget(m_dNote);
    connect(m_dNote, &QPlainTextEdit::textChanged, this, [this] { onDetailEdited(m_dNote); });

    auto* buttons = new QWidget(body);
    buttons->setObjectName(QStringLiteral("planner.details.buttons"));
    auto* flow = new forms::FlowLayout(buttons, 4, 4);
    flow->setContentsMargins(0, 0, 0, 0);
    const auto button = [this, flow, buttons](const QString& key, const QString& text, const QString& tooltip, auto slot) {
        QPushButton* b = makeButton(key, text, tooltip);
        b->setParent(buttons);
        flow->addWidget(b);
        connect(b, &QPushButton::clicked, this, slot);
        return b;
    };
    m_dWizard = button(QStringLiteral("d_wizard"), QStringLiteral("Edit in wizard…"),
                       QStringLiteral("Open the step's options"), [this] { openWizard(m_detailsNode); });
    m_dWrite = button(QStringLiteral("d_write"), QStringLiteral("Write step"), QStringLiteral("Write only this step's files"),
                      [this] { write(std::vector<std::string>{m_detailsNode}); });
    m_dRun = button(QStringLiteral("d_run"), QStringLiteral("Run step…"),
                    QStringLiteral("Write this step's files, then run its main script on this computer"),
                    [this] { write(std::vector<std::string>{m_detailsNode}, true); });
    m_dUse = button(QStringLiteral("d_use"), QStringLiteral("Use for analysis"),
                    QStringLiteral("Copy the topology / trajectory paths into Input & cleaning"), [this] {
                        const core::PlanNode* shown = node(m_detailsNode);
                        if (shown != nullptr && shown->tool != "mdatk") analyse(m_detailsNode);  // wave R: Analyse…
                        else useForAnalysis(m_detailsNode);
                    });
    box->addWidget(buttons);

    m_dFiles = new WrappedText(body);
    m_dFiles->setObjectName(QStringLiteral("planner.d_files"));
    m_dFiles->setAccessibleName(QStringLiteral("Files of the step"));
    box->addWidget(m_dFiles);
    m_dIssues = new WrappedText(body);
    m_dIssues->setObjectName(QStringLiteral("planner.d_issues"));
    m_dIssues->setAccessibleName(QStringLiteral("Checks of the step"));
    box->addWidget(m_dIssues);
    box->addStretch(1);
    scroll->setWidget(body);
    return scroll;
}

// ---- the document -----------------------------------------------------------------------------

const core::WorkflowParams& PlannerWidget::workflow() const { return m_host.document().project().workflow; }

const core::PlanNode* PlannerWidget::node(std::string_view id) const {
    for (const core::PlanNode& n : workflow().nodes) {
        if (n.id == id) {
            return &n;
        }
    }
    return nullptr;
}

int PlannerWidget::nodeIndex(std::string_view id) const {
    const std::vector<core::PlanNode>& nodes = workflow().nodes;
    for (std::size_t k = 0; k < nodes.size(); ++k) {
        if (nodes[k].id == id) {
            return static_cast<int>(k);
        }
    }
    return -1;
}

void PlannerWidget::onDocumentChange(const core::DocumentChange& change) {
    if (change.kind == core::DocumentChange::Kind::Replaced) {
        m_detailsNode.clear();  // reload: a project opened (MDATK's reload clears the selection)
        m_canvas->clearSelection();
    }
    if (m_typing) {
        scheduleRefresh(kTypingDelayMs);
    } else {
        refresh();
    }
}

void PlannerWidget::scheduleRefresh(int delayMs) { m_refreshTimer.start(delayMs); }

void PlannerWidget::settle() {
    if (m_refreshTimer.isActive()) {
        refresh();
    }
}

void PlannerWidget::refresh() {
    m_refreshTimer.stop();
    m_contents.clear();
    QString problem;
    try {
        const core::Project project =
            withUserStepPaths(m_host.document().resolvedProject(), m_host.projectPath(), stepTypes());
        m_planFolder = core::workflowDir(project);
        wf::PlanOptions options = planOptions(project, stepTypes());
        options.limits.seconds = kInteractiveSeconds;  // PL-11: on the interface thread
        m_plan = std::make_unique<wf::Plan>(project.workflow, options);
    } catch (const std::exception& e) {
        m_plan.reset();
        problem = QStringLiteral("The plan cannot be resolved: ") + QString::fromStdString(e.what());
    }
    m_canvas->dropMissingSelection();
    if (!problem.isEmpty()) {
        setStatus(problem, true);
    } else if (!m_keepStatus) {
        updateStatus();
    }
    refreshNaming();
    m_canvas->updateSize();
    m_canvas->update();
    showDetails();
    emit refreshed();
}

void PlannerWidget::updateStatus() {
    int errors = 0, warnings = 0;
    if (m_plan) {
        for (const auto& [id, issue] : m_plan->allIssues()) {
            errors += issue.level == "error" ? 1 : 0;
            warnings += issue.level == "warning" ? 1 : 0;
        }
    }
    int steps = 0;
    for (const core::PlanNode& n : workflow().nodes) {
        const core::StepType* type = findType(n.tool);
        steps += type != nullptr && type->generates ? 1 : 0;
    }
    setStatus(QStringLiteral("%1 steps · %2 connections · %3 errors · %4 warnings · directory %5")
                  .arg(steps)
                  .arg(static_cast<qulonglong>(workflow().edges.size()))
                  .arg(errors)
                  .arg(warnings)
                  .arg(gui::displayPath(qs(m_planFolder))));
}

void PlannerWidget::setStatus(const QString& text, bool error) {
    m_statusError = error;
    m_status->setText(text);
    m_status->setToolTip(text);
    QPalette p = m_status->palette();
    p.setColor(QPalette::WindowText, error ? levelTextColour("error") : palette().color(QPalette::WindowText));
    m_status->setPalette(p);
    m_status->update();
    emit statusChanged(text, error);
}

QString PlannerWidget::statusText() const { return m_status->text(); }

QString PlannerWidget::stampText() const {
    const core::WorkflowParams& wf = workflow();
    if (!wf.use_stamp) {
        return {};
    }
    return qs(m_plan ? m_plan->stamp() : wf.stamp) + (wf.stamp.empty() ? QStringLiteral(" (set on first write)") : QString());
}

void PlannerWidget::refreshNaming() {
    const core::WorkflowParams& wf = workflow();
    m_loading = true;
    // not while the user types the same name (a trailing space, the cursor): 0.1.2's rule
    QString typed = m_project->text().trimmed();
    if (typed.isEmpty()) {
        typed = QStringLiteral("project");
    }
    if (typed != qs(wf.project_name)) {
        m_project->setText(qs(wf.project_name));
    }
    m_useStamp->setChecked(wf.use_stamp);
    m_stepFolders->setChecked(wf.step_dirs);
    m_clusterMode->setChecked(wf.cluster_mode.value_or(false));
    m_stamp->setText(stampText());
    m_folder->setText(gui::displayPath(qs(m_planFolder)));
    m_folder->setToolTip(gui::displayPath(qs(m_planFolder)));
    m_loading = false;
}

void PlannerWidget::onNamingEdited(QWidget* which) {
    if (m_loading) {
        return;
    }
    if (which == m_project) {
        QString name = m_project->text().trimmed();
        typedEdit("planner.project", "workflow.project_name", core::Value(ss(name.isEmpty() ? QStringLiteral("project") : name)),
                  QStringLiteral("Set the project name"));
    } else if (which == m_useStamp) {
        m_host.document().set("workflow.use_stamp", core::Value(m_useStamp->isChecked()), "Time stamp");
    } else if (which == m_stepFolders) {
        m_host.document().set("workflow.step_dirs", core::Value(m_stepFolders->isChecked()), "Step directories");
    } else if (which == m_clusterMode) {
        m_host.document().set("workflow.cluster_mode", core::Value(m_clusterMode->isChecked()), "Cluster mode");
    }
}

void PlannerWidget::typedEdit(const std::string& key, const std::string& path, const core::Value& value,
                              const QString& label) {
    m_typing = true;
    try {
        m_host.document().setMerged(key, path, value, ss(label));
    } catch (const std::exception& e) {
        setStatus(QString::fromStdString(e.what()), true);
    }
    m_typing = false;
}

bool PlannerWidget::editWorkflow(const QString& label, const std::function<void(core::WorkflowParams&)>& change,
                                 std::string* error) {
    try {
        return m_host.document().edit(ss(label), [&](core::Project& p) { change(p.workflow); });
    } catch (const std::exception& e) {
        if (error != nullptr) {
            *error = e.what();
        }
        return false;
    }
}

// ---- what the canvas shows --------------------------------------------------------------------

BoxContent PlannerWidget::boxContent(const core::PlanNode& n) const {
    const core::StepType* type = findType(n.tool);
    if (n.tool == "note") {  // from the node itself: its text as it is typed
        BoxContent c;
        c.tool = n.tool;
        c.category = "Planning";
        c.note = true;
        c.title = n.title.empty() ? QStringLiteral("Note") : qs(n.title);
        std::string text;
        for (const auto& [key, value] : n.settings) {
            if (key == "text") {
                text = value.stringOr();
            }
        }
        for (const std::string& line : core::pythonSplitlines(text)) {
            if (c.noteLines.size() >= kNoteLines) {
                break;
            }
            c.noteLines << qs(line);
        }
        return c;
    }
    for (const auto& [id, content] : m_contents) {
        if (id == n.id) {
            return content;
        }
    }
    BoxContent c;
    c.tool = n.tool;
    c.category = type != nullptr ? type->category : std::string("Planning");
    c.title = qs(title(n));
    const wf::ResolvedStep* step = m_plan ? m_plan->step(n.id) : nullptr;
    c.level = step != nullptr ? std::string(step->level()) : std::string("ok");
    if (step != nullptr && step->known()) {
        c.inputs = step->inputPorts;
        c.outputs = step->outputPorts;
    } else if (type != nullptr) {
        c.inputs = type->inputs;
        c.outputs = type->outputs;
        if (const wf::Generator* g = stepTypes().find(n.tool)) {
            try {
                const core::Table s = type->normalise(n.settings, nullptr, [](const std::string&) {});
                c.inputs = g->inputPorts(s);
                c.outputs = g->outputPorts(s);
            } catch (const std::exception&) {  // the schema's ports
            }
        }
    }
    if (type != nullptr) {
        try {  // describe must never break drawing
            const core::Table s = step != nullptr && !step->settings.empty()
                                      ? step->settings
                                      : type->normalise(n.settings, nullptr, [](const std::string&) {});
            if (const wf::Generator* g = step != nullptr && step->generator != nullptr ? step->generator
                                                                                        : stepTypes().find(n.tool)) {
                c.description = qs(g->describe(s));
            } else {
                c.description = qs(wf::Generator(n.tool).describe(s));
            }
        } catch (const std::exception&) {
            c.description = qs(type->label);
        }
    }
    for (const core::PlanEdge& e : workflow().edges) {
        if (e.target == n.id) {
            c.connectedInputs.push_back(e.input);
        }
    }
    for (const auto& [port, value] : n.files) {
        if (!value.stringOr().empty()) {
            c.chosenInputs.push_back(port);
        }
    }
    m_contents.emplace_back(n.id, c);
    return c;
}

std::pair<std::vector<core::Port>, std::vector<core::Port>> PlannerWidget::ports(const core::PlanNode& n) const {
    if (n.tool == "note") {
        return {};
    }
    BoxContent c = boxContent(n);
    return {std::move(c.inputs), std::move(c.outputs)};
}

QString PlannerWidget::edgeText(const core::PlanEdge& e) const {
    const core::PlanNode* src = node(e.source);
    const core::PlanNode* dst = node(e.target);
    return qs((src != nullptr ? title(*src) : e.source) + ": " + e.output + "  →  " +
              (dst != nullptr ? title(*dst) : e.target) + ": " + e.input);
}

std::vector<std::string> PlannerWidget::boxOrder() const {
    std::vector<std::string> out = m_plan ? m_plan->order() : std::vector<std::string>{};
    for (const core::PlanNode& n : workflow().nodes) {
        if (std::find(out.begin(), out.end(), n.id) == out.end()) {
            out.push_back(n.id);
        }
    }
    std::erase_if(out, [this](const std::string& id) { return node(id) == nullptr; });
    return out;
}

std::vector<PlannerWidget::Candidate> PlannerWidget::connectionCandidates(const std::string& nodeId) const {
    std::vector<Candidate> out;
    const core::PlanNode* here = node(nodeId);
    if (here == nullptr || here->tool == "note") {
        return out;
    }
    const core::WorkflowParams& current = workflow();
    const auto label = [](const std::vector<core::Port>& list, const std::string& name) {
        for (const core::Port& p : list) {
            if (p.name == name) {
                return p.label.empty() ? name : p.label;
            }
        }
        return name;
    };
    const auto tryEdge = [&](const core::PlanEdge& e) {
        for (const core::PlanEdge& have : current.edges) {
            if (have.source == e.source && have.output == e.output && have.target == e.target && have.input == e.input) {
                return false;
            }
        }
        core::WorkflowParams copy = current;
        try {
            wf::connect(copy, e.source, e.output, e.target, e.input, &stepTypes());
            return true;
        } catch (const std::exception&) {
            return false;
        }
    };
    const auto [ins, outs] = ports(*here);
    for (const core::PlanNode& other : current.nodes) {
        if (other.id == nodeId || other.tool == "note") {
            continue;
        }
        const auto [otherIns, otherOuts] = ports(other);
        for (const core::Port& out1 : outs) {
            for (const core::Port& in1 : otherIns) {
                core::PlanEdge e;
                e.source = nodeId, e.output = out1.name, e.target = other.id, e.input = in1.name;
                if (tryEdge(e)) {
                    out.push_back({e, qs(label(outs, out1.name) + " → " + title(other) + ": " +
                                         label(otherIns, in1.name))});
                }
            }
        }
        for (const core::Port& in1 : ins) {
            for (const core::Port& out1 : otherOuts) {
                core::PlanEdge e;
                e.source = other.id, e.output = out1.name, e.target = nodeId, e.input = in1.name;
                if (tryEdge(e)) {
                    out.push_back({e, qs(label(ins, in1.name) + " ← " + title(other) + ": " +
                                         label(otherOuts, out1.name))});
                }
            }
        }
    }
    return out;
}

// ---- the details pane -------------------------------------------------------------------------

void PlannerWidget::showDetails() {
    m_loading = true;
    const std::string selected = m_canvas->selectedNode();
    const core::PlanNode* n = selected.empty() ? nullptr : node(selected);
    QTextEdit* issues = m_dIssues;
    QTextEdit* files = m_dFiles;
    issues->clear();
    if (n == nullptr) {
        m_detailsNode.clear();
        if (const std::optional<core::PlanEdge>& e = m_canvas->selectedEdge()) {
            m_dTitle->setText(QStringLiteral("<b>Connection</b>"));
            m_dDesc->setText(edgeText(*e) + QStringLiteral("\nPress Delete to remove it."));
        } else {
            m_dTitle->setText(QStringLiteral("<b>Nothing selected</b>"));
            m_dDesc->setText(QStringLiteral("Select a box to see its files and checks. Double-click it to edit it in "
                                            "the wizard. Right-click the canvas to add steps."));
        }
        for (QWidget* w : std::initializer_list<QWidget*>{m_dName, m_dStep, m_dWizard, m_dWrite, m_dRun, m_dUse}) {
            w->setEnabled(false);
        }
        m_dNote->setVisible(false);
        files->clear();
        m_loading = false;
        return;
    }
    const bool sameNode = m_detailsNode == n->id;
    m_detailsNode = n->id;
    const core::StepType* type = findType(n->tool);
    m_dTitle->setText(QStringLiteral("<b>") + qs(title(*n)).toHtmlEscaped() + QStringLiteral("</b>"));
    m_dDesc->setText(type != nullptr ? qs(type->description) : QStringLiteral("unknown step type ") + qs(n->tool));
    m_dName->setEnabled(true);
    if (!sameNode || m_dName->text().trimmed() != qs(n->title).trimmed()) {  // not while typing
        m_dName->setText(qs(n->title));
    }
    const bool gen = type != nullptr && type->generates;
    m_dStep->setEnabled(gen);
    m_dStep->setValue(static_cast<int>(std::clamp<std::int64_t>(n->step, 1, 99)));
    m_dWizard->setEnabled(type != nullptr && n->tool != "note");
    m_dWrite->setEnabled(gen);
    m_dRun->setEnabled(gen);
    // the analysis step's Use for analysis; Analyse… on a step whose outputs hold a trajectory (wave R)
    const bool analysable = n->tool != "mdatk" && m_plan && m_plan->step(n->id) != nullptr &&
                            !analysisSources(*m_plan, n->id).empty();
    m_dUse->setEnabled(n->tool == "mdatk" || analysable);
    m_dUse->setText(analysable ? QStringLiteral("Analyse…") : QStringLiteral("Use for analysis"));
    m_dUse->setToolTip(analysable ? QStringLiteral("Open the analysis window on the step's trajectory and its topology")
                                  : QStringLiteral("Copy the topology / trajectory paths into Input & cleaning"));
    if (n->tool == "note") {
        QString text;
        for (const auto& [key, value] : n->settings) {
            if (key == "text") {
                text = qs(value.stringOr());
            }
        }
        if (m_dNote->toPlainText() != text) {
            m_dNote->setPlainText(text);
        }
        m_dNote->setVisible(true);
    } else {
        m_dNote->setVisible(false);
    }
    const wf::ResolvedStep* step = m_plan ? m_plan->step(n->id) : nullptr;
    std::vector<std::string> lines;
    if (step != nullptr && step->ctx) {
        if (!step->ctx->inputs.empty()) {
            lines.emplace_back("Inputs:");
            for (const auto& [port, v] : step->ctx->inputs) {
                lines.push_back("  " + port + ": " + joinPaths(v.paths) +
                                (!v.source.empty() ? "  (from " + v.sourceLabel + ")" : std::string()));
            }
        }
        if (!step->outputs.empty()) {
            lines.emplace_back("Outputs:");
            for (const auto& [port, v] : step->outputs) {
                lines.push_back("  " + port + ": " + joinPaths(v.paths));
            }
        }
    }
    std::string joined;
    for (const std::string& line : lines) {
        joined += (joined.empty() ? "" : "\n") + line;
    }
    if (files->toPlainText() != qs(joined)) {
        files->setPlainText(qs(joined));
    }
    if (step != nullptr && !step->issues.empty()) {
        QString html;
        for (const wf::Issue& issue : step->issues) {
            html += QStringLiteral("<p style=\"margin:0 0 4px 0\"><span style=\"color:%1\">%2</span>: %3</p>")
                        .arg(levelTextColour(issue.level).name(), qs(issue.level).toUpper(),
                             qs(issue.message).toHtmlEscaped());
        }
        issues->setHtml(html);
    }
    m_loading = false;
}

void PlannerWidget::onDetailEdited(QWidget* which) {
    if (m_loading || m_detailsNode.empty()) {
        return;
    }
    const int index = nodeIndex(m_detailsNode);
    if (index < 0) {
        return;
    }
    const core::PlanNode& n = workflow().nodes[static_cast<std::size_t>(index)];
    const std::string prefix = "workflow.nodes." + std::to_string(index) + ".";
    if (which == m_dName) {
        typedEdit("planner.title:" + n.id, prefix + "title", core::Value(ss(m_dName->text().trimmed())),
                  QStringLiteral("Set the step's title"));
    } else if (which == m_dStep) {
        const core::StepType* type = findType(n.tool);
        if (type != nullptr && type->generates) {
            typedEdit("planner.step:" + n.id, prefix + "step", core::Value(static_cast<std::int64_t>(m_dStep->value())),
                      QStringLiteral("Set the step number"));
        }
    } else if (which == m_dNote && n.tool == "note") {
        typedEdit("planner.note:" + n.id, prefix + "settings.text", core::Value(ss(m_dNote->toPlainText())),
                  QStringLiteral("Edit the note"));
    }
}

// ---- editing ----------------------------------------------------------------------------------

std::pair<double, double> PlannerWidget::freeSpot() const {
    double y = 40.0;
    for (const core::PlanNode& n : workflow().nodes) {
        if (n.x < 300) {
            y = std::max(y, n.y + boxSize(boxContent(n)).second + 30);
        }
    }
    return {40.0, std::nearbyint(y / kGrid) * kGrid};
}

std::string PlannerWidget::addStep(const std::string& tool, std::optional<double> x, std::optional<double> y) {
    if (findType(tool) == nullptr) {
        return {};
    }
    settle();
    if (!x || !y) {
        const auto [fx, fy] = freeSpot();
        x = fx;
        y = fy;
    }
    core::Table settings;
    const std::string& conda = m_host.document().project().cleaning.conda_env;
    if ((tool == "amber-build" || tool == "amber-md" || tool == "amber-restraints") && !conda.empty()) {
        settings.emplace_back("conda_env", conda);
    }
    std::string id;
    std::string error;
    editWorkflow(QStringLiteral("Add step"),
                 [&](core::WorkflowParams& w) {
                     id = wf::addNode(w, tool, *x, *y, std::nullopt, {}, settings, &stepTypes()).id;
                 },
                 &error);
    if (!error.empty()) {
        setStatus(QString::fromStdString(error), true);
        return {};
    }
    m_canvas->selectNode(id);
    m_canvas->ensureNodeVisible(id);
    return id;
}

void PlannerWidget::addTemplate(const std::string& name) {
    settle();
    const std::pair<double, double> spot = freeSpot();
    const double x = spot.first, y = spot.second;
    const std::string conda = m_host.document().project().cleaning.conda_env;
    std::string error;
    std::string first;
    editWorkflow(
        QStringLiteral("Add template"),
        [&](core::WorkflowParams& w) {
            const std::vector<core::PlanNode> added = wf::applyTemplate(w, name, x, y, &stepTypes());
            first = added.empty() ? std::string() : added.front().id;
            if (conda.empty()) {
                return;
            }
            for (const core::PlanNode& a : added) {
                if (!a.tool.starts_with("amber")) {
                    continue;
                }
                for (core::PlanNode& n : w.nodes) {
                    if (n.id != a.id) {
                        continue;
                    }
                    bool set = false;
                    for (auto& [key, value] : n.settings) {
                        if (key == "conda_env") {
                            value = core::Value(conda);
                            set = true;
                        }
                    }
                    if (!set) {
                        n.settings.emplace_back("conda_env", conda);
                    }
                }
            }
        },
        &error);
    if (!error.empty()) {
        setStatus(QString::fromStdString(error), true);
        return;
    }
    fit(true);
    if (!first.empty()) {
        m_canvas->ensureNodeVisible(first);
    }
}

void PlannerWidget::deleteSelected() {
    const std::string selected = m_canvas->selectedNode();
    if (!selected.empty()) {
        editWorkflow(QStringLiteral("Delete step"), [&](core::WorkflowParams& w) { wf::removeNode(w, selected); });
        m_canvas->clearSelection();
    } else if (const std::optional<core::PlanEdge> e = m_canvas->selectedEdge()) {
        deleteEdge(*e);
    }
}

void PlannerWidget::deleteEdge(const core::PlanEdge& edge) {
    editWorkflow(QStringLiteral("Delete connection"), [&](core::WorkflowParams& w) {
        const auto it = std::find_if(w.edges.begin(), w.edges.end(), [&](const core::PlanEdge& e) {
            return e.source == edge.source && e.output == edge.output && e.target == edge.target && e.input == edge.input;
        });
        if (it != w.edges.end()) {
            w.edges.erase(it);
        }
    });
    m_canvas->clearSelection();
}

void PlannerWidget::duplicate(const std::string& nodeId) {
    const core::PlanNode* found = node(nodeId);
    if (found == nullptr) {
        return;
    }
    const core::PlanNode original = *found;
    const core::StepType* type = findType(original.tool);
    if (type == nullptr) {
        return;
    }
    std::string id;
    editWorkflow(QStringLiteral("Duplicate step"), [&](core::WorkflowParams& w) {
        const std::int64_t step = type->generates ? wf::nextStep(w, &stepTypes()) : 0;
        id = wf::addNode(w, original.tool, original.x + 30, original.y + 30, step, original.title,
                         original.settings, &stepTypes()).id;
        for (core::PlanNode& n : w.nodes) {
            if (n.id == id) {
                n.files = original.files;
            }
        }
    });
    if (!id.empty()) {
        m_canvas->selectNode(id);
        m_canvas->ensureNodeVisible(id);
    }
}

void PlannerWidget::arrange() {
    settle();
    if (!m_plan) {
        return;
    }
    const core::WorkflowParams& current = workflow();
    std::map<std::string, int> depth;
    for (const std::string& id : m_plan->order()) {
        int d = 0;
        for (const core::PlanEdge& e : current.edges) {
            if (e.target == id && depth.count(e.source) != 0) {
                d = std::max(d, depth[e.source] + 1);
            }
        }
        depth[id] = d;
    }
    // MDATK 0.0.15 (PL-03): each column's boxes one below the other, spaced by their heights
    std::map<int, double> tops;
    std::vector<std::tuple<std::string, double, double>> places;
    for (const std::string& id : m_plan->order()) {
        const core::PlanNode* n = node(id);
        if (n == nullptr || n->tool == "note") {
            continue;
        }
        const int col = depth[id];
        const double x = 40.0 + col * 290.0;
        const double y = tops.count(col) != 0 ? tops[col] : 40.0;
        const double h = boxSize(boxContent(*n)).second;
        tops[col] = y + std::max(200.0, std::ceil((h + 40.0) / kGrid) * kGrid);
        places.emplace_back(id, x, y);
    }
    editWorkflow(QStringLiteral("Arrange"), [&](core::WorkflowParams& w) {
        for (const auto& [id, x, y] : places) {
            for (core::PlanNode& n : w.nodes) {
                if (n.id == id) {
                    n.x = x;
                    n.y = y;
                }
            }
        }
    });
}

void PlannerWidget::moveNode(const std::string& nodeId, double x, double y, bool toFront) {
    m_keepStatus = true;
    editWorkflow(QStringLiteral("Move step"), [&](core::WorkflowParams& w) {
        const auto it = std::find_if(w.nodes.begin(), w.nodes.end(), [&](const core::PlanNode& n) { return n.id == nodeId; });
        if (it == w.nodes.end()) {
            return;
        }
        it->x = x;
        it->y = y;
        if (toFront) {  // MDATK: the box goes to the end of the list (drawn last)
            std::rotate(it, it + 1, w.nodes.end());
        }
    });
    m_keepStatus = false;
}

void PlannerWidget::keyboardMove(const std::string& node, double x, double y) {
    const std::string nodeId = node;  // a copy: `node` may live in the plan the edits below replace
    const int index = nodeIndex(nodeId);
    if (index < 0) {
        return;
    }
    const std::string prefix = "workflow.nodes." + std::to_string(index) + ".";
    m_keepStatus = true;
    try {
        m_host.document().setMerged("planner.keymove:" + nodeId, prefix + "x", core::Value(x), "Move step");
        m_host.document().setMerged("planner.keymove:" + nodeId, prefix + "y", core::Value(y), "Move step");
    } catch (const std::exception& e) {
        setStatus(QString::fromStdString(e.what()), true);
    }
    m_keepStatus = false;
}

void PlannerWidget::endKeyboardMove() { m_host.document().endMerge(); }

void PlannerWidget::connectPorts(const std::string& source, const std::string& output, const std::string& target,
                                 const std::string& input) {
    std::string error;
    editWorkflow(QStringLiteral("Connect"),
                 [&](core::WorkflowParams& w) { wf::connect(w, source, output, target, input, &stepTypes()); }, &error);
    if (!error.empty()) {
        setStatus(QStringLiteral("Cannot connect: ") + QString::fromStdString(error), true);
    }
}

void PlannerWidget::newStamp() {
    settle();
    const std::string current = m_plan ? m_plan->stamp() : workflow().stamp;
    const std::string stamp = wf::newStampAfter(core::clockNow(), current);
    editWorkflow(QStringLiteral("New stamp"), [&](core::WorkflowParams& w) { w.stamp = stamp; });
}

void PlannerWidget::chooseFolder() {
    forms::FileDialogRequest request;
    request.mode = forms::PathMode::Folder;
    request.title = QStringLiteral("Plan directory");
    request.start = qs(m_planFolder);
    const QStringList picked = forms::runFileDialog(this, request);
    if (picked.isEmpty() || picked.front().isEmpty()) {
        return;
    }
    const QString text = forms::pickedPathText(m_host.document(), picked.front());
    editWorkflow(QStringLiteral("Change the plan directory"), [&](core::WorkflowParams& w) { w.out_dir = ss(text); });
}

// ---- view -------------------------------------------------------------------------------------

void PlannerWidget::zoomBy(double factor) { m_canvas->setZoom(m_canvas->zoom() * factor); }

void PlannerWidget::fit(bool onlyShrink) {
    const QSize view = m_scroll->viewport()->size();
    if (workflow().nodes.empty() || view.width() < 50) {
        return;
    }
    const QPointF extent = m_canvas->planExtent();
    const double right = extent.x() + 40;
    const double bottom = extent.y() + 40;
    const double zoom = std::min({view.width() / right, view.height() / bottom, 1.0});
    if (onlyShrink && zoom >= m_canvas->zoom()) {
        return;
    }
    m_canvas->setZoom(std::max(kMinZoom, zoom));
}

// ---- actions ----------------------------------------------------------------------------------

bool PlannerWidget::askAboutErrors(const wf::Plan& plan, const wf::Selection& ids) {
    std::vector<std::pair<std::string, std::string>> bad;
    for (const std::string& id : ids ? *ids : plan.stepIds()) {
        if (const wf::ResolvedStep* step = plan.step(id)) {
            for (const wf::Issue& issue : step->issues) {
                if (issue.level == "error") {
                    bad.emplace_back(step->label, issue.message);
                }
            }
        }
    }
    if (bad.empty()) {
        return true;
    }
    QString text;
    for (std::size_t k = 0; k < bad.size() && k < 15; ++k) {
        text += (k ? QStringLiteral("\n") : QString()) + QStringLiteral("• ") + qs(bad[k].first) + QStringLiteral(": ") +
                qs(bad[k].second);
    }
    if (bad.size() > 15) {
        text += QStringLiteral("\n… and %1 more").arg(static_cast<qulonglong>(bad.size() - 15));
    }
    Question q;
    q.kind = QStringLiteral("errors");
    q.title = QStringLiteral("Project Planner");
    q.text = QStringLiteral("Some steps have errors");
    q.detail = text + QStringLiteral("\n\nWrite the other steps anyway? Steps with errors are skipped.");
    q.choices = {{QStringLiteral("yes"), QStringLiteral("Write the other steps")}, {QStringLiteral("no"), QStringLiteral("Cancel")}};
    return m_host.prompter().ask(this, q) == QStringLiteral("yes");
}

void PlannerWidget::write(const wf::Selection& ids, bool run) {
    settle();
    if (m_writing) {
        return;
    }
    std::unique_ptr<wf::Plan> plan;
    core::Project project;
    try {
        project = withUserStepPaths(m_host.document().resolvedProject(), m_host.projectPath(), stepTypes());
        plan = std::make_unique<wf::Plan>(project.workflow, planOptions(project, stepTypes()));
    } catch (const std::exception& e) {
        m_host.error(QStringLiteral("Could not write the plan"), QString::fromStdString(e.what()));
        return;
    }
    if (!askAboutErrors(*plan, ids)) {
        return;
    }
    const std::filesystem::path projectPath = m_host.projectPath();
    if (!mayUsePubchem(*plan, ids)) {
        WriteResult result;
        result.run = run;
        try {
            writeFiles(*plan, ids, run, projectPath, nullptr, result.ok, result.error, result.report, result.selection);
        } catch (const core::Cancelled& e) {
            result.ok = false;
            result.error = QString::fromStdString(e.what());
        }
        finishWrite(result, run);
        return;
    }
    // LUA-18: a plan that looks compounds up is written on the host's job thread; its Cancel stops
    // the generators (LUA-11)
    const wf::Generators* generators = &stepTypes();
    auto job = [project, generators, ids, run, projectPath](const core::Reporter& reporter) {
        auto cancel = std::make_shared<std::atomic<bool>>(false);
        std::jthread watcher([&reporter, cancel](std::stop_token stop) {
            while (!stop.stop_requested()) {
                if (reporter.cancelled()) {
                    cancel->store(true);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
        });
        WriteResult result;
        result.run = run;
        wf::Plan background(project.workflow, planOptions(project, *generators, cancel.get()));
        // a Cancel that comes after the files were written changes nothing: they are reported
        writeFiles(background, ids, run, projectPath, cancel.get(), result.ok, result.error, result.report, result.selection);
        return result;
    };
    QPointer<PlannerWidget> self(this);
    m_writing = true;
    connect(&m_host.jobs(), &jobs::JobRunner::finished, this, [this] { m_writing = false; }, Qt::SingleShotConnection);
    const bool started = m_host.jobs().start(
        QStringLiteral("Writing the plan's files"), job,
        [self, run](WriteResult result) {
            if (self) {
                self->finishWrite(result, run);
            }
        },
        [self](const jobs::JobFailure&) {
            if (self) {
                self->m_writing = false;
            }
        });
    if (!started) {
        m_writing = false;
    }
}

void PlannerWidget::finishWrite(const WriteResult& result, bool run) {
    m_writing = false;
    if (!result.ok) {
        m_host.error(QStringLiteral("Could not write the plan"), result.error);
        return;
    }
    const wf::WriteReport& report = result.report;
    if (!report.newStamp.empty() && workflow().stamp.empty()) {  // later writes keep the same names
        m_host.document().set("workflow.stamp", core::Value(report.newStamp), "Fix the plan's time stamp");
    } else {
        refresh();
    }
    QString msg = QStringLiteral("Wrote %1 files to %2")
                      .arg(static_cast<qulonglong>(report.written.size()))
                      .arg(gui::displayPath(qs(report.root)));
    if (!report.skipped.empty()) {
        msg += QStringLiteral(" (%1 steps skipped)").arg(static_cast<qulonglong>(report.skipped.size()));
    }
    setStatus(msg);
    m_host.appendLog(QStringLiteral("Project Planner: ") + msg);
    if (!report.master.empty()) {
        m_host.appendLog(QStringLiteral("Master script: ") + gui::displayPath(qs(report.master)));
    }
    if (!run) {
        return;
    }
    const wf::RunSelection& selection = result.selection;
    for (const auto& [id, reason] : report.skipped) {  // skipped by the write: not run either
        const core::PlanNode* n = node(id);
        m_host.appendLog(QStringLiteral("Project Planner: ") + qs(n != nullptr ? title(*n) : id) +
                         QStringLiteral(" was not written and is not run: ") + qs(reason));
    }
    for (const wf::BrokenStep& step : selection.broken) {  // WG-02: not run, nor are their readers
        m_host.appendLog(QStringLiteral("Project Planner: ") + qs(step.message()));
    }
    for (const wf::NotStartedStep& step : selection.notStarted) {
        m_host.appendLog(QStringLiteral("Project Planner: ") + qs(step.message()));
    }
    if (!selection.stale.empty()) {  // WG-13 (D14): never after this write, but checked all the same
        QString detail;
        for (const wf::StaleStep& step : selection.stale) {
            detail += qs(step.message()) + QLatin1Char('\n');
        }
        m_host.error(QStringLiteral("The scripts were not run"), detail + qs(std::string(wf::kNothingRun)));
        return;
    }
    tools::ScriptRunRequest request;
    request.jobs = selection.jobs;
    request.separate = selection.separate;
    request.withSeparate = selection.withSeparate;  // WG-46: the confirmation offers to run them too
    QPointer<PlannerWidget> self(this);
    m_host.runScripts(request, this, {}, [self](tools::RunOutcome outcome) {
        if (!self) {
            return;
        }
        switch (outcome) {
        case tools::RunOutcome::Succeeded: self->setStatus(QStringLiteral("The scripts finished")); break;
        case tools::RunOutcome::Failed: self->setStatus(QStringLiteral("A script failed (see the log)"), true); break;
        case tools::RunOutcome::Cancelled: self->setStatus(QStringLiteral("The run was cancelled"), true); break;
        }
    });
}

void PlannerWidget::openFolder() {
    const QString path = gui::displayPath(qs(m_planFolder));
    if (!QFileInfo(qs(m_planFolder)).isDir()) {
        m_host.info(QStringLiteral("Nothing written yet"), path + QStringLiteral(" does not exist yet; use 'Write all files' first."));
        return;
    }
    if (!openFolderInFileManager(qs(m_planFolder))) {  // MDATK 0.1.2: said, not swallowed (PL-04)
        m_host.error(QStringLiteral("Could not open the directory"),
                     path + QStringLiteral("\n\nNo program to show directories was found on this computer."));
    }
}

void PlannerWidget::useForAnalysis(const std::string& nodeId) {
    settle();
    if (!m_plan || m_plan->step(nodeId) == nullptr) {
        return;
    }
    const auto [top, trajectories] = wf::analysisInputs(*m_plan, nodeId);
    if (top.empty()) {
        m_host.info(QStringLiteral("No topology"), QStringLiteral("Connect a topology (and trajectory) to the analysis step first."));
        return;
    }
    bool clean = true;
    for (const auto& [key, value] : m_plan->at(nodeId).settings) {
        if (key == "clean" && value.get<bool>() != nullptr) {
            clean = *value.get<bool>();
        }
    }
    m_host.useForAnalysis(top, trajectories, clean);
    setStatus(QStringLiteral("Analysis inputs set: %1 + %2 trajectory file(s)")
                  .arg(QFileInfo(qs(top)).fileName())
                  .arg(static_cast<qulonglong>(trajectories.size())));
}

std::vector<AnalysisSource> PlannerWidget::analysisSourcesOf(const std::string& nodeId) {
    settle();
    if (!m_plan || m_plan->step(nodeId) == nullptr) return {};
    return analysisSources(*m_plan, nodeId);
}

bool PlannerWidget::analyse(const std::string& nodeId, const std::string& port) {
    const std::vector<AnalysisSource> sources = analysisSourcesOf(nodeId);
    if (sources.empty()) {
        m_host.info(QStringLiteral("No trajectory"), QStringLiteral("This step makes no trajectory to analyse."));
        return false;
    }
    const AnalysisSource* source = nullptr;
    if (!port.empty() || sources.size() == 1) {
        for (const AnalysisSource& s : sources) {
            if (port.empty() || s.port == port) source = &s;
        }
    } else {
        Question q;
        q.kind = QStringLiteral("analyse_port");
        q.title = QStringLiteral("Analyse");
        q.text = QStringLiteral("Which trajectory?");
        q.detail = QStringLiteral("%1 makes several trajectories.").arg(qs(title(*node(nodeId))));
        for (const AnalysisSource& s : sources) q.choices.emplace_back(qs(s.port), qs(s.label));
        q.choices.emplace_back(QStringLiteral("cancel"), QStringLiteral("Cancel"));
        q.defaultId = q.choices.front().first;
        const QString answer = m_host.prompter().ask(this, q);
        for (const AnalysisSource& s : sources) {
            if (qs(s.port) == answer) source = &s;
        }
    }
    if (source == nullptr) return false;
    if (source->topology.empty()) {
        m_host.info(QStringLiteral("No topology"), QStringLiteral("Connect a topology to the step first."));
        return false;
    }
    m_host.useForAnalysis(source->topology, source->trajectories, source->clean);
    setStatus(QStringLiteral("Analysis inputs set: %1 + %2 trajectory file(s)")
                  .arg(QFileInfo(qs(source->topology)).fileName())
                  .arg(static_cast<qulonglong>(source->trajectories.size())));
    return true;
}

void PlannerWidget::openWizard(const std::string& nodeId) {
    const core::PlanNode* n = node(nodeId);
    if (n == nullptr || n->tool == "note" || findType(n->tool) == nullptr) {
        return;
    }
    settle();
    m_host.openWizard(nodeId);
}

void PlannerWidget::saveProject() {
    settle();
    m_host.saveProject();
    refresh();
}

}  // namespace mdbridge::app::workflow_gui
