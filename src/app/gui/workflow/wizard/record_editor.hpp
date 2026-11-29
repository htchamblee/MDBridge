#pragma once
// The records of a repeated section (MD stages, GROMACS stages; MDATK v0.0.4.1 gui/wizard.py
// RecordEditor): a list of the records ("min1  (min)") with Add (a menu of the section's
// templates), Duplicate, Remove, Move up and Move down, and the form of the selected record. The
// records are the list at the section's path in the project ("workflow.scratch.0.settings.stages");
// every operation is one undo step of the document, the form's fields are bound to the selected
// record. In a record's form, options whose requirement on the record's kind (kind, integrator)
// fails are hidden, others greyed out.

#include <map>
#include <string>
#include <vector>

#include <QPointer>
#include <QWidget>

#include "gui/forms/form_context.hpp"
#include "gui/workflow/wizard/option_form.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/value.hpp"

class QMenu;
class QScrollArea;
class QToolButton;
class QTreeWidget;

namespace mdbridge::app::wizard {

// TYPE_KEYS: record options that switch whole groups of fields.
inline const std::vector<std::string> kTypeKeys{"kind", "integrator"};

class RecordEditor : public QWidget {
    Q_OBJECT

public:
    RecordEditor(forms::FormContext& context, core::Section section, std::string listPath, QWidget* parent = nullptr);

    const core::Section& section() const { return m_section; }
    const std::string& listPath() const { return m_listPath; }
    // The records as the document has them.
    core::Array records() const;
    int count() const { return static_cast<int>(records().size()); }
    // The selected record (-1: none).
    int current() const { return m_current; }
    // The selected record's form (null without one).
    OptionForm* form() const { return m_form; }
    QTreeWidget* list() const { return m_list; }
    QToolButton* button(const QString& which) const;  // "add", "duplicate", "remove", "up", "down"
    QMenu* templatesMenu() const { return m_menu; }

    // MDATK's operations, each one undo step (nothing happens without a selected record, or past
    // the list's ends).
    void select(int index);
    void add(const std::string& templateId);
    void duplicate();
    void remove();
    void move(int delta);

    // Shows the records as the document has them now (after any change of it: undo included).
    void sync();
    // {"<section>.<index>.<key>" of the checks: issue}: the selected record's fields marked.
    void mark(const std::map<std::string, FieldIssue>& issues);
    // The selected record's typed values ({key: value}).
    std::vector<std::pair<std::string, core::Value>> typedValues() const;

signals:
    void typed();
    void currentChanged(int index);

private:
    core::Table record(int index) const;
    void showList();
    void showForm();
    // Replaces the records (one undo step labelled `label`) and selects `select`.
    void store(core::Array records, int select, const std::string& label);
    QString itemText(const core::Value& record, int index) const;

    forms::FormContext& m_context;
    core::Section m_section;
    std::string m_listPath;
    int m_current = -1;
    QTreeWidget* m_list = nullptr;
    QMenu* m_menu = nullptr;
    std::map<QString, QToolButton*> m_buttons;
    QScrollArea* m_scroll = nullptr;
    QPointer<OptionForm> m_form;
    std::map<std::string, FieldIssue> m_issues;
    bool m_selecting = false;
};

}  // namespace mdbridge::app::wizard
