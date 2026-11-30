// Python's text and file operations as MDATK's Amber helpers use them (amber_text.hpp).
#include "amber_text.hpp"

#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/value.hpp"

namespace mdbridge::io::detail::amber {

namespace fs = std::filesystem;

namespace {

bool isLineBreak(char32_t c) {
    return c == U'\n' || c == U'\r' || c == 0x0B || c == 0x0C || c == 0x1C || c == 0x1D || c == 0x1E || c == 0x85 ||
           c == 0x2028 || c == 0x2029;
}

// str() of the OSError of a failed operation on `path` (the path as the caller gave it, even when empty)
[[noreturn]] void fail(std::errc condition, const std::string& path) {
    throw FileError(core::pythonOsErrorText(std::make_error_code(condition)) + ": " +
                    core::pythonRepr(core::Value(path)));
}

[[noreturn]] void fail(const std::error_code& code, const std::string& path) {
    throw FileError(core::pythonOsErrorText(code) + ": " + core::pythonRepr(core::Value(path)));
}

struct FileCloser {
    void operator()(std::FILE* file) const { std::fclose(file); }
};
using File = std::unique_ptr<std::FILE, FileCloser>;

File openFile(const std::string& path, const char* mode) {
#ifdef _WIN32
    const fs::path p = core::pathFromUtf8(path);
    std::wstring wmode;
    for (const char* c = mode; *c; ++c) {
        wmode += static_cast<wchar_t>(*c);
    }
    std::FILE* file = nullptr;
    if (_wfopen_s(&file, p.c_str(), wmode.c_str()) != 0) {
        return File();
    }
    return File(file);
#else
    return File(std::fopen(path.c_str(), mode));
#endif
}

std::error_code lastError() {
    const int code = errno;
    return std::error_code(code != 0 ? code : EIO, std::generic_category());
}

}  // namespace

std::vector<U32> splitlines(U32View text) {
    std::vector<U32> lines;
    std::size_t first = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (!isLineBreak(text[i])) {
            continue;
        }
        lines.emplace_back(text.substr(first, i - first));
        if (text[i] == U'\r' && i + 1 < text.size() && text[i + 1] == U'\n') {
            ++i;
        }
        first = i + 1;
    }
    if (first < text.size()) {
        lines.emplace_back(text.substr(first));
    }
    return lines;
}

U32 join(const std::vector<U32>& lines, U32View separator) {
    U32 out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) {
            out += separator;
        }
        out += lines[i];
    }
    return out;
}

std::vector<U32> splitOn(U32View text, char32_t separator) {
    std::vector<U32> parts;
    std::size_t first = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == separator) {
            parts.emplace_back(text.substr(first, i - first));
            first = i + 1;
        }
    }
    parts.emplace_back(text.substr(first));
    return parts;
}

U32 stripChar(U32View text, char32_t c) {
    std::size_t first = 0;
    std::size_t last = text.size();
    while (first < last && text[first] == c) {
        ++first;
    }
    while (last > first && text[last - 1] == c) {
        --last;
    }
    return U32(text.substr(first, last - first));
}

bool startsWith(U32View text, U32View prefix) { return text.substr(0, prefix.size()) == prefix; }

bool endsWith(U32View text, U32View suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

U32 u32(std::string_view ascii) { return U32(ascii.begin(), ascii.end()); }

U32 readText(const std::string& path) {
    if (isDirectory(path)) {  // open() of a directory: IsADirectoryError (fopen would succeed on Linux)
        fail(std::errc::is_a_directory, path);
    }
    errno = 0;
    const File file = openFile(path, "rb");
    if (!file) {
        fail(lastError(), path);
    }
    std::string bytes;
    char buffer[65536];
    std::size_t n = 0;
    while ((n = std::fread(buffer, 1, sizeof buffer, file.get())) > 0) {
        bytes.append(buffer, n);
    }
    if (std::ferror(file.get())) {
        fail(lastError(), path);
    }
    return universalNewlines(decodeStrict(bytes));
}

void writeText(const std::string& path, std::string_view bytes) {
    if (isDirectory(path)) {
        fail(std::errc::is_a_directory, path);
    }
    errno = 0;
    const File file = openFile(path, "wb");
    if (!file) {
        fail(lastError(), path);
    }
    if (std::fwrite(bytes.data(), 1, bytes.size(), file.get()) != bytes.size() || std::fflush(file.get()) != 0) {
        fail(lastError(), path);
    }
}

void makedirs(const std::string& path) {
    // os.makedirs: the missing parents first (head, tail = os.path.split(path)), then the directory itself
    std::string head = core::posixpath::dirname(path);
    std::string tail = core::posixpath::basename(path);
    if (tail.empty()) {
        tail = core::posixpath::basename(head);
        head = core::posixpath::dirname(head);
    }
    std::error_code ec;
    if (!head.empty() && !tail.empty() && !fs::exists(core::pathFromUtf8(head), ec)) {
        try {
            makedirs(head);
        } catch (const FileError&) {
            if (!isDirectory(head)) {
                throw;
            }
        }
        if (tail == ".") {
            return;
        }
    }
    if (path.empty()) {
        fail(std::errc::no_such_file_or_directory, path);
    }
    const fs::path p = core::pathFromUtf8(path);
    if (fs::exists(p, ec)) {
        if (isDirectory(path)) {
            return;  // exist_ok
        }
        fail(std::errc::file_exists, path);
    }
    // mkdir under a file: ENOTDIR, as Linux reports it (Windows would say the path does not exist)
    const std::string parent = head.empty() ? std::string(".") : head;
    if (fs::exists(core::pathFromUtf8(parent), ec) && !isDirectory(parent)) {
        fail(std::errc::not_a_directory, path);
    }
    if (!fs::create_directory(p, ec) && ec && !isDirectory(path)) {
        fail(ec, path);
    }
}

bool isDirectory(const std::string& path) {
    std::error_code ec;
    return !path.empty() && fs::is_directory(core::pathFromUtf8(path), ec);
}

bool isFile(const std::string& path) {
    std::error_code ec;
    return !path.empty() && fs::is_regular_file(core::pathFromUtf8(path), ec);
}

std::string joinPath(std::string_view base, std::string_view name) { return core::posixpath::join(base, name); }

}  // namespace mdbridge::io::detail::amber
