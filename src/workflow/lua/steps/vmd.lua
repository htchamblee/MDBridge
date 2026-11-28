-- The VMD step type (MDATK v0.0.4.1 mdatk/workflows/vmd.py, ported; milestone 7 W2-B): a Tcl script
-- that loads a topology / trajectory, draws the RNA with one representation per residue group (in the
-- group colours), optionally aligns frames, and renders a snapshot or movie frames; and the shell
-- script that starts VMD (and joins movie frames with ffmpeg). The schema is core's (D2).
--
-- MDBridge's changes (docs/DIFFERENCES.md): WG-09, a movie script removes the frames of an earlier run
-- first; GV-01, a residue-group colour that is not six hexadecimal digits is drawn grey; GV-02, a
-- residue group's chain qualifiers are kept (MDATK 0.0.10).

local text = mdb.text
local fmt = text.format

local TAG = "vmd"

local STYLE_PARAMS = {
  NewCartoon = "NewCartoon 0.300000 10.000000 4.100000 0",
  Licorice = "Licorice 0.300000 12.000000 12.000000",
  Ribbons = "Ribbons 0.300000 10.000000 2.000000",
  Tube = "Tube 0.300000 10.000000",
  Surf = "Surf 1.400000 0.000000",
  QuickSurf = "QuickSurf 1.000000 0.500000 1.000000 1.000000",
  VDW = "VDW 1.000000 12.000000",
  CPK = "CPK 1.000000 0.300000 12.000000 12.000000",
  Lines = "Lines 1.000000",
}
local TRAJ_TYPES = {[".nc"] = "netcdf", [".ncdf"] = "netcdf", [".mdcrd"] = "crdbox", [".crd"] = "crdbox",
                    [".xtc"] = "xtc", [".trr"] = "trr", [".dcd"] = "dcd", [".pdb"] = "pdb"}
local TOP_TYPES = {[".parm7"] = "parm7", [".prmtop"] = "parm7", [".top"] = "parm7", [".gro"] = "gro",
                   [".pdb"] = "pdb", [".psf"] = "psf", [".mol2"] = "mol2"}
local COLOR_IDS = {23, 24, 25, 26, 27, 28, 29, 30, 31, 32}  -- free VMD colour ids redefined to the group colours

-- Python's truth value of a port-data fact
local function truthy(v)
  if v == nil or v == false or v == mdb.null or v == 0 or v == "" then
    return false
  end
  return true
end

local function append(list, items)
  for _, item in ipairs(items) do
    list[#list + 1] = item
  end
  return list
end

-- posixpath.splitext(path)[1]: the extension of the last path component ("" for ".bashrc")
local function extension(path)
  local base = path:match("[^/]*$")
  local stem, ext = base:match("^(.-)(%.[^.]*)$")
  if ext == nil or not stem:find("[^.]") then
    return ""
  end
  return ext
end

-- A residue group's ranges as a VMD selection (GV-02, MDATK 0.0.10's residue_selection): '1-12, 20'
-- -> 'resid 1 to 12 20', 'A:30-40' -> 'chain A and resid 30 to 40', items of several chains (or with
-- and without one) '(resid 1 to 12) or (chain A and resid 30 to 40)'; "" when an item is not a number
-- or a range. Residue numbers are ASCII digits.
local function residue_selection(residues)
  local chains, by_chain = {}, {}  -- the chains in the order given ("": none), their resid items
  for _, tok in ipairs(text.split(((residues or ""):gsub(",", " ")))) do
    local chain, first, last = tok:match("^([A-Za-z][A-Za-z0-9]*):(%-?%d+)[%-:](%-?%d+)$")
    if chain == nil then
      chain, first = tok:match("^([A-Za-z][A-Za-z0-9]*):(%-?%d+)$")
    end
    if chain == nil then  -- unqualified, or a qualifier VMD has no chain for: read as before
      chain = ""
      local plain = tok:match("[^:]*$")
      first, last = plain:match("^(%-?%d+)%-(%-?%d+)$")
      if first == nil then
        first = plain:match("^(%-?%d+)$")
      end
      if first == nil then
        return ""
      end
    end
    if by_chain[chain] == nil then
      chains[#chains + 1] = chain
      by_chain[chain] = {}
    end
    local items = by_chain[chain]
    items[#items + 1] = last ~= nil and (first .. " to " .. last) or first
  end
  local parts = {}
  for _, chain in ipairs(chains) do
    local resid = "resid " .. table.concat(by_chain[chain], " ")
    parts[#parts + 1] = chain ~= "" and ("chain " .. chain .. " and " .. resid) or resid
  end
  if #parts == 1 then
    return parts[1]
  end
  for k, part in ipairs(parts) do
    parts[k] = "(" .. part .. ")"
  end
  return table.concat(parts, " or ")
end

-- "#rrggbb" -> the three fractions (grey for anything else: GV-01)
local function hex_rgb(color)
  local c = ((color ~= "" and color or "#888888"):gsub("^#+", ""))
  local r, g, b = c:match("^(%x%x)(%x%x)(%x%x)$")
  if r == nil then
    return 0.5, 0.5, 0.5
  end
  return tonumber(r, 16) / 255.0, tonumber(g, 16) / 255.0, tonumber(b, 16) / 255.0
end

local function tcl_quote(s)
  return "{" .. s:gsub("{", "("):gsub("}", ")") .. "}"
end

local function field(group, key)
  local v = group[key]
  if v == nil or v == mdb.null then
    return ""
  end
  return text.str(v)
end

-- the residue groups with residue ranges
local function drawn_groups(ctx)
  local out = {}
  for _, g in ipairs(ctx.groups) do
    if residue_selection(field(g, "residues")) ~= "" then
      out[#out + 1] = g
    end
  end
  return out
end

local function output_ports(s)
  if s.render == "interactive" then
    return {}
  end
  return {{name = "image", label = s.render == "movie" and "Movie (mp4)" or "Image (tga)", kinds = {"image"}}}
end

local function output_values(s, ctx)
  if s.render == "snapshot" then
    return {image = mdb.port({ctx.own(TAG, "tga")}, "image")}
  end
  if s.render == "movie" then
    return {image = mdb.port({ctx.own("movie", "mp4")}, "image")}
  end
  return {}
end

local function resources(s)
  local out = {"vmd"}
  local rendered = s.render == "snapshot" or s.render == "movie"
  if rendered and s.renderer == "TachyonInternal" then
    out[#out + 1] = "tachyon"
  end
  if s.render == "movie" then
    out[#out + 1] = "ffmpeg"
  end
  return out
end

local function describe(s)
  return s.rna_style .. ", " .. s.render
end

local function check(s, ctx)
  local out = {}
  local function issue(level, message, keys)
    out[#out + 1] = mdb.issue(level, message, keys)
  end
  local top = ctx.inp("topology")
  local trajs = ctx.inps("trajectory")
  if top ~= "" and TOP_TYPES[text.lower(extension(top))] == nil then
    issue("warning", "unknown topology type " .. extension(top) .. "; VMD may need an explicit type",
          {"input:topology"})
  end
  for _, t in ipairs(trajs) do
    if TRAJ_TYPES[text.lower(extension(t))] == nil then
      issue("warning", "unknown trajectory type " .. extension(t), {"input:trajectory"})
    end
  end
  if #trajs == 0 and s.render == "movie" then
    issue("error", "a movie needs a trajectory", {"render", "input:trajectory"})
  end
  if #trajs == 0 and (s.align or s.smooth ~= 0) then
    issue("info", "alignment and smoothing need a trajectory", {"align", "smooth"})
  end
  if (s.render == "snapshot" or s.render == "movie") and s.renderer == "snapshot" then
    issue("info", "the OpenGL snapshot renderer needs a visible VMD window; the script then starts VMD with a "
                  .. "display", {"renderer"})
  end
  if s.last ~= -1 and s.last < s.first then
    issue("error", "the last frame comes before the first", {"first", "last"})
  end
  if s.group_colors and #drawn_groups(ctx) == 0 then
    issue("info", "no residue groups with residue ranges; colouring by residue name", {"group_colors"})
  end
  if s.rna_style == "Surf" and #trajs > 0 then
    issue("info", "Surf is slow on trajectories; QuickSurf is much faster", {"rna_style"})
  end
  if s.bases and s.rna_style == "Licorice" then
    issue("info", "bases are already shown by the Licorice style", {"bases"})
  end
  if #trajs > 0 and truthy(ctx.data("topology").box) then
    issue("info", "a solvated trajectory loads slowly in VMD; a dry, imaged copy (Amber MD 'Dry, imaged "
                  .. "production trajectory') is lighter", {"input:trajectory"})
  end
  return out
end

local function tcl(s, ctx)
  local top = ctx.inp("topology")
  local trajs = ctx.inps("trajectory")
  local L = {"# VMD script written by " .. mdb.program_name .. " " .. mdb.program_version .. " for project "
             .. ctx.project .. ", step " .. fmt("02d", ctx.step), "# run: vmd -e " .. ctx.name(TAG, "tcl"), ""}
  local ttype = TOP_TYPES[text.lower(extension(top))] or "parm7"
  L[#L + 1] = "set mol [mol new " .. tcl_quote(top) .. " type " .. ttype .. " waitfor all]"
  for _, t in ipairs(trajs) do
    local typ = TRAJ_TYPES[text.lower(extension(t))] or "netcdf"
    L[#L + 1] = "mol addfile " .. tcl_quote(t) .. " type " .. typ .. " first " .. fmt("d", s.first) .. " last "
                .. fmt("d", s.last) .. " step " .. fmt("d", s.stride) .. " waitfor all"
  end
  append(L, {"", "mol delrep 0 $mol", "display resize " .. fmt("d", s.width) .. " " .. fmt("d", s.height),
             "display projection " .. s.projection, "display depthcue " .. (s.depthcue and "on" or "off"),
             "color Display Background " .. (s.background == "white" and "white" or "black"),
             "axes location Off", ""})
  local reps = {}  -- {selection, representation with parameters, colour}
  local groups = drawn_groups(ctx)
  local style = STYLE_PARAMS[s.rna_style]
  if s.group_colors and #groups > 0 then
    for k, g in ipairs(groups) do
      if k > #COLOR_IDS then
        break
      end
      local cid = fmt("d", COLOR_IDS[k])
      local r, gg, b = hex_rgb(field(g, "color"))
      L[#L + 1] = "color change rgb " .. cid .. " " .. fmt(".3f", r) .. " " .. fmt(".3f", gg) .. " " .. fmt(".3f", b)
                  .. " ;# " .. field(g, "name")
      reps[#reps + 1] = {residue_selection(field(g, "residues")), style, "ColorID " .. cid}
    end
  else
    reps[#reps + 1] = {"nucleic", style, "ResName"}
  end
  if s.bases and s.rna_style ~= "Licorice" then
    local drawn = #reps
    for k = 1, drawn do
      reps[#reps + 1] = {"(" .. reps[k][1] .. ") and nucleic and not backbone and noh",
                         "Licorice 0.200000 12.000000 12.000000", reps[k][3]}
    end
  end
  if s.ions then
    reps[#reps + 1] = {"resname MG Mg MG2", "VDW " .. fmt(".6f", s.ion_scale) .. " 12.000000", "ColorID 19"}
  end
  local selection = text.strip(s.selection)
  if selection ~= "" then
    reps[#reps + 1] = {selection, STYLE_PARAMS[s.selection_style], "Name"}
  end
  L[#L + 1] = ""
  for k, rep in ipairs(reps) do
    append(L, {"mol representation " .. rep[2], "mol color " .. rep[3], "mol selection {" .. rep[1] .. "}",
               "mol material " .. s.material, "mol addrep $mol"})
    if s.smooth ~= 0 and #trajs > 0 then
      L[#L + 1] = "mol smoothrep $mol " .. fmt("d", k - 1) .. " " .. fmt("d", s.smooth)
    end
  end
  if s.align and #trajs > 0 then
    append(L, {"", "# superpose every frame on the first",
               "set ref [atomselect $mol {" .. s.align_sel .. "} frame 0]",
               "set cur [atomselect $mol {" .. s.align_sel .. "}]",
               "set all [atomselect $mol all]",
               "set n [molinfo $mol get numframes]",
               "for {set f 0} {$f < $n} {incr f} {",
               "  $cur frame $f",
               "  $all frame $f",
               "  $all move [measure fit $cur $ref]",
               "}"})
  end
  append(L, {"", "display resetview"})
  local extra = text.extra_lines(s.extra_tcl)
  if #extra > 0 then
    append(L, {"", "# extra commands"})
    append(L, extra)
  end
  local renderer = s.renderer
  if s.render == "snapshot" then
    append(L, {"", "animate goto end", "render " .. renderer .. " " .. ctx.name(TAG, "tga"), "quit"})
  elseif s.render == "movie" then
    append(L, {"", "file mkdir frames", "set n [molinfo $mol get numframes]",
               "for {set f 0} {$f < $n} {incr f} {",
               "  animate goto $f",
               "  render " .. renderer .. " [format \"frames/frame.%05d.tga\" $f]",
               "}", "quit"})
  end
  return table.concat(L, "\n") .. "\n"
end

local function generate(s, ctx)
  local tcl_name = ctx.name(TAG, "tcl")
  local files = {mdb.file(tcl_name, tcl(s, ctx), "input", "VMD script")}
  local script = ctx.name(TAG, "sh")
  local sh = text.script_header("VMD", ctx, s, script)
  local exe = text.strip(s.vmd_exe)
  if exe == "" then
    exe = "vmd"
  end
  if s.render == "interactive" then
    sh[#sh + 1] = exe .. " -e " .. tcl_name
  else
    local batch = s.renderer == "TachyonInternal" and "-dispdev text " or ""
    if s.render == "movie" then  -- WG-09 (MDATK 0.1.0)
      append(sh, {"# the frames of an earlier run go first", "rm -f frames/frame.*.tga"})
    end
    sh[#sh + 1] = exe .. " " .. batch .. "-e " .. tcl_name
    if s.render == "movie" then
      local ffmpeg = text.strip(s.ffmpeg_exe)
      if ffmpeg == "" then
        ffmpeg = "ffmpeg"
      end
      append(sh, {"", "# join the frames into a movie",
                  ffmpeg .. " -y -framerate " .. fmt("d", s.fps) .. " -i frames/frame.%05d.tga -c:v libx264 "
                  .. "-pix_fmt yuv420p -vf \"pad=ceil(iw/2)*2:ceil(ih/2)*2\" " .. ctx.name("movie", "mp4")})
    end
  end
  sh[#sh + 1] = ""
  files[#files + 1] = mdb.file(script, table.concat(sh, "\n"), "run", "starts VMD")
  return files
end

return {
  api = 1,
  version = "1.0",
  name = "vmd",
  output_ports = output_ports,
  check = check,
  output_values = output_values,
  generate = generate,
  describe = describe,
  resources = resources,
}
