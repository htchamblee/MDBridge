// The Settings window (settings_window.hpp).
#include "gui/settings/settings_window.hpp"

#include <QCloseEvent>
#include <QHBoxLayout>
#include <QListWidget>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "gui/settings/clusters_page.hpp"

namespace mdbridge::app::settings {

namespace {

// The pages in their order. A new page (D16: Programs, Conda environments, User step folders, Running, Appearance)
// is one more line here.
std::vector<SettingsPage*> makePages(const SettingsLog& log) {
    return {new ClustersPage({}, log)};
}

}  // namespace

SettingsWindow::SettingsWindow(QWidget* parent, SettingsLog log) : QWidget(parent, Qt::Window) {
    setObjectName(QStringLiteral("settings"));
    setWindowTitle(tr("Settings"));
    resize(980, 700);

    auto* outer = new QVBoxLayout(this);
    auto* body = new QHBoxLayout;
    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("settings.pages"));
    m_list->setAccessibleName(tr("Settings pages"));
    m_list->setMaximumWidth(180);
    m_list->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    body->addWidget(m_list);
    m_stack = new QStackedWidget(this);
    m_stack->setObjectName(QStringLiteral("settings.stack"));
    body->addWidget(m_stack, 1);
    outer->addLayout(body, 1);

    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto* saveButton = new QPushButton(tr("Save"), this);
    saveButton->setObjectName(QStringLiteral("settings.save"));
    saveButton->setToolTip(tr("Save the settings now (closing the window saves them too)"));
    connect(saveButton, &QPushButton::clicked, this, [this] { saveAll(); });
    buttons->addWidget(saveButton);
    auto* closeButton = new QPushButton(tr("Close"), this);
    closeButton->setObjectName(QStringLiteral("settings.close"));
    connect(closeButton, &QPushButton::clicked, this, [this] { closeWindow(); });
    buttons->addWidget(closeButton);
    outer->addLayout(buttons);

    for (SettingsPage* p : makePages(log)) addPage(p);
    connect(m_list, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);
    m_list->setCurrentRow(0);
    m_list->setMinimumWidth(m_list->sizeHintForColumn(0) + 2 * m_list->frameWidth() + 16);
}

void SettingsWindow::addPage(SettingsPage* page) {
    page->setParent(m_stack);
    page->setObjectName(QStringLiteral("settings.") + page->key());
    m_pages.push_back(page);
    m_stack->addWidget(page);
    auto* item = new QListWidgetItem(page->title(), m_list);
    item->setData(Qt::UserRole, page->key());
}

QStringList SettingsWindow::pageKeys() const {
    QStringList out;
    for (const SettingsPage* p : m_pages) out << p->key();
    return out;
}

SettingsPage* SettingsWindow::page(const QString& key) const {
    for (SettingsPage* p : m_pages) {
        if (p->key() == key) return p;
    }
    return nullptr;
}

SettingsPage* SettingsWindow::currentPage() const { return qobject_cast<SettingsPage*>(m_stack->currentWidget()); }

void SettingsWindow::showPage(const QString& key) {
    int row = 0;
    for (std::size_t i = 0; i < m_pages.size(); ++i) {
        if (m_pages[i]->key() == key) row = static_cast<int>(i);
    }
    m_list->setCurrentRow(row);
}

bool SettingsWindow::saveAll() {
    for (SettingsPage* p : m_pages) {
        p->store();
        if (p->dirty() && !p->save()) {
            showPage(p->key());
            return false;
        }
    }
    return true;
}

bool SettingsWindow::closeWindow() { return close(); }

void SettingsWindow::closeEvent(QCloseEvent* event) {
    if (!saveAll()) {  // stays open: the page's status says why
        event->ignore();
        return;
    }
    event->accept();
}

}  // namespace mdbridge::app::settings
