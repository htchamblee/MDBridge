// Cluster mode (cluster.hpp; milestone 8 W1-D, owner decision D12, DIFFERENCES WG-31 / WG-32).
#include "mdbridge/workflow/cluster.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "mdbridge/core/hash.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/process.hpp"
#include "mdbridge/core/project_io.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/version.hpp"
#include "mdbridge/io/amber_helpers.hpp"
#include "mdbridge/io/tarball.hpp"
#include "mdbridge/workflow/text.hpp"

namespace mdbridge::workflow::cluster {

namespace fs = std::filesystem;
using core::Array;
using core::Table;
using core::Value;

namespace {

// Written only when the step may make it: a missing file drops the line (Plan::write)
constexpr std::string_view kOptionalHashPlaceholder = "<SHA-256 when the plan is written, if made>";
constexpr std::string_view kMdbridgeWord = "\"$MDBRIDGE\" ";
constexpr std::string_view kCdLine = "cd \"$(dirname \"$0\")\"";
constexpr std::string_view kBuilderNote = "# MDBridge must be on PATH, or MDBRIDGE must name the program.";
// AmberTools' files a cluster stage packs only when its AmberTools has them
constexpr std::string_view kOptionalAmberFile = "dat/leap/parm/lj_1264_pol.dat";

std::vector<std::string> splitLines(std::string_view text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = text.find('\n', start);
        lines.emplace_back(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    return lines;
}

std::string joinLines(const std::vector<std::string>& lines) {
    std::string out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        out += (i > 0 ? "\n" : "") + lines[i];
    }
    return out;
}

bool startsWith(std::string_view text, std::string_view prefix) { return text.substr(0, prefix.size()) == prefix; }

bool endsWith(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

bool isAbsolute(std::string_view path) {
    return (!path.empty() && path.front() == '/') ||
           (path.size() >= 3 && ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) &&
            path[1] == ':' && (path[2] == '/' || path[2] == '\\'));
}

// The words of an MDBridge line as bash reads them: '...' literal, "..." with \" \\ \$ \` escapes,
// \x outside quotes; $AMBERHOME stays as its text. Throws for what a write-time run cannot do.
std::vector<std::string> shellWords(std::string_view line) {
    std::vector<std::string> words;
    std::string word;
    bool inWord = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == ' ' || c == '\t') {
            if (inWord) {
                words.push_back(word);
                word.clear();
                inWord = false;
            }
            continue;
        }
        inWord = true;
        if (c == '\'') {
            const std::size_t end = line.find('\'', i + 1);
            if (end == std::string_view::npos) {
                throw std::runtime_error("an unterminated quote");
            }
            word.append(line.substr(i + 1, end - i - 1));
            i = end;
        } else if (c == '"') {
            std::size_t k = i + 1;
            for (; k < line.size() && line[k] != '"'; ++k) {
                if (line[k] == '\\' && k + 1 < line.size() && std::string_view("\"\\$`").find(line[k + 1]) != std::string_view::npos) {
                    word += line[++k];
                } else if (line[k] == '`' || (line[k] == '$' && k + 1 < line.size() && line[k + 1] == '(')) {
                    throw std::runtime_error("a command substitution");
                } else {
                    word += line[k];
                }
            }
            if (k >= line.size()) {
                throw std::runtime_error("an unterminated quote");
            }
            i = k;
        } else if (c == '\\') {
            if (i + 1 >= line.size()) {
                throw std::runtime_error("a continuation line");
            }
            word += line[++i];
        } else if (std::string_view("|;&<>()`").find(c) != std::string_view::npos) {
            throw std::runtime_error("shell syntax ('" + std::string(1, c) + "')");
        } else {
            word += c;
        }
    }
    if (inWord) {
        words.push_back(word);
    }
    return words;
}

// Options of MDBridge's commands that the steps write with a value: paths (inputs, or the output) and others.
const std::set<std::string, std::less<>>& pathOptions() {
    static const std::set<std::string, std::less<>> k{"--top", "--pairs", "--project", "-p", "--params", "--map"};
    return k;
}
const std::set<std::string, std::less<>>& valueOptions() {
    static const std::set<std::string, std::less<>> k{
        "--scheme", "--l-ranges", "--code",  "--group",      "--name",   "--source-id", "--seq",  "--partner",
        "--chirality", "--chains", "--pairing", "--start", "--resolution", "--search", "--step", "--frame", "--save"};
    return k;
}

std::string normalised(std::string_view path) {
    if (isAbsolute(path)) {
        return std::string(path);
    }
    return core::posixpath::normpath(path);
}

struct Analysis {
    Call call;
    std::vector<std::size_t> inputs;  // indices of words that may be input files
    bool amber = false;
    std::vector<std::string> amberFiles;
};

Analysis analyse(std::vector<std::string> words) {
    if (words.empty()) {
        throw std::runtime_error("an MDBridge line without a command");
    }
    Analysis a;
    std::size_t first = 1;
    std::string command = words[0];
    if (words.size() > 1 && !startsWith(words[1], "-")) {
        command += " " + words[1];
        first = 2;
    }
    a.call.label = "mdbridge " + command;
    std::vector<std::size_t> positional;
    for (std::size_t i = first; i < words.size(); ++i) {
        const std::string& w = words[i];
        if (startsWith(w, "-") && w.size() > 1) {
            const std::size_t eq = w.find('=');
            const std::string name = eq == std::string::npos ? w : w.substr(0, eq);
            const bool output = name == "-o" || name == "--output";
            const bool path = output || pathOptions().count(name) != 0;
            if (eq != std::string::npos) {
                if (path) {
                    throw std::runtime_error("the option form " + w + " (write it as two words)");
                }
                continue;
            }
            if ((path || valueOptions().count(name) != 0) && i + 1 < words.size()) {
                ++i;
                if (path) {
                    a.call.paths.push_back(i);
                    if (output) {
                        a.call.outputs.push_back(normalised(words[i]));
                    } else {
                        a.inputs.push_back(i);
                    }
                }
            }
            continue;
        }
        positional.push_back(i);
    }
    if (command == "pdb prep") {
        if (positional.size() != 2) {
            throw std::runtime_error("mdbridge pdb prep without its input and output");
        }
        a.inputs.push_back(positional[0]);
        a.call.paths.push_back(positional[0]);
        a.call.paths.push_back(positional[1]);
        a.call.outputs.push_back(normalised(words[positional[1]]));
    } else if (command == "amber cp-lib" || command == "amber tip4p2005") {
        if (positional.size() != 2 || words[positional[0]] != kAmberhomeWord) {
            throw std::runtime_error(a.call.label + " without \"$AMBERHOME\" and its output directory");
        }
        a.amber = true;
        a.call.paths.push_back(positional[0]);
        a.call.paths.push_back(positional[1]);
        const std::string dir = words[positional[1]];
        const bool cp = command == "amber cp-lib";
        for (const char* name : cp ? std::vector<const char*>{"RNA_CP.lib", "frcmod.cp"}
                                   : std::vector<const char*>{"tip4p2005box.off", "frcmod.tip4p2005"}) {
            a.call.outputs.push_back(normalised(core::posixpath::join(dir, name)));
        }
        if (cp) {
            a.call.optionalOutputs.push_back(normalised(core::posixpath::join(dir, "lj_1264_pol_cp.dat")));
        }
        a.amberFiles = cp ? io::amber::cp::amberFiles() : io::amber::tip4p2005::amberFiles();
    } else {
        for (const std::size_t i : positional) {
            a.inputs.push_back(i);
        }
    }
    a.call.words = std::move(words);
    std::sort(a.call.paths.begin(), a.call.paths.end());
    return a;
}

// Words of a shell line that may name files: split at white space and shell punctuation, the part
// after '=' too.
std::vector<std::string> tokens(std::string_view line) {
    std::vector<std::string> out;
    std::string t;
    auto flush = [&] {
        if (!t.empty()) {
            out.push_back(t);
            const std::size_t eq = t.rfind('=');
            if (eq != std::string::npos && eq + 1 < t.size()) {
                out.push_back(t.substr(eq + 1));
            }
            t.clear();
        }
    };
    for (const char c : line) {
        if (c == ' ' || c == '\t' || c == '\r' || std::string_view("<>|;&()\"'`").find(c) != std::string_view::npos) {
            flush();
        } else {
            t += c;
        }
    }
    flush();
    return out;
}

std::string quote(std::string_view word) { return text::shellQuote(word); }

// The upward path from a step directory to the plan directory ("." without step directories).
std::string toRoot(const std::string& folder) {
    if (folder.empty()) {
        return ".";
    }
    std::string up = "..";
    for (const char c : folder) {
        if (c == '/') {
            up += "/..";
        }
    }
    return up;
}

std::string stageScriptName(const std::string& name, const std::string& stamp, int stage) {
    const std::string suffix = "-stage" + std::to_string(stage);
    std::string stem = name;
    std::string ext;
    if (endsWith(stem, ".sh")) {
        stem.resize(stem.size() - 3);
        ext = ".sh";
    }
    if (!stamp.empty() && endsWith(stem, "_" + stamp)) {
        return stem.substr(0, stem.size() - stamp.size() - 1) + suffix + "_" + stamp + ext;
    }
    return stem + suffix + ext;
}

std::string callText(const Call& call) {
    std::string out = "mdbridge";
    for (const std::string& w : call.words) {
        out += " " + (w == kAmberhomeWord ? std::string("\"$AMBERHOME\"") : quote(w));
    }
    return out;
}

bool isAssignment(std::string_view line) {
    std::size_t i = 0;
    while (i < line.size() && (line[i] == '_' || (line[i] >= 'A' && line[i] <= 'Z') || (line[i] >= 'a' && line[i] <= 'z') ||
                               (i > 0 && line[i] >= '0' && line[i] <= '9'))) {
        ++i;
    }
    return i > 0 && i < line.size() && line[i] == '=';
}

bool isSetupLine(std::string_view line) {
    return isAssignment(line) || startsWith(line, "[ -f ") || startsWith(line, "[ -d ") || startsWith(line, "command -v ") ||
           startsWith(line, "eval ") || startsWith(line, "conda activate") || startsWith(line, "module ") ||
           startsWith(line, "source ") || startsWith(line, "export ");
}

enum class Kind { Blank, Comments, Line, Unit };

struct Item {
    Kind kind = Kind::Line;
    std::vector<std::string> lines;  // as written (comments first)
    std::size_t comments = 0;        // leading comment lines
};

std::vector<Item> items(const std::vector<std::string>& lines) {
    std::vector<Item> out;
    std::vector<std::string> pending;
    auto flushComments = [&] {
        if (!pending.empty()) {
            out.push_back(Item{Kind::Comments, pending, pending.size()});
            pending.clear();
        }
    };
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        if (line.empty()) {
            flushComments();
            out.push_back(Item{Kind::Blank, {line}, 0});
            continue;
        }
        if (line.front() == '#') {
            pending.push_back(line);
            continue;
        }
        Item item{startsWith(line, kMdbridgeWord) ? Kind::Unit : Kind::Line, pending, pending.size()};
        pending.clear();
        item.lines.push_back(line);
        if (item.kind == Kind::Unit) {
            while (i + 1 < lines.size() && startsWith(lines[i + 1], "[ -s ")) {
                item.lines.push_back(lines[++i]);
            }
        } else {
            while (endsWith(item.lines.back(), "\\") && i + 1 < lines.size()) {
                item.lines.push_back(lines[++i]);
            }
        }
        out.push_back(std::move(item));
    }
    flushComments();
    return out;
}

void addUnique(std::vector<std::string>& list, const std::string& value) {
    if (std::find(list.begin(), list.end(), value) == list.end()) {
        list.push_back(value);
    }
}

// The pack block at the end of cluster stage `stage.after`.
std::vector<std::string> packBlock(const LocalStage& stage, const StepContext& ctx, int stages) {
    const std::string up = toRoot(ctx.folder);
    const std::string list = ctx.fromOwn(ctx.name("stage" + std::to_string(stage.after) + "_return", "sha256"));
    const std::string tarball = ctx.fromOwn(stage.returnName);
    std::vector<std::string> out{
        "",
        "# ---- Cluster mode: the end of stage " + std::to_string(stage.after) + " of " + std::to_string(stages) +
            " of this step -------------------------------------",
        "# MDBridge's part runs next on the machine where it is installed, from these files (packed with",
        "# their SHA-256 list):"};
    for (const Call& call : stage.calls) {
        out.push_back("#   " + callText(call));
    }
    std::vector<std::string> files = stage.returnFiles;
    if (!stage.amberFiles.empty()) {
        out.push_back("# AmberTools' files MDBridge reads, under their $AMBERHOME-relative paths");
        std::set<std::string> dirs;
        for (const std::string& f : stage.amberFiles) {
            dirs.insert(core::posixpath::join(kAmberhomeCopy, core::posixpath::dirname(f)));
        }
        std::string mk = "rm -rf " + std::string(kAmberhomeCopy) + " && mkdir -p";
        for (const std::string& d : dirs) {
            mk += " " + quote(d);
        }
        out.push_back(mk);
        for (const std::string& f : stage.amberFiles) {
            const std::string cp = "cp \"$AMBERHOME/" + f + "\" " + quote(core::posixpath::join(kAmberhomeCopy, f));
            out.push_back(f == kOptionalAmberFile ? "[ ! -f \"$AMBERHOME/" + f + "\" ] || " + cp : cp);
        }
        files.push_back(ctx.fromOwn(std::string(kAmberhomeCopy)));
    }
    std::string arr = "RETURN_FILES=(";
    for (std::size_t i = 0; i < files.size(); ++i) {
        arr += (i > 0 ? " " : "") + quote(files[i]);
    }
    out.push_back(arr + ")");
    out.push_back("( cd " + up + " && for f in \"${RETURN_FILES[@]}\"; do [ -e \"$f\" ] || { echo \"ERROR: $f was not made: nothing packed\" >&2; exit 1; }; done \\");
    out.push_back("    && find \"${RETURN_FILES[@]}\" -type f | LC_ALL=C sort | xargs -d '\\n' sha256sum > " + quote(list) + " \\");
    out.push_back("    && tar -czf " + quote(tarball) + " " + quote(list) + " \"${RETURN_FILES[@]}\" )");
    out.push_back("echo \"Stage " + std::to_string(stage.after) + " of " + std::to_string(stages) +
                  " of this step is done. Copy " + stage.returnName + " to the machine with MDBridge and run there\"");
    out.push_back("echo \"  mdbridge workflow continue " + stage.returnName + "    (RNAdo: Continue...)\"");
    out.push_back("echo \"then copy the " + stage.uploadName + " it writes into $(pwd) and run: bash " + stage.nextScript + "\"");
    return out;
}

// The check and unpacking of the upload tarball at the start of the cluster stage after `stage`.
std::vector<std::string> unpackBlock(const LocalStage& stage, const StepContext& ctx, int stages) {
    const std::string up = toRoot(ctx.folder);
    const std::string list = ctx.fromOwn(ctx.name("stage" + std::to_string(stage.after + 1) + "_upload", "sha256"));
    std::vector<std::string> out{
        "# ---- Cluster mode: stage " + std::to_string(stage.after + 1) + " of " + std::to_string(stages) +
            " of this step ---------------------------------------------------",
        "# It starts from what MDBridge made on the machine where it is installed (mdbridge workflow continue):"};
    for (const Call& call : stage.calls) {
        out.push_back("#   " + callText(call));
    }
    out.push_back("UPLOAD=" + quote(stage.uploadName));
    out.push_back("[ -f \"$UPLOAD\" ] || { echo \"ERROR: $UPLOAD is not in $(pwd): run 'mdbridge workflow continue " +
                  stage.returnName + "' on the machine with MDBridge and copy the upload tarball it writes here\" >&2; exit 1; }");
    out.push_back("UNPACK=\"$(mktemp -d)\"");
    out.push_back("tar -xzf \"$UPLOAD\" -C \"$UNPACK\"");
    out.push_back("( cd \"$UNPACK\" && sha256sum --quiet --strict -c " + quote(list) +
                  " ) || { rm -rf \"$UNPACK\"; echo \"ERROR: $UPLOAD does not match its SHA-256 list: copy it again\" >&2; exit 1; }");
    out.push_back("( cd \"$UNPACK\" && tar -cf - . ) | ( cd " + up + " && tar -xf - )");
    out.push_back("rm -rf \"$UNPACK\"");
    out.push_back("");
    return out;
}

Value stringArray(const std::vector<std::string>& items) {
    Array a;
    for (const std::string& s : items) {
        a.emplace_back(s);
    }
    return Value(std::move(a));
}

std::vector<std::string> strings(const Value* v) {
    std::vector<std::string> out;
    if (v != nullptr && v->get<Array>() != nullptr) {
        for (const Value& item : *v->get<Array>()) {
            out.push_back(item.stringOr());
        }
    }
    return out;
}

Value callValue(const Call& call) {
    Array paths;
    for (const std::size_t p : call.paths) {
        paths.emplace_back(static_cast<std::int64_t>(p));
    }
    return Value(Table{{"label", Value(call.label)},
                       {"words", stringArray(call.words)},
                       {"paths", Value(std::move(paths))},
                       {"outputs", stringArray(call.outputs)},
                       {"optional_outputs", stringArray(call.optionalOutputs)}});
}

Call callFrom(const Value& v) {
    Call call;
    call.label = v.find("label") != nullptr ? v.find("label")->stringOr() : std::string();
    call.words = strings(v.find("words"));
    if (const Value* paths = v.find("paths"); paths != nullptr && paths->get<Array>() != nullptr) {
        for (const Value& p : *paths->get<Array>()) {
            const std::int64_t* n = p.get<std::int64_t>();
            if (n == nullptr || *n < 0 || static_cast<std::size_t>(*n) >= call.words.size()) {
                throw std::runtime_error("the stages file is damaged");
            }
            call.paths.push_back(static_cast<std::size_t>(*n));
        }
    }
    call.outputs = strings(v.find("outputs"));
    call.optionalOutputs = strings(v.find("optional_outputs"));
    return call;
}

std::string readBytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot read " + core::pathToUtf8(path));
    }
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

std::string fileSha(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot read " + core::pathToUtf8(path));
    }
    core::Sha256 sha;
    char buffer[65536];
    while (in) {
        in.read(buffer, sizeof buffer);
        sha.update(std::string_view(buffer, static_cast<std::size_t>(in.gcount())));
    }
    return sha.hexDigest();
}

bool isHex64(std::string_view text) {
    return text.size() == 64 && std::all_of(text.begin(), text.end(), [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
           });
}

}  // namespace

// ---- transform ------------------------------------------------------------------------------------

StepPlan transform(std::vector<GeneratedFile> files, const StepContext& ctx, const Options& options) {
    StepPlan plan;
    const std::vector<std::string> mdbridgeBlock = text::mdbridgeLines(options.mdbridge);
    std::set<std::string> generated;  // plan-relative names of the step's files
    for (const GeneratedFile& f : files) {
        generated.insert(normalised(ctx.fromOwn(f.name)));
    }
    std::set<std::string> upstream;  // the inputs' paths as the scripts write them
    for (const auto& [port, value] : ctx.inputs) {
        for (const std::string& p : value.paths) {
            upstream.insert(ctx.rel(p));
        }
    }
    auto planRel = [&](const std::string& word) {
        return isAbsolute(word) ? word : normalised(core::posixpath::join(ctx.folder, word));
    };
    auto existsHere = [&](const std::string& rel) {
        if (!isAbsolute(rel) && ctx.root.empty()) {
            return false;
        }
        std::error_code ec;
        return fs::exists(core::pathFromUtf8(isAbsolute(rel) ? rel : ctx.abspath(rel)), ec);
    };
    std::set<std::string> writeTimeOutputs;  // plan-relative
    bool staged = false;

    for (GeneratedFile& file : files) {
        if (!file.isScript() || file.content.find(kMdbridgeWord.substr(0, kMdbridgeWord.size() - 1)) == std::string::npos) {
            continue;
        }
        std::vector<std::string> lines = splitLines(file.content);
        // the MDBRIDGE lines leave the script
        for (std::size_t i = 0; i + mdbridgeBlock.size() <= lines.size(); ++i) {
            if (std::equal(mdbridgeBlock.begin(), mdbridgeBlock.end(), lines.begin() + static_cast<std::ptrdiff_t>(i))) {
                lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(i),
                            lines.begin() + static_cast<std::ptrdiff_t>(i + mdbridgeBlock.size()));
                break;
            }
        }
        lines.erase(std::remove(lines.begin(), lines.end(), std::string(kBuilderNote)), lines.end());
        plan.used = true;

        const std::vector<Item> all = items(lines);
        std::vector<std::vector<std::string>> segments(1);
        std::vector<LocalStage> stages;
        LocalStage pending;
        std::set<std::string> pendingOutputs;  // plan-relative
        std::set<std::string> clusterMade;     // plan-relative words of the cluster lines so far
        std::set<std::string> scanned;         // generated files whose words were read
        std::vector<std::string> setup;        // lines a later stage repeats
        bool seenUnit = false;
        auto closeStage = [&] {
            pending.after = static_cast<int>(stages.size()) + 1;
            stages.push_back(std::move(pending));
            pending = LocalStage{};
            pendingOutputs.clear();
            segments.emplace_back();
        };
        auto addTokens = [&](const std::vector<std::string>& words, std::set<std::string>& into) {
            for (const std::string& w : words) {
                if (w.empty() || w.find('$') != std::string::npos || startsWith(w, "-")) {
                    continue;
                }
                std::string clean = w;
                while (clean.size() > 1 && clean.back() == '/') {
                    clean.pop_back();
                }
                into.insert(planRel(clean));
            }
        };
        for (const Item& item : all) {
            if (item.kind != Kind::Unit) {
                if (item.kind == Kind::Line) {
                    std::set<std::string> words;
                    for (std::size_t k = item.comments; k < item.lines.size(); ++k) {
                        addTokens(tokens(item.lines[k]), words);
                    }
                    // the files this plan writes that the line names (a .leap file loading a PDB)
                    std::set<std::string> more;
                    for (const std::string& w : words) {
                        if (generated.count(w) != 0 && scanned.insert(w).second) {
                            for (const GeneratedFile& g : files) {
                                if (normalised(ctx.fromOwn(g.name)) == w && !g.isScript()) {
                                    for (const std::string& line : splitLines(g.content)) {
                                        addTokens(tokens(line), more);
                                    }
                                }
                            }
                        }
                    }
                    words.insert(more.begin(), more.end());
                    const bool needsLocal = std::any_of(words.begin(), words.end(),
                                                        [&](const std::string& w) { return pendingOutputs.count(w) != 0; });
                    if (needsLocal) {
                        closeStage();
                    }
                    clusterMade.insert(words.begin(), words.end());
                    if (!seenUnit && isSetupLine(item.lines[item.comments])) {
                        setup.insert(setup.end(), item.lines.begin(), item.lines.end());
                    }
                }
                segments.back().insert(segments.back().end(), item.lines.begin(), item.lines.end());
                continue;
            }
            seenUnit = true;
            const std::string& line = item.lines[item.comments];
            Analysis a;
            try {
                a = analyse(shellWords(std::string_view(line).substr(kMdbridgeWord.size())));
            } catch (const std::runtime_error& e) {
                throw std::runtime_error("cluster mode cannot run this MDBridge line when the plan is written (" +
                                         std::string(e.what()) + "): " + line);
            }
            std::vector<std::string> clusterInputs;
            std::vector<std::string> localInputs;  // words, as in the script
            bool fromPending = false;
            for (const std::size_t i : a.inputs) {
                const std::string& w = a.call.words[i];
                if (w.empty()) {
                    continue;
                }
                const std::string rel = planRel(w);
                bool isFile = true;
                if (pendingOutputs.count(rel) != 0) {
                    fromPending = true;
                } else if (writeTimeOutputs.count(rel) != 0) {
                    // checked as that call's result
                } else if (generated.count(rel) != 0) {
                    localInputs.push_back(w);
                } else if (clusterMade.count(rel) != 0 || (upstream.count(w) != 0 && !existsHere(rel))) {
                    clusterInputs.push_back(rel);
                } else if (existsHere(rel)) {
                    localInputs.push_back(w);
                } else {
                    isFile = false;  // not a file (a mutation list, a sequence)
                }
                if (isFile && std::find(a.call.paths.begin(), a.call.paths.end(), i) == a.call.paths.end()) {
                    a.call.paths.push_back(i);
                }
            }
            std::sort(a.call.paths.begin(), a.call.paths.end());
            const bool amberHere = a.amber && !options.amberhome.empty();
            const bool local = clusterInputs.empty() && !fromPending && (!a.amber || amberHere);
            std::vector<std::string>& out = segments.back();
            out.insert(out.end(), item.lines.begin(), item.lines.begin() + static_cast<std::ptrdiff_t>(item.comments));
            if (local) {  // A: runs while the plan is written
                out.push_back("# cluster mode: MDBridge ran this when the plan was written: " + callText(a.call));
                for (const std::string& w : localInputs) {
                    std::error_code ec;
                    const std::string rel = planRel(w);
                    if (generated.count(rel) == 0 && fs::is_directory(core::pathFromUtf8(isAbsolute(rel) ? rel : ctx.abspath(rel)), ec)) {
                        continue;  // a directory: its files are not listed (provisional, WG-31)
                    }
                    if (w.find('\n') != std::string::npos || w.find('\\') != std::string::npos) {
                        throw std::runtime_error("cluster mode cannot check the file " + w + " (a newline or '\\' in its name)");
                    }
                    out.push_back("[ ! -e " + quote(w) + " ] || sha256sum --quiet -c - <<'EOF' || { echo \"ERROR: the input changed since the plan was written: write the plan again (" + w + ")\" >&2; exit 1; }");
                    out.push_back(std::string(kHashPlaceholder) + "  " + w);
                    out.push_back("EOF");
                }
                if (a.amber) {
                    out.push_back("sha256sum --quiet -c - <<EOF || echo \"WARNING: AmberTools' files under $AMBERHOME are not the ones MDBridge read when the plan was written\" >&2");
                    for (const std::string& f : a.amberFiles) {
                        out.push_back(std::string(f == kOptionalAmberFile ? kOptionalHashPlaceholder : kHashPlaceholder) + "  $AMBERHOME/" + f);
                    }
                    out.push_back("EOF");
                }
                for (const std::vector<std::string>* list : {&a.call.outputs, &a.call.optionalOutputs}) {
                    for (const std::string& o : *list) {
                        if (o.find('\n') != std::string::npos || o.find('\\') != std::string::npos) {
                            throw std::runtime_error("cluster mode cannot check the file " + o + " (a newline or '\\' in its name)");
                        }
                        out.push_back("sha256sum --quiet -c - <<'EOF' || { echo \"ERROR: " + o +
                                      ", written with the plan, is missing or changed: write the plan again\" >&2; exit 1; }");
                        out.push_back(std::string(list == &a.call.outputs ? kHashPlaceholder : kOptionalHashPlaceholder) + "  " + o);
                        out.push_back("EOF");
                        writeTimeOutputs.insert(planRel(o));
                    }
                }
                plan.writeTime.push_back(a.call);
                continue;
            }
            // D: runs on this machine after the current cluster stage
            if (file.role != kRoleRun) {
                throw std::runtime_error("cluster mode: " + file.name + " (run separately) needs MDBridge for " +
                                         a.call.label + " after the cluster made its input; such a script cannot stop");
            }
            for (const std::string& rel : clusterInputs) {
                if (isAbsolute(rel)) {
                    throw std::runtime_error("cluster mode: " + a.call.label + " reads " + rel +
                                             ", which is not on this machine; copy it next to the plan or pick a file here");
                }
                addUnique(pending.returnFiles, rel);
            }
            if (a.amber && !amberHere) {
                for (const std::string& f : a.amberFiles) {
                    addUnique(pending.amberFiles, f);
                }
            }
            out.push_back("# cluster mode: MDBridge runs this on the machine where it is installed, after this stage: " +
                          callText(a.call));
            for (const std::string& o : a.call.outputs) {
                pendingOutputs.insert(planRel(o));
                addUnique(pending.uploadFiles, planRel(o));
            }
            for (const std::string& o : a.call.optionalOutputs) {
                pendingOutputs.insert(planRel(o));
                addUnique(pending.optionalUploadFiles, planRel(o));
            }
            pending.calls.push_back(a.call);
        }
        if (!pending.calls.empty()) {
            closeStage();
        }
        if (stages.empty()) {
            file.content = joinLines(lines.empty() ? lines : segments.front());
            if (!plan.writeTime.empty()) {
                plan.scripts.push_back(file.name);
            }
            continue;
        }
        if (staged) {
            throw std::runtime_error("cluster mode: two scripts of this step need MDBridge after the cluster");
        }
        staged = true;
        const int count = static_cast<int>(stages.size()) + 1;
        const auto cd = std::find(lines.begin(), lines.end(), std::string(kCdLine));
        if (cd == lines.end()) {
            throw std::runtime_error("cluster mode: " + file.name + " has no `cd \"$(dirname \"$0\")\"` line");
        }
        std::vector<std::string> names{file.name};
        for (int k = 2; k <= count; ++k) {
            names.push_back(stageScriptName(file.name, ctx.stamp, k));
        }
        for (LocalStage& s : stages) {
            const std::string k = std::to_string(s.after);
            s.returnName = ctx.name("stage" + k + "_return", "tar.gz");
            s.uploadName = ctx.name("stage" + std::to_string(s.after + 1) + "_upload", "tar.gz");
            s.nextScript = names[static_cast<std::size_t>(s.after)];
        }
        // the header of the later stages: up to `cd`, then the environment and setup lines
        std::vector<std::string> prelude(lines.begin(), cd + 1);
        auto note = [](std::vector<std::string>& header, const std::string& text) {
            auto at = std::find_if(header.begin(), header.end(),
                                   [](const std::string& l) { return startsWith(l, "# MDBridge only writes this script"); });
            at = at == header.end() ? header.begin() + std::min<std::ptrdiff_t>(2, static_cast<std::ptrdiff_t>(header.size())) : at + 1;
            header.insert(at, text);
        };
        std::vector<GeneratedFile> extra;
        for (int k = 1; k <= count; ++k) {
            std::vector<std::string> script;
            const std::string where = "# Cluster mode: stage " + std::to_string(k) + " of " + std::to_string(count) +
                                      " of this step, on the cluster (no MDBridge needed there); after stage " +
                                      std::to_string(k == count ? k - 1 : k) + " MDBridge runs on its own machine";
            if (k == 1) {
                script = segments.front();
                note(script, where);
            } else {
                script = prelude;
                for (std::string& l : script) {
                    const std::size_t at = l.find(file.name);
                    if (at != std::string::npos && startsWith(l, "#")) {
                        l.replace(at, file.name.size(), names[static_cast<std::size_t>(k - 1)]);
                    }
                }
                note(script, where);
                script.emplace_back();
                if (!setup.empty()) {
                    script.insert(script.end(), setup.begin(), setup.end());
                    script.emplace_back();
                }
                const std::vector<std::string> unpack = unpackBlock(stages[static_cast<std::size_t>(k - 2)], ctx, count);
                script.insert(script.end(), unpack.begin(), unpack.end());
                std::vector<std::string> body = segments[static_cast<std::size_t>(k - 1)];
                while (!body.empty() && body.front().empty()) {
                    body.erase(body.begin());
                }
                script.insert(script.end(), body.begin(), body.end());
            }
            if (k < count) {
                while (!script.empty() && script.back().empty()) {
                    script.pop_back();
                }
                const std::vector<std::string> pack = packBlock(stages[static_cast<std::size_t>(k - 1)], ctx, count);
                script.insert(script.end(), pack.begin(), pack.end());
            }
            if (k == 1) {
                file.content = joinLines(script);
            } else {
                extra.push_back(GeneratedFile{names[static_cast<std::size_t>(k - 1)], joinLines(script),
                                              std::string(kRoleRunSeparate),
                                              "cluster stage " + std::to_string(k) + " of " + std::to_string(count) +
                                                  " (after mdbridge workflow continue)"});
            }
        }
        plan.stages = std::move(stages);
        plan.clusterStages = count;
        plan.scripts = names;
        // the stages file `workflow continue` reads on this machine
        Array local;
        for (const LocalStage& s : plan.stages) {
            Array calls;
            for (const Call& c : s.calls) {
                calls.push_back(callValue(c));
            }
            local.emplace_back(Table{{"after", Value(static_cast<std::int64_t>(s.after))},
                                     {"return", Value(s.returnName)},
                                     {"return_files", stringArray(s.returnFiles)},
                                     {"amber_files", stringArray(s.amberFiles)},
                                     {"calls", Value(std::move(calls))},
                                     {"upload", Value(s.uploadName)},
                                     {"upload_files", stringArray(s.uploadFiles)},
                                     {"optional_upload_files", stringArray(s.optionalUploadFiles)},
                                     {"next_script", Value(s.nextScript)}});
        }
        const Value manifest(Table{{"mdbridge_cluster_stages", Value(1)},
                                   {"written_by", Value(std::string(kName) + " " + kVersion)},
                                   {"project", Value(ctx.project)},
                                   {"step", Value(ctx.step)},
                                   {"folder", Value(ctx.folder)},
                                   {"stamp", Value(ctx.stamp)},
                                   {"stages", Value(static_cast<std::int64_t>(count))},
                                   {"scripts", stringArray(names)},
                                   {"local", Value(std::move(local))}});
        plan.manifest = ctx.name("stages", "json");
        extra.push_back(GeneratedFile{plan.manifest, core::toJson(manifest, 2), std::string(kRoleInput),
                                      "cluster mode: the step's stages, read by mdbridge workflow continue"});
        files.insert(files.end(), extra.begin(), extra.end());
        break;  // `files` changed: the remaining scripts are handled below
    }
    if (staged) {  // scripts after the staged one: A only
        for (GeneratedFile& file : files) {
            if (file.isScript() && file.content.find(kMdbridgeWord.substr(0, kMdbridgeWord.size() - 1)) != std::string::npos) {
                StepPlan rest = transform({file}, ctx, options);
                if (!rest.stages.empty()) {
                    throw std::runtime_error("cluster mode: two scripts of this step need MDBridge after the cluster");
                }
                file = rest.files.front();
                plan.writeTime.insert(plan.writeTime.end(), rest.writeTime.begin(), rest.writeTime.end());
            }
        }
    }
    for (const GeneratedFile& f : files) {
        if (f.isScript() && f.content.find("$MDBRIDGE") != std::string::npos) {
            throw std::runtime_error("cluster mode: " + f.name + " still names $MDBRIDGE outside a line cluster mode can run");
        }
    }
    plan.files = std::move(files);
    return plan;
}

std::vector<std::string> summaryLines(const StepPlan& plan, const StepContext& ctx) {
    std::vector<std::string> out;
    if (!plan.used) {
        return out;
    }
    std::vector<std::string> labels;
    for (const Call& c : plan.writeTime) {
        addUnique(labels, "`" + c.label + "`");
    }
    if (!labels.empty()) {
        std::string joined;
        for (std::size_t i = 0; i < labels.size(); ++i) {
            joined += (i > 0 ? ", " : "") + labels[i];
        }
        out.push_back("- On this machine, when the plan was written: " + joined +
                      " (the script checks the files with `sha256sum` and needs no MDBridge)");
    }
    if (plan.stages.empty()) {
        out.push_back("- On the cluster: `" + (plan.scripts.empty() ? std::string("the script") : plan.scripts.front()) + "`");
        return out;
    }
    for (int k = 1; k <= plan.clusterStages; ++k) {
        std::string line = "- On the cluster, stage " + std::to_string(k) + ": `" + plan.scripts[static_cast<std::size_t>(k - 1)] + "`";
        if (k > 1) {
            line += ", which first checks and unpacks `" + plan.stages[static_cast<std::size_t>(k - 2)].uploadName + "`";
        }
        if (k < plan.clusterStages) {
            const LocalStage& s = plan.stages[static_cast<std::size_t>(k - 1)];
            line += (k > 1 ? "; it" : ", which") + std::string(" ends by packing `") + s.returnName + "` (";
            std::vector<std::string> files = s.returnFiles;
            if (!s.amberFiles.empty()) {
                files.push_back("AmberTools' " + std::to_string(s.amberFiles.size()) + " files");
            }
            for (std::size_t i = 0; i < files.size(); ++i) {
                line += (i > 0 ? ", " : "") + files[i];
            }
            line += ")";
            out.push_back(line);
            std::vector<std::string> calls;
            for (const Call& c : s.calls) {
                addUnique(calls, "`" + c.label + "`");
            }
            std::string joined;
            for (std::size_t i = 0; i < calls.size(); ++i) {
                joined += (i > 0 ? ", " : "") + calls[i];
            }
            out.push_back("- Stop: copy it here and run `mdbridge workflow continue " + s.returnName +
                          "` (RNAdo: Continue...): it runs " + joined + " and packs `" + s.uploadName +
                          "` to copy into the cluster's `" + (ctx.folder.empty() ? std::string(".") : ctx.folder) + "`");
        } else {
            out.push_back(line);
        }
    }
    return out;
}

std::string checkText(const StepPlan& plan) {
    if (!plan.used) {
        return {};
    }
    if (plan.stages.empty()) {
        return "cluster mode: MDBridge's part of this step runs when the plan is written; its scripts need no MDBridge";
    }
    return "cluster mode: this step runs in " + std::to_string(plan.clusterStages) + " stages on the cluster and stops " +
           std::to_string(plan.stages.size()) + (plan.stages.size() == 1 ? " time" : " times") +
           " for MDBridge on this machine (mdbridge workflow continue); see the summary";
}

std::string localAmberhome() {
    auto valid = [](const std::string& dir) {
        std::error_code ec;
        return !dir.empty() && fs::is_regular_file(core::pathFromUtf8(dir) / "dat" / "leap" / "lib" / "RNA.lib", ec);
    };
    const std::string env = core::process::environmentVariable("AMBERHOME");
    if (valid(env)) {
        return env;
    }
    if (const std::optional<std::string> tleap = core::process::which("tleap")) {
        std::error_code ec;
        const fs::path real = fs::weakly_canonical(core::pathFromUtf8(*tleap), ec);
        const std::string dir = core::pathToUtf8((ec ? core::pathFromUtf8(*tleap) : real).parent_path().parent_path());
        if (valid(dir)) {
            return dir;
        }
    }
    return {};
}

std::vector<std::string> resolvedWords(const Call& call, const std::string& stepDir, const std::string& amberhome) {
    std::vector<std::string> words = call.words;
    for (const std::size_t i : call.paths) {
        std::string& w = words[i];
        if (w == kAmberhomeWord) {
            w = amberhome;
        } else if (!isAbsolute(w)) {
            w = core::pathToUtf8((core::pathFromUtf8(stepDir) / core::pathFromUtf8(w)).lexically_normal());
        }
    }
    return words;
}

std::string fillHashes(std::string_view script, const std::string& stepDir, const std::string& amberhome) {
    std::vector<std::string> out;
    for (const std::string& line : splitLines(script)) {
        const bool optional = startsWith(line, std::string(kOptionalHashPlaceholder) + "  ");
        if (!optional && !startsWith(line, std::string(kHashPlaceholder) + "  ")) {
            out.push_back(line);
            continue;
        }
        const std::string path = line.substr((optional ? kOptionalHashPlaceholder : kHashPlaceholder).size() + 2);
        fs::path file;
        if (startsWith(path, "$AMBERHOME/")) {
            file = core::pathFromUtf8(amberhome) / core::pathFromUtf8(path.substr(11));
        } else if (isAbsolute(path)) {
            file = core::pathFromUtf8(path);
        } else {
            file = core::pathFromUtf8(stepDir) / core::pathFromUtf8(path);
        }
        std::error_code ec;
        if (!fs::is_regular_file(file, ec)) {
            if (optional) {
                continue;
            }
            throw std::runtime_error("cluster mode: " + path + " is missing after MDBridge's write-time part");
        }
        out.push_back(fileSha(file) + "  " + path);
    }
    return joinLines(out);
}

std::string maskHashes(std::string_view text) {
    std::vector<std::string> out;
    for (std::string line : splitLines(text)) {
        if (line.size() > 66 && isHex64(std::string_view(line).substr(0, 64)) && line.compare(64, 2, "  ") == 0) {
            line = std::string(kHashPlaceholder) + line.substr(64);
        }
        out.push_back(std::move(line));
    }
    return joinLines(out);
}

// ---- continue ---------------------------------------------------------------------------------------

ContinueResult continueStage(const std::string& tarball, const std::string& root, const Command& command,
                             std::int64_t mtime) {
    std::vector<io::tarball::Member> members;
    try {
        members = io::tarball::readFile(tarball);
    } catch (const io::tarball::TarError& e) {
        throw std::runtime_error(tarball + ": " + e.what());
    }
    // the SHA-256 list: <folder>/<project>_<NN>_stage<k>-return[_<stamp>].sha256
    const io::tarball::Member* list = nullptr;
    int stage = 0;
    for (const io::tarball::Member& m : members) {
        const std::string base = core::posixpath::basename(m.name);
        if (m.directory || !endsWith(base, ".sha256")) {
            continue;
        }
        int n = 0;
        for (std::size_t at = base.find("_stage"); at != std::string::npos && n == 0; at = base.find("_stage", at + 1)) {
            std::size_t k = at + 6;
            int digits = 0;
            while (k < base.size() && base[k] >= '0' && base[k] <= '9' && digits < 6) {
                n = n * 10 + (base[k++] - '0');
                ++digits;
            }
            if (base.compare(k, 7, "-return") != 0) {
                n = 0;
            }
        }
        if (n > 0) {
            if (list != nullptr) {
                throw std::runtime_error(tarball + " holds two SHA-256 lists of cluster stages");
            }
            list = &m;
            stage = n;
        }
    }
    if (list == nullptr) {
        throw std::runtime_error(tarball + " is not the return tarball of a cluster stage (no <project>_<NN>_stage<k>-return SHA-256 list in it)");
    }
    std::map<std::string, std::string> sums;
    for (const std::string& line : splitLines(list->data)) {
        if (line.empty()) {
            continue;
        }
        if (line.size() < 67 || !isHex64(std::string_view(line).substr(0, 64)) || (line[65] != ' ' && line[65] != '*') || line[64] != ' ') {
            throw std::runtime_error(tarball + ": its SHA-256 list has a line it cannot read: " + line);
        }
        std::string name = line.substr(66);
        while (startsWith(name, "./")) {
            name.erase(0, 2);
        }
        sums[name] = line.substr(0, 64);
    }
    std::map<std::string, const io::tarball::Member*> byName;
    for (const io::tarball::Member& m : members) {
        if (!m.directory && &m != list) {
            if (sums.count(m.name) == 0) {
                throw std::runtime_error(tarball + ": " + m.name + " is not in its SHA-256 list");
            }
            byName[m.name] = &m;
        }
    }
    for (const auto& [name, sum] : sums) {
        auto it = byName.find(name);
        if (it == byName.end()) {
            throw std::runtime_error(tarball + ": " + name + " is in its SHA-256 list but not in the tarball (copied incompletely?)");
        }
        if (core::sha256Hex(it->second->data) != sum) {
            throw std::runtime_error(tarball + ": " + name + " does not match its SHA-256 list (copied incompletely or changed): copy it again");
        }
    }
    const std::string folder = core::posixpath::dirname(list->name);
    std::string manifestName = core::posixpath::basename(list->name);
    {
        const std::string from = "_stage" + std::to_string(stage) + "-return";
        manifestName.replace(manifestName.find(from), from.size(), "_stages");
        manifestName.replace(manifestName.size() - 7, 7, ".json");
    }
    const fs::path relManifest = core::pathFromUtf8(folder.empty() ? manifestName : folder + "/" + manifestName);
    // the plan directory
    fs::path planDir;
    std::error_code ec;
    if (!root.empty()) {
        planDir = core::pathFromUtf8(root);
        if (!fs::is_regular_file(planDir / relManifest, ec)) {
            throw std::runtime_error("the plan directory " + root + " has no " + core::pathToUtf8(relManifest) +
                                     ": give the directory of the plan that wrote this step");
        }
    } else {
        std::vector<fs::path> starts{fs::absolute(core::pathFromUtf8(tarball), ec).parent_path(), fs::current_path(ec)};
        for (const fs::path& start : starts) {
            for (fs::path p = start; !p.empty(); p = p.parent_path()) {
                if (fs::is_regular_file(p / relManifest, ec)) {
                    planDir = p;
                    break;
                }
                if (p == p.parent_path()) {
                    break;
                }
            }
            if (!planDir.empty()) {
                break;
            }
        }
        if (planDir.empty()) {
            throw std::runtime_error("no plan directory with " + core::pathToUtf8(relManifest) +
                                     " found above the tarball or the current directory: give the plan directory");
        }
    }
    const Value manifest = core::parseJson(readBytes(planDir / relManifest), core::pathToUtf8(planDir / relManifest));
    const Value* localStages = manifest.find("local");
    const Value* stageValue = nullptr;
    if (localStages != nullptr && localStages->get<Array>() != nullptr) {
        for (const Value& s : *localStages->get<Array>()) {
            const Value* after = s.find("after");
            if (after != nullptr && after->get<std::int64_t>() != nullptr && *after->get<std::int64_t>() == stage) {
                stageValue = &s;
            }
        }
    }
    if (stageValue == nullptr) {
        throw std::runtime_error(core::pathToUtf8(relManifest) + " has no local stage after cluster stage " + std::to_string(stage));
    }
    const std::string expectedReturn = stageValue->find("return") != nullptr ? stageValue->find("return")->stringOr() : std::string();
    if (core::posixpath::basename(tarball) != expectedReturn && !expectedReturn.empty()) {
        const std::string listName = core::posixpath::splitext(core::posixpath::splitext(expectedReturn).first).first + ".sha256";
        if (core::posixpath::basename(list->name) != listName) {
            throw std::runtime_error(tarball + " is not " + expectedReturn + ", which this plan's step expects (another plan or stamp?)");
        }
    }
    for (const std::string& f : strings(stageValue->find("return_files"))) {
        const bool present = std::any_of(sums.begin(), sums.end(), [&](const auto& kv) {
            return kv.first == f || startsWith(kv.first, f + "/");
        });
        if (!present) {
            throw std::runtime_error(tarball + " lacks " + f + ", which the local stage needs");
        }
    }
    // unpack into the plan directory
    for (const io::tarball::Member& m : members) {
        if (m.directory) {
            continue;
        }
        core::writeFileInside(planDir, m.name, m.data, m.executable);
    }
    ContinueResult result;
    result.root = core::pathToUtf8(planDir);
    result.folder = folder;
    result.stage = stage;
    if (const Value* n = manifest.find("stages"); n != nullptr && n->get<std::int64_t>() != nullptr) {
        result.stages = static_cast<int>(*n->get<std::int64_t>());
    }
    const fs::path stepDir = folder.empty() ? planDir : planDir / core::pathFromUtf8(folder);
    const std::string stepDirText = core::pathToUtf8(stepDir);
    const std::string amberhome = core::pathToUtf8(stepDir / std::string(kAmberhomeCopy));
    if (const Value* calls = stageValue->find("calls"); calls != nullptr && calls->get<Array>() != nullptr) {
        for (const Value& c : *calls->get<Array>()) {
            const Call call = callFrom(c);
            std::string messages;
            const int status = command(resolvedWords(call, stepDirText, amberhome), messages);
            result.messages += messages;
            if (status != 0) {
                throw std::runtime_error(call.label + " failed (exit status " + std::to_string(status) + ")" +
                                         (messages.empty() ? std::string() : ":\n" + core::pythonRstrip(messages)));
            }
            result.ran.push_back(call.label);
        }
    }
    // the upload tarball
    const std::string uploadName = stageValue->find("upload") != nullptr ? stageValue->find("upload")->stringOr() : std::string();
    const std::string uploadList = core::posixpath::splitext(core::posixpath::splitext(uploadName).first).first + ".sha256";
    std::vector<io::tarball::Member> upload;
    std::string sumsText;
    auto add = [&](const std::string& rel, bool optional) {
        const fs::path p = planDir / core::pathFromUtf8(rel);
        std::error_code e;
        if (!fs::is_regular_file(p, e) || (!optional && fs::file_size(p, e) == 0)) {
            if (optional) {
                return;
            }
            throw std::runtime_error("MDBridge's local stage did not write " + rel);
        }
        io::tarball::Member m;
        m.name = rel;
        m.data = readBytes(p);
        sumsText += core::sha256Hex(m.data) + "  " + rel + "\n";
        upload.push_back(std::move(m));
    };
    for (const std::string& f : strings(stageValue->find("upload_files"))) {
        add(f, false);
    }
    for (const std::string& f : strings(stageValue->find("optional_upload_files"))) {
        add(f, true);
    }
    const std::string listRel = folder.empty() ? uploadList : folder + "/" + uploadList;
    upload.insert(upload.begin(), io::tarball::Member{listRel, sumsText, false, false});
    const std::string uploadRel = folder.empty() ? uploadName : folder + "/" + uploadName;
    core::writeFileInside(planDir, uploadRel, io::tarball::write(upload, mtime));
    result.upload = core::pathToUtf8(planDir / core::pathFromUtf8(uploadRel));
    const std::string next = stageValue->find("next_script") != nullptr ? stageValue->find("next_script")->stringOr() : std::string();
    result.nextScript = folder.empty() ? next : folder + "/" + next;
    return result;
}

}  // namespace mdbridge::workflow::cluster
