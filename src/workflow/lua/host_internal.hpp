#pragma once
// Shared by host.cpp, convert.cpp and patterns.cpp.

#include <cstdint>
#include <string>

struct lua_State;

namespace mdbridge::workflow::lua::detail {

// The file name the state was created for (State::file()).
const std::string& stateFile(lua_State* L);

// Adds `count` steps of work done in C (the pattern matcher) to the instruction budget of the
// current call; past the budget, raises the "ran out of time" error as the count hook does.
void chargeInstructions(lua_State* L, std::uint64_t count);

// Replaces string.find / match / gmatch / gsub by the budgeted matcher (patterns.cpp, LUA-03).
void installPatterns(lua_State* L);

// Read-only views and mdb.dict tables are proxies of a data table (convert.cpp).
enum class Proxy { None, ReadOnly, Dict };
// What the value at `index` is.
Proxy proxyKind(lua_State* L, int index);
// Pushes the data table of the proxy at `index` (the value itself when it is no proxy).
void pushProxyData(lua_State* L, int index);
// t[k] = v of an mdb.dict proxy at `index` with key and value at the top (popped): what an
// assignment does (the key's place in the order is recorded or dropped).
void dictAssign(lua_State* L, int index);

}  // namespace mdbridge::workflow::lua::detail
