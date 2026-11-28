-- What the Amber step types share (MDATK v0.0.4.1 mdatk/workflows/amber.py, MDATK's own code,
-- ported; milestone 7 W2-A): the tables of mdb.amber by id, small Python helpers, the NBfix19 /
-- 0BPh ParmEd lines, and the MDBRIDGE lines of scripts that run MDBridge (owner decisions D3, D6).
-- Read it with
--
--   local common = mdb.require("amber_common")
--
-- Interface:
--   common.force_field(id), common.water(id)   amber.py FORCE_FIELDS[id] / WATERS[id] (label, leaprc,
--                                              short_name / box, parmed_1264, frcmod_1264)
--   common.solvated(s)                          s.water ~= "none"
--   common.four_site(water)                     water in FOUR_SITE_WATERS
--   common.DEFAULT_STRIP, common.SOLVENT_MASK
--   common.cp_masks(lines)                      _cp_masks: phosphate O2 -> OP, bridging OS -> OR
--   common.lrna_pair_lines(nbfix19, bph0, t)    lrna_pair_lines
--   common.sanitize_tag(tag)                    naming.sanitize_tag
--   common.env_has_amber(s)                     amber.env_has_amber
--   common.mdbridge_lines(ctx)                  the lines that set MDBRIDGE in a script (D3, D6)
--   common.insert_mdbridge(text, ctx)           those lines after the script header and its
--                                               environment block
--   common.join(list, sep), common.extend(list, more), common.contains(list, x),
--   common.find(text, plain), common.words(text) (re.split(r"[\s,]+", text.strip()) without empties),
--   common.basename(path)

local M = {api = 1, version = "1.0", module = "amber_common"}

local text = mdb.text

M.DEFAULT_STRIP = mdb.amber.default_strip
M.SOLVENT_MASK = mdb.amber.solvent_mask

function M.force_field(id)
    return mdb.amber.force_fields[id]
end

function M.water(id)
    return mdb.amber.waters[id]
end

function M.solvated(s)
    return s.water ~= "none"
end

function M.four_site(water)
    return M.contains(mdb.amber.four_site_waters, water)
end

function M.join(list, sep)
    return table.concat(list, sep or "")
end

function M.extend(list, more)
    for _, x in ipairs(more) do
        list[#list + 1] = x
    end
    return list
end

function M.contains(list, x)
    for _, y in ipairs(list) do
        if y == x then
            return true
        end
    end
    return false
end

-- `plain` occurs in `text` (Python's `in`)
function M.find(haystack, plain)
    return haystack:find(plain, 1, true) ~= nil
end

-- re.split(r"[\s,]+", text.strip()) with the empty parts left out
function M.words(value)
    return text.split((value:gsub(",", " ")))
end

function M.basename(path)
    return (path:match("[^/]*$"))
end

-- naming.sanitize_tag: runs of characters other than A-Z a-z 0-9 - become "-", "-" stripped from the
-- ends, "step" when nothing is left
function M.sanitize_tag(tag)
    local out = text.strip(tag or ""):gsub("[^A-Za-z0-9%-]+", "-"):gsub("^%-+", ""):gsub("%-+$", "")
    if out == "" then
        return "step"
    end
    return out
end

function M.env_has_amber(s)
    return text.strip(s.conda_env or "") ~= "" or text.strip(s.env_setup or "") ~= ""
end

-- _cp_masks: the NBfix19 / 0BPh lines for a topology with the CP types
function M.cp_masks(lines)
    local out = {}
    for _, ln in ipairs(lines) do
        if ln:sub(1, 12) == "changeLJPair" then
            ln = ln:gsub("@%%O2", "@%%OP"):gsub("@%%OS", "@%%OR")
        end
        out[#out + 1] = ln
    end
    return out
end

-- lrna_pair_lines(nbfix19, bph0, bridging): the OS pairs of NBfix19 / 0BPh again for the L-RNA
-- library's bridging type (the numbers of mdb.amber.nbfix_pairs, data/sources/nbfix)
function M.lrna_pair_lines(nbfix19, bph0, bridging)
    local t = "@%" .. bridging
    local out = {"#", "# L-RNA pairs: bridging phosphate oxygens of the L-RNA library have the type " .. bridging}
    for _, pair in ipairs(mdb.amber.nbfix_pairs) do
        local on = (pair.modification == "nbfix19" and nbfix19) or (pair.modification == "0bph" and bph0)
        if on and pair.type_j == "OS" then
            out[#out + 1] = "changeLJPair @%" .. pair.type_i .. " " .. t .. " " .. pair.rmin .. " " .. pair.epsilon
        end
    end
    return out
end

-- D3 / D6: how the scripts start MDBridge: mdb.text.mdbridge_lines (W2-C's text::mdbridgeLines, which
-- also writes an AppImage's path) where the API has it; else the lines for the program on PATH
function M.mdbridge_lines(ctx)
    if mdb.text.mdbridge_lines ~= nil then
        return mdb.text.mdbridge_lines(ctx)
    end
    return {"# MDBridge: the mdbridge program on PATH, unless MDBRIDGE names another",
            'MDBRIDGE="${MDBRIDGE:-' .. ctx.mdbridge .. '}"', ""}
end

-- the lines of `text` (split at "\n")
local function lines_of(value)
    local out = {}
    local start = 1
    while true do
        local at = value:find("\n", start, true)
        if not at then
            out[#out + 1] = value:sub(start)
            return out
        end
        out[#out + 1] = value:sub(start, at - 1)
        start = at + 1
    end
end

M.lines_of = lines_of

-- the MDBRIDGE lines after `cd "$(dirname "$0")"`, its blank line and the environment block
function M.insert_mdbridge(value, ctx)
    local lines = lines_of(value)
    local k = 1
    while lines[k] ~= nil and lines[k] ~= 'cd "$(dirname "$0")"' do
        k = k + 1
    end
    k = k + 2
    if lines[k] == "# Environment" then
        while lines[k] ~= "" do
            k = k + 1
        end
        k = k + 1
    end
    local out = {}
    for j = 1, k - 1 do
        out[#out + 1] = lines[j]
    end
    M.extend(out, M.mdbridge_lines(ctx))
    for j = k, #lines do
        out[#out + 1] = lines[j]
    end
    return table.concat(out, "\n")
end

return M
