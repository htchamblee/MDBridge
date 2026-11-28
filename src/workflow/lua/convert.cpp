// core::Value <-> Lua (convert.hpp).
//
// Kinds and key orders live in two weak-keyed registry tables (table -> 1 array / 2 table,
// table -> sequence of its keys), so the tables a generator sees are plain Lua tables. A read-only
// view is an empty proxy whose metatable reads from the data table; a third weak-keyed table maps
// each proxy to its data, which is what luaToValue converts.

#include "mdbridge/workflow/lua/convert.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include <lauxlib.h>
#include <lua.h>

#include "host_internal.hpp"
#include "mdbridge/workflow/lua/host.hpp"

namespace mdbridge::workflow::lua {

namespace {

// Registry keys (their addresses) and the null sentinel; not const, so that no linker folds them
// into one address (MSVC's /OPT:ICF may merge identical read-only data)
char kKindsKey = 0;
char kOrdersKey = 0;
char kViewsKey = 0;
char kDictsKey = 0;
char kNullSentinel = 0;
constexpr const char* kDateTimeMeta = "mdbridge.datetime";
constexpr const char* kReadOnlyMessage = "attempt to modify a read-only table";

constexpr lua_Integer kArrayKind = 1;
constexpr lua_Integer kTableKind = 2;
constexpr lua_Integer kTupleKind = 3;  // an array that mdb.text.repr writes as a Python tuple

void* sentinel() { return &kNullSentinel; }

Error conversionError(lua_State* L, std::string message) {
    return Error(Error::Kind::Conversion, detail::stateFile(L), 0, std::move(message));
}

void ensureStack(lua_State* L, int slots) {
    if (lua_checkstack(L, slots) == 0) {
        throw Error(Error::Kind::OutOfMemory, detail::stateFile(L), 0, std::string(kOutOfMemory));
    }
}

int toInt(std::size_t n) {
    return n > static_cast<std::size_t>(std::numeric_limits<int>::max()) ? std::numeric_limits<int>::max()
                                                                       : static_cast<int>(n);
}

// Pushes registry[key] (a weak-keyed table).
void pushRegistryTable(lua_State* L, const char* key) {
    lua_rawgetp(L, LUA_REGISTRYINDEX, key);
}

// registry[key][table at `index`] = value at the top (popped)
void setMark(lua_State* L, const char* key, int index) {
    index = lua_absindex(L, index);
    pushRegistryTable(L, key);
    lua_pushvalue(L, index);
    lua_pushvalue(L, -3);
    lua_rawset(L, -3);
    lua_pop(L, 2);
}

// Pushes registry[key][table at `index`] (nil if none).
int getMark(lua_State* L, const char* key, int index) {
    index = lua_absindex(L, index);
    pushRegistryTable(L, key);
    lua_pushvalue(L, index);
    const int type = lua_rawget(L, -2);
    lua_remove(L, -2);
    return type;
}

lua_Integer kindOf(lua_State* L, int index) {
    getMark(L, &kKindsKey, index);
    const lua_Integer kind = lua_isinteger(L, -1) ? lua_tointeger(L, -1) : 0;
    lua_pop(L, 1);
    return kind;
}

// If the value at `index` is a read-only view, replaces it on the stack by its data table.
void resolveView(lua_State* L, int index) {
    index = lua_absindex(L, index);
    if (lua_type(L, index) != LUA_TTABLE) {
        return;
    }
    if (getMark(L, &kViewsKey, index) == LUA_TTABLE) {
        lua_replace(L, index);
    } else {
        lua_pop(L, 1);
    }
}

// --- read-only views -------------------------------------------------------------------------------

int readOnlyNewIndex(lua_State* L) {
    return luaL_error(L, "%s", kReadOnlyMessage);
}

int viewLength(lua_State* L) {
    lua_pushinteger(L, static_cast<lua_Integer>(lua_rawlen(L, lua_upvalueindex(1))));
    return 1;
}

// The iterator of a view's __pairs: upvalues data, keys (a sequence, or false for an array) and the
// position reached
int viewNext(lua_State* L) {
    const lua_Integer position = lua_tointeger(L, lua_upvalueindex(3)) + 1;
    lua_pushinteger(L, position);
    lua_replace(L, lua_upvalueindex(3));
    if (lua_istable(L, lua_upvalueindex(2))) {
        if (lua_rawgeti(L, lua_upvalueindex(2), position) == LUA_TNIL) {
            return 1;
        }
        lua_pushvalue(L, -1);
        lua_rawget(L, lua_upvalueindex(1));
        return 2;
    }
    if (lua_rawgeti(L, lua_upvalueindex(1), position) == LUA_TNIL) {
        return 1;
    }
    lua_pushinteger(L, position);
    lua_insert(L, -2);
    return 2;
}

// __pairs of a view (upvalue: the data table): the keys in the Value's order
int viewPairs(lua_State* L) {
    lua_pushvalue(L, lua_upvalueindex(1));
    if (getMark(L, &kOrdersKey, -1) != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_pushboolean(L, 0);
    }
    lua_pushinteger(L, 0);
    lua_pushcclosure(L, viewNext, 3);
    lua_pushnil(L);
    lua_pushnil(L);
    return 3;
}

// Replaces the data table at the top by a read-only view of it.
void wrapReadOnly(lua_State* L) {
    ensureStack(L, 6);
    const int data = lua_gettop(L);
    lua_createtable(L, 0, 0);  // the proxy
    lua_createtable(L, 0, 5);  // its metatable
    lua_pushvalue(L, data);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, readOnlyNewIndex);
    lua_setfield(L, -2, "__newindex");
    lua_pushvalue(L, data);
    lua_pushcclosure(L, viewLength, 1);
    lua_setfield(L, -2, "__len");
    lua_pushvalue(L, data);
    lua_pushcclosure(L, viewPairs, 1);
    lua_setfield(L, -2, "__pairs");
    lua_pushliteral(L, "read-only table");
    lua_setfield(L, -2, "__metatable");
    lua_setmetatable(L, -2);
    lua_pushvalue(L, data);
    setMark(L, &kViewsKey, -2);  // views[proxy] = data
    lua_replace(L, data);
}

// --- mdb.dict: tables that keep the order in which their keys were added ---------------------------------

// Pushes the order sequence of the data table at `data`, creating it when there is none.
void pushOrder(lua_State* L, int data) {
    data = lua_absindex(L, data);
    if (getMark(L, &kOrdersKey, data) != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_createtable(L, 0, 0);
        lua_pushvalue(L, -1);
        setMark(L, &kOrdersKey, data);
    }
}

// data[key] = value for the dict whose data table is at `data`, key and value at the top (popped)
void assignData(lua_State* L, int data) {
    data = lua_absindex(L, data);
    const int key = lua_absindex(L, -2);
    const int value = lua_absindex(L, -1);
    if (lua_type(L, key) != LUA_TSTRING) {
        luaL_error(L, "mdb.dict keys are strings, not %s values", luaL_typename(L, key));
    }
    lua_pushvalue(L, key);
    const bool present = lua_rawget(L, data) != LUA_TNIL;
    lua_pop(L, 1);
    const bool removing = lua_isnil(L, value);
    if (present == removing) {  // a new key is added at the end; a removed key leaves the order
        pushOrder(L, data);
        const int order = lua_gettop(L);
        const auto n = static_cast<lua_Integer>(lua_rawlen(L, order));
        if (removing) {
            lua_Integer at = 1;
            for (; at <= n; ++at) {
                lua_rawgeti(L, order, at);
                const bool same = lua_rawequal(L, -1, key) != 0;
                lua_pop(L, 1);
                if (same) {
                    break;
                }
            }
            for (; at < n; ++at) {
                lua_rawgeti(L, order, at + 1);
                lua_rawseti(L, order, at);
            }
            if (n > 0) {
                lua_pushnil(L);
                lua_rawseti(L, order, n);
            }
        } else {
            lua_pushvalue(L, key);
            lua_rawseti(L, order, n + 1);
        }
        lua_pop(L, 1);
    }
    lua_pushvalue(L, key);
    lua_pushvalue(L, value);
    lua_rawset(L, data);
    lua_pop(L, 2);
}

int dictNewIndex(lua_State* L) {  // proxy, key, value; upvalue: the data table
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 2);  // proxy, data, key, value
    assignData(L, 2);
    return 0;
}

// The iterator of a dict's __pairs: upvalues data, order, position; keys whose value was removed are
// skipped
int dictNext(lua_State* L) {
    for (;;) {
        const lua_Integer position = lua_tointeger(L, lua_upvalueindex(3)) + 1;
        lua_pushinteger(L, position);
        lua_replace(L, lua_upvalueindex(3));
        if (lua_rawgeti(L, lua_upvalueindex(2), position) == LUA_TNIL) {
            return 1;
        }
        lua_pushvalue(L, -1);
        if (lua_rawget(L, lua_upvalueindex(1)) != LUA_TNIL) {
            return 2;
        }
        lua_pop(L, 2);
    }
}

int dictPairs(lua_State* L) {  // upvalue: the data table
    lua_pushvalue(L, lua_upvalueindex(1));
    pushOrder(L, -1);
    lua_pushinteger(L, 0);
    lua_pushcclosure(L, dictNext, 3);
    lua_pushnil(L);
    lua_pushnil(L);
    return 3;
}

// --- DateTime ------------------------------------------------------------------------------------

int dateTimeToString(lua_State* L) {
    const auto* dt = static_cast<const core::DateTime*>(luaL_checkudata(L, 1, kDateTimeMeta));
    return guarded(L, [&] {
        const std::string text = dt->isoformat();
        lua_pushlstring(L, text.data(), text.size());
        return 1;
    });
}

int dateTimeEquals(lua_State* L) {
    const auto* a = static_cast<const core::DateTime*>(luaL_testudata(L, 1, kDateTimeMeta));
    const auto* b = static_cast<const core::DateTime*>(luaL_testudata(L, 2, kDateTimeMeta));
    lua_pushboolean(L, a != nullptr && b != nullptr && *a == *b);
    return 1;
}

// --- Value to Lua --------------------------------------------------------------------------------

void push(lua_State* L, const core::Value& value, Access access, int depth) {
    ensureStack(L, 8);
    switch (value.type()) {
        case core::Value::Type::Null:
            pushNull(L);
            return;
        case core::Value::Type::Bool:
            lua_pushboolean(L, *value.get<bool>() ? 1 : 0);
            return;
        case core::Value::Type::Int:
            lua_pushinteger(L, static_cast<lua_Integer>(*value.get<std::int64_t>()));
            return;
        case core::Value::Type::Float:
            lua_pushnumber(L, static_cast<lua_Number>(*value.get<double>()));
            return;
        case core::Value::Type::String: {
            const std::string& text = *value.get<std::string>();
            lua_pushlstring(L, text.data(), text.size());
            return;
        }
        case core::Value::Type::DateTime: {
            void* block = lua_newuserdatauv(L, sizeof(core::DateTime), 0);
            new (block) core::DateTime(*value.get<core::DateTime>());  // trivially destructible
            luaL_setmetatable(L, kDateTimeMeta);
            return;
        }
        case core::Value::Type::Array:
        case core::Value::Type::Table:
            break;
    }
    if (depth >= kMaxDepth) {
        throw conversionError(L, "the value is nested more than " + std::to_string(kMaxDepth) + " levels deep");
    }
    if (const core::Array* array = value.get<core::Array>()) {
        lua_createtable(L, toInt(array->size()), 0);
        lua_Integer index = 0;
        for (const core::Value& element : *array) {
            push(L, element, access, depth + 1);
            lua_rawseti(L, -2, ++index);
        }
        lua_pushinteger(L, kArrayKind);
        setMark(L, &kKindsKey, -2);
    } else {
        const core::Table& table = *value.get<core::Table>();
        lua_createtable(L, 0, toInt(table.size()));
        lua_createtable(L, toInt(table.size()), 0);  // the keys in order
        lua_Integer index = 0;
        for (const auto& [key, element] : table) {
            lua_pushlstring(L, key.data(), key.size());
            if (lua_rawget(L, -3) == LUA_TNIL) {  // a repeated key keeps its first place
                lua_pushlstring(L, key.data(), key.size());
                lua_rawseti(L, -3, ++index);
            }
            lua_pop(L, 1);
            lua_pushlstring(L, key.data(), key.size());
            push(L, element, access, depth + 1);
            lua_rawset(L, -4);
        }
        setMark(L, &kOrdersKey, -2);  // pops the keys
        lua_pushinteger(L, kTableKind);
        setMark(L, &kKindsKey, -2);
    }
    if (access == Access::ReadOnly) {
        wrapReadOnly(L);
    }
}

// --- Lua to Value --------------------------------------------------------------------------------

bool isIdentifier(const std::string& key) {
    if (key.empty() || (key[0] >= '0' && key[0] <= '9')) {
        return false;
    }
    return std::all_of(key.begin(), key.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    });
}

std::string keySegment(const std::string& key) {
    if (isIdentifier(key)) {
        return "." + key;
    }
    std::string segment = "[\"";
    for (const char c : key) {
        if (c == '"' || c == '\\') {
            segment += '\\';
        }
        segment += c;
    }
    return segment + "\"]";
}

// The kind and key order of the data table at `data` (luaToValue's rules); `fail` raises.
template <class Fail>
detail::TableShape shapeOf(lua_State* L, int data, Fail&& fail) {
    ensureStack(L, 6);
    detail::TableShape shape;
    const lua_Integer kind = kindOf(L, data);
    std::vector<std::string> strings;
    lua_Integer count = 0;
    lua_Integer integers = 0;
    lua_Integer minimum = std::numeric_limits<lua_Integer>::max();
    lua_Integer maximum = std::numeric_limits<lua_Integer>::min();
    const char* other = nullptr;  // the type of a key that is neither
    lua_pushnil(L);
    while (lua_next(L, data) != 0) {
        lua_pop(L, 1);
        ++count;
        detail::chargeInstructions(L, 1);
        if (lua_type(L, -1) == LUA_TSTRING) {
            std::size_t size = 0;
            const char* text = lua_tolstring(L, -1, &size);  // a string already: next stays valid
            strings.emplace_back(text, size);
        } else if (lua_isinteger(L, -1)) {
            const lua_Integer key = lua_tointeger(L, -1);
            ++integers;
            minimum = std::min(minimum, key);
            maximum = std::max(maximum, key);
        } else if (other == nullptr) {
            other = luaL_typename(L, -1);
        }
    }
    if (other != nullptr) {
        fail(std::string("a table with keys of type ") + other + " cannot be converted to a value");
    }
    const bool hasStrings = !strings.empty();
    const bool hasIntegers = integers > 0;
    if (hasStrings && hasIntegers) {
        fail("a table with both integer and string keys cannot be converted to a value");
    }
    if (kind == kArrayKind || kind == kTupleKind || (kind != kTableKind && !hasStrings)) {
        if (hasStrings) {
            fail("an array with string keys cannot be converted to a value");
        }
        if (hasIntegers && (minimum != 1 || maximum != count)) {
            fail("a table whose integer keys are not 1.." + std::to_string(count) + " cannot be converted to a value");
        }
        shape.length = static_cast<std::size_t>(count);
        return shape;
    }
    if (hasIntegers) {
        fail("a table with integer keys cannot be converted to a value with named keys");
    }
    shape.isTable = true;
    std::sort(strings.begin(), strings.end());
    detail::chargeInstructions(L, static_cast<std::uint64_t>(strings.size()));
    std::vector<bool> used(strings.size(), false);
    shape.keys.reserve(strings.size());
    if (getMark(L, &kOrdersKey, data) == LUA_TTABLE) {  // the recorded order first
        const int order = lua_gettop(L);
        for (lua_Integer i = 1; lua_rawgeti(L, order, i) == LUA_TSTRING; ++i) {
            std::size_t size = 0;
            const char* text = lua_tolstring(L, -1, &size);
            std::string key(text, size);
            lua_pop(L, 1);
            detail::chargeInstructions(L, 1);
            const auto at = std::lower_bound(strings.begin(), strings.end(), key);
            if (at != strings.end() && *at == key && !used[static_cast<std::size_t>(at - strings.begin())]) {
                used[static_cast<std::size_t>(at - strings.begin())] = true;
                shape.keys.push_back(std::move(key));
            }
        }
        lua_pop(L, 1);  // the nil that ended the order
    }
    lua_pop(L, 1);  // the order table or nil
    for (std::size_t i = 0; i < strings.size(); ++i) {
        if (!used[i]) {
            shape.keys.push_back(std::move(strings[i]));
        }
    }
    return shape;
}

// LUA-12: the C++ memory of the Value being built is counted against the state's cap (and its
// work against the budget) as it grows, so that a table reached many times (local t = {"x"} for i =
// 1, 40 do t = {t, t} end) cannot make a value of 2^40 parts: the conversion ends with "ran out of
// memory" (or time) instead.
constexpr std::size_t kNodeBytes = sizeof(core::Value) + 16;
constexpr std::size_t kEntryBytes = sizeof(std::pair<std::string, core::Value>) + 16;
constexpr std::size_t kReserveEvery = 64 * 1024;

class ToValue {
public:
    ToValue(lua_State* L, std::string_view what) : m_L(L), m_path(what), m_reservation(L) {}

    core::Value convert(int index) {
        index = lua_absindex(m_L, index);
        count(kNodeBytes);
        switch (lua_type(m_L, index)) {
            case LUA_TNONE:
            case LUA_TNIL:
                return {};
            case LUA_TBOOLEAN:
                return core::Value(lua_toboolean(m_L, index) != 0);
            case LUA_TNUMBER:
                if (lua_isinteger(m_L, index)) {
                    return core::Value(static_cast<std::int64_t>(lua_tointeger(m_L, index)));
                }
                return core::Value(static_cast<double>(lua_tonumber(m_L, index)));
            case LUA_TSTRING: {
                std::size_t size = 0;
                const char* text = lua_tolstring(m_L, index, &size);
                count(size);
                return core::Value(std::string(text, size));
            }
            case LUA_TLIGHTUSERDATA:
                if (lua_touserdata(m_L, index) == sentinel()) {
                    return {};
                }
                break;
            case LUA_TUSERDATA:
                if (const auto* dt = static_cast<const core::DateTime*>(luaL_testudata(m_L, index, kDateTimeMeta))) {
                    return core::Value(*dt);
                }
                break;
            case LUA_TTABLE:
                return convertTable(index);
            default:
                break;
        }
        throw fail(std::string("cannot convert a ") + luaL_typename(m_L, index) + " to a value");
    }

private:
    Error fail(const std::string& message) const {
        return conversionError(m_L, m_path + ": " + message);
    }

    void count(std::size_t bytes) {
        m_pending += bytes;
        if (m_pending >= kReserveEvery) {
            const std::size_t pending = m_pending;
            m_pending = 0;
            m_reservation.grow(pending);
        }
    }

    core::Value convertTable(int index) {
        ensureStack(m_L, 8);
        lua_pushvalue(m_L, index);
        resolveView(m_L, -1);
        const int data = lua_gettop(m_L);
        const void* identity = lua_topointer(m_L, data);
        if (std::find(m_active.begin(), m_active.end(), identity) != m_active.end()) {
            throw fail("a table that contains itself cannot be converted to a value");
        }
        if (static_cast<int>(m_active.size()) >= kMaxDepth) {
            throw fail("the value is nested more than " + std::to_string(kMaxDepth) + " levels deep");
        }
        m_active.push_back(identity);
        detail::TableShape shape = shapeOf(m_L, data, [this](const std::string& message) { throw fail(message); });
        core::Value result;
        if (!shape.isTable) {
            core::Array array;
            array.reserve(shape.length);
            for (std::size_t i = 1; i <= shape.length; ++i) {
                lua_rawgeti(m_L, data, static_cast<lua_Integer>(i));
                const std::size_t length = m_path.size();
                m_path += "[" + std::to_string(i) + "]";
                array.push_back(convert(-1));
                m_path.resize(length);
                lua_pop(m_L, 1);
            }
            result = core::Value(std::move(array));
        } else {
            core::Table entries;
            entries.reserve(shape.keys.size());
            for (std::string& key : shape.keys) {
                count(kEntryBytes + key.size());
                lua_pushlstring(m_L, key.data(), key.size());
                lua_rawget(m_L, data);
                const std::size_t length = m_path.size();
                m_path += keySegment(key);
                core::Value element = convert(-1);
                m_path.resize(length);
                lua_pop(m_L, 1);
                entries.emplace_back(std::move(key), std::move(element));
            }
            result = core::Value(std::move(entries));
        }
        m_active.pop_back();
        lua_pop(m_L, 1);  // data
        return result;
    }

    lua_State* m_L;
    std::string m_path;
    std::vector<const void*> m_active;
    detail::Reservation m_reservation;
    std::size_t m_pending = 0;
};

// --- mdb.sorted_pairs ----------------------------------------------------------------------------

struct SortKey {
    int type = LUA_TNUMBER;  // LUA_TNUMBER before LUA_TSTRING
    bool isInteger = false;
    lua_Integer integer = 0;
    lua_Number number = 0;
    std::string text;
};

bool operator<(const SortKey& a, const SortKey& b) {
    if (a.type != b.type) {
        return a.type == LUA_TNUMBER;
    }
    if (a.type == LUA_TSTRING) {
        return a.text < b.text;
    }
    if (a.isInteger && b.isInteger) {
        return a.integer < b.integer;
    }
    const lua_Number x = a.isInteger ? static_cast<lua_Number>(a.integer) : a.number;
    const lua_Number y = b.isInteger ? static_cast<lua_Number>(b.integer) : b.number;
    if (x != y) {
        return x < y;
    }
    return a.isInteger && !b.isInteger;  // equal values: the integer first
}

// upvalues: data, sorted keys, position
int sortedNext(lua_State* L) {
    const lua_Integer position = lua_tointeger(L, lua_upvalueindex(3)) + 1;
    lua_pushinteger(L, position);
    lua_replace(L, lua_upvalueindex(3));
    if (lua_rawgeti(L, lua_upvalueindex(2), position) == LUA_TNIL) {
        return 1;
    }
    lua_pushvalue(L, -1);
    lua_rawget(L, lua_upvalueindex(1));
    return 2;
}

}  // namespace

void pushNull(lua_State* L) {
    lua_pushlightuserdata(L, sentinel());
}

bool isNull(lua_State* L, int index) {
    return lua_type(L, index) == LUA_TLIGHTUSERDATA && lua_touserdata(L, index) == sentinel();
}

void valueToLua(lua_State* L, const core::Value& value, Access access) {
    push(L, value, access, 0);
}

core::Value luaToValue(lua_State* L, int index, std::string_view what) {
    return ToValue(L, what).convert(index);
}

void markKind(lua_State* L, int index, core::Value::Type kind) {
    ensureStack(L, 5);
    index = lua_absindex(L, index);
    lua_pushvalue(L, index);
    resolveView(L, -1);
    lua_pushinteger(L, kind == core::Value::Type::Table ? kTableKind : kArrayKind);
    setMark(L, &kKindsKey, -2);
    lua_pop(L, 1);
}

void markTuple(lua_State* L, int index) {
    ensureStack(L, 5);
    index = lua_absindex(L, index);
    lua_pushvalue(L, index);
    resolveView(L, -1);
    lua_pushinteger(L, kTupleKind);
    setMark(L, &kKindsKey, -2);
    lua_pop(L, 1);
}

bool isTuple(lua_State* L, int index) {
    ensureStack(L, 5);
    lua_pushvalue(L, index);
    resolveView(L, -1);
    const bool tuple = lua_type(L, -1) == LUA_TTABLE && kindOf(L, -1) == kTupleKind;
    lua_pop(L, 1);
    return tuple;
}

void pushDict(lua_State* L) {
    ensureStack(L, 8);
    lua_createtable(L, 0, 0);  // the data
    const int data = lua_gettop(L);
    lua_pushinteger(L, kTableKind);
    setMark(L, &kKindsKey, data);
    lua_createtable(L, 0, 0);
    setMark(L, &kOrdersKey, data);
    lua_createtable(L, 0, 0);  // the proxy
    lua_createtable(L, 0, 5);  // its metatable
    lua_pushvalue(L, data);
    lua_setfield(L, -2, "__index");
    lua_pushvalue(L, data);
    lua_pushcclosure(L, dictNewIndex, 1);
    lua_setfield(L, -2, "__newindex");
    lua_pushvalue(L, data);
    lua_pushcclosure(L, viewLength, 1);
    lua_setfield(L, -2, "__len");
    lua_pushvalue(L, data);
    lua_pushcclosure(L, dictPairs, 1);
    lua_setfield(L, -2, "__pairs");
    lua_pushliteral(L, "mdb.dict");
    lua_setfield(L, -2, "__metatable");
    lua_setmetatable(L, -2);
    lua_pushvalue(L, data);
    setMark(L, &kViewsKey, -2);  // views[proxy] = data
    lua_pushboolean(L, 1);
    setMark(L, &kDictsKey, -2);  // dicts[proxy] = true
    lua_replace(L, data);
}

int sortedPairs(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    resolveView(L, 1);
    std::vector<SortKey> keys;
    const char* bad = nullptr;
    guarded(L, [&] {  // std::bad_alloc becomes a Lua error
        lua_pushnil(L);
        while (lua_next(L, 1) != 0) {
            lua_pop(L, 1);
            SortKey key;
            key.type = lua_type(L, -1);
            if (key.type == LUA_TSTRING) {
                std::size_t size = 0;
                const char* text = lua_tolstring(L, -1, &size);
                key.text.assign(text, size);
            } else if (key.type == LUA_TNUMBER) {
                key.isInteger = lua_isinteger(L, -1) != 0;
                key.integer = lua_tointeger(L, -1);
                key.number = lua_tonumber(L, -1);
            } else {
                bad = luaL_typename(L, -1);
                lua_pop(L, 1);
                break;
            }
            keys.push_back(std::move(key));
        }
        if (bad == nullptr) {
            detail::Reservation held(L, keys.size() * sizeof(SortKey));  // LUA-12
            std::sort(keys.begin(), keys.end());
            detail::chargeInstructions(L, static_cast<std::uint64_t>(keys.size()) * 4);
        }
        return 0;
    });
    if (bad != nullptr) {
        return luaL_error(L, "sorted_pairs: keys of type %s cannot be sorted", bad);
    }
    lua_createtable(L, toInt(keys.size()), 0);
    lua_Integer index = 0;
    for (const SortKey& key : keys) {
        if (key.type == LUA_TSTRING) {
            lua_pushlstring(L, key.text.data(), key.text.size());
        } else if (key.isInteger) {
            lua_pushinteger(L, key.integer);
        } else {
            lua_pushnumber(L, key.number);
        }
        lua_rawseti(L, -2, ++index);
    }
    lua_pushvalue(L, 1);  // data
    lua_insert(L, -2);
    lua_pushinteger(L, 0);
    lua_pushcclosure(L, sortedNext, 3);
    lua_pushnil(L);
    lua_pushnil(L);
    return 3;
}

namespace detail {

Proxy proxyKind(lua_State* L, int index) {
    if (lua_type(L, index) != LUA_TTABLE) {
        return Proxy::None;
    }
    if (getMark(L, &kDictsKey, index) != LUA_TNIL) {
        lua_pop(L, 1);
        return Proxy::Dict;
    }
    lua_pop(L, 1);
    const bool view = getMark(L, &kViewsKey, index) == LUA_TTABLE;
    lua_pop(L, 1);
    return view ? Proxy::ReadOnly : Proxy::None;
}

void pushProxyData(lua_State* L, int index) {
    lua_pushvalue(L, index);
    resolveView(L, -1);
}

void dictAssign(lua_State* L, int index) {
    index = lua_absindex(L, index);
    pushProxyData(L, index);
    lua_insert(L, -3);  // data, key, value
    assignData(L, -3);
    lua_pop(L, 1);
}

TableShape tableShape(lua_State* L, int index, const char* what) {
    ensureStack(L, 8);
    lua_pushvalue(L, index);
    resolveView(L, -1);
    const int data = lua_gettop(L);
    TableShape shape = shapeOf(L, data, [L, what](const std::string& message) {
        throw conversionError(L, std::string(what) + ": " + message);
    });
    lua_pop(L, 1);
    return shape;
}

void installConversion(lua_State* L) {
    for (char* key : {&kKindsKey, &kOrdersKey, &kViewsKey, &kDictsKey}) {
        lua_createtable(L, 0, 0);
        lua_createtable(L, 0, 1);
        lua_pushliteral(L, "k");
        lua_setfield(L, -2, "__mode");
        lua_setmetatable(L, -2);
        lua_rawsetp(L, LUA_REGISTRYINDEX, key);
    }
    luaL_newmetatable(L, kDateTimeMeta);
    lua_pushcfunction(L, dateTimeToString);
    lua_setfield(L, -2, "__tostring");
    lua_pushcfunction(L, dateTimeEquals);
    lua_setfield(L, -2, "__eq");
    lua_pushliteral(L, "datetime");
    lua_setfield(L, -2, "__metatable");
    lua_pop(L, 1);
}

}  // namespace detail

}  // namespace mdbridge::workflow::lua
