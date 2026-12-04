-- amber-restraints: helix-preserving DISANG distance restraints for the hydrogen bonds of every base
-- pair of the secondary structure, looked up in the final topology. A port of MDATK v0.0.4.1's
-- AmberRestraintsTool (mdatk/workflows/amber.py:966-1039, MDATK's own code); the pairs, the window
-- and the plan-time DISANG file come from restraints.hpp (mdb.restraints, also behind `workflow
-- restraints`), the secondary structure from secstruct.lua. MDBridge's changes (docs/DIFFERENCES.md):
--   WG-01  (MDATK 0.1.0) a hand-picked topology path in the script through shell_quote
--   WG-10  (MDATK 0.1.0) a secondary-structure file without a sequence line is an error that says so
--   WG-28  (milestone 8 D2 / D7) the script runs "$MDBRIDGE" workflow restraints --pairs FILE on the pairs
--          file the step writes next to its .dist (mdb.restraints.pairs_file) instead of MDATK's helper
--          helix.py; nothing to restrain (no base pairs, or none restrainable) is an error of the step,
--          as the command refuses it (WG-24)

local secstruct = mdb.require("secstruct")
local common = mdb.require("amber_common")
local text = mdb.text

local TAG = "amber-restraints"

-- restraint_pairs' warning when no pair is restrainable (restraints::kNoRestrainablePairs)
local NO_RESTRAINABLE = "the secondary structure contains no restrainable base pairs"

-- WG-28: the warning becomes an error that says why nothing is restrained
local function nothing_to_restrain(model)
    if secstruct.pair_count(model) == 0 then
        return mdb.issue("error", "nothing to restrain: the secondary structure has no base pairs", {"dotbracket"})
    end
    return mdb.issue("error", "nothing to restrain: " .. NO_RESTRAINABLE, {"dotbracket"})
end

local function check(s, ctx)
    local model, _, out = secstruct.secondary_structure(s, ctx)
    if model == nil then
        if #out == 0 then
            out[#out + 1] = mdb.issue("error", "enter the secondary structure (dot-bracket and sequence) or "
                .. "connect a secondary-structure file", {"dotbracket"})
        end
        return out
    end
    local pairs_, more = secstruct.restraint_pairs(model, s)
    for _, i in ipairs(more) do
        if i.level == "warning" and i.message == NO_RESTRAINABLE then
            i = nothing_to_restrain(model)
        end
        out[#out + 1] = i
    end
    local topology = ctx.existing("topology")
    if topology then
        local ok, err = pcall(mdb.restraints.disang, topology, pairs_, secstruct.restraint_window(s), s.res_offset)
        if not ok then
            if type(err) ~= "table" or (err.type ~= "OSError" and err.type ~= "ValueError") then
                error(err, 0)
            end
            out[#out + 1] = mdb.issue("error", "topology check: " .. mdb.error_message(err), {"res_offset", "sequence"})
        end
    end
    return out
end

local function describe(s)
    if text.strip(s.dotbracket or "") == "" then
        return "pairs from the secondary-structure input"
    end
    local ok, model = pcall(mdb.rna.build_model, s.sequence or "", s.dotbracket or "")
    if not ok then
        if type(model) ~= "table" or model.type ~= "ValueError" then
            error(model, 0)
        end
        return "check the secondary structure"
    end
    return text.str(secstruct.pair_count(model)) .. " base pairs"
end

local function output_values(s, ctx)
    local model = secstruct.secondary_structure(s, ctx)
    local data = mdb.dict()
    if model ~= nil then
        data.pairs = secstruct.pair_count(model)
    end
    return {restraints = mdb.port({ctx.own("helix", "dist")}, "dist", data)}
end

local function generate(s, ctx)
    local model, source = secstruct.secondary_structure(s, ctx)
    local pairs_ = secstruct.restraint_pairs(model, s)
    local n = ctx.name
    -- WG-28: the pairs, window and offset as the pairs file of `workflow restraints --pairs`
    local pairs_file = n("helix", "pairs")
    local files = {mdb.file(pairs_file, mdb.restraints.pairs_file(pairs_, s, source), "input",
                            "base pairs and window for mdbridge workflow restraints")}
    local top = ctx.inp("topology")
    local value = ctx.value("topology")
    if value ~= nil and value.source == "" then  -- WG-01: a hand-picked path as a word of the shell line
        top = text.shell_quote(top)
    end
    local dist = n("helix", "dist")
    local topology = ctx.existing("topology")
    if topology then
        files[#files + 1] = mdb.file(dist, mdb.restraints.disang(topology, pairs_, secstruct.restraint_window(s),
                                                                 s.res_offset),
                                     "input", "restraints (topology already exists)")
    end
    local script_name = n(TAG, "sh")
    local sh = text.script_header("Helix-preserving distance restraints (DISANG)", ctx, s, script_name)
    sh[#sh + 1] = "# " .. text.str(#pairs_) .. " base pairs from the " .. source
    sh[#sh + 1] = '"$MDBRIDGE" workflow restraints --top ' .. top .. " --pairs " .. pairs_file .. " -o " .. dist
    sh[#sh + 1] = text.require_file(dist, "mdbridge workflow restraints")
    sh[#sh + 1] = ""
    local script = common.insert_mdbridge(table.concat(sh, "\n"), ctx)
    files[#files + 1] = mdb.file(script_name, script, "run", "writes the DISANG file")
    return files
end

return {
    api = 1,
    version = "1.0",
    name = "amber-restraints",
    check = check,
    output_values = output_values,
    generate = generate,
    describe = describe,
    resources = function() return {"ambertools"} end,
}
