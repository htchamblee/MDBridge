// string.find, string.match, string.gmatch and string.gsub of the sandbox (host_internal.hpp,
// DIFFERENCES LUA-03): Lua 5.4.9's pattern matching with its work counted against the instruction
// budget of the call.
//
// Lua matches patterns in C, where the count hook that enforces the instruction budget never runs,
// and its backtracking matcher can take exponential time: ("a"):rep(40):find(("a*"):rep(40) .. "b")
// would not end, and a plain find of a long needle in a long subject takes the product of their
// lengths. This file is a port of the pattern matcher of Lua 5.4.9's lstrlib.c (MIT licence,
// Copyright (C) 1994-2026 Lua.org, PUC-Rio; packaging/licenses/lua-LICENSE.txt) that behaves the same
// (results, captures, errors and their messages) with two changes: every step of the matcher (a call
// of match(), a character a repetition or %b looks at, a byte a plain search compares) is charged to
// the budget, so such a call ends with "the generator ran out of time"; and the character classes
// (%a, %d, %s ...) are ASCII's, as in the C locale, whatever locale the program runs in (lstrlib uses
// the C library's isalpha ..., which follow the process locale for bytes beyond ASCII).

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>

#include <lauxlib.h>
#include <lua.h>

#include "host_internal.hpp"

namespace mdbridge::workflow::lua::detail {

namespace {

constexpr int kMaxCalls = 200;    // MAXCCALLS: the recursion depth of match()
constexpr int kMaxCaptures = 32;  // LUA_MAXCAPTURES
constexpr char kEsc = '%';
constexpr const char* kSpecials = "^$*+?.([%-";
constexpr std::ptrdiff_t kCapUnfinished = -1;
constexpr std::ptrdiff_t kCapPosition = -2;
// steps counted locally before they are charged to the budget (so the budget check stays cheap)
constexpr std::uint64_t kChargeEvery = 4096;

unsigned char uchar(char c) {
    return static_cast<unsigned char>(c);
}

// --- ASCII character classes (the C locale) ---------------------------------------------------------

bool isUpper(int c) { return c >= 'A' && c <= 'Z'; }
bool isLower(int c) { return c >= 'a' && c <= 'z'; }
bool isAlpha(int c) { return isUpper(c) || isLower(c); }
bool isDigit(int c) { return c >= '0' && c <= '9'; }
bool isAlnum(int c) { return isAlpha(c) || isDigit(c); }
bool isSpace(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
bool isCntrl(int c) { return (c >= 0 && c < 32) || c == 127; }
bool isGraph(int c) { return c > 32 && c < 127; }
bool isPunct(int c) { return isGraph(c) && !isAlnum(c); }
bool isXdigit(int c) { return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
int toLower(int c) { return isUpper(c) ? c - 'A' + 'a' : c; }

struct MatchState {
    const char* srcInit = nullptr;
    const char* srcEnd = nullptr;
    const char* pEnd = nullptr;
    lua_State* L = nullptr;
    int matchdepth = 0;
    unsigned char level = 0;
    struct {
        const char* init;
        std::ptrdiff_t len;
    } capture[kMaxCaptures];
    std::uint64_t steps = 0;  // not yet charged

    void step(std::uint64_t n = 1) {
        steps += n;
        if (steps >= kChargeEvery) {
            const std::uint64_t charged = steps;
            steps = 0;
            chargeInstructions(L, charged);
        }
    }
    void flush() {
        if (steps != 0) {
            const std::uint64_t charged = steps;
            steps = 0;
            chargeInstructions(L, charged);
        }
    }
};

const char* match(MatchState* ms, const char* s, const char* p);

int checkCapture(MatchState* ms, int l) {
    l -= '1';
    if (l < 0 || l >= ms->level || ms->capture[l].len == kCapUnfinished) {
        return luaL_error(ms->L, "invalid capture index %%%d", l + 1);
    }
    return l;
}

int captureToClose(MatchState* ms) {
    int level = ms->level;
    for (level--; level >= 0; level--) {
        if (ms->capture[level].len == kCapUnfinished) {
            return level;
        }
    }
    return luaL_error(ms->L, "invalid pattern capture");
}

const char* classEnd(MatchState* ms, const char* p) {
    switch (*p++) {
        case kEsc:
            if (p == ms->pEnd) {
                luaL_error(ms->L, "malformed pattern (ends with '%%')");
            }
            return p + 1;
        case '[':
            if (*p == '^') {
                p++;
            }
            do {  // look for a ']'
                if (p == ms->pEnd) {
                    luaL_error(ms->L, "malformed pattern (missing ']')");
                }
                if (*(p++) == kEsc && p < ms->pEnd) {
                    p++;  // skip escapes (e.g. '%]')
                }
            } while (*p != ']');
            return p + 1;
        default:
            return p;
    }
}

bool matchClass(int c, int cl) {
    bool res = false;
    switch (toLower(cl)) {
        case 'a': res = isAlpha(c); break;
        case 'c': res = isCntrl(c); break;
        case 'd': res = isDigit(c); break;
        case 'g': res = isGraph(c); break;
        case 'l': res = isLower(c); break;
        case 'p': res = isPunct(c); break;
        case 's': res = isSpace(c); break;
        case 'u': res = isUpper(c); break;
        case 'w': res = isAlnum(c); break;
        case 'x': res = isXdigit(c); break;
        case 'z': res = c == 0; break;  // deprecated option
        default: return cl == c;
    }
    return isLower(cl) ? res : !res;
}

bool matchBracketClass(MatchState* ms, int c, const char* p, const char* ec) {
    bool sig = true;
    if (*(p + 1) == '^') {
        sig = false;
        p++;  // skip the '^'
    }
    while (++p < ec) {
        ms->step();
        if (*p == kEsc) {
            p++;
            if (matchClass(c, uchar(*p))) {
                return sig;
            }
        } else if (*(p + 1) == '-' && p + 2 < ec) {
            p += 2;
            if (uchar(*(p - 2)) <= c && c <= uchar(*p)) {
                return sig;
            }
        } else if (uchar(*p) == c) {
            return sig;
        }
    }
    return !sig;
}

bool singleMatch(MatchState* ms, const char* s, const char* p, const char* ep) {
    ms->step();
    if (s >= ms->srcEnd) {
        return false;
    }
    const int c = uchar(*s);
    switch (*p) {
        case '.': return true;  // matches any char
        case kEsc: return matchClass(c, uchar(*(p + 1)));
        case '[': return matchBracketClass(ms, c, p, ep - 1);
        default: return uchar(*p) == c;
    }
}

const char* matchBalance(MatchState* ms, const char* s, const char* p) {
    if (p >= ms->pEnd - 1) {
        luaL_error(ms->L, "malformed pattern (missing arguments to '%%b')");
    }
    if (s >= ms->srcEnd || *s != *p) {  // (lstrlib reads the '\0' after the subject here)
        return nullptr;
    }
    const char b = *p;
    const char e = *(p + 1);
    int cont = 1;
    while (++s < ms->srcEnd) {
        ms->step();
        if (*s == e) {
            if (--cont == 0) {
                return s + 1;
            }
        } else if (*s == b) {
            cont++;
        }
    }
    return nullptr;  // the string ends out of balance
}

const char* maxExpand(MatchState* ms, const char* s, const char* p, const char* ep) {
    std::ptrdiff_t i = 0;  // counts the maximum expansion of the item
    while (singleMatch(ms, s + i, p, ep)) {
        i++;
    }
    while (i >= 0) {  // keeps trying to match with the maximum repetitions
        const char* res = match(ms, s + i, ep + 1);
        if (res != nullptr) {
            return res;
        }
        i--;
    }
    return nullptr;
}

const char* minExpand(MatchState* ms, const char* s, const char* p, const char* ep) {
    for (;;) {
        const char* res = match(ms, s, ep + 1);
        if (res != nullptr) {
            return res;
        }
        if (singleMatch(ms, s, p, ep)) {
            s++;  // try with one more repetition
        } else {
            return nullptr;
        }
    }
}

const char* startCapture(MatchState* ms, const char* s, const char* p, std::ptrdiff_t what) {
    const int level = ms->level;
    if (level >= kMaxCaptures) {
        luaL_error(ms->L, "too many captures");
    }
    ms->capture[level].init = s;
    ms->capture[level].len = what;
    ms->level = static_cast<unsigned char>(level + 1);
    const char* res = match(ms, s, p);
    if (res == nullptr) {
        ms->level--;  // undo the capture
    }
    return res;
}

const char* endCapture(MatchState* ms, const char* s, const char* p) {
    const int l = captureToClose(ms);
    ms->capture[l].len = s - ms->capture[l].init;  // close the capture
    const char* res = match(ms, s, p);
    if (res == nullptr) {
        ms->capture[l].len = kCapUnfinished;  // undo the capture
    }
    return res;
}

const char* matchCapture(MatchState* ms, const char* s, int l) {
    l = checkCapture(ms, l);
    // a position capture's length is CAP_POSITION, (size_t)-2 here: never enough subject left, so
    // no match, as Lua 5.4.9 gives (LUA-19: it is checked before the comparison is charged)
    const auto len = static_cast<std::size_t>(ms->capture[l].len);
    if (static_cast<std::size_t>(ms->srcEnd - s) < len) {
        return nullptr;
    }
    ms->step(len / 16);
    if (std::memcmp(ms->capture[l].init, s, len) == 0) {
        return s + len;
    }
    return nullptr;
}

const char* match(MatchState* ms, const char* s, const char* p) {
    if (ms->matchdepth-- == 0) {
        luaL_error(ms->L, "pattern too complex");
    }
    for (;;) {  // the loop replaces lstrlib's "goto init" (tail calls)
        ms->step();
        if (p == ms->pEnd) {
            break;
        }
        bool dflt = false;
        bool again = false;
        switch (*p) {
            case '(':  // start capture
                if (*(p + 1) == ')') {
                    s = startCapture(ms, s, p + 2, kCapPosition);
                } else {
                    s = startCapture(ms, s, p + 1, kCapUnfinished);
                }
                break;
            case ')':  // end capture
                s = endCapture(ms, s, p + 1);
                break;
            case '$':
                if (p + 1 != ms->pEnd) {  // not the last character of the pattern
                    dflt = true;
                    break;
                }
                s = s == ms->srcEnd ? s : nullptr;  // the end of the string
                break;
            case kEsc:
                switch (*(p + 1)) {
                    case 'b':  // balanced string
                        s = matchBalance(ms, s, p + 2);
                        if (s != nullptr) {
                            p += 4;
                            again = true;
                        }
                        break;
                    case 'f': {  // frontier
                        p += 2;
                        if (*p != '[') {
                            luaL_error(ms->L, "missing '[' after '%%f' in pattern");
                        }
                        const char* ep = classEnd(ms, p);
                        const char previous = s == ms->srcInit ? '\0' : *(s - 1);
                        const char current = s < ms->srcEnd ? *s : '\0';
                        if (!matchBracketClass(ms, uchar(previous), p, ep - 1) &&
                            matchBracketClass(ms, uchar(current), p, ep - 1)) {
                            p = ep;
                            again = true;
                            break;
                        }
                        s = nullptr;
                        break;
                    }
                    case '0': case '1': case '2': case '3': case '4':
                    case '5': case '6': case '7': case '8': case '9':  // capture results (%0-%9)
                        s = matchCapture(ms, s, uchar(*(p + 1)));
                        if (s != nullptr) {
                            p += 2;
                            again = true;
                        }
                        break;
                    default:
                        dflt = true;
                        break;
                }
                break;
            default:
                dflt = true;
                break;
        }
        if (dflt) {  // a pattern class plus an optional suffix
            const char* ep = classEnd(ms, p);
            if (!singleMatch(ms, s, p, ep)) {
                if (*ep == '*' || *ep == '?' || *ep == '-') {  // accept empty
                    p = ep + 1;
                    again = true;
                } else {  // '+' or no suffix
                    s = nullptr;
                }
            } else {  // matched once
                switch (*ep) {
                    case '?': {
                        const char* res = match(ms, s + 1, ep + 1);
                        if (res != nullptr) {
                            s = res;
                        } else {
                            p = ep + 1;
                            again = true;
                        }
                        break;
                    }
                    case '+':  // 1 or more repetitions
                        s++;
                        s = maxExpand(ms, s, p, ep);
                        break;
                    case '*':  // 0 or more repetitions
                        s = maxExpand(ms, s, p, ep);
                        break;
                    case '-':  // 0 or more repetitions (minimum)
                        s = minExpand(ms, s, p, ep);
                        break;
                    default:  // no suffix
                        s++;
                        p = ep;
                        again = true;
                        break;
                }
            }
        }
        if (!again) {
            break;
        }
    }
    ms->matchdepth++;
    return s;
}

// lmemfind, with the bytes it compares counted
const char* memFind(MatchState* ms, const char* s1, std::size_t l1, const char* s2, std::size_t l2) {
    if (l2 == 0) {
        return s1;  // empty strings are everywhere
    }
    if (l2 > l1) {
        return nullptr;
    }
    l2--;  // the first character is checked by memchr
    l1 = l1 - l2;
    const char* init = nullptr;
    while (l1 > 0 && (init = static_cast<const char*>(std::memchr(s1, *s2, l1))) != nullptr) {
        init++;
        std::size_t same = 0;
        while (same < l2 && init[same] == s2[1 + same]) {
            ++same;
        }
        ms->step(1 + same / 8);
        if (same == l2) {
            return init - 1;
        }
        l1 -= static_cast<std::size_t>(init - s1);
        s1 = init;
    }
    return nullptr;
}

std::size_t getOneCapture(MatchState* ms, int i, const char* s, const char* e, const char** cap) {
    if (i >= ms->level) {
        if (i != 0) {
            luaL_error(ms->L, "invalid capture index %%%d", i + 1);
        }
        *cap = s;
        return static_cast<std::size_t>(e - s);
    }
    const std::ptrdiff_t capl = ms->capture[i].len;
    *cap = ms->capture[i].init;
    if (capl == kCapUnfinished) {
        luaL_error(ms->L, "unfinished capture");
    } else if (capl == kCapPosition) {
        lua_pushinteger(ms->L, (ms->capture[i].init - ms->srcInit) + 1);
    }
    return static_cast<std::size_t>(capl);
}

void pushOneCapture(MatchState* ms, int i, const char* s, const char* e) {
    const char* cap = nullptr;
    const std::size_t l = getOneCapture(ms, i, s, e, &cap);
    if (l != static_cast<std::size_t>(kCapPosition)) {
        lua_pushlstring(ms->L, cap, l);
    }
}

int pushCaptures(MatchState* ms, const char* s, const char* e) {
    const int levels = (ms->level == 0 && s != nullptr) ? 1 : ms->level;
    luaL_checkstack(ms->L, levels, "too many captures");
    for (int i = 0; i < levels; i++) {
        pushOneCapture(ms, i, s, e);
    }
    return levels;
}

bool noSpecials(const char* p, std::size_t l) {
    std::size_t upto = 0;
    do {
        if (std::strpbrk(p + upto, kSpecials) != nullptr) {
            return false;
        }
        upto += std::strlen(p + upto) + 1;  // there may be more after a '\0'
    } while (upto <= l);
    return true;
}

void prepState(MatchState* ms, lua_State* L, const char* s, std::size_t ls, const char* p, std::size_t lp) {
    ms->L = L;
    ms->srcInit = s;
    ms->srcEnd = s + ls;
    ms->pEnd = p + lp;
}

void reprepState(MatchState* ms) {
    ms->matchdepth = kMaxCalls;
    ms->level = 0;
}

std::size_t posrelatI(lua_Integer pos, std::size_t len) {
    if (pos > 0) {
        return static_cast<std::size_t>(pos);
    }
    if (pos == 0) {
        return 1;
    }
    if (pos < -static_cast<lua_Integer>(len)) {
        return 1;
    }
    return len + static_cast<std::size_t>(pos) + 1;
}

int findAux(lua_State* L, bool find) {
    std::size_t ls = 0;
    std::size_t lp = 0;
    const char* s = luaL_checklstring(L, 1, &ls);
    const char* p = luaL_checklstring(L, 2, &lp);
    const std::size_t init = posrelatI(luaL_optinteger(L, 3, 1), ls) - 1;
    if (init > ls) {  // start after the string's end
        luaL_pushfail(L);
        return 1;
    }
    MatchState ms;
    prepState(&ms, L, s, ls, p, lp);
    if (find && (lua_toboolean(L, 4) != 0 || noSpecials(p, lp))) {  // a plain search
        const char* s2 = memFind(&ms, s + init, ls - init, p, lp);
        ms.flush();
        if (s2 != nullptr) {
            lua_pushinteger(L, (s2 - s) + 1);
            lua_pushinteger(L, static_cast<lua_Integer>((s2 - s) + static_cast<std::ptrdiff_t>(lp)));
            return 2;
        }
    } else {
        const char* s1 = s + init;
        const bool anchor = *p == '^';
        if (anchor) {
            p++;
            lp--;
        }
        prepState(&ms, L, s, ls, p, lp);
        do {
            reprepState(&ms);
            const char* res = match(&ms, s1, p);
            if (res != nullptr) {
                ms.flush();
                if (find) {
                    lua_pushinteger(L, (s1 - s) + 1);  // start
                    lua_pushinteger(L, res - s);       // end
                    return pushCaptures(&ms, nullptr, nullptr) + 2;
                }
                return pushCaptures(&ms, s1, res);
            }
        } while (s1++ < ms.srcEnd && !anchor);
        ms.flush();
    }
    luaL_pushfail(L);
    return 1;
}

int find(lua_State* L) {
    return findAux(L, true);
}

int matchFunction(lua_State* L) {
    return findAux(L, false);
}

struct GMatchState {
    const char* src = nullptr;
    const char* p = nullptr;
    const char* lastmatch = nullptr;
    MatchState ms;
};

int gmatchAux(lua_State* L) {
    auto* gm = static_cast<GMatchState*>(lua_touserdata(L, lua_upvalueindex(3)));
    gm->ms.L = L;
    for (const char* src = gm->src; src <= gm->ms.srcEnd; src++) {
        reprepState(&gm->ms);
        const char* e = match(&gm->ms, src, gm->p);
        if (e != nullptr && e != gm->lastmatch) {
            gm->src = gm->lastmatch = e;
            gm->ms.flush();
            return pushCaptures(&gm->ms, src, e);
        }
    }
    gm->ms.flush();
    return 0;
}

int gmatch(lua_State* L) {
    std::size_t ls = 0;
    std::size_t lp = 0;
    const char* s = luaL_checklstring(L, 1, &ls);
    const char* p = luaL_checklstring(L, 2, &lp);
    std::size_t init = posrelatI(luaL_optinteger(L, 3, 1), ls) - 1;
    lua_settop(L, 2);  // keep the strings on the closure so that they are not collected
    void* block = lua_newuserdatauv(L, sizeof(GMatchState), 0);
    auto* gm = new (block) GMatchState();  // trivially destructible: no finalizer needed
    if (init > ls) {
        init = ls + 1;  // avoid overflows in 's + init'
    }
    prepState(&gm->ms, L, s, ls, p, lp);
    gm->src = s + init;
    gm->p = p;
    gm->lastmatch = nullptr;
    lua_pushcclosure(L, gmatchAux, 3);
    return 1;
}

void addS(MatchState* ms, luaL_Buffer* b, const char* s, const char* e) {
    std::size_t l = 0;
    lua_State* L = ms->L;
    const char* news = lua_tolstring(L, 3, &l);
    const char* p = nullptr;
    ms->step(l / 16);
    while ((p = static_cast<const char*>(std::memchr(news, kEsc, l))) != nullptr) {
        luaL_addlstring(b, news, static_cast<std::size_t>(p - news));
        p++;  // skip ESC
        if (*p == kEsc) {  // '%%'
            luaL_addchar(b, *p);
        } else if (*p == '0') {  // '%0'
            luaL_addlstring(b, s, static_cast<std::size_t>(e - s));
        } else if (isDigit(uchar(*p))) {  // '%n'
            const char* cap = nullptr;
            const std::size_t resl = getOneCapture(ms, *p - '1', s, e, &cap);
            if (resl == static_cast<std::size_t>(kCapPosition)) {
                luaL_addvalue(b);  // add the position to the result
            } else {
                luaL_addlstring(b, cap, resl);
            }
        } else {
            luaL_error(L, "invalid use of '%c' in replacement string", kEsc);
        }
        l -= static_cast<std::size_t>(p + 1 - news);
        news = p + 1;
    }
    luaL_addlstring(b, news, l);
}

bool addValue(MatchState* ms, luaL_Buffer* b, const char* s, const char* e, int tr) {
    lua_State* L = ms->L;
    switch (tr) {
        case LUA_TFUNCTION: {
            ms->flush();
            lua_pushvalue(L, 3);
            const int n = pushCaptures(ms, s, e);
            lua_call(L, n, 1);
            break;
        }
        case LUA_TTABLE:
            pushOneCapture(ms, 0, s, e);
            lua_gettable(L, 3);
            break;
        default:  // LUA_TNUMBER or LUA_TSTRING
            addS(ms, b, s, e);
            return true;
    }
    if (lua_toboolean(L, -1) == 0) {  // nil or false: keep the original text
        lua_pop(L, 1);
        luaL_addlstring(b, s, static_cast<std::size_t>(e - s));
        return false;
    }
    if (lua_isstring(L, -1) == 0) {
        luaL_error(L, "invalid replacement value (a %s)", luaL_typename(L, -1));
    }
    luaL_addvalue(b);
    return true;
}

int gsub(lua_State* L) {
    std::size_t srcl = 0;
    std::size_t lp = 0;
    const char* src = luaL_checklstring(L, 1, &srcl);
    const char* p = luaL_checklstring(L, 2, &lp);
    const char* lastmatch = nullptr;
    const int tr = lua_type(L, 3);
    const lua_Integer maxS = luaL_optinteger(L, 4, static_cast<lua_Integer>(srcl) + 1);
    const bool anchor = *p == '^';
    lua_Integer n = 0;
    bool changed = false;
    MatchState ms;
    luaL_Buffer b;
    luaL_argexpected(L, tr == LUA_TNUMBER || tr == LUA_TSTRING || tr == LUA_TFUNCTION || tr == LUA_TTABLE, 3,
                     "string/function/table");
    luaL_buffinit(L, &b);
    if (anchor) {
        p++;
        lp--;
    }
    prepState(&ms, L, src, srcl, p, lp);
    while (n < maxS) {
        reprepState(&ms);
        const char* e = match(&ms, src, p);
        if (e != nullptr && e != lastmatch) {  // a match
            n++;
            changed = addValue(&ms, &b, src, e, tr) || changed;
            src = lastmatch = e;
        } else if (src < ms.srcEnd) {  // otherwise skip one character
            luaL_addchar(&b, *src++);
        } else {
            break;  // the end of the subject
        }
        if (anchor) {
            break;
        }
    }
    ms.flush();
    if (!changed) {
        lua_pushvalue(L, 1);  // the original string
    } else {
        luaL_addlstring(&b, src, static_cast<std::size_t>(ms.srcEnd - src));
        luaL_pushresult(&b);
    }
    lua_pushinteger(L, n);
    return 2;
}

}  // namespace

void installPatterns(lua_State* L) {
    lua_getglobal(L, "string");
    lua_pushcfunction(L, find);
    lua_setfield(L, -2, "find");
    lua_pushcfunction(L, matchFunction);
    lua_setfield(L, -2, "match");
    lua_pushcfunction(L, gmatch);
    lua_setfield(L, -2, "gmatch");
    lua_pushcfunction(L, gsub);
    lua_setfield(L, -2, "gsub");
    lua_pop(L, 1);
}

}  // namespace mdbridge::workflow::lua::detail
