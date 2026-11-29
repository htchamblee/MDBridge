#include "rnado/launch.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <system_error>

#include <QCoreApplication>
#include <QDateTime>
#include <QPointer>

#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/process.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace mdbridge::app::rnado {

namespace fs = std::filesystem;

namespace {

std::mutex g_overrideMutex;
std::vector<std::string> g_override;  // setRnadoProgramForTests

bool inside(const std::string& path, const std::string& folder) {
    std::error_code ec;
    const fs::path p = fs::weakly_canonical(core::pathFromUtf8(path), ec);
    const fs::path f = fs::weakly_canonical(core::pathFromUtf8(folder), ec);
    const std::string ps = core::pathToUtf8(p.lexically_normal());
    std::string fs_ = core::pathToUtf8(f.lexically_normal());
    while (fs_.size() > 1 && (fs_.back() == '/' || fs_.back() == '\\')) fs_.pop_back();
    return ps == fs_ || (ps.size() > fs_.size() && ps.compare(0, fs_.size(), fs_) == 0 &&
                         (ps[fs_.size()] == '/' || ps[fs_.size()] == '\\'));
}

std::string quoted(const std::string& arg) {
    if (!arg.empty() && arg.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789@%+=:,./-_") ==
                            std::string::npos) {
        return arg;
    }
    std::string out = "'";
    for (char c : arg) {
        if (c == '\'') out += "'\"'\"'";
        else out += c;
    }
    return out + "'";
}

void setVariable(std::vector<std::pair<std::string, std::string>>& env, const std::string& name, const std::string& value) {
    for (auto& [n, v] : env) {
        if (n == name) {
            v = value;
            return;
        }
    }
    env.emplace_back(name, value);
}

QString statusText(int code) {
    return code < 0 ? QStringLiteral("signal %1").arg(-code) : QStringLiteral("exit status %1").arg(code);
}

}  // namespace

std::string_view launchModeName(LaunchMode mode) {
    switch (mode) {
    case LaunchMode::Program: return "program";
    case LaunchMode::AppImage: return "appimage";
    case LaunchMode::AppImageExtracted: return "appimage-extracted";
    }
    return "program";
}

LaunchEnvironment LaunchEnvironment::current() {
    LaunchEnvironment e;
    e.appimage = core::process::environmentVariable("APPIMAGE");
    e.appdir = core::process::environmentVariable("APPDIR");
    e.extractAndRun = !core::process::environmentVariable("APPIMAGE_EXTRACT_AND_RUN").empty();
    if (QCoreApplication::instance() != nullptr) {
        e.executable = QCoreApplication::applicationFilePath().toStdString();
    }
#ifndef _WIN32
    if (e.executable.empty()) {
        std::error_code ec;
        e.executable = fs::read_symlink("/proc/self/exe", ec).string();
    }
    if (!e.appdir.empty()) {  // os.path.ismount: another device than its parent, or the root
        struct stat self {};
        struct stat parent {};
        const std::string up = e.appdir + "/..";
        if (::stat(e.appdir.c_str(), &self) == 0 && ::stat(up.c_str(), &parent) == 0) {
            e.appdirMounted = self.st_dev != parent.st_dev || self.st_ino == parent.st_ino;
        }
    }
#endif
    return e;
}

LaunchMode launchMode(const LaunchEnvironment& e) {
    if (e.appimage.empty() || e.appdir.empty() || e.executable.empty() || !inside(e.executable, e.appdir)) {
        return LaunchMode::Program;
    }
    if (e.extractAndRun || !e.appdirMounted) return LaunchMode::AppImageExtracted;
    return LaunchMode::AppImage;
}

std::string LaunchCommand::text() const {
    std::string out;
    for (const std::string& a : argv) {
        if (!out.empty()) out += ' ';
        out += quoted(a);
    }
    return out;
}

void setRnadoProgramForTests(std::vector<std::string> prefix) {
    const std::lock_guard<std::mutex> lock(g_overrideMutex);
    g_override = std::move(prefix);
}

LaunchCommand rnadoCommand(const fs::path& project, std::string_view tool, std::optional<LaunchMode> mode,
                           const LaunchEnvironment& environment) {
    if (!tool.empty() && std::find(kTools.begin(), kTools.end(), tool) == kTools.end()) {
        throw std::invalid_argument("unknown RNAdo tool '" + std::string(tool) + "' (known: wizard, pdb, builder)");
    }
    const LaunchMode how = mode ? *mode : launchMode(environment);
    LaunchCommand command;
    std::vector<std::string> prefix;
    {
        const std::lock_guard<std::mutex> lock(g_overrideMutex);
        prefix = g_override;
    }
    if (!prefix.empty()) {
        command.argv = prefix;
    } else if (how != LaunchMode::Program) {
        command.argv = {environment.appimage, "rnado"};
    } else {
#ifdef _WIN32
        // the programs share one directory: rnado-gui.exe next to this one
        command.argv = {core::pathToUtf8(core::pathFromUtf8(environment.executable).parent_path() / "rnado-gui.exe")};
#else
        command.argv = {environment.executable, "rnado"};
#endif
    }
    if (!project.empty()) {
        std::error_code ec;
        const fs::path absolute = fs::absolute(project, ec);
        command.argv.push_back(core::pathToUtf8(ec ? project : absolute));
    }
    if (!tool.empty()) {
        command.argv.emplace_back("--open");
        command.argv.emplace_back(tool);
    }
    command.environment = core::process::childEnvironment();
    if (how == LaunchMode::AppImageExtracted && prefix.empty()) {
        // without FUSE the AppImage runs only extracted: RNAdo's runtime reuses this program's
        // directory (same name) and must leave it in place when RNAdo ends
        setVariable(command.environment, "APPIMAGE_EXTRACT_AND_RUN", "1");
        setVariable(command.environment, "NO_CLEANUP", "1");
    }
    return command;
}

// ---- the started process ----------------------------------------------------------------------------

RnadoProcess::RnadoProcess(QObject* parent, LaunchCommand command, std::function<void()> onStarted,
                           std::function<void(const QString&)> onFailed, int watchMs)
    : QObject(parent), m_command(std::move(command)), m_onStarted(std::move(onStarted)), m_onFailed(std::move(onFailed)) {
    m_deadline = QDateTime::currentMSecsSinceEpoch() + watchMs;
    m_timer.setInterval(200);
    connect(&m_timer, &QTimer::timeout, this, &RnadoProcess::check);
}

RnadoProcess::~RnadoProcess() {
#ifdef _WIN32
    if (m_handle != nullptr) CloseHandle(static_cast<HANDLE>(m_handle));
#endif
}

RnadoProcess* RnadoProcess::start(const LaunchCommand& command, std::function<void()> onStarted,
                                  std::function<void(const QString& why)> onFailed, int watchMs) {
    if (command.argv.empty()) throw std::invalid_argument("no RNAdo command");
    auto* process = new RnadoProcess(QCoreApplication::instance(), command, std::move(onStarted), std::move(onFailed), watchMs);
#ifdef _WIN32
    std::wstring commandLine = core::pathFromUtf8(core::process::windowsCommandLine(command.argv)).wstring();
    std::wstring block;
    for (const auto& [name, value] : command.environment) {
        block += core::pathFromUtf8(name).wstring() + L"=" + core::pathFromUtf8(value).wstring();
        block += L'\0';
    }
    block += L'\0';
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION info{};
    const std::wstring program = core::pathFromUtf8(command.argv.front()).wstring();
    if (!CreateProcessW(program.c_str(), commandLine.data(), nullptr, nullptr, FALSE,
                        CREATE_UNICODE_ENVIRONMENT | CREATE_NEW_PROCESS_GROUP, block.data(), nullptr, &startup, &info)) {
        const DWORD code = GetLastError();
        delete process;
        throw std::runtime_error("[WinError " + std::to_string(code) + "] " +
                                 std::system_category().message(static_cast<int>(code)) + ": '" + command.argv.front() + "'");
    }
    CloseHandle(info.hThread);
    process->m_handle = info.hProcess;
#else
    // everything the child needs, prepared before fork (only async-signal-safe calls after it)
    std::vector<std::string> args = command.argv;
    std::vector<char*> argp;
    for (std::string& a : args) argp.push_back(a.data());
    argp.push_back(nullptr);
    std::vector<std::string> envText;
    for (const auto& [name, value] : command.environment) envText.push_back(name + "=" + value);
    std::vector<char*> envp;
    for (std::string& e : envText) envp.push_back(e.data());
    envp.push_back(nullptr);
    std::string program = args.front();
    if (program.find('/') == std::string::npos) {
        if (const std::optional<std::string> found = core::process::which(program)) program = *found;
    }
    int report[2] = {-1, -1};
    if (::pipe2(report, O_CLOEXEC) != 0) {
        const int code = errno;
        delete process;
        throw std::runtime_error(std::string("[Errno ") + std::to_string(code) + "] " + std::strerror(code));
    }
    const long maxFd = std::min<long>(::sysconf(_SC_OPEN_MAX) > 0 ? ::sysconf(_SC_OPEN_MAX) : 1024, 65536);
    const pid_t pid = ::fork();
    if (pid < 0) {
        const int code = errno;
        ::close(report[0]);
        ::close(report[1]);
        delete process;
        throw std::runtime_error(std::string("[Errno ") + std::to_string(code) + "] " + std::strerror(code));
    }
    if (pid == 0) {
        ::setsid();  // a session of its own: closing the analysis window's terminal does not end RNAdo
        const int devnull = ::open("/dev/null", O_RDONLY);
        if (devnull >= 0 && devnull != 0) {
            ::dup2(devnull, 0);
            ::close(devnull);
        }
        // close_fds: no descriptor beyond 0-2 (an AppImage's keepalive pipe, its fd on the mount)
        for (long fd = 3; fd < maxFd; ++fd) {
            if (fd != report[1]) ::close(static_cast<int>(fd));
        }
        ::execve(program.c_str(), argp.data(), envp.data());
        const int code = errno;
        const ssize_t ignored = ::write(report[1], &code, sizeof code);
        (void)ignored;
        ::_exit(127);
    }
    ::close(report[1]);
    int execError = 0;
    ssize_t got = 0;
    do {
        got = ::read(report[0], &execError, sizeof execError);
    } while (got < 0 && errno == EINTR);
    ::close(report[0]);
    if (got == static_cast<ssize_t>(sizeof execError)) {
        int status = 0;
        ::waitpid(pid, &status, 0);
        delete process;
        throw std::runtime_error(std::string("[Errno ") + std::to_string(execError) + "] " + std::strerror(execError) +
                                 ": '" + command.argv.front() + "'");
    }
    process->m_pid = pid;
#endif
    process->m_timer.start();
    return process;
}

std::optional<int> RnadoProcess::poll() {
#ifdef _WIN32
    if (m_handle == nullptr) return 0;
    if (WaitForSingleObject(static_cast<HANDLE>(m_handle), 0) != WAIT_OBJECT_0) return std::nullopt;
    DWORD code = 0;
    GetExitCodeProcess(static_cast<HANDLE>(m_handle), &code);
    return static_cast<int>(code);
#else
    if (m_pid < 0) return 0;
    int status = 0;
    const pid_t r = ::waitpid(m_pid, &status, WNOHANG);
    if (r == 0) return std::nullopt;
    m_pid = -1;
    if (r < 0) return 0;  // not ours any more (reaped elsewhere)
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return -WTERMSIG(status);
    return 0;
#endif
}

void RnadoProcess::check() {
    const std::optional<int> code = poll();
    if (!m_reported && (code || QDateTime::currentMSecsSinceEpoch() >= m_deadline)) {
        m_reported = true;
        if (code && *code != 0) {
            if (m_onFailed) {
                m_onFailed(tr("RNAdo ended right after it started (%1). Its messages, if any, are on the standard error "
                              "of this program (the terminal it was started from).\n\nCommand: %2")
                               .arg(statusText(*code), QString::fromStdString(m_command.text())));
            }
        } else if (m_onStarted) {
            m_onStarted();
        }
        m_onStarted = {};
        m_onFailed = {};
        m_timer.setInterval(1000);  // then reaped once it ends (0.1.2 REAP_S)
    }
    if (code) {
        m_timer.stop();
        deleteLater();
    }
}

}  // namespace mdbridge::app::rnado
