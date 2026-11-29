#include "gui/workflow/wizard/option_form.hpp"

#include <algorithm>
#include <utility>

#include <QAbstractButton>
#include <QCheckBox>
#include <QFont>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPalette>
#include <QPlainTextEdit>

#include "gui/forms/field_widgets.hpp"

namespace mdbridge::app::wizard {

using forms::toQString;

QColor levelColor(const QString& level) {
    if (level == QLatin1String("error")) {
        return QColor(0xc0, 0x1c, 0x28);
    }
    if (level == QLatin1String("warning")) {
        return QColor(0xb5, 0x6a, 0x00);
    }
    return QColor(0x1a, 0x5f, 0xb4);
}

namespace {

bool hasKey(const std::vector<std::string>& keys, const std::string& key) {
    return std::find(keys.begin(), keys.end(), key) != keys.end();
}

// The text a label or check box shows marked (bold, in the level's colour) or plain.
void markWidget(QWidget* widget, const QString& level) {
    if (widget == nullptr) {
        return;
    }
    const bool marked = level == QLatin1String("error") || level == QLatin1String("warning");
    if (widget->property("mdbridgeMarked").toString() == (marked ? level : QString())) {
        return;
    }
    widget->setProperty("mdbridgeMarked", marked ? level : QString());
    QPalette palette;  // the inherited palette when unmarked
    QFont font = widget->font();
    font.setBold(marked);
    if (marked) {
        palette = widget->palette();
        palette.setColor(QPalette::WindowText, levelColor(level));
        palette.setColor(QPalette::ButtonText, levelColor(level));
    }
    widget->setPalette(palette);
    widget->setFont(font);
}

}  // namespace

OptionForm::OptionForm(forms::FormContext& context, std::vector<core::Option> options, std::string prefix,
                       QWidget* parent)
    : QWidget(parent), m_options(std::move(options)), m_prefix(std::move(prefix)) {
    m_grid = new QGridLayout(this);
    m_grid->setContentsMargins(10, 10, 10, 10);  // MDATK: margin=10
    m_grid->setHorizontalSpacing(10);
    m_grid->setVerticalSpacing(6);
    m_grid->setColumnStretch(1, 1);
    int row = 0;
    for (const core::Option& option : m_options) {
        Row r;
        r.option = option;
        r.editor = createOptionField(context, option, m_prefix + "." + option.key, this);
        forms::FieldWidget* field = r.editor->fieldWidget();
        if (option.kind == core::OptionKind::Bool) {
            m_grid->addWidget(field, row, 0, 1, 2);
        } else {
            QString text = toQString(option.label);
            if (!option.unit.empty()) {
                text += QStringLiteral(" (") + toQString(option.unit) + QLatin1Char(')');
            }
            r.label = new QLabel(literalText(text), this);
            r.label->setToolTip(toQString(option.tooltip.empty() ? option.label : option.tooltip));
            r.label->setBuddy(field->editor());
            r.label->setObjectName(field->objectName().section(QLatin1Char(':'), 0, 0) + QStringLiteral(":label"));
            const bool tall = option.kind == core::OptionKind::Multiline;
            m_grid->addWidget(r.label, row, 0, tall ? Qt::AlignLeft | Qt::AlignTop : Qt::AlignLeft | Qt::AlignVCenter);
            const bool wide = option.kind == core::OptionKind::Text || option.kind == core::OptionKind::Multiline ||
                              option.kind == core::OptionKind::File || option.kind == core::OptionKind::Radio;
            if (wide) {
                m_grid->addWidget(field, row, 1);
            } else {
                m_grid->addWidget(field, row, 1, Qt::AlignLeft | Qt::AlignVCenter);
            }
        }
        for (QLineEdit* edit : field->findChildren<QLineEdit*>()) {
            connect(edit, &QLineEdit::textEdited, this, &OptionForm::typed);
        }
        for (QPlainTextEdit* edit : field->findChildren<QPlainTextEdit*>()) {
            connect(edit, &QPlainTextEdit::textChanged, this, &OptionForm::typed);
        }
        m_rows.push_back(std::move(r));
        ++row;
    }
    m_grid->setRowStretch(row, 1);
}

OptionEditor* OptionForm::editor(std::string_view key) const {
    for (const Row& r : m_rows) {
        if (r.option.key == key) {
            return r.editor;
        }
    }
    return nullptr;
}

QLabel* OptionForm::label(std::string_view key) const {
    for (const Row& r : m_rows) {
        if (r.option.key == key) {
            return r.label;
        }
    }
    return nullptr;
}

void OptionForm::updateSensitivity(const core::Table& values, const std::vector<std::string>& hideKeys) {
    for (const Row& r : m_rows) {
        const bool on = core::requirementsMet(r.option.requirements, values);
        bool hidden = false;
        for (const auto& [key, wanted] : r.option.requirements) {
            if (hasKey(hideKeys, key) && !core::requirementsMet(core::Requirements{{key, wanted}}, values)) {
                hidden = true;
            }
        }
        forms::FieldWidget* field = r.editor->fieldWidget();
        field->setEnabled(on);
        field->setHidden(hidden);
        if (r.label != nullptr) {
            r.label->setEnabled(on);
            r.label->setHidden(hidden);
        }
    }
}

void OptionForm::mark(const std::map<std::string, FieldIssue>& issues) {
    for (const Row& r : m_rows) {
        const auto it = issues.find(r.option.key);
        const QString level = it == issues.end() ? QString() : it->second.level;
        const bool shown = level == QLatin1String("error") || level == QLatin1String("warning");
        QWidget* target = r.label;
        if (target == nullptr) {
            target = r.editor->fieldWidget()->findChild<QCheckBox*>();
        }
        markWidget(target, level);
        r.editor->showIssue(shown ? it->second.message : QString(), shown ? level : QString());
    }
}

std::vector<std::pair<std::string, core::Value>> OptionForm::typedValues() const {
    std::vector<std::pair<std::string, core::Value>> out;
    for (const Row& r : m_rows) {
        if (std::optional<core::Value> v = r.editor->typedValue()) {
            out.emplace_back(r.option.key, std::move(*v));
        }
    }
    return out;
}

}  // namespace mdbridge::app::wizard
