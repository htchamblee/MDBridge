#pragma once
// The Lua host of the workflow generators (docs/specs/m7-plan.md 4.4, 4.5): one sandboxed Lua 5.4
// state per generator file, with a memory cap and an instruction budget per call, errors that carry
// the file and line, and core::Value <-> Lua conversion (convert.hpp).
//
// Sandbox: the globals hold only `mdb`, `string`, `table`, `math`, `utf8` and the base functions
// without dofile, loadfile, warn and collectgarbage. `load` reads text only (mode "t", whatever the
// caller asks). `print` writes to the program's log (Options::print; at most kMaxPrintLines lines
// per call), never into generated files or issues (LUA-07). rawset refuses read-only views as an
// assignment does and assigns to an mdb.dict as an assignment does; rawget, rawlen and next read
// their data (LUA-08). string.find, match, gmatch and gsub count their work against the
// instruction budget and classify characters as the C locale does (LUA-03). Work done in C counts
// against the same budget: every byte the state allocates (1 instruction per 16 bytes), and the
// loops of string.rep, table.move / insert / remove / sort, utf8.len / offset / codepoint,
// tonumber, load and of the API's C++ functions (LUA-10). Strings compare by bytes whatever the
// program's locale, and table.sort chooses its pivots without the clock (LUA-15). `math.random` starts
// from a fixed seed and `math.randomseed` needs an explicit one (no seeding from the clock). `string.dump` is removed. The io, os, package, debug and
// coroutine libraries are not even compiled in. `pcall` and `xpcall` cannot catch running out of time
// or memory: those errors always reach the host (and xpcall's handler is not called for them).
// `setmetatable` refuses metatables with `__gc`: Lua runs finalizers with hooks off, where the
// instruction budget could not stop them.
//
// `mdb` holds `mdb.null` (core::Value's null inside arrays and tables) and `mdb.sorted_pairs(t)` (the
// keys of `t` in sorted order: numbers, then strings by bytes); the API of section 4.4 is added on top
// of this host (api.hpp).
//
// A State is not thread-safe; different States may be used on different threads at the same time.

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <new>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mdbridge/core/value.hpp"

struct lua_State;

namespace mdbridge::workflow::lua {

struct Limits {
    // Bytes the state may hold at once (Lua's allocator; plan 4.5: 256 MiB).
    std::size_t memoryBytes = std::size_t{256} << 20;
    // Lua VM instructions per call from C++ (State::protect and the functions built on it),
    // counted in steps of kInstructionStep. Work done in C is charged to it too (LUA-10).
    std::uint64_t instructions = 100'000'000;
    // Wall-clock seconds per call (LUA-11), checked every kInstructionStep instructions; 0: none.
    double seconds = 20.0;
};

// What several calls share (LUA-11): a flag that stops them (the window's Cancel), a deadline and a
// pool of instructions every call takes its work from (a plan's limit for all its generators). Set
// with State::setRunControl; the pointed-to objects must outlive the calls.
struct RunControl {
    const std::atomic<bool>* cancel = nullptr;
    std::optional<std::chrono::steady_clock::time_point> deadline;
    std::atomic<std::uint64_t>* instructionsLeft = nullptr;
};

// The granularity of the instruction budget (the count hook fires every this many instructions).
inline constexpr int kInstructionStep = 1000;

// The string-hash seed of new states. Fixed, so that the order of `pairs` over string keys is the
// same in every run; tests run generators under two seeds to show that no output depends on it.
inline constexpr unsigned int kDefaultHashSeed = 0x4d444231u;  // "MDB1"

// Where the sandbox's `print` writes: one call per printed line, with the file and line of the
// Lua code that printed (0 when unknown). An empty sink writes core::logMessage(Warning,
// "<file>:<line>: <text>"), which the command line prints on stderr and the window in its log.
using PrintSink = std::function<void(const std::string& file, int line, const std::string& text)>;

// Lines `print` writes per call from C++; the next one reads "... (further output of print left
// out)" and the rest is dropped.
inline constexpr int kMaxPrintLines = 100;
// Bytes of one printed line (longer lines end with "..."), and of all lines of one call (LUA-12).
inline constexpr std::size_t kMaxPrintLineBytes = 2000;
inline constexpr std::size_t kMaxPrintBytes = 32 * 1024;

// `text` made safe to show in a terminal, a log or a window (LUA-14): control characters (C0 but
// the tab, DEL, C1), the Unicode line and paragraph separators and the bidirectional controls are
// written as escapes ("\n", "\x1b", "\u{202e}"), bytes that are not UTF-8 as "\xff"; at most
// `maxBytes` bytes (cut at a character, then "...").
std::string displayText(std::string_view text, std::size_t maxBytes = 4096);

struct Options {
    Limits limits;
    unsigned int hashSeed = kDefaultHashSeed;
    PrintSink print;
};

// The texts of the step's issue when a generator exceeds a limit (plan 4.5), after the plan's
// "internal error while checking this step: ".
inline constexpr std::string_view kOutOfTime = "the generator ran out of time";
inline constexpr std::string_view kOutOfMemory = "the generator ran out of memory";
// The text when RunControl::cancel was set (LUA-11).
inline constexpr std::string_view kCancelled = "the generator was cancelled";
// The prefix MDATK's plan puts before an exception escaping a step's check (plan.py:290).
inline constexpr std::string_view kIssuePrefix = "internal error while checking this step: ";

// An error of a generator file: a syntax error, an error raised while it ran, a limit reached, or a
// value it gave that has no core::Value.
class Error : public std::runtime_error {
public:
    enum class Kind { Syntax, Runtime, OutOfMemory, OutOfTime, Conversion, Cancelled };

    // what() is "file:line: message", or "file: message" when the line is not known (0).
    Error(Kind kind, std::string file, int line, std::string message);

    Kind kind() const noexcept { return m_kind; }
    // The generator file (the name the State was given) or, for a chunk loaded with `load`, that
    // chunk's name.
    const std::string& file() const noexcept { return m_file; }
    int line() const noexcept { return m_line; }
    // The message without the file and line.
    const std::string& message() const noexcept { return m_message; }

    // The issue the plan reports for the step: kIssuePrefix + kOutOfTime / kOutOfMemory /
    // kCancelled for the limits, kIssuePrefix + what() for every other error.
    std::string issueText() const;

private:
    Kind m_kind;
    std::string m_file;
    int m_line;
    std::string m_message;
};

class State;

// A Lua value kept for C++ (a registry reference). It may outlive its State; it is then empty.
class Ref {
public:
    Ref() = default;
    Ref(Ref&& other) noexcept;
    Ref& operator=(Ref&& other) noexcept;
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    ~Ref();

    // True for a reference to a value other than nil.
    explicit operator bool() const noexcept;

private:
    friend class State;
    Ref(std::weak_ptr<void> owner, int ref) : m_owner(std::move(owner)), m_ref(ref) {}
    void reset() noexcept;

    std::weak_ptr<void> m_owner;
    int m_ref = -2;  // LUA_NOREF
};

class State {
public:
    // A new sandboxed state for the generator file `fileName` (a user step's path, or the name of a
    // built-in generator such as "steps/amber.lua"): the name its chunks and errors carry.
    explicit State(std::string fileName, Options options = {});
    ~State();
    State(const State&) = delete;
    State& operator=(const State&) = delete;

    const std::string& file() const noexcept;
    const Options& options() const noexcept;

    // The run control of the following calls (nullptr: none, the default). Not owned.
    void setRunControl(const RunControl* control) noexcept;

    // Runs `source` (Lua text; binary chunks are refused) as the file's main chunk, with a fresh
    // instruction budget, and returns its results. Throws Error.
    std::vector<Ref> run(std::string_view source);

    // Calls `function` with `args` (read-only tables, convert.hpp) and converts its results.
    // Throws Error (also for results that have no core::Value).
    std::vector<core::Value> call(const Ref& function, std::span<const core::Value> args);

    // The field `key` of the table (or read-only table) `table`; empty if absent. Throws Error.
    Ref field(const Ref& table, std::string_view key);
    // The global `name` of the state; empty if absent.
    Ref global(std::string_view name);
    // `ref` converted to a core::Value. Throws Error.
    core::Value value(const Ref& ref);
    // The Lua type name of `ref`'s value ("nil", "table", "function", ...).
    std::string typeName(const Ref& ref);

    // Runs `body` in protected mode with a fresh instruction budget: Lua errors raised in `body`
    // (including in Lua functions it calls with lua_call) and the limits become Error, C++
    // exceptions thrown by `body` propagate unchanged. The stack is restored afterwards. This is the
    // way to use the raw state: the functions below and in convert.hpp need it.
    void protect(const std::function<void(lua_State*)>& body);

    // Inside `protect`: a reference to the value at `index`, and pushing a reference's value.
    Ref makeRef(lua_State* L, int index);
    void push(lua_State* L, const Ref& ref);

    // Bytes the state holds now.
    std::size_t memoryInUse() const noexcept;

    struct Impl;

private:
    std::shared_ptr<Impl> m_impl;
};

// Raises a Lua error with `message`, prefixed with the file and line of the calling Lua function
// (as luaL_error does). Never returns.
[[noreturn]] void raise(lua_State* L, std::string_view message);

// Marks the state as out of memory (a C++ allocation of a host function failed or would pass the
// cap): the call ends with Error::Kind::OutOfMemory, and pcall cannot catch it.
void markOutOfMemory(lua_State* L) noexcept;

// The body of a lua_CFunction written in C++: C++ exceptions (std::exception) thrown by `body` become
// Lua errors with their what() text (a lua::Error's message()), raised after the exception is
// destroyed; std::bad_alloc and Error::Kind::OutOfMemory mark the state out of memory. Lua's own
// errors pass through (they are not std::exception). Use as `return guarded(L, [&] { ...; return
// results; });`.
template <class Body>
int guarded(lua_State* L, Body&& body) {
    std::string message;
    try {
        return std::forward<Body>(body)();
    } catch (const std::bad_alloc&) {
        markOutOfMemory(L);
        message = std::string(kOutOfMemory);
    } catch (const Error& error) {
        if (error.kind() == Error::Kind::OutOfMemory) {
            markOutOfMemory(L);
        }
        message = error.message();
    } catch (const std::exception& error) {
        message = error.what();
    }
    raise(L, message);
}

// A lua_CFunction that runs `F` inside guarded (LUA-13): register every C function written in C++
// as safe<f>, so that no C++ exception crosses Lua's frames.
template <int (*F)(lua_State*)>
int safe(lua_State* L) {
    return guarded(L, [L] { return F(L); });
}

}  // namespace mdbridge::workflow::lua
