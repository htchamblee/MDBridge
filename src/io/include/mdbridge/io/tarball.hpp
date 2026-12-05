#pragma once
// gzip-compressed tar archives (.tar.gz) for cluster mode (milestone 8 W1-D, owner decision D12): the
// return tarball a cluster stage packs with GNU tar, and the upload tarball `workflow continue` packs
// for the next cluster stage. Reads what GNU tar and bsdtar write (ustar with its name prefix, GNU
// long names, pax path records); writes ustar, which both read. Regular files only: a link or a
// device in an archive is refused, as is a member name that is absolute or contains "..".

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace mdbridge::io::tarball {

// A malformed or unsupported archive: what() says what is wrong.
class TarError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct Member {
    std::string name;  // '/' between parts, no leading "./"
    std::string data;  // the file's bytes ("" for a directory)
    bool directory = false;
    bool executable = false;
};

// The members of a .tar.gz held in memory (`data` the compressed bytes; plain tar is accepted too).
// Throws TarError for a damaged archive, a link or special file, or an unsafe name.
std::vector<Member> read(std::string_view data);
// read() of a file; throws TarError also when it cannot be read.
std::vector<Member> readFile(const std::string& path);

// The .tar.gz bytes of `members` (directories are written as such, names in the given order, the
// modification time `mtime` in seconds since 1970 for all; the gzip header carries none).
std::string write(const std::vector<Member>& members, std::int64_t mtime = 0);

// Whether `name` is a safe relative member name: not empty, no leading '/', no drive, no "\\", no
// part ".." (a "." part is dropped by the reader).
bool safeName(std::string_view name);

}  // namespace mdbridge::io::tarball
