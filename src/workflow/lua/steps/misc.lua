-- The planner steps that write no files (MDATK v0.0.4.1 mdatk/workflows/misc.py): a note on the
-- canvas, an existing input file, and the analysis box that links a plan's topology and trajectory
-- to this project. Their schemas are core's (step_types.inc, owner decision D2).

local text = mdb.text

-- os.path.basename (POSIX, as MDATK writes plans)
local function basename(path)
  return (string.match(path, "([^/]*)$"))
end

local note = {
  name = "note",
  describe = function(s)
    local lines = text.splitlines(text.strip(s.text or ""))
    if #lines > 0 then
      return lines[1]
    end
    return "(empty note)"
  end,
}

local input_file = {
  name = "input-file",
  -- the output's label and kind follow the chosen kind (FILE_KINDS)
  output_ports = function(s)
    local kind = s.kind or ""
    local known = mdb.file_kinds[kind]
    local label = known and known.label or kind
    if kind == "" then
      kind = "pdb"
    end
    return { { name = "file", label = label, kinds = { kind } } }
  end,
  check = function(s, ctx)
    local path = text.strip(s.path or "")
    if path == "" then
      return { mdb.issue("error", "choose the file", { "path" }) }
    end
    -- os.path.exists(os.path.abspath(os.path.expanduser(path))); a folder is not a file to feed a
    -- step, so it counts as missing (RF-04).
    -- PROVISIONAL (W2-D report): the path is a setting, not an input port, so no ctx.existing handle
    -- reaches it; ctx.existing_path is the only probe the API has until the hardening of the API
    -- gives settings of kind "file" (path_settings) one
    if ctx.existing_path(mdb.hand_picked_path(path)) == nil then
      return { mdb.issue("warning", "file not found (yet): " .. path, { "path" }) }
    end
    return {}
  end,
  output_values = function(s, ctx)
    local path = text.strip(s.path or "")
    if path == "" then
      return {}
    end
    local kind = s.kind or ""
    if kind == "" then
      kind = "pdb"
    end
    -- the file itself, absolute (MDATK's recorded output: a hand-picked file outside the plan
    -- folder). PROVISIONAL (W2-D report): the hardening of mdb.port (relative paths inside the plan
    -- root) needs an exception for this step type, which only names a file chosen by hand
    return { file = mdb.port({ mdb.hand_picked_path(path) }, kind) }
  end,
  describe = function(s)
    local name = basename(s.path or "")
    if name == "" then
      return "(no file chosen)"
    end
    return name
  end,
}

local analysis = {
  name = "mdatk",
  check = function(s, ctx)
    local out = {}
    for _, port in ipairs({ "topology", "trajectory" }) do
      local value = ctx.value(port)
      if value ~= nil and value.source ~= "" then
        out[#out + 1] = mdb.issue("info", port .. " comes from " .. value.source_label ..
          "; the file exists once that step has run", {})
      end
    end
    return out
  end,
  describe = function(s)
    return "analyse in this project"
  end,
}

return { api = 1, version = "1.0", steps = { note, input_file, analysis } }
