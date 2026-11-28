-- amber-restraints: helix-preserving DISANG distance restraints for the hydrogen bonds of every base
-- pair of the secondary structure, looked up in the final topology. A port of MDATK v0.0.4.1's
-- AmberRestraintsTool (mdatk/workflows/amber.py:966-1039, MDATK's own code); the pairs, the window
-- and the plan-time DISANG file come from restraints.hpp (mdb.restraints, also behind `workflow
-- restraints`), the secondary structure from secstruct.lua. MDBridge's changes (docs/DIFFERENCES.md):
--   WG-01  (MDATK 0.1.0) a hand-picked topology path in the script through shell_quote
--   WG-10  (MDATK 0.1.0) a secondary-structure file without a sequence line is an error that says so

local secstruct = mdb.require("secstruct")
local text = mdb.text

local TAG = "amber-restraints"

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
    local helix_py = n("helix", "py")
    -- helix_script: the helper with the pairs, the hydrogen bonds of their types, the window, the offset
    local bonds = mdb.dict()
    for _, kind in ipairs({"GC", "CG", "AU", "UA", "GU", "UG"}) do  -- rna.HBOND_ATOMS' order
        local used = false
        for _, p in ipairs(pairs_) do
            if p[3] == kind then
                used = true
            end
        end
        if used and mdb.rna.HBOND_ATOMS[kind] ~= nil then
            bonds[kind] = mdb.rna.HBOND_ATOMS[kind]
        end
    end
    local tuples = {}
    for _, p in ipairs(pairs_) do
        tuples[#tuples + 1] = mdb.tuple(p[1], p[2], p[3])
    end
    local constants = mdb.dict{{"PAIRS", tuples}, {"BONDS", bonds}, {"WINDOW", secstruct.restraint_window(s)},
                               {"OFFSET", s.res_offset}}
    local doc = "Helix-preserving distance restraints (Amber DISANG) - written by " .. mdb.program .. " "
        .. mdb.version .. ".\n\nPairs come from: " .. source .. ".  Usage:\n"
        .. "    python3 THIS_SCRIPT TOPOLOGY.parm7 OUTPUT.dist\n"
        .. "Needs only Python 3 (no ParmEd).  Atom indices are looked up by residue number and atom "
        .. "name, so run it on the final topology (after solvation / ParmEd)."
    local files = {mdb.file(helix_py, mdb.helper("helix", constants, "main(sys.argv[1:], PAIRS, BONDS, WINDOW, OFFSET)", doc),
                            "helper", "writes the DISANG file from the topology")}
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
    sh[#sh + 1] = "python3 " .. helix_py .. " " .. top .. " " .. dist
    sh[#sh + 1] = text.require_file(dist, "the restraint script")
    sh[#sh + 1] = ""
    files[#files + 1] = mdb.file(script_name, table.concat(sh, "\n"), "run", "writes the DISANG file")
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
