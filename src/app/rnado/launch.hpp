#pragma once
// Starting RNAdo as a program of its own from the analysis window's *Open in RNAdo…* (milestone 7
// W3-A; MDATK 0.1.2 gui/launch.py, which has 0.0.11's release-review fixes).
//
// How it is started follows how MDBridge runs (launchMode()): from the AppImage (`$APPIMAGE rnado
// …`) only when MDBridge itself runs from it (its executable lies in $APPDIR; APPIMAGE and APPDIR
// alone are not enough, a terminal started from another AppImage passes them on), with
// APPIMAGE_EXTRACT_AND_RUN=1 and NO_CLEANUP=1 when the AppImage runs extracted (no FUSE, or $APPDIR
// no mount point), so RNAdo reuses the extracted directory and leaves it in place; otherwise the RNAdo
// program next to this one (Windows: rnado-gui.exe; elsewhere this program as `mdbridge rnado`).
// RNAdo gets the user's environment (core::process::childEnvironment: without the AppImage's
// additions, with the user's own QT_QPA_PLATFORM), a session of its own, standard input from the
// null device and no other descriptor of this process (an AppImage's keepalive pipe would keep its
// mount alive). The start is watched for 3 s: RNAdo ending with an error status (or a signal)
// within that time did not start; afterwards it is reaped when it ends, so it never stays a
// defunct process of the analysis window.

#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <QObject>
#include <QString>
#include <QTimer>

namespace mdbridge::app::rnado {

// What `rnado --open` opens next to the planner (0.1.2 TOOLS).
inline constexpr std::array<std::string_view, 3> kTools{"wizard", "pdb", "builder"};
// RNAdo ending with an error status within this time did not start (0.1.2 START_S).
inline constexpr int kStartWatchMs = 3000;

enum class LaunchMode { Program, AppImage, AppImageExtracted };
std::string_view launchModeName(LaunchMode mode);

// What launchMode() looks at.
struct LaunchEnvironment {
    std::string appimage;     // $APPIMAGE
    std::string appdir;       // $APPDIR
    std::string executable;   // this program's executable
    bool extractAndRun = false;  // $APPIMAGE_EXTRACT_AND_RUN set
    bool appdirMounted = true;   // $APPDIR is a mount point
    static LaunchEnvironment current();
};
LaunchMode launchMode(const LaunchEnvironment& environment = LaunchEnvironment::current());

struct LaunchCommand {
    std::vector<std::string> argv;
    std::vector<std::pair<std::string, std::string>> environment;
    std::string text() const;  // shlex.join-like, for the messages
};

// rnado_command: the command that starts RNAdo on `project` ("" for an empty plan), opening `tool`
// (one of kTools, "" for none) as well. Throws std::invalid_argument for an unknown tool.
LaunchCommand rnadoCommand(const std::filesystem::path& project, std::string_view tool = {},
                           std::optional<LaunchMode> mode = std::nullopt,
                           const LaunchEnvironment& environment = LaunchEnvironment::current());

// Tests: the program that stands for RNAdo (its arguments then are those after `rnado`); empty
// to use the real one.
void setRnadoProgramForTests(std::vector<std::string> prefix);

// A started RNAdo, watched (0.1.2 launch_rnado + watch_start). The object deletes itself once RNAdo
// has ended and been reaped (it is a child of the application object, not of a window, so a
// window closed meanwhile leaves it alone; the callbacks are not called after the application
// object goes).
class RnadoProcess : public QObject {
    Q_OBJECT

public:
    // Starts `command` without waiting for it; throws std::runtime_error with the OS's reason when
    // it cannot start. `onStarted()` once RNAdo still runs after `watchMs` (or ended with status
    // 0 before), `onFailed(why)` when it ended with an error status or a signal before.
    static RnadoProcess* start(const LaunchCommand& command, std::function<void()> onStarted,
                               std::function<void(const QString& why)> onFailed, int watchMs = kStartWatchMs);
    ~RnadoProcess() override;

private:
    RnadoProcess(QObject* parent, LaunchCommand command, std::function<void()> onStarted,
                 std::function<void(const QString&)> onFailed, int watchMs);
    void check();
    std::optional<int> poll();  // the exit status once ended (negative: the signal)

    LaunchCommand m_command;
    std::function<void()> m_onStarted;
    std::function<void(const QString&)> m_onFailed;
    QTimer m_timer;
    qint64 m_deadline = 0;  // ms since the epoch of QDateTime
    bool m_reported = false;
#ifdef _WIN32
    void* m_handle = nullptr;
#else
    int m_pid = -1;
#endif
};

}  // namespace mdbridge::app::rnado
