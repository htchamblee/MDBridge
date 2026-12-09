#pragma once
// The Lua API of the step generators, version 1 (docs/specs/m7-plan.md 4.4): the `mdb` table a
// generator file sees beside string, table, math and utf8 (host.hpp), and the `ctx` object of each
// call. Values cross as core::Value (convert.hpp); numbers reach text only through mdb.text, which
// writes them as Python does (risk 1 of the plan).
//
//   mdb.api                      1 (kApiVersion; additions to version 1 keep it: mdb.ANY, ctx.consumers)
//   mdb.program, mdb.version     "MDBridge" and its version (generated files say "written by ...")
//   mdb.null, mdb.sorted_pairs   (host.hpp)
//   mdb.dict(init), mdb.list(t), mdb.tuple(...)   an insertion-ordered dict (Python's), an array,
//                                a tuple (written "(a, b)" by repr and helper texts)
//   mdb.issue(level, message, keys), mdb.file(name, content, role, description),
//   mdb.port(paths, kind, data)  the records check / generate / output_values return
//   mdb.error_message(e)         the message of an error raised by an mdb function (or e itself)
//   mdb.text                     format, repr, str, ascii, fortran_float, shell_quote, extra_lines,
//                                extra_flags, env_lines, script_header, require_file, strip, lstrip,
//                                rstrip, splitlines, split, lower, utf8.len, utf8.slice,
//                                mdbridge_lines(ctx) (the lines that set MDBRIDGE, D3 / D6);
//                                env_lines(s, separate) and script_header(title, ctx, s, script, notes,
//                                separate): a separately run script's conda lines only with
//                                MDATK_LOCAL unless s.conda_separate (MDATK 0.0.13; an addition to API 1)
//   mdb.helper(name, constants, call, doc, imports)   an embedded helper script (embed)
//   mdb.rna                      rna.py (workflow/rna.hpp)
//   mdb.chem                     chem/generator_api.hpp; files as ctx.existing handles; and
//                                parse_mutations (chem/mutate.hpp), parse_residue_name
//                                (io::parseResidueName, nil for other names), is_water(name) (whether
//                                `pdb prep` removes the residue name as water: chem::isPrepWater),
//                                protonated_cytidines(sequence, partner, pairing, triplex, third,
//                                chirality) (chem::protonatedCytidines: the CH a helix build writes)
//   mdb.read_text(handle)        a file's text (UTF-8, errors replaced, universal newlines)
//   mdb.hand_picked_path(path)   os.path.abspath(os.path.expanduser(path)), as the plan resolves
//                                hand-picked files (an existing-file step's path)
//   mdb.file_kinds               FILE_KINDS (core::fileKinds): ordered id -> {label, extensions}
//   mdb.selections.parse_residue_ranges, mdb.mg, mdb.amber, mdb.citations.has,
//   mdb.citations.helix_resources(pairing, triplex) (core::citations::helixResources; triplex nil: none)
//   mdb.restraints               pairs(model, s), window(s), disang(topology, pairs, window, offset):
//                                MDATK's restraint_pairs / restraint_window / helix_dist (restraints.hpp);
//                                pairs_file(pairs, s, source): the pairs file `mdbridge workflow
//                                restraints --pairs FILE` reads (restraints::pairsFileText; milestone 8 D7)
//   mdb.require(name)            the bundled module steps/<name>.lua (module = name), run once per
//                                state; its table is shared by every caller in the state
//   mdb.pubchem(id, timeout)     the program's PubChem lookup (LUA-18): only while the files are
//                                written (not ctx.preview), only when the step's own setting asks
//                                (CallOptions::pubchem: the step table's `pubchem_setting`, a
//                                setting of kind bool, is true), an id of digits or a short name,
//                                the timeout 1-60 s, kPubchemPerCall lookups per call and
//                                GeneratorLimits::pubchemLookups per plan operation
//
//   mdb.ANY                      "__any__", the key of a requirement's alternatives (MDATK 0.1.4's
//                                schema.ANY, core::kAnyRequirement): requires = {kind = "md",
//                                [mdb.ANY] = {{restart = {"auto", "new"}}, {ramp = true}}}
//
// ctx.consumers([port]) lists the steps the step's outputs (output `port`) feed, in the order of the plan's
// connections, each {node_id, label, tool, input, output, settings} (MDATK 0.1.4 StepContext.consumers; the
// settings normalised; a copy): a step can prepare its output for what reads it. None without a plan.
//
// ctx gives handles, never paths a generator could open (plan 4.4): ctx.existing(port) for the
// step's inputs; ctx.existing_path(path) only for a regular file under the plan directory that is not
// reached through a symbolic link (or junction) or ".." out of it (LUA-17), for every generator;
// ctx.path_kind(key) says "file", "directory" or
// "missing" for a setting of kind file of the step (resolved as hand-picked inputs are), nil for any
// other key.
//
// Errors of the mdb functions (MDATK's ValueError, PdbError, OSError ...) are raised as tables
// {type = "ValueError", message = "..."} whose tostring is the message, so a generator that catches
// one with pcall reads MDATK's message as it is (mdb.error_message); uncaught, the step's issue is
// "internal error while checking this step: <file>:<line>: <message>".

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "mdbridge/workflow/context.hpp"
#include "mdbridge/workflow/lua/host.hpp"

struct lua_State;

namespace mdbridge::workflow::lua {

// The version of the API this MDBridge provides (a generator file's `api`).
inline constexpr std::int64_t kApiVersion = 1;

// What the API needs from the program.
struct ApiServices {
    // mdb.pubchem: the SMILES of a PubChem compound (all digits: a CID, else a name) within the
    // timeout; throws std::exception with the message (io::DictionaryError of
    // app::fetchPubchemSmiles). Empty: mdb.pubchem raises "PubChem lookups need the mdbridge program
    // (this one was built without network access)".
    std::function<std::string(const std::string& id, double timeoutSeconds)> pubchem;
};

// Adds the API to `state` (its `mdb` table). Call once, before the generator file runs.
void installApi(State& state, ApiServices services = {});

// Lookups mdb.pubchem makes at most in one call (LUA-18); the timeout is clamped to this range.
inline constexpr int kPubchemPerCall = 8;
inline constexpr double kPubchemMinSeconds = 1.0;
inline constexpr double kPubchemMaxSeconds = 60.0;

// What a call may do beyond reading ctx (workflow::LuaStep fills it from the step's settings).
struct CallOptions {
    // The step's normalised settings and the keys of its settings of kind file and path settings
    // (ctx.path_kind); not owned, valid for the call.
    const core::Table* settings = nullptr;
    std::vector<std::string> fileSettings;
    // mdb.pubchem may look compounds up (the step's pubchem setting is on).
    bool pubchem = false;
    // A built-in step (trusted code): ctx.existing_path is not confined to the plan directory, so the
    // files its settings name are read wherever they are, as MDATK reads them (owner decision of
    // 2026-11-29, LUA-21); a user step's is (LUA-17).
    bool builtIn = false;
    // Lookups left for the plan operation (GeneratorLimits::pubchemLookups); nullptr: no limit
    // beyond kPubchemPerCall.
    std::atomic<int>* pubchemLeft = nullptr;
};

// The step context of the current call: while a CallContext lives, `ctx` objects pushed with
// push() read `context`; afterwards every ctx object of the call refuses to be used ("ctx is used
// after its call has returned"). Use inside State::protect, one at a time per state.
class CallContext {
public:
    CallContext(lua_State* L, const StepContext& context, CallOptions options = {});
    ~CallContext();
    CallContext(const CallContext&) = delete;
    CallContext& operator=(const CallContext&) = delete;

    // Pushes the ctx object.
    void push();

private:
    lua_State* m_L;
    void* m_data;  // the state's API data
};

// The text of an error value raised in Lua: an mdb error's message, a string, or its tostring.
std::string errorMessage(lua_State* L, int index);

}  // namespace mdbridge::workflow::lua
