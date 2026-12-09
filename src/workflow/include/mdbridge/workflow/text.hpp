#pragma once
// Text as MDATK's script generators write it (docs/specs/m7-plan.md 4.4, risk 1): Python's format
// specs, repr and str of values, and the shell helpers of mdatk/workflows/base.py. The Lua API
// (mdb.text) and the C++ commands (`workflow restraints`) use these, so that no number reaches a
// generated file through Lua's tostring or string.format, whose output differs from Python's.

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "mdbridge/core/value.hpp"

namespace mdbridge::workflow::text {

// A format spec or value Python refuses: ValueError and TypeError of format(), with Python's message
// ("Unknown format code 'd' for object of type 'float'", "Format specifier missing precision",
// "unsupported format string passed to NoneType.__format__", ...).
class FormatError : public std::invalid_argument {
public:
    using std::invalid_argument::invalid_argument;
};

// Python's format(value, spec) for the values a core::Value holds: Int as int, Float as float, Bool as
// bool (str() for an empty spec, an int otherwise), String as str, Null as None, Array and Table as
// list and dict (an empty spec only: their repr). The whole format-spec mini-language of Python 3.13:
// [[fill]align][sign][z][#][0][width][,|_][.precision][type] with the types b c d o x X n (int),
// e E f F g G n % (float; an int is converted), s (str) and none; fill and width in code points.
// Floats are correctly rounded (std::to_chars), as Python's are. Throws FormatError.
std::string format(const core::Value& value, std::string_view spec);

// A replacement field after its name, as in an f-string: an optional conversion "!r", "!s" or "!a"
// (repr, str, ascii), then an optional ":" and a format spec; a field without "!" is a format spec
// with or without the leading ":". formatField(v, "!r") == repr, formatField(v, "02d") ==
// format(v, "02d"), formatField(v, "!r:>8") formats repr(v). Throws FormatError.
std::string formatField(const core::Value& value, std::string_view field);

// str(value) (core::pythonStr) and repr(value) (core::pythonRepr), for symmetry.
std::string str(const core::Value& value);
std::string repr(const core::Value& value);

// base.py fortran_float: a number as hand-written Amber input has it (10.0, 0.002, 1.0e-6): "0.0" for
// zero, repr in [1e-4, 1e7) (from "%.6f" without trailing zeros when repr has an exponent), else the
// mantissa of "%.6e" without trailing zeros and the exponent as a plain integer. MDATK raised "not
// enough values to unpack" for NaN and infinity; this throws FormatError("fortran_float: expected a
// finite number, got nan") instead (DIFFERENCES LUA-09).
std::string fortranFloat(double x);

// base.py shell_quote: the text unchanged when it is not empty and every character is alphanumeric
// (str.isalnum, Unicode) or one of @%+=:,./-_, else in single quotes with ' written as '"'"'.
std::string shellQuote(std::string_view text);

// base.py extra_lines: the lines (str.splitlines) that are not blank, right-stripped.
std::vector<std::string> extraLines(std::string_view text);

// base.py extra_flags: per line, the text before the first '#' at the start of the line or after
// white space, stripped; lines left empty are dropped.
std::vector<std::string> extraFlags(std::string_view text);

// base.py env_lines: `eval "$(conda shell.bash hook)"` and `conda activate <env>` when the conda
// environment is not blank, then the setup commands' non-blank lines, right-stripped. In a separately
// run script (`separate`; MDATK 0.0.13, WG-45) the two conda lines run only when MDBridge (or MDATK) runs
// it here, inside `if [ -n "${MDATK_LOCAL:-}" ]; then ... fi` after a comment that says so, unless
// `condaSeparate` (the step's 'Conda in the separate script on a cluster too').
std::vector<std::string> envLines(std::string_view condaEnv, std::string_view envSetup, bool separate = false,
                                  bool condaSeparate = false);

// The variable MDBridge sets to 1 for every script it runs (MDATK's LOCAL_VAR, kept by name: m9-plan
// section 3 item 7); a cluster job has not got it.
inline constexpr std::string_view kLocalVariable = "MDATK_LOCAL";

// The names in a script header (base.py script_header).
struct HeaderNames {
    std::string project;    // ctx.project (sanitised)
    std::int64_t step = 0;  // ctx.step
    std::string today;      // the date of the header, YYYY-MM-DD (the plan's clock, not the system's)
};

// base.py script_header with MDBridge's name and version (owner decision D11): "#!/bin/bash",
// "# <title>", "# Project <project>, step <NN> - written by MDBridge <version> on <today>.",
// "# MDBridge only writes this script; review it, then run it with: bash <script>", "# <note>" per
// note, "", "set -eo pipefail", `cd "$(dirname "$0")"`, "", and "# Environment" + envLines + "" when
// there are environment lines.
// `separate` and `condaSeparate` as for envLines (a separately run script's header, MDATK 0.0.13).
std::vector<std::string> scriptHeader(std::string_view title, const HeaderNames& names, std::string_view condaEnv,
                                      std::string_view envSetup, std::string_view script,
                                      std::span<const std::string> notes = {}, bool separate = false,
                                      bool condaSeparate = false);

// base.py require_file: [ -s "<path>" ] || { echo "ERROR: <what> did not write <path>" >&2; exit 1; }
std::string requireFile(std::string_view path, std::string_view what);

// ---- how scripts start MDBridge (owner decisions D3 and D6) -------------------------------------------

// The program name scripts use for MDBridge when it is not an AppImage: "mdbridge", found on PATH.
inline constexpr std::string_view kMdbridgeOnPath = "mdbridge";

// The lines a script that runs MDBridge carries after its header (and environment lines), with
// `program` the StepContext::mdbridge of the plan: for "mdbridge"
//   # MDBridge: the mdbridge program on PATH, unless MDBRIDGE names another
//   MDBRIDGE="${MDBRIDGE:-mdbridge}"
// and for an AppImage's path (D6)
//   # MDBridge: the AppImage that wrote this script, unless MDBRIDGE names another
//   MDBRIDGE="${MDBRIDGE:-/path/to/MDBridge.AppImage}"
// then the version check of owner decision D3 (DIFFERENCES WG-30)
//   MDBRIDGE_VERSION="$("$MDBRIDGE" --version)" || { echo "ERROR: MDBridge cannot be run ..." >&2; exit 1; }
//   echo "$MDBRIDGE_VERSION"
//   case "$MDBRIDGE_VERSION" in "mdbridge <version> "*) ;; *) echo "WARNING: this script was written by ..." >&2 ;; esac
// and "". A path with characters other than those shellQuote leaves alone is assigned in quotes
// instead, [ -n "${MDBRIDGE:-}" ] || MDBRIDGE='/my apps/MDBridge.AppImage', so that the shell reads
// any path back as itself.
std::vector<std::string> mdbridgeLines(std::string_view program);

// ---- embedded helper scripts (scripts/__init__.py embed; src/workflow/helpers, owner decision D4) ----

// The helper names (the tags of the files the steps write): convert, cp-lib, helix, posre, prep,
// tip4p2005.
std::vector<std::string_view> helperNames();
// The body of helper `name` as tools/extract_workflow_helpers.py stored it (src/workflow/helpers;
// checked against helpers.sha256 when MDBridge is configured). Throws std::out_of_range for an
// unknown name.
std::string_view helperBody(std::string_view name);

// embed's layout around a body: "#!/usr/bin/env python3", '"""<doc stripped>', '"""', "", the import
// lines, the body's lines, "", "", "# --- settings written by MDBridge ---" (D11), the constant lines
// (each "NAME = <repr>", given ready), "", "", 'if __name__ == "__main__":', "    sys.exit(<call>)",
// joined with "\n" and ending with "\n".
std::string embed(std::string_view body, std::span<const std::string> constantLines, std::string_view call,
                  std::string_view doc, std::span<const std::string> imports = {});

// ---- code points (Python's len and slices of a str) ----------------------------------------------

// len(text) in code points; a byte that is not part of valid UTF-8 counts as one.
std::size_t length(std::string_view text);
// text[start:stop] with Python's slice rules (negative indices from the end, clamped); `hasStart` /
// `hasStop` false for an omitted bound.
std::string slice(std::string_view text, std::int64_t start, bool hasStart, std::int64_t stop, bool hasStop);
// str.lstrip(), str.split() without arguments (runs of Unicode white space).
std::string lstrip(std::string_view text);
std::vector<std::string> split(std::string_view text);

}  // namespace mdbridge::workflow::text
