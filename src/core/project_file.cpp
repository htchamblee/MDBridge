#include "mdbridge/core/project_file.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>
#include <system_error>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <toml++/toml.hpp>

#include "mdbridge/core/json.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/toml_writer.hpp"
#include "mdbridge/version.hpp"
#include "project_internal.hpp"

namespace mdbridge::core {

namespace {

namespace fs = std::filesystem;

// entries of a project file that describe the file, not the project (projectfile.read pops them;
// mdbridge_version: D17, PRJ-16)
constexpr std::array<std::string_view, 7> kMetaKeys = {"format", "format_version", "mdatk_version", "mdbridge_version",
                                                       "saved",  "log",            "log_file"};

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

std::string display(const fs::path& path) { return pathToUtf8(path); }

std::string readText(const fs::path& path) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        throw ProjectError(display(path) + (fs::exists(path, ec) ? ": not a file" : ": no such file"));
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw ProjectError(display(path) + ": cannot open the file");
    }
    std::ostringstream text;
    text << in.rdbuf();
    if (in.bad()) {
        throw ProjectError(display(path) + ": cannot read the file");
    }
    return std::move(text).str();
}

DateTime convertDate(const toml::date& d, DateTime::Kind kind) {
    DateTime out;
    out.kind = kind;
    out.year = d.year;
    out.month = d.month;
    out.day = d.day;
    return out;
}

void setTime(DateTime& out, const toml::time& t) {
    out.hour = t.hour;
    out.minute = t.minute;
    out.second = t.second;
    out.microsecond = static_cast<int>(t.nanosecond / 1000);  // tomllib truncates to microseconds
}

Value convert(const toml::node& node);

Value convertTable(const toml::table& table) {
    // toml++ keeps keys sorted; Python's tomllib keeps them in the order of the text
    std::vector<std::pair<const toml::key*, const toml::node*>> entries;
    entries.reserve(table.size());
    for (auto&& [key, node] : table) {
        entries.emplace_back(&key, &node);
    }
    std::stable_sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
        const auto& pa = a.first->source().begin;
        const auto& pb = b.first->source().begin;
        return std::tie(pa.line, pa.column) < std::tie(pb.line, pb.column);
    });
    Table out;
    out.reserve(entries.size());
    for (const auto& [key, node] : entries) {
        out.emplace_back(std::string(key->str()), convert(*node));
    }
    return out;
}

Value convert(const toml::node& node) {
    switch (node.type()) {
    case toml::node_type::table:
        return convertTable(*node.as_table());
    case toml::node_type::array: {
        Array out;
        for (const toml::node& element : *node.as_array()) {
            out.push_back(convert(element));
        }
        return out;
    }
    case toml::node_type::string:
        return node.as_string()->get();
    case toml::node_type::integer:
        return node.as_integer()->get();
    case toml::node_type::floating_point:
        return node.as_floating_point()->get();
    case toml::node_type::boolean:
        return node.as_boolean()->get();
    case toml::node_type::date:
        return convertDate(node.as_date()->get(), DateTime::Kind::LocalDate);
    case toml::node_type::time: {
        DateTime out;
        out.kind = DateTime::Kind::LocalTime;
        setTime(out, node.as_time()->get());
        return out;
    }
    case toml::node_type::date_time: {
        const toml::date_time& dt = node.as_date_time()->get();
        DateTime out = convertDate(dt.date, dt.offset ? DateTime::Kind::OffsetDateTime : DateTime::Kind::LocalDateTime);
        setTime(out, dt.time);
        if (dt.offset) {
            out.offsetMinutes = dt.offset->minutes;
        }
        return out;
    }
    case toml::node_type::none:
        break;
    }
    return {};
}

// The first `count` characters (code points) of UTF-8 text, like Python's fh.read(count).
std::string_view firstCharacters(std::string_view text, std::size_t count) {
    std::size_t seen = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80 && seen++ == count) {
            return text.substr(0, i);
        }
    }
    return text;
}

}  // namespace

Value parseToml(std::string_view text, std::string_view source) {
    try {
        return convertTable(toml::parse(text, source));
    } catch (const toml::parse_error& error) {
        const auto& where = error.source().begin;
        throw ProjectError(std::string(source) + ": not valid TOML: " + std::string(error.description()) +
                           " (at line " + std::to_string(where.line) + ", column " +
                           std::to_string(where.column) + ")");
    }
}

FileWriter fileWriter(const Value& header) {
    for (const auto& [key, program] : {std::pair<std::string_view, std::string_view>{"mdatk_version", "MDATK"},
                                       std::pair<std::string_view, std::string_view>{"mdbridge_version", "MDBridge"}}) {
        if (const Value* version = header.find(key)) {
            return FileWriter{std::string(program), version->isString() ? version->stringOr() : std::string()};
        }
    }
    return {};
}

std::string fileWriterText(const FileWriter& writer) {
    if (writer.program.empty()) {
        return {};
    }
    return writer.program + " " + (writer.version.empty() ? std::string("?") : writer.version);
}

bool laterVersion(std::string_view version, std::string_view than) {
    const auto a = versionParts(version);
    const auto b = versionParts(than);
    return !a.empty() && !b.empty() && a > b;
}

bool writtenByLaterProgram(const FileWriter& writer) {
    if (writer.program == "MDATK") {
        return laterVersion(writer.version, kMdatkReference);
    }
    return writer.program == "MDBridge" && laterVersion(writer.version, kVersion);
}

ProjectFile readProject(const fs::path& path) {
    detail::rejectJson(path);
    Value data = parseToml(readText(path), display(path));

    ProjectFile file;
    file.path = path;
    Value fmt;
    if (const Value* f = data.find("format")) {
        fmt = *f;
    }
    if (fmt == Value(std::string(kParamsLogFormat))) {  // replay a previous run
        file.kind = FileKind::ParamsLog;
        Table header;
        Value parameters = Table{};
        for (auto& [key, value] : *data.get<Table>()) {
            if (key == "parameters") {
                if (value.isTable()) {
                    parameters = std::move(value);
                }
            } else {
                header.emplace_back(key, std::move(value));
            }
        }
        file.header = std::move(header);
        data = std::move(parameters);
        fmt = std::string(kProjectFormat);
    }
    if (!fmt.isNull() && fmt != Value(std::string(kProjectFormat))) {
        const std::string* text = fmt.get<std::string>();
        throw ProjectError(display(path) + ": not an MDATK project (format=" +
                           (text ? pythonStringRepr(*text) : toJson(fmt, -1)) + ")");
    }
    Table& header = *file.header.get<Table>();
    Table settings;
    for (auto& [key, value] : *data.get<Table>()) {
        const bool meta = std::find(kMetaKeys.begin(), kMetaKeys.end(), key) != kMetaKeys.end();
        if (!meta) {
            settings.emplace_back(key, std::move(value));
        } else if (file.kind == FileKind::Project && key != "log") {
            header.emplace_back(key, std::move(value));
        }
    }
    file.settings = std::move(settings);
    return file;
}

bool isParamsLog(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::string head(4 * 4096, '\0');  // 4096 characters are at most 4 * 4096 bytes of UTF-8
    in.read(head.data(), static_cast<std::streamsize>(head.size()));
    head.resize(static_cast<std::size_t>(in.gcount()));
    const std::string marker = "format = \"" + std::string(kParamsLogFormat) + "\"";
    return firstCharacters(head, 4096).find(marker) != std::string_view::npos;
}

std::string logFileName(const fs::path& project) {
    std::error_code ec;
    if (!fs::is_regular_file(project, ec)) {
        return {};
    }
    std::ifstream in(project, std::ios::binary);
    std::string line;
    for (int n = 0; n < 60 && std::getline(in, line); ++n) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.rfind("log_file = ", 0) == 0) {
            try {
                const Value entry = parseToml(line, display(project));
                const Value* name = entry.find("log_file");
                return name ? name->stringOr() : std::string();
            } catch (const ProjectError&) {
                return {};
            }
        }
    }
    return {};
}

std::string savedPathLine(const fs::path& project) {
    std::error_code ec;
    const fs::path absolute = fs::absolute(project, ec);
    std::string text = pathToUtf8((ec ? project : absolute).lexically_normal());
#ifdef _WIN32
    std::replace(text.begin(), text.end(), '\\', '/');
#endif
    return "# " + std::string(kSavedPathKey) + " = " + tomlQuote(text) +
           "  # where MDBridge saved this file; moved or copied, it asks about paths outside its directory\n";
}

namespace {

// a line of the record: "# saved_path = ..."
bool isSavedPathLine(std::string_view line) {
    const std::string start = "# " + std::string(kSavedPathKey) + " = ";
    return line.substr(0, start.size()) == start;
}

}  // namespace

std::string withSavedPath(std::string text, const fs::path& project) {
    std::size_t at = text.rfind("saved = ", 0) == 0 ? 0 : text.find("\nsaved = ");
    if (at == std::string::npos) {
        return text;
    }
    at = text.find('\n', at + 1);
    if (at == std::string::npos) {
        return text;
    }
    ++at;
    // a record there already (a text read back) is replaced
    while (at < text.size() && isSavedPathLine(std::string_view(text).substr(at))) {
        const std::size_t end = text.find('\n', at);
        text.erase(at, end == std::string::npos ? std::string::npos : end + 1 - at);
    }
    text.insert(at, savedPathLine(project));
    return text;
}

std::optional<std::string> recordedSavedPath(const fs::path& project) {
    std::ifstream in(project, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::string line;
    bool afterSaved = false;
    for (int n = 0; n < 60 && std::getline(in, line); ++n) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (!afterSaved) {
            if (!line.empty() && line.front() == '[') {
                return std::nullopt;  // the first table: no top-level `saved` before it
            }
            afterSaved = line.rfind("saved = ", 0) == 0;
            continue;
        }
        if (line.empty() || line.front() != '#') {
            return std::nullopt;  // the comment lines after `saved` hold no record
        }
        if (isSavedPathLine(line)) {
            try {
                const Value entry = parseToml(std::string_view(line).substr(2), display(project));
                const Value* path = entry.find(kSavedPathKey);
                if (path != nullptr && path->isString()) {
                    return path->stringOr();
                }
            } catch (const ProjectError&) {
            }
            return std::nullopt;
        }
    }
    return std::nullopt;
}

fs::path logPath(const fs::path& project) {
    const std::string name = logFileName(project);
    if (name.empty()) {
        return project;
    }
    std::error_code ec;
    fs::path absolute = fs::absolute(project, ec);
    return (ec ? project : absolute).parent_path() / pathFromUtf8(name);
}

Array readLog(const fs::path& project, std::string* warning) {
    const fs::path target = logPath(project);
    try {
        Value data = parseToml(readText(target), display(target));
        if (Value* log = data.find("log"); log && log->isArray()) {
            return std::move(*log->get<Array>());
        }
        return {};
    } catch (const ProjectError& error) {
        if (warning) {
            *warning = "could not read the step log " + display(target) + ": " + error.what();
        }
        return {};
    }
}

}  // namespace mdbridge::core
