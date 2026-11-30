#pragma once
// What MDATK's Amber helper scripts (cp_retype.py, tip4p2005.py) do with text and files, for the Amber file
// layer (internal to io): str.splitlines, str.split(sep), the file a Python text-mode open() reads (strict
// UTF-8, universal newlines) and writes, os.makedirs(exist_ok=True), os.path.isdir / isfile, and the OSError
// texts of their failures ("[Errno 2] No such file or directory: 'x'").

#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "python_text.hpp"

namespace mdbridge::io::detail::amber {

// A failed file operation: what() is str() of the OSError Python raises.
class FileError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// str.splitlines() (\n, \r\n, \r, \v, \f, \x1c-\x1e, \x85, U+2028, U+2029)
std::vector<U32> splitlines(U32View text);
// sep.join(lines)
U32 join(const std::vector<U32>& lines, U32View separator);
// str.split(sep) with a one-character separator
std::vector<U32> splitOn(U32View text, char32_t separator);
// str.strip(chars) for one character
U32 stripChar(U32View text, char32_t c);
bool startsWith(U32View text, U32View prefix);
bool endsWith(U32View text, U32View suffix);
U32 u32(std::string_view ascii);

// open(path).read() of a UTF-8 locale: the text with universal newlines (CR LF and CR as LF). Throws
// FileError ([Errno 2] for a missing file, [Errno 21] for a directory, on every platform) and the
// UnicodeDecodeError of a strict decode (a core::ValueError, as in Python).
U32 readText(const std::string& path);
// open(path, "w").write(text) of UTF-8 text, with LF line ends on every platform (the files are read by
// tleap, on Linux or WSL). Throws FileError.
void writeText(const std::string& path, std::string_view utf8);
// os.makedirs(path, exist_ok=True), with the errors Python on Linux reports. Throws FileError.
void makedirs(const std::string& path);
bool isDirectory(const std::string& path);
bool isFile(const std::string& path);
// posixpath.join
std::string joinPath(std::string_view base, std::string_view name);

}  // namespace mdbridge::io::detail::amber
