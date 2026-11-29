#pragma once
// RNAdo's output log panel (milestone 7 W3-A; MDATK 0.0.11 gui/logpanel.py with its release-review
// fix, 0.1.2's): the planner's messages and every line of the scripts RNAdo runs.
//
// Lines arrive from any thread (feed(), feedScript()) and are inserted on the interface thread in
// batches every 40 ms. A batch holds at most 2 000 lines, the newest: when a script prints faster
// than the panel can show (`cat` of a large file, `seq 1 1000000`) the panel skips lines, with a
// note per step of how many, and the window stays responsive. The panel keeps the last 5 000 to
// 6 000 lines (the oldest go first).
//
// Every script line carries its step number (`[03] `, workflow::RunnerOptions::stepMarks); the
// runner's `==== step NN: …` lines and RNAdo's start / finished / failed / cancelled / not-started
// lines are status lines (bold). Standard error is red, lines starting with ERROR (and failed
// steps) bold red, WARNING / WAITING bold amber, messages blue, the step marks grey and bold.
// *Step* shows the lines of one step only; *Last run* shows the stored log of the step selected in
// the planner (selectStep) from the project's step log instead of the live lines. Header: fold
// (Ctrl+L, foldAction(), which the window adds to itself), title, line count, Step, Last run,
// Follow, Copy, Save…, Clear.

#include <cstddef>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <QString>
#include <QTextCharFormat>
#include <QTimer>
#include <QWidget>

class QAction;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QToolButton;

namespace mdbridge::app::rnado {

class OutputLogPanel : public QWidget {
    Q_OBJECT

public:
    enum class Kind { Info, Out, Stderr, Status, Stored };
    struct Line {
        std::optional<int> step;  // the plan step the line belongs to (none: a planner message)
        Kind kind = Kind::Info;
        QString mark;             // "[03] " before a script line
        QString text;
    };

    static constexpr int MaxLines = 6000;   // beyond this the oldest lines go ...
    static constexpr int KeepLines = 5000;  // ... down to this many
    static constexpr int FlushMs = 40;      // lines arriving within this time are inserted together
    static constexpr int MaxBatch = 2000;   // lines one flush inserts at most (the newest)

    // (step, title) -> the stored log of the step's last run ("" when none)
    using StoredLog = std::function<QString(int step, const QString& title)>;

    explicit OutputLogPanel(QWidget* parent = nullptr);
    ~OutputLogPanel() override;
    OutputLogPanel(const OutputLogPanel&) = delete;
    OutputLogPanel& operator=(const OutputLogPanel&) = delete;

    // A message (several lines allowed; a final newline ends the last one); safe from any thread.
    void feed(const QString& text, std::optional<int> step = std::nullopt);
    // A line of the script runner: "[NN] text" from a script (stepMarks), "==== step NN: …" status
    // lines; `isStderr`: the script's standard error. Safe from any thread.
    void feedScript(const QString& line, bool isStderr = false);
    // feed() / feedScript() as functions that may outlive the panel (later calls do nothing).
    std::function<void(const QString&)> sink() const;
    std::function<void(const QString&)> scriptSink(bool isStderr = false) const;

    // How a runner line is read (0.1.2 script_line).
    static Line scriptLine(const QString& line, bool isStderr = false);

    void flush();  // insert the queued lines now
    // The lines kept (live), oldest first, and the lines shown (flushes first; each ends with "\n").
    const std::deque<Line>& records() const { return m_records; }
    QString text();
    int shownLines() const { return m_shown; }

    void clear();
    void copy();
    // Writes text() to `path` (asks for a name when empty); the path written, or "" on cancel /
    // failure (the panel then says why).
    QString saveAs(const QString& path = QString());

    bool expanded() const;
    void setExpanded(bool expanded);
    bool following() const;
    void setFollowing(bool follow);

    // ---- steps ----

    void setStoredLog(StoredLog stored) { m_storedLog = std::move(stored); }
    // The plan's steps (number, title) the Step filter offers; steps seen in the output stay.
    void setSteps(const std::vector<std::pair<int, QString>>& steps);
    // Shows only the lines of `step` (none: all).
    void setFilter(std::optional<int> step);
    std::optional<int> filter() const { return m_filter; }
    // The step selected in the planner (none: none, or not a step): *Last run* shows its stored log.
    void selectStep(std::optional<int> step, const QString& title = QString());
    // *Last run* on or off (only with a selected step).
    void setShowStored(bool stored);
    bool showingStored() const;
    // Back to the live lines (a run starts).
    void showLive() { setShowStored(false); }

    QAction* foldAction() const { return m_fold; }
    QAction* storedAction() const { return m_stored; }
    QComboBox* stepBox() const { return m_stepBox; }
    QPlainTextEdit* textView() const { return m_view; }
    QLabel* subtitle() const { return m_subtitle; }

signals:
    void expandedChanged(bool expanded);

protected:
    void changeEvent(QEvent* event) override;

private:
    struct Queue;

    void showBatch(std::vector<Line> pending, std::map<int, long long> skipped);
    bool visible(const Line& line) const { return !m_filter || line.step == m_filter; }
    void insert(const std::vector<const Line*>& lines);
    void refill();  // fill the view anew
    void fillSteps();
    void updateSubtitle();
    void updateFormats();
    void scrollToEnd();
    const QTextCharFormat* formatFor(const Line& line) const;

    std::shared_ptr<Queue> m_queue;
    QTimer m_timer;
    std::deque<Line> m_records;
    int m_shown = 0;  // lines in the view
    std::optional<int> m_filter;
    std::map<int, QString> m_steps;  // step number -> title, for the filter
    std::optional<std::pair<int, QString>> m_selected;
    bool m_updating = false;
    StoredLog m_storedLog;

    QPlainTextEdit* m_view = nullptr;
    QLabel* m_subtitle = nullptr;
    QComboBox* m_stepBox = nullptr;
    QAction* m_fold = nullptr;
    QAction* m_stored = nullptr;
    QAction* m_follow = nullptr;
    QAction* m_copy = nullptr;
    QAction* m_save = nullptr;
    QAction* m_clear = nullptr;
    QTextCharFormat m_plain, m_markFormat, m_info, m_status, m_stderr, m_error, m_waiting;
};

}  // namespace mdbridge::app::rnado
