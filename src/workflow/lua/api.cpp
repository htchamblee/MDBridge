// The Lua API of the step generators, version 1 (api.hpp).

#include "mdbridge/workflow/lua/api.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <new>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <lauxlib.h>
#include <lua.h>

#include "host_internal.hpp"
#include "mdbridge/chem/generator_api.hpp"
#include "mdbridge/chem/mutate.hpp"
#include "mdbridge/chem/prep.hpp"
#include "mdbridge/core/citations.hpp"
#include "mdbridge/core/errors.hpp"
#include "mdbridge/core/json.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/selections.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/core/text.hpp"
#include "mdbridge/io/pdb.hpp"
#include "mdbridge/version.hpp"
#include "mdbridge/workflow/lua/convert.hpp"
#include "mdbridge/workflow/lua/step.hpp"
#include "mdbridge/workflow/restraints.hpp"
#include "mdbridge/workflow/rna.hpp"
#include "mdbridge/workflow/tables.hpp"
#include "mdbridge/workflow/text.hpp"
#include "../path_util.hpp"

namespace mdbridge::workflow::lua {

namespace {

using core::Array;
using core::Table;
using core::Value;

// Registry keys (their addresses); not const, so that no linker folds them (convert.cpp)
char kApiKey = 0;
constexpr const char* kErrorMeta = "mdbridge.error";
constexpr const char* kCtxMeta = "mdbridge.ctx";
constexpr const char* kFileMeta = "mdbridge.file";
constexpr std::size_t kMaxReadBytes = std::size_t{64} << 20;
// The C++ memory a model read by mdb.chem.read_model takes per byte of its file, at most (an
// estimate for the reservation against the memory cap, LUA-12)
constexpr std::size_t kModelBytesPerByte = 4;

// What the API keeps per state (a full userdata in the registry, finalized by lua_close).
struct ApiData {
    ApiServices services;
    const StepContext* context = nullptr;  // the current call's, while a CallContext lives
    std::uint64_t generation = 0;          // of the current (or last) call
    CallOptions options;                   // the current call's
    int pubchemCalls = 0;                  // lookups of the current call (LUA-18)
};

struct CtxBox {
    std::uint64_t generation = 0;
};

ApiData& apiData(lua_State* L) {
    lua_rawgetp(L, LUA_REGISTRYINDEX, &kApiKey);
    auto* data = static_cast<ApiData*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    if (data == nullptr) {
        luaL_error(L, "the mdb API is not installed in this state");
    }
    return *data;
}

int apiDataGc(lua_State* L) {
    static_cast<ApiData*>(lua_touserdata(L, 1))->~ApiData();
    return 0;
}

// --- errors -------------------------------------------------------------------------------------------

// Raises an mdb error {type, message}. Never returns.
[[noreturn]] void raiseError(lua_State* L, std::string_view type, std::string_view message) {
    lua_createtable(L, 0, 2);
    lua_pushlstring(L, type.data(), type.size());
    lua_setfield(L, -2, "type");
    lua_pushlstring(L, message.data(), message.size());
    lua_setfield(L, -2, "message");
    luaL_setmetatable(L, kErrorMeta);
    lua_error(L);
    std::abort();  // not reached
}

int errorToString(lua_State* L) {
    lua_getfield(L, 1, "message");
    return 1;
}

// The body of an mdb function: C++ exceptions become mdb errors with Python's class name (raised
// after the exception is destroyed); Lua's own errors pass through.
template <class Body>
int api(lua_State* L, Body&& body) {
    std::string type;
    std::string message;
    try {
        return std::forward<Body>(body)();
    } catch (const core::ValueError& e) {
        type = e.pythonName();
        message = e.what();
    } catch (const rna::RnaError& e) {
        type = "ValueError";
        message = e.what();
    } catch (const text::FormatError& e) {
        type = "ValueError";
        message = e.what();
    } catch (const std::filesystem::filesystem_error& e) {
        type = "OSError";
        message = core::pythonOsErrorText(e);
    } catch (const std::out_of_range& e) {
        type = "KeyError";
        message = e.what();
    } catch (const std::bad_alloc&) {
        throw;  // the host reports running out of memory (safe / guarded)
    } catch (const Error&) {
        throw;  // the host's own errors (out of memory, conversions) keep their kind
    } catch (const std::exception& e) {
        type = "Error";
        message = e.what();
    }
    raiseError(L, type, message);
}

// An mdb function runs inside guarded (no C++ exception crosses Lua's frames, LUA-13), with the
// copies and UTF-32 decodings its string arguments may need counted against the memory cap and
// their bytes against the budget (LUA-10, LUA-12).
// Every mdb function and metamethod is registered so (pushFunction): a C closure whose upvalue
// holds the C++ function, which runs in the closure's own frame (none of them has upvalues), so its
// errors name it as before.
int dispatch(lua_State* L) {
    const lua_CFunction body = *static_cast<const lua_CFunction*>(lua_touserdata(L, lua_upvalueindex(1)));
    return guarded(L, [L, body] {
        std::size_t bytes = 0;
        for (int i = 1, n = lua_gettop(L); i <= n; ++i) {
            if (lua_type(L, i) == LUA_TSTRING) {
                bytes += lua_rawlen(L, i);
            }
        }
        detail::Reservation held(L);
        if (bytes > 0) {
            held.grow(bytes * 6);
        }
        return body(L);
    });
}

void pushFunction(lua_State* L, lua_CFunction function) {
    *static_cast<lua_CFunction*>(lua_newuserdatauv(L, sizeof(lua_CFunction), 0)) = function;
    lua_pushcclosure(L, dispatch, 1);
}

// --- arguments ------------------------------------------------------------------------------------------

std::string argString(lua_State* L, int index) {
    if (lua_type(L, index) != LUA_TSTRING) {
        luaL_typeerror(L, index, "string");
    }
    std::size_t size = 0;
    const char* text = lua_tolstring(L, index, &size);
    return std::string(text, size);
}

bool isAbsent(lua_State* L, int index) {
    return lua_isnoneornil(L, index) || isNull(L, index);
}

std::string optString(lua_State* L, int index, std::string_view fallback = {}) {
    return isAbsent(L, index) ? std::string(fallback) : argString(L, index);
}

std::optional<std::string> maybeString(lua_State* L, int index) {
    if (isAbsent(L, index)) {
        return std::nullopt;
    }
    return argString(L, index);
}

bool optBool(lua_State* L, int index, bool fallback) {
    return isAbsent(L, index) ? fallback : lua_toboolean(L, index) != 0;
}

double argNumber(lua_State* L, int index) {
    return static_cast<double>(luaL_checknumber(L, index));
}

std::vector<std::string> stringList(lua_State* L, int index, const char* what) {
    std::vector<std::string> out;
    if (isAbsent(L, index)) {
        return out;
    }
    if (lua_type(L, index) == LUA_TSTRING) {
        out.push_back(argString(L, index));
        return out;
    }
    const Value value = luaToValue(L, index, what);
    const Array* list = value.get<Array>();
    if (list == nullptr) {
        luaL_error(L, "%s: expected a list of strings", what);
    }
    for (const Value& item : *list) {
        if (!item.isString()) {
            luaL_error(L, "%s: expected a list of strings", what);
        }
        out.push_back(*item.get<std::string>());
    }
    return out;
}

std::vector<std::int64_t> integerList(lua_State* L, int index, const char* what) {
    std::vector<std::int64_t> out;
    const Value value = luaToValue(L, index, what);
    const Array* list = value.get<Array>();
    if (list == nullptr) {
        luaL_error(L, "%s: expected a list of integers", what);
    }
    for (const Value& item : *list) {
        const std::int64_t* n = item.get<std::int64_t>();
        if (n == nullptr) {
            luaL_error(L, "%s: expected a list of integers", what);
        }
        out.push_back(*n);
    }
    return out;
}

// --- results ------------------------------------------------------------------------------------------

void pushString(lua_State* L, std::string_view text) {
    lua_pushlstring(L, text.data(), text.size());
}

void pushValue(lua_State* L, const Value& value) {
    valueToLua(L, value, Access::Mutable);
}

Value strings(const std::vector<std::string>& items) {
    Array out;
    out.reserve(items.size());
    for (const std::string& item : items) {
        out.emplace_back(item);
    }
    return Value(std::move(out));
}

// Pushes a tuple of the values.
void pushTuple(lua_State* L, const std::vector<Value>& items) {
    lua_createtable(L, static_cast<int>(items.size()), 0);
    lua_Integer index = 0;
    for (const Value& item : items) {
        pushValue(L, item);
        lua_rawseti(L, -2, ++index);
    }
    markTuple(L, -1);
}

void pushStringTuple(lua_State* L, std::span<const std::string_view> items) {
    lua_createtable(L, static_cast<int>(items.size()), 0);
    lua_Integer index = 0;
    for (const std::string_view item : items) {
        pushString(L, item);
        lua_rawseti(L, -2, ++index);
    }
    markTuple(L, -1);
}

// --- Python repr of Lua values (tuples, ordered dicts) ---------------------------------------------------

// LUA-12: repr walks the value once (the shape of each table without converting it again), and the
// text it builds is counted against the memory cap as it grows.
struct ReprState {
    explicit ReprState(lua_State* L) : held(L) {}
    detail::Reservation held;
    std::string out;
    void add(std::string_view text) {
        out += text;
        held.atLeast(out.size());
    }
};

void pyRepr(lua_State* L, int index, int depth, ReprState& r);

void tableRepr(lua_State* L, int index, int depth, ReprState& r) {
    if (depth >= kMaxDepth) {
        luaL_error(L, "repr: the value is nested more than %d levels deep", kMaxDepth);
    }
    luaL_checkstack(L, 6, nullptr);
    index = lua_absindex(L, index);
    const bool tuple = isTuple(L, index);
    detail::pushProxyData(L, index);
    const int data = lua_gettop(L);
    if (tuple) {
        const auto n = static_cast<lua_Integer>(lua_rawlen(L, data));
        r.add("(");
        for (lua_Integer i = 1; i <= n; ++i) {
            lua_rawgeti(L, data, i);
            if (i > 1) {
                r.add(", ");
            }
            pyRepr(L, -1, depth + 1, r);
            lua_pop(L, 1);
        }
        r.add(n == 1 ? ",)" : ")");
    } else {
        // the kind and the order of the keys as a Value has them
        const detail::TableShape shape = detail::tableShape(L, data, "repr");
        if (shape.isTable) {
            r.add("{");
            bool first = true;
            for (const std::string& key : shape.keys) {
                if (!first) {
                    r.add(", ");
                }
                first = false;
                pushString(L, key);
                lua_rawget(L, data);
                r.add(core::pythonStringRepr(key));
                r.add(": ");
                pyRepr(L, -1, depth + 1, r);
                lua_pop(L, 1);
            }
            r.add("}");
        } else {
            r.add("[");
            for (std::size_t i = 1; i <= shape.length; ++i) {
                lua_rawgeti(L, data, static_cast<lua_Integer>(i));
                if (i > 1) {
                    r.add(", ");
                }
                pyRepr(L, -1, depth + 1, r);
                lua_pop(L, 1);
            }
            r.add("]");
        }
    }
    lua_pop(L, 1);  // data
}

void pyRepr(lua_State* L, int index, int depth, ReprState& r) {
    index = lua_absindex(L, index);
    if (lua_type(L, index) == LUA_TTABLE) {
        tableRepr(L, index, depth, r);
        return;
    }
    r.add(core::pythonRepr(luaToValue(L, index, "repr")));
}

std::string pyRepr(lua_State* L, int index, int depth) {
    ReprState r(L);
    pyRepr(L, index, depth, r);
    return std::move(r.out);
}

// The value at `index` as a Value (for scalars; repr and str take tables from Lua itself).
Value scalar(lua_State* L, int index) {
    return luaToValue(L, index, "the value");
}

// --- mdb basics -------------------------------------------------------------------------------------------

int mdbDict(lua_State* L) {
    pushDict(L);
    const int dict = lua_gettop(L);
    if (isAbsent(L, 1)) {
        return 1;
    }
    luaL_checktype(L, 1, LUA_TTABLE);
    // a sequence of {key, value} pairs, or a table (keys in its Value order: a view's or sorted)
    const Value shape = luaToValue(L, 1, "mdb.dict's argument");
    detail::pushProxyData(L, 1);
    const int data = lua_gettop(L);
    if (const Table* table = shape.get<Table>()) {
        for (const auto& [key, element] : *table) {
            (void)element;
            pushString(L, key);
            pushString(L, key);
            lua_rawget(L, data);
            detail::dictAssign(L, dict);
        }
    } else {
        const std::size_t n = shape.size();
        for (std::size_t i = 1; i <= n; ++i) {
            lua_rawgeti(L, data, static_cast<lua_Integer>(i));
            if (lua_type(L, -1) != LUA_TTABLE) {
                return luaL_error(L, "mdb.dict: item %d is not a {key, value} pair", static_cast<int>(i));
            }
            detail::pushProxyData(L, -1);
            lua_rawgeti(L, -1, 1);
            lua_rawgeti(L, -2, 2);
            detail::dictAssign(L, dict);
            lua_pop(L, 2);
        }
    }
    lua_settop(L, dict);
    return 1;
}

int mdbList(lua_State* L) {
    if (isAbsent(L, 1)) {
        lua_createtable(L, 0, 0);
    } else {
        luaL_checktype(L, 1, LUA_TTABLE);
        lua_settop(L, 1);
    }
    markKind(L, -1, Value::Type::Array);
    return 1;
}

int mdbTuple(lua_State* L) {
    const int n = lua_gettop(L);
    lua_createtable(L, n, 0);
    for (int i = 1; i <= n; ++i) {
        if (lua_isnil(L, i)) {
            pushNull(L);
        } else {
            lua_pushvalue(L, i);
        }
        lua_rawseti(L, -2, i);
    }
    markTuple(L, -1);
    return 1;
}

int mdbIssue(lua_State* L) {
    const std::string level = argString(L, 1);
    const std::string message = argString(L, 2);
    const std::vector<std::string> keys = stringList(L, 3, "mdb.issue's keys");
    if (level != kError && level != kWarning && level != kInfo) {
        raiseError(L, "ValueError", "unknown issue level " + core::pythonStringRepr(level));
    }
    pushValue(L, Value(Table{{"level", Value(level)}, {"message", Value(message)}, {"keys", strings(keys)}}));
    return 1;
}

int mdbFile(lua_State* L) {
    const std::string name = argString(L, 1);
    const std::string content = argString(L, 2);
    const std::string role = optString(L, 3, kRoleInput);
    const std::string description = optString(L, 4);
    if (role != kRoleRun && role != kRoleRunSeparate && role != kRoleInput && role != kRoleHelper) {
        raiseError(L, "ValueError", "unknown file role " + core::pythonStringRepr(role) +
                                        " (run, run-separate, input or helper)");
    }
    pushValue(L, Value(Table{{"name", Value(name)},
                             {"content", Value(content)},
                             {"role", Value(role)},
                             {"description", Value(description)}}));
    return 1;
}

int mdbPort(lua_State* L) {
    const std::vector<std::string> paths = stringList(L, 1, "mdb.port's paths");
    const std::string kind = argString(L, 2);
    Value data{Table{}};
    if (!isAbsent(L, 3)) {
        luaL_checktype(L, 3, LUA_TTABLE);
        data = luaToValue(L, 3, "mdb.port's data");
        if (data.isArray() && data.size() == 0) {
            data = Value(Table{});  // an empty table: no facts
        }
        if (!data.isTable()) {
            return luaL_error(L, "mdb.port's data: expected a table with string keys");
        }
    }
    pushValue(L, Value(Table{{"paths", strings(paths)}, {"kind", Value(kind)}, {"data", data}}));
    return 1;
}

bool isMdbError(lua_State* L, int index) {
    if (lua_type(L, index) != LUA_TTABLE || lua_getmetatable(L, index) == 0) {
        return false;
    }
    luaL_getmetatable(L, kErrorMeta);
    const bool same = lua_rawequal(L, -1, -2) != 0;
    lua_pop(L, 2);
    return same;
}

std::string errorText(lua_State* L, int index) {
    index = lua_absindex(L, index);
    if (lua_type(L, index) == LUA_TSTRING) {
        return argString(L, index);
    }
    std::size_t size = 0;
    if (isMdbError(L, index)) {
        lua_getfield(L, index, "message");
        const char* text = lua_tolstring(L, -1, &size);
        std::string out = text != nullptr ? std::string(text, size) : std::string();
        lua_pop(L, 1);
        return out;
    }
    const char* text = luaL_tolstring(L, index, &size);
    std::string out(text, size);
    lua_pop(L, 1);
    return out;
}

int mdbErrorMessage(lua_State* L) {
    luaL_checkany(L, 1);
    const std::string text = errorText(L, 1);
    pushString(L, text);
    return 1;
}

// --- mdb.text ----------------------------------------------------------------------------------------------

int textFormat(lua_State* L) {
    const std::string spec = argString(L, 1);
    luaL_checkany(L, 2);
    if (lua_type(L, 2) == LUA_TTABLE && (spec.empty() || spec == "!r" || spec == "!s")) {
        const std::string text = pyRepr(L, 2, 0);
        pushString(L, text);
        return 1;
    }
    const Value value = scalar(L, 2);
    return api(L, [&] {
        pushString(L, text::formatField(value, spec));
        return 1;
    });
}

int textRepr(lua_State* L) {
    luaL_checkany(L, 1);
    const std::string text = pyRepr(L, 1, 0);
    pushString(L, text);
    return 1;
}

int textStr(lua_State* L) {
    luaL_checkany(L, 1);
    if (lua_type(L, 1) == LUA_TSTRING) {
        lua_settop(L, 1);
        return 1;
    }
    const std::string text = lua_type(L, 1) == LUA_TTABLE ? pyRepr(L, 1, 0) : text::str(scalar(L, 1));
    pushString(L, text);
    return 1;
}

// ascii(x): repr with every character beyond ASCII escaped
int textAscii(lua_State* L) {
    luaL_checkany(L, 1);
    const std::u32string codes = core::decodeUtf8(pyRepr(L, 1, 0));
    std::string out;
    for (const char32_t c : codes) {
        if (c < 0x80) {
            out += static_cast<char>(c);
            continue;
        }
        char buffer[16];
        if (c <= 0xff) {
            std::snprintf(buffer, sizeof buffer, "\\x%02x", static_cast<unsigned>(c));
        } else if (c <= 0xffff) {
            std::snprintf(buffer, sizeof buffer, "\\u%04x", static_cast<unsigned>(c));
        } else {
            std::snprintf(buffer, sizeof buffer, "\\U%08x", static_cast<unsigned>(c));
        }
        out += buffer;
    }
    pushString(L, out);
    return 1;
}

int textFortranFloat(lua_State* L) {
    const double x = argNumber(L, 1);
    return api(L, [&] {
        pushString(L, text::fortranFloat(x));
        return 1;
    });
}

int textShellQuote(lua_State* L) {
    pushString(L, text::shellQuote(argString(L, 1)));
    return 1;
}

int textExtraLines(lua_State* L) {
    pushValue(L, strings(text::extraLines(optString(L, 1))));
    return 1;
}

int textExtraFlags(lua_State* L) {
    pushValue(L, strings(text::extraFlags(optString(L, 1))));
    return 1;
}

// s.conda_env / s.env_setup of the settings at `index` ("" when absent)
std::string settingText(lua_State* L, int index, const char* key) {
    luaL_checktype(L, index, LUA_TTABLE);
    lua_getfield(L, index, key);
    std::string out;
    if (lua_type(L, -1) == LUA_TSTRING) {
        out = argString(L, -1);
    }
    lua_pop(L, 1);
    return out;
}

// s.conda_separate of the settings at `index` (false when absent or not a boolean)
bool condaSeparate(lua_State* L, int index) {
    lua_getfield(L, index, "conda_separate");
    const bool out = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return out;
}

// env_lines(s, separate): `separate` (MDATK 0.0.13, an addition to API 1) for a separately run script
int textEnvLines(lua_State* L) {
    pushValue(L, strings(text::envLines(settingText(L, 1, "conda_env"), settingText(L, 1, "env_setup"),
                                        optBool(L, 2, false), condaSeparate(L, 1))));
    return 1;
}

// the project, step and today of a ctx object or table at `index`
text::HeaderNames headerNames(lua_State* L, int index) {
    text::HeaderNames names;
    lua_getfield(L, index, "project");
    names.project = lua_type(L, -1) == LUA_TSTRING ? argString(L, -1) : std::string();
    lua_getfield(L, index, "step");
    names.step = lua_isinteger(L, -1) ? static_cast<std::int64_t>(lua_tointeger(L, -1)) : 0;
    lua_getfield(L, index, "today");
    names.today = lua_type(L, -1) == LUA_TSTRING ? argString(L, -1) : std::string();
    lua_pop(L, 3);
    return names;
}

// script_header(title, ctx, s, script, notes, separate): `separate` (MDATK 0.0.13, an addition to API 1)
// for a separately run script, whose conda lines then run only with MDATK_LOCAL (s.conda_separate: always)
int textScriptHeader(lua_State* L) {
    const std::string title = argString(L, 1);
    luaL_checkany(L, 2);
    const text::HeaderNames names = headerNames(L, 2);
    const std::string conda = settingText(L, 3, "conda_env");
    const std::string setup = settingText(L, 3, "env_setup");
    const bool both = condaSeparate(L, 3);
    const std::string script = argString(L, 4);
    const std::vector<std::string> notes = stringList(L, 5, "script_header's notes");
    const bool separate = optBool(L, 6, false);
    pushValue(L, strings(text::scriptHeader(title, names, conda, setup, script, notes, separate, both)));
    return 1;
}

int textRequireFile(lua_State* L) {
    pushString(L, text::requireFile(argString(L, 1), argString(L, 2)));
    return 1;
}

// mdbridge_lines(ctx or program): the lines that set MDBRIDGE in a script that runs MDBridge (D3, D6)
int textMdbridgeLines(lua_State* L) {
    std::string program;
    if (lua_type(L, 1) == LUA_TSTRING) {
        program = argString(L, 1);
    } else {
        luaL_checkany(L, 1);
        lua_getfield(L, 1, "mdbridge");
        program = argString(L, -1);
        lua_pop(L, 1);
    }
    pushValue(L, strings(text::mdbridgeLines(program)));
    return 1;
}

int textStrip(lua_State* L) {
    pushString(L, core::pythonStrip(argString(L, 1)));
    return 1;
}

int textLstrip(lua_State* L) {
    pushString(L, text::lstrip(argString(L, 1)));
    return 1;
}

int textRstrip(lua_State* L) {
    pushString(L, core::pythonRstrip(argString(L, 1)));
    return 1;
}

int textSplitlines(lua_State* L) {
    pushValue(L, strings(core::pythonSplitlines(argString(L, 1))));
    return 1;
}

int textSplit(lua_State* L) {
    pushValue(L, strings(text::split(argString(L, 1))));
    return 1;
}

int textLower(lua_State* L) {
    pushString(L, core::pythonLower(argString(L, 1)));
    return 1;
}

int utf8Len(lua_State* L) {
    lua_pushinteger(L, static_cast<lua_Integer>(text::length(argString(L, 1))));
    return 1;
}

// utf8.slice(s, start, stop): s[start:stop] of Python (0-based, negative from the end, nil omitted)
int utf8Slice(lua_State* L) {
    const std::string s = argString(L, 1);
    const bool hasStart = !isAbsent(L, 2);
    const bool hasStop = !isAbsent(L, 3);
    const lua_Integer start = hasStart ? luaL_checkinteger(L, 2) : 0;
    const lua_Integer stop = hasStop ? luaL_checkinteger(L, 3) : 0;
    pushString(L, text::slice(s, start, hasStart, stop, hasStop));
    return 1;
}

// --- mdb.helper -------------------------------------------------------------------------------------------

// helper(name, constants, call, doc, imports)
int mdbHelper(lua_State* L) {
    const std::string name = argString(L, 1);
    std::vector<std::string> constantLines;
    if (!isAbsent(L, 2)) {
        luaL_checktype(L, 2, LUA_TTABLE);
        const Value shape = luaToValue(L, 2, "helper's constants");
        detail::pushProxyData(L, 2);
        const int data = lua_gettop(L);
        if (const Table* table = shape.get<Table>()) {
            for (const auto& [key, element] : *table) {
                (void)element;
                pushString(L, key);
                lua_rawget(L, data);
                constantLines.push_back(key + " = " + pyRepr(L, -1, 0));
                lua_pop(L, 1);
            }
        } else if (shape.size() != 0) {
            return luaL_error(L, "helper's constants: expected a table with string keys (mdb.dict)");
        }
        lua_pop(L, 1);
    }
    const std::string call = argString(L, 3);
    const std::string doc = argString(L, 4);
    const std::vector<std::string> imports = stringList(L, 5, "helper's imports");
    return api(L, [&] {
        pushString(L, text::embed(text::helperBody(name), constantLines, call, doc, imports));
        return 1;
    });
}

// --- mdb.rna ------------------------------------------------------------------------------------------------

rna::Model modelArg(lua_State* L, int index) {
    luaL_checktype(L, index, LUA_TTABLE);
    const Value value = luaToValue(L, index, "the RNA model");
    std::string message;
    try {
        return rna::Model::fromValue(value);
    } catch (const rna::RnaError& e) {
        message = e.what();
    }
    raiseError(L, "ValueError", message);
}

Value chainsValue(const std::vector<rna::Chain>& chains) {
    Array out;
    for (const rna::Chain& chain : chains) {
        out.emplace_back(Table{{"id", Value(chain.id)}, {"sequence", Value(chain.sequence)}, {"start", Value(chain.start)}});
    }
    return Value(std::move(out));
}

void pushPairTuples(lua_State* L, const std::vector<rna::Pair>& pairs) {
    lua_createtable(L, static_cast<int>(pairs.size()), 0);
    lua_Integer index = 0;
    for (const auto& [i, j] : pairs) {
        pushTuple(L, {Value(i), Value(j)});
        lua_rawseti(L, -2, ++index);
    }
}

void pushTypedPairs(lua_State* L, const std::vector<rna::TypedPair>& pairs) {
    lua_createtable(L, static_cast<int>(pairs.size()), 0);
    lua_Integer index = 0;
    for (const rna::TypedPair& pair : pairs) {
        pushTuple(L, {Value(pair.i), Value(pair.j), Value(pair.type)});
        lua_rawseti(L, -2, ++index);
    }
}

Value integers(const std::vector<std::int64_t>& values) {
    return Value(Array(values.begin(), values.end()));
}

std::vector<rna::Pair> pairsArg(lua_State* L, int index) {
    const Value value = luaToValue(L, index, "the pairs");
    std::vector<rna::Pair> pairs;
    const Array* list = value.get<Array>();
    if (list == nullptr) {
        luaL_error(L, "the pairs: expected a list of {i, j}");
    }
    for (const Value& item : *list) {
        const Array* pair = item.get<Array>();
        if (pair == nullptr || pair->size() < 2 || (*pair)[0].get<std::int64_t>() == nullptr ||
            (*pair)[1].get<std::int64_t>() == nullptr) {
            luaL_error(L, "the pairs: expected a list of {i, j}");
        }
        pairs.emplace_back(*(*pair)[0].get<std::int64_t>(), *(*pair)[1].get<std::int64_t>());
    }
    return pairs;
}

int rnaParseSequence(lua_State* L) {
    const std::string text = optString(L, 1);
    const std::string first = optString(L, 2, "A");
    return api(L, [&] {
        pushValue(L, chainsValue(rna::parseSequence(text, first)));
        return 1;
    });
}

int rnaStripSpacers(lua_State* L) {
    const rna::Stripped out = rna::stripSpacers(optString(L, 1));
    pushString(L, out.text);
    pushValue(L, integers(out.spacers));
    return 2;
}

int rnaParseDotbracket(lua_State* L) {
    const std::string text = optString(L, 1);
    return api(L, [&] {
        const rna::DotBracket out = rna::parseDotbracket(text);
        pushString(L, out.dotbracket);
        pushPairTuples(L, out.pairs);
        pushValue(L, integers(out.spacers));
        return 3;
    });
}

int rnaBuildModel(lua_State* L) {
    const std::string sequence = optString(L, 1);
    const std::string dotbracket = optString(L, 2);
    return api(L, [&] {
        pushValue(L, rna::buildModel(sequence, dotbracket).toValue());
        return 1;
    });
}

int rnaStems(lua_State* L) {
    std::vector<rna::Pair> pairs;
    if (lua_type(L, 1) == LUA_TTABLE) {
        lua_getfield(L, 1, "chains");
        const bool isModel = !lua_isnil(L, -1);
        lua_pop(L, 1);
        pairs = isModel ? modelArg(L, 1).pairs : pairsArg(L, 1);
    } else {
        luaL_checktype(L, 1, LUA_TTABLE);
    }
    const std::vector<std::vector<rna::Pair>> stems = rna::stems(pairs);
    lua_createtable(L, static_cast<int>(stems.size()), 0);
    lua_Integer index = 0;
    for (const auto& stem : stems) {
        pushPairTuples(L, stem);
        lua_rawseti(L, -2, ++index);
    }
    return 1;
}

int rnaClassifyPairs(lua_State* L) {
    const rna::Model model = modelArg(L, 1);
    const bool wobble = optBool(L, 2, false);
    return api(L, [&] {
        const auto [keep, skip] = rna::classifyPairs(model, wobble);
        pushTypedPairs(L, keep);
        pushTypedPairs(L, skip);
        return 2;
    });
}

int rnaFastaText(lua_State* L) {
    const rna::Model model = modelArg(L, 1);
    pushString(L, rna::fastaText(model, argString(L, 2)));
    return 1;
}

int rnaSecstructText(lua_State* L) {
    const rna::Model model = modelArg(L, 1);
    pushString(L, rna::secstructText(model));
    return 1;
}

int rnaSequence(lua_State* L) {
    pushString(L, modelArg(L, 1).sequence());
    return 1;
}

int rnaLength(lua_State* L) {
    lua_pushinteger(L, static_cast<lua_Integer>(modelArg(L, 1).length()));
    return 1;
}

int rnaBase(lua_State* L) {
    const rna::Model model = modelArg(L, 1);
    const lua_Integer number = luaL_checkinteger(L, 2);
    return api(L, [&] {
        const char base = model.base(number);
        lua_pushlstring(L, &base, 1);
        return 1;
    });
}

int rnaPairType(lua_State* L) {
    const rna::Model model = modelArg(L, 1);
    const lua_Integer i = luaL_checkinteger(L, 2);
    const lua_Integer j = luaL_checkinteger(L, 3);
    return api(L, [&] {
        pushString(L, model.pairType(i, j));
        return 1;
    });
}

int rnaChainOf(lua_State* L) {
    const rna::Model model = modelArg(L, 1);
    const lua_Integer number = luaL_checkinteger(L, 2);
    return api(L, [&] {
        const rna::Chain& chain = model.chainOf(number);
        pushValue(L, chainsValue({chain}).get<Array>()->front());
        return 1;
    });
}

int rnaSplit(lua_State* L) {
    const rna::Model model = modelArg(L, 1);
    const std::string text = argString(L, 2);
    const std::string separator = optString(L, 3, " ");
    // LUA-12: the result's size first ((chains - 1) separators and at most the text)
    detail::Reservation held(L, text.size() + (model.chains.empty() ? 0 : model.chains.size() - 1) * separator.size());
    pushString(L, model.split(text, separator));
    return 1;
}

int rnaRanges(lua_State* L) {
    const rna::Model model = modelArg(L, 1);
    const std::vector<std::int64_t> numbers = integerList(L, 2, "the residue numbers");
    pushString(L, model.ranges(numbers));
    return 1;
}

// --- files ---------------------------------------------------------------------------------------------------

// A file handle: a userdata whose user value is the absolute path.
void pushFileHandle(lua_State* L, const std::string& path) {
    lua_newuserdatauv(L, 0, 1);
    pushString(L, path);
    lua_setiuservalue(L, -2, 1);
    luaL_setmetatable(L, kFileMeta);
}

std::string fileArg(lua_State* L, int index) {
    luaL_checkudata(L, index, kFileMeta);
    lua_getiuservalue(L, index, 1);
    std::string path = argString(L, -1);
    lua_pop(L, 1);
    return path;
}

int fileIndex(lua_State* L) {
    const std::string path = fileArg(L, 1);
    if (lua_type(L, 2) == LUA_TSTRING && argString(L, 2) == "path") {
        pushString(L, path);
        return 1;
    }
    lua_pushnil(L);
    return 1;
}

int fileToString(lua_State* L) {
    pushString(L, "file " + fileArg(L, 1));
    return 1;
}

// Where `bytes` may be cut for decoding piece by piece (LUA-12): before a byte that starts a
// character, or one that follows three continuation bytes (whatever came before has ended there).
// The pieces then decode as the whole does (core::decodeUtf8, Python's errors="replace").
std::size_t decodeBoundary(std::string_view bytes, std::size_t at) {
    const auto continuation = [&](std::size_t k) { return (static_cast<unsigned char>(bytes[k]) & 0xc0u) == 0x80u; };
    for (; at < bytes.size(); ++at) {
        if (!continuation(at) || (at >= 3 && continuation(at - 1) && continuation(at - 2) && continuation(at - 3))) {
            return at;
        }
    }
    return bytes.size();
}

// The file at `path` (a handle's) when it is a regular file of at most kMaxReadBytes, its bytes
// counted against the memory cap.
std::string readBytes(lua_State* L, const std::string& path, detail::Reservation& held) {
    std::error_code error;
    const std::filesystem::path file = core::pathFromUtf8(path);
    const std::uintmax_t size = std::filesystem::file_size(file, error);
    if (error) {
        throw std::filesystem::filesystem_error("read", file, error);
    }
    if (size > kMaxReadBytes) {
        throw std::runtime_error(path + ": the file is larger than " + std::to_string(kMaxReadBytes >> 20) +
                                 " MiB, more than a generator reads");
    }
    held.grow(static_cast<std::size_t>(size));
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        throw std::filesystem::filesystem_error("open", file, std::make_error_code(std::errc::permission_denied));
    }
    std::string bytes(static_cast<std::size_t>(size), '\0');
    in.read(bytes.data(), static_cast<std::streamsize>(size));
    bytes.resize(static_cast<std::size_t>(in.gcount()));
    (void)L;
    return bytes;
}

// open(path, encoding="utf-8", errors="replace").read(): invalid UTF-8 as U+FFFD, universal newlines;
// decoded in pieces, so that the C++ memory stays near the size of the file (LUA-12)
int mdbReadText(lua_State* L) {
    const std::string path = fileArg(L, 1);
    return api(L, [&] {
        detail::Reservation held(L);
        const std::string bytes = readBytes(L, path, held);
        constexpr std::size_t kPiece = 1 << 20;
        std::string text;
        text.reserve(bytes.size());
        bool lastWasCr = false;
        for (std::size_t start = 0; start < bytes.size();) {
            const std::size_t end = decodeBoundary(bytes, std::min(bytes.size(), start + kPiece));
            for (const char32_t c : core::decodeUtf8(std::string_view(bytes).substr(start, end - start))) {
                if (c == U'\n' && lastWasCr) {
                    lastWasCr = false;
                    continue;
                }
                lastWasCr = c == U'\r';
                core::appendUtf8(text, c == U'\r' ? U'\n' : c);
            }
            held.atLeast(bytes.size() + text.capacity());
            start = end;
        }
        pushString(L, text);
        return 1;
    });
}

// --- mdb.chem ------------------------------------------------------------------------------------------------

Value residueValue(const chem::generator::ModelResidue& residue) {
    Value nucleotide;
    if (residue.nucleotide) {
        const io::ResidueName& n = *residue.nucleotide;
        nucleotide = Value(Table{{"base", Value(std::string(1, n.base))},
                                 {"sugar", Value(n.sugar)},
                                 {"chirality", Value(std::string(1, n.chirality))},
                                 {"terminal", Value(n.terminal)},
                                 {"component", Value(n.component)}});
    }
    return Value(Table{{"chain", Value(residue.chain)},
                       {"number", Value(residue.number)},
                       {"icode", Value(residue.icode)},
                       {"name", Value(residue.name)},
                       {"label", Value(residue.label)},
                       {"nucleotide", nucleotide},
                       {"chirality", residue.chirality ? Value(*residue.chirality) : Value()},
                       {"atoms", strings(residue.atoms)}});
}

int chemParseRanges(lua_State* L) {
    const std::optional<std::string> text = maybeString(L, 1);
    return api(L, [&] {
        Array out;
        for (const chem::ResidueRange& range : chem::generator::parseRanges(text)) {
            out.emplace_back(Table{{"chain", Value(range.chain)},
                                   {"start", range.start ? Value(*range.start) : Value()},
                                   {"end", range.end ? Value(*range.end) : Value()}});
        }
        pushValue(L, Value(std::move(out)));
        return 1;
    });
}

// read_model(handle, {assign = true, l_ranges = nil, scheme = nil})
int chemReadModel(lua_State* L) {
    const std::string path = fileArg(L, 1);
    bool assign = true;
    std::optional<std::string> lRanges;
    std::optional<std::string> scheme;
    bool terminals = true;
    if (!isAbsent(L, 2)) {
        luaL_checktype(L, 2, LUA_TTABLE);
        lua_getfield(L, 2, "assign");
        assign = optBool(L, -1, true);
        lua_getfield(L, 2, "l_ranges");
        lRanges = maybeString(L, -1);
        lua_getfield(L, 2, "scheme");
        scheme = maybeString(L, -1);
        lua_getfield(L, 2, "terminal_names");  // pdbtools.clean's terminal_names
        terminals = optBool(L, -1, true);
        lua_pop(L, 4);
    }
    return api(L, [&] {
        // LUA-12: a model of at most kMaxReadBytes, its C++ structures counted against the memory cap
        std::error_code error;
        const std::uintmax_t size = std::filesystem::file_size(core::pathFromUtf8(path), error);
        if (!error && size > kMaxReadBytes) {
            throw std::runtime_error(path + ": the file is larger than " + std::to_string(kMaxReadBytes >> 20) +
                                     " MiB, more than a generator reads");
        }
        detail::Reservation held(L, error ? 0 : static_cast<std::size_t>(size) * kModelBytesPerByte);
        const chem::generator::Model model = chem::generator::readModel(core::pathFromUtf8(path), assign, lRanges, scheme, terminals);
        Array residues;
        for (const chem::generator::ModelResidue& residue : model.residues) {
            residues.push_back(residueValue(residue));
        }
        pushValue(L, Value(Table{{"residues", Value(std::move(residues))},
                                 {"header", strings(model.header)},
                                 {"read_notes", strings(model.readNotes)},
                                 {"chirality_notes", strings(model.chiralityNotes)},
                                 {"name_notes", strings(model.nameNotes)}}));
        return 1;
    });
}

// codes_in_model(model, variants_only = true): the dictionary codes that name its residues
int chemCodesInModel(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    const Value model = luaToValue(L, 1, "the model");
    const bool variantsOnly = optBool(L, 2, true);
    chem::generator::Model names;
    if (const Value* residues = model.find("residues"); residues != nullptr && residues->isArray()) {
        for (const Value& residue : *residues->get<Array>()) {
            chem::generator::ModelResidue r;
            if (const Value* name = residue.find("name")) {
                r.name = name->stringOr();
            }
            names.residues.push_back(std::move(r));
        }
    }
    pushValue(L, strings(chem::generator::codesInModel(names, variantsOnly)));
    return 1;
}

Value remarkValue(const chem::generator::RemarkResidue& residue) {
    return Value(Table{{"chain", Value(residue.chain)},
                       {"number", Value(residue.number)},
                       {"icode", Value(residue.icode)},
                       {"name", Value(residue.name)}});
}

int chemReadAnnotation(lua_State* L) {
    const std::vector<std::string> header = stringList(L, 1, "the header");
    const chem::generator::Annotation annotation = chem::generator::readAnnotation(header);
    const auto pairs = [](const std::vector<chem::generator::RemarkPair>& list) {
        Array out;
        for (const chem::generator::RemarkPair& pair : list) {
            out.emplace_back(Table{{"a", remarkValue(pair.a)}, {"b", remarkValue(pair.b)}, {"code", Value(pair.code)}});
        }
        return Value(std::move(out));
    };
    pushValue(L, Value(Table{{"annotated", Value(annotation.annotated)},
                             {"pairs", pairs(annotation.pairs)},
                             {"stacks", pairs(annotation.stacks)}}));
    return 1;
}

int chemLwKind(lua_State* L) {
    lua_pushinteger(L, chem::generator::lwKind(argString(L, 1)));
    return 1;
}

std::optional<std::string_view> view(const std::optional<std::string>& text) {
    return text ? std::optional<std::string_view>(*text) : std::nullopt;
}

int chemCheckHelix(lua_State* L) {
    const std::string sequence = argString(L, 1);
    const std::optional<std::string> partner = isAbsent(L, 2) ? std::optional<std::string>("auto") : maybeString(L, 2);
    const std::optional<std::string> pairing = isAbsent(L, 3) ? std::optional<std::string>("wc") : maybeString(L, 3);
    const std::optional<std::string> triplex = maybeString(L, 4);
    const std::optional<std::string> third = isAbsent(L, 5) ? std::optional<std::string>("auto") : maybeString(L, 5);
    return api(L, [&] {
        Array out;
        for (const chem::HelixMessage& message :
             chem::generator::checkHelix(sequence, view(partner), view(pairing), view(triplex), view(third))) {
            out.emplace_back(Table{{"level", Value(message.level)}, {"text", Value(message.text)}});
        }
        pushValue(L, Value(std::move(out)));
        return 1;
    });
}

// mdb.chem.protonated_cytidines(sequence, partner, pairing, triplex, third, chirality): CH-24
int chemProtonatedCytidines(lua_State* L) {
    const std::string sequence = argString(L, 1);
    const std::optional<std::string> partner = isAbsent(L, 2) ? std::optional<std::string>("auto") : maybeString(L, 2);
    const std::optional<std::string> pairing = isAbsent(L, 3) ? std::optional<std::string>("wc") : maybeString(L, 3);
    const std::optional<std::string> triplex = maybeString(L, 4);
    const std::optional<std::string> third = isAbsent(L, 5) ? std::optional<std::string>("auto") : maybeString(L, 5);
    const std::string chirality = optString(L, 6, "D");
    return api(L, [&] {
        lua_pushinteger(L, chem::generator::protonatedCytidines(sequence, view(partner), view(pairing), view(triplex),
                                                                view(third), chirality));
        return 1;
    });
}

int chemComplement(lua_State* L) {
    const std::string sequence = argString(L, 1);
    return api(L, [&] {
        pushString(L, chem::generator::complement(sequence));
        return 1;
    });
}

int chemHelixKind(lua_State* L) {
    const std::optional<std::string> pairing = isAbsent(L, 1) ? std::optional<std::string>("wc") : maybeString(L, 1);
    const std::optional<std::string> triplex = maybeString(L, 2);
    return api(L, [&] {
        pushString(L, chem::generator::helixKind(view(pairing), view(triplex)));
        return 1;
    });
}

int chemPairTypes(lua_State* L) {
    const std::string sequence = argString(L, 1);
    const std::string partner = argString(L, 2);
    return api(L, [&] {
        pushValue(L, strings(chem::generator::pairTypes(sequence, partner)));
        return 1;
    });
}

int chemParseSequence(lua_State* L) {
    const std::string text = optString(L, 1);
    const std::string what = optString(L, 2, "sequence");
    return api(L, [&] {
        const chem::ParsedSequence out = chem::generator::parseSequence(text, what);
        pushString(L, out.sequence);
        pushValue(L, strings(out.notes));
        return 2;
    });
}

int chemResolvePartner(lua_State* L) {
    const std::string sequence = argString(L, 1);
    const std::optional<std::string> partner = isAbsent(L, 2) ? std::optional<std::string>("auto") : maybeString(L, 2);
    const std::optional<std::string> pairing = isAbsent(L, 3) ? std::optional<std::string>("wc") : maybeString(L, 3);
    return api(L, [&] {
        const chem::ResolvedPartner out = chem::generator::resolvePartner(sequence, view(partner), view(pairing));
        pushValue(L, Value(Table{{"sequence", Value(out.sequence)},
                                 {"partner", out.partner ? Value(*out.partner) : Value()},
                                 {"notes", strings(out.notes)}}));
        return 1;
    });
}

int chemResolveThird(lua_State* L) {
    const std::string sequence = argString(L, 1);
    const std::optional<std::string> third = isAbsent(L, 2) ? std::optional<std::string>("auto") : maybeString(L, 2);
    const std::string motif = optString(L, 3, "hoogsteen");
    return api(L, [&] {
        const chem::ResolvedThird out = chem::generator::resolveThird(sequence, view(third), motif);
        pushValue(L, Value(Table{{"sequence", Value(out.sequence)}, {"notes", strings(out.notes)}}));
        return 1;
    });
}

int chemComponents(lua_State* L) {
    pushDict(L);
    const int dict = lua_gettop(L);
    for (const chem::Component& c : chem::generator::components()) {
        pushString(L, c.code);
        pushValue(L, Value(Table{{"code", Value(c.code)},
                                 {"parent", Value(c.parent)},
                                 {"base", Value(c.base)},
                                 {"terminal", Value(c.terminal)},
                                 {"name", Value(c.name)},
                                 {"smiles", Value(c.smiles)},
                                 {"is_variant", Value(chem::generator::isVariant(c))},
                                 {"leaving", strings(c.leaving)}}));
        detail::dictAssign(L, dict);
    }
    return 1;
}

int chemCheckSmiles(lua_State* L) {
    const std::string code = argString(L, 1);
    const std::string smiles = argString(L, 2);
    return api(L, [&] {
        pushValue(L, strings(chem::generator::checkSmiles(code, smiles)));
        return 1;
    });
}

// parse_mutations(spec): builder.parse_mutations, the mutations as {chain, resseq, icode, base, where}
int chemParseMutations(lua_State* L) {
    const std::string spec = optString(L, 1);
    return api(L, [&] {
        Array out;
        for (const chem::Mutation& m : chem::parseMutations(spec)) {
            out.emplace_back(Table{{"chain", Value(m.chain)},
                                   {"resseq", Value(m.resseq)},
                                   {"icode", Value(m.icode)},
                                   {"base", Value(std::string(1, m.base))},
                                   {"where", Value(m.where())}});
        }
        pushValue(L, Value(std::move(out)));
        return 1;
    });
}

// parse_residue_name(name): pdbtools.parse_residue_name, {base, sugar, chirality, terminal, component}
// of a nucleotide name (A, LG5, 0C3, DT ...), nil for other names
int chemParseResidueName(lua_State* L) {
    const std::optional<io::ResidueName> name = io::parseResidueName(argString(L, 1));
    if (!name) {
        lua_pushnil(L);
        return 1;
    }
    pushValue(L, Value(Table{{"base", Value(std::string(1, name->base))},
                             {"sugar", Value(name->sugar)},
                             {"chirality", Value(std::string(1, name->chirality))},
                             {"terminal", Value(name->terminal)},
                             {"component", Value(name->component)}}));
    return 1;
}

// is_water(name): whether `pdb prep` removes a residue of this name as water (chem::isPrepWater: MDATK's
// prep_pdb.WATERS and WG-25 d's names) after Python's name.strip().upper()
int chemIsWater(lua_State* L) {
    const std::string name = io::pythonUpper(core::pythonStrip(argString(L, 1)));
    lua_pushboolean(L, chem::isPrepWater(name) ? 1 : 0);
    return 1;
}

// parse_smiles(smiles): raises for a SMILES MDATK cannot read; the number of heavy atoms
int chemParseSmiles(lua_State* L) {
    const std::string smiles = argString(L, 1);
    return api(L, [&] {
        const chem::MolGraph graph = chem::generator::parseSmiles(smiles);
        lua_pushinteger(L, static_cast<lua_Integer>(graph.elements.size()));
        return 1;
    });
}

// --- mdb.selections, mdb.citations, mdb.pubchem -----------------------------------------------------------------

int selectionsParseResidueRanges(lua_State* L) {
    const std::string text = argString(L, 1);
    return api(L, [&] {
        Array out;
        for (const core::ResidueRange& range : core::parseResidueRanges(text)) {
            out.emplace_back(Table{{"chain", range.chain ? Value(*range.chain) : Value()},
                                   {"first", Value(range.first)},
                                   {"last", Value(range.last)}});
        }
        pushValue(L, Value(std::move(out)));
        return 1;
    });
}

// hand_picked_path(path): os.path.abspath(os.path.expanduser(path)), as the plan resolves the files
// chosen for an input (an existing-file step's path; "" stays "")
int mdbHandPickedPath(lua_State* L) {
    const std::string path = argString(L, 1);
    pushString(L, path.empty() ? std::string() : workflow::detail::handPickedPath(path));
    return 1;
}

// mdb.file_kinds: FILE_KINDS of schema.py (core::fileKinds), an ordered dict id -> {label, extensions}
void pushFileKinds(lua_State* L) {
    pushDict(L);
    const int dict = lua_gettop(L);
    for (const core::FileKindInfo& kind : core::fileKinds()) {
        pushString(L, kind.id);
        pushValue(L, Value(Table{{"label", Value(kind.label)}, {"extensions", strings(kind.extensions)}}));
        detail::dictAssign(L, dict);
    }
}

// --- mdb.restraints (restraints.hpp) ---------------------------------------------------------------------

// restraint_options() of the settings table at `index` (MDATK reads them with s[...] / s.get)
restraints::Settings restraintSettings(lua_State* L, int index) {
    luaL_checktype(L, index, LUA_TTABLE);
    restraints::Settings out;
    const auto number = [&](const char* key, double& target) {
        lua_getfield(L, index, key);
        if (lua_type(L, -1) == LUA_TNUMBER) {
            target = static_cast<double>(lua_tonumber(L, -1));
        } else if (!lua_isnil(L, -1)) {
            luaL_error(L, "restraint settings: '%s' is not a number", key);
        }
        lua_pop(L, 1);
    };
    lua_getfield(L, index, "wobble");
    out.wobble = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    number("r1", out.r1);
    number("r2", out.r2);
    number("r3", out.r3);
    number("r4", out.r4);
    number("rk2", out.rk2);
    number("rk3", out.rk3);
    lua_getfield(L, index, "res_offset");
    if (lua_isinteger(L, -1)) {
        out.offset = static_cast<std::int64_t>(lua_tointeger(L, -1));
    } else if (lua_type(L, -1) == LUA_TNUMBER) {  // int(s["res_offset"])
        out.offset = static_cast<std::int64_t>(lua_tonumber(L, -1));
    } else if (!lua_isnil(L, -1)) {
        luaL_error(L, "restraint settings: 'res_offset' is not a number");
    }
    lua_pop(L, 1);
    return out;
}

std::vector<rna::TypedPair> typedPairsArg(lua_State* L, int index) {
    const Value value = luaToValue(L, index, "the pairs");
    std::vector<rna::TypedPair> out;
    const Array* list = value.get<Array>();
    if (list == nullptr && value.size() != 0) {
        luaL_error(L, "the pairs: expected a list of {i, j, type}");
    }
    if (list == nullptr) {
        return out;
    }
    for (const Value& item : *list) {
        const Array* pair = item.get<Array>();
        if (pair == nullptr || pair->size() < 3 || (*pair)[0].get<std::int64_t>() == nullptr ||
            (*pair)[1].get<std::int64_t>() == nullptr || !(*pair)[2].isString()) {
            luaL_error(L, "the pairs: expected a list of {i, j, type}");
        }
        out.push_back(rna::TypedPair{*(*pair)[0].get<std::int64_t>(), *(*pair)[1].get<std::int64_t>(),
                                     *(*pair)[2].get<std::string>()});
    }
    return out;
}

// pairs(model, s): restraint_pairs -> the restrainable pairs (tuples i, j, type), the issues
int restraintsPairs(lua_State* L) {
    const rna::Model model = modelArg(L, 1);
    const restraints::Settings settings = restraintSettings(L, 2);
    const auto [keep, issues] = restraints::restraintPairs(model, settings);
    pushTypedPairs(L, keep);
    Array records;
    for (const Issue& issue : issues) {
        records.emplace_back(Table{{"level", Value(issue.level)}, {"message", Value(issue.message)},
                                   {"keys", strings(issue.keys)}});
    }
    pushValue(L, Value(std::move(records)));
    return 2;
}

// window(s): restraint_window
int restraintsWindow(lua_State* L) {
    pushString(L, restraints::restraintWindow(restraintSettings(L, 1)));
    return 1;
}

// disang(topology, pairs, window, offset): helix_dist.restraint_text of read_parm7_names(topology), a
// ctx.existing handle (ValueError / OSError with MDATK's messages)
int restraintsDisang(lua_State* L) {
    const std::string path = fileArg(L, 1);
    const std::vector<rna::TypedPair> pairs = typedPairsArg(L, 2);
    const std::string window = argString(L, 3);
    const lua_Integer offset = isAbsent(L, 4) ? 0 : luaL_checkinteger(L, 4);
    return api(L, [&] {
        const restraints::Parm7Names names = restraints::readParm7Names(path);
        pushString(L, restraints::restraintText(names, pairs, window, static_cast<std::int64_t>(offset)));
        return 1;
    });
}

// pairs_file(pairs, s, source): restraints::pairsFileText, the pairs file of `workflow restraints --pairs`
// (milestone 8 D7) for these pairs and the window / offset of the settings `s` (ValueError for a number
// the file cannot hold)
int restraintsPairsFile(lua_State* L) {
    const std::vector<rna::TypedPair> pairs = typedPairsArg(L, 1);
    const restraints::Settings settings = restraintSettings(L, 2);
    const std::string source = optString(L, 3);
    return api(L, [&] {
        pushString(L, restraints::pairsFileText(pairs, settings, source));
        return 1;
    });
}

// --- mdb.require: the bundled Lua modules (src/workflow/lua/steps/<name>.lua declaring module = name) -----

char kModulesKey = 0;

bool moduleName(std::string_view name) {
    return !name.empty() && std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    });
}

int mdbRequire(lua_State* L) {
    const std::string name = argString(L, 1);
    if (!moduleName(name)) {
        return luaL_error(L, "mdb.require: '%s' is not a module name (lower-case letters, digits and _)", name.c_str());
    }
    if (lua_rawgetp(L, LUA_REGISTRYINDEX, &kModulesKey) != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_rawsetp(L, LUA_REGISTRYINDEX, &kModulesKey);
    }
    const int cache = lua_gettop(L);
    const int type = lua_getfield(L, cache, name.c_str());
    if (type == LUA_TTABLE) {
        return 1;
    }
    if (type != LUA_TNIL) {
        return luaL_error(L, "mdb.require: module '%s' is required while it loads (a loop of mdb.require)", name.c_str());
    }
    lua_pop(L, 1);
    const std::string file = "steps/" + name + ".lua";
    const auto files = bundledFiles();
    const auto found = std::find_if(files.begin(), files.end(), [&](const BundledFile& f) { return f.name == file; });
    if (found == files.end()) {
        return luaL_error(L, "mdb.require: no bundled module '%s' (%s)", name.c_str(), file.c_str());
    }
    lua_pushboolean(L, 0);  // loading
    lua_setfield(L, cache, name.c_str());
    const std::string chunk = "@" + file;
    if (luaL_loadbufferx(L, found->text.data(), found->text.size(), chunk.c_str(), "t") != LUA_OK) {
        return lua_error(L);
    }
    lua_call(L, 0, 1);
    if (lua_type(L, -1) != LUA_TTABLE) {
        return luaL_error(L, "mdb.require: %s does not return a table", file.c_str());
    }
    lua_getfield(L, -1, "module");
    const bool declared = lua_type(L, -1) == LUA_TSTRING && argString(L, -1) == name;
    lua_pop(L, 1);
    if (!declared) {
        return luaL_error(L, "mdb.require: %s does not declare module = \"%s\"", file.c_str(), name.c_str());
    }
    lua_pushvalue(L, -1);
    lua_setfield(L, cache, name.c_str());
    return 1;
}

int citationsHas(lua_State* L) {
    lua_pushboolean(L, core::citations::findResource(argString(L, 1)) != nullptr ? 1 : 0);
    return 1;
}

// mdb.citations.helix_resources(pairing, triplex): core::citations::helixResources (triplex nil: none)
int citationsHelixResources(lua_State* L) {
    pushValue(L, strings(core::citations::helixResources(argString(L, 1), optString(L, 2))));
    return 1;
}

// _PUBCHEM of dictstep.py: answers by (id, timeout), kept for the program's run; at most
// kPubchemCacheEntries (the oldest goes first, LUA-12)
constexpr std::size_t kPubchemCacheEntries = 256;
constexpr std::size_t kPubchemNameBytes = 64;

struct PubchemCache {
    std::mutex mutex;
    std::map<std::pair<std::string, double>, std::string> answers;
    std::vector<std::pair<std::string, double>> order;  // oldest first
};

PubchemCache& pubchemCache() {
    static PubchemCache cache;
    return cache;
}

// LUA-18: a CID (digits) or a compound name of letters, digits, spaces and - , . ' ( ) [ ] +
bool isPubchemId(std::string_view id) {
    if (id.empty() || id.size() > kPubchemNameBytes) {
        return false;
    }
    return std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' ||
               c == ',' || c == '.' || c == '\'' || c == '(' || c == ')' || c == '[' || c == ']' || c == '+';
    });
}

int mdbPubchem(lua_State* L) {
    const std::string id = core::pythonStrip(argString(L, 1));
    double timeout = isAbsent(L, 2) ? 15.0 : argNumber(L, 2);
    ApiData& data = apiData(L);
    if (data.context == nullptr) {
        return luaL_error(L, "mdb.pubchem: only within a step's call (it needs ctx.preview)");
    }
    if (data.context->preview) {
        return luaL_error(L, "mdb.pubchem: no network access while the files are previewed (ctx.preview); fetch "
                             "only when they are written");
    }
    if (!data.options.pubchem) {
        return luaL_error(L, "mdb.pubchem: the step's settings do not ask for PubChem lookups (the step table's "
                             "pubchem_setting names the setting that switches them on)");
    }
    if (!isPubchemId(id)) {
        return luaL_error(L, "mdb.pubchem: %s is not a PubChem CID or compound name (digits, or up to %d letters, "
                             "digits, spaces and - , . ' ( ) [ ] +)",
                          core::pythonStringRepr(displayText(id, 80)).c_str(), static_cast<int>(kPubchemNameBytes));
    }
    if (std::isnan(timeout)) {
        return luaL_error(L, "mdb.pubchem: the timeout is not a number");
    }
    timeout = std::clamp(timeout, kPubchemMinSeconds, kPubchemMaxSeconds);
    PubchemCache& cache = pubchemCache();
    {
        const std::lock_guard<std::mutex> guard(cache.mutex);
        const auto found = cache.answers.find({id, timeout});
        if (found != cache.answers.end()) {
            pushString(L, found->second);
            return 1;
        }
    }
    if (data.pubchemCalls >= kPubchemPerCall) {
        return luaL_error(L, "mdb.pubchem: at most %d lookups in one call", kPubchemPerCall);
    }
    if (data.options.pubchemLeft != nullptr && data.options.pubchemLeft->fetch_sub(1) <= 0) {
        data.options.pubchemLeft->fetch_add(1);
        return luaL_error(L, "mdb.pubchem: the plan has made as many PubChem lookups as it may");
    }
    ++data.pubchemCalls;
    return api(L, [&] {
        if (!data.services.pubchem) {
            throw io::DictionaryError("PubChem lookups need the mdbridge program (this one was built without network access)");
        }
        const std::string smiles = data.services.pubchem(id, timeout);
        {
            const std::lock_guard<std::mutex> guard(cache.mutex);
            if (cache.answers.emplace(std::make_pair(id, timeout), smiles).second) {
                cache.order.emplace_back(id, timeout);
                if (cache.order.size() > kPubchemCacheEntries) {
                    cache.answers.erase(cache.order.front());
                    cache.order.erase(cache.order.begin());
                }
            }
        }
        pushString(L, smiles);
        return 1;
    });
}

// --- tables: mdb.mg, mdb.amber -----------------------------------------------------------------------------------

Value tuple2(double a, double b) {
    return Value(Array{Value(a), Value(b)});
}

void pushMgSet(lua_State* L, const tables::MgSet& set) {
    pushDict(L);
    const int dict = lua_gettop(L);
    const auto field = [&](const char* key, const Value& value, bool tuple = false) {
        pushString(L, key);
        pushValue(L, value);
        if (tuple) {
            markTuple(L, -1);
        }
        detail::dictAssign(L, dict);
    };
    field("model", Value(std::string(set.model)));
    field("water", Value(std::string(set.water)));
    field("ion", tuple2(set.ion_sigma_nm, set.ion_epsilon_kj), true);
    field("chloride", Value(std::string(set.chloride)));
    field("chloride_lj", tuple2(set.chloride_sigma_nm, set.chloride_epsilon_kj), true);
    field("mg_cl", tuple2(set.mg_cl_sigma_nm, set.mg_cl_epsilon_kj), true);
    pushString(L, "rna");
    pushDict(L);
    const int rnaDict = lua_gettop(L);
    for (const tables::MgPair& pair : tables::mgRnaPairs(set)) {
        pushString(L, pair.rna_type);
        pushValue(L, tuple2(pair.sigma_nm, pair.epsilon_kj));
        markTuple(L, -1);
        detail::dictAssign(L, rnaDict);
    }
    detail::dictAssign(L, dict);
    field("source", Value(std::string(set.source)));
    field("rmin_half", Value(tables::mgRminHalf(set)));
    field("eps_kcal", Value(tables::mgEpsKcal(set)));
}

int mgModelName(lua_State* L) {
    const std::optional<std::string_view> name = tables::mgModelName(argString(L, 1));
    name ? pushString(L, *name) : lua_pushnil(L);
    return 1;
}

int mgCitation(lua_State* L) {
    const std::optional<std::string_view> text = tables::mgCitation(argString(L, 1));
    text ? pushString(L, *text) : lua_pushnil(L);
    return 1;
}

int mgResource(lua_State* L) {
    const std::optional<std::string_view> id = tables::mgResource(argString(L, 1), argString(L, 2));
    id ? pushString(L, *id) : lua_pushnil(L);
    return 1;
}

int mgSet(lua_State* L) {
    const tables::MgSet* set = tables::findMgSet(argString(L, 1), argString(L, 2));
    if (set == nullptr) {
        lua_pushnil(L);
    } else {
        pushMgSet(L, *set);
    }
    return 1;
}

int mgSets(lua_State* L) {
    lua_createtable(L, 0, 0);
    lua_Integer index = 0;
    for (const tables::MgSet& set : tables::mgSets()) {
        pushTuple(L, {Value(std::string(set.model)), Value(std::string(set.water))});
        lua_rawseti(L, -2, ++index);
    }
    return 1;
}

int mgFrcmodText(lua_State* L) {
    const std::string model = argString(L, 1);
    const std::string water = argString(L, 2);
    const std::string label = argString(L, 3);
    const bool chloride = optBool(L, 4, false);
    return api(L, [&] {
        pushString(L, tables::mgFrcmodText(model, water, label, chloride));
        return 1;
    });
}

int mgParmedLines(lua_State* L) {
    const std::string model = argString(L, 1);
    const std::string water = argString(L, 2);
    const std::string label = argString(L, 3);
    const std::string frcmod = argString(L, 4);
    const bool chloride = optBool(L, 5, false);
    return api(L, [&] {
        pushValue(L, strings(tables::mgParmedLines(model, water, label, frcmod, chloride)));
        return 1;
    });
}

int mgAmberPair(lua_State* L) {
    const auto [rmin, epsilon] = tables::amberPair(argNumber(L, 1), argNumber(L, 2));
    lua_pushnumber(L, rmin);
    lua_pushnumber(L, epsilon);
    return 2;
}

Value lines(std::span<const std::string_view> items) {
    Array out;
    for (const std::string_view item : items) {
        out.emplace_back(std::string(item));
    }
    return Value(std::move(out));
}

// mdb.amber: amber.py's tables, read-only (dicts in MDATK's order)
void pushAmberTables(lua_State* L) {
    Table forceFields;
    for (const tables::ForceField& ff : tables::forceFields()) {
        forceFields.emplace_back(std::string(ff.id), Value(Table{{"label", Value(std::string(ff.label))},
                                                                 {"leaprc", Value(std::string(ff.leaprc))},
                                                                 {"short_name", Value(std::string(ff.short_name))}}));
    }
    Table waters;
    Array fourSite;
    for (const tables::Water& water : tables::waters()) {
        waters.emplace_back(std::string(water.id), Value(Table{{"label", Value(std::string(water.label))},
                                                               {"leaprc", Value(std::string(water.leaprc))},
                                                               {"box", Value(std::string(water.box))},
                                                               {"parmed_1264", Value(std::string(water.parmed_1264))},
                                                               {"frcmod_1264", Value(std::string(water.frcmod_1264))}}));
        if (water.four_site) {
            fourSite.emplace_back(std::string(water.id));
        }
    }
    Array pairs;
    for (const tables::LjPair& pair : tables::nbfixPairs()) {
        pairs.emplace_back(Table{{"modification", Value(std::string(pair.modification))},
                                 {"type_i", Value(std::string(pair.type_i))},
                                 {"type_j", Value(std::string(pair.type_j))},
                                 {"rmin", Value(std::string(pair.rmin))},
                                 {"epsilon", Value(std::string(pair.epsilon))}});
    }
    valueToLua(L,
               Value(Table{{"force_fields", Value(std::move(forceFields))},
                           {"waters", Value(std::move(waters))},
                           {"four_site_waters", Value(std::move(fourSite))},
                           {"default_strip", Value(std::string(tables::defaultStrip()))},
                           {"solvent_mask", Value(std::string(tables::solventMask()))},
                           {"nbfix_pairs", Value(std::move(pairs))},
                           {"nbfix19_lines", lines(tables::nbfix19Lines())},
                           {"bph0_lines", lines(tables::bph0Lines())},
                           {"lrna_note", lines(tables::lrnaNote())}}),
               Access::ReadOnly);
}

// rna.HBOND_ATOMS (an ordered dict of lists of tuples), CANONICAL, WOBBLE (tuples)
void pushRnaTables(lua_State* L, int rnaTable) {
    pushDict(L);
    const int dict = lua_gettop(L);
    for (const rna::HbondType& type : rna::hbondAtoms()) {
        pushString(L, type.type);
        lua_createtable(L, static_cast<int>(type.atoms.size()), 0);
        lua_Integer index = 0;
        for (const auto& [a, b] : type.atoms) {
            pushTuple(L, {Value(std::string(a)), Value(std::string(b))});
            lua_rawseti(L, -2, ++index);
        }
        detail::dictAssign(L, dict);
    }
    lua_setfield(L, rnaTable, "HBOND_ATOMS");
    pushStringTuple(L, rna::canonical());
    lua_setfield(L, rnaTable, "CANONICAL");
    pushStringTuple(L, rna::wobble());
    lua_setfield(L, rnaTable, "WOBBLE");
    for (const auto& [name, text] : {std::pair<const char*, std::string_view>{"BASES", rna::kBases},
                                     {"SPACERS", rna::kSpacers},
                                     {"OPENERS", rna::kOpeners},
                                     {"CLOSERS", rna::kClosers}}) {
        pushString(L, text);
        lua_setfield(L, rnaTable, name);
    }
}

// --- ctx ---------------------------------------------------------------------------------------------------

// The step context a ctx method acts on: the current call's; with a ctx object as first argument
// (ctx:has(...)) it is checked and skipped. `first` is set to the index of the first real argument.
const StepContext& contextOf(lua_State* L, int& first) {
    ApiData& data = apiData(L);
    first = 1;
    if (const auto* box = static_cast<CtxBox*>(luaL_testudata(L, 1, kCtxMeta))) {
        first = 2;
        if (data.context == nullptr || box->generation != data.generation) {
            luaL_error(L, "ctx is used after its call has returned");
        }
    }
    if (data.context == nullptr) {
        luaL_error(L, "ctx is used after its call has returned");
    }
    return *data.context;
}

Value portValueValue(const PortValue& value) {
    return Value(Table{{"paths", strings(value.paths)},
                       {"kind", Value(value.kind)},
                       {"data", Value(value.data)},
                       {"source", Value(value.source)},
                       {"source_label", Value(value.sourceLabel)}});
}

int ctxName(lua_State* L) {
    int a = 0;
    const StepContext& ctx = contextOf(L, a);
    pushString(L, ctx.name(argString(L, a), optString(L, a + 1)));
    return 1;
}

int ctxOwn(lua_State* L) {
    int a = 0;
    const StepContext& ctx = contextOf(L, a);
    pushString(L, ctx.own(argString(L, a), optString(L, a + 1)));
    return 1;
}

int ctxFromOwn(lua_State* L) {
    int a = 0;
    const StepContext& ctx = contextOf(L, a);
    pushString(L, ctx.fromOwn(argString(L, a)));
    return 1;
}

int ctxHas(lua_State* L) {
    int a = 0;
    const StepContext& ctx = contextOf(L, a);
    lua_pushboolean(L, ctx.has(argString(L, a)) ? 1 : 0);
    return 1;
}

int ctxValue(lua_State* L) {
    int a = 0;
    const StepContext& ctx = contextOf(L, a);
    const PortValue* value = ctx.value(argString(L, a));
    if (value == nullptr) {
        lua_pushnil(L);
    } else {
        valueToLua(L, portValueValue(*value), Access::ReadOnly);
    }
    return 1;
}

int ctxRel(lua_State* L) {
    int a = 0;
    const StepContext& ctx = contextOf(L, a);
    pushString(L, ctx.rel(argString(L, a)));
    return 1;
}

int ctxInp(lua_State* L) {
    int a = 0;
    const StepContext& ctx = contextOf(L, a);
    pushString(L, ctx.inp(argString(L, a)));
    return 1;
}

int ctxInps(lua_State* L) {
    int a = 0;
    const StepContext& ctx = contextOf(L, a);
    pushValue(L, strings(ctx.inps(argString(L, a))));
    return 1;
}

int ctxData(lua_State* L) {
    int a = 0;
    const StepContext& ctx = contextOf(L, a);
    valueToLua(L, Value(ctx.data(argString(L, a))), Access::ReadOnly);
    return 1;
}

// existing(port [, k]): a handle of the port's first (k-th, 1-based) file when it is a regular file
// now, else nil (k: a multiple input, e.g. every dictionary of refine.py's dictionary_codes)
int ctxExisting(lua_State* L) {
    int a = 0;
    const StepContext& ctx = contextOf(L, a);
    const std::string port = argString(L, a);
    std::string path;
    if (isAbsent(L, a + 1)) {
        path = ctx.existing(port);
    } else {
        const lua_Integer k = luaL_checkinteger(L, a + 1);
        const PortValue* value = ctx.value(port);
        if (value != nullptr && k >= 1 && static_cast<std::size_t>(k) <= value->paths.size()) {
            const std::string full = ctx.abspath(value->paths[static_cast<std::size_t>(k - 1)]);
            std::error_code error;
            if (std::filesystem::is_regular_file(core::pathFromUtf8(full), error)) {
                path = full;
            }
        }
    }
    if (path.empty()) {
        lua_pushnil(L);
    } else {
        pushFileHandle(L, path);
    }
    return 1;
}

// Whether `file` (absolute, existing) lies inside `folder` once every symbolic link (and, on
// Windows, junction) of both is resolved (LUA-17).
bool insideFolder(const std::filesystem::path& file, const std::string& folder) {
    if (folder.empty()) {
        return false;
    }
    std::error_code error;
    const std::filesystem::path real = std::filesystem::canonical(file, error);
    if (error) {
        return false;
    }
    const std::filesystem::path base = std::filesystem::weakly_canonical(core::pathFromUtf8(folder), error);
    if (error || base.empty()) {
        return false;
    }
    auto r = real.begin();
    for (auto b = base.begin(); b != base.end(); ++b, ++r) {
        if (b->empty() && std::next(b) == base.end()) {
            break;  // a trailing separator
        }
        if (r == real.end() || *r != *b) {
            return false;
        }
    }
    return r != real.end();
}

// The value of the step's setting `key` when it is one of its settings of kind file ("" when empty),
// else nullopt.
std::optional<std::string> fileSetting(const ApiData& data, std::string_view key) {
    const CallOptions& options = data.options;
    if (options.settings == nullptr ||
        std::find(options.fileSettings.begin(), options.fileSettings.end(), key) == options.fileSettings.end()) {
        return std::nullopt;
    }
    for (const auto& [name, value] : *options.settings) {
        if (name == key) {
            return core::pythonStrip(value.stringOr());
        }
    }
    return std::string();
}

// existing_path(path): a handle when `path` (absolute, or relative to the plan directory) is a regular
// file now that lies under the plan directory and is not reached through a symbolic link (or junction)
// or ".." out of it (LUA-17); else nil. The step's inputs come through ctx.existing.
int ctxExistingPath(lua_State* L) {
    int a = 0;
    const StepContext& ctx = contextOf(L, a);
    const std::string path = argString(L, a);
    if (path.empty()) {
        lua_pushnil(L);
        return 1;
    }
    const std::string full = ctx.abspath(path);
    const std::filesystem::path file = core::pathFromUtf8(full);
    std::error_code error;
    // LUA-17: a user step reads only files under the plan directory; LUA-21: a built-in step reads the
    // files its settings name wherever they are (trusted code that only parses them)
    if (std::filesystem::is_regular_file(file, error) && (apiData(L).options.builtIn || insideFolder(file, ctx.root))) {
        pushFileHandle(L, full);
    } else {
        lua_pushnil(L);
    }
    return 1;
}

// path_kind(key): "file", "directory" or "missing" for the step's setting `key` of kind file, resolved as
// the plan resolves a hand-picked file (os.path.abspath(os.path.expanduser(path))); nil for any other
// key. What the file holds stays out of reach.
int ctxPathKind(lua_State* L) {
    int a = 0;
    contextOf(L, a);
    const std::optional<std::string> value = fileSetting(apiData(L), argString(L, a));
    if (!value) {
        lua_pushnil(L);
        return 1;
    }
    std::error_code error;
    const std::filesystem::path file =
        value->empty() ? std::filesystem::path() : core::pathFromUtf8(workflow::detail::handPickedPath(*value));
    const char* kind = "missing";
    if (!file.empty() && std::filesystem::is_regular_file(file, error)) {
        kind = "file";
    } else if (!file.empty() && std::filesystem::is_directory(file, error)) {
        kind = "directory";
    }
    lua_pushstring(L, kind);
    return 1;
}

int ctxSourceLabel(lua_State* L) {
    int a = 0;
    const StepContext& ctx = contextOf(L, a);
    pushString(L, ctx.sourceLabel(argString(L, a)));
    return 1;
}

// consumers([port]): MDATK 0.1.4 StepContext.consumers, the steps that read this step's outputs (output `port`
// only), each {node_id, label, tool, input, output, settings}: a copy (the settings normalised, every option)
int ctxConsumers(lua_State* L) {
    int a = 0;
    const StepContext& ctx = contextOf(L, a);
    const std::vector<Consumer> found = isAbsent(L, a) ? ctx.consumers() : ctx.consumers(argString(L, a));
    Array out;
    out.reserve(found.size());
    for (const Consumer& c : found) {
        out.emplace_back(Table{{"node_id", Value(c.nodeId)}, {"label", Value(c.label)}, {"tool", Value(c.tool)},
                               {"input", Value(c.input)}, {"output", Value(c.output)},
                               {"settings", Value(c.settings)}});
    }
    valueToLua(L, Value(std::move(out)), Access::Mutable);
    return 1;
}

constexpr luaL_Reg kCtxMethods[] = {{"name", ctxName},           {"own", ctxOwn},
                                    {"from_own", ctxFromOwn},    {"has", ctxHas},
                                    {"value", ctxValue},         {"rel", ctxRel},
                                    {"inp", ctxInp},             {"inps", ctxInps},
                                    {"data", ctxData},           {"existing", ctxExisting},
                                    {"existing_path", ctxExistingPath}, {"source_label", ctxSourceLabel},
                                    {"path_kind", ctxPathKind},  {"consumers", ctxConsumers},
                                    {nullptr, nullptr}};

char kCtxMethodsKey = 0;

int ctxIndex(lua_State* L) {
    auto* box = static_cast<CtxBox*>(luaL_checkudata(L, 1, kCtxMeta));
    ApiData& data = apiData(L);
    if (data.context == nullptr || box->generation != data.generation) {
        return luaL_error(L, "ctx is used after its call has returned");
    }
    const StepContext& ctx = *data.context;
    const std::string key = lua_type(L, 2) == LUA_TSTRING ? argString(L, 2) : std::string();
    lua_rawgetp(L, LUA_REGISTRYINDEX, &kCtxMethodsKey);
    pushString(L, key);
    if (lua_rawget(L, -2) != LUA_TNIL) {
        return 1;
    }
    lua_pop(L, 2);
    if (key == "project") {
        pushString(L, ctx.project);
    } else if (key == "step") {
        lua_pushinteger(L, static_cast<lua_Integer>(ctx.step));
    } else if (key == "stamp") {
        pushString(L, ctx.stamp);
    } else if (key == "tag") {
        pushString(L, ctx.tag);
    } else if (key == "dir") {  // TERM-01: the step's directory ("03_amber-build"; "" without step directories)
        pushString(L, ctx.folder);
    } else if (key == "title") {
        pushString(L, ctx.title);
    } else if (key == "node_id") {
        pushString(L, ctx.nodeId);
    } else if (key == "preview") {
        lua_pushboolean(L, ctx.preview ? 1 : 0);
    } else if (key == "today") {
        pushString(L, ctx.today);
    } else if (key == "mdbridge") {
        pushString(L, ctx.mdbridge);
    } else if (key == "cluster_mode") {  // WG-34
        lua_pushboolean(L, ctx.clusterMode ? 1 : 0);
    } else if (key == "ambertools_here") {
        lua_pushboolean(L, ctx.amberToolsHere ? 1 : 0);
    } else if (key == "groups") {
        Array groups;
        for (const core::ResidueGroup& group : ctx.groups) {
            groups.emplace_back(Table{{"name", Value(group.name)},
                                      {"residues", Value(group.residues)},
                                      {"selection", Value(group.selection)},
                                      {"color", Value(group.color)}});
        }
        valueToLua(L, Value(std::move(groups)), Access::ReadOnly);
    } else {
        lua_pushnil(L);
    }
    return 1;
}

int ctxNewIndex(lua_State* L) {
    return luaL_error(L, "ctx is read-only");
}

int ctxToString(lua_State* L) {
    lua_pushliteral(L, "ctx");
    return 1;
}

// --- installing ------------------------------------------------------------------------------------------

void setFunctions(lua_State* L, std::initializer_list<luaL_Reg> functions) {
    for (const luaL_Reg& entry : functions) {
        pushFunction(L, entry.func);
        lua_setfield(L, -2, entry.name);
    }
}

void install(lua_State* L, ApiServices services) {
    // the per-state data
    void* block = lua_newuserdatauv(L, sizeof(ApiData), 0);
    new (block) ApiData{std::move(services), nullptr, 0};
    lua_createtable(L, 0, 2);
    pushFunction(L, apiDataGc);
    lua_setfield(L, -2, "__gc");
    lua_setmetatable(L, -2);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &kApiKey);

    luaL_newmetatable(L, kErrorMeta);
    pushFunction(L, errorToString);
    lua_setfield(L, -2, "__tostring");
    lua_pushliteral(L, "mdb.error");
    lua_setfield(L, -2, "__name");
    lua_pop(L, 1);

    luaL_newmetatable(L, kFileMeta);
    pushFunction(L, fileIndex);
    lua_setfield(L, -2, "__index");
    pushFunction(L, fileToString);
    lua_setfield(L, -2, "__tostring");
    lua_pushliteral(L, "file");
    lua_setfield(L, -2, "__metatable");
    lua_pop(L, 1);

    luaL_newmetatable(L, kCtxMeta);
    pushFunction(L, ctxIndex);
    lua_setfield(L, -2, "__index");
    pushFunction(L, ctxNewIndex);
    lua_setfield(L, -2, "__newindex");
    pushFunction(L, ctxToString);
    lua_setfield(L, -2, "__tostring");
    lua_pushliteral(L, "ctx");
    lua_setfield(L, -2, "__metatable");
    lua_pop(L, 1);
    lua_createtable(L, 0, 12);
    for (const luaL_Reg* entry = kCtxMethods; entry->name != nullptr; ++entry) {
        pushFunction(L, entry->func);
        lua_setfield(L, -2, entry->name);
    }
    lua_rawsetp(L, LUA_REGISTRYINDEX, &kCtxMethodsKey);

    lua_getglobal(L, "mdb");
    const int mdb = lua_gettop(L);
    lua_pushinteger(L, static_cast<lua_Integer>(kApiVersion));
    lua_setfield(L, mdb, "api");
    // the program and its version, for "written by MDBridge <version>" in generated files (D11)
    lua_pushstring(L, kName);
    lua_setfield(L, mdb, "program");
    lua_pushstring(L, kVersion);
    lua_setfield(L, mdb, "version");
    // MDATK 0.1.4's schema.ANY: the key of a requirement's alternatives (core::kAnyRequirement)
    lua_pushlstring(L, core::kAnyRequirement.data(), core::kAnyRequirement.size());
    lua_setfield(L, mdb, "ANY");
    setFunctions(L, {{"dict", mdbDict}, {"list", mdbList}, {"tuple", mdbTuple}, {"issue", mdbIssue},
                     {"file", mdbFile}, {"port", mdbPort}, {"error_message", mdbErrorMessage},
                     {"helper", mdbHelper}, {"read_text", mdbReadText}, {"pubchem", mdbPubchem},
                     {"hand_picked_path", mdbHandPickedPath}, {"require", mdbRequire}});
    pushFileKinds(L);
    lua_setfield(L, mdb, "file_kinds");

    lua_createtable(L, 0, 24);  // mdb.text
    setFunctions(L, {{"format", textFormat}, {"repr", textRepr}, {"str", textStr}, {"ascii", textAscii},
                     {"fortran_float", textFortranFloat}, {"shell_quote", textShellQuote},
                     {"extra_lines", textExtraLines}, {"extra_flags", textExtraFlags}, {"env_lines", textEnvLines},
                     {"script_header", textScriptHeader}, {"require_file", textRequireFile}, {"strip", textStrip},
                     {"lstrip", textLstrip}, {"rstrip", textRstrip}, {"splitlines", textSplitlines},
                     {"split", textSplit}, {"lower", textLower}, {"mdbridge_lines", textMdbridgeLines}});
    lua_createtable(L, 0, 2);
    setFunctions(L, {{"len", utf8Len}, {"slice", utf8Slice}});
    lua_setfield(L, -2, "utf8");
    lua_setfield(L, mdb, "text");

    lua_createtable(L, 0, 24);  // mdb.rna
    setFunctions(L, {{"parse_sequence", rnaParseSequence}, {"strip_spacers", rnaStripSpacers},
                     {"parse_dotbracket", rnaParseDotbracket}, {"build_model", rnaBuildModel}, {"stems", rnaStems},
                     {"classify_pairs", rnaClassifyPairs}, {"fasta_text", rnaFastaText},
                     {"secstruct_text", rnaSecstructText}, {"sequence", rnaSequence}, {"length", rnaLength},
                     {"base", rnaBase}, {"pair_type", rnaPairType}, {"chain_of", rnaChainOf}, {"split", rnaSplit},
                     {"ranges", rnaRanges}});
    pushRnaTables(L, lua_gettop(L));
    lua_setfield(L, mdb, "rna");

    lua_createtable(L, 0, 25);  // mdb.chem
    setFunctions(L, {{"parse_ranges", chemParseRanges}, {"read_model", chemReadModel},
                     {"codes_in_model", chemCodesInModel}, {"read_annotation", chemReadAnnotation},
                     {"lw_kind", chemLwKind}, {"check_helix", chemCheckHelix}, {"complement", chemComplement},
                     {"helix_kind", chemHelixKind}, {"pair_types", chemPairTypes},
                     {"parse_sequence", chemParseSequence}, {"resolve_partner", chemResolvePartner},
                     {"resolve_third", chemResolveThird}, {"components", chemComponents},
                     {"check_smiles", chemCheckSmiles}, {"parse_smiles", chemParseSmiles},
                     {"parse_mutations", chemParseMutations},
                     {"parse_residue_name", chemParseResidueName}, {"is_water", chemIsWater},
                     {"protonated_cytidines", chemProtonatedCytidines}});
    for (const auto& [name, value] : {std::pair<const char*, int>{"WATSON_CRICK", chem::kWatsonCrick},
                                      {"WOBBLE", chem::kWobble},
                                      {"OTHER", chem::kOther}}) {
        lua_pushinteger(L, value);
        lua_setfield(L, -2, name);
    }
    pushString(L, chem::kDefaultGroup);
    lua_setfield(L, -2, "DEFAULT_GROUP");
    lua_setfield(L, mdb, "chem");

    lua_createtable(L, 0, 1);
    setFunctions(L, {{"parse_residue_ranges", selectionsParseResidueRanges}});
    lua_setfield(L, mdb, "selections");

    lua_createtable(L, 0, 2);
    setFunctions(L, {{"has", citationsHas}, {"helix_resources", citationsHelixResources}});
    lua_setfield(L, mdb, "citations");

    lua_createtable(L, 0, 4);  // mdb.restraints
    setFunctions(L, {{"pairs", restraintsPairs}, {"window", restraintsWindow}, {"disang", restraintsDisang},
                     {"pairs_file", restraintsPairsFile}});
    lua_setfield(L, mdb, "restraints");

    lua_createtable(L, 0, 12);  // mdb.mg
    setFunctions(L, {{"model_name", mgModelName}, {"citation", mgCitation}, {"resource", mgResource},
                     {"set", mgSet}, {"sets", mgSets}, {"frcmod_text", mgFrcmodText},
                     {"parmed_lines", mgParmedLines}, {"amber_pair", mgAmberPair}});
    lua_pushnumber(L, tables::kKjPerKcal);
    lua_setfield(L, -2, "KJ_PER_KCAL");
    lua_pushnumber(L, tables::kTwoSixth);
    lua_setfield(L, -2, "TWO_SIXTH");
    lua_setfield(L, mdb, "mg");

    pushAmberTables(L);
    lua_setfield(L, mdb, "amber");
    lua_pop(L, 1);  // mdb
}

}  // namespace

void installApi(State& state, ApiServices services) {
    state.protect([&](lua_State* L) { install(L, std::move(services)); });
}

CallContext::CallContext(lua_State* L, const StepContext& context, CallOptions options)
    : m_L(L), m_data(&apiData(L)) {
    ApiData& data = *static_cast<ApiData*>(m_data);
    ++data.generation;
    data.context = &context;
    data.options = std::move(options);
    data.pubchemCalls = 0;
}

CallContext::~CallContext() {
    ApiData& data = *static_cast<ApiData*>(m_data);
    data.context = nullptr;
    data.options = CallOptions();
    ++data.generation;
}

void CallContext::push() {
    void* block = lua_newuserdatauv(m_L, sizeof(CtxBox), 0);
    new (block) CtxBox{static_cast<ApiData*>(m_data)->generation};
    luaL_setmetatable(m_L, kCtxMeta);
}

std::string errorMessage(lua_State* L, int index) {
    return errorText(L, index);
}

}  // namespace mdbridge::workflow::lua
