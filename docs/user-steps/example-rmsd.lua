-- An example user step type for MDBridge's Project Planner (docs/user-steps.md): it writes a cpptraj
-- input that computes the RMSD of a trajectory to its first frame (or to a structure you pick), and
-- a script that runs it. Copy it into a project's steps/ directory or your own user directory and change it.
--
-- A user step declares everything about itself: its name, label, ports and settings (sections, with
-- the same fields as the built-in step types), and the functions the planner calls. It runs in a
-- sandbox: it cannot open files, start programs or read the clock; it gets the planner's context
-- (`ctx`) and MDBridge's helpers (`mdb`), and it returns the files to write.

local text = mdb.text

return {
  api = 1,              -- the version of MDBridge's Lua API this file is written for
  version = "1.0",      -- this file's own version (the step log records it with the file's SHA-256)

  name = "example-rmsd",  -- the step type's key in project files; never a built-in step's name
  label = "RMSD (cpptraj, example)",
  category = "Analysis",
  tag = "rmsd",           -- the step directory (NN_rmsd) and the default file tag
  description = "RMSD of a trajectory with cpptraj. An example of a user step type.",

  inputs = {
    {name = "topology", label = "Topology", kinds = {"parm7"}},
    {name = "trajectory", label = "Trajectory", kinds = {"nc"}, multiple = true},
  },
  outputs = {
    {name = "rmsd", label = "RMSD data", kind = "text"},
  },

  sections = {
    {key = "main", title = "RMSD", options = {
      {key = "mask", label = "Atoms", kind = "text", default = "@P",
       tooltip = "cpptraj atom mask of the atoms to fit and measure"},
      {key = "reference", label = "Reference", kind = "radio", default = "first",
       choices = {{"first", "First frame"}, {"file", "A structure file"}}},
      {key = "reference_file", label = "Reference structure", kind = "file", default = "",
       requires = {reference = "file"}, tooltip = "a PDB file with the same atoms"},
      {key = "cpptraj", label = "cpptraj program", kind = "text", default = "cpptraj"},
    }},
  },
  path_settings = {"reference_file"},  -- written relative to the project file

  -- Problems of the settings and inputs: errors stop the step's files from being written. (The plan
  -- itself reports inputs that are neither connected nor chosen, unless the port is optional.)
  check = function(s, ctx)
    local issues = {}
    if text.strip(s.mask) == "" then
      issues[#issues + 1] = mdb.issue("error", "give the atoms to measure", {"mask"})
    end
    if s.reference == "file" and ctx.path_kind("reference_file") ~= "file" then
      issues[#issues + 1] = mdb.issue("warning", "the reference structure is not there (yet)", {"reference_file"})
    end
    return issues
  end,

  -- The files the step's outputs will be (paths inside the plan directory).
  output_values = function(s, ctx)
    return {rmsd = mdb.port({ctx.own("rmsd", "dat")}, "text")}
  end,

  -- The files to write, relative to the step directory; "run" marks the script the master script runs.
  generate = function(s, ctx)
    local input = ctx.name("rmsd", "in")
    local script = ctx.name("rmsd", "sh")
    local lines = {"parm " .. ctx.inp("topology")}
    for _, path in ipairs(ctx.inps("trajectory")) do
      lines[#lines + 1] = "trajin " .. path
    end
    local reference = "first"
    if s.reference == "file" then
      lines[#lines + 1] = "reference " .. ctx.rel(s.reference_file) .. " [ref]"
      reference = "ref [ref]"
    end
    lines[#lines + 1] = "rms " .. reference .. " " .. text.strip(s.mask) .. " out " .. ctx.name("rmsd", "dat")
    lines[#lines + 1] = "run"
    local sh = text.script_header("RMSD (example user step)", ctx, s, script)
    sh[#sh + 1] = text.shell_quote(text.strip(s.cpptraj)) .. " -i " .. input
    sh[#sh + 1] = ""
    return {
      mdb.file(input, table.concat(lines, "\n") .. "\n", "input", "cpptraj input"),
      mdb.file(script, table.concat(sh, "\n"), "run", "runs cpptraj"),
    }
  end,

  -- The short text on the planner's box.
  describe = function(s)
    return "RMSD of " .. text.strip(s.mask)
  end,

  -- The programs it uses, for the citation table (ids MDBridge knows, e.g. "cpptraj").
  resources = function(s)
    return {"cpptraj"}
  end,
}
