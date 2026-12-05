// gzip-compressed tar archives (tarball.hpp).
#include "mdbridge/io/tarball.hpp"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>

#include "mdbridge/core/paths.hpp"

namespace mdbridge::io::tarball {

namespace {

constexpr std::size_t kBlock = 512;

bool gzipped(std::string_view data) {
    return data.size() >= 2 && static_cast<unsigned char>(data[0]) == 0x1f && static_cast<unsigned char>(data[1]) == 0x8b;
}

// Every gzip member of `data`, decompressed and concatenated.
std::string gunzip(std::string_view data) {
    std::string out;
    z_stream z{};
    if (inflateInit2(&z, 16 + MAX_WBITS) != Z_OK) {
        throw TarError("cannot start the gzip decoder");
    }
    z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    z.avail_in = static_cast<uInt>(data.size());
    std::array<char, 65536> buffer{};
    for (;;) {
        z.next_out = reinterpret_cast<Bytef*>(buffer.data());
        z.avail_out = static_cast<uInt>(buffer.size());
        const int rc = inflate(&z, Z_NO_FLUSH);
        out.append(buffer.data(), buffer.size() - z.avail_out);
        if (rc == Z_STREAM_END) {
            if (z.avail_in == 0) {
                break;
            }
            inflateReset(&z);  // a further member
            continue;
        }
        if (rc != Z_OK) {
            inflateEnd(&z);
            throw TarError("the gzip data is damaged");
        }
        if (z.avail_in == 0 && z.avail_out != 0) {
            inflateEnd(&z);
            throw TarError("the gzip data ends early");
        }
    }
    inflateEnd(&z);
    return out;
}

std::string gzip(std::string_view data) {
    z_stream z{};
    if (deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        throw TarError("cannot start the gzip encoder");
    }
    std::string out;
    z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    z.avail_in = static_cast<uInt>(data.size());
    std::array<char, 65536> buffer{};
    int rc = Z_OK;
    do {
        z.next_out = reinterpret_cast<Bytef*>(buffer.data());
        z.avail_out = static_cast<uInt>(buffer.size());
        rc = deflate(&z, Z_FINISH);
        out.append(buffer.data(), buffer.size() - z.avail_out);
    } while (rc == Z_OK || rc == Z_BUF_ERROR);
    deflateEnd(&z);
    if (rc != Z_STREAM_END) {
        throw TarError("cannot compress the archive");
    }
    return out;
}

// The NUL-terminated (or full-width) text of a header field.
std::string field(std::string_view block, std::size_t offset, std::size_t width) {
    std::string_view f = block.substr(offset, width);
    const std::size_t nul = f.find('\0');
    return std::string(f.substr(0, nul));
}

std::uint64_t number(std::string_view block, std::size_t offset, std::size_t width) {
    const std::string_view f = block.substr(offset, width);
    if (!f.empty() && (static_cast<unsigned char>(f[0]) & 0x80U) != 0) {  // GNU base-256
        std::uint64_t value = 0;
        for (std::size_t i = 1; i < f.size(); ++i) {
            value = (value << 8U) | static_cast<unsigned char>(f[i]);
        }
        return value;
    }
    std::uint64_t value = 0;
    bool digits = false;
    for (const char c : f) {
        if (c >= '0' && c <= '7') {
            value = value * 8 + static_cast<std::uint64_t>(c - '0');
            digits = true;
        } else if (c == ' ' || c == '\0') {
            if (digits) {
                break;
            }
        } else {
            throw TarError("a tar header has a bad number");
        }
    }
    return value;
}

bool zeroBlock(std::string_view block) {
    return std::all_of(block.begin(), block.end(), [](char c) { return c == '\0'; });
}

void checkSum(std::string_view block) {
    std::uint64_t sum = 0;
    for (std::size_t i = 0; i < kBlock; ++i) {
        sum += (i >= 148 && i < 156) ? static_cast<unsigned char>(' ') : static_cast<unsigned char>(block[i]);
    }
    if (number(block, 148, 8) != sum) {
        throw TarError("a tar header's checksum does not match (not a tar archive, or damaged)");
    }
}

// pax records "LEN key=value\n": the path, if any
std::string paxPath(std::string_view records) {
    std::string path;
    std::size_t at = 0;
    while (at < records.size()) {
        const std::size_t space = records.find(' ', at);
        if (space == std::string_view::npos) {
            break;
        }
        std::size_t length = 0;
        for (std::size_t i = at; i < space; ++i) {
            if (records[i] < '0' || records[i] > '9') {
                throw TarError("a pax header is damaged");
            }
            length = length * 10 + static_cast<std::size_t>(records[i] - '0');
        }
        if (length == 0 || at + length > records.size()) {
            throw TarError("a pax header is damaged");
        }
        const std::string_view record = records.substr(space + 1, at + length - space - 2);
        const std::size_t eq = record.find('=');
        if (eq != std::string_view::npos && record.substr(0, eq) == "path") {
            path = std::string(record.substr(eq + 1));
        }
        at += length;
    }
    return path;
}

std::string cleanName(std::string name) {
    while (name.rfind("./", 0) == 0) {
        name.erase(0, 2);
    }
    while (name.size() > 1 && name.back() == '/') {
        name.pop_back();
    }
    return name;
}

void putOctal(std::string& block, std::size_t offset, std::size_t width, std::uint64_t value) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%0*llo", static_cast<int>(width - 1), static_cast<unsigned long long>(value));
    const std::string text(buf);
    if (text.size() > width - 1) {
        throw TarError("a member is too large for a ustar archive");
    }
    std::copy(text.begin(), text.end(), block.begin() + static_cast<std::ptrdiff_t>(offset));
}

void putText(std::string& block, std::size_t offset, std::string_view text) {
    std::copy(text.begin(), text.end(), block.begin() + static_cast<std::ptrdiff_t>(offset));
}

}  // namespace

bool safeName(std::string_view name) {
    if (name.empty() || name.front() == '/' || name.find('\\') != std::string_view::npos ||
        name.find('\0') != std::string_view::npos || (name.size() >= 2 && name[1] == ':')) {
        return false;
    }
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = name.find('/', start);
        const std::string_view part = name.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (part == "..") {
            return false;
        }
        if (end == std::string_view::npos) {
            return true;
        }
        start = end + 1;
    }
}

std::vector<Member> read(std::string_view data) {
    const std::string plain = gzipped(data) ? gunzip(data) : std::string(data);
    std::vector<Member> members;
    std::string longName;
    std::size_t at = 0;
    bool ended = false;
    while (at + kBlock <= plain.size()) {
        const std::string_view block(plain.data() + at, kBlock);
        at += kBlock;
        if (zeroBlock(block)) {
            ended = true;
            break;
        }
        checkSum(block);
        const char type = block[156];
        const std::uint64_t size = number(block, 124, 12);
        if (size > plain.size() - at) {
            throw TarError("the archive ends inside a member");
        }
        const std::string body = plain.substr(at, static_cast<std::size_t>(size));
        at += static_cast<std::size_t>((size + kBlock - 1) / kBlock * kBlock);
        if (type == 'L') {  // GNU long name of the next member
            longName = field(body, 0, body.size());
            continue;
        }
        if (type == 'x') {  // pax header of the next member
            longName = paxPath(body);
            continue;
        }
        if (type == 'g') {
            continue;
        }
        std::string name = longName;
        longName.clear();
        if (name.empty()) {
            name = field(block, 0, 100);
            const std::string prefix = field(block, 345, 155);
            if (block.substr(257, 5) == "ustar" && !prefix.empty()) {
                name = prefix + "/" + name;
            }
        }
        name = cleanName(name);
        if (name == "." || name.empty()) {
            continue;
        }
        if (!safeName(name)) {
            throw TarError("the archive holds an unsafe member name: " + name);
        }
        Member m;
        m.name = name;
        if (type == '5') {
            m.directory = true;
        } else if (type == '0' || type == '\0' || type == '7') {
            m.data = body;
            m.executable = (number(block, 100, 8) & 0100U) != 0;
        } else {
            throw TarError("the archive holds a link or special file, which is not accepted: " + name);
        }
        members.push_back(std::move(m));
    }
    if (!ended) {
        throw TarError("the archive ends early (not a tar archive, or damaged)");
    }
    return members;
}

std::vector<Member> readFile(const std::string& path) {
    std::ifstream in(core::pathFromUtf8(path), std::ios::binary);
    if (!in) {
        throw TarError("cannot read " + path);
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return read(buffer.str());
}

std::string write(const std::vector<Member>& members, std::int64_t mtime) {
    std::string tar;
    for (const Member& m : members) {
        if (!safeName(m.name)) {
            throw TarError("unsafe member name: " + m.name);
        }
        std::string name = m.directory ? m.name + "/" : m.name;
        std::string prefix;
        if (name.size() > 100) {  // ustar: split at a '/' into prefix (<= 155) and name (<= 100)
            std::size_t cut = name.rfind('/', std::min<std::size_t>(155, name.size() - 1));
            while (cut != std::string::npos && name.size() - cut - 1 > 100) {
                cut = std::string::npos;
            }
            if (cut == std::string::npos || cut == 0) {
                throw TarError("a member name is too long for a ustar archive: " + m.name);
            }
            prefix = name.substr(0, cut);
            name = name.substr(cut + 1);
        }
        std::string block(kBlock, '\0');
        putText(block, 0, name);
        putOctal(block, 100, 8, m.directory || m.executable ? 0755 : 0644);
        putOctal(block, 108, 8, 0);
        putOctal(block, 116, 8, 0);
        putOctal(block, 124, 12, m.directory ? 0 : m.data.size());
        putOctal(block, 136, 12, static_cast<std::uint64_t>(std::max<std::int64_t>(mtime, 0)));
        block[156] = m.directory ? '5' : '0';
        putText(block, 257, std::string_view("ustar\0" "00", 8));
        putText(block, 345, prefix);
        std::fill(block.begin() + 148, block.begin() + 156, ' ');
        std::uint64_t sum = 0;
        for (const char c : block) {
            sum += static_cast<unsigned char>(c);
        }
        char buf[16];
        std::snprintf(buf, sizeof buf, "%06llo", static_cast<unsigned long long>(sum));
        putText(block, 148, std::string_view(buf, 6));
        block[154] = '\0';
        block[155] = ' ';
        tar += block;
        if (!m.directory) {
            tar += m.data;
            tar.append((kBlock - m.data.size() % kBlock) % kBlock, '\0');
        }
    }
    tar.append(2 * kBlock, '\0');
    return gzip(tar);
}

}  // namespace mdbridge::io::tarball
