-- The planner step of the starting-structure builder: an ideal A-form helix (D or L; Watson-Crick,
-- reverse Watson-Crick, Hoogsteen, reverse Hoogsteen and Hoogsteen/Hoogsteen pairings, pyrimidine and
-- purine triplexes), base mutations with compensatory partners, or a rigid-body fit into a density
-- map. MDATK v0.0.4.1's mdatk/workflows/buildstep.py (MDATK's own code, ported to the Lua API of
-- docs/specs/m7-plan.md 4.4); the schema is core's (owner decision D2), the sequence checks are
-- MDBridge's builder (chem/helix.hpp, milestone 6, with its fixes CH-16 ... CH-22).
--
-- MDBridge's differences (docs/DIFFERENCES.md; the MDATK version whose design they follow):
--   WG-18 / D6 the script runs MDBridge, "$MDBRIDGE" build ..., with MDBRIDGE set after the header to
--         `mdbridge` on PATH, or to the AppImage that wrote the plan (ctx.mdbridge); a Python setting
--         other than python3 keeps MDATK's "<python> -m mdatk build ..." (MDATK chose by the
--         environment of the writing program: $APPIMAGE and a frozen build)
--   TERM-05 an empty Python setting is allowed and runs MDBridge's own builder, as python3 (MDATK refused it:
--         "give the Python interpreter")

local T = mdb.text
local C = mdb.chem
local strip = T.strip

local TAG = "build"
local MDBRIDGE_WORD = '"$MDBRIDGE"'

local PDB_IN = { name = "pdb", label = "Model (PDB)", kinds = { "pdb" }, tooltip = "The structure to mutate or to fit." }
local MAP_IN = { name = "map", label = "Density map", kinds = { "map" }, tooltip = "MRC / CCP4 map for the rigid-body fit." }
local PDB_OUT = { name = "pdb", label = "Structure (PDB)", kinds = { "pdb" } }
local SECSTRUCT_OUT = { name = "secstruct", label = "Secondary structure", kinds = { "secstruct" },
    tooltip = "Duplex pairs of the ideal helix (Watson-Crick and G·U, antiparallel only), e.g. for helix restraints." }

local function append(list, items)
    for _, item in ipairs(items) do
        list[#list + 1] = item
    end
    return list
end

local function replace(text, old, new)
    local out, from = {}, 1
    while true do
        local i, j = string.find(text, old, from, true)
        if i == nil then
            out[#out + 1] = string.sub(text, from)
            return table.concat(out)
        end
        out[#out + 1] = string.sub(text, from, i - 1)
        out[#out + 1] = new
        from = j + 1
    end
end

-- str.split(","): the parts between commas, empty ones included
local function split_commas(text)
    local out, from = {}, 1
    while true do
        local i = string.find(text, ",", from, true)
        if i == nil then
            out[#out + 1] = string.sub(text, from)
            return out
        end
        out[#out + 1] = string.sub(text, from, i - 1)
        from = i + 1
    end
end

-- f(...), or nil and the message of an error of one of the Python classes `types` it raised
local function attempt(types, f, ...)
    local ok, result = pcall(f, ...)
    if ok then
        return result
    end
    if type(result) == "table" then
        for _, name in ipairs(types) do
            if result.type == name then
                return nil, mdb.error_message(result)
            end
        end
    end
    error(result, 0)
end

local PDB_ERRORS = { "PDBError", "BuildError" }

-- ---- the settings -------------------------------------------------------------------------------------

local function pairing_of(s)
    return s.pairing ~= nil and s.pairing or "wc"
end

-- the triplex motif, or nil
local function triplex_of(s)
    local triplex = s.triplex
    if pairing_of(s) == "wc" and triplex ~= nil and triplex ~= mdb.null and triplex ~= "" and triplex ~= "none" and
        s.partner_mode ~= "none" then
        return triplex
    end
    return nil
end

local function partner_of(s)
    return s.partner_mode == "explicit" and s.partner or s.partner_mode
end

local function third_of(s)
    return s.third_mode == "explicit" and s.third or "auto"
end

-- the pairing the builder uses (a single strand: Watson-Crick)
local function used_pairing(s)
    return s.partner_mode ~= "none" and s.pairing or "wc"
end

local function out_tag(s)
    return ({ helix = "helix", mutate = "mutant", fit = "fitted" })[s.mode]
end

-- D6: the default Python setting (python3, or empty: TERM-05) runs MDBridge itself
local function runs_mdbridge(s)
    local py = strip(s.python)
    return py == "" or py == "python3"
end

-- the secondary structure of a Watson-Crick helix duplex (both strands, Watson-Crick and G·U pairs
-- bracketed, a triplex's third strand unpaired); nil for the other pairings, whose geometry the helix
-- restraints do not describe
local function ss_model(s)
    if s.mode ~= "helix" or pairing_of(s) ~= "wc" then
        return nil
    end
    local resolved = attempt({ "BuildError" }, C.resolve_partner, s.sequence, partner_of(s))
    if resolved == nil then
        return nil
    end
    local seq, other = resolved.sequence, resolved.partner
    local third = ""
    if triplex_of(s) ~= nil then
        local t = attempt({ "BuildError" }, C.resolve_third, seq, third_of(s), triplex_of(s))
        if t == nil then
            return nil
        end
        third = t.sequence
    end
    if other == mdb.null or other == nil then
        return nil
    end
    local kinds = C.pair_types(seq, other)
    local first, second = {}, {}
    for k, kind in ipairs(kinds) do
        first[k] = kind == "mismatch" and "." or "("
    end
    for k = #kinds, 1, -1 do
        second[#second + 1] = kinds[k] == "mismatch" and "." or ")"
    end
    local seqs = seq .. " " .. other
    local dots = table.concat(first) .. " " .. table.concat(second)
    if third ~= "" then
        seqs = seqs .. " " .. third
        dots = dots .. " " .. string.rep(".", T.utf8.len(third))
    end
    return (attempt({ "ValueError" }, mdb.rna.build_model, seqs, dots))
end

-- ---- the step -------------------------------------------------------------------------------------------

local step = { name = "structure-builder" }

function step.input_ports(s)
    if s.mode == "mutate" then
        return { PDB_IN }
    end
    if s.mode == "fit" then
        return { PDB_IN, MAP_IN }
    end
    return {}
end

function step.output_ports(s)
    if s.mode == "helix" and s.partner_mode ~= "none" and pairing_of(s) == "wc" then
        return { PDB_OUT, SECSTRUCT_OUT }
    end
    return { PDB_OUT }
end

function step.output_values(s, ctx)
    local data = mdb.dict()
    if s.mode == "helix" then
        -- CH-24 (MDATK 0.1.3): a helix with N3-protonated cytidines (CH, the C+ of G·C+ Hoogsteen pairs) says how
        -- many, so that the Amber build can check for a CH unit before the model exists
        local plus = mdb.chem.protonated_cytidines(s.sequence, partner_of(s), used_pairing(s), triplex_of(s),
            third_of(s), s.chirality)
        data = plus > 0 and mdb.dict { { "chirality", s.chirality }, { "protonated_c", plus } }
            or mdb.dict { { "chirality", s.chirality } }
        -- WG-40 (MDATK 0.1.4 model_data): a model with hydrogens or 5'-phosphates says so
        for _, key in ipairs({ "hydrogens", "phosphate5" }) do
            if s[key] then
                data[key] = true
            end
        end
    end
    local out = { pdb = mdb.port({ ctx.own(out_tag(s), "pdb") }, "pdb", data) }
    local model = ss_model(s)
    if model ~= nil then
        out.secstruct = mdb.port({ ctx.own(out_tag(s), "secstruct") }, "secstruct", mdb.dict { { "rna_model", model } })
    end
    return out
end

function step.resources(s)
    if s.mode ~= "helix" then
        return {}
    end
    -- the template sources, chosen where the command line and the builder window choose them (MDATK 0.1.3
    -- citations.helix_resources): with the RNA triple helices of the Hoogsteen kinds, which the step left out
    local out = {}
    for _, resource in ipairs(mdb.citations.helix_resources(used_pairing(s), triplex_of(s))) do
        if mdb.citations.has(resource) then
            out[#out + 1] = resource
        end
    end
    return out
end

function step.describe(s)
    if s.mode == "helix" then
        local seq = strip(s.sequence)
        local short = seq
        if T.utf8.len(seq) > 14 then
            short = T.utf8.slice(seq, nil, 12) .. "…"
        end
        local kind = ""
        if s.pairing ~= "wc" and s.partner_mode ~= "none" then
            kind = " (" .. s.pairing .. ")"
        end
        if triplex_of(s) ~= nil then
            kind = " (" .. triplex_of(s) .. " triplex)"
        end
        return s.chirality .. "-RNA helix" .. kind .. " " .. (short ~= "" and short or "(no sequence)")
    end
    if s.mode == "mutate" then
        local mutations = strip(s.mutations)
        return "mutate " .. (mutations ~= "" and mutations or "(no mutations)")
    end
    return "fit into map (" .. s.search .. ")"
end

local function check_residues(s, handle)
    local model, message = attempt({ "OSError", "PDBError", "BuildError" }, C.read_model, handle, { assign = false })
    if model == nil then
        return { mdb.issue("warning", "cannot read the model: " .. message, { "input:pdb" }) }
    end
    local have = {}
    for _, r in ipairs(model.residues) do
        have[r.chain .. "\0" .. T.str(r.number) .. "\0" .. r.icode] = true
    end
    local missing = {}
    for _, m in ipairs(C.parse_mutations(s.mutations)) do
        if not have[m.chain .. "\0" .. T.str(m.resseq) .. "\0" .. m.icode] then
            missing[#missing + 1] = m.where
        end
    end
    if #missing > 0 then
        return { mdb.issue("error", "residue(s) not in the model: " .. table.concat(missing, ", "), { "mutations" }) }
    end
    return {}
end

function step.check(s, ctx)
    local out = {}
    local function add(level, message, keys)
        out[#out + 1] = mdb.issue(level, message, keys)
    end
    if s.mode == "helix" then
        if strip(s.sequence) == "" then
            add("error", "enter the sequence", { "sequence" })
        elseif s.partner_mode == "explicit" and strip(s.partner) == "" then
            add("error", "type the partner sequence (or choose complement / none)", { "partner" })
        elseif triplex_of(s) ~= nil and s.third_mode == "explicit" and strip(s.third) == "" then
            add("error", "type the third-strand sequence (or choose the motif bases)", { "third" })
        else
            for _, message in ipairs(C.check_helix(s.sequence, partner_of(s), used_pairing(s), triplex_of(s), third_of(s))) do
                local text = message.text
                local key = "sequence"
                if string.find(text, "third strand", 1, true) or string.sub(text, 1, 5) == "third" or
                    string.sub(text, 1, 7) == "triplex" then
                    key = "third"
                elseif string.find(text, "partner", 1, true) then
                    key = "partner"
                end
                add(message.level, text, { key })
            end
        end
        if s.partner_mode ~= "none" and used_pairing(s) ~= "wc" then
            add("info", "no secondary-structure output: the helix restraints (dot-bracket) assume antiparallel " ..
                "Watson-Crick pairs", { "pairing" })
        end
        local chains = {}
        for _, c in ipairs(split_commas(s.chains)) do
            chains[#chains + 1] = strip(c)
        end
        local two = s.partner_mode ~= "none"
        local most = triplex_of(s) ~= nil and 3 or 2
        local too_long = false
        for _, c in ipairs(chains) do
            if T.utf8.len(c) > 1 then
                too_long = true
            end
        end
        if #chains == 0 or too_long or #chains > most then
            add("error", most == 2 and "chain ids: one or two single characters, e.g. A,B" or
                "chain ids: two or three single characters, e.g. A,B,C", { "chains" })
        elseif two and (#chains < 2 or chains[1] == chains[2]) then
            add("error", "a duplex needs two different chain ids, e.g. A,B", { "chains" })
        elseif most == 3 and #chains == 3 and (chains[3] == chains[1] or chains[3] == chains[2]) then
            add("error", "a triplex needs three different chain ids, e.g. A,B,C", { "chains" })
        end
        if s.phosphate5 and s.scheme == "amber" then
            add("warning", "the Amber 5' units have no 5'-phosphate; tleap cannot type it", { "phosphate5", "scheme" })
        end
    elseif s.mode == "mutate" then
        local parsed, message = attempt(PDB_ERRORS, C.parse_mutations, s.mutations)
        if parsed == nil then
            add("error", message, { "mutations" })
        end
        local handle = ctx.existing("pdb")
        if handle ~= nil and #out == 0 then
            append(out, check_residues(s, handle))
        end
    else
        if s.resolution == mdb.null then
            add("error", "enter the map resolution", { "resolution" })
        end
        if s.search == "local" then
            add("info", "a local fit needs the model roughly placed in the map already", { "search" })
        end
    end
    -- TERM-05: an empty Python is the default, MDBridge's own builder (MDATK: "give the Python interpreter")
    return out
end

-- how the script starts the builder: "$MDBRIDGE" (D6), or MDATK's <python> -m mdatk
local function program_words(s)
    if runs_mdbridge(s) then
        return { MDBRIDGE_WORD }
    end
    return { strip(s.python), "-m", "mdatk" }
end

local function command(s, ctx)
    local out = ctx.name(out_tag(s), "pdb")
    local q = T.shell_quote
    local words = program_words(s)
    if s.mode == "helix" then
        append(words, { "build", "helix", "--seq", q(strip(s.sequence)), "--partner", q(strip(partner_of(s))),
            "--chirality", s.chirality, "--chains", q(replace(s.chains, " ", "")) })
        if used_pairing(s) ~= "wc" then
            append(words, { "--pairing", used_pairing(s) })
        end
        local triplex = triplex_of(s)
        if triplex ~= nil then
            append(words, { "--triplex", triplex, "--third-strand", q(strip(third_of(s))) })
        end
        local two = s.partner_mode ~= "none"
        -- one word: an argument parser would read a leading '-5,1' as an option
        local start = "--start=" .. T.str(s.start1) .. "," .. T.str(two and s.start2 or s.start1)
        if triplex ~= nil then
            start = start .. "," .. T.str(s.start3)
        end
        words[#words + 1] = start
        if s.scheme ~= "" then
            append(words, { "--scheme", s.scheme })
        end
        if not s.terminals then
            words[#words + 1] = "--no-terminal-names"
        end
        if s.phosphate5 then
            words[#words + 1] = "--phosphate5"
        end
        if s.hydrogens then
            words[#words + 1] = "--hydrogens"
        end
    elseif s.mode == "mutate" then
        append(words, { "build", "mutate", q(ctx.inp("pdb")), q(strip(s.mutations)) })
        if not s.compensatory then
            words[#words + 1] = "--no-compensatory"
        elseif s.wobble then
            words[#words + 1] = "--wobble"
        end
    else
        append(words, { "build", "fit", q(ctx.inp("pdb")), q(ctx.inp("map")), "--resolution",
            T.format("g", s.resolution), "--search", s.search })
        if s.search == "global" then
            append(words, { "--step", T.format("g", s.angular_step) })
        end
    end
    append(words, { "-o", out })
    return table.concat(words, " ")
end

function step.generate(s, ctx)
    local script = ctx.name(TAG, "sh")
    local title = ({ helix = "Ideal A-form helix", mutate = "Base mutations",
        fit = "Rigid-body fit into a density map" })[s.mode]
    if s.mode == "helix" and (used_pairing(s) ~= "wc" or triplex_of(s) ~= nil) then
        title = "Ideal helix (" .. C.helix_kind(used_pairing(s), triplex_of(s)) .. ")"
    end
    local mdbridge = runs_mdbridge(s)
    local sh
    if mdbridge then
        local note = "MDBridge must be on PATH, or MDBRIDGE must name the program."
        if ctx.mdbridge ~= "mdbridge" then
            note = "MDBridge is the AppImage that wrote this script, unless MDBRIDGE names another program."
        end
        sh = T.script_header("MDBridge structure builder: " .. title, ctx, s, script, { note })
        append(sh, T.mdbridge_lines(ctx))
    else
        sh = T.script_header("MDATK structure builder: " .. title, ctx, s, script,
            { "MDATK must be importable by the Python below (installed, or its directory on PYTHONPATH)." })
    end
    local out = ctx.name(out_tag(s), "pdb")
    append(sh, { command(s, ctx), T.require_file(out, mdbridge and "mdbridge build" or "mdatk build"), "" })
    local files = { mdb.file(script, table.concat(sh, "\n"), "run", "builds " .. out) }
    local model = ss_model(s)
    if model ~= nil then
        files[#files + 1] = mdb.file(ctx.name(out_tag(s), "secstruct"), mdb.rna.secstruct_text(model), "input",
            "duplex pairs of the helix (dot-bracket, sequence)")
    end
    return files
end

return { api = 1, version = "1.0", steps = { step } }
