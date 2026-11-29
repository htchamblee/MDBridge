#pragma once
// The os.path functions the plan engine uses (MDATK's plan.py and base.py), on UTF-8 strings.
// Plan-relative paths are POSIX paths on every platform (posixpath, as MDATK writes them); whether a
// path is absolute, and the absolute form of a hand-picked file, follow the platform (os.path: posix
// on Linux and macOS, MDBridge's ntpath rules on Windows).

#include <string>
#include <string_view>

namespace mdbridge::workflow::detail {

// os.path.isabs.
bool isAbsolutePath(std::string_view path);

// os.path.join(base, path); on Windows in generic form ('/'), as MDBridge stores paths there.
std::string joinPath(std::string_view base, std::string_view path);

// posixpath.relpath(path, start) of two relative paths (both taken against the current directory,
// as Python does).
std::string relativePosixPath(std::string_view path, std::string_view start);

// os.path.abspath(path) against the current directory.
std::string absolutePath(std::string_view path);

// os.path.abspath(os.path.expanduser(path)) against the current directory: a hand-picked file.
std::string handPickedPath(std::string_view path);

// os.path.exists.
bool pathExists(std::string_view path);

// A path only Windows reads: a drive ("C:/...", "C:\\...") or a share ("\\\\host\\..."; on Windows also
// "//host/...", the generic form; POSIX reads a leading "//" as "/"). The plan's scripts run on Linux or
// WSL, where such a path names no file (WG-17).
bool isWindowsPath(std::string_view path);

}  // namespace mdbridge::workflow::detail
