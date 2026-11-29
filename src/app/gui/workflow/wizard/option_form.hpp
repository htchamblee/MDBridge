#pragma once
// A form of step options (MDATK v0.0.4.1 gui/wizard.py OptionForm): a grid of a label and an option
// widget per option (check boxes span both columns and are their own label), bound to the options
// of one table of the project: a step's settings ("workflow.scratch.0.settings") or one record of a
// repeated section ("workflow.nodes.2.settings.stages.3").
//
// update_sensitivity: an option whose `requires` the values do not meet is greyed out, or hidden
// when the failing requirement is on one of the hide keys (a stage's kind). mark: the labels of
// options with a check's error or warning bold in its colour, and the issue's message on the field.

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <QColor>
#include <QString>
#include <QWidget>

#include "gui/forms/form_context.hpp"
#include "gui/workflow/wizard/option_fields.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"

class QGridLayout;
class QLabel;

namespace mdbridge::app::wizard {

// MDATK LEVEL_COLORS.
QColor levelColor(const QString& level);

// An issue shown on a field: its level and message.
struct FieldIssue {
    QString level;
    QString message;
};

class OptionForm : public QWidget {
    Q_OBJECT

public:
    OptionForm(forms::FormContext& context, std::vector<core::Option> options, std::string prefix,
               QWidget* parent = nullptr);

    // The path of the table the options are in.
    const std::string& prefix() const { return m_prefix; }
    const std::vector<core::Option>& options() const { return m_options; }

    // The option's widget (null for a key the form does not have).
    OptionEditor* editor(std::string_view key) const;
    // Its label (null for a check box, which is its own label).
    QLabel* label(std::string_view key) const;

    void updateSensitivity(const core::Table& values, const std::vector<std::string>& hideKeys = {});
    // {option key: issue}; options not listed are unmarked.
    void mark(const std::map<std::string, FieldIssue>& issues);
    // Text typed and not stored yet, by option key, where it can be read.
    std::vector<std::pair<std::string, core::Value>> typedValues() const;

signals:
    // Text was typed into one of the fields (the live preview follows it).
    void typed();

private:
    struct Row {
        core::Option option;
        OptionEditor* editor = nullptr;
        QLabel* label = nullptr;
    };

    std::vector<core::Option> m_options;
    std::string m_prefix;
    std::vector<Row> m_rows;
    QGridLayout* m_grid = nullptr;
};

}  // namespace mdbridge::app::wizard
