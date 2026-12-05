#include "mdbridge/core/project_io.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <map>
#include <memory>
#include <string>
#include <cstdio>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "mdbridge/core/clock.hpp"
#include "mdbridge/core/ntpath.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/text.hpp"
#include "mdbridge/core/toml_writer.hpp"
#include "mdbridge/version.hpp"
#include "project_internal.hpp"

#include <atomic>
#include <random>

#ifdef _WIN32
#include <cwchar>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace mdbridge::core {

namespace fs = std::filesystem;

namespace detail {

namespace {

std::recursive_mutex& projectMutex() {
    static std::recursive_mutex mutex;
    return mutex;
}

bool endsWithIgnoringCase(std::string_view text, std::string_view suffix) {
    if (text.size() < suffix.size()) {
        return false;
    }
    return std::equal(suffix.begin(), suffix.end(), text.end() - static_cast<std::ptrdiff_t>(suffix.size()),
                      [](char a, char b) {
                          auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
                          return lower(a) == lower(b);
                      });
}

struct FileCloser {
    void operator()(std::FILE* file) const { std::fclose(file); }
};
using File = std::unique_ptr<std::FILE, FileCloser>;

File openFile(const fs::path& path, const char* mode) {
#ifdef _WIN32
    std::wstring wmode(mode, mode + std::char_traits<char>::length(mode));
    return File(_wfopen(path.c_str(), wmode.c_str()));
#else
    return File(std::fopen(path.c_str(), mode));
#endif
}

[[noreturn]] void throwFileError(const char* what, const fs::path& path, int error) {
    throw fs::filesystem_error(what, path, std::error_code(error ? error : EIO, std::generic_category()));
}

}  // namespace

std::string readFileBytes(const fs::path& path) {
    errno = 0;
    File file = openFile(path, "rb");
    if (!file) {
        throwFileError("cannot open the file", path, errno);
    }
    std::string bytes;
    char buffer[65536];
    std::size_t n = 0;
    while ((n = std::fread(buffer, 1, sizeof buffer, file.get())) > 0) {
        bytes.append(buffer, n);
    }
    if (std::ferror(file.get())) {
        throwFileError("cannot read the file", path, errno);
    }
    return bytes;
}

std::string displayPath(const fs::path& path) { return pathToUtf8(path); }

std::string absolutePath(const fs::path& path) {
#ifdef _WIN32
    return ntpath::abspath(pathToUtf8(path), currentDirectory());
#else
    return posixpath::abspath(pathToUtf8(path), currentDirectory());
#endif
}

std::string absoluteDirectory(const fs::path& path) {
#ifdef _WIN32
    return ntpath::dirname(absolutePath(path));
#else
    return posixpath::dirname(absolutePath(path));
#endif
}

void rejectJson(const fs::path& path) {
    if (endsWithIgnoringCase(displayPath(path), ".json")) {
        throw ProjectError(displayPath(path) + ": JSON presets are no longer supported; MDBridge uses TOML "
                                               "project files (" + std::string(kProjectSuffix) + ")");
    }
}

std::string readTextFile(const fs::path& path) {
    const std::string bytes = readFileBytes(path);
    const std::u32string codes = decodeUtf8(bytes);
    if (encodeUtf8(codes) != bytes) {  // a byte was replaced: Python's strict decoding fails
        std::size_t offset = 0;
        for (const char32_t c : codes) {
            std::string one;
            appendUtf8(one, c);
            if (bytes.compare(offset, one.size(), one) != 0) {
                break;
            }
            offset += one.size();
        }
        char byte[8];
        std::snprintf(byte, sizeof byte, "0x%02x", static_cast<unsigned char>(bytes[offset]));
        throw ProjectError(displayPath(path) + ": 'utf-8' codec can't decode byte " + byte + " in position " +
                           std::to_string(offset));
    }
    std::string text;
    text.reserve(bytes.size());
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (bytes[i] == '\r') {
            text += '\n';
            if (i + 1 < bytes.size() && bytes[i + 1] == '\n') {
                ++i;
            }
        } else {
            text += bytes[i];
        }
    }
    return text;
}

std::string readTextFileReplacing(const fs::path& path) {
    const std::string bytes = readFileBytes(path);
    std::string text;
    text.reserve(bytes.size());
    for (const char32_t c : decodeUtf8(bytes)) {
        appendUtf8(text, c);
    }
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            out += '\n';
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
        } else {
            out += text[i];
        }
    }
    return out;
}

std::size_t logStart(std::string_view text) {
    const std::string marker = "\n" + std::string(kLogMarker);
    const std::size_t first = text.find(marker);
    const auto completeToml = [](std::string_view part) {
        try {
            parseToml(part, "<project>");
            return true;
        } catch (const ProjectError&) {
            return false;
        }
    };
    for (std::size_t at = first; at != std::string_view::npos; at = text.find(marker, at + 1)) {
        if (completeToml(text.substr(0, at + 1))) {
            return at;
        }
    }
    if (first == std::string_view::npos || completeToml(text)) {
        return std::string_view::npos;  // no marker, or every marker inside a string of the settings
    }
    return first;  // a damaged file: as written, the settings end at the first marker
}

void writeTextFile(const fs::path& path, std::string_view text, bool append) {
#ifdef _WIN32
    std::string data;
    data.reserve(text.size() + text.size() / 32);
    for (const char c : text) {
        if (c == '\n') {
            data += '\r';
        }
        data += c;
    }
#else
    const std::string_view data = text;
#endif
    errno = 0;
    File file = openFile(path, append ? "ab" : "wb");
    if (!file) {
        throwFileError("cannot open the file for writing", path, errno);
    }
    if (std::fwrite(data.data(), 1, data.size(), file.get()) != data.size() || std::fflush(file.get()) != 0) {
        throwFileError("cannot write the file", path, errno);
    }
}

namespace {

// Renames `tmp` over `path` (os.replace), with PRJ-13's retry on Windows; removes `tmp` when the
// rename finally fails.
void renameOver(const fs::path& tmp, const fs::path& path) {
    // PRJ-13: on Windows, replacing a file fails ("Access is denied", "being used by another
    // process") while another program holds it or the new file open for a moment: a virus
    // scanner, the search indexer, a sync client. os.replace (MDATK) fails the save then; the
    // rename is tried again for up to 2 s. On POSIX a rename does not wait for readers: one try.
#ifdef _WIN32
    constexpr auto kPatience = std::chrono::seconds(2);
#else
    constexpr auto kPatience = std::chrono::seconds(0);
#endif
    const auto deadline = std::chrono::steady_clock::now() + kPatience;
    auto pause = std::chrono::milliseconds(10);
    for (;;) {
        std::error_code ec;
        fs::rename(tmp, path, ec);
        if (!ec) return;
        const bool busy = ec == std::errc::permission_denied || ec == std::errc::device_or_resource_busy ||
                          ec == std::errc::no_lock_available;
        if (!busy || std::chrono::steady_clock::now() >= deadline) break;
        std::this_thread::sleep_for(pause);
        pause = std::min(pause * 2, std::chrono::milliseconds(100));
    }
    try {
        fs::rename(tmp, path);  // the last try, with the standard library's own message
    } catch (const fs::filesystem_error&) {
        std::error_code ignored;
        fs::remove(tmp, ignored);  // no stray <name>.tmp next to the project
        throw;
    }
}

// WP-05: a temporary file next to `path` with a name nobody can foresee (<name>.<16 hex>.tmp),
// created exclusively and never through a symbolic link (O_CREAT | O_EXCL | O_NOFOLLOW; on Windows
// _O_CREAT | _O_EXCL, which fails on any existing name, links included). A <path>.tmp that a project
// archive carries as a link to another file is never opened.
fs::path createTemporary(const fs::path& path, int& fd, bool executable) {
    static std::atomic<unsigned> counter{0};
    static const unsigned seed = std::random_device{}();
    std::mt19937_64 random(static_cast<std::uint64_t>(seed) ^
                           (static_cast<std::uint64_t>(counter.fetch_add(1)) << 32) ^
                           static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
    for (int attempt = 0; attempt < 16; ++attempt) {
        char suffix[24];
        std::snprintf(suffix, sizeof suffix, ".%016llx.tmp", static_cast<unsigned long long>(random()));
        fs::path tmp = path;
        tmp += suffix;
#ifdef _WIN32
        (void)executable;
        const errno_t error = _wsopen_s(&fd, tmp.c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY | _O_NOINHERIT,
                                        _SH_DENYNO, _S_IREAD | _S_IWRITE);
        if (error == 0) {
            return tmp;
        }
        if (error != EEXIST) {
            throwFileError("cannot open the file for writing", tmp, error);
        }
#else
        fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, executable ? 0755 : 0666);
        if (fd >= 0) {
            return tmp;
        }
        if (errno != EEXIST) {
            throwFileError("cannot open the file for writing", tmp, errno);
        }
#endif
    }
    throwFileError("cannot create a temporary file", path, EEXIST);
}

// Writes `bytes` into a new temporary file next to `path` and renames it over `path`.
void replaceWithBytes(const fs::path& path, std::string_view bytes, bool executable) {
    int fd = -1;
    const fs::path tmp = createTemporary(path, fd, executable);
    const auto fail = [&](const char* what, int error) {
        std::error_code ignored;
        fs::remove(tmp, ignored);
        throwFileError(what, tmp, error);
    };
    std::size_t done = 0;
    while (done < bytes.size()) {
        const std::size_t chunk = std::min<std::size_t>(bytes.size() - done, std::size_t{1} << 30);
#ifdef _WIN32
        const int n = _write(fd, bytes.data() + done, static_cast<unsigned>(chunk));
#else
        const ssize_t n = ::write(fd, bytes.data() + done, chunk);
        if (n < 0 && errno == EINTR) {
            continue;
        }
#endif
        if (n <= 0) {
            const int error = errno;
#ifdef _WIN32
            _close(fd);
#else
            ::close(fd);
#endif
            fail("cannot write the file", error);
        }
        done += static_cast<std::size_t>(n);
    }
#ifdef _WIN32
    const bool closed = _close(fd) == 0;
#else
    // os.chmod(tmp, 0o755), whatever the umask (MDATK's plan writer)
    if (executable && ::fchmod(fd, 0755) != 0) {
        const int error = errno;
        ::close(fd);
        fail("cannot make the file executable", error);
    }
    const bool closed = ::close(fd) == 0;
#endif
    if (!closed) {
        fail("cannot write the file", errno);
    }
    renameOver(tmp, path);
}

// A symbolic link, or on Windows a junction (WP-05).
bool isLink(const fs::file_status& status) {
#ifdef _MSC_VER
    if (status.type() == fs::file_type::junction) {
        return true;
    }
#endif
    return fs::is_symlink(status);
}

[[noreturn]] void refuseLink(const fs::path& path, const char* what) {
    throw fs::filesystem_error(what, path, std::make_error_code(std::errc::operation_not_permitted));
}

}  // namespace

void replaceFile(const fs::path& path, std::string_view text) {
#ifdef _WIN32
    std::string data;
    data.reserve(text.size() + text.size() / 32);
    for (const char c : text) {
        if (c == '\n') {
            data += '\r';
        }
        data += c;
    }
    replaceWithBytes(path, data, false);
#else
    replaceWithBytes(path, text, false);
#endif
}

void replaceFileBytes(const fs::path& path, std::string_view bytes, bool executable) {
    replaceWithBytes(path, bytes, executable);
}

void replaceFileInside(const fs::path& root, std::string_view relative, std::string_view bytes, bool executable) {
    if (relative.empty() || relative.front() == '/') {
        throw fs::filesystem_error("not a path inside the plan directory", pathFromUtf8(relative),
                                   std::make_error_code(std::errc::invalid_argument));
    }
    std::error_code made;
    fs::create_directories(root, made);  // the plan directory itself (it may be a link)
    fs::path at = root;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = relative.find('/', start);
        const std::string_view part = relative.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (part.empty() || part == "." || part == "..") {
            throw fs::filesystem_error("not a path inside the plan directory", pathFromUtf8(relative),
                                       std::make_error_code(std::errc::invalid_argument));
        }
        at /= pathFromUtf8(part);
        std::error_code error;
        fs::file_status status = fs::symlink_status(at, error);
        if (end == std::string_view::npos) {  // the file itself
            if (isLink(status)) {
                refuseLink(at, "refusing to write over a symbolic link");
            }
            if (fs::exists(status) && !fs::is_regular_file(status)) {
                throw fs::filesystem_error("cannot write the file", at, std::make_error_code(std::errc::is_a_directory));
            }
            break;
        }
        if (!fs::exists(status)) {
            fs::create_directory(at, error);  // a directory made at the same time by another writer is fine
            status = fs::symlink_status(at, error);
        }
        if (isLink(status)) {
            refuseLink(at, "refusing to write through a symbolic link");
        }
        if (!fs::is_directory(status)) {
            throw fs::filesystem_error("cannot create the directory", at,
                                       error ? error : std::make_error_code(std::errc::not_a_directory));
        }
        start = end + 1;
    }
    replaceWithBytes(at, bytes, executable);
}

struct ProjectLock::State {
    std::unique_lock<std::recursive_mutex> thread;
    std::string lockFile;  // the key of the held lock file ("" for none)
};

#ifndef _WIN32
namespace {

// The lock files this process holds (flock), with the number of ProjectLocks holding each: a lock
// inside another one of the same file (ProjectFileLock around a save) shares its descriptor, as a
// second flock() on another descriptor of the file would wait for the first forever. Guarded by
// projectMutex(), which every ProjectLock holds while it lives.
struct HeldLock {
    int fd = -1;
    int depth = 0;
};

std::map<std::string, HeldLock>& heldLocks() {
    static std::map<std::string, HeldLock> held;
    return held;
}

}  // namespace
#endif

ProjectLock::ProjectLock(const fs::path& path) : m_state(std::make_unique<State>()) {
    m_state->thread = std::unique_lock<std::recursive_mutex>(projectMutex());
#ifdef _WIN32
    (void)path;
#else
    // MDATK has no lock file on Windows (no fcntl there) and neither has MDBridge.
    const fs::path lock = pathFromUtf8(absoluteDirectory(path)) /
                          ("." + pathToUtf8(path.filename()) + ".lock");
    const std::string key = pathToUtf8(lock);
    if (auto it = heldLocks().find(key); it != heldLocks().end()) {
        ++it->second.depth;  // re-entered within this process (ProjectFileLock)
        m_state->lockFile = key;
        return;
    }
    const int fd = ::open(lock.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0666);
    if (fd < 0) {
        return;  // a read-only directory: the thread lock only, as MDATK
    }
    int rc = 0;
    while ((rc = ::flock(fd, LOCK_EX)) != 0 && errno == EINTR) {
    }
    if (rc != 0) {
        ::close(fd);
        return;
    }
    heldLocks()[key] = HeldLock{fd, 1};
    m_state->lockFile = key;
#endif
}

ProjectLock::~ProjectLock() {
#ifndef _WIN32
    if (!m_state->lockFile.empty()) {
        const auto it = heldLocks().find(m_state->lockFile);
        if (it != heldLocks().end() && --it->second.depth == 0) {
            ::flock(it->second.fd, LOCK_UN);
            ::close(it->second.fd);
            heldLocks().erase(it);
        }
    }
#endif
}

}  // namespace detail

namespace {

constexpr std::array<std::pair<std::string_view, std::string_view>, 5> kMetaDocs{{
    {"format", "File type marker of an MDATK project; do not change."},
    {"format_version", "Version of the project file layout."},
    {"mdatk_version", "Molecular Dynamic Analysis Tool Kit (MDATK) version that wrote this file."},
    {"saved", "When the settings were last saved."},
    {"log_file",
     "File next to the project that holds its step log (\"\": the log is at the end of this file; it moves "
     "out once the project file would grow too large)."},
}};

constexpr std::array<std::pair<std::string_view, std::string_view>, 13> kPanelOptionDocs{{
    {"mode",
     "Contact map: 'instant' (evolves with the movie), 'frame' (one fixed frame) or 'frequency' (fraction of "
     "frames in contact)."},
    {"frame", "Contact map in 'frame' mode: the frame shown (0-based)."},
    {"transpose", "Contact map: true puts the first group (e.g. the aptamer) along x and the second along y."},
    {"progressive", "Time series: draw the curves up to the current movie frame only."},
    {"smooth", "Time series: running mean over this many frames (0 or 1 = raw data)."},
    {"target", "Time series: value drawn as a horizontal reference line."},
    {"vmin", "Heatmap: lower end of the colour scale."},
    {"vmax", "Heatmap: upper end of the colour scale (0 = the data maximum)."},
    {"max_ticks", "Heatmap: at most this many residue labels on the axis."},
    {"residues",
     "Sequence / secondary structure: residues shown, e.g. 'A:1-20, B:5-30' (empty: all residues of the "
     "structure view)."},
    {"per_row", "Sequence: residues per row (0: as many as fit)."},
    {"source",
     "Secondary structure: 'dynamic' (pairs re-detected every n frames), 'first' (the first frame's pairs) or "
     "'dotbracket' (the 'dotbracket' option)."},
    {"dotbracket", "Secondary structure: dot-bracket of the shown residues ('&' or a space between chains)."},
}};

constexpr std::array<std::string_view, 3> kProjectHeader{
    "Molecular Dynamic Analysis Tool Kit (MDATK) project file.",
    "Plain TOML: every entry is explained by the comment above it. Edit with care; MDBridge rewrites this",
    "file (keeping the step log) when the project is saved."};

template <std::size_t N>
std::optional<std::string> lookup(const std::array<std::pair<std::string_view, std::string_view>, N>& table,
                                  std::string_view key) {
    for (const auto& [name, text] : table) {
        if (name == key) {
            return std::string(text);
        }
    }
    return std::nullopt;
}

bool startsWith(const std::vector<std::string>& path, std::string_view a, std::string_view b,
                std::string_view c) {
    return path.size() >= 3 && path[0] == a && path[1] == b && path[2] == c;
}

// projectfile._free_dict_doc / _settings_doc: entries below the free-form tables
std::optional<std::string> freeDictDoc(const std::vector<std::string>& path, const std::vector<const Value*>& stack) {
    if (startsWith(path, "layout", "panels", "options") && path.size() == 4) {
        if (auto text = lookup(kPanelOptionDocs, path[3])) {
            return text;
        }
        return "Panel option '" + path[3] + "' (see the panel type's description).";
    }
    if (path.size() == 4 && (path[1] == "nodes" || path[1] == "scratch") && path[2] == "files") {
        return "File chosen by hand for the step's '" + path[3] +
               "' input (paths relative to this file; ';' separates several).";
    }
    if (!startsWith(path, "workflow", "nodes", "settings") && !startsWith(path, "workflow", "scratch", "settings")) {
        return std::nullopt;
    }
    // The step is the table two levels up. Below the settings themselves (records of a repeated
    // section, nested tables) that is the settings table, which names no step type: MDATK leaves
    // those entries uncommented.
    const Value* node = stack.size() >= 2 ? stack[stack.size() - 2] : nullptr;
    const Value* tool = node ? node->find("tool") : nullptr;
    const std::string* name = tool ? tool->get<std::string>() : nullptr;
    return settingComment(name ? *name : std::string_view(), path[3]);
}

// The table of the dataclass model below `path`, as config_doc walks it: true for a free-form
// table (PanelSpec.options, PlanNode.settings, PlanNode.files) at path[0..2].
bool belowFreeDict(const std::vector<std::string>& path) {
    return path.size() >= 4 && (startsWith(path, "layout", "panels", "options") ||
                                startsWith(path, "workflow", "nodes", "settings") ||
                                startsWith(path, "workflow", "nodes", "files") ||
                                startsWith(path, "workflow", "scratch", "settings") ||
                                startsWith(path, "workflow", "scratch", "files"));
}

std::string joined(const std::vector<std::string>& path, std::size_t first = 0) {
    std::string out;
    for (std::size_t i = first; i < path.size(); ++i) {
        if (i > first) {
            out += '.';
        }
        out += path[i];
    }
    return out;
}

// A version as comparable parts: per '.'-separated component its leading number (-1: none) and the
// rest; empty when the text has no leading number at all
std::vector<std::pair<long long, std::string>> versionParts(std::string_view text) {
    std::vector<std::pair<long long, std::string>> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find('.', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string_view part = text.substr(start, end - start);
        std::size_t digits = 0;
        while (digits < part.size() && digits < 15 && part[digits] >= '0' && part[digits] <= '9') {
            ++digits;
        }
        const long long number = digits ? std::stoll(std::string(part.substr(0, digits))) : -1;
        if (out.empty() && number < 0) {
            return {};
        }
        out.emplace_back(number, std::string(part.substr(digits)));
        start = end + 1;
    }
    return out;
}

Table metaEntries(std::string_view logFile, const std::string& version) {
    return Table{{"format", std::string(kProjectFormat)},
                 {"format_version", kProjectFormatVersion},
                 {"mdatk_version", version},
                 {"saved", clockNow()},
                 {"log_file", std::string(logFile)}};
}

// _existing_log: (the log section from its marker on, the project's log_file)
std::pair<std::string, std::string> existingLog(const fs::path& path) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        return {};
    }
    const std::string text = detail::readTextFile(path);
    std::string logFile;
    const std::vector<std::string> lines = pythonSplitlines(text);
    for (std::size_t i = 0; i < lines.size() && i < 60; ++i) {
        if (lines[i].rfind("log_file = ", 0) == 0) {
            try {
                const Value entry = parseToml(lines[i], detail::displayPath(path));
                // MDATK would write any other type back verbatim and fail later; "" keeps the log here
                logFile = entry.find("log_file") ? entry.find("log_file")->stringOr() : std::string();
            } catch (const ProjectError&) {
                logFile.clear();
            }
            break;
        }
    }
    const std::size_t at = detail::logStart(text);  // MDATK 0.1.0: not a marker pasted into the notes
    return {at == std::string::npos ? std::string() : text.substr(at + 1), logFile};
}

}  // namespace

std::optional<std::string> projectDoc(const std::vector<std::string>& path, const std::vector<const Value*>& stack) {
    if (path.empty()) {
        return std::nullopt;
    }
    if (path.size() == 1) {
        if (auto text = lookup(kMetaDocs, path[0])) {
            return text;
        }
    }
    if (belowFreeDict(path)) {
        return freeDictDoc(path, stack);
    }
    if (const auto text = modelComment(joined(path))) {
        return std::string(*text);
    }
    return std::nullopt;
}

std::string writtenMdatkVersion(const Project& project) {
    const auto given = versionParts(project.mdatkVersion);
    if (!given.empty() && given > versionParts(kMdatkReference)) {
        return project.mdatkVersion;
    }
    return std::string(kMdatkReference);
}

std::string projectText(const Project& project, std::string_view logFile, const TomlDocFunction& doc) {
    Table data = metaEntries(logFile, writtenMdatkVersion(project));
    Value settings = toPlain(project);
    for (auto& entry : *settings.get<Table>()) {
        data.push_back(std::move(entry));
    }
    const std::vector<std::string> header(kProjectHeader.begin(), kProjectHeader.end());
    return dumpToml(Value(std::move(data)), doc ? doc : TomlDocFunction(projectDoc), header);
}

Project loadProject(const fs::path& path, std::vector<std::string>* warnings) {
    const ProjectFile file = readProject(path);
    Project project = projectFromPlain(file.settings, detail::absoluteDirectory(path), warnings);
    const Value* version = file.header.find("mdatk_version");
    project.mdatkVersion = version && version->isString() ? version->stringOr() : std::string();
    return project;
}

void saveProject(const fs::path& path, const Project& project, const TomlDocFunction& doc) {
    detail::rejectJson(path);
    if (isParamsLog(path)) {
        throw ProjectError(detail::displayPath(path) +
                           " is the parameter log of a run; save the project under another name");
    }
    fs::create_directories(pathFromUtf8(detail::absoluteDirectory(path)));
    detail::ProjectLock lock(path);
    const auto [logPart, logFile] = existingLog(path);
    std::string text = withSavedPath(projectText(project, logFile, doc), path);  // US-04
    if (!logPart.empty()) {
        text += "\n";
        text += logPart;
    }
    detail::replaceFile(path, text);
}

void editProjectWorkflow(const fs::path& path, const std::function<void(WorkflowParams&)>& edit) {
    detail::rejectJson(path);
    if (isParamsLog(path)) {
        throw ProjectError(detail::displayPath(path) +
                           " is the parameter log of a run; save the project under another name");
    }
    detail::ProjectLock lock(path);
    const ProjectFile file = readProject(path);
    Project project = projectFromPlain(file.settings);  // no path resolution: relative paths stay relative
    const Value* version = file.header.find("mdatk_version");
    project.mdatkVersion = version && version->isString() ? version->stringOr() : std::string();
    edit(project.workflow);
    const auto [logPart, logFile] = existingLog(path);
    std::string text = withSavedPath(projectText(project, logFile), path);  // US-04
    if (!logPart.empty()) {
        text += "\n";
        text += logPart;
    }
    detail::replaceFile(path, text);
}

struct ProjectFileLock::State {
    detail::ProjectLock lock;
    explicit State(const fs::path& path) : lock(path) {}
};

ProjectFileLock::ProjectFileLock(const fs::path& path) : m_state(std::make_unique<State>(path)) {}

ProjectFileLock::~ProjectFileLock() = default;

void writeFileAtomically(const fs::path& path, std::string_view bytes, bool executable) {
    detail::replaceFileBytes(path, bytes, executable);
}

void writeFileInside(const fs::path& root, std::string_view relative, std::string_view bytes, bool executable) {
    detail::replaceFileInside(root, relative, bytes, executable);
}

void writeParamsLog(const fs::path& path, const Project& project, const Value& run) {
    Table data{{"format", std::string(kParamsLogFormat)},
               {"mdatk_version", std::string(kMdatkReference)},
               {"created", clockNow()},
               {"run", run},
               {"parameters", toPlain(project)}};
    auto doc = [](const std::vector<std::string>& p, const std::vector<const Value*>& stack) -> std::optional<std::string> {
        if (p.size() == 1) {
            if (p[0] == "format") {
                return "Per-run parameter log of MDBridge; open it as a project to replay the run.";
            }
            if (p[0] == "created") {
                return "When the run finished.";
            }
            if (p[0] == "run") {
                return "What was run: environment, input files, cleaning, cache keys, outputs, citations.";
            }
            if (p[0] == "parameters") {
                return "The complete settings of the run.";
            }
            return lookup(kMetaDocs, p[0]);
        }
        if (!p.empty() && p[0] == "parameters") {
            const std::vector<std::string> rest(p.begin() + 1, p.end());
            const std::vector<const Value*> inner(stack.empty() ? stack.begin() : stack.begin() + 1, stack.end());
            return projectDoc(rest, inner);
        }
        return std::nullopt;
    };
    detail::replaceFile(path, dumpToml(Value(std::move(data)), doc,
                                       {"Molecular Dynamic Analysis Tool Kit (MDATK) parameter log of one run."}));
}

}  // namespace mdbridge::core
