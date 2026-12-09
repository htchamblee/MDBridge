// The Settings window's Clusters page (clusters_page.hpp): MDATK 0.1.4.1's mdatk/gui/clusterdialog.py in Qt.
#include "gui/settings/clusters_page.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <system_error>
#include <utility>

#include <QAbstractItemView>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include "gui/display_path.hpp"
#include "gui/forms/field_widgets.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/text.hpp"
#include "mdbridge/workflow/text.hpp"

namespace mdbridge::app::settings {

namespace fs = std::filesystem;
namespace clusters = workflow::clusters;

namespace {

// clusterdialog.py's tooltips (MDBridge where MDATK names itself, as the scripts do since B1)
const char* const kHeaderTip =
    "The lines every job script of this cluster starts with (after #!/bin/bash): the scheduler's directives (#SBATCH, "
    "#PBS, #BSUB or #$) and the commands every job needs (e.g. module purge). Load the programs under Modules instead: "
    "a job loads only those its step runs. Leave out the wall time and the queue: MDBridge adds them per job. "
    "{job_name}, {project}, {step} and {folder} are filled in, e.g. #SBATCH --output={job_name}.%j";
const char* const kModulesTip =
    "The commands that set up each program on this cluster, e.g. module load GCC/13.2.0 OpenMPI/4.1.6 "
    "Amber/24-NCCL-2.20.5-CUDA-12.4.1 (several separated by ';'). A job runs those of the programs its step uses "
    "only, after the header: an Amber MD step Amber's, an OpenMM step OpenMM's (and Amber's for cpptraj / sander "
    "when it needs them), a GROMACS step GROMACS's (and Amber's for the ParmEd / acpype conversion). Empty: the job "
    "relies on the header and the step's Environment.";
const char* const kGpuTip =
    "The GPU the header asks for, as part of the name pmemd gives the device (e.g. A100 for NVIDIA A100-SXM4-40GB): "
    "only earlier runs on it set the speed. Empty: any GPU.";
const char* const kQueuesTip =
    "The cluster's queues: a job goes into the shortest whose limit holds its estimated wall time (with the cushion); "
    "one longer than every limit is submitted as several jobs in a row (finished stages and segments are skipped). "
    "Directives: the lines that choose the queue, e.g. #SBATCH --partition=gpu (several separated by ';').";
const char* const kSpeedsTip =
    "Earlier runs: GPU, atoms, time step and seconds/ns from pmemd.cuda .out files, the OpenMM step's .out logs and "
    "NAMD logs (each engine apart). A job's speed is the median of the nearest runs in size on the profile's GPU, "
    "scaled by atoms and time step. Learn from runs reads any folder.";

QString qs(const std::string& text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }
std::string utf8(const QString& text) { return text.toStdString(); }
QString strip(const QString& text) { return qs(core::pythonStrip(utf8(text))); }
QString format(const core::Value& value, const char* spec) { return qs(workflow::text::format(value, spec)); }

constexpr int kHoursRole = Qt::UserRole;  // a queue's limit as a number
constexpr int kSourceRole = Qt::UserRole;
constexpr int kSpeedRole = Qt::UserRole + 1;

QLineEdit* lineEdit(QWidget* parent, const char* name, const QString& placeholder, const QString& tip) {
    auto* edit = new QLineEdit(parent);
    edit->setObjectName(QString::fromLatin1(name));
    edit->setPlaceholderText(placeholder);
    edit->setToolTip(tip);
    return edit;
}

QPushButton* button(QWidget* parent, const char* name, const QString& text, const QString& tip = {}) {
    auto* b = new QPushButton(text, parent);
    b->setObjectName(QString::fromLatin1(name));
    if (!tip.isEmpty()) b->setToolTip(tip);
    return b;
}

QTableWidgetItem* readOnly(const QString& text) {
    auto* item = new QTableWidgetItem(text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

}  // namespace

// The queue cells' editors: what a cell still being edited holds is stored on commitOpenEditors() (Save, another
// profile, closing the window: MDATK 0.1.0's keep_edit_on_leave), as Qt stores it when the cell loses the focus.
class CellDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        QWidget* editor = QStyledItemDelegate::createEditor(parent, option, index);
        m_open.emplace_back(editor);
        return editor;
    }
    void destroyEditor(QWidget* editor, const QModelIndex& index) const override {
        std::erase_if(m_open, [editor](const QPointer<QWidget>& w) { return w.isNull() || w.data() == editor; });
        QStyledItemDelegate::destroyEditor(editor, index);
    }
    void commitOpenEditors() {
        const auto open = m_open;
        for (const QPointer<QWidget>& editor : open) {
            if (editor) emit commitData(editor);
        }
    }

private:
    mutable std::vector<QPointer<QWidget>> m_open;
};

ClustersPage::ClustersPage(fs::path path, SettingsLog log, QWidget* parent)
    : SettingsPage(parent), m_path(std::move(path)), m_log(std::move(log)) {
    m_file = clusters::readProfiles(m_path);

    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    // left: the profiles
    auto* left = new QVBoxLayout;
    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("clusters.profiles"));
    m_list->setAccessibleName(tr("Cluster profiles"));
    m_list->setMinimumWidth(160);
    m_list->setMaximumWidth(260);
    left->addWidget(m_list, 1);
    auto* listButtons = new QHBoxLayout;
    QPushButton* newButton = button(this, "clusters.new", tr("New"), tr("A new profile (a Slurm starting point)"));
    QPushButton* duplicateButton = button(this, "clusters.duplicate", tr("Duplicate"), tr("A copy of this profile, e.g. a similar cluster"));
    QPushButton* deleteButton = button(this, "clusters.delete", tr("Delete"), tr("Delete this profile"));
    connect(newButton, &QPushButton::clicked, this, &ClustersPage::newProfile);
    connect(duplicateButton, &QPushButton::clicked, this, &ClustersPage::duplicate);
    connect(deleteButton, &QPushButton::clicked, this, &ClustersPage::deleteProfile);
    listButtons->addWidget(newButton);
    listButtons->addWidget(duplicateButton);
    listButtons->addWidget(deleteButton);
    left->addLayout(listButtons);
    auto* kept = new QLabel(tr("Kept in %1, for every project.").arg(gui::displayPath(target())), this);
    kept->setObjectName(QStringLiteral("clusters.kept"));
    kept->setWordWrap(true);
    kept->setTextInteractionFlags(Qt::TextSelectableByMouse);
    kept->setMaximumWidth(260);
    left->addWidget(kept);
    outer->addLayout(left);

    // right: the selected profile
    auto* right = new QVBoxLayout;
    m_editor = new QWidget(this);
    m_editor->setObjectName(QStringLiteral("clusters.editor"));
    auto* editorLayout = new QVBoxLayout(m_editor);
    editorLayout->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    m_name = lineEdit(m_editor, "clusters.name", tr("e.g. Grace"), tr("The name a step's Cluster profile option gives"));
    m_gpu = lineEdit(m_editor, "clusters.gpu", tr("e.g. A100"), tr(kGpuTip));
    m_cushion = new QDoubleSpinBox(m_editor);
    m_cushion->setObjectName(QStringLiteral("clusters.cushion"));
    m_cushion->setRange(clusters::kCushionMin, clusters::kCushionMax);
    m_cushion->setDecimals(0);
    m_cushion->setSingleStep(1.0);
    m_cushion->setKeyboardTracking(false);  // a number being typed is taken when entered, or by store()
    m_cushion->setToolTip(tr("Added to every estimated wall time (1-20%)"));
    m_timeDirective = lineEdit(m_editor, "clusters.time_directive", tr("from the scheduler, e.g. #SBATCH --time={time}"),
                               tr("How the job asks for its wall time; empty: the scheduler's ({time} HH:MM:SS, "
                                  "{hhmm}, {minutes})"));
    m_submit = lineEdit(m_editor, "clusters.submit", tr("from the scheduler, e.g. sbatch --job-name={name} {file}"),
                        tr("How the plan's submit script submits a job ({name} job name, {file} job file); empty: from "
                           "the header's directives"));
    form->addRow(tr("Name"), m_name);
    form->addRow(tr("GPU"), m_gpu);
    form->addRow(tr("Cushion (%)"), m_cushion);
    form->addRow(tr("Wall-time line"), m_timeDirective);
    form->addRow(tr("Submit command"), m_submit);
    editorLayout->addLayout(form);

    // the job header, the module lines and the queues share one place (tabs): the page fits a small screen
    m_tabs = new QTabWidget(m_editor);
    m_tabs->setObjectName(QStringLiteral("clusters.tabs"));
    m_header = new QPlainTextEdit(m_tabs);
    m_header->setObjectName(QStringLiteral("clusters.header"));
    m_header->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_header->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_header->setToolTip(tr(kHeaderTip));
    m_header->setMinimumHeight(70);
    m_tabs->addTab(m_header, tr("Job header"));

    auto* modules = new QWidget(m_tabs);
    modules->setObjectName(QStringLiteral("clusters.modules"));
    auto* modulesLayout = new QVBoxLayout(modules);
    auto* modulesHint = new QLabel(tr("Loaded by the jobs of the steps that use them, after the header."), modules);
    modulesHint->setWordWrap(true);
    modulesLayout->addWidget(modulesHint);
    auto* modulesForm = new QFormLayout;
    for (const clusters::ModuleFamily& family : clusters::kModules) {
        const QString key = QString::fromLatin1(family.key.data(), static_cast<qsizetype>(family.key.size()));
        const QString label = QString::fromUtf8(family.label.data(), static_cast<qsizetype>(family.label.size()));
        const QString what = QString::fromUtf8(family.what.data(), static_cast<qsizetype>(family.what.size()));
        QLineEdit* edit = lineEdit(modules, "", tr("e.g. module load ..."), tr(kModulesTip) + " (" + label + ": " + what + ")");
        edit->setObjectName(QStringLiteral("clusters.module_") + key);
        modulesForm->addRow(label, edit);
        m_modules.emplace_back(key, edit);
        connect(edit, &QLineEdit::textChanged, this, &ClustersPage::changed);
    }
    modulesLayout->addLayout(modulesForm);
    modulesLayout->addStretch(1);
    m_tabs->addTab(modules, tr("Modules"));

    auto* queues = new QWidget(m_tabs);
    auto* queuesLayout = new QVBoxLayout(queues);
    m_queues = new QTableWidget(0, 3, queues);
    m_queues->setObjectName(QStringLiteral("clusters.queues"));
    m_queues->setHorizontalHeaderLabels({tr("Queue"), tr("Max hours"), tr("Directives")});
    m_queues->horizontalHeader()->setStretchLastSection(true);
    m_queues->verticalHeader()->hide();
    m_queues->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_queues->setSelectionMode(QAbstractItemView::SingleSelection);
    m_queues->setToolTip(tr(kQueuesTip));
    m_queues->setMinimumHeight(90);
    m_queueCells = new CellDelegate(m_queues);
    m_queues->setItemDelegate(m_queueCells);
    connect(m_queues, &QTableWidget::itemChanged, this, &ClustersPage::queueEdited);
    queuesLayout->addWidget(m_queues, 1);
    auto* queueButtons = new QHBoxLayout;
    QPushButton* addQueueButton = button(queues, "clusters.add_queue", tr("Add queue"));
    QPushButton* removeQueueButton = button(queues, "clusters.remove_queue", tr("Remove queue"));
    connect(addQueueButton, &QPushButton::clicked, this, &ClustersPage::addQueue);
    connect(removeQueueButton, &QPushButton::clicked, this, &ClustersPage::removeQueue);
    queueButtons->addWidget(addQueueButton);
    queueButtons->addWidget(removeQueueButton);
    queueButtons->addStretch(1);
    queuesLayout->addLayout(queueButtons);
    m_tabs->addTab(queues, tr("Queues"));
    editorLayout->addWidget(m_tabs, 1);

    auto* speedsBox = new QGroupBox(tr("Run speeds"), m_editor);
    auto* speedsLayout = new QVBoxLayout(speedsBox);
    m_speeds = new QTableWidget(0, 6, speedsBox);
    m_speeds->setObjectName(QStringLiteral("clusters.speeds"));
    m_speeds->setHorizontalHeaderLabels({tr("Date"), tr("GPU"), tr("Atoms"), tr("dt (ps)"), tr("s/ns"), tr("File")});
    m_speeds->horizontalHeader()->setStretchLastSection(true);
    m_speeds->verticalHeader()->hide();
    m_speeds->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_speeds->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_speeds->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_speeds->setTextElideMode(Qt::ElideLeft);
    m_speeds->setToolTip(tr(kSpeedsTip));
    m_speeds->setMinimumHeight(70);
    speedsLayout->addWidget(m_speeds, 1);
    auto* speedButtons = new QHBoxLayout;
    QPushButton* learnButton = button(speedsBox, "clusters.learn", tr("Learn from runs…"),
                                      tr("Read the speeds of the finished pmemd.cuda, OpenMM and NAMD GPU runs (.out / "
                                         ".log) in a folder"));
    QPushButton* removeSpeedsButton = button(speedsBox, "clusters.remove_speeds", tr("Remove"), tr("Forget the selected runs"));
    connect(learnButton, &QPushButton::clicked, this, [this] { learnFromFolder(); });
    connect(removeSpeedsButton, &QPushButton::clicked, this, &ClustersPage::removeSpeeds);
    speedButtons->addWidget(learnButton);
    speedButtons->addWidget(removeSpeedsButton);
    m_speedNote = new QLabel(speedsBox);
    m_speedNote->setObjectName(QStringLiteral("clusters.speed_note"));
    speedButtons->addWidget(m_speedNote, 1);
    speedsLayout->addLayout(speedButtons);
    editorLayout->addWidget(speedsBox, 1);
    right->addWidget(m_editor, 1);

    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("clusters.status"));
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    right->addWidget(m_status);
    outer->addLayout(right, 1);

    for (QLineEdit* edit : {m_name, m_gpu, m_timeDirective, m_submit}) {
        connect(edit, &QLineEdit::textChanged, this, &ClustersPage::changed);
    }
    connect(m_cushion, &QDoubleSpinBox::valueChanged, this, &ClustersPage::changed);
    connect(m_header, &QPlainTextEdit::textChanged, this, &ClustersPage::changed);
    connect(m_list, &QListWidget::currentRowChanged, this, &ClustersPage::onRow);

    fillList();
    if (!m_file.profiles.empty()) m_list->setCurrentRow(0);
    loadCurrent();
    sensitive();
    if (!m_file.unreadable.empty()) {
        fs::path backup = target();
        backup += ".unreadable";
        m_status->setText(tr("Could not read %1: %2. Its profiles are not shown; saving keeps the file as %3.")
                              .arg(gui::displayPath(target()), qs(m_file.unreadable), gui::displayPath(backup.filename())));
    }
}

fs::path ClustersPage::target() const { return m_path.empty() ? clusters::profilesPath() : m_path; }

QString ClustersPage::statusText() const { return m_status->text(); }

QLineEdit* ClustersPage::moduleEdit(const QString& key) const {
    for (const auto& [k, edit] : m_modules) {
        if (k == key) return edit;
    }
    return nullptr;
}

// ------------------------------------------------------------ list

void ClustersPage::fillList() {
    const QSignalBlocker block(m_list);
    m_list->clear();
    for (const clusters::Profile& p : m_file.profiles) m_list->addItem(p.name.empty() ? tr("(no name)") : qs(p.name));
}

void ClustersPage::onRow(int row) {
    storeCurrent();
    m_current = row >= 0 && row < static_cast<int>(m_file.profiles.size()) ? std::optional<int>(row) : std::nullopt;
    loadCurrent();
    sensitive();
}

void ClustersPage::select(int index) {
    fillList();
    m_current.reset();
    if (index >= 0 && index < m_list->count()) {
        m_list->setCurrentRow(index);  // onRow loads it
    } else {
        loadCurrent();
        sensitive();
    }
}

void ClustersPage::sensitive() { m_editor->setEnabled(m_current.has_value()); }

void ClustersPage::newProfile() {
    storeCurrent();
    clusters::Profile p = clusters::graceExample();
    p.name = utf8(unique(QStringLiteral("New cluster")));
    m_file.profiles.push_back(std::move(p));
    m_dirty = true;
    select(static_cast<int>(m_file.profiles.size()) - 1);
}

void ClustersPage::duplicate() {
    if (!m_current) return;
    storeCurrent();
    const int at = *m_current;
    clusters::Profile p = m_file.profiles[static_cast<std::size_t>(at)];
    p.name = utf8(unique(qs(p.name) + QStringLiteral(" copy")));
    m_file.profiles.insert(m_file.profiles.begin() + at + 1, std::move(p));
    m_dirty = true;
    select(at + 1);
}

void ClustersPage::deleteProfile() {
    if (!m_current) return;
    const int at = *m_current;
    m_file.profiles.erase(m_file.profiles.begin() + at);
    m_current.reset();
    m_dirty = true;
    select(std::min(at, static_cast<int>(m_file.profiles.size()) - 1));
}

QString ClustersPage::unique(const QString& name) const {
    std::set<std::string> names;
    for (const clusters::Profile& p : m_file.profiles) names.insert(p.name);
    QString out = name;
    for (int k = 2; names.count(utf8(out)); ++k) out = name + QStringLiteral(" %1").arg(k);
    return out;
}

// ------------------------------------------------------------ editor

void ClustersPage::changed() {
    if (!m_loading) m_dirty = true;
}

void ClustersPage::appendQueue(const clusters::Queue& q) {
    const int row = m_queues->rowCount();
    m_queues->insertRow(row);
    m_queues->setItem(row, 0, new QTableWidgetItem(qs(q.name)));
    auto* hours = new QTableWidgetItem(format(core::Value(q.maxHours), "g"));
    hours->setData(kHoursRole, q.maxHours);
    m_queues->setItem(row, 1, hours);
    QString directives = qs(q.directives);
    directives.replace(QLatin1Char('\n'), QStringLiteral("; "));
    m_queues->setItem(row, 2, new QTableWidgetItem(directives));
    m_queueExtras.push_back(q.extra);
}

void ClustersPage::loadCurrent() {
    const bool wasLoading = m_loading;
    m_loading = true;
    const clusters::Profile empty;
    const clusters::Profile& p = m_current ? m_file.profiles[static_cast<std::size_t>(*m_current)] : empty;
    m_name->setText(qs(p.name));
    m_gpu->setText(qs(p.gpu));
    m_cushion->setValue(p.cushion);
    m_timeDirective->setText(qs(p.timeDirective));
    m_submit->setText(qs(p.submit));
    m_header->setPlainText(qs(p.header));
    for (const auto& [key, edit] : m_modules) {
        const std::string* text = p.module(utf8(key));
        edit->setText(text ? qs(*text) : QString());
    }
    m_queues->setRowCount(0);
    m_queueExtras.clear();
    if (m_current) {
        for (const clusters::Queue& q : p.queues) appendQueue(q);
    }
    fillSpeeds(p);
    m_loading = wasLoading;
}

void ClustersPage::fillSpeeds(const clusters::Profile& p) {
    m_speeds->setRowCount(0);
    for (const clusters::Benchmark& b : p.benchmarks) {
        const int row = m_speeds->rowCount();
        m_speeds->insertRow(row);
        const std::string_view label = clusters::engineLabel(b.engine);
        const QString gpu = label.empty() ? qs(b.gpu) : qs(b.gpu + " (" + std::string(label) + ")");
        auto* when = readOnly(qs(b.when));
        when->setData(kSourceRole, qs(b.source));
        when->setData(kSpeedRole, b.sPerNs);
        m_speeds->setItem(row, 0, when);
        m_speeds->setItem(row, 1, readOnly(gpu));
        m_speeds->setItem(row, 2, readOnly(format(core::Value(b.atoms), ",")));
        m_speeds->setItem(row, 3, readOnly(format(core::Value(b.dt), "g")));
        m_speeds->setItem(row, 4, readOnly(format(core::Value(b.sPerNs), ".1f")));
        auto* source = readOnly(qs(b.source));
        source->setToolTip(qs(b.source));
        m_speeds->setItem(row, 5, source);
    }
    for (int column = 0; column < 5; ++column) m_speeds->resizeColumnToContents(column);
    m_speedNote->setText(p.benchmarks.empty() ? tr("none yet")
                                              : tr("%1 on its GPU, %2 in all").arg(p.speeds().size()).arg(p.benchmarks.size()));
}

void ClustersPage::commitQueueEditor() { m_queueCells->commitOpenEditors(); }

void ClustersPage::queueEdited(QTableWidgetItem* item) {
    if (m_loading) return;
    if (item->column() == 1) {  // a limit: a number above zero, else the cell keeps its value (MDATK)
        const std::optional<double> value = core::tryPythonFloat(utf8(item->text()));
        const double previous = item->data(kHoursRole).toDouble();
        m_loading = true;
        if (value && std::isfinite(*value) && *value > 0) {
            item->setData(kHoursRole, *value);
            item->setText(format(core::Value(*value), "g"));
        } else {
            item->setText(format(core::Value(previous), "g"));
        }
        m_loading = false;
        if (!value || !std::isfinite(*value) || *value <= 0) return;
    }
    m_dirty = true;
}

void ClustersPage::storeCurrent() {
    if (!m_current || *m_current >= static_cast<int>(m_file.profiles.size())) return;
    commitQueueEditor();  // a queue cell still being edited
    m_cushion->interpretText();  // a number typed and not yet entered (closing the window moves no focus)
    clusters::Profile& p = m_file.profiles[static_cast<std::size_t>(*m_current)];
    const std::string oldName = p.name;
    p.name = utf8(strip(m_name->text()));
    p.gpu = utf8(strip(m_gpu->text()));
    p.cushion = clusters::clampCushion(m_cushion->value());
    p.timeDirective = utf8(strip(m_timeDirective->text()));
    p.submit = utf8(strip(m_submit->text()));
    p.header = core::pythonRstrip(utf8(m_header->toPlainText()));
    for (const auto& [key, edit] : m_modules) {
        if (std::string* text = p.module(utf8(key))) *text = utf8(strip(edit->text()));
    }
    p.queues.clear();
    for (int row = 0; row < m_queues->rowCount(); ++row) {
        const QTableWidgetItem* name = m_queues->item(row, 0);
        const QTableWidgetItem* hours = m_queues->item(row, 1);
        const QTableWidgetItem* directives = m_queues->item(row, 2);
        if (!name || strip(name->text()).isEmpty()) continue;
        clusters::Queue q;
        q.name = utf8(strip(name->text()));
        q.maxHours = hours ? hours->data(kHoursRole).toDouble() : 48.0;
        QStringList lines;
        for (const QString& part : (directives ? directives->text() : QString()).split(QLatin1Char(';'))) {
            if (!strip(part).isEmpty()) lines << strip(part);
        }
        q.directives = utf8(lines.join(QLatin1Char('\n')));
        if (static_cast<std::size_t>(row) < m_queueExtras.size()) q.extra = m_queueExtras[static_cast<std::size_t>(row)];
        p.queues.push_back(std::move(q));
    }
    if (p.name != oldName) {
        if (QListWidgetItem* item = m_list->item(*m_current)) item->setText(p.name.empty() ? tr("(no name)") : qs(p.name));
    }
}

void ClustersPage::addQueue() {
    appendQueue(clusters::Queue{"queue", 48.0, "", {}});
    m_dirty = true;
}

void ClustersPage::removeQueue() {
    const int row = m_queues->currentRow();
    if (row < 0 || m_queues->selectionModel()->selectedRows().isEmpty()) return;
    m_queues->removeRow(row);
    if (static_cast<std::size_t>(row) < m_queueExtras.size()) m_queueExtras.erase(m_queueExtras.begin() + row);
    m_dirty = true;
}

void ClustersPage::removeSpeeds() {
    if (!m_current) return;
    std::set<std::pair<std::string, double>> drop;
    for (const QModelIndex& index : m_speeds->selectionModel()->selectedRows()) {
        const QTableWidgetItem* item = m_speeds->item(index.row(), 0);
        drop.emplace(utf8(item->data(kSourceRole).toString()), item->data(kSpeedRole).toDouble());
    }
    clusters::Profile& p = m_file.profiles[static_cast<std::size_t>(*m_current)];
    std::erase_if(p.benchmarks, [&](const clusters::Benchmark& b) { return drop.count({b.source, b.sPerNs}) > 0; });
    m_dirty = true;
    fillSpeeds(p);
}

std::vector<clusters::Benchmark> ClustersPage::learnFromFolder(const QString& folder) {
    if (!m_current) return {};
    QString chosen = folder;
    if (chosen.isEmpty()) {
        forms::FileDialogRequest request;
        request.mode = forms::PathMode::Folder;
        request.title = tr("Learn run speeds from a folder");
        const QStringList picked = forms::runFileDialog(this, request);
        if (picked.isEmpty() || picked.front().isEmpty()) return {};
        chosen = picked.front();
    }
    storeCurrent();
    clusters::Profile& p = m_file.profiles[static_cast<std::size_t>(*m_current)];
    std::vector<clusters::Benchmark> added = clusters::learn(p, {core::pathFromUtf8(utf8(chosen))});
    m_dirty = m_dirty || !added.empty();
    fillSpeeds(p);
    m_status->setText(tr("%1 run speed(s) from %2").arg(added.size()).arg(gui::displayPath(chosen)) +
                      (added.empty() ? tr(" (finished pmemd.cuda, OpenMM and NAMD GPU runs only)") : QString()));
    return added;
}

// ------------------------------------------------------------ saving

QStringList ClustersPage::problems() const {
    QStringList out;
    std::vector<std::string> names;
    for (const clusters::Profile& p : m_file.profiles) names.push_back(p.name);
    if (std::any_of(names.begin(), names.end(), [](const std::string& n) { return n.empty(); })) {
        out << tr("a profile has no name");
    }
    std::set<std::string> twice;
    for (const std::string& n : names) {
        if (!n.empty() && std::count(names.begin(), names.end(), n) > 1) twice.insert(n);
    }
    if (!twice.empty()) {
        QStringList listed;
        for (const std::string& n : twice) listed << qs(n);
        out << tr("names used twice: %1").arg(listed.join(QStringLiteral(", ")));
    }
    for (const clusters::Profile& p : m_file.profiles) {
        if (p.queues.empty()) out << tr("%1: no queue").arg(qs(p.name));
    }
    return out;
}

bool ClustersPage::save() {
    storeCurrent();
    const QStringList bad = problems();
    if (!bad.isEmpty()) {
        m_status->setText(tr("Not saved: %1").arg(bad.join(QStringLiteral("; "))));
        return false;
    }
    QString kept;
    const fs::path file = target();
    try {
        std::error_code ec;
        if (!m_file.unreadable.empty() && fs::exists(file, ec)) {  // never replaced unseen: it may hold profiles
            fs::path backup = file;
            backup += ".unreadable";
            fs::rename(file, backup);
            kept = tr("; the file that could not be read is kept as %1").arg(gui::displayPath(backup));
        }
        m_file.unreadable.clear();
        clusters::saveProfiles(m_file, file);
    } catch (const fs::filesystem_error& error) {
        m_status->setText(tr("Not saved: %1").arg(qs(core::pythonOsErrorText(error))));
        return false;
    }
    m_dirty = false;
    m_status->setText(tr("Saved %1 profile(s)").arg(m_file.profiles.size()) + kept);
    if (m_log) {
        QStringList names;
        for (const clusters::Profile& p : m_file.profiles) names << qs(p.name);
        m_log(tr("Cluster profiles saved: %1").arg(names.isEmpty() ? tr("none") : names.join(QStringLiteral(", "))));
    }
    return true;
}

}  // namespace mdbridge::app::settings
