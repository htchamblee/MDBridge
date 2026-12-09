#include "gui/workflow/wizard/wizard_window.hpp"

#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <thread>
#include <utility>

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStyle>
#include <QTabWidget>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include "gui/forms/field_spec.hpp"
#include "gui/forms/field_widgets.hpp"
#include "gui/forms/form_context.hpp"
#include "gui/jobs/job_runner.hpp"
#include "gui/tools/host.hpp"
#include "gui/workflow/wizard/option_fields.hpp"
#include "gui/workflow/wizard/option_form.hpp"
#include "gui/workflow/wizard/record_editor.hpp"
#include "mdbridge/core/clock.hpp"
#include "mdbridge/core/errors.hpp"
#include "mdbridge/core/log.hpp"
#include "mdbridge/core/naming.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/progress.hpp"
#include "mdbridge/render/text_qt.hpp"
#include "mdbridge/workflow/lua/user_steps.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace mdbridge::app::wizard {

namespace fs = std::filesystem;
namespace wf = mdbridge::workflow;
using forms::toQString;
using forms::toStdString;

namespace {

int levelOrder(const std::string& level) {
    if (level == "error") return 0;
    if (level == "warning") return 1;
    return 2;
}

// The job's Cancel as the flag the generators poll (GeneratorLimits::cancel, LUA-11).
class CancelBridge {
public:
    explicit CancelBridge(const core::Reporter& reporter)
        : m_thread([this, &reporter] {
              while (!m_done.load()) {
                  if (reporter.cancelled()) {
                      m_flag.store(true);
                  }
                  std::this_thread::sleep_for(std::chrono::milliseconds(20));
              }
          }) {}
    ~CancelBridge() {
        m_done.store(true);
        m_thread.join();
    }
    CancelBridge(const CancelBridge&) = delete;
    CancelBridge& operator=(const CancelBridge&) = delete;
    const std::atomic<bool>* flag() const { return &m_flag; }

private:
    std::atomic<bool> m_flag{false};
    std::atomic<bool> m_done{false};
    std::thread m_thread;
};

void setEntry(core::Table& table, const std::string& key, const core::Value& value) {
    for (auto it = table.begin(); it != table.end(); ++it) {
        if (it->first == key) {
            if (value.isNull()) {
                table.erase(it);
            } else {
                it->second = value;
            }
            return;
        }
    }
    if (!value.isNull()) {
        table.emplace_back(key, value);
    }
}

QString kindsText(const std::vector<std::string>& kinds) {
    QStringList out;
    for (const std::string& k : kinds) {
        out.append(toQString(core::kindLabel(k)));
    }
    return out.join(QStringLiteral(", "));
}

QLabel* plainLabel(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    return label;
}

QLabel* boldLabel(const QString& text, QWidget* parent) {
    auto* label = plainLabel(text, parent);
    QFont f = label->font();
    f.setBold(true);
    label->setFont(f);
    return label;
}

int charsWide(const QWidget* w, int chars) { return w->fontMetrics().horizontalAdvance(QLatin1Char('x')) * chars + 16; }

}  // namespace

// A line of text that shows its end when it does not fit (MDATK's directory label:
// EllipsizeMode.START), the whole text as tooltip.
class ElidedText : public QWidget {
public:
    explicit ElidedText(QWidget* parent) : QWidget(parent) {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }
    void setText(const QString& text) {
        if (text == m_text) return;
        m_text = text;
        setToolTip(text);
        setAccessibleDescription(text);
        update();
    }
    const QString& text() const { return m_text; }
    QSize sizeHint() const override { return {fontMetrics().horizontalAdvance(m_text), fontMetrics().height()}; }
    QSize minimumSizeHint() const override { return {10, fontMetrics().height()}; }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(m_text, Qt::ElideLeft, width()));
    }

private:
    QString m_text;
};

// ---- construction --------------------------------------------------------------------------

WizardWindow::WizardWindow(tools::Host& host, const std::string& nodeId, QWidget* parent,
                           const workflow::Generators* generators)
    : QWidget(parent != nullptr ? parent : host.window(), Qt::Window),
      m_host(host),
      m_generators(generators),
      m_standalone(nodeId.empty()),
      m_nodeId(nodeId),
      m_context(std::make_unique<forms::FormContext>(host.document())) {
    setAttribute(Qt::WA_DeleteOnClose);
    setObjectName(QStringLiteral("wizard"));
    setWindowTitle(QStringLiteral("Script wizard"));
    m_opener = [](const QUrl& url) { return QDesktopServices::openUrl(url); };
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &WizardWindow::startPreview);
    connect(m_context.get(), &forms::FormContext::documentChanged, this,
            [this](const core::DocumentChange& change) { onDocumentChanged(change); });
    buildChrome();
    resize(1180, 820);  // MDATK: set_default_size(1180, 820)

    if (m_standalone) {
        const core::WorkflowParams& w = document().project().workflow;
        selectTool(w.scratch.empty() ? std::string("amber-md") : w.scratch.back().tool);  // _last_tool
        return;
    }
    const core::PlanNode* n = node();
    const core::StepType* type = n != nullptr ? findType(n->tool) : nullptr;
    if (type == nullptr) {
        m_status->setText(n == nullptr ? QStringLiteral("There is no step %1 in the plan.").arg(toQString(nodeId))
                                       : QStringLiteral("Unknown step type '%1'.").arg(toQString(n->tool)));
        for (auto& [key, b] : m_buttons) {
            b->setEnabled(key == QLatin1String("close"));
        }
        return;
    }
    // 0.0.11: filling in the step's defaults is no edit of the plan
    const core::StepType copy = *type;
    m_loading = true;
    m_host.withoutEdit([this, &copy] {
        document().edit("Script wizard: " + copy.label, [this, &copy](core::Project& p) {
            if (core::PlanNode* target = findNode(p.workflow, m_nodeId, false)) {
                target->settings = normaliseKeeping(copy, target->settings, [](const std::string& w) { core::logWarning(w); });
            }
        });
    });
    m_loading = false;
    loadNode();
}

WizardWindow::~WizardWindow() {
    m_timer.stop();
    if (m_cancel) {
        m_cancel->store(true);  // a preview still running gives up (its result is dropped)
    }
    disconnect(m_context.get(), nullptr, this, nullptr);
    delete m_body;  // the field widgets go before the context they are bound to
    m_body = nullptr;
    m_context.reset();
}

core::ProjectDocument& WizardWindow::document() const { return m_host.document(); }

// ---- the step types (the seam for per-project step types, W3-D) ---------------------------
// Every step type the wizard lists, looks up, plans and writes with comes from stepTypes(): the
// generators the window was given, else the bundled ones. When the host gives the open project's
// registry (built-ins and its user steps), stepTypes() returns it, and findType / typesByCategory
// read the schemas from it instead of core's built-in list.

const workflow::Generators& WizardWindow::stepTypes() const {
    return m_generators != nullptr ? *m_generators : m_host.stepTypes();
}

const core::StepType* WizardWindow::findType(std::string_view name) const {
    return stepTypes().find(name) != nullptr ? stepTypes().findType(name) : nullptr;
}

std::vector<std::pair<std::string, std::vector<const core::StepType*>>> WizardWindow::typesByCategory() const {
    std::vector<std::pair<std::string, std::vector<const core::StepType*>>> out;
    for (auto& [category, types] : stepTypes().types().byCategory()) {
        std::vector<const core::StepType*> known;
        for (const core::StepType* t : types) {
            if (stepTypes().find(t->name) != nullptr) known.push_back(t);
        }
        out.emplace_back(category, std::move(known));
    }
    return out;
}

std::optional<NodeLocation> WizardWindow::location() const {
    return locateNode(document().project().workflow, m_nodeId, m_standalone);
}

const core::PlanNode* WizardWindow::node() const { return findNode(document().project().workflow, m_nodeId, m_standalone); }

std::string WizardWindow::nodePath() const {
    const std::optional<NodeLocation> at = location();
    return at ? at->path() : std::string();
}

void WizardWindow::buildChrome() {
    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    m_body = new QWidget(this);
    outer->addWidget(m_body);
    auto* row = new QHBoxLayout(m_body);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    if (m_standalone) {
        row->addWidget(buildToolList());
        auto* line = new QFrame(m_body);
        line->setFrameShape(QFrame::VLine);
        line->setFrameShadow(QFrame::Sunken);
        row->addWidget(line);
    }
    auto* right = new QWidget(m_body);
    auto* column = new QVBoxLayout(right);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(buildHeader());
    auto* split = new QSplitter(Qt::Vertical, right);
    split->setObjectName(QStringLiteral("wizard.split"));
    split->setChildrenCollapsible(false);
    m_pages = new QTabWidget(split);
    m_pages->setObjectName(QStringLiteral("wizard.pages"));
    m_pages->setUsesScrollButtons(true);  // MDATK: set_scrollable(True)
    m_pages->setDocumentMode(true);
    split->addWidget(m_pages);
    split->addWidget(buildBottom());
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 0);
    m_split = split;
    column->addWidget(split, 1);
    column->addWidget(buildActions());
    row->addWidget(right, 1);

    // the document's undo and redo (a text field's own Ctrl+Z comes first while it has the focus)
    auto* undo = new QShortcut(QKeySequence::Undo, this);
    connect(undo, &QShortcut::activated, this, [this] {
        if (document().canUndo()) document().undo();
    });
    auto* redo = new QShortcut(QKeySequence::Redo, this);
    connect(redo, &QShortcut::activated, this, [this] {
        if (document().canRedo()) document().redo();
    });
}

QWidget* WizardWindow::buildToolList() {
    m_tools = new QTreeWidget(m_body);
    m_tools->setObjectName(QStringLiteral("wizard.tools"));
    m_tools->setAccessibleName(QStringLiteral("Step types"));
    m_tools->setHeaderHidden(true);
    m_tools->setRootIsDecorated(false);
    m_tools->setItemsExpandable(false);
    m_tools->setIndentation(16);  // MDATK: the tools 16 px in, the categories 8 px
    m_tools->setSelectionMode(QAbstractItemView::SingleSelection);
    for (const auto& [category, types] : typesByCategory()) {
        std::vector<const core::StepType*> writing;
        for (const core::StepType* t : types) {
            if (t->generates) writing.push_back(t);
        }
        if (writing.empty()) continue;
        auto* head = new QTreeWidgetItem(m_tools, {toQString(category)});
        head->setFlags(Qt::ItemIsEnabled);  // MDATK: set_selectable(False)
        QFont bold = head->font(0);
        bold.setBold(true);
        head->setFont(0, bold);
        for (const core::StepType* t : writing) {
            auto* item = new QTreeWidgetItem(head, {toQString(t->label)});
            item->setToolTip(0, toQString(t->description));
            item->setData(0, Qt::UserRole, toQString(t->name));
        }
    }
    m_tools->expandAll();
    // as wide as its longest label (MDATK: at least 230 px)
    m_tools->setMinimumWidth(std::max(230, static_cast<QAbstractItemView*>(m_tools)->sizeHintForColumn(0) + 2 * m_tools->frameWidth() +
                                               m_tools->style()->pixelMetric(QStyle::PM_ScrollBarExtent) + 8));
    m_tools->setMaximumWidth(m_tools->minimumWidth());
    connect(m_tools, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item, QTreeWidgetItem*) {
        if (m_loading || item == nullptr) return;
        const QString name = item->data(0, Qt::UserRole).toString();
        if (!name.isEmpty()) selectTool(toStdString(name));
    });
    return m_tools;
}

QWidget* WizardWindow::buildHeader() {
    auto* box = new QWidget(m_body);
    box->setObjectName(QStringLiteral("wizard.header"));
    auto* column = new QVBoxLayout(box);
    column->setContentsMargins(10, 10, 10, 10);  // MDATK: spacing=4, margin=10
    column->setSpacing(4);
    m_titleLabel = plainLabel(QString(), box);
    m_titleLabel->setObjectName(QStringLiteral("wizard.tool_label"));
    QFont big = m_titleLabel->font();
    big.setBold(true);
    big.setPointSizeF(big.pointSizeF() * 1.2);  // <big><b>
    m_titleLabel->setFont(big);
    column->addWidget(m_titleLabel);
    m_descLabel = plainLabel(QString(), box);
    m_descLabel->setObjectName(QStringLiteral("wizard.description"));
    m_descLabel->setWordWrap(true);
    m_descLabel->setForegroundRole(QPalette::PlaceholderText);  // W.hint
    column->addWidget(m_descLabel);
    m_namingRow = new QWidget(box);
    m_namingRow->setObjectName(QStringLiteral("wizard.naming"));
    m_namingGrid = new QGridLayout(m_namingRow);
    m_namingGrid->setContentsMargins(0, 0, 0, 0);
    m_namingGrid->setHorizontalSpacing(8);
    column->addWidget(m_namingRow);
    auto* folderRow = new QHBoxLayout();
    folderRow->setSpacing(8);
    folderRow->addWidget(plainLabel(QStringLiteral("Directory"), box));
    auto* folder = new ElidedText(box);
    folder->setObjectName(QStringLiteral("wizard.folder"));
    folder->setAccessibleName(QStringLiteral("Directory"));
    folderRow->addWidget(folder, 1);
    if (m_standalone) {
        auto* change = new QPushButton(QStringLiteral("Change…"), box);
        change->setObjectName(QStringLiteral("wizard.change_folder"));
        change->setToolTip(QStringLiteral("Directory that receives the step directories"));
        connect(change, &QPushButton::clicked, this, &WizardWindow::chooseFolder);
        folderRow->addWidget(change);
        m_buttons[QStringLiteral("change_folder")] = change;
    }
    column->addLayout(folderRow);
    m_folderText = folder;
    return box;
}

QWidget* WizardWindow::buildBottom() {
    m_bottom = new QTabWidget(m_body);
    m_bottom->setObjectName(QStringLiteral("wizard.bottom"));
    m_checks = new QListWidget(m_bottom);
    m_checks->setObjectName(QStringLiteral("wizard.checks"));
    m_checks->setAccessibleName(QStringLiteral("Checks"));
    m_checks->setWordWrap(true);
    m_checks->setSelectionMode(QAbstractItemView::NoSelection);  // MDATK: SelectionMode.NONE
    m_checks->setFocusPolicy(Qt::StrongFocus);
    m_checks->setResizeMode(QListView::Adjust);
    connect(m_checks, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { activateIssue(m_checks->row(item)); });
    connect(m_checks, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) { activateIssue(m_checks->row(item)); });
    m_bottom->addTab(m_checks, QStringLiteral("Checks"));

    auto* prev = new QWidget(m_bottom);
    auto* column = new QVBoxLayout(prev);
    column->setContentsMargins(4, 4, 4, 4);
    column->setSpacing(4);
    auto* top = new QHBoxLayout();
    top->setSpacing(6);
    auto* fileLabel = plainLabel(QStringLiteral("File"), prev);
    top->addWidget(fileLabel);
    m_previewCombo = new QComboBox(prev);
    m_previewCombo->setObjectName(QStringLiteral("wizard.preview_file"));
    m_previewCombo->setAccessibleName(QStringLiteral("Preview file"));
    m_previewCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_previewCombo->setMinimumContentsLength(20);
    forms::guardWheel(m_previewCombo);  // W.no_wheel
    fileLabel->setBuddy(m_previewCombo);
    top->addWidget(m_previewCombo, 1);
    column->addLayout(top);
    m_preview = new QPlainTextEdit(prev);
    m_preview->setObjectName(QStringLiteral("wizard.preview"));
    m_preview->setAccessibleName(QStringLiteral("Preview"));
    m_preview->setReadOnly(true);
    m_preview->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_preview->setFont(render::interfaceFixedFont(QApplication::font().pointSizeF()));
    m_preview->setTabChangesFocus(true);
    column->addWidget(m_preview, 1);
    connect(m_previewCombo, &QComboBox::currentIndexChanged, this, [this](int) { showCurrentFile(); });
    m_bottom->addTab(prev, QStringLiteral("Preview"));
    m_bottom->setMinimumHeight(230);  // MDATK: nb.set_size_request(-1, 230)
    return m_bottom;
}

QWidget* WizardWindow::buildActions() {
    auto* bar = new QWidget(m_body);
    bar->setObjectName(QStringLiteral("wizard.actions"));
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(8, 8, 8, 8);  // MDATK: spacing=6, margin=8
    row->setSpacing(6);
    m_status = plainLabel(QString(), bar);
    m_status->setObjectName(QStringLiteral("wizard.status"));
    m_status->setForegroundRole(QPalette::PlaceholderText);
    m_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    row->addWidget(m_status, 1);
    const auto add = [&](const QString& key, const QString& text, const QString& tip) {
        auto* b = new QPushButton(text, bar);
        b->setObjectName(QStringLiteral("wizard.") + key);
        b->setToolTip(tip);
        row->addWidget(b);
        m_buttons[key] = b;
        return b;
    };
    connect(add(QStringLiteral("defaults"), QStringLiteral("Defaults"), QStringLiteral("Reset this tool's options")),
            &QPushButton::clicked, this, &WizardWindow::resetDefaults);
    connect(add(QStringLiteral("run"), QStringLiteral("Write and run…"),
                QStringLiteral("Write this step's files, then run its main script on this computer (asks first; logged "
                               "in the project file)")),
            &QPushButton::clicked, this, [this] { writeFiles(true); });
    QPushButton* write = add(QStringLiteral("write"), QStringLiteral("Write files"),
                             QStringLiteral("Write this step's files (blocked while there are errors)"));
    write->setDefault(true);  // MDATK: suggested-action
    connect(write, &QPushButton::clicked, this, [this] { writeFiles(false); });
    connect(add(QStringLiteral("open_folder"), QStringLiteral("Open directory"), QStringLiteral("Open the step directory")),
            &QPushButton::clicked, this, &WizardWindow::openFolder);
    connect(add(QStringLiteral("close"), QStringLiteral("Close"), QString()), &QPushButton::clicked, this, &QWidget::close);
    return bar;
}

// ---- loading -------------------------------------------------------------------------------

void WizardWindow::selectTool(const std::string& name) {
    std::string tool = name;
    const core::StepType* type = findType(tool);
    if (type == nullptr || !type->generates) {
        tool = "amber-md";
        type = findType(tool);
    }
    if (type == nullptr) {
        return;
    }
    const core::StepType copy = *type;
    m_loading = true;
    // choosing a tool is no edit of the plan (0.0.11), though its settings are created or moved
    // last in the scratch area, to reopen on it
    m_host.withoutEdit([this, &copy] {
        document().edit("Script wizard: " + copy.label, [this, &copy](core::Project& p) {
            std::vector<core::PlanNode>& scratch = p.workflow.scratch;
            wf::scratchNode(p.workflow, copy.name, &stepTypes());
            const auto it = std::find_if(scratch.begin(), scratch.end(),
                                         [&](const core::PlanNode& n) { return n.tool == copy.name; });
            core::PlanNode moved = std::move(*it);
            scratch.erase(it);
            moved.settings = normaliseKeeping(copy, moved.settings, [](const std::string& w) { core::logWarning(w); });
            scratch.push_back(std::move(moved));
        });
    });
    m_nodeId = scratchId(tool);
    m_loading = false;
    loadNode();
}

void WizardWindow::loadNode() {
    const core::PlanNode* n = node();
    if (n == nullptr) {
        return;
    }
    const core::StepType* type = findType(n->tool);
    if (type == nullptr) {
        return;
    }
    m_loading = true;
    m_type = *type;
    m_location = location();
    m_titleLabel->setText(toQString(m_type.label));
    m_descLabel->setText(toQString(m_type.description));
    setWindowTitle(QStringLiteral("Script wizard - %1 · RNAdo").arg(toQString(m_type.label)));
    if (m_tools != nullptr) {
        for (int c = 0; c < m_tools->topLevelItemCount(); ++c) {
            QTreeWidgetItem* head = m_tools->topLevelItem(c);
            for (int k = 0; k < head->childCount(); ++k) {
                if (head->child(k)->data(0, Qt::UserRole).toString() == toQString(m_type.name)) {
                    m_tools->setCurrentItem(head->child(k));
                }
            }
        }
    }
    m_hasPreview = false;
    m_shown = Preview();
    buildNaming();
    buildPages();
    m_loading = false;
    schedulePreview(0);  // MDATK: refresh_now
}

void WizardWindow::buildNaming() {
    while (QLayoutItem* item = m_namingGrid->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    const std::string base = nodePath();
    int col = 0;
    const auto label = [&](const QString& text, QWidget* buddy) {
        QLabel* l = plainLabel(text, m_namingRow);
        if (buddy != nullptr) {
            l->setBuddy(buddy);
        }
        m_namingGrid->addWidget(l, 0, col++);
    };
    forms::FieldSpec project;
    project.label = QStringLiteral("Project");
    project.hint = QStringLiteral("The <project> part of every file name.");
    project.placeholder = QStringLiteral("project name");
    auto* projectField = new forms::LineField(*m_context, "workflow.project_name", project, m_namingRow);
    projectField->lineEdit()->setFixedWidth(charsWide(projectField, 12));
    projectField->setEnabled(m_standalone);  // MDATK: insensitive in a planner step's wizard
    label(QStringLiteral("Project"), projectField->editor());
    m_namingGrid->addWidget(projectField, 0, col++);
    m_projectField = projectField;

    forms::FieldSpec step;
    step.label = QStringLiteral("Step");
    step.hint = QStringLiteral("The <step> number in file names and the step directory.");
    step.minimum = 1;
    step.maximum = 99;
    auto* stepField = new forms::NumberField(*m_context, base + ".step", step, m_namingRow);
    stepField->box()->setFixedWidth(charsWide(stepField, 5) + 24);
    label(QStringLiteral("Step"), stepField->editor());
    m_namingGrid->addWidget(stepField, 0, col++);
    m_stepField = stepField;

    forms::FieldSpec title;
    title.label = QStringLiteral("Title");
    title.hint = QStringLiteral("Name shown on the planner box.");
    title.placeholder = QStringLiteral("(tool name)");
    auto* titleField = new forms::LineField(*m_context, base + ".title", title, m_namingRow);
    titleField->lineEdit()->setFixedWidth(charsWide(titleField, 16));
    label(QStringLiteral("Title"), titleField->editor());
    m_namingGrid->addWidget(titleField, 0, col++);
    m_titleField = titleField;

    forms::FieldSpec stamp;
    stamp.label = QStringLiteral("Time stamp");
    stamp.hint = QStringLiteral("Append the plan's time stamp to file names (<project>_<step>_<tool>_<time>.<ext>).");
    auto* stampField = new forms::CheckField(*m_context, "workflow.use_stamp", stamp, m_namingRow);
    stampField->setEnabled(m_standalone);
    m_namingGrid->addWidget(stampField, 0, col++);
    m_stampField = stampField;

    m_stampLabel = plainLabel(QString(), m_namingRow);
    m_stampLabel->setObjectName(QStringLiteral("wizard.stamp_label"));
    m_stampLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_namingGrid->addWidget(m_stampLabel, 0, col++);
    auto* fresh = new QPushButton(QStringLiteral("New"), m_namingRow);
    fresh->setObjectName(QStringLiteral("wizard.new_stamp"));
    fresh->setToolTip(QStringLiteral("Start a new time stamp (now)"));
    fresh->setAccessibleName(QStringLiteral("New time stamp"));
    connect(fresh, &QPushButton::clicked, this, &WizardWindow::newStamp);
    m_namingGrid->addWidget(fresh, 0, col++);
    m_buttons[QStringLiteral("new_stamp")] = fresh;
    m_namingGrid->setColumnStretch(col, 1);
}

void WizardWindow::buildPages() {
    const int at = m_pages->currentIndex();
    while (m_pages->count() > 0) {
        QWidget* page = m_pages->widget(0);
        m_pages->removeTab(0);
        page->hide();
        page->setParent(m_body);  // a child until it goes: its fields are bound to the context
        page->deleteLater();
    }
    m_forms.clear();
    m_records.clear();
    m_sectionPages.clear();
    m_inputFields.clear();
    m_connectedLabels.clear();
    const std::string settings = nodePath() + ".settings";
    m_pages->addTab(buildFilesPage(), QStringLiteral("Files"));
    for (const core::Section& section : m_type.sections) {
        QWidget* page = nullptr;
        if (section.repeat) {
            auto* editor = new RecordEditor(*m_context, section, settings + "." + section.key, m_pages);
            connect(editor, &RecordEditor::typed, this, [this] { schedulePreview(); });
            connect(editor, &RecordEditor::currentChanged, this, [this](int) { showIssues(); });
            m_records[section.key] = editor;
            page = editor;
        } else {
            auto* scroll = new QScrollArea(m_pages);
            scroll->setObjectName(toQString(section.key) + QStringLiteral(":page"));
            scroll->setWidgetResizable(true);
            scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);  // MDATK: PolicyType.NEVER
            scroll->setFrameShape(QFrame::NoFrame);
            auto* box = new QWidget(scroll);
            auto* column = new QVBoxLayout(box);
            column->setContentsMargins(0, 0, 0, 0);
            column->setSpacing(0);
            if (!section.tooltip.empty()) {
                QLabel* hint = plainLabel(toQString(section.tooltip), box);
                hint->setWordWrap(true);
                hint->setForegroundRole(QPalette::PlaceholderText);
                hint->setContentsMargins(10, 8, 10, 0);
                column->addWidget(hint);
            }
            auto* form = new OptionForm(*m_context, section.options, settings, box);
            form->setObjectName(toQString(settings + ":" + section.key));
            connect(form, &OptionForm::typed, this, [this] { schedulePreview(); });
            column->addWidget(form);
            column->addStretch(1);
            scroll->setWidget(box);
            m_forms[section.key] = form;
            page = scroll;
        }
        m_sectionPages[section.key] = m_pages->addTab(page, literalText(toQString(section.title)));
        m_pages->setTabToolTip(m_sectionPages[section.key],
                               toQString(section.tooltip.empty() ? section.title : section.tooltip));
    }
    syncForms();
    m_pages->setCurrentIndex(at >= 0 && at < m_pages->count() ? at : 0);
}

QWidget* WizardWindow::buildFilesPage() {
    auto* scroll = new QScrollArea(m_pages);
    scroll->setObjectName(QStringLiteral("files:page"));
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* box = new QWidget(scroll);
    auto* column = new QVBoxLayout(box);
    column->setContentsMargins(10, 10, 10, 10);  // MDATK: spacing=6, margin=10
    column->setSpacing(6);
    column->addWidget(boldLabel(QStringLiteral("Input files"), box));
    m_inputsBox = new QWidget(box);
    m_inputsBox->setObjectName(QStringLiteral("wizard.inputs"));
    m_inputsGrid = new QGridLayout(m_inputsBox);
    m_inputsGrid->setContentsMargins(0, 0, 0, 0);
    m_inputsGrid->setHorizontalSpacing(10);
    m_inputsGrid->setVerticalSpacing(6);
    m_inputsGrid->setColumnStretch(1, 1);
    column->addWidget(m_inputsBox);
    column->addWidget(boldLabel(QStringLiteral("Files this step produces"), box));
    m_outputsLabel = plainLabel(QString(), box);
    m_outputsLabel->setObjectName(QStringLiteral("wizard.outputs"));
    m_outputsLabel->setWordWrap(true);
    m_outputsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    column->addWidget(m_outputsLabel);
    column->addStretch(1);
    scroll->setWidget(box);
    m_ports = m_hasPreview && m_shown.found ? m_shown.inputPorts : m_type.inputs;
    fillInputs();
    return scroll;
}

std::map<std::string, std::string> WizardWindow::connectedSources() const {
    std::map<std::string, std::string> out;
    if (m_standalone) {
        return out;
    }
    const core::WorkflowParams& w = document().project().workflow;
    for (const core::PlanEdge& e : w.edges) {
        if (e.target != m_nodeId) continue;
        std::string source = e.source;
        for (const core::PlanNode& n : w.nodes) {
            if (n.id == e.source) {
                const core::StepType* t = findType(n.tool);
                source = !n.title.empty() ? n.title : t != nullptr ? t->label : n.tool;
            }
        }
        out[e.input] = "connected: " + source + " → " + e.output;
    }
    return out;
}

std::vector<WizardWindow::PortRow> WizardWindow::portRows() const {
    const std::map<std::string, std::string> connected = connectedSources();
    std::vector<PortRow> out;
    for (const core::Port& p : m_ports) {
        out.push_back(PortRow{p.name, p.label, p.kinds, p.optional, p.multiple, connected.count(p.name) > 0});
    }
    return out;
}

void WizardWindow::fillInputs() {
    while (QLayoutItem* item = m_inputsGrid->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    m_inputFields.clear();
    m_connectedLabels.clear();
    m_portsShown = portRows();
    const std::map<std::string, std::string> connected = connectedSources();
    const std::string base = nodePath();
    if (m_ports.empty()) {
        QLabel* hint = plainLabel(QStringLiteral("This step needs no input files."), m_inputsBox);
        hint->setForegroundRole(QPalette::PlaceholderText);
        m_inputsGrid->addWidget(hint, 0, 0, 1, 2);
    }
    int row = 0;
    for (const core::Port& port : m_ports) {
        const QString kinds = kindsText(port.kinds);
        QLabel* label = plainLabel(
            literalText(toQString(port.label) + (port.optional ? QStringLiteral(" (optional)") : QString())), m_inputsBox);
        label->setToolTip((toQString(port.tooltip) + QStringLiteral("\nAccepts: ") + kinds).trimmed());
        m_inputsGrid->addWidget(label, row, 0, Qt::AlignLeft | Qt::AlignVCenter);
        if (const auto it = connected.find(port.name); it != connected.end()) {
            QLabel* info = plainLabel(toQString(it->second), m_inputsBox);
            info->setObjectName(QStringLiteral("input:") + toQString(port.name));
            info->setTextInteractionFlags(Qt::TextSelectableByMouse);
            info->setWordWrap(true);
            m_inputsGrid->addWidget(info, row, 1);
            m_connectedLabels[port.name] = info;
            ++row;
            continue;
        }
        forms::FieldSpec spec;
        spec.label = toQString(port.label);
        spec.dialogTitle = toQString(port.label);
        spec.hint = (port.multiple ? QStringLiteral("Several files: separate with ';'. ") : QString()) +
                    QStringLiteral("Accepts: ") + kinds;
        forms::FileFilter filter;
        filter.name = kinds;
        for (const std::string& kind : port.kinds) {
            for (const core::FileKindInfo& info : core::fileKinds()) {
                if (info.id != kind) continue;
                for (const std::string& ext : info.extensions) {
                    filter.patterns.append(QLatin1Char('*') + toQString(ext));
                }
            }
        }
        if (!filter.patterns.isEmpty()) {
            spec.filters.push_back(filter);
        }
        auto* field = new InputFileField(*m_context, base + ".files." + port.name, spec, port.multiple, m_inputsBox);
        label->setBuddy(field->editor());
        connect(field, &InputFileField::typed, this, [this] { schedulePreview(); });
        m_inputsGrid->addWidget(field, row, 1);
        m_inputFields[port.name] = field;
        ++row;
    }
}

// ---- following the document ----------------------------------------------------------------

void WizardWindow::onDocumentChanged(const core::DocumentChange& change) {
    if (m_loading) {
        return;
    }
    const core::PlanNode* n = node();
    if (n == nullptr || n->tool != m_type.name) {
        // the step is gone (the planner deleted it, an undo, another project) or another step type:
        // reload once the document's listeners are done (a listener must not edit the document)
        if (!m_reloadQueued) {
            m_reloadQueued = true;
            QTimer::singleShot(0, this, [this] {
                m_reloadQueued = false;
                const core::PlanNode* now = node();
                if (now != nullptr && now->tool == m_type.name) {
                    return;
                }
                if (m_standalone) {
                    selectTool(m_type.name);  // its settings again (created anew when gone)
                } else if (now == nullptr) {
                    m_host.appendLog(QStringLiteral("Script wizard: the step %1 is no longer in the plan")
                                         .arg(toQString(m_nodeId)));
                    close();
                } else {
                    loadNode();
                }
            });
        }
        return;
    }
    if (location() != m_location) {  // the step moved in the plan: its fields at the new place
        m_location = location();
        m_loading = true;
        buildNaming();
        buildPages();
        m_loading = false;
    } else if (change.kind != core::DocumentChange::Kind::Saved) {
        syncForms();
    }
    schedulePreview();
}

void WizardWindow::syncForms() {
    const core::PlanNode* n = node();
    if (n == nullptr) {
        return;
    }
    for (auto& [key, form] : m_forms) {
        if (form) form->updateSensitivity(n->settings);
    }
    for (auto& [key, editor] : m_records) {
        if (editor) editor->sync();
    }
}

// ---- the preview ---------------------------------------------------------------------------

void WizardWindow::schedulePreview(int delayMs) { m_timer.start(delayMs); }

bool WizardWindow::previewPending() const { return m_timer.isActive() || m_running || m_again; }

bool WizardWindow::waitForPreview(int timeoutMs) {
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < timeoutMs) {
        QApplication::processEvents(QEventLoop::AllEvents, 10);
        if (m_timer.isActive() && !m_running) {
            startPreview();  // the user's wait for the delay, now (MDATK's tests run the timer)
        }
        if (!previewPending()) {
            QApplication::processEvents();
            if (!previewPending()) return true;
        }
        if (m_running) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    return false;
}

void WizardWindow::applyTyped(core::Project& project) const {
    core::PlanNode* n = findNode(project.workflow, m_nodeId, m_standalone);
    if (n == nullptr) {
        return;
    }
    for (const auto& [key, form] : m_forms) {
        if (!form) continue;
        for (const auto& [option, value] : form->typedValues()) {
            setEntry(n->settings, option, value);
        }
    }
    for (const auto& [key, editor] : m_records) {
        if (!editor || editor->current() < 0) continue;
        const std::vector<std::pair<std::string, core::Value>> typed = editor->typedValues();
        if (typed.empty()) continue;
        for (auto& [name, list] : n->settings) {
            core::Array* items = name == key ? list.get<core::Array>() : nullptr;
            const auto k = static_cast<std::size_t>(editor->current());
            if (items == nullptr || k >= items->size()) continue;
            if (core::Table* rec = (*items)[k].get<core::Table>()) {
                for (const auto& [option, value] : typed) {
                    setEntry(*rec, option, value);
                }
            }
        }
    }
    for (const auto& [port, field] : m_inputFields) {
        if (!field) continue;
        if (const std::optional<QString> typed = field->typedText()) {
            // as resolvedProject resolves the files: each ';'-separated path against the project directory
            QStringList parts;
            for (const QString& part : typed->split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
                if (!part.trimmed().isEmpty()) {
                    parts.append(toQString(core::resolvePath(toStdString(part.trimmed()), document().folder())));
                }
            }
            setEntry(n->files, port, parts.isEmpty() ? core::Value() : core::Value(toStdString(parts.join(QLatin1Char(';')))));
        }
    }
}

PlanRequest WizardWindow::request(bool withTyped) const {
    PlanRequest r;
    r.project = document().resolvedProject();
    wf::lua::resolveUserStepPaths(r.project.workflow, m_host.projectPath(), stepTypes());  // W3-D
    r.nodeId = m_nodeId;
    r.standalone = m_standalone;
    r.generators = &stepTypes();
    r.mdbridge = wf::mdbridgeProgram();
    if (withTyped) {
        applyTyped(r.project);
    }
    return r;
}

void WizardWindow::startPreview() {
    m_timer.stop();
    if (m_running) {  // a newer state: the running computation gives up, then this one runs
        m_again = true;
        if (m_cancel) m_cancel->store(true);
        return;
    }
    if (node() == nullptr) {
        return;
    }
    PlanRequest r;
    try {
        r = request(true);
    } catch (const std::exception& e) {
        Preview failed;
        failed.error = e.what();
        showPreview(failed);
        return;
    }
    r.limits.seconds = 60.0;  // a preview never runs longer (the generators' own limits apply too)
    m_cancel = std::make_shared<std::atomic<bool>>(false);
    std::shared_ptr<std::atomic<bool>> cancel = m_cancel;
    m_running = true;
    m_background.run(
        [r = std::move(r), cancel]() mutable {
            r.limits.cancel = cancel.get();
            return preview(r);
        },
        [this](Preview result) {
            m_running = false;
            if (m_again) {
                m_again = false;
                startPreview();
                return;
            }
            showPreview(result);
        });
}

void WizardWindow::showPreview(const Preview& p) {
    m_shown = p;
    m_hasPreview = true;
    std::vector<core::Issue> issues = p.issues;
    if (!p.error.empty()) {
        issues = {wf::makeIssue(wf::kError, "the plan cannot be resolved: " + p.error)};
    }
    std::stable_sort(issues.begin(), issues.end(),
                     [](const core::Issue& a, const core::Issue& b) { return levelOrder(a.level) < levelOrder(b.level); });
    m_issues = std::move(issues);
    m_files = p.files;

    const core::WorkflowParams& w = document().project().workflow;
    const QString stamp = w.use_stamp ? toQString(p.stamp) : QString();
    m_stampLabel->setText(stamp + (!w.stamp.empty() || stamp.isEmpty() ? QString() : QStringLiteral(" (provisional)")));
    m_folderText->setText(QDir::toNativeSeparators(toQString(p.folder)));

    showIssues();

    QStringList outs;
    for (const PortFiles& out : p.outputs) {
        QStringList shown;
        for (std::size_t k = 0; k < out.paths.size() && k < 3; ++k) shown.append(toQString(out.paths[k]));
        if (out.paths.size() > 3) shown.append(QStringLiteral("…"));
        outs.append(QStringLiteral("• ") + toQString(out.port) + QStringLiteral(": ") + shown.join(QStringLiteral(", ")));
    }
    // the input ports these settings have, and which of them a connection feeds (0.1.2: the planner
    // connects and disconnects while the wizard is open)
    if (p.found) {
        m_ports = p.inputPorts;
    }
    if (portRows() != m_portsShown) {
        fillInputs();
    }
    if (m_outputsLabel != nullptr) {
        m_outputsLabel->setText(outs.isEmpty() ? QStringLiteral("(none)") : outs.join(QLatin1Char('\n')));
    }
    for (const PortFiles& in : p.inputs) {
        const auto it = m_connectedLabels.find(in.port);
        if (it == m_connectedLabels.end() || !it->second || in.source.empty()) continue;
        QStringList shown;
        for (std::size_t k = 0; k < in.paths.size() && k < 2; ++k) shown.append(toQString(in.paths[k]));
        it->second->setText(QStringLiteral("connected: ") + shown.join(QStringLiteral(", ")) +
                            (in.paths.size() > 2 ? QStringLiteral(" …") : QString()) + QStringLiteral("  (from ") +
                            toQString(in.sourceLabel) + QLatin1Char(')'));
    }

    const QString current = m_previewCombo->currentData().toString();
    {
        const QSignalBlocker block(m_previewCombo);
        m_previewCombo->clear();
        for (const wf::GeneratedFile& f : m_files) {
            m_previewCombo->addItem(toQString(f.name), toQString(f.name));
        }
    }
    const int keep = m_previewCombo->findData(current);
    if (keep >= 0) {
        const QSignalBlocker block(m_previewCombo);
        m_previewCombo->setCurrentIndex(keep);
        showCurrentFile();  // the file's text as generated now
    } else if (m_previewCombo->count() > 0) {
        const QSignalBlocker block(m_previewCombo);
        m_previewCombo->setCurrentIndex(m_previewCombo->count() - 1);
        showCurrentFile();
    } else {
        m_preview->setPlainText(QStringLiteral("(fix the errors listed under Checks to see the files)"));
    }
    updateButtons();
    emit previewShown();
}

void WizardWindow::showCurrentFile() {
    const QString name = m_previewCombo->currentData().toString();
    for (const wf::GeneratedFile& f : m_files) {
        if (toQString(f.name) == name) {
            if (m_preview->toPlainText() != toQString(f.content)) {
                m_preview->setPlainText(toQString(f.content));
            }
            return;
        }
    }
}

void WizardWindow::showIssues() {
    m_checks->clear();
    std::map<std::string, FieldIssue> levels;
    for (const core::Issue& issue : m_issues) {
        auto* item = new QListWidgetItem(m_checks);
        item->setText(toQString(issue.message));
        const QStyle::StandardPixmap icon = issue.level == "error"     ? QStyle::SP_MessageBoxCritical
                                            : issue.level == "warning" ? QStyle::SP_MessageBoxWarning
                                                                       : QStyle::SP_MessageBoxInformation;
        item->setIcon(style()->standardIcon(icon));
        QStringList keys;
        for (const std::string& k : issue.keys) keys.append(toQString(k));
        item->setData(Qt::UserRole, keys);
        item->setData(Qt::UserRole + 1, toQString(issue.level));
        item->setToolTip(toQString(issue.message));
        for (const std::string& key : issue.keys) {
            const auto it = levels.find(key);
            if (it == levels.end() || levelOrder(issue.level) < levelOrder(toStdString(it->second.level))) {
                levels[key] = FieldIssue{toQString(issue.level), toQString(issue.message)};
            }
        }
    }
    if (m_issues.empty() && m_hasPreview) {
        auto* item = new QListWidgetItem(QStringLiteral("  ✓ No problems found."), m_checks);
        item->setFlags(Qt::ItemIsEnabled);
    }
    const auto n = std::count_if(m_issues.begin(), m_issues.end(), [](const core::Issue& i) { return i.level != "info"; });
    m_bottom->setTabText(0, n > 0 ? QStringLiteral("Checks (%1)").arg(n) : QStringLiteral("Checks"));
    for (auto& [key, form] : m_forms) {
        if (form) form->mark(levels);
    }
    for (auto& [key, editor] : m_records) {
        if (editor) editor->mark(levels);
    }
}

void WizardWindow::updateButtons() {
    const bool errors = std::any_of(m_issues.begin(), m_issues.end(), [](const core::Issue& i) { return i.level == "error"; });
    const bool runs = std::any_of(m_files.begin(), m_files.end(), [](const wf::GeneratedFile& f) { return f.role == wf::kRoleRun; });
    if (QPushButton* b = button(QStringLiteral("write"))) b->setEnabled(!errors && !m_files.empty() && !m_writing);
    if (QPushButton* b = button(QStringLiteral("run"))) b->setEnabled(!errors && runs && !m_writing);
    if (QPushButton* b = button(QStringLiteral("defaults"))) b->setEnabled(!m_writing);
    const auto e = std::count_if(m_issues.begin(), m_issues.end(), [](const core::Issue& i) { return i.level == "error"; });
    const auto w = std::count_if(m_issues.begin(), m_issues.end(), [](const core::Issue& i) { return i.level == "warning"; });
    m_status->setText(QStringLiteral("%1 files · %2 errors · %3 warnings").arg(m_files.size()).arg(e).arg(w));
}

// ---- reading the window (tests, the host) --------------------------------------------------

int WizardWindow::pageOf(const std::string& sectionKey) const {
    const auto it = m_sectionPages.find(sectionKey);
    return it == m_sectionPages.end() ? -1 : it->second;
}

OptionForm* WizardWindow::form(const std::string& sectionKey) const {
    const auto it = m_forms.find(sectionKey);
    return it == m_forms.end() ? nullptr : it->second.data();
}

RecordEditor* WizardWindow::records(const std::string& sectionKey) const {
    const auto it = m_records.find(sectionKey);
    return it == m_records.end() ? nullptr : it->second.data();
}

forms::FieldWidget* WizardWindow::field(const std::string& sectionKey, const std::string& key) const {
    OptionForm* f = form(sectionKey);
    if (f == nullptr) {
        if (RecordEditor* r = records(sectionKey)) f = r->form();
    }
    if (f == nullptr) return nullptr;
    OptionEditor* e = f->editor(key);
    return e != nullptr ? e->fieldWidget() : nullptr;
}

InputFileField* WizardWindow::inputField(const std::string& port) const {
    const auto it = m_inputFields.find(port);
    return it == m_inputFields.end() ? nullptr : it->second.data();
}

QString WizardWindow::connectedText(const std::string& port) const {
    const auto it = m_connectedLabels.find(port);
    return it == m_connectedLabels.end() || !it->second ? QString() : it->second->text();
}

QString WizardWindow::outputsText() const { return m_outputsLabel != nullptr ? m_outputsLabel->text() : QString(); }

QString WizardWindow::checksTabText() const { return m_bottom->tabText(0); }

QString WizardWindow::previewFile() const { return m_previewCombo->currentData().toString(); }

QString WizardWindow::previewText() const { return m_preview->toPlainText(); }

void WizardWindow::showPreviewFile(const QString& name) {
    const int k = m_previewCombo->findData(name);
    if (k >= 0) m_previewCombo->setCurrentIndex(k);
}

QString WizardWindow::statusText() const { return m_status->text(); }

QString WizardWindow::stampText() const { return m_stampLabel != nullptr ? m_stampLabel->text() : QString(); }

QString WizardWindow::folderText() const { return m_folderText->text(); }

QPushButton* WizardWindow::button(const QString& which) const {
    const auto it = m_buttons.find(which);
    return it == m_buttons.end() ? nullptr : it->second;
}

void WizardWindow::setUrlOpener(UrlOpener opener) {
    m_opener = opener ? std::move(opener) : UrlOpener([](const QUrl& url) { return QDesktopServices::openUrl(url); });
}

// ---- the actions ---------------------------------------------------------------------------

void WizardWindow::focusField(const std::string& sectionKey, const std::string& key) {
    if (forms::FieldWidget* f = field(sectionKey, key)) {
        if (QWidget* e = f->editor()) e->setFocus(Qt::OtherFocusReason);
    }
}

void WizardWindow::activateIssue(int row) {
    QListWidgetItem* item = m_checks->item(row);
    if (item == nullptr) return;
    const QStringList keys = item->data(Qt::UserRole).toStringList();
    if (keys.isEmpty()) return;
    const std::string key = toStdString(keys.front());
    if (key.rfind("input:", 0) == 0) {
        m_pages->setCurrentIndex(0);
        if (InputFileField* f = inputField(key.substr(6))) f->editor()->setFocus(Qt::OtherFocusReason);
        return;
    }
    const std::size_t dot = key.find('.');
    if (dot != std::string::npos) {
        const std::string section = key.substr(0, dot);
        const std::size_t dot2 = key.find('.', dot + 1);
        const std::string index = key.substr(dot + 1, dot2 == std::string::npos ? std::string::npos : dot2 - dot - 1);
        const bool digits = !index.empty() && std::all_of(index.begin(), index.end(), [](char c) { return c >= '0' && c <= '9'; });
        if (digits && pageOf(section) >= 0) {
            m_pages->setCurrentIndex(pageOf(section));
            if (RecordEditor* r = records(section)) {
                r->select(std::stoi(index));
                if (dot2 != std::string::npos) focusField(section, key.substr(dot2 + 1));
            }
            return;
        }
    }
    for (const core::Section& section : m_type.sections) {
        const bool here = section.key == key ||
                          std::any_of(section.options.begin(), section.options.end(),
                                      [&](const core::Option& o) { return o.key == key; });
        if (here) {
            m_pages->setCurrentIndex(pageOf(section.key));
            if (!section.repeat) focusField(section.key, key);
            return;
        }
    }
}

void WizardWindow::resetDefaults() {
    if (node() == nullptr || m_writing) return;
    const core::StepType type = m_type;
    m_loading = true;
    document().edit("Script wizard: defaults of " + type.label, [this, &type](core::Project& p) {
        if (core::PlanNode* n = findNode(p.workflow, m_nodeId, m_standalone)) {
            core::Table fresh = type.defaults();
            const core::Table known = type.normalise({}, nullptr, [](const std::string&) {});
            for (const auto& [key, value] : n->settings) {  // settings of a later MDATK stay (PRJ-09)
                const bool ours = std::any_of(known.begin(), known.end(), [&](const auto& e) { return e.first == key; });
                if (!ours) fresh.emplace_back(key, value);
            }
            n->settings = std::move(fresh);
        }
    });
    m_loading = false;
    buildPages();  // MDATK: the pages anew (the first record selected)
    schedulePreview(0);
}

void WizardWindow::writeFiles(bool run) {
    if (m_writing || node() == nullptr) return;
    m_context->commitPendingEdits();
    PlanRequest r;
    try {
        r = request(false);
    } catch (const std::exception& e) {
        m_host.error(QStringLiteral("Could not write the files"), toQString(e.what()));
        return;
    }
    const fs::path project = m_host.projectPath();
    const core::PlanNode* n = findNode(r.project.workflow, m_nodeId, m_standalone);
    if (n == nullptr || !mayLookUp(stepTypes(), n->tool, n->settings)) {
        finishWrite(write(r, project, run), run);
        return;
    }
    // LUA-18: a step that may look compounds up on PubChem is written on the host's job thread
    m_writing = true;
    updateButtons();
    QPointer<WizardWindow> self(this);
    jobs::JobRunner& runner = m_host.jobs();
    auto finished = std::make_shared<QMetaObject::Connection>();
    *finished = connect(&runner, &jobs::JobRunner::finished, this, [this, finished](jobs::JobOutcome outcome) {
        disconnect(*finished);
        if (m_writing) {  // cancelled or failed (a result was handled already)
            m_writing = false;
            if (outcome == jobs::JobOutcome::Cancelled) m_status->setText(QStringLiteral("Cancelled"));
            updateButtons();
        }
    });
    const bool started = runner.start(
        QStringLiteral("Script wizard: writing %1").arg(toQString(m_type.label)),
        [r, project, run](const core::Reporter& reporter) mutable {
            WriteResult result;
            {
                const CancelBridge bridge(reporter);
                r.limits.cancel = bridge.flag();
                result = write(r, project, run);
            }
            reporter.checkCancel();
            return result;
        },
        [self, run](WriteResult result) {
            if (self) {
                self->m_writing = false;
                self->finishWrite(result, run);
            }
        });
    if (!started) {
        disconnect(*finished);
        m_writing = false;
        updateButtons();
    }
}

void WizardWindow::finishWrite(const WriteResult& result, bool run) {
    if (result.hadErrors) {
        schedulePreview(0);
        return;
    }
    if (!result.error.empty()) {
        m_host.error(QStringLiteral("Could not write the files"), toQString(result.error));
        schedulePreview(0);
        return;
    }
    const wf::WriteReport& report = result.report;
    const core::WorkflowParams& w = document().project().workflow;
    if (w.use_stamp && w.stamp.empty() && !report.newStamp.empty()) {
        // the plan's stamp is fixed by the first write (later writes keep the file names)
        try {
            document().set("workflow.stamp", core::Value(report.newStamp), "Script wizard: time stamp of the written files");
        } catch (const std::exception& e) {
            core::logWarning(std::string("script wizard: ") + e.what());
        }
    }
    if (!report.skipped.empty()) {
        QStringList reasons;
        for (const auto& [id, reason] : report.skipped) reasons.append(toQString(reason));
        m_host.error(QStringLiteral("Some files were not written"), reasons.join(QLatin1Char('\n')));
    }
    const QString folder = report.written.empty() ? QStringLiteral("-") : toQString(parentFolder(report.written.front()));
    m_host.appendLog(report.written.empty()
                         ? QStringLiteral("Wizard wrote no files")
                         : QStringLiteral("Wizard wrote %1 files to %2").arg(report.written.size()).arg(folder));
    m_status->setText(QStringLiteral("Wrote %1 files to %2").arg(report.written.size()).arg(folder));
    QStringList written;
    for (const std::string& p : report.written) written.append(toQString(p));
    emit filesWritten(written);
    schedulePreview(0);
    if (run && report.skipped.empty()) {
        tools::ScriptRunRequest scripts;
        scripts.jobs = result.jobs;
        scripts.separate = result.separate;
        scripts.withSeparate = result.withSeparate;
        m_host.runScripts(scripts, this);
    }
}

void WizardWindow::openFolder() {
    QString path = toQString(m_shown.folder);
    if (path.isEmpty() || !QFileInfo(path).isDir()) {
        path = toQString(m_shown.root);
    }
    if (path.isEmpty() || !QFileInfo(path).isDir()) {
        m_host.error(QStringLiteral("Nothing written yet"),
                     QStringLiteral("%1 does not exist yet; write the files first.").arg(QDir::toNativeSeparators(path)));
        return;
    }
    if (!m_opener(QUrl::fromLocalFile(path))) {  // 0.1.2: e.g. no file manager on this computer
        m_host.error(QStringLiteral("Could not open the directory"), QDir::toNativeSeparators(path));
    }
}

void WizardWindow::newStamp() {
    const core::WorkflowParams& w = document().project().workflow;
    const std::string current = !w.stamp.empty() ? w.stamp : m_shown.stamp;
    try {
        document().set("workflow.stamp", core::Value(wf::newStampAfter(core::clockNow(), current)), "New time stamp");
    } catch (const std::exception& e) {
        m_host.error(QStringLiteral("Could not set a new time stamp"), toQString(e.what()));
    }
}

void WizardWindow::chooseFolder() {
    forms::FileDialogRequest dialog;
    dialog.mode = forms::PathMode::Folder;
    dialog.title = QStringLiteral("Directory for generated steps");
    dialog.start = toQString(m_shown.root.empty() ? document().folder() : m_shown.root);
    const QStringList picked = forms::runFileDialog(this, dialog);
    if (picked.isEmpty()) return;
    try {
        document().set("workflow.out_dir", core::Value(toStdString(forms::pickedPathText(document(), picked.front()))),
                       "Set the directory of generated steps");
    } catch (const std::exception& e) {
        m_host.error(QStringLiteral("Could not set the directory"), toQString(e.what()));
    }
}

void WizardWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (!m_sized && m_split != nullptr) {  // MDATK: the pages 470 px high, Checks and Preview the rest
        m_sized = true;
        const int bottom = std::max(m_bottom->minimumSizeHint().height(), m_split->height() - 470);
        m_split->setSizes({m_split->height() - bottom, bottom});
    }
}

void WizardWindow::closeEvent(QCloseEvent* event) {
    m_context->commitPendingEdits();  // text typed and not stored yet is kept
    m_timer.stop();
    QWidget::closeEvent(event);
}

// ---- WizardWindows -------------------------------------------------------------------------

WizardWindows::~WizardWindows() {
    for (auto& [id, window] : m_windows) {
        delete window.data();
    }
}

WizardWindow* WizardWindows::find(const std::string& nodeId) const {
    const auto it = m_windows.find(nodeId);
    return it == m_windows.end() ? nullptr : it->second.data();
}

WizardWindow* WizardWindows::open(const std::string& nodeId) {
    QPointer<WizardWindow>& slot = m_windows[nodeId];
    if (!slot) {
        slot = new WizardWindow(m_host, nodeId, nullptr, m_generators);
    }
    slot->show();
    slot->raise();
    slot->activateWindow();
    return slot.data();
}

}  // namespace mdbridge::app::wizard
