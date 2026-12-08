-- amber-build: the Amber system build (tleap topology and coordinates from a PDB, water box and
-- ions, ParmEd NBfix19 / 0BPh / HMR / 12-6-4 / microMg / nanoMg, optional two-pass build with
-- L-RNA naming). A port of MDATK v0.0.4.1's AmberBuildTool (mdatk/workflows/amber.py:252-919,
-- MDATK's own code) with MDBridge's changes (docs/DIFFERENCES.md):
--   D3     the L-RNA naming runs "$MDBRIDGE" pdb clean instead of an embedded pdbtools.py
--   D9     (MDATK 0.0.5 / 0.0.5.1 / 0.0.11) split_types on by default (the schema) and a warning
--          without it; L-RNA atom types TYPE[:REFERENCE] with the Mg2+ pair terms of their D-RNA
--          twins; both Mg2+ type names in the microMg / nanoMg frcmod; no Mg2+ lines in the dry
--          ParmEd pass; the lanthanide trap (L residue names that the own libraries do not define)
--   WG-01  (MDATK 0.1.0) hand-picked paths in shell lines through shell_quote
--   WG-06  (MDATK 0.1.0) the solute residue count as tleap reads residues
--   WG-22  with TIP4P-D water tleap loads the CHARMM22 ions (frcmod.ions_charmm22): cited as such,
--          with an info
--   AM-03  an own CP frcmod with NBfix19: a warning that the HO-OS pair reaches the ribose O4'
--   AM-01  relative file names of the settings (an own CP frcmod, extra libraries) are looked up in
--          the plan directory and the step directory
--   WG-29  (milestone 8 D2 / D5 / D7) the script runs "$MDBRIDGE" pdb prep, amber cp-lib and amber
--          tip4p2005 instead of MDATK's helpers prep.py, cp-lib.py and tip4p2005.py; MDATK 0.0.12's
--          drop_virtual option (the schema) with its check of the input PDB, and the solute residue
--          count without the virtual residues it removes (MDATK 0.1.0) and without WG-25's waters
--   CH-24  (MDATK 0.1.3) a structure with N3-protonated cytidines (CH, the CCD's C+): an error unless an own
--          library has a CH unit or addPdbResMap maps the name (AmberTools' RNA libraries have none)
--   WG-33  without AMBERHOME and without tleap on PATH the script stops with its own message (MDATK
--          looked under "." and said so)
--   WG-34  in cluster mode the CP check says where and when MDBridge makes the CP files (ctx.cluster_mode,
--          ctx.ambertools_here)
--   TERM-03 the checks name MDBridge where MDBridge does the work (L-RNA names, the Mg2+ terms' choice)

local common = mdb.require("amber_common")
local text = mdb.text
local extra_lines = text.extra_lines
local strip = text.strip
local join = common.join
local extend = common.extend
local contains = common.contains

-- MDATK 0.0.5: Mg2+ pair references of the L-RNA library types (Dudek & Trylska style): bridging
-- phosphate oxygens O3'/O5', sugar ring O4', hydroxyl oxygens O2' / terminal OH
local LRNA_DEFAULT_REFS = {LD = "OS", LE = "OS", LH = "OH"}
local CP_ALIASES = {OP = "O2", OR = "OS"}
local ION_TYPES = {"Mg2+", "MG"}
local TYPE_RE = "^[A-Za-z0-9%*%+%-]+$"

local function type_name(t)
    return #t >= 1 and #t <= 4 and t:match(TYPE_RE) ~= nil
end

local function issue(out, level, message, keys)
    out[#out + 1] = mdb.issue(level, message, keys)
end

-- a mdb error raised by a call (MDATK's except clauses: any of MDATK's own error classes)
local function try(f, ...)
    local ok, result = pcall(f, ...)
    if ok then
        return true, result
    end
    if type(result) == "table" and result.type ~= nil then
        return false, result
    end
    error(result, 0)
end

-- ---- settings ----------------------------------------------------------------------------------------

local function solvated(s)
    return common.solvated(s)
end

-- WG-37 (MDATK 0.1.4 AmberBuildTool.pbradii): the generalized Born radii set the topology will carry: the
-- option's, else tleap's default (mbondi); a 'set default PBRadii' line of the step's own leap commands wins (it
-- comes later). Python's re.I | re.M "^\s*set\s+default\s+PBRadii\s+(\w+)" on each line (ASCII white space
-- and \x1c-\x1f as \s; a word of letters, digits, _ and non-ASCII characters), the last one lower-cased.
local LEAP_DEFAULT_PBRADII = "mbondi"
local SPACE = "[%s\28-\31]"

local function pbradii(s)
    local found = nil
    local all = s.leap_before_params .. "\n" .. s.leap_before_load .. "\n" .. s.leap_after_load
    for line in (all .. "\n"):gmatch("([^\n]*)\n") do
        local first, last = line:lower():match("^" .. SPACE .. "*set" .. SPACE .. "+default" .. SPACE
            .. "+pbradii" .. SPACE .. "+()[%w_\128-\255]+()")
        if first then
            found = text.lower(line:sub(first, last - 1))
        end
    end
    if found then
        return found
    end
    return s.pbradii == "default" and LEAP_DEFAULT_PBRADII or s.pbradii
end

local function mg_model_name(model)
    return mdb.mg.model_name(model)
end

local function lj_mods(s)
    return s.nbfix19 or s.bph0 or #extra_lines(s.parmed_extra) > 0
end

local function mg_pairs(s)
    return s.water ~= "none" and mg_model_name(s.mg_model) ~= nil and mdb.mg.set(s.mg_model, s.water) ~= nil
end

local function wet_parmed(s)
    return lj_mods(s) or s.hmr or mg_pairs(s) or (solvated(s) and s.mg_model == "1264")
end

local function cp_lib(s)
    return s.rna_ff == "ol3cp" and s.cp_source == "lib"
end

local function cp_frcmod(s)
    return s.rna_ff == "ol3cp" and s.cp_source == "frcmod"
end

-- D9: (type, reference or "") of the L-RNA types, {} when the L-RNA fixes are off
local function lrna_tokens(s)
    local out = {}
    if not s.lrna_fixes then
        return out
    end
    for _, t in ipairs(common.words(s.lrna_types)) do
        local at = t:find(":", 1, true)
        if at then
            out[#out + 1] = {t:sub(1, at - 1), t:sub(at + 1)}
        else
            out[#out + 1] = {t, ""}
        end
    end
    return out
end

local function lrna_types(s)
    local out = {}
    for _, token in ipairs(lrna_tokens(s)) do
        out[#out + 1] = token[1]
    end
    return out
end

-- non-standard atom type -> reference type for the Mg2+ pair terms (in order), and the types without one
local function mg_type_map(s)
    local map, missing = {}, {}
    for _, token in ipairs(lrna_tokens(s)) do
        local ref = token[2]
        if ref == "" then
            ref = LRNA_DEFAULT_REFS[token[1]] or ""
        end
        if ref ~= "" then
            map[#map + 1] = {token[1], ref}
        else
            missing[#missing + 1] = token[1]
        end
    end
    return map, missing
end

local function mg_frcmod(ctx)
    return ctx.name("mg", "frcmod")
end

local function final_topology(s, ctx)
    return ctx.name(wet_parmed(s) and "parmed" or "tleap", "parm7")
end

-- ---- MDATK 0.0.11 scripts/lrna_names.py: the leap parsing of the lanthanide-trap check (D9) ----------

local LANTHANIDE_IONS = {LA = "lanthanum", LU = "lutetium"}

local function lines_of(value)
    return common.lines_of(value)
end

-- the text without comments (each line up to its first #)
local function leap_code(value)
    local out = {}
    for _, line in ipairs(text.splitlines(value)) do
        local at = line:find("#", 1, true)
        out[#out + 1] = at and line:sub(1, at - 1) or line
    end
    return join(out, "\n")
end

local function lower(value)
    return value:lower()  -- re.IGNORECASE on the ASCII command names
end

-- the code before the (first, or the one naming pdb) loadpdb line
local function before_pdb(value, pdb)
    local code = leap_code(value)
    local found, named = nil, nil
    local start = 1
    for _, line in ipairs(lines_of(code)) do
        local l = lower(line)
        local at = l:find("loadpdb", 1, true)
        while at do
            local before = at == 1 and "" or l:sub(at - 1, at - 1)
            local after = l:sub(at + 7, at + 7)
            if not before:match("[%w_]") and not after:match("[%w_]") then
                break
            end
            at = l:find("loadpdb", at + 1, true)
        end
        if at then
            found = found or start
            if pdb ~= "" and named == nil and common.find(line, common.basename(pdb)) then
                named = start
            end
        end
        start = start + #line + 1
    end
    local m = named or found
    if m then
        return code:sub(1, m - 1)
    end
    return code
end

-- ^\s*(loadoff|loadamberprep|source)\s+("[^"]*"|\S+)  (IGNORECASE, MULTILINE)
local function leap_sources(value, pdb)
    local code = before_pdb(value, pdb or "")
    local libs, preps, sourced, assigned = {}, {}, {}, {}
    for _, line in ipairs(lines_of(code)) do
        local body = line:match("^%s*(.*)$")
        local word, rest = body:match("^(%S+)%s+(.*)$")
        if word then
            local cmd = lower(word)
            if cmd == "loadoff" or cmd == "loadamberprep" or cmd == "source" then
                local arg = rest:match('^("[^"]*")') or rest:match("^(%S+)")
                if arg then
                    arg = arg:gsub('^"+', ""):gsub('"+$', "")
                    local list = cmd == "loadoff" and libs or (cmd == "loadamberprep" and preps or sourced)
                    list[#list + 1] = arg
                end
            end
        end
        -- ^\s*([^\s=#{}"]+)\s*=
        local name = line:match('^%s*([^%s=#{}"]+)%s*=')
        if name then
            assigned[name] = true
        end
    end
    return libs, preps, sourced, assigned
end

-- the units of a library: ^!entry\.([^.\s]+)\.unit\.atoms table
local function lib_units_text(value, units)
    for _, line in ipairs(lines_of(value)) do
        local name = line:match("^!entry%.([^%.%s]+)%.unit%.atoms table")
        if name then
            units[name] = true
        end
    end
end

-- addPdbResMap { { "LG" "G0" } ... }: name -> {unit = true}
local function pdb_res_maps(value)
    local out = {}
    local code = leap_code(value)
    local low = lower(code)
    local from = 1
    while true do
        local at = low:find("addpdbresmap", from, true)
        if not at then
            break
        end
        from = at + 12
        local before = at == 1 and "" or low:sub(at - 1, at - 1)
        local after = low:sub(at + 12, at + 12)
        if not before:match("[%w_]") and not after:match("[%w_]") then
            local start = code:find("{", at + 12, true)
            if start then
                local depth, stop = 0, #code + 1
                for k = start, #code do
                    local c = code:sub(k, k)
                    if c == "{" then
                        depth = depth + 1
                    elseif c == "}" then
                        depth = depth - 1
                    end
                    if depth == 0 then
                        stop = k
                        break
                    end
                end
                local body = code:sub(start + 1, stop - 1)
                -- \{\s*(?:\d+\s+)?"?([^"\s{}]+)"?\s+"?([^"\s{}]+)"?\s*\}
                for entry in body:gmatch("{([^{}]*)}") do
                    local inner = entry:match("^%s*(.-)%s*$")
                    local pattern = '^"?([^"%s{}]+)"?%s+"?([^"%s{}]+)"?$'
                    -- (?:\d+\s+)? first, then without it (the regular expression's backtracking)
                    local name, unit = (inner:gsub("^%d+%s+", "")):match(pattern)
                    if not name then
                        name, unit = inner:match(pattern)
                    end
                    if name then
                        out[name] = out[name] or {}
                        out[name][unit] = true
                    end
                end
            end
        end
    end
    return out
end

local function sorted_keys(set)
    local out = {}
    for k in mdb.sorted_pairs(set) do
        out[#out + 1] = k
    end
    return out
end

local function unmapped(names, units, maps)
    local out = {}
    for _, m in ipairs(names) do
        local mapped = false
        for unit in mdb.sorted_pairs(maps[m] or {}) do
            if units[unit] then
                mapped = true
            end
        end
        if not units[m] and not mapped then
            out[#out + 1] = m
        end
    end
    return out
end

local function consequence(missing)
    local silent, rest = {}, {}
    for _, m in ipairs(missing) do
        if LANTHANIDE_IONS[m] then
            silent[#silent + 1] = m
        else
            rest[#rest + 1] = m
        end
    end
    local out = "tleap would "
    if #silent > 0 then
        local ions = {}
        for _, m in ipairs(silent) do
            ions[#ions + 1] = LANTHANIDE_IONS[m]
        end
        out = out .. "silently read " .. join(silent, " and ") .. " as the " .. join(ions, " and ")
            .. " ion of AmberTools' atomic_ions.lib" .. (#rest > 0 and " and " or "")
    end
    if #rest > 0 then
        out = out .. "invent parameterless units for " .. (#silent > 0 and "the rest" or join(rest, ", "))
    end
    return out
end

-- python's m[1] + "0" + m[2:] for the code points of an L name (ASCII names)
local function d_unit(m)
    return m:sub(2, 2) .. "0" .. m:sub(3)
end

local function map_suggestion(missing, units)
    local entries = {}
    for _, m in ipairs(missing) do
        if units[d_unit(m)] then
            entries[#entries + 1] = '{ "' .. m .. '" "' .. d_unit(m) .. '" }'
        end
    end
    if #entries > 0 then
        return "addPdbResMap { " .. join(entries, " ") .. " }"
    end
    return "addPdbResMap { { \"LG\" \"<the library's L-G unit>\" } ... }"
end

local function unit_list(units, limit)
    limit = limit or 12
    local names = sorted_keys(units)
    local shown = {}
    for k = 1, math.min(limit, #names) do
        shown[#shown + 1] = names[k]
    end
    return join(shown, ", ") .. (#names > limit and " ..." or "")
end

-- AM-01: a file name of the settings: absolute, or relative to the plan directory or the step directory
local function lib_handle(ctx, path)
    local found = ctx.existing_path(path)
    if found == nil and ctx.dir ~= "" then
        found = ctx.existing_path(ctx.dir .. "/" .. path)
    end
    return found
end

local function lib_units(paths, ctx)
    local units, unread = {}, {}
    for _, path in ipairs(paths) do
        path = strip(path)
        local handle = lib_handle(ctx, path)
        if handle == nil then
            unread[#unread + 1] = path
        else
            local ok, content = try(mdb.read_text, handle)
            if ok then
                lib_units_text(content, units)
            else
                unread[#unread + 1] = handle.path
            end
        end
    end
    return units, unread
end

local function own_libs(s)
    local out = {}
    for _, f in ipairs(extra_lines(s.extra_libs)) do
        out[#out + 1] = strip(f)
    end
    local libs = leap_sources(s.leap_before_params .. "\n" .. s.leap_before_load)
    return extend(out, libs)
end

-- MDATK 0.0.11 AmberBuildTool._check_lrna_names, the case of an existing input PDB
local function check_lrna_names(s, ctx, handle)
    local ok, model = try(mdb.chem.read_model, handle, {
        l_ranges = s.lrna_ranges ~= "" and s.lrna_ranges or nil, scheme = "amber",
        terminal_names = s.lrna_terminals})
    if not ok then
        return {}
    end
    local set = {}
    for _, r in ipairs(model.residues) do
        if r.chirality == "L" then
            set[r.name] = true
        end
    end
    local names = sorted_keys(set)
    local leap = s.leap_before_params .. "\n" .. s.leap_before_load
    local units, unread = lib_units(own_libs(s), ctx)
    local _, _, _, assigned = leap_sources(leap)
    for name in mdb.sorted_pairs(assigned) do
        units[name] = true
    end
    local missing = unmapped(names, units, pdb_res_maps(leap))
    if #missing == 0 then
        return {}
    end
    if #unread > 0 then
        return {mdb.issue("warning", "cannot check that the L residue names (" .. join(names, ", ") .. ") are units of "
            .. join(unread, ", ") .. " until the file can be read (a name in leap's search path is not read)",
            {"extra_libs"})}
    end
    local fix = "Add under 'Leap commands before loadpdb': " .. map_suggestion(missing, units)
    return {mdb.issue("error", "the L-RNA library does not define " .. join(missing, ", ") .. ", the names MDBridge writes for "
        .. "the L residues, and no addPdbResMap maps them onto its units (" .. unit_list(units) .. "). "
        .. consequence(missing) .. ". " .. fix, {"leap_before_load", "extra_libs"})}
end

-- ---- checks -------------------------------------------------------------------------------------------

-- WG-29 (MDATK 0.0.12 AmberBuildTool._check_input_backbone, its first part): Rosetta's virtual
-- residues (VRT / XXX) in an existing input PDB, removed by the preparation or a warning
local VIRTUAL = {VRT = true, XXX = true}  -- prep_pdb.VIRTUAL

local function virtual_residue(line)
    return (line:sub(1, 4) == "ATOM" or line:sub(1, 6) == "HETATM")
        and VIRTUAL[strip(text.utf8.slice(line, 17, 20)):upper()] == true
end

local function check_virtual(s, ctx)
    local out = {}
    local handle = ctx.existing("structure")
    if not handle then
        return out
    end
    local ok, content = try(mdb.read_text, handle)
    if not ok then
        return out
    end
    local seen, count = {}, 0
    for _, line in ipairs(text.splitlines(content)) do
        if virtual_residue(line) then
            local key = text.utf8.slice(line, 21, 22) .. "\0" .. text.utf8.slice(line, 22, 27)
            if not seen[key] then
                seen[key] = true
                count = count + 1
            end
        end
    end
    if count == 0 then
        return out
    end
    local name = common.basename(handle.path)
    if s.prep and s.drop_virtual then
        issue(out, "info", name .. ": " .. text.str(count) .. " Rosetta virtual residue(s) (VRT / XXX) are "
            .. "removed before tleap", {"drop_virtual"})
    else
        issue(out, "warning", name .. " has " .. text.str(count) .. " Rosetta virtual residue(s) (VRT / XXX): "
            .. "tleap cannot type their atoms; tick 'Remove Rosetta virtual residues'", {"drop_virtual", "prep"})
    end
    return out
end

-- CH-24 (MDATK 0.1.3 AmberBuildTool._check_protonated): N3-protonated cytidines (CH, the CCD's C+ that the
-- structure builder writes for the G·C+ Hoogsteen pairs and C+·G-C triples of a D build): AmberTools' RNA
-- libraries have no CH unit, so tleap cannot build them unless an own library defines one or the leap commands
-- map the name (addPdbResMap). MDBridge writes CH with and without hydrogens (CH-21), so the fix is a library.
local PROTONATED_C = "CH"

-- pdbtools._residue_ranges: "A:3-5, B:7" (consecutive numbers merged per chain, "_" for a blank chain)
local function residue_ranges(residues)
    local parts = {}
    for _, r in ipairs(residues) do
        local last = parts[#parts]
        if last ~= nil and last[1] == r.chain and r.number == last[3] + 1 then
            last[3] = r.number
        else
            parts[#parts + 1] = {r.chain, r.number, r.number}
        end
    end
    local out = {}
    for _, p in ipairs(parts) do
        out[#out + 1] = (p[1] ~= "" and p[1] or "_") .. ":" .. text.str(p[2])
            .. (p[3] ~= p[2] and "-" .. text.str(p[3]) or "")
    end
    return join(out, ", ")
end

local function check_protonated(s, ctx)
    local where
    local handle = ctx.existing("structure")
    if handle then
        local ok, model = try(mdb.chem.read_model, handle, {assign = false})
        if not ok then
            return {}
        end
        local found = {}
        for _, r in ipairs(model.residues) do
            if strip(r.name):upper() == PROTONATED_C then
                found[#found + 1] = r
            end
        end
        if #found == 0 then
            return {}
        end
        where = common.basename(handle.path) .. " has " .. text.str(#found) .. " N3-protonated cytidine(s) "
            .. PROTONATED_C .. " (" .. residue_ranges(found) .. ")"
    else
        local count = ctx.data("structure").protonated_c
        if count == nil or count == mdb.null or count == 0 then
            return {}
        end
        where = "the structure from the earlier step has " .. text.str(count) .. " N3-protonated cytidine(s) "
            .. PROTONATED_C .. " (the C+ of G·C+ Hoogsteen pairs)"
    end
    local leap = s.leap_before_params .. "\n" .. s.leap_before_load
    local units, unread = lib_units(own_libs(s), ctx)
    local _, _, _, assigned = leap_sources(leap)
    for name in mdb.sorted_pairs(assigned) do
        units[name] = true
    end
    if units[PROTONATED_C] or pdb_res_maps(leap)[PROTONATED_C] then
        return {mdb.issue("info", where .. ": built from the " .. PROTONATED_C .. " unit of your own files",
            {"extra_libs"})}
    end
    local fix = "list a library with a " .. PROTONATED_C .. " unit under Force field (or map " .. PROTONATED_C
        .. " onto one of your units with addPdbResMap under 'Leap commands before loadpdb')"
    if #unread > 0 then
        return {mdb.issue("warning", where .. ": AmberTools' RNA libraries (OL3 and the others) have no "
            .. PROTONATED_C .. " unit; cannot check " .. join(unread, ", ") .. " for one until the file can be read. "
            .. "Otherwise " .. fix, {"extra_libs"})}
    end
    return {mdb.issue("error", where .. ": AmberTools' RNA libraries (OL3 and the others) have no " .. PROTONATED_C
        .. " unit, so tleap cannot build them: " .. fix, {"extra_libs", "leap_before_load"})}
end

local function check_lrna(s, ctx)
    local out = {}
    if not s.lrna then
        return out
    end
    local ok, err = try(mdb.chem.parse_ranges, s.lrna_ranges ~= "" and s.lrna_ranges or nil)
    if not ok then
        issue(out, "error", "L ranges: " .. mdb.error_message(err), {"lrna_ranges"})
        return out
    end
    local libs = #extra_lines(s.extra_libs) > 0 or #extra_lines(s.extra_frcmod) > 0
    local handle = ctx.existing("structure")
    local n_l = 0
    if handle then
        local read, model = try(mdb.chem.read_model, handle, {l_ranges = s.lrna_ranges ~= "" and s.lrna_ranges or nil})
        if not read then
            issue(out, "warning", "could not check the input PDB: " .. mdb.error_message(model), {"lrna"})
            return out
        end
        for _, r in ipairs(model.residues) do
            if r.chirality == "L" then
                n_l = n_l + 1
            end
        end
        local notes = model.chirality_notes
        for _, note in ipairs(notes) do
            if note:sub(1, 8) == "WARNING:" then
                issue(out, "warning", strip(note:sub(9)), {"lrna_ranges"})
            end
        end
        if n_l > 0 then
            issue(out, "info", common.basename(handle.path) .. ": " .. notes[1], {"lrna"})
        end
    elseif strip(s.lrna_ranges) ~= "" then
        n_l = 1
    end
    if n_l > 0 and not libs then
        issue(out, handle and "error" or "warning",
            "L-RNA residues need their library and parameters: add them under Force field "
            .. "(e.g. Dudek & Trylska's nucleic12_LRNA.lib with parm10_LRNA.dat, or your own "
            .. "LRNA.lib + frcmod.LRNA)", {"extra_libs", "extra_frcmod"})
    elseif n_l > 0 and handle and #own_libs(s) > 0 then
        extend(out, check_lrna_names(s, ctx, handle))
    end
    if n_l > 0 and not common.find(s.leap_before_params, "LD") and not s.lrna_fixes then
        issue(out, "info", "L-RNA libraries use the atom types LD / LH; if leap reports unknown types, "
            .. "add  addAtomTypes { { \"LD\" \"O\" \"sp3\" } { \"LH\" \"O\" \"sp3\" } }  "
            .. "under 'Leap commands before parameters'", {"leap_before_params"})
    end
    local bad = {}
    for _, token in ipairs(lrna_tokens(s)) do
        local t, r = token[1], token[2]
        if not type_name(t) or (r ~= "" and not type_name(r)) then
            bad[#bad + 1] = r ~= "" and (t .. ":" .. r) or t
        end
    end
    if #bad > 0 then
        issue(out, "error", "L-RNA atom types " .. join(bad, ", ") .. ": 1-4 letters / digits each (TYPE or "
            .. "TYPE:REFERENCE)", {"lrna_types"})
    elseif s.lrna and s.lrna_fixes and #lrna_types(s) == 0 and (s.nbfix19 or s.bph0) then
        issue(out, "warning", "no L-RNA atom type given: the NBfix19 / 0BPh pairs miss L residues", {"lrna_types"})
    end
    if not handle and ctx.has("structure") then
        issue(out, "info", "L-nucleotides are detected from the sugar geometry when the script runs "
            .. "(the input PDB does not exist yet)", {"lrna"})
    end
    return out
end

local function check_mg_pairs(s)
    -- MDATK 0.0.4.1's, with 0.0.5's references of the L-RNA types (D9); mg_params.UNAVAILABLE is empty
    local out = {}
    local model, water = s.mg_model, s.water
    local name, wlabel = mg_model_name(model), common.water(water).label
    local p = mdb.mg.set(model, water)
    if p == nil then
        local have = {}
        for _, pair in ipairs(mdb.mg.sets()) do
            if pair[1] == model then
                have[common.water(pair[2]).label] = true
            end
        end
        issue(out, "error", "no published " .. name .. " parameters for " .. wlabel .. " (available: "
            .. join(sorted_keys(have), ", ") .. ")", {"mg_model", "water"})
        return out
    end
    if s.mg_count == 0 then
        issue(out, "warning", name .. " is selected but no Mg²⁺ is added; it only matters when "
            .. "the input already contains MG ions", {"mg_model", "mg_count"})
    end
    if s.rna_ff ~= "ol3" and s.rna_ff ~= "ol3cp" then
        issue(out, "warning", "the " .. name .. " Mg²⁺-RNA pair terms were fitted with parmBSC0χOL3 "
            .. "atom types; RNA atom types of this force field that are not "
            .. "in that set keep the plain combination rule", {"mg_model", "rna_ff"})
    end
    local mg_extra = false
    for _, ln in ipairs(extra_lines(s.parmed_extra)) do
        local low = ln:lower()
        if low:find(":mg%f[^%w_]") or low:find("mg2+", 1, true) then
            mg_extra = true
        end
    end
    if mg_extra then
        issue(out, "warning", "the " .. name .. " pair terms are applied after the extra ParmEd commands "
            .. "and replace any Mg²⁺ pair terms set there", {"parmed_extra"})
    end
    local has_cl = (s.mg_balance and s.mg_count ~= 0) or s.salt_pairs ~= 0
    if s.mg_cl_pair and has_cl then
        issue(out, "info", name .. " for " .. wlabel .. " was optimised with the " .. p.chloride .. " Cl⁻ model; "
            .. "the Mg²⁺-Cl⁻ pair term is applied, other Cl⁻ interactions use Amber's Cl⁻", {"mg_cl_pair"})
    end
    if not s.mg_cl_pair and has_cl then
        issue(out, "warning", "without the pair term, Mg²⁺-Cl⁻ uses the combination rule with the "
            .. "optimised " .. name .. " parameters - not a published combination (the "
            .. "authors' pair: σ " .. text.format(".3f", p.mg_cl[1]) .. " nm, ε " .. text.format(".2f", p.mg_cl[2])
            .. " kJ/mol) and far too strong Mg²⁺-Cl⁻ contacts", {"mg_cl_pair"})
    end
    local refs_set = {}
    for ref in mdb.sorted_pairs(p.rna) do
        refs_set[ref] = true
    end
    for ref in mdb.sorted_pairs(CP_ALIASES) do
        refs_set[ref] = true
    end
    local refs = sorted_keys(refs_set)
    local map, missing = mg_type_map(s)
    local bad = {}
    for _, entry in ipairs(map) do
        if not refs_set[entry[2]] or not type_name(entry[1]) then
            bad[#bad + 1] = entry[1] .. ":" .. entry[2]
        end
    end
    if #bad > 0 then
        issue(out, "error", "Mg²⁺ pair types " .. join(bad, ", ") .. ": write TYPE:REFERENCE with a reference "
            .. "among " .. join(refs, ", "), {"lrna_types"})
    end
    if #missing > 0 then
        local several = #missing > 1
        issue(out, "error", "L-RNA atom type" .. (several and "s" or "") .. " " .. join(missing, ", ") .. " "
            .. (several and "have" or "has") .. " no Mg²⁺ pair reference: without one "
            .. name .. " binds those atoms several times too strongly; write e.g. "
            .. missing[1] .. ":OS under L-RNA atom types", {"lrna_types"})
    end
    if #map > 0 and #bad == 0 then
        local parts = {}
        for _, entry in ipairs(map) do
            parts[#parts + 1] = entry[1] .. " as " .. entry[2]
        end
        issue(out, "info", "Mg²⁺ pair terms for non-standard atom types: " .. join(parts, ", "), {"lrna_types"})
    end
    if cp_lib(s) then  -- TERM-03: "this step's choice" (MDATK: "a choice by MDATK")
        issue(out, "info", "phosphate oxygens retyped by the CP library (OP, OR) get the authors' O2 / "
            .. "OS terms - this step's choice, since the authors fitted Mg²⁺ against plain "
            .. "OL3 phosphate oxygens", {"mg_model", "cp_source"})
    end
    if #extra_lines(s.extra_libs) > 0 or #extra_lines(s.extra_frcmod) > 0 then
        issue(out, "warning", "the " .. name .. " pair terms cover the 27 parmBSC0χOL3 RNA atom types and the "
            .. "L-RNA atom types; other atom types of extra residue libraries or parameter "
            .. "files keep the plain combination rule with Mg²⁺", {"mg_model", "extra_libs"})
    end
    issue(out, "info", name .. " (" .. mdb.mg.citation(water) .. "): Mg²⁺-water uses the "
        .. "Lorentz-Berthelot rule, Mg²⁺-RNA the authors' pair terms; GROMACS "
        .. "conversion keeps them as [ nonbond_params ]", {"mg_model"})
    return out
end

-- WG-22: TIP4P-D's leaprc loads frcmod.ions_charmm22 (AmberTools 26 dat/leap/cmd/leaprc.water.tip4pd)
local function charmm22_ions(s)
    if s.water ~= "tip4pd" then
        return false, false
    end
    local monovalent = s.neutralize or s.salt_pairs ~= 0 or (s.mg_balance and s.mg_count ~= 0)
    local mg126 = s.mg_count ~= 0 and s.mg_model == "126"
    return monovalent or mg126, mg126
end

local function check_water(s)
    local out = {}
    local charmm, mg126 = charmm22_ions(s)
    if charmm then  -- WG-22
        issue(out, "info", "TIP4P-D: leaprc.water.tip4pd loads the CHARMM22 ion parameters (frcmod.ions_charmm22, "
            .. "Beglov & Roux 1994) for Na⁺, K⁺, Cl⁻ and Mg²⁺, not the Joung-Cheatham / Li-Merz sets"
            .. (mg126 and "; Mg²⁺ with the 12-6 model is CHARMM22's (microMg / nanoMg replace it)" or ""),
            mg126 and {"water", "mg_model"} or {"water"})
    end
    if s.water ~= "tip4p2005" then
        return out
    end
    issue(out, "info", "TIP4P/2005 (Abascal & Vega 2005): AmberTools has no files for it; the build "
        .. "script derives frcmod.tip4p2005 and tip4p2005box.off from the TIP4P-Ew files "
        .. "(residue WAT, extra point at 0.1546 Å)", {"water"})
    if s.neutralize or s.salt_pairs ~= 0 then
        issue(out, "warning", "no " .. s.cation .. " parameters exist for TIP4P/2005; leaprc.water.tip4pew "
            .. "loads the TIP4P-Ew (Joung-Cheatham) ones", {"cation", "water"})
    end
    local has_cl = (s.mg_balance and s.mg_count ~= 0) or s.salt_pairs ~= 0
    if mg_model_name(s.mg_model) ~= nil then
        if has_cl then
            issue(out, "info", "Cl⁻ gets the authors' TIP4P/2005 parameters (Grotz & Schwierz 2022, "
                .. "Table 2) together with the Mg²⁺ set", {"water"})
        end
    else
        if s.mg_count ~= 0 then
            issue(out, "warning", "with TIP4P/2005 the 12-6 Mg²⁺ comes from the TIP4P-Ew Li & Merz "
                .. "set; microMg / nanoMg were optimised for TIP4P/2005", {"mg_model", "water"})
        end
        if has_cl then
            issue(out, "warning", "Cl⁻ uses the TIP4P-Ew (Joung-Cheatham) parameters; choose microMg / "
                .. "nanoMg to get the authors' TIP4P/2005 Cl⁻", {"mg_model", "water"})
        end
    end
    return out
end

local RNA_LIB_TYPES = {}
for _, t in ipairs({"C", "C4", "C5", "CA", "CB", "CI", "CP", "CQ", "CS", "CT", "H", "H1", "H2", "H4", "H5",
                    "HA", "HO", "N*", "N2", "NA", "NB", "NC", "O", "O2", "OH", "OS", "P"}) do
    RNA_LIB_TYPES[t] = true
end
local FRCMOD_SECTIONS = {}
for _, h in ipairs({"MASS", "BOND", "ANGLE", "ANGL", "DIHE", "IMPROPER", "IMPR", "NONB", "NONBON", "HBON",
                    "HBOND", "CMAP"}) do
    FRCMOD_SECTIONS[h] = true
end

-- _frcmod_new_types: atom types with NONB parameters in a frcmod that RNA.lib does not use
local function frcmod_new_types(path, ctx)
    if path == "" then
        return {}
    end
    local handle = lib_handle(ctx, path)
    if handle == nil then
        return {}
    end
    local ok, content = try(mdb.read_text, handle)
    if not ok then
        return {}
    end
    local found, section = {}, ""
    local lines = text.splitlines(content)
    for k = 2, #lines do
        local line = lines[k]
        local head = strip(line):upper()
        if FRCMOD_SECTIONS[head] then
            section = head
        elseif section:sub(1, 4) == "NONB" and strip(line) ~= "" then
            local t = text.split(line)[1]
            if not RNA_LIB_TYPES[t] and not contains(found, t) then
                found[#found + 1] = t
            end
        end
    end
    return found
end

-- AM-03: with an own CP frcmod the masks stay @%O2 / @%OS, and OS also types the ribose O4' (the CP
-- library retypes only O3' / O5' to OR: cp-lib.py RETYPE), which NBfix19's published pairs leave out
local O4_WARNING = "with an own CP frcmod the NBfix19 pair 'changeLJPair @%HO @%OS' also acts on the ribose O4' "
    .. "(atom type OS, as O3' and O5'), which the published pairs (bridging and non-bridging phosphate oxygens, "
    .. "@%OR / @%OP of the CP library) leave out; the retyped CP library keeps it to O3' / O5'"

local SPLIT_WARNING = "tleap gives HO the same Lennard-Jones type as water HW (both zero) and O2 the same as carbonyl "
    .. "O, so the NBfix19 'changeLJPair @%HO ...' lines also apply to every water hydrogen (and "
    .. "carbonyl O) for the whole run; tick 'Separate HO and O2 Lennard-Jones types first' unless you "
    .. "reproduce a protocol that did not separate them"

local function check(s, ctx)
    local out = {}
    if (s.nbfix19 or s.bph0) and s.rna_ff ~= "ol3cp" then
        issue(out, "error", "NBfix19 / 0BPh masks assume the OL3 + CP force field; choose "
            .. "'OL3 + CP' or switch the modifications off", {"rna_ff", "nbfix19", "bph0"})
    end
    if cp_frcmod(s) and strip(s.cp_frcmod) == "" then
        issue(out, "error", "OL3 + CP needs the CP frcmod file", {"cp_frcmod"})
    end
    if cp_lib(s) then  -- WG-34: in cluster mode MDBridge makes them on this machine, when and from what it says
        local when = "when the script runs (AMBERHOME or tleap on PATH)"
        if ctx.cluster_mode and ctx.ambertools_here then
            when = "on this machine when the plan is written (cluster mode; AmberTools found here)"
        elseif ctx.cluster_mode then
            when = "on this machine by 'mdbridge workflow continue' (cluster mode; AmberTools not found here: "
                .. "the cluster's first stage packs its files, AMBERHOME or tleap on PATH there)"
        end
        issue(out, "info", "the CP library and parameters are generated from AmberTools' RNA.lib and "
            .. "parm10.dat " .. when, {"cp_source"})
    end
    if cp_frcmod(s) and #extra_lines(s.extra_libs) == 0 then
        local new_types = frcmod_new_types(strip(s.cp_frcmod), ctx)
        if #new_types > 0 then
            issue(out, "warning", "the CP frcmod defines atom types " .. join(new_types, ", ") .. " that the "
                .. "standard RNA library (RNA.lib: O2 / OS) does not use, so the CP "
                .. "correction has no effect; add a CP residue library under 'Extra "
                .. "residue libraries'", {"cp_frcmod", "extra_libs"})
        end
    end
    if cp_frcmod(s) and s.nbfix19 then  -- AM-03
        issue(out, "warning", O4_WARNING, {"cp_source", "nbfix19"})
    end
    if s.rna_ff == "shaw" and s.water ~= "tip4pd" and s.water ~= "none" then
        issue(out, "warning", "the DESRES RNA force field was parameterised with TIP4P-D water", {"rna_ff", "water"})
    end
    if not solvated(s) then
        issue(out, "warning", "no solvent box: the topology is for gas-phase / implicit "
            .. "solvent use; periodic MD stages will not run", {"water"})
    else
        local w = common.water(s.water)
        if s.mg_model == "1264" and w.frcmod_1264 == "" then
            issue(out, "error", "AmberTools has no 12-6-4 ion parameters for " .. w.label, {"mg_model", "water"})
        end
        if s.mg_model == "1264" and s.mg_count == 0 then
            issue(out, "warning", "12-6-4 is selected but no Mg²⁺ is added; it only matters "
                .. "when the input already contains MG ions", {"mg_model", "mg_count"})
        end
        if mg_model_name(s.mg_model) ~= nil then
            extend(out, check_mg_pairs(s))
        end
        if s.buffer < 10.0 then
            issue(out, "warning", "a buffer below 10 Å can let periodic images of the RNA interact", {"buffer"})
        end
        if not s.neutralize and s.mg_count ~= 0 and not s.mg_balance then
            issue(out, "warning", "the box is not neutralised and Mg²⁺ is not balanced: "
                .. "PME will use a net-charge background", {"neutralize"})
        end
    end
    if s.two_pass then
        issue(out, "info", "the L-RNA names are applied before tleap, so a single pass gives the "
            .. "same topology; the two-pass build is kept for set-ups that need the "
            .. "dry intermediate files", {"two_pass"})
    end
    extend(out, check_lrna(s, ctx))
    extend(out, check_virtual(s, ctx))
    extend(out, check_protonated(s, ctx))  -- CH-24
    local structure = ctx.value("structure")
    if not s.prep and structure ~= nil and structure.source ~= "" then
        issue(out, "info", "the PDB from " .. structure.source_label .. " is used as is; models from Rosetta usually "
            .. "need 'Prepare the PDB for tleap'", {"prep"})
    end
    if s.hmr then
        issue(out, "info", "with hydrogen mass repartitioning the MD stages can use dt = 0.004 ps", {"hmr"})
    end
    extend(out, check_water(s))
    if s.nbfix19 and not s.split_types and solvated(s) then  -- D9: MDATK 0.0.5.1's warning
        issue(out, "warning", SPLIT_WARNING, {"split_types"})
    end
    return out
end

-- ---- output values ---------------------------------------------------------------------------------

local SKIP = {}
for _, name in ipairs({"HOH", "WAT", "SOL", "NA", "NA+", "CL", "CL-", "K", "K+", "MG", "MG2", "ZN", "CA"}) do
    SKIP[name] = true
end

-- WG-06 (MDATK 0.1.0 count_solute_residues): residues as tleap reads them (a new residue wherever the
-- name, chain or number changes or a TER intervenes), without water and ions; nil when unreadable.
-- WG-29: water is what `pdb prep` removes as water (mdb.chem.is_water: prep_pdb.WATERS and WG-25's
-- names), and with drop_virtual (MDATK 0.1.0) the virtual residues the preparation removes do not count
local function count_solute_residues(handle, drop_virtual)
    local ok, content = try(mdb.read_text, handle)
    if not ok then
        return nil
    end
    local count, last = 0, nil
    local slice = text.utf8.slice
    local lines = lines_of(content)
    for k, line in ipairs(lines) do
        local ended = k < #lines  -- the line had its newline (Python's line includes it)
        if k == #lines and line == "" then
            break
        end
        if line:sub(1, 6) == "ENDMDL" then
            break
        end
        if line:sub(1, 3) == "TER" then
            last = nil
        elseif (line:sub(1, 6) == "ATOM  " or line:sub(1, 6) == "HETATM")
                and text.utf8.len(line) + (ended and 1 or 0) >= 26 then
            local name = strip(slice(line, 17, 21)):upper()
            if not (SKIP[name] or mdb.chem.is_water(name)
                    or (drop_virtual and VIRTUAL[strip(slice(line, 17, 20)):upper()] == true)) then
                local key = name .. "\0" .. slice(line, 21, 22) .. "\0" .. slice(line, 22, 27)
                if key ~= last then
                    count = count + 1
                    last = key
                end
            end
        end
    end
    if count == 0 then
        return nil
    end
    return count
end

local function output_values(s, ctx)
    local nres = nil
    local handle = ctx.existing("structure")
    if handle then
        nres = count_solute_residues(handle, s.prep and s.drop_virtual)
    end
    local function data(more)
        local d = mdb.dict{{"nbfix", s.nbfix19 or s.bph0}, {"hmr", s.hmr},
                           {"c4", solvated(s) and s.mg_model == "1264"},
                           {"mg_pairs", mg_pairs(s) and mg_model_name(s.mg_model) or ""},
                           {"box", solvated(s)}, {"solute_residues", nres or mdb.null},
                           {"forcefield", s.rna_ff}, {"water", s.water},
                           {"four_site_water", common.four_site(s.water)},
                           {"box_shape", solvated(s) and s.box or ""}, {"pbradii", pbradii(s)}}
        for _, kv in ipairs(more or {}) do
            d[kv[1]] = kv[2]
        end
        return d
    end
    local out = mdb.dict()
    out.topology = mdb.port({ctx.from_own(final_topology(s, ctx))}, "parm7", data())
    out.coordinates = mdb.port({ctx.own("tleap", "rst7")}, "rst7", data({{"velocities", false}}))
    if s.save_pdb then
        out.pdb = mdb.port({ctx.own("tleap", "pdb")}, "pdb", data())
    end
    if s.two_pass then
        local dry_top = lj_mods(s) and "parmed-dry" or "tleap-dry"
        out.dry_topology = mdb.port({ctx.own(dry_top, "parm7")}, "parm7",
            data({{"box", false}, {"c4", false}, {"hmr", false}, {"mg_pairs", ""}}))
        out.dry_pdb = mdb.port({ctx.own(s.lrna and "lrna-dry" or "ambpdb", "pdb")}, "pdb", data({{"box", false}}))
    end
    return out
end

-- ---- files --------------------------------------------------------------------------------------------

local function leap(s, ctx, title, pdb_in, stem, wet, save_pdb)
    local ff = common.force_field(s.rna_ff)
    local lines = {"# " .. title, "# written by " .. mdb.program .. " " .. mdb.version, "source " .. ff.leaprc}
    local is_solvated = wet and solvated(s)
    local w = common.water(s.water)
    if is_solvated then
        lines[#lines + 1] = "source " .. w.leaprc
        if s.water == "tip4p2005" then
            extend(lines, {"loadamberparams frcmod.tip4p2005", "loadOff tip4p2005box.off", "WAT = TIP4P2005",
                           "HOH = TIP4P2005"})
        end
    end
    local before_params = extra_lines(s.leap_before_params)
    extend(lines, before_params)
    local types = lrna_types(s)
    if #types > 0 then
        local declared = false
        for _, ln in ipairs(before_params) do
            if common.find(ln, "addAtomTypes") and common.find(ln, types[1]) then
                declared = true
            end
        end
        if not declared then
            local parts = {}
            for _, t in ipairs(types) do
                parts[#parts + 1] = '{ "' .. t .. '" "O" "sp3" }'
            end
            lines[#lines + 1] = "addAtomTypes { " .. join(parts, " ") .. " }"
        end
    end
    if cp_frcmod(s) then
        lines[#lines + 1] = "loadamberparams " .. strip(s.cp_frcmod)
    end
    if cp_lib(s) then
        extend(lines, {'addAtomTypes { { "OR" "O" "sp3" } }', "loadamberparams frcmod.cp", "loadOff RNA_CP.lib"})
    end
    for _, f in ipairs(extra_lines(s.extra_frcmod)) do
        lines[#lines + 1] = "loadamberparams " .. strip(f)
    end
    if is_solvated and s.mg_model == "1264" and w.frcmod_1264 ~= "" then
        lines[#lines + 1] = "loadamberparams " .. w.frcmod_1264
    end
    if is_solvated and mg_pairs(s) then
        lines[#lines + 1] = "loadamberparams " .. mg_frcmod(ctx)
    end
    for _, f in ipairs(extra_lines(s.extra_libs)) do
        lines[#lines + 1] = "loadOff " .. strip(f)
    end
    if s.pbradii ~= "default" then  -- WG-37 (MDATK 0.1.4)
        lines[#lines + 1] = "set default PBRadii " .. s.pbradii
    end
    extend(lines, extra_lines(s.leap_before_load))
    lines[#lines + 1] = 'mol = loadpdb "' .. pdb_in .. '"'
    extend(lines, extra_lines(s.leap_after_load))
    if is_solvated then
        local buf = text.fortran_float(s.buffer)
        if s.box == "oct" then
            lines[#lines + 1] = "solvateoct mol " .. w.box .. " " .. buf
        elseif s.box == "rect" then
            lines[#lines + 1] = "solvatebox mol " .. w.box .. " " .. buf
        else
            lines[#lines + 1] = "solvatebox mol " .. w.box .. " " .. buf .. " iso"
        end
        lines[#lines + 1] = ""
        if s.neutralize then
            lines[#lines + 1] = "addIonsRand mol " .. s.cation .. " 0"
        end
        if s.mg_count ~= 0 then
            lines[#lines + 1] = "addIonsRand mol MG " .. text.str(s.mg_count)
        end
        local n_cl = (s.mg_balance and 2 * s.mg_count or 0) + s.salt_pairs
        if s.salt_pairs ~= 0 then
            lines[#lines + 1] = "addIonsRand mol " .. s.cation .. " " .. text.str(s.salt_pairs)
        end
        if n_cl ~= 0 then
            lines[#lines + 1] = "addIonsRand mol Cl- " .. text.str(n_cl)
        end
        lines[#lines + 1] = ""
    end
    lines[#lines + 1] = "check mol"
    lines[#lines + 1] = "saveamberparm mol " .. stem .. ".parm7 " .. stem .. ".rst7"
    if save_pdb then
        lines[#lines + 1] = "savepdb mol " .. stem .. ".pdb"
    end
    lines[#lines + 1] = "quit"
    return join(lines, "\n") .. "\n"
end

-- D9 (MDATK 0.0.5 mg_params.frcmod_text): the ion's terms under both type names
local function frcmod_text(model, water, water_label, chloride)
    local p = mdb.mg.set(model, water)
    local f8 = function(x) return text.format(".8f", x) end
    local repr = text.repr
    local cl_rmin = p.chloride_lj[1] * 10.0 * mdb.mg.TWO_SIXTH / 2.0
    local cl_eps = p.chloride_lj[2] / mdb.mg.KJ_PER_KCAL
    local out = {mg_model_name(model), " Mg2+ for ", water_label, " water (", mdb.mg.citation(water), "); sigma ",
                 repr(p.ion[1]), " nm, epsilon ", repr(p.ion[2]), " kJ/mol"}
    if chloride then
        extend(out, {"; Cl- ", p.chloride, ": sigma ", repr(p.chloride_lj[1]), " nm, epsilon ",
                     repr(p.chloride_lj[2]), " kJ/mol"})
    end
    out[#out + 1] = "\nMASS\n"
    for _, t in ipairs(ION_TYPES) do
        out[#out + 1] = text.format("<4", t) .. " 24.305\n"
    end
    if chloride then
        out[#out + 1] = "Cl-  35.45\n"
    end
    out[#out + 1] = "\nNONB\n"
    for _, t in ipairs(ION_TYPES) do
        out[#out + 1] = "  " .. text.format("<8", t) .. " " .. f8(p.rmin_half) .. "  " .. f8(p.eps_kcal) .. "\n"
    end
    if chloride then
        out[#out + 1] = "  Cl-      " .. f8(cl_rmin) .. "  " .. f8(cl_eps) .. "\n"
    end
    out[#out + 1] = "\n"
    return join(out)
end

-- D9 (MDATK 0.0.5 mg_params.parmed_lines): the pair terms of the twins of non-standard types
local function parmed_mg_lines(model, water, water_label, frcmod, chloride, extra_types)
    local lines = mdb.mg.parmed_lines(model, water, water_label, frcmod, false)
    local p = mdb.mg.set(model, water)
    local f8 = function(x) return text.format(".8f", x) end
    if #extra_types > 0 then
        lines[#lines + 1] = "# non-standard atom types (e.g. an L-RNA library) with the terms of their chemical twin"
        for _, entry in ipairs(extra_types) do
            local ty, ref = entry[1], entry[2]
            local pair = p.rna[CP_ALIASES[ref] or ref]
            local rmin, e = mdb.mg.amber_pair(pair[1], pair[2])
            lines[#lines + 1] = "# " .. ty .. " as " .. ref
            lines[#lines + 1] = "changeLJPair :MG @%" .. ty:gsub("%*", "\\*") .. " " .. f8(rmin) .. " " .. f8(e)
        end
    end
    if chloride then
        local rmin, e = mdb.mg.amber_pair(p.mg_cl[1], p.mg_cl[2])
        lines[#lines + 1] = "# Mg2+-Cl- pair term (optimised with the " .. p.chloride .. " Cl- model)"
        lines[#lines + 1] = "changeLJPair :MG :Cl- " .. f8(rmin) .. " " .. f8(e)
    end
    return lines
end

local function parmed(s, ctx, title, out_parm, wet)
    local lines = {"#", "# " .. title, "# ParmEd input written by " .. mdb.program .. " " .. mdb.version}
    local cp = cp_lib(s)
    if s.nbfix19 and s.split_types then
        extend(lines, {"#", "# Give HO and O2 their own Lennard-Jones types so the pair changes below do not also",
                       "# apply to atom types tleap merged with them (water HW, carbonyl O)", "addLJType @%HO"})
        if not cp then
            lines[#lines + 1] = "addLJType @%O2"
        end
    end
    if s.nbfix19 then
        extend(lines, cp and common.cp_masks(mdb.amber.nbfix19_lines) or mdb.amber.nbfix19_lines)
    end
    if s.bph0 then
        extend(lines, cp and common.cp_masks(mdb.amber.bph0_lines) or mdb.amber.bph0_lines)
    end
    local types = lrna_types(s)
    if (s.nbfix19 or s.bph0) and #types > 0 then
        extend(lines, common.lrna_pair_lines(s.nbfix19, s.bph0, types[1]))
    elseif s.nbfix19 or s.bph0 then
        extend(lines, mdb.amber.lrna_note)
    end
    if wet and solvated(s) and s.mg_model == "1264" then
        extend(lines, {"#", "# 12-6-4 Lennard-Jones terms for Mg2+ (Li & Merz)",
                       "add12_6_4 :MG watermodel " .. common.water(s.water).parmed_1264
                       .. (cp and " polfile lj_1264_pol_cp.dat" or "")})
    end
    if wet and s.hmr then
        extend(lines, {"#", "# Hydrogen mass repartitioning (4 fs time steps with SHAKE)", "HMassRepartition"})
    end
    local extra = extra_lines(s.parmed_extra)
    if not wet then  -- D9: the dry topology has no ions; Mg2+ lines would select nothing
        local kept = {}
        for _, ln in ipairs(extra) do
            if not ln:lower():find(":mg%f[^%w_]") then
                kept[#kept + 1] = ln
            end
        end
        extra = kept
    end
    if #extra > 0 then
        extend(lines, {"#", "# Extra commands"})
        extend(lines, extra)
    end
    if wet and mg_pairs(s) then
        extend(lines, parmed_mg_lines(s.mg_model, s.water, common.water(s.water).label, mg_frcmod(ctx), s.mg_cl_pair,
                                      (mg_type_map(s))))
    end
    extend(lines, {"#", "outparm " .. out_parm})
    return join(lines, "\n") .. "\n"
end

local function lrna_args(s, src, dst)
    local args = {"clean", src, "-o", dst, "--scheme", "amber"}
    if strip(s.lrna_ranges) ~= "" then
        extend(args, {"--l-ranges", strip(s.lrna_ranges)})
    end
    if not s.lrna_terminals then
        args[#args + 1] = "--no-terminal-names"
    end
    for k, a in ipairs(args) do
        args[k] = text.shell_quote(a)
    end
    return join(args, " ")
end

-- after ambpdb: residue numbers and chains changed, the names come from the topology
local function lrna_args_dry(s, src, dst)
    local args = {"clean", src, "-o", dst, "--scheme", "amber", "--no-detect"}
    if not s.lrna_terminals then
        args[#args + 1] = "--no-terminal-names"
    end
    for k, a in ipairs(args) do
        args[k] = text.shell_quote(a)
    end
    return join(args, " ")
end

local function generate(s, ctx)
    local files = {}
    local n = ctx.name
    local tag = "amber-build"
    local script_name = n(tag, "sh")
    local ff = common.force_field(s.rna_ff).short_name
    local sh = text.script_header("Amber system build (" .. ff .. ") - tleap / ParmEd", ctx, s, script_name)
    local chosen = ctx.value("structure") ~= nil and ctx.value("structure").source == ""
    local pdb_in = ctx.inp("structure")
    -- WG-01: a hand-picked path as a word of a shell line
    local function word(path, is_chosen)
        return is_chosen and text.shell_quote(path) or path
    end
    local pdb_chosen = chosen
    if cp_lib(s) or (solvated(s) and s.water == "tip4p2005") then
        -- WG-33: without both, the lookup below gives "." and the message named it as the data directory
        extend(sh, {"# AmberTools data directory (from tleap on PATH when AMBERHOME is not set)",
                    '[ -n "${AMBERHOME:-}" ] || command -v tleap > /dev/null || { echo "ERROR: AmberTools not '
                    .. 'found: AMBERHOME is not set and tleap is not on PATH; set AMBERHOME or put tleap on PATH" '
                    .. '>&2; exit 1; }',
                    'AMBERHOME="${AMBERHOME:-$(dirname "$(dirname "$(readlink -f "$(command -v tleap)")")")}"',
                    '[ -f "$AMBERHOME/dat/leap/lib/RNA.lib" ] || { echo "ERROR: AmberTools data not found under '
                    .. '$AMBERHOME; set AMBERHOME" >&2; exit 1; }', ""})
    end
    local uses_mdbridge = false
    if cp_lib(s) then  -- WG-29: "$MDBRIDGE" amber cp-lib instead of MDATK's cp-lib.py
        extend(sh, {"# CP phosphate oxygen types (Steinbrecher et al. 2012): RNA_CP.lib + frcmod.cp",
                    '"$MDBRIDGE" amber cp-lib "$AMBERHOME" .', text.require_file("RNA_CP.lib", "mdbridge amber cp-lib"),
                    ""})
        uses_mdbridge = true
    end
    if solvated(s) and s.water == "tip4p2005" then  -- WG-29: "$MDBRIDGE" amber tip4p2005 (tip4p2005.py)
        extend(sh, {"# TIP4P/2005 water (Abascal & Vega 2005), derived from AmberTools' TIP4P-Ew box",
                    '"$MDBRIDGE" amber tip4p2005 "$AMBERHOME" .',
                    text.require_file("tip4p2005box.off", "mdbridge amber tip4p2005"), ""})
        uses_mdbridge = true
    end
    if s.prep then  -- WG-29: "$MDBRIDGE" pdb prep instead of MDATK's prep.py, the options as flags
        local prep_pdb = n("prep", "pdb")
        local flags = ""
        for _, f in ipairs({{not s.strip_5p, "--keep-5p"}, {not s.gap_ter, "--no-gap-ter"},
                            {not s.strip_water, "--keep-water"}, {not s.drop_virtual, "--keep-virtual"}}) do
            if f[1] then
                flags = flags .. " " .. f[2]
            end
        end
        extend(sh, {"# Prepare the starting structure for tleap (hydrogens, 5'-phosphates, TER records)",
                    '"$MDBRIDGE" pdb prep ' .. word(pdb_in, pdb_chosen) .. " " .. prep_pdb .. flags,
                    text.require_file(prep_pdb, "mdbridge pdb prep"), ""})
        pdb_in, pdb_chosen = prep_pdb, false
        uses_mdbridge = true
    end
    if s.lrna then  -- D3: "$MDBRIDGE" pdb clean instead of MDATK's embedded pdbtools.py
        local named = n("lrna", "pdb")
        extend(sh, {"# L-RNA residue names from the sugar chirality (C1'/C3'/C4'): LA/LC/LG/LU, LA5/LA3 ...",
                    '"$MDBRIDGE" pdb ' .. lrna_args(s, pdb_in, named),
                    text.require_file(named, "mdbridge pdb clean"), ""})
        pdb_in, pdb_chosen = named, false
        uses_mdbridge = true
    end
    local lj = lj_mods(s)
    local mod_names = {}
    if s.nbfix19 then
        mod_names[#mod_names + 1] = "NBfix19"
    end
    if s.bph0 then
        mod_names[#mod_names + 1] = "0BPh"
    end
    if #extra_lines(s.parmed_extra) > 0 then
        mod_names[#mod_names + 1] = "extra commands"
    end
    local mods = join(mod_names, " + ")
    if s.two_pass then
        local dry = n("tleap-dry")
        files[#files + 1] = mdb.file(n("tleap-dry", "leap"), leap(s, ctx,
            "Dry build (" .. ff .. ") for project " .. ctx.project .. ", step " .. text.format("02d", ctx.step),
            pdb_in, dry, false, false), "input", "dry tleap input")
        extend(sh, {"# First parameterisation (dry), " .. ff, "rm -f " .. dry .. ".parm7 " .. dry .. ".rst7",
                    "tleap -f " .. dry .. ".leap | tee " .. dry .. ".log", text.require_file(dry .. ".parm7", "tleap (dry)"),
                    ""})
        local dry_top = dry .. ".parm7"
        if lj then
            local pm = n("parmed-dry")
            files[#files + 1] = mdb.file(n("parmed-dry", "in"),
                parmed(s, ctx, mods .. " on the dry topology", pm .. ".parm7", false), "input")
            extend(sh, {"# Edit parameters: " .. mods, "parmed -O " .. dry .. ".parm7 -i " .. pm .. ".in 2>&1 | tee "
                        .. pm .. ".log", text.require_file(pm .. ".parm7", "ParmEd"), ""})
            dry_top = pm .. ".parm7"
        end
        local amb = n("ambpdb", "pdb")
        extend(sh, {"# PDB of the dry system (ambpdb writes standard D-RNA residue names)",
                    "ambpdb -p " .. dry_top .. " -c " .. dry .. ".rst7 > " .. amb, text.require_file(amb, "ambpdb"), ""})
        pdb_in = amb
        if s.lrna then
            local out_pdb = n("lrna-dry", "pdb")
            extend(sh, {"# Amber names of the dry topology (ambpdb renumbers residues and drops chain ids)",
                        '"$MDBRIDGE" pdb ' .. lrna_args_dry(s, amb, out_pdb),
                        text.require_file(out_pdb, "mdbridge pdb clean"), ""})
            pdb_in = out_pdb
        end
    end
    if mg_pairs(s) then
        local name = mg_model_name(s.mg_model)
        files[#files + 1] = mdb.file(mg_frcmod(ctx), frcmod_text(s.mg_model, s.water, common.water(s.water).label,
            s.water == "tip4p2005"), "input", name .. " Mg2+ Lennard-Jones parameters (replace Li & Merz 12-6)")
    end
    local wet = n("tleap")
    local what = solvated(s) and "Solvate and add ions" or "Build the topology"
    files[#files + 1] = mdb.file(n("tleap", "leap"), leap(s, ctx,
        what .. " (" .. ff .. ") for project " .. ctx.project .. ", step " .. text.format("02d", ctx.step), pdb_in, wet,
        true, s.save_pdb), "input", "tleap input")
    extend(sh, {"# " .. what, "rm -f " .. wet .. ".parm7 " .. wet .. ".rst7", "tleap -f " .. wet .. ".leap | tee "
                .. wet .. ".log", text.require_file(wet .. ".parm7", "tleap"), ""})
    local final = wet .. ".parm7"
    if wet_parmed(s) then
        local pm = n("parmed")
        local mg = ""
        if solvated(s) and s.mg_model == "1264" then
            mg = "12-6-4"
        elseif mg_pairs(s) then
            mg = mg_model_name(s.mg_model) .. " pairs"
        end
        local wet_mods = {}
        for _, m in ipairs({mods, mg, s.hmr and "HMR" or ""}) do
            if m ~= "" then
                wet_mods[#wet_mods + 1] = m
            end
        end
        files[#files + 1] = mdb.file(n("parmed", "in"),
            parmed(s, ctx, join(wet_mods, " + ") .. " on the solvated topology", pm .. ".parm7", true), "input")
        extend(sh, {"# " .. ((s.two_pass and lj) and "Re-apply" or "Apply") .. " " .. join(wet_mods, " + "),
                    "parmed -O " .. wet .. ".parm7 -i " .. pm .. ".in 2>&1 | tee " .. pm .. ".log",
                    text.require_file(pm .. ".parm7", "ParmEd"), ""})
        final = pm .. ".parm7"
    end
    extend(sh, {'echo "Topology: ' .. final .. "  Coordinates: " .. wet .. '.rst7"', ""})
    local script = join(sh, "\n")
    if uses_mdbridge then
        script = common.insert_mdbridge(script, ctx)
    end
    files[#files + 1] = mdb.file(script_name, script, "run", "runs tleap / ParmEd")
    return files
end

-- ---- ports, box text, citations -----------------------------------------------------------------------

local function output_ports(s)
    local ports = {{name = "topology", label = "Topology (parm7)", kinds = {"parm7"}},
                   {name = "coordinates", label = "Coordinates (rst7)", kinds = {"rst7"}}}
    if s.save_pdb then
        ports[#ports + 1] = {name = "pdb", label = "System PDB", kinds = {"pdb"}}
    end
    if s.two_pass then
        ports[#ports + 1] = {name = "dry_topology", label = "Dry topology (parm7)", kinds = {"parm7"}}
        ports[#ports + 1] = {name = "dry_pdb", label = "Dry PDB (after renaming)", kinds = {"pdb"}}
    end
    return ports
end

local FF_RESOURCES = {ol3cp = {"ol3", "cp"}, ol3 = {"ol3"}, ljbb = {"ol3", "ljbb"}, roc = {"roc"}, yil = {"yil"},
                      shaw = {"shaw"}}

local function resources(s)
    local out = {"ambertools"}
    extend(out, FF_RESOURCES[s.rna_ff])
    if solvated(s) then
        out[#out + 1] = "water_" .. s.water
        local charmm = charmm22_ions(s)
        if charmm then  -- WG-22: one parameter set for all of the box's ions
            out[#out + 1] = "ions_charmm22"
        elseif s.neutralize or s.salt_pairs ~= 0 or (s.mg_balance and s.mg_count ~= 0) then
            out[#out + 1] = "ions_jc"
        end
        if s.mg_count ~= 0 and s.mg_model == "126" then
            if not charmm then
                out[#out + 1] = "ions_lm126"
            end
        elseif s.mg_model == "1264" then
            out[#out + 1] = "ions_lm1264"
        elseif mg_pairs(s) then
            out[#out + 1] = mdb.mg.resource(s.mg_model, s.water)
        end
    end
    if wet_parmed(s) or (s.two_pass and lj_mods(s)) then
        out[#out + 1] = "parmed"
    end
    for _, r in ipairs({{"nbfix19", s.nbfix19}, {"bph0", s.bph0}, {"hmr", s.hmr}}) do
        if r[2] then
            out[#out + 1] = r[1]
        end
    end
    local libs = (s.extra_libs .. s.extra_frcmod):lower()
    if s.lrna and (strip(s.lrna_ranges) ~= "" or common.find(libs, "lrna")) then
        out[#out + 1] = "lrna"
    end
    return out
end

local function describe(s)
    local parts = {common.force_field(s.rna_ff).short_name}
    if solvated(s) then
        parts[#parts + 1] = common.water(s.water).label
    end
    local mods = {}
    for _, m in ipairs({{"NBfix19", s.nbfix19}, {"0BPh", s.bph0}, {"HMR", s.hmr}}) do
        if m[2] then
            mods[#mods + 1] = m[1]
        end
    end
    if #mods > 0 then
        parts[#parts + 1] = join(mods, "+")
    end
    if solvated(s) and s.mg_model ~= "126" then
        parts[#parts + 1] = mg_model_name(s.mg_model) or "12-6-4 Mg"
    end
    if s.two_pass then
        parts[#parts + 1] = "two-pass"
    end
    if s.lrna and strip(s.lrna_ranges) ~= "" then
        parts[#parts + 1] = "L-RNA " .. strip(s.lrna_ranges)
    end
    return join(parts, ", ")
end

return {
    api = 1,
    version = "1.0",
    name = "amber-build",
    output_ports = output_ports,
    check = check,
    output_values = output_values,
    generate = generate,
    describe = describe,
    resources = resources,
}
