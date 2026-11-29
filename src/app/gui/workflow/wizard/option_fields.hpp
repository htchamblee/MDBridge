#pragma once
// The script wizard's option widgets (milestone 7 W3-C; MDATK v0.0.4.1 gui/wizard.py OptionForm._add):
// one field widget per option of a step type's schema (core::Option), bound to the option's path in
// the project's [workflow] ("workflow.scratch.0.settings.engine", a record's
// "workflow.nodes.2.settings.stages.3.dt") through M5's form machinery (forms::FieldWidget and its
// FormContext: shown again after every change of the document, undo included; what the user enters
// is one undo step of the document; text that cannot be stored stays shown and is flagged, AP-10).
//
// Kinds (schema.KINDS): bool -> forms::CheckField, choice -> forms::ComboField (an unknown value is
// kept and shown, AP-05), radio -> RadioOptionField, int / float -> NumberOptionField (the spin
// arrows step within the option's range; typed text goes through Option::coerce, so a value the
// schema refuses is flagged, never stored; an optional number is empty while unset and keeps every
// digit: MDATK-BUG-002, 0.1.2), text -> forms::LineField, multiline -> forms::MultiLineField
// (monospaced, no wrapping, taller than one line: 0.0.10), file -> forms::PathField.
//
// InputFileField is the Files page's field of an input port: the node's hand-picked file
// ("workflow.scratch.0.files.topology"), removed when emptied.

#include <optional>
#include <string>
#include <vector>

#include <QString>
#include <QStringList>

#include "gui/forms/field_spec.hpp"
#include "gui/forms/field_widgets.hpp"
#include "gui/forms/form_context.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"

class QButtonGroup;
class QLineEdit;
class QRadioButton;
class QToolButton;

namespace mdbridge::app::wizard {

// What the wizard needs of every option widget besides forms::FieldWidget.
class OptionEditor {
public:
    OptionEditor() = default;
    virtual ~OptionEditor() = default;
    OptionEditor(const OptionEditor&) = delete;
    OptionEditor& operator=(const OptionEditor&) = delete;

    virtual forms::FieldWidget* fieldWidget() = 0;
    // A check's issue about the option (MDATK's mark: the field flagged with the message); "" clears.
    virtual void showIssue(const QString& message, const QString& level) = 0;
    // The value of text typed and not stored yet, when the option can take it (the live preview
    // shows the files with it); nullopt when nothing is typed or it cannot be read.
    virtual std::optional<core::Value> typedValue() const { return std::nullopt; }
};

// The option's widget, bound to `path`. `option` is copied.
OptionEditor* createOptionField(forms::FormContext& context, const core::Option& option, const std::string& path,
                                QWidget* parent = nullptr);

// `text` for a label, check box, button or tab, whose '&' would mark a keyboard shortcut
// ("Solvent & ions"): each '&' doubled.
QString literalText(const QString& text);

// The text a number shows (every digit: an int as written, a float as Python's repr), "" for Null.
QString numberText(const core::Value& value);

// int and float options.
class NumberOptionField : public forms::FieldWidget, public OptionEditor {
    Q_OBJECT

public:
    NumberOptionField(forms::FormContext& context, std::string path, forms::FieldSpec spec, core::Option option,
                      QWidget* parent = nullptr);
    forms::NumberBox* box() const { return m_box; }
    const core::Option& option() const { return m_option; }

    void refresh() override;
    void commit() override;
    QString displayedText() const override;

    forms::FieldWidget* fieldWidget() override { return this; }
    void showIssue(const QString& message, const QString& level) override { setLocalProblem(message, level); }
    std::optional<core::Value> typedValue() const override;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    // Text was typed (not stored yet).
    void typed();

private:
    void step(int steps);
    // Option::coerce of `raw`, stored as one undo step; a refused value is a form error.
    bool store(const core::Value& raw);
    core::Value documentValue() const;

    core::Option m_option;
    forms::NumberBox* m_box = nullptr;
    bool m_dirty = false;
};

// radio options: one button per choice, the choice's value as the buttons' "mdbridgeChoice".
class RadioOptionField : public forms::FieldWidget, public OptionEditor {
    Q_OBJECT

public:
    RadioOptionField(forms::FormContext& context, std::string path, forms::FieldSpec spec, core::Option option,
                     QWidget* parent = nullptr);
    const std::vector<QRadioButton*>& buttons() const { return m_buttons; }

    void refresh() override;
    QString displayedText() const override;

    forms::FieldWidget* fieldWidget() override { return this; }
    void showIssue(const QString& message, const QString& level) override { setLocalProblem(message, level); }

private:
    core::Option m_option;
    QButtonGroup* m_group = nullptr;
    std::vector<QRadioButton*> m_buttons;
};

// The file chosen for an input port no connection feeds (several: separated by ';').
class InputFileField : public forms::FieldWidget {
    Q_OBJECT

public:
    InputFileField(forms::FormContext& context, std::string path, forms::FieldSpec spec, bool multiple,
                   QWidget* parent = nullptr);
    QLineEdit* lineEdit() const { return m_edit; }
    QToolButton* browseButton() const { return m_browse; }
    void browse();

    void refresh() override;
    void commit() override;
    QString displayedText() const override;
    // The typed text (stripped), not stored yet.
    std::optional<QString> typedText() const;
    void showIssue(const QString& message, const QString& level) { setLocalProblem(message, level); }

signals:
    void typed();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    bool store(const QString& text);

    QLineEdit* m_edit = nullptr;
    QToolButton* m_browse = nullptr;
    bool m_multiple = false;
    bool m_dirty = false;
};

}  // namespace mdbridge::app::wizard
