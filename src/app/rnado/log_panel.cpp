#include "rnado/log_panel.hpp"

#include <algorithm>
#include <mutex>
#include <utility>

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QEvent>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMetaObject>
#include <QPalette>
#include <QPlainTextEdit>
#include <QSaveFile>
#include <QScrollBar>
#include <QStringList>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QThread>
#include <QToolButton>
#include <QVBoxLayout>

#include "mdbridge/render/text_qt.hpp"

namespace mdbridge::app::rnado {

namespace {

constexpr int kNoStep = -1;  // the key of a planner message's skipped lines

QString stepText(int step) { return QStringLiteral("%1").arg(step, 2, 10, QLatin1Char('0')); }

// "[03] " at the start: its length, and the step (0.1.2 _MARK: two or more digits)
bool asciiDigit(QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); }

int markLength(const QString& line, int& step) {
    if (!line.startsWith(QLatin1Char('['))) return 0;
    qsizetype k = 1;
    while (k < line.size() && asciiDigit(line[k])) ++k;
    if (k - 1 < 2 || k + 1 >= line.size() || line[k] != QLatin1Char(']') || line[k + 1] != QLatin1Char(' ')) return 0;
    bool ok = false;
    step = line.mid(1, k - 1).toInt(&ok);
    return ok ? static_cast<int>(k + 2) : 0;
}

// "==== step NN:" at the start: the step (0.1.2 _STATUS)
std::optional<int> statusStep(const QString& text) {
    static const QString head = QStringLiteral("==== step ");
    if (!text.startsWith(head)) return std::nullopt;
    qsizetype k = head.size();
    const qsizetype from = k;
    while (k < text.size() && asciiDigit(text[k])) ++k;
    if (k == from || k >= text.size() || text[k] != QLatin1Char(':')) return std::nullopt;
    bool ok = false;
    const int step = text.mid(from, k - from).toInt(&ok);
    return ok ? std::optional<int>(step) : std::nullopt;
}

QStringList splitLines(const QString& text) {
    QStringList parts = text.split(QLatin1Char('\n'));
    if (parts.size() > 1 && parts.back().isEmpty()) parts.removeLast();  // "line\n" is one line
    for (QString& part : parts) {
        if (part.endsWith(QLatin1Char('\r'))) part.chop(1);
    }
    return parts;
}

}  // namespace

// Lines waiting for the next flush, shared with the threads that feed them.
struct OutputLogPanel::Queue {
    std::mutex mutex;
    OutputLogPanel* panel = nullptr;  // cleared when the panel goes
    std::vector<Line> pending;
    std::map<int, long long> skipped;  // step (kNoStep: messages) -> queued lines dropped since the last flush
    bool scheduled = false;

    void push(std::vector<Line> lines) {
        const std::lock_guard<std::mutex> lock(mutex);
        if (!panel) return;
        for (Line& line : lines) pending.push_back(std::move(line));
        // dropped in chunks, so the work per line stays constant however fast lines come
        if (pending.size() > static_cast<std::size_t>(2 * MaxBatch)) dropOldest(pending.size() - static_cast<std::size_t>(MaxBatch));
        if (!scheduled) {
            scheduled = true;
            OutputLogPanel* target = panel;
            if (QThread::currentThread() == target->thread()) {
                target->m_timer.start();
            } else {
                QMetaObject::invokeMethod(target, [target] { target->m_timer.start(); }, Qt::QueuedConnection);
            }
        }
    }

    void dropOldest(std::size_t n) {  // the lock is held
        for (std::size_t k = 0; k < n; ++k) ++skipped[pending[k].step.value_or(kNoStep)];
        pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(n));
    }
};

OutputLogPanel::Line OutputLogPanel::scriptLine(const QString& line, bool isStderr) {
    Line out;
    out.kind = isStderr ? Kind::Stderr : Kind::Out;
    out.text = line;
    int step = 0;
    if (const int length = markLength(line, step); length > 0) {
        out.mark = line.left(length);
        out.step = step;
        out.text = line.mid(length);
    }
    if (const std::optional<int> status = statusStep(out.text)) {
        out.kind = Kind::Status;
        out.step = status;
    }
    return out;
}

OutputLogPanel::OutputLogPanel(QWidget* parent) : QWidget(parent), m_queue(std::make_shared<Queue>()) {
    setObjectName(QStringLiteral("output"));
    m_queue->panel = this;
    m_timer.setSingleShot(true);
    m_timer.setInterval(FlushMs);
    connect(&m_timer, &QTimer::timeout, this, &OutputLogPanel::flush);

    const auto makeAction = [this](const char* name, const QString& text, const QString& tip, bool checkable) {
        auto* a = new QAction(text, this);
        a->setObjectName(QStringLiteral("output.") + QString::fromLatin1(name));
        a->setToolTip(tip);
        a->setCheckable(checkable);
        return a;
    };
    m_fold = makeAction("fold", tr("Show the output log"), tr("Show or hide the output log (Ctrl+L)"), true);
    m_fold->setChecked(true);
    m_fold->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_L));
    m_fold->setShortcutContext(Qt::WindowShortcut);
    m_stored = makeAction("last_run", tr("Last run"),
                          tr("Show the stored log of the selected step's last run (from the project's step log) "
                             "instead of the live output"),
                          true);
    m_stored->setEnabled(false);
    m_follow = makeAction("follow", tr("Follow"), tr("Follow new lines (auto-scroll)"), true);
    m_follow->setChecked(true);
    m_copy = makeAction("copy", tr("Copy"), tr("Copy the lines shown"), false);
    m_save = makeAction("save", tr("Save…"), tr("Save the lines shown as a text file"), false);
    m_clear = makeAction("clear", tr("Clear"), tr("Clear the output"), false);

    auto* header = new QHBoxLayout;
    header->setContentsMargins(4, 3, 4, 3);
    header->setSpacing(4);
    auto* foldButton = new QToolButton(this);
    foldButton->setObjectName(QStringLiteral("output.fold_button"));
    foldButton->setDefaultAction(m_fold);
    foldButton->setArrowType(Qt::DownArrow);
    foldButton->setAutoRaise(true);
    foldButton->setAccessibleName(tr("Show or hide the output log"));
    header->addWidget(foldButton);
    auto* title = new QLabel(tr("<b>Output</b>"), this);
    header->addWidget(title);
    m_subtitle = new QLabel(this);
    m_subtitle->setObjectName(QStringLiteral("output.subtitle"));
    m_subtitle->setEnabled(false);  // a hint
    header->addWidget(m_subtitle, 1);
    auto* stepLabel = new QLabel(tr("Step"), this);
    header->addWidget(stepLabel);
    m_stepBox = new QComboBox(this);
    m_stepBox->setObjectName(QStringLiteral("output.step"));
    m_stepBox->setToolTip(tr("Show the lines of one step only"));
    m_stepBox->setAccessibleName(tr("Step"));
    m_stepBox->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_stepBox->setMinimumContentsLength(18);
    m_stepBox->addItem(tr("All steps"), QString());
    stepLabel->setBuddy(m_stepBox);
    header->addWidget(m_stepBox);
    for (QAction* action : {m_stored, m_follow, m_copy, m_save, m_clear}) {
        auto* button = new QToolButton(this);
        button->setObjectName(action->objectName() + QStringLiteral("_button"));
        button->setDefaultAction(action);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        button->setFocusPolicy(Qt::TabFocus);
        header->addWidget(button);
    }

    m_view = new QPlainTextEdit(this);
    m_view->setObjectName(QStringLiteral("output.text"));
    m_view->setReadOnly(true);
    m_view->setUndoRedoEnabled(false);
    m_view->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_view->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_view->setFont(render::interfaceFixedFont(QApplication::font().pointSizeF()));
    m_view->setMinimumHeight(60);
    m_view->setAccessibleName(tr("Output log"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(header);
    layout->addWidget(m_view, 1);

    connect(m_fold, &QAction::toggled, this, [this, foldButton](bool on) {
        foldButton->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
        m_view->setVisible(on);
        emit expandedChanged(on);
    });
    connect(m_stored, &QAction::toggled, this, [this](bool) { refill(); });
    connect(m_follow, &QAction::toggled, this, [this](bool on) {
        if (on) scrollToEnd();
    });
    connect(m_copy, &QAction::triggered, this, &OutputLogPanel::copy);
    connect(m_save, &QAction::triggered, this, [this] { saveAs(); });
    connect(m_clear, &QAction::triggered, this, &OutputLogPanel::clear);
    connect(m_stepBox, &QComboBox::currentIndexChanged, this, [this](int) {
        if (m_updating) return;
        const QString id = m_stepBox->currentData().toString();
        m_filter = id.isEmpty() ? std::nullopt : std::optional<int>(id.toInt());
        refill();
    });
    updateFormats();
    updateSubtitle();
}

OutputLogPanel::~OutputLogPanel() {
    const std::lock_guard<std::mutex> lock(m_queue->mutex);
    m_queue->panel = nullptr;
    m_queue->pending.clear();
}

// ---- input (any thread) ------------------------------------------------------------------------------

void OutputLogPanel::feed(const QString& text, std::optional<int> step) {
    std::vector<Line> lines;
    for (QString& part : splitLines(text)) lines.push_back(Line{step, Kind::Info, QString(), std::move(part)});
    m_queue->push(std::move(lines));
}

void OutputLogPanel::feedScript(const QString& line, bool isStderr) {
    std::vector<Line> lines;
    for (const QString& part : splitLines(line)) lines.push_back(scriptLine(part, isStderr));
    m_queue->push(std::move(lines));
}

std::function<void(const QString&)> OutputLogPanel::sink() const {
    return [queue = m_queue](const QString& text) {
        std::vector<Line> lines;
        for (QString& part : splitLines(text)) lines.push_back(Line{std::nullopt, Kind::Info, QString(), std::move(part)});
        queue->push(std::move(lines));
    };
}

std::function<void(const QString&)> OutputLogPanel::scriptSink(bool isStderr) const {
    return [queue = m_queue, isStderr](const QString& text) {
        std::vector<Line> lines;
        for (const QString& part : splitLines(text)) lines.push_back(scriptLine(part, isStderr));
        queue->push(std::move(lines));
    };
}

// ---- the batches -----------------------------------------------------------------------------------

void OutputLogPanel::flush() {
    std::vector<Line> pending;
    std::map<int, long long> skipped;
    {
        const std::lock_guard<std::mutex> lock(m_queue->mutex);
        if (m_queue->pending.size() > static_cast<std::size_t>(MaxBatch)) {
            m_queue->dropOldest(m_queue->pending.size() - static_cast<std::size_t>(MaxBatch));
        }
        pending.swap(m_queue->pending);
        skipped.swap(m_queue->skipped);
        m_queue->scheduled = false;
    }
    m_timer.stop();
    if (!pending.empty() || !skipped.empty()) showBatch(std::move(pending), std::move(skipped));
}

void OutputLogPanel::showBatch(std::vector<Line> pending, std::map<int, long long> skipped) {
    // a note per step, before the lines (0.1.2: no "see the step log", it keeps only a script's end)
    std::vector<Line> batch;
    for (const auto& [step, n] : skipped) {
        Line note;
        note.kind = Kind::Info;
        if (step != kNoStep) {
            note.step = step;
            note.mark = QStringLiteral("[%1] ").arg(stepText(step));
        }
        note.text = tr("… %1 line(s) not shown: they came faster than the log can show them").arg(n);
        batch.push_back(std::move(note));
    }
    for (Line& line : pending) batch.push_back(std::move(line));
    const bool live = !showingStored();
    const auto total = static_cast<long long>(m_records.size() + batch.size());
    std::size_t first = 0;  // of the batch, the lines kept
    if (total > MaxLines) {  // the oldest lines go first: the view never holds more than MaxLines
        const auto cut = static_cast<std::size_t>(total - KeepLines);
        const std::size_t old = std::min(cut, m_records.size());
        int gone = 0;
        for (std::size_t k = 0; k < old; ++k) {
            if (visible(m_records[k])) ++gone;
        }
        if (live && gone > 0) {
            QTextDocument* document = m_view->document();
            if (gone >= m_shown) {
                document->clear();
                m_shown = 0;
            } else {
                QTextCursor cursor(document);
                cursor.movePosition(QTextCursor::Start);
                cursor.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor, gone);
                cursor.removeSelectedText();
                m_shown -= gone;
            }
        }
        m_records.erase(m_records.begin(), m_records.begin() + static_cast<std::ptrdiff_t>(old));
        first = cut - old;
    }
    bool newSteps = false;
    std::vector<const Line*> shown;
    const std::size_t from = m_records.size();
    for (std::size_t k = first; k < batch.size(); ++k) {
        m_records.push_back(std::move(batch[k]));
    }
    for (std::size_t k = from; k < m_records.size(); ++k) {
        const Line& line = m_records[k];
        if (line.step && m_steps.count(*line.step) == 0) {  // offered by the filter from now on
            m_steps[*line.step] = QString();
            newSteps = true;
        }
        if (live && visible(line)) shown.push_back(&line);
    }
    insert(shown);
    if (newSteps) fillSteps();
    updateSubtitle();
}

// ---- display -------------------------------------------------------------------------------------

const QTextCharFormat* OutputLogPanel::formatFor(const Line& line) const {
    // 0.1.2 Line.tag()
    if (line.text.startsWith(QLatin1String("ERROR")) || (line.kind == Kind::Status && line.text.contains(QLatin1String(" - failed")))) {
        return &m_error;
    }
    if (line.text.startsWith(QLatin1String("WAITING")) || line.text.startsWith(QLatin1String("WARNING")) ||
        (line.kind == Kind::Status && line.text.contains(QLatin1String(" - waiting")))) {
        return &m_waiting;
    }
    switch (line.kind) {
    case Kind::Stderr: return &m_stderr;
    case Kind::Status: return &m_status;
    case Kind::Info: return &m_info;
    case Kind::Out:
    case Kind::Stored: break;
    }
    return &m_plain;
}

void OutputLogPanel::insert(const std::vector<const Line*>& lines) {
    if (lines.empty()) return;
    QTextCursor cursor(m_view->document());
    cursor.movePosition(QTextCursor::End);
    cursor.beginEditBlock();
    for (const Line* line : lines) {
        if (m_shown > 0) cursor.insertBlock();
        if (!line->mark.isEmpty()) cursor.insertText(line->mark, m_markFormat);
        cursor.insertText(line->text, *formatFor(*line));
        ++m_shown;
    }
    cursor.endEditBlock();
    if (m_follow->isChecked()) scrollToEnd();
}

void OutputLogPanel::refill() {
    m_view->document()->clear();
    m_shown = 0;
    const bool stored = showingStored();
    m_stepBox->setEnabled(!stored);
    if (stored) {
        const auto& [step, title] = *m_selected;
        QString text = m_storedLog ? m_storedLog(step, title) : QString();
        if (text.isEmpty()) text = tr("Step %1 has no stored run in the project's step log yet.").arg(stepText(step));
        while (text.endsWith(QLatin1Char('\n'))) text.chop(1);
        std::vector<Line> lines;
        for (QString& part : text.split(QLatin1Char('\n'))) lines.push_back(Line{step, Kind::Stored, QString(), std::move(part)});
        std::vector<const Line*> pointers;
        for (const Line& line : lines) pointers.push_back(&line);
        insert(pointers);
    } else {
        std::vector<const Line*> pointers;
        for (const Line& line : m_records) {
            if (visible(line)) pointers.push_back(&line);
        }
        insert(pointers);
    }
    updateSubtitle();
}

void OutputLogPanel::updateSubtitle() {
    if (showingStored()) {
        const auto& [step, title] = *m_selected;
        m_subtitle->setText(tr("last run of step %1").arg(stepText(step)) +
                            (title.isEmpty() ? QString() : QStringLiteral(" · ") + title));
    } else if (m_filter) {
        const auto n = std::count_if(m_records.begin(), m_records.end(), [this](const Line& l) { return l.step == m_filter; });
        m_subtitle->setText(tr("step %1: %2 line(s) of %3").arg(stepText(*m_filter)).arg(n).arg(m_records.size()));
    } else {
        m_subtitle->setText(m_records.empty() ? QString() : tr("%1 line(s)").arg(m_records.size()));
    }
}

void OutputLogPanel::updateFormats() {
    // 0.1.2's colours (GNOME palette) on a light base; lighter shades of the same hues on a dark one
    const bool dark = palette().color(QPalette::Base).lightness() < 128;
    m_plain = QTextCharFormat();
    m_markFormat = QTextCharFormat();
    m_markFormat.setForeground(QColor(dark ? QStringLiteral("#9a9996") : QStringLiteral("#77767b")));
    m_markFormat.setFontWeight(QFont::Bold);
    m_info = QTextCharFormat();
    m_info.setForeground(QColor(dark ? QStringLiteral("#99c1f1") : QStringLiteral("#1a5fb4")));
    m_status = QTextCharFormat();
    m_status.setFontWeight(QFont::Bold);
    m_stderr = QTextCharFormat();
    m_stderr.setForeground(QColor(dark ? QStringLiteral("#f66151") : QStringLiteral("#a51d2d")));
    m_error = QTextCharFormat();
    m_error.setForeground(QColor(dark ? QStringLiteral("#ff7b63") : QStringLiteral("#c01c28")));
    m_error.setFontWeight(QFont::Bold);
    m_waiting = QTextCharFormat();
    m_waiting.setForeground(QColor(dark ? QStringLiteral("#ffa348") : QStringLiteral("#b56a00")));
    m_waiting.setFontWeight(QFont::Bold);
}

void OutputLogPanel::changeEvent(QEvent* event) {
    if (event->type() == QEvent::PaletteChange) {
        updateFormats();
        refill();
    }
    QWidget::changeEvent(event);
}

void OutputLogPanel::scrollToEnd() {
    QScrollBar* bar = m_view->verticalScrollBar();
    bar->setValue(bar->maximum());
}

// ---- steps ---------------------------------------------------------------------------------------

void OutputLogPanel::setSteps(const std::vector<std::pair<int, QString>>& steps) {
    std::map<int, QString> next;
    for (const auto& [n, title] : steps) next[n] = title;
    for (const Line& line : m_records) {
        if (line.step && next.count(*line.step) == 0) {
            const auto it = m_steps.find(*line.step);
            next[*line.step] = it != m_steps.end() ? it->second : QString();
        }
    }
    if (next != m_steps) {
        m_steps = std::move(next);
        fillSteps();
    }
}

void OutputLogPanel::fillSteps() {
    const QString active = m_stepBox->currentData().toString();
    m_updating = true;
    m_stepBox->clear();
    m_stepBox->addItem(tr("All steps"), QString());
    for (const auto& [n, title] : m_steps) {
        m_stepBox->addItem(tr("step %1").arg(stepText(n)) + (title.isEmpty() ? QString() : QStringLiteral(" · ") + title),
                           stepText(n));
    }
    const int index = m_stepBox->findData(active);
    m_stepBox->setCurrentIndex(index >= 0 ? index : 0);
    m_updating = false;
    if (m_stepBox->currentData().toString() != active) {
        m_filter.reset();
        refill();
    }
}

void OutputLogPanel::setFilter(std::optional<int> step) {
    if (step && m_steps.count(*step) == 0) {
        m_steps[*step] = QString();
        fillSteps();
    }
    const int index = step ? m_stepBox->findData(stepText(*step)) : 0;
    m_stepBox->setCurrentIndex(std::max(0, index));
}

void OutputLogPanel::selectStep(std::optional<int> step, const QString& title) {
    if (step) m_selected = std::make_pair(*step, title);
    else m_selected.reset();
    m_stored->setEnabled(m_selected.has_value());
    if (!m_selected && m_stored->isChecked()) {
        m_stored->setChecked(false);  // shows the live lines again
    } else if (m_stored->isChecked()) {
        refill();
    }
    if (m_selected) {
        m_stored->setToolTip(tr("Show the stored log of step %1's last run (from the project's step log) instead of "
                                "the live output")
                                 .arg(stepText(*step)));
    }
}

void OutputLogPanel::setShowStored(bool stored) {
    if (stored && !m_selected) return;
    m_stored->setChecked(stored);
}

bool OutputLogPanel::showingStored() const { return m_stored->isChecked() && m_selected.has_value(); }

// ---- actions -------------------------------------------------------------------------------------

QString OutputLogPanel::text() {
    flush();
    if (m_shown == 0) return QString();
    return m_view->document()->toPlainText() + QLatin1Char('\n');
}

void OutputLogPanel::clear() {
    {
        const std::lock_guard<std::mutex> lock(m_queue->mutex);
        m_queue->pending.clear();
        m_queue->skipped.clear();
    }
    m_records.clear();
    if (m_stored->isChecked()) m_stored->setChecked(false);
    else refill();
}

void OutputLogPanel::copy() { QApplication::clipboard()->setText(text()); }

QString OutputLogPanel::saveAs(const QString& path) {
    const QString content = text();
    QString target = path;
    if (target.isEmpty()) {
        target = QFileDialog::getSaveFileName(this, tr("Save the output log"), QStringLiteral("rnado_output.txt"),
                                              tr("Text files (*.txt *.log)"));
        if (target.isEmpty()) return QString();
    }
    QSaveFile file(target);
    if (!file.open(QIODevice::WriteOnly) || file.write(content.toUtf8()) < 0 || !file.commit()) {
        feed(QStringLiteral("ERROR: ") + tr("could not write %1: %2").arg(target, file.errorString()));
        return QString();
    }
    feed(tr("Output log saved to %1").arg(target));
    return target;
}

bool OutputLogPanel::expanded() const { return m_fold->isChecked(); }
void OutputLogPanel::setExpanded(bool expanded) { m_fold->setChecked(expanded); }
bool OutputLogPanel::following() const { return m_follow->isChecked(); }
void OutputLogPanel::setFollowing(bool follow) { m_follow->setChecked(follow); }

}  // namespace mdbridge::app::rnado
