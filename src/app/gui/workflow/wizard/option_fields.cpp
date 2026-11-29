#include "gui/workflow/wizard/option_fields.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <stdexcept>
#include <utility>

#include <QAbstractButton>
#include <QApplication>
#include <QButtonGroup>
#include <QDir>
#include <QEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QRadioButton>
#include <QStyle>
#include <QToolButton>

#include "gui/forms/flow_layout.hpp"
#include "mdbridge/core/errors.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/problems.hpp"
#include "mdbridge/core/project_document.hpp"

namespace mdbridge::app::wizard {

using forms::toQString;
using forms::toStdString;

namespace {

// A reused M5 field widget with what the wizard needs of it.
template <class Base>
class Bound final : public Base, public OptionEditor {
public:
    Bound(forms::FormContext& context, std::string path, forms::FieldSpec spec, QWidget* parent)
        : Base(context, std::move(path), std::move(spec), parent) {}

    forms::FieldWidget* fieldWidget() override { return this; }
    void showIssue(const QString& message, const QString& level) override { this->setLocalProblem(message, level); }
    std::optional<core::Value> typedValue() const override {
        if (const std::optional<QString> text = this->pendingText()) {
            return core::Value(toStdString(*text));
        }
        return std::nullopt;
    }
};

// MDATK: tip = opt.tooltip or opt.label
QString hintOf(const core::Option& option) {
    QString hint = toQString(option.tooltip.empty() ? option.label : option.tooltip);
    if (option.kind == core::OptionKind::Multiline && !option.placeholder.empty()) {
        hint += QStringLiteral("\nExample: ") + toQString(option.placeholder);
    }
    return hint;
}

forms::FieldSpec specOf(const core::Option& option) {
    forms::FieldSpec spec;
    spec.label = toQString(option.label);
    spec.hint = hintOf(option);
    spec.placeholder = toQString(option.placeholder);
    if ((option.kind == core::OptionKind::Int || option.kind == core::OptionKind::Float) && option.optional &&
        option.placeholder.empty()) {
        spec.placeholder = QStringLiteral("default");  // MDATK: opt.placeholder or "default"
    }
    for (const core::Choice& c : option.choices) {
        spec.choices.push_back(forms::Choice{toQString(c.value), toQString(c.label)});
    }
    spec.monospace = option.kind == core::OptionKind::Multiline;
    spec.dialogTitle = toQString(option.label);
    spec.pathMode = forms::PathMode::OpenFile;
    return spec;
}

core::Problem problemAt(const forms::FieldWidget& field, const std::string& message) {
    return core::locatedProblem(field.path(), message, &field.document().project());
}

// The directory a file dialog starts at: the first path typed, against the project's directory.
QString folderStart(const core::ProjectDocument& document, const QString& text) {
    const QDir folder(toQString(document.folder()));
    QString t = text.trimmed();
    const qsizetype semicolon = t.indexOf(QLatin1Char(';'));
    if (semicolon >= 0) {
        t = t.left(semicolon).trimmed();
    }
    if (t.startsWith(QLatin1Char('~'))) {
        t = QDir::homePath() + t.mid(1);
    }
    return t.isEmpty() ? folder.absolutePath() : QDir::cleanPath(folder.absoluteFilePath(t));
}

}  // namespace

QString literalText(const QString& text) {
    QString out = text;
    return out.replace(QLatin1Char('&'), QStringLiteral("&&"));
}

QString numberText(const core::Value& value) {
    if (const std::int64_t* i = value.get<std::int64_t>()) {
        return QString::number(*i);
    }
    if (const double* d = value.get<double>()) {
        return toQString(core::pythonFloatRepr(*d));  // every digit (MDATK-BUG-002, 0.1.2)
    }
    if (value.isNull()) {
        return {};
    }
    if (const std::string* s = value.get<std::string>()) {
        return toQString(*s);
    }
    return toQString(core::toJson(value, -1));
}

OptionEditor* createOptionField(forms::FormContext& context, const core::Option& option, const std::string& path,
                                QWidget* parent) {
    forms::FieldSpec spec = specOf(option);
    switch (option.kind) {
    case core::OptionKind::Bool: {
        auto* field = new Bound<forms::CheckField>(context, path, std::move(spec), parent);
        field->checkBox()->setText(literalText(field->checkBox()->text()));
        return field;
    }
    case core::OptionKind::Choice:
        return new Bound<forms::ComboField>(context, path, std::move(spec), parent);
    case core::OptionKind::Radio:
        return new RadioOptionField(context, path, std::move(spec), option, parent);
    case core::OptionKind::Int:
    case core::OptionKind::Float:
        return new NumberOptionField(context, path, std::move(spec), option, parent);
    case core::OptionKind::Multiline: {
        auto* field = new Bound<forms::MultiLineField>(context, path, std::move(spec), parent);
        QPlainTextEdit* edit = field->textEdit();
        edit->setLineWrapMode(QPlainTextEdit::NoWrap);  // MDATK: WrapMode.NONE
        // 0.0.10: taller boxes for multi-line options (five lines and the frame)
        const QFontMetrics metrics(edit->font());
        edit->setMinimumHeight(metrics.lineSpacing() * 5 + 2 * edit->frameWidth() +
                               static_cast<int>(2 * edit->document()->documentMargin()));
        return field;
    }
    case core::OptionKind::File:
        return new Bound<forms::PathField>(context, path, std::move(spec), parent);
    case core::OptionKind::Text:
        break;
    }
    return new Bound<forms::LineField>(context, path, std::move(spec), parent);
}

// ---- NumberOptionField -----------------------------------------------------------------------

NumberOptionField::NumberOptionField(forms::FormContext& context, std::string path, forms::FieldSpec spec,
                                     core::Option option, QWidget* parent)
    : FieldWidget(context, std::move(path), std::move(spec), parent), m_option(std::move(option)) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_box = new forms::NumberBox(this);
    m_box->edit()->setPlaceholderText(this->spec().placeholder);
    // MDATK: set_width_chars(12 if hi > 1e6 else 9), the entry of an optional number 12
    const bool wide = m_option.optional || !m_option.maximum || *m_option.maximum > 1e6;
    m_box->setMinimumWidth(m_box->fontMetrics().horizontalAdvance(QLatin1Char('0')) * (wide ? 12 : 9) + 40);
    layout->addWidget(m_box);
    layout->addStretch(1);
    setEditor(m_box);
    m_box->onStep = [this](int steps) { step(steps); };
    m_box->onStepEnabled = [this]() -> QAbstractSpinBox::StepEnabled {
        QAbstractSpinBox::StepEnabled out = QAbstractSpinBox::StepNone;
        if (m_box->isReadOnly()) {
            return out;
        }
        const core::Value v = documentValue();
        const double* d = v.get<double>();
        const std::int64_t* i = v.get<std::int64_t>();
        const std::optional<double> now =
            d ? std::optional<double>(*d) : i ? std::optional<double>(static_cast<double>(*i)) : std::nullopt;
        if (!now || !m_option.maximum || *now < *m_option.maximum) {
            out |= QAbstractSpinBox::StepUpEnabled;
        }
        if (!now || !m_option.minimum || *now > *m_option.minimum) {
            out |= QAbstractSpinBox::StepDownEnabled;
        }
        return out;
    };
    connect(m_box, &QAbstractSpinBox::editingFinished, this, &NumberOptionField::commit);
    connect(m_box->edit(), &QLineEdit::textEdited, this, [this] {
        m_dirty = true;
        emit typed();
    });
    m_box->installEventFilter(this);
    refresh();
}

core::Value NumberOptionField::documentValue() const {
    try {
        return document().get(path());
    } catch (const core::FieldError&) {
        return {};
    }
}

void NumberOptionField::refresh() {
    const RefreshScope scope(*this);
    const QString text = numberText(documentValue());
    if (m_box->edit()->text() != text) {
        m_box->edit()->setText(text);
    }
    m_dirty = false;
}

bool NumberOptionField::store(const core::Value& raw) {
    try {
        const core::Value value = m_option.coerce(raw);
        document().set(path(), value, "Set " + m_option.label);
    } catch (const core::FieldError& error) {
        const core::Problem problem = error.problem(&document().project());
        context().setFormError(path(), &problem);
        updateFlag();
        emit committed(false);
        return false;
    } catch (const std::exception& error) {  // Option::coerce: MDATK's message
        const core::Problem problem = problemAt(*this, error.what());
        context().setFormError(path(), &problem);
        updateFlag();
        emit committed(false);
        return false;
    }
    context().setFormError(path(), nullptr);
    refresh();  // "2000.0" typed for 2000 shows the value stored
    updateFlag();
    emit committed(true);
    return true;
}

void NumberOptionField::commit() {
    if (!m_dirty) {
        return;
    }
    store(core::Value(toStdString(m_box->edit()->text())));
}

void NumberOptionField::step(int steps) {
    const bool integer = m_option.kind == core::OptionKind::Int;
    const double lo = m_option.minimum ? *m_option.minimum : -1e12;  // MDATK's spin range
    const double hi = m_option.maximum ? *m_option.maximum : 1e12;
    const int digits = integer ? 0 : std::max(m_option.digits, 1);
    const double size = m_option.step ? *m_option.step : (integer ? 1.0 : std::pow(10.0, -std::min(digits, 3)));
    std::optional<double> now;
    if (const std::optional<core::Value> typed = typedValue()) {
        if (const double* d = typed->get<double>()) now = *d;
        if (const std::int64_t* i = typed->get<std::int64_t>()) now = static_cast<double>(*i);
    } else {
        const core::Value v = documentValue();
        if (const double* d = v.get<double>()) now = *d;
        if (const std::int64_t* i = v.get<std::int64_t>()) now = static_cast<double>(*i);
    }
    const double start = now ? *now : (lo > -1e12 ? lo : 0.0);
    double next = start + steps * size;
    // the arrows stop at the range (a value already outside it is never moved into it by force)
    if (steps > 0 && start < hi) next = std::min(next, hi);
    if (steps < 0 && start > lo) next = std::max(next, lo);
    if (!std::isfinite(next)) {
        return;
    }
    if (integer) {
        const double rounded = std::round(next);
        if (!(std::abs(rounded) < 9.0e18)) {
            return;
        }
        store(core::Value(static_cast<std::int64_t>(rounded)));
    } else {
        const double scale = std::pow(10.0, digits);
        store(core::Value(std::round(next * scale) / scale));
    }
}

QString NumberOptionField::displayedText() const { return m_box->edit()->text(); }

std::optional<core::Value> NumberOptionField::typedValue() const {
    if (!m_dirty) {
        return std::nullopt;
    }
    try {
        return m_option.coerce(core::Value(toStdString(m_box->edit()->text())));
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

bool NumberOptionField::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_box && event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape && m_dirty) {
        context().setFormError(path(), nullptr);  // Esc shows the stored value again
        refresh();
        updateFlag();
        emit typed();
        return true;
    }
    return FieldWidget::eventFilter(watched, event);
}

// ---- RadioOptionField ------------------------------------------------------------------------

RadioOptionField::RadioOptionField(forms::FormContext& context, std::string path, forms::FieldSpec spec,
                                   core::Option option, QWidget* parent)
    : FieldWidget(context, std::move(path), std::move(spec), parent), m_option(std::move(option)) {
    auto* box = new QWidget(this);
    // MDATK: Gtk.Box(spacing=8); the buttons wrap onto further lines when the page is narrower
    auto* row = new forms::FlowLayout(box, 8, 4);
    row->setContentsMargins(0, 0, 0, 0);
    m_group = new QButtonGroup(this);
    m_group->setExclusive(true);
    for (const core::Choice& c : m_option.choices) {
        auto* button = new QRadioButton(literalText(toQString(c.label)), box);
        button->setObjectName(toQString(this->path()) + QLatin1Char(':') + toQString(c.value));
        button->setProperty("mdbridgeChoice", toQString(c.value));
        button->setToolTip(this->spec().hint);
        button->setAccessibleName(this->spec().label + QStringLiteral(": ") + toQString(c.label));
        button->setFocusPolicy(Qt::StrongFocus);
        m_group->addButton(button);
        m_buttons.push_back(button);
        row->addWidget(button);
    }
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(box);
    setEditor(box);
    if (!m_buttons.empty()) {
        box->setFocusProxy(m_buttons.front());
    }
    connect(m_group, &QButtonGroup::buttonClicked, this, [this](QAbstractButton* button) {
        if (refreshing()) {
            return;
        }
        const std::string value = toStdString(button->property("mdbridgeChoice").toString());
        try {
            document().set(this->path(), core::Value(value), "Set " + m_option.label);
            this->context().setFormError(this->path(), nullptr);
            emit committed(true);
        } catch (const std::exception& error) {
            const core::Problem problem = problemAt(*this, error.what());
            this->context().setFormError(this->path(), &problem);
            emit committed(false);
        }
        updateFlag();
    });
    refresh();
}

void RadioOptionField::refresh() {
    const RefreshScope scope(*this);
    core::Value value;
    try {
        value = document().get(path());
    } catch (const core::FieldError&) {
    }
    const QString current = value.isString() ? toQString(value.stringOr()) : QString();
    bool found = false;
    for (QRadioButton* b : m_buttons) {
        if (b->property("mdbridgeChoice").toString() == current) {
            b->setChecked(true);
            found = true;
        }
    }
    if (!found) {  // a value that is no choice: no button pressed (normalising replaces it anyway)
        m_group->setExclusive(false);
        for (QRadioButton* b : m_buttons) {
            b->setChecked(false);
        }
        m_group->setExclusive(true);
    }
}

QString RadioOptionField::displayedText() const {
    for (QRadioButton* b : m_buttons) {
        if (b->isChecked()) {
            return b->property("mdbridgeChoice").toString();
        }
    }
    return {};
}

// ---- InputFileField --------------------------------------------------------------------------

InputFileField::InputFileField(forms::FormContext& context, std::string path, forms::FieldSpec spec, bool multiple,
                               QWidget* parent)
    : FieldWidget(context, std::move(path), std::move(spec), parent), m_multiple(multiple) {
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(4);
    m_edit = new QLineEdit(this);
    m_edit->setMinimumWidth(m_edit->fontMetrics().horizontalAdvance(QLatin1Char('x')) * 30);
    row->addWidget(m_edit, 1);
    setEditor(m_edit);
    m_browse = new QToolButton(this);
    m_browse->setObjectName(toQString(this->path()) + QStringLiteral(":browse"));
    m_browse->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
    m_browse->setText(QStringLiteral("Browse…"));
    m_browse->setToolTip(QStringLiteral("Browse: ") + this->spec().dialogTitle);
    m_browse->setAccessibleName(QStringLiteral("Browse: ") + this->spec().dialogTitle);
    m_browse->setFocusPolicy(Qt::StrongFocus);
    row->addWidget(m_browse);
    connect(m_browse, &QToolButton::clicked, this, &InputFileField::browse);
    connect(m_edit, &QLineEdit::editingFinished, this, &InputFileField::commit);
    connect(m_edit, &QLineEdit::textEdited, this, [this] {
        m_dirty = true;
        emit typed();
    });
    m_edit->installEventFilter(this);
    refresh();
}

void InputFileField::refresh() {
    const RefreshScope scope(*this);
    QString text;
    try {
        const core::Value v = document().get(path());
        text = v.isString() ? toQString(v.stringOr()) : QString();
    } catch (const core::FieldError&) {
    }
    if (m_edit->text() != text) {
        m_edit->setText(text);
        m_edit->setCursorPosition(0);
    }
    m_dirty = false;
}

bool InputFileField::store(const QString& text) {
    const QString stripped = text.trimmed();
    try {
        // MDATK: node.files[port] = text.strip(), or the port's entry removed when empty
        document().set(path(), stripped.isEmpty() ? core::Value() : core::Value(toStdString(stripped)),
                       "Set the file of " + toStdString(spec().label));
    } catch (const std::exception& error) {
        const core::Problem problem = problemAt(*this, error.what());
        context().setFormError(path(), &problem);
        updateFlag();
        emit committed(false);
        return false;
    }
    context().setFormError(path(), nullptr);
    refresh();
    updateFlag();
    emit committed(true);
    return true;
}

void InputFileField::commit() {
    if (m_dirty) {
        store(m_edit->text());
    }
}

void InputFileField::browse() {
    commit();
    forms::FileDialogRequest dialog;
    dialog.mode = m_multiple ? forms::PathMode::OpenFiles : forms::PathMode::OpenFile;
    dialog.title = spec().dialogTitle;
    dialog.start = folderStart(document(), m_edit->text());
    dialog.filters = forms::nameFilters(spec());
    const QStringList picked = forms::runFileDialog(window(), dialog);
    if (picked.isEmpty()) {
        return;
    }
    QStringList texts;
    for (const QString& p : picked) {
        texts.append(forms::pickedPathText(document(), p));
    }
    store(texts.join(QLatin1Char(';')));
}

QString InputFileField::displayedText() const { return m_edit->text(); }

std::optional<QString> InputFileField::typedText() const {
    return m_dirty ? std::optional<QString>(m_edit->text().trimmed()) : std::nullopt;
}

bool InputFileField::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_edit && event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape && m_dirty) {
        context().setFormError(path(), nullptr);
        refresh();
        updateFlag();
        emit typed();
        return true;
    }
    return FieldWidget::eventFilter(watched, event);
}

}  // namespace mdbridge::app::wizard
