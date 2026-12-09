// mdbridge_gui_settings_tests: the Settings window and its Clusters page (milestone 9 C1, D16; src/app/gui/settings;
// docs/DIFFERENCES.md CL-08): the window's pages, RNAdo's *Settings…* and *Cluster profiles…*, and the counterparts
// of MDATK 0.1.4.1's tests/test_cluster_gui.py (named after them): a new profile edited, a similar cluster made by
// Duplicate, queues edited, run speeds learnt from a folder, saved per user (and on closing, also RNAdo's), the
// names checked before saving, values still being typed, a profiles file that cannot be read or holds odd values,
// the window on a small screen. Qt Test, offscreen.

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <QAction>
#include <QApplication>
#include <QDoubleSpinBox>
#include <QFontMetrics>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPointer>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>

#include "gui/dialogs/prompts.hpp"
#include "gui/settings/clusters_page.hpp"
#include "gui/settings/settings_window.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/workflow/clusters.hpp"
#include "rnado/rnado_window.hpp"

namespace fs = std::filesystem;
namespace core = mdbridge::core;
namespace app = mdbridge::app;
namespace clusters = mdbridge::workflow::clusters;
using app::settings::ClustersPage;
using app::settings::SettingsWindow;

namespace {

void writeFile(const fs::path& path, const std::string& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << bytes;
}

std::string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// MDATK's tests/test_cluster_profiles.py pmemd_out (finished, on an A100)
std::string pmemdOut(int natom, double sPerNs) {
    char line[160];
    std::string text = " Amber 24 PMEMD\n|                         CUDA Device Name: NVIDIA A100-SXM4-40GB\n\n";
    std::snprintf(line, sizeof line, " NATOM  = %8d NTYPES =      18\n", natom);
    text += line;
    text += "Molecular dynamics:\n     t       =   0.00000, dt      =   0.00400, vlimit  =  -1.00000\n"
            "|     Average timings for all steps:\n";
    std::snprintf(line, sizeof line, "|             ns/day =     540.00   seconds/ns =     %.2f\n", sPerNs);
    return text + line;
}

std::vector<std::string> names(const std::vector<clusters::Profile>& profiles) {
    std::vector<std::string> out;
    for (const clusters::Profile& p : profiles) out.push_back(p.name);
    return out;
}

// The settings window with its Clusters page.
struct Window {
    std::unique_ptr<SettingsWindow> window = std::make_unique<SettingsWindow>();
    ClustersPage* page = qobject_cast<ClustersPage*>(window->page(QStringLiteral("clusters")));

    Window() {
        window->show();
        if (!QTest::qWaitForWindowExposed(window.get())) qWarning("the window was not exposed");
    }
};

// Opens a queue cell as a double click does, on its tab; gives its editor.
QLineEdit* editCell(ClustersPage& page, int row, int column) {
    page.tabs()->setCurrentIndex(2);
    QTableWidget* table = page.queueTable();
    QTableWidgetItem* item = table->item(row, column);
    if (!item) return nullptr;
    table->setCurrentItem(item);
    table->editItem(item);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents();
    for (QLineEdit* edit : table->viewport()->findChildren<QLineEdit*>()) {
        if (edit->isVisible()) return edit;
    }
    return nullptr;
}

}  // namespace

class SettingsTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void windowAndPages();
    void rnadoOpensTheSettings();
    void newDuplicateEditLearnAndSave();
    void namesAreCheckedAndClosingSaves();
    void whatIsBeingTypedIsStored();
    void aProfilesFileThatCannotBeReadIsNotReplacedUnseen_data();
    void aProfilesFileThatCannotBeReadIsNotReplacedUnseen();
    void aProfilesFileEditedByHand();
    void entriesMdatkDoesNotKnowAreKept();
    void closingRnadoSavesTheClusterProfiles();
    void theWindowFitsASmallScreenWhateverTheProfileHolds();
    void screenshots();

private:
    QTemporaryDir m_config;
};

void SettingsTests::initTestCase() {
    QVERIFY(m_config.isValid());
    qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
    qputenv("APPDATA", m_config.path().toUtf8());
    qputenv("MDBRIDGE_SHELL_ENV", "0");
}

void SettingsTests::init() {  // every test starts without profiles
    std::error_code ec;
    fs::remove(clusters::profilesPath(), ec);
    fs::path backup = clusters::profilesPath();
    backup += ".unreadable";
    fs::remove(backup, ec);
}

// D16: the window's pages (Clusters, wave C1), one entry each; the page shown by key
void SettingsTests::windowAndPages() {
    Window w;
    QCOMPARE(w.window->windowTitle(), QStringLiteral("Settings"));
    QCOMPARE(w.window->pageKeys(), QStringList{QStringLiteral("clusters")});
    auto* list = w.window->findChild<QListWidget*>(QStringLiteral("settings.pages"));
    QVERIFY(list);
    QCOMPARE(list->count(), 1);
    QCOMPARE(list->item(0)->text(), QStringLiteral("Clusters"));
    QVERIFY(w.page);
    QCOMPARE(w.page->objectName(), QStringLiteral("settings.clusters"));
    w.window->showPage(QStringLiteral("nothing"));
    QCOMPARE(w.window->currentPage(), w.page);
    QVERIFY(!w.page->dirty());
    QVERIFY(w.window->closeWindow());  // nothing edited: nothing written
    QVERIFY(!fs::exists(clusters::profilesPath()));
}

// RNAdo's menu: Settings… and MDATK's Cluster profiles…, which opens the Clusters page
void SettingsTests::rnadoOpensTheSettings() {
    app::rnado::RnadoWindow rnado;
    rnado.show();
    QStringList menu;
    for (QAction* a : rnado.mainMenu()->actions()) menu << a->text();
    QVERIFY(menu.contains(QStringLiteral("Settings…")));
    QVERIFY(menu.contains(QStringLiteral("Cluster profiles…")));
    QCOMPARE(rnado.action(QStringLiteral("settings"))->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_Comma));
    QVERIFY(!rnado.settingsWindow());
    rnado.action(QStringLiteral("cluster_profiles"))->trigger();
    QPointer<SettingsWindow> window = rnado.settingsWindow();
    QVERIFY(window);
    QVERIFY(window->isVisible());
    QCOMPARE(window->currentPage()->key(), QStringLiteral("clusters"));
    rnado.action(QStringLiteral("settings"))->trigger();
    QCOMPARE(rnado.settingsWindow(), window.data());  // one window
    QVERIFY(window->closeWindow());
    QTRY_VERIFY(window.isNull());  // deleted on close
    QVERIFY(!rnado.settingsWindow());
}

void SettingsTests::newDuplicateEditLearnAndSave() {
    Window w;
    ClustersPage& p = *w.page;
    QVERIFY(p.profiles().empty());
    QVERIFY(!p.editor()->isEnabled());
    p.newProfile();
    QCOMPARE(p.current(), std::optional<int>(0));
    QVERIFY(p.editor()->isEnabled());
    QCOMPARE(p.nameEdit()->text(), QStringLiteral("New cluster"));
    p.nameEdit()->setText(QStringLiteral("Grace"));
    p.cushionBox()->setValue(12);
    p.headerEdit()->setPlainText(QStringLiteral("#SBATCH --gres=gpu:a100:1\nmodule load Amber/24"));
    p.queueTable()->setRowCount(0);
    p.addQueue();
    p.queueTable()->item(0, 0)->setText(QStringLiteral("gpu"));
    p.queueTable()->item(0, 2)->setText(QStringLiteral("#SBATCH --partition=gpu"));
    p.addQueue();
    p.queueTable()->item(1, 0)->setText(QStringLiteral("long"));
    p.queueTable()->item(1, 1)->setText(QStringLiteral("168"));
    p.queueTable()->item(1, 2)->setText(QStringLiteral("#SBATCH --partition=long; #SBATCH --qos=long"));
    QTemporaryDir runs;
    writeFile(core::pathFromUtf8(runs.path().toStdString()) / "prod-001.out", pmemdOut(52345, 159.73));
    QCOMPARE(p.learnFromFolder(runs.path()).size(), std::size_t{1});
    p.duplicate();  // FASTER: very similar, not identical
    QCOMPARE(p.current(), std::optional<int>(1));
    QCOMPARE(p.nameEdit()->text(), QStringLiteral("Grace copy"));
    p.nameEdit()->setText(QStringLiteral("FASTER"));
    p.gpuEdit()->setText(QStringLiteral("A40"));
    p.headerEdit()->setPlainText(QStringLiteral("#SBATCH --gres=gpu:a40:1\nmodule load Amber/24"));
    QVERIFY(p.save());
    const std::vector<clusters::Profile> back = clusters::loadProfiles();
    QCOMPARE(names(back), (std::vector<std::string>{"Grace", "FASTER"}));
    const clusters::Profile& grace = back[0];
    const clusters::Profile& faster = back[1];
    QCOMPARE(grace.cushion, 12.0);
    QCOMPARE(grace.gpu, std::string("A100"));
    QVERIFY(grace.header.starts_with("#SBATCH --gres=gpu:a100:1"));
    QCOMPARE(grace.queues.size(), std::size_t{2});
    QCOMPARE(grace.queues[0].name, std::string("gpu"));
    QCOMPARE(grace.queues[0].maxHours, 48.0);
    QCOMPARE(grace.queues[0].directives, std::string("#SBATCH --partition=gpu"));
    QCOMPARE(grace.queues[1].maxHours, 168.0);
    QCOMPARE(grace.queues[1].directives, std::string("#SBATCH --partition=long\n#SBATCH --qos=long"));
    QCOMPARE(grace.benchmarks.size(), std::size_t{1});
    QCOMPARE(grace.benchmarks[0].atoms, std::int64_t{52345});
    QCOMPARE(grace.benchmarks[0].sPerNs, 159.73);
    QCOMPARE(faster.gpu, std::string("A40"));
    QVERIFY(faster.queues == grace.queues && faster.benchmarks == grace.benchmarks);
    QVERIFY(faster.speeds().empty());  // the A100 runs do not count on the A40
    // selecting the other profile shows its values
    p.profileList()->setCurrentRow(0);
    QCOMPARE(p.nameEdit()->text(), QStringLiteral("Grace"));
    QCOMPARE(p.speedTable()->rowCount(), 1);
    QCOMPARE(p.speedTable()->item(0, 2)->text(), QStringLiteral("52,345"));
    QCOMPARE(p.speedTable()->item(0, 4)->text(), QStringLiteral("159.7"));
}

void SettingsTests::namesAreCheckedAndClosingSaves() {
    Window w;
    ClustersPage& p = *w.page;
    p.newProfile();
    p.newProfile();
    p.nameEdit()->setText(QStringLiteral("Grace"));
    p.profileList()->setCurrentRow(0);
    p.nameEdit()->setText(QStringLiteral("Grace"));
    QVERIFY(!p.save());
    QVERIFY2(p.statusText().contains(QStringLiteral("names used twice: Grace")), qPrintable(p.statusText()));
    QVERIFY(clusters::loadProfiles().empty());
    QVERIFY(!w.window->closeWindow());  // cannot be saved: stays open, on the page
    QVERIFY(w.window->isVisible());
    p.nameEdit()->setText(QStringLiteral("FASTER"));
    QVERIFY(w.window->closeWindow());  // closing saves
    QCOMPARE(names(clusters::loadProfiles()), (std::vector<std::string>{"FASTER", "Grace"}));
    p.deleteProfile();
    QVERIFY(p.save());
    QCOMPARE(names(clusters::loadProfiles()), std::vector<std::string>{"Grace"});
    p.nameEdit()->setText(QString());
    QVERIFY(!p.save());
    QVERIFY(p.statusText().contains(QStringLiteral("a profile has no name")));
    p.nameEdit()->setText(QStringLiteral("Grace"));
    p.queueTable()->setCurrentCell(0, 0);
    p.removeQueue();
    p.queueTable()->setCurrentCell(0, 0);
    p.removeQueue();
    QVERIFY(!p.save());
    QVERIFY(p.statusText().contains(QStringLiteral("Grace: no queue")));
}

// A queue cell still open, a cushion typed and not entered: Save, another profile and closing the window take them
void SettingsTests::whatIsBeingTypedIsStored() {
    Window w;
    ClustersPage& p = *w.page;
    p.newProfile();
    p.newProfile();
    QCOMPARE(p.current(), std::optional<int>(1));
    QVERIFY(p.save());
    QLineEdit* entry = editCell(p, 0, 1);  // Max hours of the first queue, then Save
    QVERIFY(entry);
    entry->setText(QStringLiteral("72"));
    QVERIFY(p.save());
    QCOMPARE(clusters::loadProfiles()[1].queues[0].maxHours, 72.0);
    entry = editCell(p, 1, 0);  // a queue's name, then another profile is selected
    QVERIFY(entry);
    entry->setText(QStringLiteral("week"));
    p.profileList()->setCurrentRow(0);
    QCOMPARE(p.profiles()[1].queues[1].name, std::string("week"));
    QCOMPARE(p.profiles()[0].queues[1].name, std::string("long"));
    QCOMPARE(p.current(), std::optional<int>(0));
    entry = editCell(p, 0, 2);  // the window is closed while a cell is open
    QVERIFY(entry);
    entry->setText(QStringLiteral("#SBATCH --partition=a100"));
    QVERIFY(w.window->closeWindow());
    QCOMPARE(clusters::loadProfiles()[0].queues[0].directives, std::string("#SBATCH --partition=a100"));
    // a cushion typed, not entered, and the window closed
    w.window->show();
    p.cushionBox()->setFocus();
    p.cushionBox()->selectAll();
    QTest::keyClicks(p.cushionBox(), QStringLiteral("15"));
    QVERIFY(!p.dirty());
    QVERIFY(w.window->closeWindow());
    const std::vector<clusters::Profile> saved = clusters::loadProfiles();
    QCOMPARE(saved[0].cushion, 15.0);
    QCOMPARE(saved[1].cushion, 10.0);
    QCOMPARE(saved[1].queues[1].name, std::string("week"));
    // a limit that is no number above zero is not taken: the cell keeps its value
    w.window->show();
    QCOMPARE(p.current(), std::optional<int>(0));
    p.queueTable()->item(0, 1)->setText(QStringLiteral("-3"));
    QCOMPARE(p.queueTable()->item(0, 1)->text(), QStringLiteral("48"));
    p.queueTable()->item(0, 1)->setText(QStringLiteral("inf"));
    QCOMPARE(p.queueTable()->item(0, 1)->text(), QStringLiteral("48"));
    p.queueTable()->item(0, 1)->setText(QStringLiteral("1.5"));
    QVERIFY(p.save());
    QCOMPARE(clusters::loadProfiles()[0].queues[0].maxHours, 1.5);
}

namespace {
const char* const kGrace = R"([[profile]]
name = "Grace"
header = "#SBATCH --nodes=1"
gpu = "A100"

[[profile.queues]]
name = "gpu"
max_hours = 48.0
directives = "#SBATCH --partition=gpu"

[[profile.benchmarks]]
gpu = "NVIDIA A100"
atoms = 50000
dt = 0.004
s_per_ns = 300
when = "2026-01-01"
source = "/x/prod.out"
)";

std::string replaced(std::string text, const std::string& from, const std::string& to) {
    for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}
}  // namespace

void SettingsTests::aProfilesFileThatCannotBeReadIsNotReplacedUnseen_data() {
    QTest::addColumn<QByteArray>("broken");
    QTest::newRow("typo") << QByteArray::fromStdString(replaced(kGrace, "gpu = \"A100\"", "gpu = \"A100"));
    QTest::newRow("latin-1") << QByteArray::fromStdString(replaced(kGrace, "Grace", "Gr\xe4" "ce"));
    QTest::newRow("table") << QByteArray::fromStdString(replaced(kGrace, "[[profile]]", "[profile]"));
}

void SettingsTests::aProfilesFileThatCannotBeReadIsNotReplacedUnseen() {
    QFETCH(QByteArray, broken);
    const fs::path path = clusters::profilesPath();
    writeFile(path, broken.toStdString());
    fs::path backup = path;
    backup += ".unreadable";
    Window w;
    ClustersPage& p = *w.page;
    QVERIFY(p.profiles().empty());
    QVERIFY2(p.statusText().contains(QStringLiteral("Could not read")), qPrintable(p.statusText()));
    QVERIFY(!p.unreadable().isEmpty());
    QVERIFY(w.window->closeWindow());  // nothing edited: closing leaves the file alone
    QCOMPARE(readFile(path), broken.toStdString());
    QVERIFY(!fs::exists(backup));
    w.window->show();
    p.newProfile();
    QVERIFY(p.save());
    QVERIFY2(p.statusText().contains(QStringLiteral(".unreadable")), qPrintable(p.statusText()));
    QCOMPARE(readFile(backup), broken.toStdString());  // the user's profiles are still there
    QCOMPARE(names(clusters::loadProfiles()), std::vector<std::string>{"New cluster"});
    QVERIFY(p.save());
    QVERIFY(!p.statusText().contains(QStringLiteral(".unreadable")));
}

// Numbers written as text or as integers, text written as a number: the page shows the profile, and a run speed
// written as an integer can be removed
void SettingsTests::aProfilesFileEditedByHand() {
    std::string text = replaced(replaced(replaced(kGrace, "name = \"Grace\"", "name = 5"), "max_hours = 48.0",
                                         "max_hours = \"72\""),
                                "header = \"#SBATCH --nodes=1\"", "header = 7");
    text += "\n[[profile.queues]]\nname = \"long\"\nmax_hours = \"a week\"\n"
            "\n[[profile.benchmarks]]\ngpu = \"NVIDIA A100\"\natoms = \"many\"\ndt = 0.004\ns_per_ns = 200.0\n";
    writeFile(clusters::profilesPath(), text);
    Window w;
    ClustersPage& p = *w.page;
    QVERIFY(p.unreadable().isEmpty());
    QCOMPARE(p.current(), std::optional<int>(0));
    QCOMPARE(p.nameEdit()->text(), QStringLiteral("5"));
    QCOMPARE(p.headerEdit()->toPlainText(), QStringLiteral("7"));
    QTableWidget* q = p.queueTable();
    QCOMPARE(q->rowCount(), 2);
    QCOMPARE(q->item(0, 0)->text(), QStringLiteral("gpu"));
    QCOMPARE(q->item(0, 1)->text(), QStringLiteral("72"));
    QCOMPARE(q->item(0, 2)->text(), QStringLiteral("#SBATCH --partition=gpu"));
    QCOMPARE(q->item(1, 1)->text(), QStringLiteral("48"));
    QCOMPARE(p.speedTable()->rowCount(), 1);
    QCOMPARE(p.speedTable()->item(0, 2)->text(), QStringLiteral("50,000"));
    QCOMPARE(p.speedTable()->item(0, 4)->text(), QStringLiteral("300.0"));
    p.speedTable()->selectAll();
    p.removeSpeeds();
    QCOMPARE(p.speedTable()->rowCount(), 0);
    QVERIFY(p.profiles()[0].benchmarks.empty());
    QVERIFY(p.dirty());
}

// CL-01: entries MDATK does not know (of the file, a profile, a queue) stay through the page's save
void SettingsTests::entriesMdatkDoesNotKnowAreKept() {
    writeFile(clusters::profilesPath(), std::string("note = \"mine\"\n\n") + kGrace + "\nqos = \"high\"\n");
    std::string text = readFile(clusters::profilesPath());
    text = replaced(text, "directives = \"#SBATCH --partition=gpu\"\n", "directives = \"#SBATCH --partition=gpu\"\nnodes = 2\n");
    writeFile(clusters::profilesPath(), text);
    Window w;
    ClustersPage& p = *w.page;
    p.gpuEdit()->setText(QStringLiteral("H100"));
    p.addQueue();
    QVERIFY(p.save());
    const clusters::ProfilesFile back = clusters::readProfiles();
    QCOMPARE(back.extra.size(), std::size_t{1});
    QCOMPARE(back.profiles[0].gpu, std::string("H100"));
    QCOMPARE(back.profiles[0].queues.size(), std::size_t{2});
    QCOMPARE(back.profiles[0].queues[0].extra.size(), std::size_t{1});
    QVERIFY(back.profiles[0].queues[1].extra.empty());
}

void SettingsTests::closingRnadoSavesTheClusterProfiles() {
    auto rnado = std::make_unique<app::rnado::RnadoWindow>();
    rnado->show();
    rnado->openSettings(QStringLiteral("clusters"));
    QPointer<SettingsWindow> window = rnado->settingsWindow();
    auto* p = qobject_cast<ClustersPage*>(window->page(QStringLiteral("clusters")));
    p->newProfile();
    p->newProfile();
    p->nameEdit()->setText(QStringLiteral("New cluster"));  // the name of the other profile: cannot be saved
    QVERIFY(!rnado->close());
    QVERIFY(rnado->isVisible());
    QCOMPARE(rnado->settingsWindow(), window.data());
    QVERIFY(p->statusText().contains(QStringLiteral("names used twice")));
    QVERIFY(clusters::loadProfiles().empty());
    p->nameEdit()->setText(QStringLiteral("Grace"));
    QVERIFY(rnado->close());  // RNAdo closes: the profiles are saved first
    QCOMPARE(names(clusters::loadProfiles()), (std::vector<std::string>{"New cluster", "Grace"}));
    QTRY_VERIFY(window.isNull());
    // the log says so
    rnado = std::make_unique<app::rnado::RnadoWindow>();
    rnado->show();
    rnado->openSettings();
    auto* again = qobject_cast<ClustersPage*>(rnado->settingsWindow()->page(QStringLiteral("clusters")));
    QCOMPARE(again->profiles().size(), std::size_t{2});
    again->deleteProfile();
    rnado.reset();  // destroyed without being asked to close: the profiles are saved still
    QCOMPARE(names(clusters::loadProfiles()), std::vector<std::string>{"Grace"});
}

// A long line of the job header or of a queue's directives scrolls; the window fits a 1000 x 720 screen. The
// width is counted in characters of the window's font (125 of 8 px): CI's Windows runner has no fonts, and Qt's
// fallback there is half as wide again as a desktop's
void SettingsTests::theWindowFitsASmallScreenWhateverTheProfileHolds() {
    Window w;
    ClustersPage& p = *w.page;
    p.newProfile();
    QString header = QStringLiteral("#SBATCH --nodes=1\nexport PATH=");
    for (int k = 0; k < 40; ++k) header += QStringLiteral("/opt/amber24/bin:");
    header += QStringLiteral("$PATH\n");
    for (int k = 0; k < 40; ++k) header += QStringLiteral("module load tool%1\n").arg(k);
    p.headerEdit()->setPlainText(header);
    p.addQueue();
    QStringList constraints;
    for (int k = 0; k < 30; ++k) constraints << QStringLiteral("#SBATCH --constraint=feature%1").arg(k);
    p.queueTable()->item(p.queueTable()->rowCount() - 1, 2)->setText(constraints.join(QStringLiteral("; ")));
    for (int k = 0; k < 12; ++k) p.addQueue();
    QApplication::processEvents();
    const QSize minimum = w.window->minimumSizeHint();
    // on failure: the widest parts and the font, to see what set the width
    QString widest;
    for (QWidget* c : w.window->findChildren<QWidget*>()) {
        const QSize m = c->minimumSizeHint().expandedTo(c->minimumSize());
        if (m.width() > 250) {
            widest += QStringLiteral("; %1 '%2' %3").arg(QString::fromLatin1(c->metaObject()->className()), c->objectName())
                          .arg(m.width());
        }
    }
    const QFontMetrics metrics(w.window->font());
    QVERIFY2(minimum.width() <= 125 * std::max(8, metrics.averageCharWidth()) && minimum.height() <= 720,
             qPrintable(QStringLiteral("%1 x %2 (font %3 %4 pt, average character %5 px%6)")
                            .arg(minimum.width())
                            .arg(minimum.height())
                            .arg(w.window->font().family())
                            .arg(w.window->font().pointSizeF())
                            .arg(metrics.averageCharWidth())
                            .arg(widest)));
}

void SettingsTests::screenshots() {
    Window w;
    ClustersPage& p = *w.page;
    p.newProfile();
    p.nameEdit()->setText(QStringLiteral("Grace"));
    QTemporaryDir runs;
    writeFile(core::pathFromUtf8(runs.path().toStdString()) / "prod-001.out", pmemdOut(52345, 159.73));
    p.learnFromFolder(runs.path());
    QTest::qWait(100);
    const fs::path dir = MDBRIDGE_GUI_SCREENSHOT_DIR;
    std::error_code ec;
    fs::create_directories(dir, ec);
    for (int tab = 0; tab < 3; ++tab) {
        p.tabs()->setCurrentIndex(tab);
        QApplication::processEvents();
        const fs::path file = dir / ("settings-clusters-" + std::to_string(tab) + ".png");
        QVERIFY(w.window->grab().save(QString::fromStdString(core::pathToUtf8(file))));
    }
    QVERIFY(w.window->closeWindow());
}

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    SettingsTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "test_settings.moc"
