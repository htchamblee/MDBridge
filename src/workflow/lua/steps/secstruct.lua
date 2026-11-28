-- Secondary structures for the generators (MDATK v0.0.4.1 mdatk/workflows/amber.py:
-- secondary_structure, restraint_pairs, restraint_window, MDATK's own code, ported), shared by the
-- step types that read a dot-bracket: amber-restraints, simrna, phenix-rsr (and whoever needs the
-- same rules). Read it with
--
--   local secstruct = mdb.require("secstruct")
--
-- Interface (stable; milestone 7 W2-A):
--
--   secstruct.secondary_structure(s, ctx, port)  -> model or nil, source, issues
--       The secondary structure for restraints: a connected / chosen file on `port` (default
--       "secstruct") wins over the typed settings s.sequence / s.dotbracket. `model` is an
--       mdb.rna model ({chains, dotbracket, pairs}), `source` says where it came from ("typed
--       secondary structure", the file's name, or the producing step's label), `issues` is a list of
--       mdb.issue records (the caller appends them to its own). MDATK's messages; WG-10 (MDATK
--       0.1.0): a file with the dot-bracket line only and no sequence typed is the error "the
--       secondary-structure file has no sequence line: type the sequence".
--   secstruct.restraint_pairs(model, s)          -> pairs, issues
--       The restrainable pairs {i, j, type} (tuples) of model with s.wobble, and the info / warning /
--       error issues of MDATK's restraint_pairs (mdb.restraints.pairs, restraints.hpp).
--   secstruct.restraint_window(s)                -> "r1=2.3, r2=2.7, r3=3.2, r4=3.7, rk2=10.0, rk3=10.0,"
--   secstruct.pair_count(model)                  -> the number of base pairs (len(model.pairs))
--   secstruct.basename(path)                     -> os.path.basename(path)

local M = {api = 1, version = "1.0", module = "secstruct"}

local strip = mdb.text.strip

function M.basename(path)
    local name = path:match("[^/]*$")
    return name
end

function M.pair_count(model)
    return #model.pairs
end

local function caught(e, ...)
    -- an mdb error of one of the given Python classes (MDATK's `except (OSError, ValueError)`)
    if type(e) == "table" and e.type ~= nil then
        for _, name in ipairs({...}) do
            if e.type == name then
                return true
            end
        end
    end
    return false
end

-- amber.secondary_structure(s, ctx, port) with WG-10
function M.secondary_structure(s, ctx, port)
    port = port or "secstruct"
    local issues = {}
    local value = ctx.value(port)
    if value ~= nil and #value.paths > 0 then
        local given = value.data.rna_model
        if given ~= nil and given ~= mdb.null then
            local label = value.source_label
            if label == "" then
                label = "connected file"
            end
            return given, label, issues
        end
        local handle = ctx.existing(port)
        if handle == nil then
            issues[#issues + 1] = mdb.issue("error", "the secondary-structure file must exist when the files are "
                .. "written (or connect a step that knows it)", {"input:" .. port})
            return nil, "", issues
        end
        local name = M.basename(handle.path)
        local ok, model = pcall(function()
            local lines = {}
            for _, ln in ipairs(mdb.text.splitlines(mdb.read_text(handle))) do
                if strip(ln) ~= "" and ln:sub(1, 1) ~= ">" then
                    lines[#lines + 1] = strip(ln)
                end
            end
            local seq_text = s.sequence or ""
            if #lines >= 2 and strip(seq_text) == "" then
                seq_text = lines[2]
            end
            return mdb.rna.build_model(seq_text, lines[1] or "")
        end)
        if not ok then
            if not caught(model, "OSError", "ValueError") then
                error(model, 0)
            end
            issues[#issues + 1] = mdb.issue("error", "cannot read " .. name .. ": " .. mdb.error_message(model),
                {"input:" .. port})
            return nil, "", issues
        end
        if #model.chains == 0 then  -- WG-10 (MDATK 0.1.0)
            issues[#issues + 1] = mdb.issue("error", "the secondary-structure file has no sequence line: type the sequence",
                {"sequence", "input:" .. port})
            return nil, "", issues
        end
        return model, name, issues
    end
    if strip(s.dotbracket or "") == "" then
        return nil, "", issues
    end
    local ok, model = pcall(mdb.rna.build_model, s.sequence or "", s.dotbracket or "")
    if not ok then
        if not caught(model, "ValueError") then
            error(model, 0)
        end
        issues[#issues + 1] = mdb.issue("error", mdb.error_message(model), {"sequence", "dotbracket"})
        return nil, "", issues
    end
    if #model.chains == 0 then
        issues[#issues + 1] = mdb.issue("error", "enter the sequence for the secondary structure", {"sequence"})
        return nil, "", issues
    end
    return model, "typed secondary structure", issues
end

function M.restraint_pairs(model, s)
    return mdb.restraints.pairs(model, s)
end

function M.restraint_window(s)
    return mdb.restraints.window(s)
end

return M
