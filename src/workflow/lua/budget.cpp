// The library functions of the sandbox whose work in C is not bounded by what they allocate
// (host_internal.hpp, DIFFERENCES LUA-10).
//
// The count hook only sees Lua's VM instructions, and the allocator charges every byte the state
// allocates (host.cpp). What is left are C loops that allocate nothing: string.rep of an empty
// string, table.move over a range, table.insert / remove shifting the elements of a table (also
// one whose __len lies and whose __index / __newindex are C functions), table.sort's comparisons,
// and scans such as utf8.len or tonumber with a base. Each is replaced here by a version that
// charges that work to the instruction budget before (or while) it is done.
//
// table.insert, table.remove and table.sort are ports of Lua 5.4.9's ltablib.c (MIT licence,
// Copyright (C) 1994-2026 Lua.org, PUC-Rio; packaging/licenses/lua-LICENSE.txt) with the same
// results, errors and messages, a charge per element moved or compared, and, for sort, a fixed
// value where ltablib.c takes a "random" pivot from clock() and time() after an unbalanced
// partition (LUA-15): the order of equal elements, and of elements an inconsistent comparison
// function sorts, no longer depends on the clock.

#include <climits>
#include <cstddef>
#include <cstdint>

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include "host_internal.hpp"

namespace mdbridge::workflow::lua::detail {

namespace {

// --- helpers -------------------------------------------------------------------------------------

std::uint64_t saturatingMultiply(std::uint64_t a, std::uint64_t b) {
    if (a != 0 && b > UINT64_MAX / a) {
        return UINT64_MAX;
    }
    return a * b;
}

// Runs the original C function (upvalue 1; none of the wrapped ones has upvalues) in this call's
// frame, so that its errors name the function as before ("bad argument #1 to 'rep'").
int callOriginal(lua_State* L) {
    const lua_CFunction original = lua_tocfunction(L, lua_upvalueindex(1));
    return original(L);
}

std::size_t stringArgLength(lua_State* L, int index) {
    return lua_type(L, index) == LUA_TSTRING ? lua_rawlen(L, index) : 0;
}

// --- string --------------------------------------------------------------------------------------

// string.rep(s, n, sep): n copies; each copy is a step of a C loop even when s and sep are empty. A
// result larger than the memory left runs out of memory, as before (the allocation comes first).
int stringRep(lua_State* L) {
    std::size_t l = 0;
    std::size_t lsep = 0;
    luaL_checklstring(L, 1, &l);
    const lua_Integer n = luaL_checkinteger(L, 2);
    luaL_optlstring(L, 3, "", &lsep);
    if (n > 0) {
        const auto count = static_cast<std::uint64_t>(n);
        const std::uint64_t bytes = saturatingMultiply(count, static_cast<std::uint64_t>(l) + lsep);
        if (bytes <= memoryLeft(L)) {  // the bytes themselves are charged when they are allocated
            chargeInstructions(L, count);
        }
    }
    return callOriginal(L);
}

// string.byte(s, i, j), utf8.codepoint(s, i, j), table.unpack(t, i, j): a value per result
int chargeResults(lua_State* L) {
    const int results = callOriginal(L);
    chargeInstructions(L, static_cast<std::uint64_t>(results));
    return results;
}

// utf8.len, utf8.offset, utf8.codepoint, string.pack / unpack / packsize, tonumber(s, base): scans
// of their string arguments (the first two)
int chargeScan(lua_State* L) {
    chargeBytes(L, stringArgLength(L, 1) + stringArgLength(L, 2));
    return callOriginal(L);
}

int chargeScanAndResults(lua_State* L) {
    chargeBytes(L, stringArgLength(L, 1) + stringArgLength(L, 2));
    return chargeResults(L);
}

// select(n, ...): Lua copies the values it returns
int selectCharged(lua_State* L) {
    const int results = callOriginal(L);
    chargeInstructions(L, static_cast<std::uint64_t>(results) / 4);
    return results;
}

// --- table ---------------------------------------------------------------------------------------

constexpr int kTabR = 1;
constexpr int kTabW = 2;
constexpr int kTabL = 4;
constexpr int kTabRW = kTabR | kTabW;

bool checkField(lua_State* L, const char* key, int n) {
    lua_pushstring(L, key);
    return lua_rawget(L, -n) != LUA_TNIL;
}

// ltablib.c's checktab: a table, or a value whose metatable has the metamethods `what` needs
void checkTab(lua_State* L, int arg, int what) {
    if (lua_type(L, arg) != LUA_TTABLE) {
        int n = 1;
        if (lua_getmetatable(L, arg) != 0 && ((what & kTabR) == 0 || checkField(L, "__index", ++n)) &&
            ((what & kTabW) == 0 || checkField(L, "__newindex", ++n)) &&
            ((what & kTabL) == 0 || checkField(L, "__len", ++n))) {
            lua_pop(L, n);
        } else {
            luaL_checktype(L, arg, LUA_TTABLE);
        }
    }
}

lua_Integer auxGetn(lua_State* L, int n, int what) {
    checkTab(L, n, what | kTabL);
    return luaL_len(L, n);
}

int tableInsert(lua_State* L) {
    lua_Integer pos = 0;
    lua_Integer e = auxGetn(L, 1, kTabRW);
    e = static_cast<lua_Integer>(static_cast<lua_Unsigned>(e) + 1u);  // luaL_intop(+, e, 1)
    switch (lua_gettop(L)) {
        case 2:
            pos = e;
            break;
        case 3: {
            pos = luaL_checkinteger(L, 2);
            luaL_argcheck(L, static_cast<lua_Unsigned>(pos) - 1u < static_cast<lua_Unsigned>(e), 2,
                          "position out of bounds");
            for (lua_Integer i = e; i > pos; i--) {
                chargeInstructions(L, 1);
                lua_geti(L, 1, i - 1);
                lua_seti(L, 1, i);
            }
            break;
        }
        default:
            return luaL_error(L, "wrong number of arguments to 'insert'");
    }
    lua_seti(L, 1, pos);
    return 0;
}

int tableRemove(lua_State* L) {
    const lua_Integer size = auxGetn(L, 1, kTabRW);
    lua_Integer pos = luaL_optinteger(L, 2, size);
    if (pos != size) {
        luaL_argcheck(L, static_cast<lua_Unsigned>(pos) - 1u <= static_cast<lua_Unsigned>(size), 2,
                      "position out of bounds");
    }
    lua_geti(L, 1, pos);
    for (; pos < size; pos++) {
        chargeInstructions(L, 1);
        lua_geti(L, 1, pos + 1);
        lua_seti(L, 1, pos);
    }
    lua_pushnil(L);
    lua_seti(L, 1, pos);
    return 1;
}

// table.move(a1, f, e, t [, a2]): e - f + 1 elements
int tableMove(lua_State* L) {
    const lua_Integer f = luaL_checkinteger(L, 2);
    const lua_Integer e = luaL_checkinteger(L, 3);
    if (e >= f) {
        chargeInstructions(L, static_cast<std::uint64_t>(static_cast<lua_Unsigned>(e) - static_cast<lua_Unsigned>(f)) + 1u);
    }
    return callOriginal(L);
}

// --- table.sort ------------------------------------------------------------------------------------

using IdxT = unsigned int;

// LUA-15: ltablib.c's l_randomizePivot() reads clock() and time(); a fixed value keeps the order the
// same in every run ("~0 is a good choice", ltablib.c)
constexpr unsigned int kPivotChoice = ~0u;
constexpr IdxT kRanLimit = 100u;

void set2(lua_State* L, IdxT i, IdxT j) {
    lua_seti(L, 1, static_cast<lua_Integer>(i));
    lua_seti(L, 1, static_cast<lua_Integer>(j));
}

bool sortComp(lua_State* L, int a, int b) {
    chargeInstructions(L, 4);  // a comparison and the moves around it
    if (lua_isnil(L, 2)) {
        return lua_compare(L, a, b, LUA_OPLT) != 0;
    }
    lua_pushvalue(L, 2);
    lua_pushvalue(L, a - 1);
    lua_pushvalue(L, b - 2);
    lua_call(L, 2, 1);
    const bool res = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return res;
}

IdxT partition(lua_State* L, IdxT lo, IdxT up) {
    IdxT i = lo;
    IdxT j = up - 1;
    for (;;) {
        while ((void)lua_geti(L, 1, static_cast<lua_Integer>(++i)), sortComp(L, -1, -2)) {
            if (i == up - 1) {
                luaL_error(L, "invalid order function for sorting");
            }
            lua_pop(L, 1);
        }
        while ((void)lua_geti(L, 1, static_cast<lua_Integer>(--j)), sortComp(L, -3, -1)) {
            if (j < i) {
                luaL_error(L, "invalid order function for sorting");
            }
            lua_pop(L, 1);
        }
        if (j < i) {
            lua_pop(L, 1);
            set2(L, up - 1, i);
            return i;
        }
        set2(L, i, j);
    }
}

IdxT choosePivot(IdxT lo, IdxT up, unsigned int rnd) {
    const IdxT r4 = (up - lo) / 4;
    return rnd % (r4 * 2) + (lo + r4);
}

void auxSort(lua_State* L, IdxT lo, IdxT up, unsigned int rnd) {
    while (lo < up) {
        IdxT p = 0;
        IdxT n = 0;
        lua_geti(L, 1, static_cast<lua_Integer>(lo));
        lua_geti(L, 1, static_cast<lua_Integer>(up));
        if (sortComp(L, -1, -2)) {
            set2(L, lo, up);
        } else {
            lua_pop(L, 2);
        }
        if (up - lo == 1) {
            return;
        }
        if (up - lo < kRanLimit || rnd == 0) {
            p = (lo + up) / 2;
        } else {
            p = choosePivot(lo, up, rnd);
        }
        lua_geti(L, 1, static_cast<lua_Integer>(p));
        lua_geti(L, 1, static_cast<lua_Integer>(lo));
        if (sortComp(L, -2, -1)) {
            set2(L, p, lo);
        } else {
            lua_pop(L, 1);
            lua_geti(L, 1, static_cast<lua_Integer>(up));
            if (sortComp(L, -1, -2)) {
                set2(L, p, up);
            } else {
                lua_pop(L, 2);
            }
        }
        if (up - lo == 2) {
            return;
        }
        lua_geti(L, 1, static_cast<lua_Integer>(p));
        lua_pushvalue(L, -1);
        lua_geti(L, 1, static_cast<lua_Integer>(up - 1));
        set2(L, p, up - 1);
        p = partition(L, lo, up);
        if (p - lo < up - p) {
            auxSort(L, lo, p - 1, rnd);
            n = p - lo;
            lo = p + 1;
        } else {
            auxSort(L, p + 1, up, rnd);
            n = up - p;
            up = p - 1;
        }
        if ((up - lo) / 128 > n) {
            rnd = kPivotChoice;
        }
    }
}

int tableSort(lua_State* L) {
    const lua_Integer n = auxGetn(L, 1, kTabRW);
    if (n > 1) {
        luaL_argcheck(L, n < INT_MAX, 1, "array too big");
        if (!lua_isnoneornil(L, 2)) {
            luaL_checktype(L, 2, LUA_TFUNCTION);
        }
        lua_settop(L, 2);
        auxSort(L, 1, static_cast<IdxT>(n), 0);
    }
    return 0;
}

// Replaces t[name] by `wrapper`, with the original as its upvalue (when `keepOriginal`).
void replace(lua_State* L, int table, const char* name, lua_CFunction wrapper, bool keepOriginal = true) {
    if (keepOriginal) {
        lua_getfield(L, table, name);
        lua_pushcclosure(L, wrapper, 1);
    } else {
        lua_pushcfunction(L, wrapper);
    }
    lua_setfield(L, table, name);
}

}  // namespace

void installBudgetedLibraries(lua_State* L) {
    lua_getglobal(L, LUA_STRLIBNAME);
    const int stringLib = lua_gettop(L);
    replace(L, stringLib, "rep", stringRep);
    replace(L, stringLib, "byte", chargeScanAndResults);
    replace(L, stringLib, "pack", chargeScan);
    replace(L, stringLib, "packsize", chargeScan);
    replace(L, stringLib, "unpack", chargeScanAndResults);
    lua_pop(L, 1);

    lua_getglobal(L, LUA_TABLIBNAME);
    const int tableLib = lua_gettop(L);
    replace(L, tableLib, "insert", tableInsert, false);
    replace(L, tableLib, "remove", tableRemove, false);
    replace(L, tableLib, "sort", tableSort, false);
    replace(L, tableLib, "move", tableMove);
    replace(L, tableLib, "unpack", chargeResults);
    lua_pop(L, 1);

    lua_getglobal(L, LUA_UTF8LIBNAME);
    const int utf8Lib = lua_gettop(L);
    replace(L, utf8Lib, "len", chargeScan);
    replace(L, utf8Lib, "offset", chargeScan);
    replace(L, utf8Lib, "codepoint", chargeScanAndResults);
    lua_pop(L, 1);

    lua_pushglobaltable(L);
    const int globals = lua_gettop(L);
    replace(L, globals, "tonumber", chargeScan);
    replace(L, globals, "select", selectCharged);
    lua_pop(L, 1);
}

}  // namespace mdbridge::workflow::lua::detail
