// The sandboxed Lua state of a generator file (host.hpp).

#include "mdbridge/workflow/lua/host.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include "host_internal.hpp"
#include "lua_seed.hpp"
#include "mdbridge/core/log.hpp"
#include "mdbridge/workflow/lua/convert.hpp"

namespace mdbridge::workflow::lua {

namespace {

// What the allocator, the count hook and the sandbox functions share; the allocator's userdata (its
// SeedSource base gives lstate.c the hash seed, lua_seed.hpp).
struct Control : detail::SeedSource {
    std::string file;           // State::file()
    std::string chunkShortSrc;  // how Lua names the file in messages (lua_Debug::short_src)
    std::size_t used = 0;       // bytes allocated
    std::size_t cpp = 0;        // C++ bytes host functions hold (Reservation, LUA-12)
    std::size_t limit = 0;      // Limits::memoryBytes
    std::uint64_t executed = 0;  // instructions of the current call
    std::uint64_t budget = 0;    // Limits::instructions
    bool active = false;         // inside State::protect
    bool closing = false;        // lua_close: finalizers get no budget
    bool timeExceeded = false;
    bool cancelled = false;      // RunControl::cancel seen (LUA-11)
    // LUA-16: out of memory, sticky for the call: set when the allocator refuses a block twice (Lua
    // retries once after a full collection) or a host function runs out of memory; a refusal that
    // was not retried yet (retryPending) counts too, so a __close handler that raises during the
    // unwinding cannot turn the memory error into an ordinary one that pcall catches
    bool outOfMemory = false;
    bool retryPending = false;
    const void* retryBlock = nullptr;
    std::size_t retrySize = 0;
    bool internalError = false;  // a C++ exception crossed Lua's frames (LUA-13)
    // the wall-clock deadline of the call and the shared run control (LUA-11)
    std::chrono::steady_clock::time_point deadline;
    bool hasDeadline = false;
    const RunControl* run = nullptr;
    // where the budget ran out, and the error the message handler saw
    std::string timeFile;
    int timeLine = 0;
    bool handled = false;
    std::string errorFile;
    int errorLine = 0;
    std::string errorMessage;
    PrintSink print;   // Options::print
    int printed = 0;   // lines printed in the current call
    std::size_t printedBytes = 0;

    bool outOfMemoryNow() const noexcept { return outOfMemory || retryPending; }
    bool limitReached() const noexcept { return outOfMemoryNow() || timeExceeded || cancelled || internalError; }
};

Control& control(lua_State* L) {
    void* data = nullptr;
    lua_getallocf(L, &data);
    return *static_cast<Control*>(static_cast<detail::SeedSource*>(data));
}

void* allocate(void* data, void* block, std::size_t oldSize, std::size_t newSize) noexcept {
    Control& c = *static_cast<Control*>(static_cast<detail::SeedSource*>(data));
    const std::size_t old = block != nullptr ? oldSize : 0;  // without a block, oldSize is a type code
    if (newSize == 0) {
        std::free(block);
        c.used -= old;
        return nullptr;
    }
    const bool retry = c.retryPending && block == c.retryBlock && newSize == c.retrySize;
    if (newSize > old && newSize - old > c.limit - std::min(c.used + c.cpp, c.limit)) {
        // over the cap: Lua collects garbage and tries once more, then raises LUA_ERRMEM (LUA-16)
        if (retry) {
            c.outOfMemory = true;
            c.retryPending = false;
        } else {
            c.retryPending = true;
            c.retryBlock = block;
            c.retrySize = newSize;
        }
        return nullptr;
    }
    void* grown = std::realloc(block, newSize);
    if (grown == nullptr) {
        if (newSize <= old) {
            return block;  // Lua assumes that shrinking never fails
        }
        c.retryPending = !retry;
        c.outOfMemory = c.outOfMemory || retry;
        c.retryBlock = block;
        c.retrySize = newSize;
        return nullptr;
    }
    if (retry) {
        c.retryPending = false;  // the collection made room
    }
    if (newSize > old && c.active) {
        c.executed += (newSize - old) / detail::kBytesPerInstruction;  // LUA-10: checked by the next hook
    }
    c.used = c.used - old + newSize;
    return grown;
}

// Where Lua names a function's chunk: the full name for files ("@...") and literal names ("=..."),
// Lua's short form for chunks loaded from strings.
std::string sourceName(const lua_Debug& ar) {
    if (ar.source != nullptr && (ar.source[0] == '@' || ar.source[0] == '=')) {
        return std::string(ar.source + 1);
    }
    return std::string(ar.short_src);
}

// If `message` starts with "<shortSrc>:<line>: ", that line and the rest of the message.
bool splitLocation(std::string_view message, std::string_view shortSrc, int& line, std::string& rest) {
    if (shortSrc.empty() || message.size() <= shortSrc.size() + 1 || message.substr(0, shortSrc.size()) != shortSrc ||
        message[shortSrc.size()] != ':') {
        return false;
    }
    std::size_t at = shortSrc.size() + 1;
    long long number = 0;
    const std::size_t digits = at;
    while (at < message.size() && message[at] >= '0' && message[at] <= '9' && number < 100'000'000) {
        number = number * 10 + (message[at] - '0');
        ++at;
    }
    if (at == digits || message.substr(at, 2) != ": ") {
        return false;
    }
    line = static_cast<int>(number);
    rest = std::string(message.substr(at + 2));
    return true;
}

// Raises "ran out of time", recording where the budget ran out (`ar`: the running Lua function).
[[noreturn]] void outOfTime(lua_State* L, Control& c, lua_Debug* ar) {
    if (!c.timeExceeded) {
        c.timeExceeded = true;
        try {
            if (ar != nullptr && lua_getinfo(L, "Sl", ar) != 0 && ar->currentline > 0) {
                c.timeFile = sourceName(*ar);
                c.timeLine = ar->currentline;
            }
        } catch (const std::exception&) {  // std::bad_alloc: no location
        }
    }
    lua_pushlstring(L, kOutOfTime.data(), kOutOfTime.size());
    lua_error(L);
    std::abort();  // not reached: lua_error throws
}

// Raises "was cancelled" (LUA-11).
[[noreturn]] void cancelled(lua_State* L, Control& c) {
    c.cancelled = true;
    lua_pushlstring(L, kCancelled.data(), kCancelled.size());
    lua_error(L);
    std::abort();  // not reached: lua_error throws
}

// The checks of the count hook and of charged work: the budget, then the run control's flag and
// the deadline (LUA-11).
void checkLimits(lua_State* L, Control& c, lua_Debug* ar) {
    if (c.closing || c.executed > c.budget) {
        outOfTime(L, c, ar);
    }
    if (c.run != nullptr && c.run->cancel != nullptr && c.run->cancel->load(std::memory_order_relaxed)) {
        cancelled(L, c);
    }
    if (c.hasDeadline && std::chrono::steady_clock::now() >= c.deadline) {
        outOfTime(L, c, ar);
    }
}

void countHook(lua_State* L, lua_Debug* ar) {
    Control& c = control(L);
    c.executed += kInstructionStep;
    checkLimits(L, c, ar);
}

// The message handler of State::protect: records the file, line and text of the error.
int messageHandler(lua_State* L) {
    Control& c = control(L);
    try {
        std::string message;
        if (lua_type(L, 1) == LUA_TSTRING || lua_type(L, 1) == LUA_TNUMBER) {
            std::size_t size = 0;
            lua_pushvalue(L, 1);
            const char* text = lua_tolstring(L, -1, &size);
            message.assign(text, size);
            lua_pop(L, 1);
        } else if (luaL_callmeta(L, 1, "__tostring") != 0 && lua_type(L, -1) == LUA_TSTRING) {
            message = lua_tostring(L, -1);
            lua_pop(L, 1);
        } else {
            message = std::string("(error object is a ") + luaL_typename(L, 1) + " value)";
        }
        std::string file = c.file;
        int line = 0;
        bool innermost = true;
        bool located = false;
        lua_Debug ar;
        for (int level = 1; !located && lua_getstack(L, level, &ar) != 0; ++level) {
            if (lua_getinfo(L, "Sl", &ar) == 0 || ar.currentline <= 0) {
                continue;
            }
            if (innermost) {  // by default the innermost Lua function
                file = sourceName(ar);
                line = ar.currentline;
                innermost = false;
            }
            std::string rest;
            int at = 0;
            if (splitLocation(message, ar.short_src, at, rest)) {  // "where:line: " of error(msg, level)
                file = sourceName(ar);
                line = at;
                message = std::move(rest);
                located = true;
            }
        }
        std::string rest;
        int at = 0;
        if (!located && splitLocation(message, c.chunkShortSrc, at, rest)) {  // a function that has returned
            file = c.file;
            line = at;
            message = std::move(rest);
        }
        c.errorFile = std::move(file);
        c.errorLine = line;
        c.errorMessage = std::move(message);
        c.handled = true;
    } catch (const std::exception&) {  // std::bad_alloc: the error is reported without its location
    }
    lua_settop(L, 1);
    return 1;
}

int panic(lua_State* L) {
    const char* message = lua_tostring(L, -1);
    std::fprintf(stderr, "MDBridge: Lua error outside a protected call: %s\n", message != nullptr ? message : "?");
    std::fflush(stderr);
    return 0;  // Lua aborts
}

// --- the sandbox's replacements -------------------------------------------------------------------

// After a protected call inside the sandbox: running out of time or memory, a cancel and an
// exception that crossed Lua's frames are passed on. The last has no Lua error object (the value on
// the stack is whatever was there, LUA-13): it is replaced by a message.
void passLimits(lua_State* L, int status) {
    Control& c = control(L);
    if (status == LUA_ERRMEM) {
        c.outOfMemory = true;
    }
    if (status != LUA_OK && status != LUA_ERRRUN && status != LUA_ERRMEM && status != LUA_ERRERR) {
        c.internalError = true;
        lua_settop(L, 0);
        lua_pushliteral(L, "internal error: an exception crossed the Lua interpreter");
        lua_error(L);
    }
    if (status != LUA_OK && c.limitReached()) {
        lua_error(L);
    }
}

int sandboxPcall(lua_State* L) {
    luaL_checkany(L, 1);
    const int status = lua_pcall(L, lua_gettop(L) - 1, LUA_MULTRET, 0);
    passLimits(L, status);
    luaL_checkstack(L, 1, nullptr);  // the results may fill the stack
    lua_pushboolean(L, status == LUA_OK ? 1 : 0);
    lua_insert(L, 1);
    return lua_gettop(L);
}

// The message handler xpcall installs (upvalue: the caller's handler). Once the time or memory has
// run out, the caller's handler is not called: Lua runs a message handler before it unwinds, and an
// error raised by the count hook leaves hooks off until then, so a handler that loops could not be
// stopped.
int xpcallHandler(lua_State* L) {
    const Control& c = control(L);
    if (c.limitReached()) {
        lua_settop(L, 1);
        return 1;
    }
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, 1);
    return 1;
}

int sandboxXpcall(lua_State* L) {
    const int n = lua_gettop(L);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_pushvalue(L, 2);
    lua_pushcclosure(L, xpcallHandler, 1);
    lua_replace(L, 2);
    lua_pushvalue(L, 1);  // f, h, args... -> h, f, args...
    lua_pushvalue(L, 2);
    lua_replace(L, 1);
    lua_replace(L, 2);
    const int status = lua_pcall(L, n - 2, LUA_MULTRET, 1);
    passLimits(L, status);
    luaL_checkstack(L, 1, nullptr);
    lua_pushboolean(L, status == LUA_OK ? 1 : 0);
    lua_replace(L, 1);
    return lua_gettop(L);
}

// load(chunk [, chunkname [, mode [, env]]]): strings of Lua text only (mode is always "t")
int sandboxLoad(lua_State* L) {
    if (lua_type(L, 1) != LUA_TSTRING) {
        return luaL_argerror(L, 1, "string expected (the sandbox loads Lua text only)");
    }
    std::size_t size = 0;
    const char* text = lua_tolstring(L, 1, &size);
    std::size_t nameSize = 0;
    const char* given = luaL_optlstring(L, 2, nullptr, &nameSize);
    (void)luaL_optstring(L, 3, "t");  // accepted for compatibility; the mode is always "t"
    const bool hasEnv = !lua_isnone(L, 4);
    detail::chargeInstructions(L, size);  // LUA-10: the parser's work over the text
    // LUA-14: a chunk is named after the generator file that loads it, so that "@steps/other.lua"
    // cannot make an error look like another file's
    Control& c = control(L);
    std::string chunkName;
    try {
        std::string_view name = given != nullptr ? std::string_view(given, nameSize) : std::string_view("text");
        if (!name.empty() && (name.front() == '=' || name.front() == '@')) {
            name.remove_prefix(1);
        }
        chunkName = "=" + c.file + " (load " + displayText(name, 60) + ")";
    } catch (const std::bad_alloc&) {
        c.outOfMemory = true;
        return luaL_error(L, "%s", kOutOfMemory.data());
    }
    const int status = luaL_loadbufferx(L, text, size, chunkName.c_str(), "t");
    if (status == LUA_ERRMEM) {
        c.outOfMemory = true;
        return lua_error(L);
    }
    if (status != LUA_OK) {
        luaL_pushfail(L);
        lua_insert(L, -2);
        return 2;
    }
    if (hasEnv) {
        lua_pushvalue(L, 4);
        if (lua_setupvalue(L, -2, 1) == nullptr) {
            lua_pop(L, 1);
        }
    }
    return 1;
}

// setmetatable(t, mt) without finalizers (upvalue: Lua's setmetatable): Lua runs __gc metamethods
// with hooks off, outside the instruction budget, and at the collector's moments
int sandboxSetmetatable(lua_State* L) {
    if (lua_type(L, 2) == LUA_TTABLE) {
        lua_pushliteral(L, "__gc");
        if (lua_rawget(L, 2) != LUA_TNIL) {
            return luaL_error(L, "__gc metamethods are not available in the sandbox");
        }
        lua_pop(L, 1);
    }
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, 1);
    return 1;
}

// math.randomseed(x [, y]) with an explicit seed only (upvalue: Lua's randomseed)
int sandboxRandomseed(lua_State* L) {
    if (lua_isnone(L, 1)) {
        return luaL_error(L, "math.randomseed needs a seed (the sandbox does not seed from the clock)");
    }
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, LUA_MULTRET);
    return lua_gettop(L);
}

// print(...): luaL_tolstring of each argument, separated by tabs, to the program's log (LUA-07):
// each line of the text as one line of the log, made safe to show (displayText), at most
// kMaxPrintLineBytes per line and kMaxPrintBytes per call (LUA-12, LUA-14)
int printLines(lua_State* L) {
    Control& c = control(L);
    const int n = lua_gettop(L);
    if (c.printed > kMaxPrintLines) {
        return 0;
    }
    std::string text;
    for (int i = 1; i <= n && text.size() <= kMaxPrintBytes; ++i) {
        std::size_t size = 0;
        const char* part = luaL_tolstring(L, i, &size);
        if (i > 1) {
            text += '\t';
        }
        text.append(part, std::min(size, kMaxPrintBytes + 1));
        lua_pop(L, 1);
    }
    std::string file = c.file;
    int line = 0;
    lua_Debug ar;
    if (lua_getstack(L, 1, &ar) != 0 && lua_getinfo(L, "Sl", &ar) != 0 && ar.currentline > 0) {
        file = sourceName(ar);
        line = ar.currentline;
    }
    const auto emit = [&](const std::string& message) {
        if (c.print) {
            c.print(file, line, message);
        } else {
            core::logMessage(core::LogLevel::Warning,
                             file + (line > 0 ? ":" + std::to_string(line) : std::string()) + ": " + message);
        }
    };
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = text.find('\n', start);
        const std::string_view piece = std::string_view(text).substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (++c.printed > kMaxPrintLines || c.printedBytes >= kMaxPrintBytes) {
            c.printed = kMaxPrintLines + 1;
            emit("... (further output of print left out)");
            break;
        }
        std::string shown = displayText(piece, std::min(kMaxPrintLineBytes, kMaxPrintBytes - c.printedBytes));
        c.printedBytes += shown.size();
        emit(shown);
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return 0;
}

int sandboxPrint(lua_State* L) {
    return guarded(L, [L] { return printLines(L); });
}

// rawset(t, k, v): a read-only view refuses it as an assignment does; an mdb.dict records the key
// as an assignment does (LUA-08). Plain tables: Lua's rawset.
int sandboxRawset(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checkany(L, 2);
    luaL_checkany(L, 3);
    lua_settop(L, 3);
    switch (detail::proxyKind(L, 1)) {
        case detail::Proxy::ReadOnly:
            return luaL_error(L, "attempt to modify a read-only table");
        case detail::Proxy::Dict:
            detail::dictAssign(L, 1);
            lua_settop(L, 1);
            return 1;
        case detail::Proxy::None:
            break;
    }
    lua_rawset(L, 1);
    return 1;
}

// rawget, rawlen and next read the data of a view or mdb.dict (their proxies are empty tables)
int sandboxRawget(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checkany(L, 2);
    lua_settop(L, 2);
    detail::pushProxyData(L, 1);
    lua_replace(L, 1);
    lua_rawget(L, 1);
    return 1;
}

int sandboxRawlen(lua_State* L) {
    const int t = lua_type(L, 1);
    luaL_argexpected(L, t == LUA_TTABLE || t == LUA_TSTRING, 1, "table or string");
    if (t == LUA_TTABLE) {
        detail::pushProxyData(L, 1);
        lua_replace(L, 1);
    }
    lua_pushinteger(L, static_cast<lua_Integer>(lua_rawlen(L, 1)));
    return 1;
}

int sandboxNext(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 2);
    detail::pushProxyData(L, 1);
    lua_replace(L, 1);
    if (lua_next(L, 1) != 0) {
        return 2;
    }
    lua_pushnil(L);
    return 1;
}

void openSandbox(lua_State* L, Control& c, const std::string& chunkName) {
    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    lua_settop(L, 0);
    for (const char* name : {"dofile", "loadfile", "warn", "collectgarbage"}) {
        lua_pushnil(L);
        lua_setglobal(L, name);
    }
    lua_pushcfunction(L, sandboxPrint);
    lua_setglobal(L, "print");
    lua_pushcfunction(L, sandboxRawset);
    lua_setglobal(L, "rawset");
    lua_pushcfunction(L, sandboxRawget);
    lua_setglobal(L, "rawget");
    lua_pushcfunction(L, sandboxRawlen);
    lua_setglobal(L, "rawlen");
    lua_pushcfunction(L, sandboxNext);
    lua_setglobal(L, "next");
    lua_pushcfunction(L, sandboxLoad);
    lua_setglobal(L, "load");
    lua_pushcfunction(L, sandboxPcall);
    lua_setglobal(L, "pcall");
    lua_pushcfunction(L, sandboxXpcall);
    lua_setglobal(L, "xpcall");
    lua_getglobal(L, "setmetatable");
    lua_pushcclosure(L, sandboxSetmetatable, 1);
    lua_setglobal(L, "setmetatable");

    lua_getglobal(L, LUA_STRLIBNAME);
    lua_pushnil(L);
    lua_setfield(L, -2, "dump");  // binary chunks cannot be loaded anyway
    lua_pop(L, 1);
    detail::installPatterns(L);
    detail::installBudgetedLibraries(L);

    lua_getglobal(L, LUA_MATHLIBNAME);  // a fixed seed instead of the clock's and the state's address
    lua_getfield(L, -1, "randomseed");
    lua_pushvalue(L, -1);
    lua_pushinteger(L, 0);
    lua_call(L, 1, 0);
    lua_pushcclosure(L, sandboxRandomseed, 1);
    lua_setfield(L, -2, "randomseed");
    lua_pop(L, 1);

    detail::installConversion(L);
    lua_createtable(L, 0, 2);
    pushNull(L);
    lua_setfield(L, -2, "null");
    lua_pushcfunction(L, sortedPairs);
    lua_setfield(L, -2, "sorted_pairs");
    lua_setglobal(L, "mdb");

    // Lua's name for the file in messages (it shortens long names), for State::run's syntax errors
    if (luaL_loadbufferx(L, "return", 6, chunkName.c_str(), "t") == LUA_OK) {
        lua_Debug ar;
        lua_getinfo(L, ">S", &ar);
        c.chunkShortSrc = ar.short_src;
    }
    lua_settop(L, 0);
}

// The trampoline of State::protect: runs the body; a C++ exception is kept for the host (it must
// not unwind through Lua's own frames, which would turn it into an unknown error status)
struct ProtectedCall {
    const std::function<void(lua_State*)>* body = nullptr;
    std::exception_ptr exception;
};

int trampoline(lua_State* L) {
    auto* call = static_cast<ProtectedCall*>(lua_touserdata(L, 1));
    lua_settop(L, 0);
    try {
        (*call->body)(L);
    } catch (const std::exception&) {  // Lua's own errors are not std::exception and pass through
        call->exception = std::current_exception();
    }
    return 0;
}

int collectGarbage(lua_State* L) {
    lua_gc(L, LUA_GCCOLLECT);
    return 0;
}

std::string buildWhat(const std::string& file, int line, const std::string& message) {
    std::string text = file;
    if (line > 0) {
        text += ":" + std::to_string(line);
    }
    return text + ": " + message;
}

}  // namespace

// --- Error ---------------------------------------------------------------------------------------

Error::Error(Kind kind, std::string file, int line, std::string message)
    : std::runtime_error(buildWhat(file, line, message)),
      m_kind(kind),
      m_file(std::move(file)),
      m_line(line),
      m_message(std::move(message)) {}

std::string Error::issueText() const {
    switch (m_kind) {
        case Kind::OutOfTime:
            return std::string(kIssuePrefix) + std::string(kOutOfTime);
        case Kind::OutOfMemory:
            return std::string(kIssuePrefix) + std::string(kOutOfMemory);
        case Kind::Cancelled:
            return std::string(kIssuePrefix) + std::string(kCancelled);
        default:
            return std::string(kIssuePrefix) + what();
    }
}

// --- State ---------------------------------------------------------------------------------------

struct State::Impl {
    lua_State* L = nullptr;
    Control control;
    Options options;
    std::string chunkName;

    Impl() = default;
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    ~Impl() {
        if (L != nullptr) {
            control.closing = true;  // finalizers that loop are stopped by the count hook
            lua_close(L);
        }
    }
};

namespace detail {

const std::string& stateFile(lua_State* L) {
    return control(L).file;
}

void chargeInstructions(lua_State* L, std::uint64_t count) {
    Control& c = control(L);
    c.executed = count > std::numeric_limits<std::uint64_t>::max() - c.executed ? std::numeric_limits<std::uint64_t>::max()
                                                                                : c.executed + count;
    if (c.closing || c.executed > c.budget) {
        lua_Debug ar;
        const bool located = lua_getstack(L, 1, &ar) != 0;  // the Lua function that called the C function
        outOfTime(L, c, located ? &ar : nullptr);
    }
}

void chargeBytes(lua_State* L, std::size_t bytes) {
    chargeInstructions(L, static_cast<std::uint64_t>(bytes / kBytesPerInstruction));
}

void reserveBytes(lua_State* L, std::size_t bytes) {
    Control& c = control(L);
    if (bytes > c.limit - std::min(c.used + c.cpp, c.limit)) {
        c.outOfMemory = true;
        throw Error(Error::Kind::OutOfMemory, c.file, 0, std::string(kOutOfMemory));
    }
    c.cpp += bytes;
}

std::size_t memoryLeft(lua_State* L) noexcept {
    const Control& c = control(L);
    return c.limit - std::min(c.used + c.cpp, c.limit);
}

void releaseBytes(lua_State* L, std::size_t bytes) noexcept {
    Control& c = control(L);
    c.cpp -= std::min(bytes, c.cpp);
}

}  // namespace detail

void markOutOfMemory(lua_State* L) noexcept {
    control(L).outOfMemory = true;
}

std::string displayText(std::string_view text, std::size_t maxBytes) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(std::min(text.size(), maxBytes) + 8);
    const auto byteEscape = [&](unsigned char b) {
        out += "\\x";
        out += kHex[b >> 4];
        out += kHex[b & 15];
    };
    std::size_t i = 0;
    while (i < text.size()) {
        const std::size_t before = out.size();
        const auto b = static_cast<unsigned char>(text[i]);
        std::size_t length = 1;
        char32_t code = b;
        if (b >= 0x80) {
            // a well-formed UTF-8 sequence (no overlong forms, no surrogates), else one stray byte
            length = b >= 0xc2 && b <= 0xdf ? 2 : b >= 0xe0 && b <= 0xef ? 3 : b >= 0xf0 && b <= 0xf4 ? 4 : 0;
            code = length == 2 ? b & 0x1fu : length == 3 ? b & 0x0fu : b & 0x07u;
            for (std::size_t k = 1; k < length; ++k) {
                const auto next = i + k < text.size() ? static_cast<unsigned char>(text[i + k]) : 0u;
                if ((next & 0xc0u) != 0x80u) {
                    length = 0;
                    break;
                }
                code = (code << 6) | (next & 0x3fu);
            }
            if ((length == 3 && (code < 0x800 || (code >= 0xd800 && code <= 0xdfff))) ||
                (length == 4 && (code < 0x10000 || code > 0x10ffff))) {
                length = 0;
            }
        }
        if (length == 0) {
            byteEscape(b);
            length = 1;
        } else if (code == U'\n') {
            out += "\\n";
        } else if (code == U'\r') {
            out += "\\r";
        } else if ((code < 0x20 && code != U'\t') || code == 0x7f) {
            byteEscape(b);
        } else if ((code >= 0x80 && code <= 0x9f) || code == 0x2028 || code == 0x2029 ||
                   (code >= 0x202a && code <= 0x202e) || (code >= 0x2066 && code <= 0x2069) ||
                   code == 0x061c || code == 0x200e || code == 0x200f) {
            char buffer[16];
            std::snprintf(buffer, sizeof buffer, "\\u{%04x}", static_cast<unsigned>(code));
            out += buffer;
        } else {
            out.append(text.data() + i, length);
        }
        if (out.size() > maxBytes) {  // cut at a character, "..." included in maxBytes
            out.resize(before);
            while (!out.empty() && out.size() + 3 > maxBytes) {  // a whole character at a time
                while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xc0u) == 0x80u) {
                    out.pop_back();  // continuation bytes
                }
                if (!out.empty()) {
                    out.pop_back();  // an ASCII byte or the first byte of the character
                }
            }
            out += "...";
            break;
        }
        i += length;
    }
    return out;
}

State::State(std::string fileName, Options options) : m_impl(std::make_shared<Impl>()) {
    Impl& impl = *m_impl;
    Control& c = impl.control;
    impl.options = options;
    c.file = std::move(fileName);
    c.hashSeed = options.hashSeed;
    c.limit = options.limits.memoryBytes;
    c.print = options.print;
    impl.chunkName = "@" + c.file;
    impl.L = lua_newstate(allocate, static_cast<detail::SeedSource*>(&c));
    if (impl.L == nullptr) {
        throw Error(Error::Kind::OutOfMemory, c.file, 0, std::string(kOutOfMemory));
    }
    lua_atpanic(impl.L, panic);
    lua_sethook(impl.L, countHook, LUA_MASKCOUNT, kInstructionStep);
    protect([&](lua_State* L) { openSandbox(L, c, impl.chunkName); });
}

State::~State() = default;

const std::string& State::file() const noexcept {
    return m_impl->control.file;
}

const Options& State::options() const noexcept {
    return m_impl->options;
}

void State::setRunControl(const RunControl* control) noexcept {
    m_impl->control.run = control;
}

std::size_t State::memoryInUse() const noexcept {
    return m_impl->control.used;
}

void State::protect(const std::function<void(lua_State*)>& body) {
    Impl& impl = *m_impl;
    Control& c = impl.control;
    lua_State* L = impl.L;
    if (c.active) {
        throw std::logic_error("lua::State::protect: already inside a protected call of this state");
    }
    struct Active {
        Control& c;
        ~Active() { c.active = false; }
    } active{c};
    c.active = true;
    const int base = lua_gettop(L);
    if (lua_checkstack(L, 4) == 0) {
        throw Error(Error::Kind::OutOfMemory, c.file, 0, std::string(kOutOfMemory));
    }
    c.executed = 0;
    c.budget = impl.options.limits.instructions;
    c.timeExceeded = false;
    c.cancelled = false;
    c.outOfMemory = false;
    c.retryPending = false;
    c.internalError = false;
    c.timeFile.clear();
    c.timeLine = 0;
    c.handled = false;
    c.printed = 0;
    c.printedBytes = 0;
    // LUA-11: the deadline of the call (the earlier of its own and the run's), the run's pool
    const auto now = std::chrono::steady_clock::now();
    c.hasDeadline = false;
    if (impl.options.limits.seconds > 0) {
        c.deadline = now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                               std::chrono::duration<double>(std::min(impl.options.limits.seconds, 1.0e6)));
        c.hasDeadline = true;
    }
    std::atomic<std::uint64_t>* pool = nullptr;
    if (const RunControl* run = c.run) {
        if (run->deadline && (!c.hasDeadline || *run->deadline < c.deadline)) {
            c.deadline = *run->deadline;
            c.hasDeadline = true;
        }
        if (run->cancel != nullptr && run->cancel->load(std::memory_order_relaxed)) {
            throw Error(Error::Kind::Cancelled, c.file, 0, std::string(kCancelled));
        }
        pool = run->instructionsLeft;
        if (pool != nullptr) {
            c.budget = std::min(c.budget, pool->load(std::memory_order_relaxed));
        }
    }
    if ((c.hasDeadline && now >= c.deadline) || (pool != nullptr && c.budget == 0)) {
        throw Error(Error::Kind::OutOfTime, c.file, 0, std::string(kOutOfTime));
    }
    struct TakeFromPool {
        Control& c;
        std::atomic<std::uint64_t>* pool;
        ~TakeFromPool() {
            if (pool == nullptr) {
                return;
            }
            const std::uint64_t used = std::min(c.executed, c.budget);
            std::uint64_t left = pool->load(std::memory_order_relaxed);
            while (!pool->compare_exchange_weak(left, left - std::min(left, used), std::memory_order_relaxed)) {
            }
        }
    } take{c, pool};
    ProtectedCall call;
    call.body = &body;
    lua_pushcfunction(L, messageHandler);
    lua_pushcfunction(L, trampoline);
    lua_pushlightuserdata(L, &call);
    const int status = lua_pcall(L, 1, 0, base + 1);
    std::string object;
    if (status != LUA_OK && lua_type(L, -1) == LUA_TSTRING) {
        object = lua_tostring(L, -1);
    }
    lua_settop(L, base);
    if (c.internalError || (status != LUA_OK && status != LUA_ERRRUN && status != LUA_ERRMEM && status != LUA_ERRERR)) {
        // a C function let a C++ exception cross Lua's frames: never the case for the host's own
        // functions (safe / guarded, LUA-13); the error object is meaningless then
        throw Error(Error::Kind::Runtime, c.file, 0, "internal error: an exception crossed the Lua interpreter");
    }
    if (c.timeExceeded) {  // also when the error was swallowed (e.g. by a finalizer)
        const bool located = c.timeLine > 0;
        throw Error(Error::Kind::OutOfTime, located ? c.timeFile : c.file, c.timeLine, std::string(kOutOfTime));
    }
    if (c.cancelled) {
        throw Error(Error::Kind::Cancelled, c.file, 0, std::string(kCancelled));
    }
    if (status == LUA_ERRMEM || (status != LUA_OK && c.outOfMemoryNow()) || c.outOfMemory) {
        lua_pushcfunction(L, collectGarbage);  // give the memory back for the next call
        lua_pcall(L, 0, 0, 0);
        lua_settop(L, base);
        throw Error(Error::Kind::OutOfMemory, c.file, 0, std::string(kOutOfMemory));
    }
    if (status == LUA_ERRRUN && c.handled) {
        throw Error(Error::Kind::Runtime, c.errorFile, c.errorLine, c.errorMessage);
    }
    if (status == LUA_ERRERR) {
        throw Error(Error::Kind::Runtime, c.file, 0, "error in error handling: " + object);
    }
    if (call.exception) {
        std::rethrow_exception(call.exception);
    }
}

std::vector<Ref> State::run(std::string_view source) {
    std::vector<Ref> results;
    protect([&](lua_State* L) {
        Control& c = m_impl->control;
        const int status = luaL_loadbufferx(L, source.data(), source.size(), m_impl->chunkName.c_str(), "t");
        if (status == LUA_ERRMEM) {
            throw Error(Error::Kind::OutOfMemory, c.file, 0, std::string(kOutOfMemory));
        }
        if (status != LUA_OK) {
            const char* text = lua_tostring(L, -1);
            std::string message = text != nullptr ? text : "?";
            int line = 0;
            std::string rest;
            if (splitLocation(message, c.chunkShortSrc, line, rest)) {
                message = std::move(rest);
            }
            throw Error(Error::Kind::Syntax, c.file, line, std::move(message));
        }
        lua_call(L, 0, LUA_MULTRET);
        const int count = lua_gettop(L);
        results.reserve(static_cast<std::size_t>(count));
        for (int i = 1; i <= count; ++i) {
            results.push_back(makeRef(L, i));
        }
    });
    return results;
}

std::vector<core::Value> State::call(const Ref& function, std::span<const core::Value> args) {
    std::vector<core::Value> results;
    protect([&](lua_State* L) {
        if (args.size() > 200 || lua_checkstack(L, static_cast<int>(args.size()) + 4) == 0) {
            throw std::invalid_argument("lua::State::call: too many arguments");
        }
        push(L, function);
        for (const core::Value& arg : args) {
            valueToLua(L, arg, Access::ReadOnly);
        }
        lua_call(L, static_cast<int>(args.size()), LUA_MULTRET);
        const int count = lua_gettop(L);
        results.reserve(static_cast<std::size_t>(count));
        for (int i = 1; i <= count; ++i) {
            results.push_back(luaToValue(L, i, count == 1 ? "the result" : "result " + std::to_string(i)));
        }
    });
    return results;
}

Ref State::field(const Ref& table, std::string_view key) {
    Ref result;
    protect([&](lua_State* L) {
        push(L, table);
        if (lua_type(L, -1) != LUA_TTABLE) {
            throw Error(Error::Kind::Runtime, file(), 0,
                        "attempt to index a " + std::string(luaL_typename(L, -1)) + " value (field '" + std::string(key) + "')");
        }
        lua_pushlstring(L, key.data(), key.size());
        lua_gettable(L, -2);
        result = makeRef(L, -1);
    });
    return result;
}

Ref State::global(std::string_view name) {
    Ref result;
    protect([&](lua_State* L) {
        lua_pushglobaltable(L);
        lua_pushlstring(L, name.data(), name.size());
        lua_rawget(L, -2);
        result = makeRef(L, -1);
    });
    return result;
}

core::Value State::value(const Ref& ref) {
    core::Value result;
    protect([&](lua_State* L) {
        push(L, ref);
        result = luaToValue(L, -1);
    });
    return result;
}

std::string State::typeName(const Ref& ref) {
    std::string result;
    protect([&](lua_State* L) {
        push(L, ref);
        result = luaL_typename(L, -1);
    });
    return result;
}

Ref State::makeRef(lua_State* L, int index) {
    luaL_checkstack(L, 3, nullptr);  // luaL_ref uses two more
    lua_pushvalue(L, index);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    return Ref(std::static_pointer_cast<void>(m_impl), ref);
}

void State::push(lua_State* L, const Ref& ref) {
    const std::shared_ptr<void> owner = ref.m_owner.lock();
    if (owner != nullptr && owner.get() != static_cast<void*>(m_impl.get())) {
        throw std::invalid_argument("lua::State: a reference of another state");
    }
    luaL_checkstack(L, 1, nullptr);
    if (owner == nullptr || ref.m_ref < 0) {
        lua_pushnil(L);
    } else {
        lua_rawgeti(L, LUA_REGISTRYINDEX, ref.m_ref);
    }
}

// --- Ref -----------------------------------------------------------------------------------------

Ref::Ref(Ref&& other) noexcept : m_owner(std::move(other.m_owner)), m_ref(std::exchange(other.m_ref, LUA_NOREF)) {}

Ref& Ref::operator=(Ref&& other) noexcept {
    if (this != &other) {
        reset();
        m_owner = std::move(other.m_owner);
        m_ref = std::exchange(other.m_ref, LUA_NOREF);
    }
    return *this;
}

Ref::~Ref() {
    reset();
}

Ref::operator bool() const noexcept {
    return m_ref >= 0 && !m_owner.expired();
}

void Ref::reset() noexcept {
    if (m_ref >= 0) {
        if (const std::shared_ptr<void> owner = m_owner.lock()) {
            luaL_unref(static_cast<State::Impl*>(owner.get())->L, LUA_REGISTRYINDEX, m_ref);
        }
    }
    m_owner.reset();
    m_ref = LUA_NOREF;
}

// --- raise ---------------------------------------------------------------------------------------

void raise(lua_State* L, std::string_view message) {
    luaL_where(L, 1);
    lua_pushlstring(L, message.data(), message.size());
    lua_concat(L, 2);
    lua_error(L);
    std::abort();  // not reached: lua_error throws
}

}  // namespace mdbridge::workflow::lua
