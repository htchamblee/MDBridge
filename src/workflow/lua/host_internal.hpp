#pragma once
// Shared by host.cpp, convert.cpp and patterns.cpp.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct lua_State;

namespace mdbridge::workflow::lua::detail {

// The file name the state was created for (State::file()).
const std::string& stateFile(lua_State* L);

// Adds `count` steps of work done in C (the pattern matcher) to the instruction budget of the
// current call; past the budget, raises the "ran out of time" error as the count hook does.
void chargeInstructions(lua_State* L, std::uint64_t count);

// Charges work over `bytes` bytes done in C or C++ (1 instruction per 16 bytes, as the allocator
// charges what the state allocates; LUA-10).
inline constexpr std::size_t kBytesPerInstruction = 16;
void chargeBytes(lua_State* L, std::size_t bytes);

// Replaces string.find / match / gmatch / gsub by the budgeted matcher (patterns.cpp, LUA-03).
void installPatterns(lua_State* L);

// Replaces the functions of the string, table, utf8 and base libraries whose work in C is not
// bounded by what they allocate by versions that charge it (budget.cpp, LUA-10).
void installBudgetedLibraries(lua_State* L);

// C++ memory a host function holds, counted against the state's memory cap with what Lua holds
// (LUA-12). Throws Error(Kind::OutOfMemory), with the state marked out of memory, when `bytes`
// more would pass the cap.
void reserveBytes(lua_State* L, std::size_t bytes);
void releaseBytes(lua_State* L, std::size_t bytes) noexcept;
// Bytes the state may still allocate (Lua's and the reservations together).
std::size_t memoryLeft(lua_State* L) noexcept;

// A reservation held while it lives: grow() reserves more (and charges it to the budget).
class Reservation {
public:
    explicit Reservation(lua_State* L) : m_L(L) {}
    Reservation(lua_State* L, std::size_t bytes) : m_L(L) { grow(bytes); }
    ~Reservation() { releaseBytes(m_L, m_bytes); }
    Reservation(const Reservation&) = delete;
    Reservation& operator=(const Reservation&) = delete;
    void grow(std::size_t bytes) {
        reserveBytes(m_L, bytes);
        m_bytes += bytes;
        chargeBytes(m_L, bytes);
    }
    // Reserves up to `total` bytes in all.
    void atLeast(std::size_t total) {
        if (total > m_bytes) {
            grow(total - m_bytes);
        }
    }
    std::size_t bytes() const noexcept { return m_bytes; }

private:
    lua_State* m_L;
    std::size_t m_bytes = 0;
};

// Read-only views and mdb.dict tables are proxies of a data table (convert.cpp).
enum class Proxy { None, ReadOnly, Dict };
// What the value at `index` is.
Proxy proxyKind(lua_State* L, int index);
// Pushes the data table of the proxy at `index` (the value itself when it is no proxy).
void pushProxyData(lua_State* L, int index);
// t[k] = v of an mdb.dict proxy at `index` with key and value at the top (popped): what an
// assignment does (the key's place in the order is recorded or dropped).
void dictAssign(lua_State* L, int index);

// The kind and key order luaToValue gives the table (or view) at `index`, without converting its
// values (mdb.text.repr walks the values itself): an array of `length` items, or a table with
// these keys in that order. Raises the conversion errors of luaToValue for the table's own keys.
struct TableShape {
    bool isTable = false;
    std::size_t length = 0;
    std::vector<std::string> keys;
};
TableShape tableShape(lua_State* L, int index, const char* what);

}  // namespace mdbridge::workflow::lua::detail
