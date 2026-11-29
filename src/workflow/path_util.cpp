#include "path_util.hpp"

#include <filesystem>
#include <system_error>
#include <vector>

#include "mdbridge/core/ntpath.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/python.hpp"

namespace mdbridge::workflow::detail {

namespace {

std::vector<std::string_view> components(std::string_view path) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (start <= path.size()) {
        std::size_t end = path.find('/', start);
        if (end == std::string_view::npos) {
            end = path.size();
        }
        if (end > start) {
            parts.push_back(path.substr(start, end - start));
        }
        start = end + 1;
    }
    return parts;
}

// The directory relative paths are taken against: the current directory on POSIX; on Windows a
// stand-in root (plan-relative paths never leave the plan directory there in practice).
std::string relativeBase() {
#ifdef _WIN32
    return "/";
#else
    return core::currentDirectory();
#endif
}

}  // namespace

bool isAbsolutePath(std::string_view path) {
#ifdef _WIN32
    return core::ntpath::isabs(path);
#else
    return core::posixpath::isabs(path);
#endif
}

std::string joinPath(std::string_view base, std::string_view path) {
#ifdef _WIN32
    return core::ntpath::generic(core::ntpath::join(base, path));  // stored paths are in generic form there
#else
    return core::posixpath::join(base, path);
#endif
}

std::string relativePosixPath(std::string_view path, std::string_view start) {
    const std::string base = relativeBase();
    const std::string a = core::posixpath::abspath(path, base);
    const std::string b = core::posixpath::abspath(start, base);
    const std::vector<std::string_view> pa = components(a);
    const std::vector<std::string_view> pb = components(b);
    std::size_t common = 0;
    while (common < pa.size() && common < pb.size() && pa[common] == pb[common]) {
        ++common;
    }
    std::string out;
    for (std::size_t k = common; k < pb.size(); ++k) {
        out += out.empty() ? ".." : "/..";
    }
    for (std::size_t k = common; k < pa.size(); ++k) {
        if (!out.empty()) {
            out += '/';
        }
        out += pa[k];
    }
    return out.empty() ? std::string(".") : out;
}

std::string absolutePath(std::string_view path) {
#ifdef _WIN32
    return core::ntpath::abspath(path, core::currentDirectory());
#else
    return core::posixpath::abspath(path, core::currentDirectory());
#endif
}

std::string handPickedPath(std::string_view path) {
#ifdef _WIN32
    return core::ntpath::abspath(core::ntpath::expanduser(path), core::currentDirectory());
#else
    return core::posixpath::abspath(core::posixpath::expanduser(path), core::currentDirectory());
#endif
}

bool isWindowsPath(std::string_view path) {
    const auto separator = [](char c) { return c == '/' || c == '\\'; };
    if (path.size() >= 3 && ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) &&
        path[1] == ':' && separator(path[2])) {
        return true;
    }
    if (path.size() >= 3 && path[0] == '\\' && path[1] == '\\' && !separator(path[2])) {
        return true;  // \\host\share
    }
#ifdef _WIN32
    // //host/share, the plan's generic form of a share (POSIX keeps a leading "//": an ordinary path there)
    return path.size() >= 3 && path[0] == '/' && path[1] == '/' && !separator(path[2]);
#else
    return false;
#endif
}

bool pathExists(std::string_view path) {
    std::error_code ec;
    return std::filesystem::exists(core::pathFromUtf8(path), ec);
}

}  // namespace mdbridge::workflow::detail
