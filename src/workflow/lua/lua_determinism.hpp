#pragma once
// Included before third_party/lua/src/lvm.c and ltablib.c (src/workflow/lua/CMakeLists.txt:
// -include / /FI), so that the vendored files stay unmodified (DIFFERENCES LUA-15):
//
// - lvm.c compares strings (`<`, `<=`, the default order of table.sort) with strcoll, which
//   follows the program's LC_COLLATE: the window sets the locale from the environment, so a
//   generator could sort names differently on two machines. With strcmp the order is the bytes'
//   (the "C" locale's), everywhere. string.h is included first, so that its declaration of
//   strcoll is not renamed.
// - ltablib.c takes a "random" pivot from clock() and time() after an unbalanced partition of
//   table.sort, unless l_randomizePivot is defined (Lua's own hook): ~0 is the value its comment
//   recommends. (The sandbox replaces table.sort by budget.cpp's port, which does the same; this
//   keeps the vendored copy deterministic as well.)

#include <string.h>

#define strcoll(a, b) strcmp((a), (b))
#define l_randomizePivot() (~0u)
