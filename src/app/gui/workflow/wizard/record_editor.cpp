#include "gui/workflow/wizard/record_editor.hpp"

#include <algorithm>
#include <exception>
#include <utility>

#include <QAction>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMenu>
#include <QScrollArea>
#include <QSplitter>
#include <QStyle>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include "mdbridge/core/errors.hpp"
#include "mdbridge/core/log.hpp"
#include "mdbridge/core/project_document.hpp"
#include "mdbridge/core/python.hpp"

namespace mdbridge::app::wizard {

using forms::toQString;
using forms::toStdString;

namespace {

// Python truthiness of a record value.
bool truthy(const core::Value* v) {
    if (v == nullptr || v->isNull()) return false;
    if (const bool* b = v->get<bool>()) return *b;
    if (const std::int64_t* i = v->get<std::int64_t>()) return *i != 0;
    if (const double* d = v->get<double>()) return *d != 0.0;
    if (const std::string* s = v->get<std::string>()) return !s->empty();
    return v->size() != 0;
}

}  // namespace

RecordEditor::RecordEditor(forms::FormContext& context, core::Section section, std::string listPath, QWidget* parent)
    : QWidget(parent), m_context(context), m_section(std::move(section)), m_listPath(std::move(listPath)) {
    setObjectName(toQString(m_listPath) + QStringLiteral(":records"));
    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* split = new QSplitter(Qt::Horizontal, this);
    split->setChildrenCollapsible(false);
    outer->addWidget(split);

    auto* left = new QWidget(split);
    auto* column = new QVBoxLayout(left);
    column->setContentsMargins(6, 6, 6, 6);  // MDATK: margin=6, spacing=4
    column->setSpacing(4);
    m_list = new QTreeWidget(left);
    m_list->setObjectName(toQString(m_listPath) + QStringLiteral(":list"));
    m_list->setAccessibleName(toQString(m_section.title));
    m_list->setColumnCount(2);
    m_list->setHeaderLabels({QStringLiteral("#"), toQString(m_section.title)});
    m_list->setHeaderHidden(true);
    m_list->setRootIsDecorated(false);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->header()->setStretchLastSection(true);
    m_list->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_list->setMinimumWidth(170);  // MDATK: set_min_content_width(170)
    m_list->setTextElideMode(Qt::ElideRight);
    column->addWidget(m_list, 1);
    auto* bar = new QHBoxLayout();
    bar->setSpacing(2);
    const auto makeButton = [&](const QString& which, const QString& text, const QString& tip, QStyle::StandardPixmap icon,
                                bool withIcon) {
        auto* b = new QToolButton(left);
        b->setObjectName(toQString(m_listPath) + QLatin1Char(':') + which);
        b->setText(text);
        if (withIcon) {
            b->setIcon(style()->standardIcon(icon));
            b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        } else {
            b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        }
        b->setToolTip(tip);
        b->setAccessibleName(tip);
        b->setFocusPolicy(Qt::StrongFocus);
        bar->addWidget(b);
        m_buttons[which] = b;
        return b;
    };
    QToolButton* addButton = makeButton(QStringLiteral("add"), QStringLiteral("Add"), QStringLiteral("Add a stage from a template"),
                                  QStyle::SP_FileIcon, false);
    m_menu = new QMenu(addButton);
    m_menu->setObjectName(toQString(m_listPath) + QStringLiteral(":templates"));
    for (const core::RecordTemplate& t : m_section.templates) {
        QAction* action = m_menu->addAction(toQString(t.label));
        action->setData(toQString(t.id));
        const std::string id = t.id;
        connect(action, &QAction::triggered, this, [this, id] { this->add(id); });
    }
    addButton->setMenu(m_menu);
    addButton->setPopupMode(QToolButton::InstantPopup);
    connect(makeButton(QStringLiteral("duplicate"), QStringLiteral("Duplicate"), QStringLiteral("Duplicate"),
                       QStyle::SP_FileIcon, false),
            &QToolButton::clicked, this, [this] { duplicate(); });
    connect(makeButton(QStringLiteral("remove"), QStringLiteral("Remove"), QStringLiteral("Remove"),
                       QStyle::SP_TrashIcon, false),
            &QToolButton::clicked, this, [this] { remove(); });
    connect(makeButton(QStringLiteral("up"), QStringLiteral("Up"), QStringLiteral("Move up"), QStyle::SP_ArrowUp, true),
            &QToolButton::clicked, this, [this] { move(-1); });
    connect(makeButton(QStringLiteral("down"), QStringLiteral("Down"), QStringLiteral("Move down"), QStyle::SP_ArrowDown,
                       true),
            &QToolButton::clicked, this, [this] { move(1); });
    bar->addStretch(1);
    column->addLayout(bar);

    m_scroll = new QScrollArea(split);
    m_scroll->setObjectName(toQString(m_listPath) + QStringLiteral(":scroll"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);  // MDATK: PolicyType.NEVER
    m_scroll->setFrameShape(QFrame::NoFrame);
    split->addWidget(left);
    split->addWidget(m_scroll);
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setSizes({left->sizeHint().width(), 10000});  // the list at its own width, the form the rest

    connect(m_list, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item, QTreeWidgetItem*) {
        if (m_selecting || item == nullptr) {
            return;
        }
        select(m_list->indexOfTopLevelItem(item));
    });
    m_current = count() > 0 ? 0 : -1;  // set_records: the first record selected
    sync();
}

QToolButton* RecordEditor::button(const QString& which) const {
    const auto it = m_buttons.find(which);
    return it == m_buttons.end() ? nullptr : it->second;
}

core::Array RecordEditor::records() const {
    try {
        const core::Value v = m_context.document().get(m_listPath);
        if (const core::Array* a = v.get<core::Array>()) {
            return *a;
        }
    } catch (const core::FieldError&) {
    }
    return {};
}

core::Table RecordEditor::record(int index) const {
    const core::Array all = records();
    if (index < 0 || index >= static_cast<int>(all.size())) {
        return {};
    }
    const core::Table* t = all[static_cast<std::size_t>(index)].get<core::Table>();
    return t != nullptr ? *t : core::Table();
}

QString RecordEditor::itemText(const core::Value& record, int index) const {
    // MDATK: str(rec.get(item_label) or f"#{k + 1}"), then "  (kind)"
    const core::Value* name = record.find(m_section.itemLabel);
    QString text = truthy(name) ? toQString(core::pythonStr(*name)) : QStringLiteral("#%1").arg(index + 1);
    const core::Value* kind = record.find("kind");
    if (!truthy(kind)) {
        kind = record.find("integrator");
    }
    if (truthy(kind)) {
        text += QStringLiteral("  (") + toQString(core::pythonStr(*kind)) + QLatin1Char(')');
    }
    return text;
}

void RecordEditor::showList() {
    const core::Array all = records();
    m_selecting = true;
    bool same = m_list->topLevelItemCount() == static_cast<int>(all.size());
    for (int k = 0; same && k < m_list->topLevelItemCount(); ++k) {
        same = m_list->topLevelItem(k)->text(1) == itemText(all[static_cast<std::size_t>(k)], k);
    }
    if (!same) {
        m_list->clear();
        for (int k = 0; k < static_cast<int>(all.size()); ++k) {
            auto* item = new QTreeWidgetItem(m_list);
            item->setText(0, QString::number(k + 1));
            item->setText(1, itemText(all[static_cast<std::size_t>(k)], k));
            item->setToolTip(1, item->text(1));
        }
    }
    if (m_current >= 0 && m_current < m_list->topLevelItemCount()) {
        m_list->setCurrentItem(m_list->topLevelItem(m_current));
    } else {
        m_list->setCurrentItem(nullptr);
        m_list->clearSelection();
    }
    m_selecting = false;
}

void RecordEditor::showForm() {
    const std::string prefix = m_current >= 0 ? m_listPath + "." + std::to_string(m_current) : std::string();
    if (m_current < 0) {
        if (m_form) {
            m_form->setEnabled(false);  // MDATK: the form insensitive without a selection
        }
        return;
    }
    if (!m_form || m_form->prefix() != prefix) {
        auto* form = new OptionForm(m_context, m_section.options, prefix);
        form->setObjectName(toQString(prefix) + QStringLiteral(":form"));
        connect(form, &OptionForm::typed, this, &RecordEditor::typed);
        QWidget* old = m_scroll->takeWidget();
        m_scroll->setWidget(form);
        m_form = form;
        if (old != nullptr) {  // kept a child until it goes: its fields are bound to the context
            old->hide();
            old->setParent(this);
            old->deleteLater();
        }
    }
    m_form->setEnabled(true);
    m_form->updateSensitivity(record(m_current), kTypeKeys);
    mark(m_issues);
}

void RecordEditor::sync() {
    const int n = count();
    if (n == 0) {
        m_current = -1;
    } else if (m_current >= n) {
        m_current = n - 1;
    }
    showList();
    showForm();
}

void RecordEditor::select(int index) {
    if (index < 0 || index >= count()) {
        return;
    }
    const bool changed = index != m_current;
    m_current = index;
    showList();
    showForm();
    if (changed) {
        emit currentChanged(index);
    }
}

void RecordEditor::store(core::Array list, int select, const std::string& label) {
    const int before = m_current;
    m_current = select;
    try {
        m_context.document().set(m_listPath, core::Value(std::move(list)), label);
    } catch (const std::exception& e) {
        m_current = before;
        core::logWarning(std::string("script wizard: ") + e.what());
    }
    sync();
    if (m_current != before) {
        emit currentChanged(m_current);
    }
}

void RecordEditor::add(const std::string& templateId) {
    core::Table rec = m_section.recordTemplate(templateId);
    core::Array all = records();
    const int pos = m_current >= 0 ? m_current + 1 : static_cast<int>(all.size());
    all.insert(all.begin() + pos, core::Value(std::move(rec)));
    std::string label = templateId;
    for (const core::RecordTemplate& t : m_section.templates) {
        if (t.id == templateId) label = t.label;
    }
    store(std::move(all), pos, "Add " + label);
}

void RecordEditor::duplicate() {
    core::Array all = records();
    if (m_current < 0 || m_current >= static_cast<int>(all.size())) {
        return;
    }
    core::Value copy = all[static_cast<std::size_t>(m_current)];
    std::string name;
    if (core::Table* t = copy.get<core::Table>()) {
        const core::Value* was = copy.find(m_section.itemLabel);
        name = (was == nullptr || was->isNull() ? std::string() : core::pythonStr(*was)) + "-copy";
        bool set = false;
        for (auto& [key, value] : *t) {
            if (key == m_section.itemLabel) {
                value = core::Value(name);
                set = true;
            }
        }
        if (!set) {
            t->emplace_back(m_section.itemLabel, core::Value(name));
        }
    }
    all.insert(all.begin() + m_current + 1, std::move(copy));
    store(std::move(all), m_current + 1, "Duplicate as " + name);
}

void RecordEditor::remove() {
    core::Array all = records();
    if (m_current < 0 || m_current >= static_cast<int>(all.size())) {
        return;
    }
    const std::string name = toStdString(itemText(all[static_cast<std::size_t>(m_current)], m_current));
    all.erase(all.begin() + m_current);
    const int select = std::min(m_current, static_cast<int>(all.size()) - 1);
    store(std::move(all), select, "Remove " + name);
}

void RecordEditor::move(int delta) {
    core::Array all = records();
    const int k = m_current;
    const int j = k + delta;
    if (k < 0 || k >= static_cast<int>(all.size()) || j < 0 || j >= static_cast<int>(all.size())) {
        return;
    }
    const std::string name = toStdString(itemText(all[static_cast<std::size_t>(k)], k));
    std::swap(all[static_cast<std::size_t>(k)], all[static_cast<std::size_t>(j)]);
    store(std::move(all), j, (delta < 0 ? "Move up " : "Move down ") + name);
}

void RecordEditor::mark(const std::map<std::string, FieldIssue>& issues) {
    m_issues = issues;
    if (!m_form || m_current < 0) {
        return;
    }
    const std::string prefix = m_section.key + "." + std::to_string(m_current) + ".";
    std::map<std::string, FieldIssue> mine;
    for (const auto& [key, issue] : issues) {
        if (key.rfind(prefix, 0) == 0) {
            mine.emplace(key.substr(prefix.size()), issue);
        }
    }
    m_form->mark(mine);
}

std::vector<std::pair<std::string, core::Value>> RecordEditor::typedValues() const {
    return m_form && m_current >= 0 ? m_form->typedValues() : std::vector<std::pair<std::string, core::Value>>{};
}

}  // namespace mdbridge::app::wizard
