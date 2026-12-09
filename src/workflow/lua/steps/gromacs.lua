-- The GROMACS step type (MDATK v0.0.4.1 mdatk/workflows/gromacs.py, ported; milestone 7 W2-B):
-- converts an Amber topology to GROMACS (ParmEd through the embedded convert.py helper, or acpype),
-- writes one mdp file per stage and a grompp / mdrun script for GROMACS 2024+ (workstation) or 2023.3
-- (cluster module), with production stages in a script of their own. The schema (options, sections,
-- stage templates) is core's (step_types.inc, owner decision D2).
--
-- MDBridge's changes (docs/DIFFERENCES.md): WG-01, every path of a shell line through shell_quote (a
-- hand-picked input with a space stays one word); WG-21, the posre helper takes L-DNA names (its text,
-- src/workflow/helpers/posre.py, carries MDATK 0.1.0's is_nucleic); TERM-03, the acpype check names MDBridge's
-- ParmEd conversion; WG-43 ... WG-45 (milestone 9 B1, MDATK 0.0.13 as 0.1.4.1 has it): the main script waits for
-- the production script (exit status 75, or exit 0 + <main script>.waiting), skips the conversion and the stages
-- production starts from once it has finished, runs the stages after production after the wait; the production
-- script's conda lines need MDATK_LOCAL; a stage of the main script between production stages is an error.

local text = mdb.text
local md = mdb.require("md_common")
local str, fmt, ff = text.str, text.format, text.fortran_float

-- a path as one word of a shell line (WG-01); an empty path stays empty, as MDATK writes it
local function quote(path)
  if path == "" then
    return path
  end
  return text.shell_quote(path)
end

local TAG = "gromacs"

-- Python's truth value of a port-data fact (None, False, 0, "" and empty tables are false)
local function truthy(v)
  if v == nil or v == false or v == mdb.null or v == 0 or v == "" then
    return false
  end
  if type(v) == "table" then
    for _ in mdb.sorted_pairs(v) do
      return true
    end
    return false
  end
  return true
end

local function is_none(v)
  return v == nil or v == mdb.null
end

-- naming.sanitize_tag: letters, digits and '-' only, "step" when nothing is left
local function sanitize_tag(tag)
  local t = text.strip(tag or "")
  t = (t:gsub("[^A-Za-z0-9%-]+", "-"))
  t = (t:gsub("^%-+", ""))
  t = (t:gsub("%-+$", ""))
  if t == "" then
    return "step"
  end
  return t
end

local function append(list, items)
  for _, item in ipairs(items) do
    list[#list + 1] = item
  end
  return list
end

local function stages_of(s)
  return s.stages or {}
end

-- the file tag of each stage (its name, or stage<k>)
local function tags_of(s)
  local out = {}
  for k, st in ipairs(stages_of(s)) do
    local name = st.name
    if name == nil or name == "" then
      name = "stage" .. fmt("d", k)
    end
    out[k] = sanitize_tag(name)
  end
  return out
end

local function count(list, item)
  local n = 0
  for _, x in ipairs(list) do
    if x == item then
      n = n + 1
    end
  end
  return n
end

local function dynamic(st)
  return st.integrator ~= "steep"
end

-- the topology and coordinates grompp reads (as seen from the step directory)
local function top_name(s, ctx)
  if s.convert == "none" then
    return ctx.inp("topology")
  end
  return ctx.name("convert", "top")
end

local function gro_name(s, ctx)
  if s.convert == "none" then
    return ctx.inp("coordinates")
  end
  return ctx.name("convert", "gro")
end

local function output_ports(s)
  local ports = {
    {name = "topology", label = "GROMACS topology", kinds = {"top"}},
    {name = "structure", label = "Final structure", kinds = {"gro"}},
  }
  for _, st in ipairs(stages_of(s)) do
    if dynamic(st) and st.nstxout_compressed ~= 0 then
      ports[#ports + 1] = {name = "trajectory", label = "Trajectory (xtc)", kinds = {"xtc"}, multiple = true}
      break
    end
  end
  return ports
end

local function output_values(s, ctx)
  local tags = tags_of(s)
  local out = mdb.dict()
  local top = top_name(s, ctx)
  if top ~= "" then
    local path
    if s.convert ~= "none" then
      path = ctx.from_own(top)
    else
      path = ctx.value("topology").paths[1]
    end
    out.topology = mdb.port({path}, "top")
  end
  if #tags > 0 then
    out.structure = mdb.port({ctx.own(tags[#tags], "gro")}, "gro")
  end
  local prod = {}
  for k, st in ipairs(s.stages) do
    if st.production and dynamic(st) and st.nstxout_compressed ~= 0 then
      prod[#prod + 1] = k
    end
  end
  if #prod == 0 then
    for k, st in ipairs(s.stages) do
      if dynamic(st) and st.nstxout_compressed ~= 0 then
        prod = {k}  -- the last one
      end
    end
  end
  if #prod > 0 then
    local paths = {}
    for _, k in ipairs(prod) do
      paths[#paths + 1] = ctx.own(tags[k], "xtc")
    end
    out.trajectory = mdb.port(paths, "xtc")
  end
  return out
end

local function resources(s)
  local out = {"gromacs"}
  if s.convert == "parmed" then
    out[#out + 1] = "parmed"
  elseif s.convert == "acpype" then
    out[#out + 1] = "acpype"
  end
  return out
end

local function describe(s)
  return "GROMACS " .. s.gmx_version .. ": " .. table.concat(tags_of(s), " → ")
end

local function check(s, ctx)
  local out = {}
  local function issue(level, message, keys)
    out[#out + 1] = mdb.issue(level, message, keys)
  end
  local stages = s.stages
  if #stages == 0 then
    return {mdb.issue("error", "add at least one stage", {"stages"})}
  end
  local tags = tags_of(s)
  local top_value, crd_value = ctx.value("topology"), ctx.value("coordinates")
  local top_kind = top_value and top_value.kind or ""
  local crd_kind = crd_value and crd_value.kind or ""
  if s.convert == "none" and top_kind == "parm7" then
    issue("error", "Amber files need a conversion (ParmEd or acpype)", {"convert"})
  end
  if s.convert ~= "none" and top_kind == "top" then
    issue("error", "the topology is already a GROMACS file: set conversion to 'None'", {"convert"})
  end
  if s.convert ~= "none" and crd_kind == "gro" then
    issue("error", "the conversion needs Amber coordinates (rst7)", {"convert"})
  end
  local data = ctx.data("topology")
  if truthy(data.c4) then
    issue("error", "the Amber topology uses 12-6-4 ion terms, which GROMACS cannot represent", {"input:topology"})
  end
  local loss = s.allow_nbfix_loss and "warning" or "error"
  if truthy(data.nbfix) and s.convert == "acpype" then
    -- TERM-03: MDBridge's conversion, not MDATK's
    issue(loss, "acpype drops off-diagonal Lennard-Jones pairs (NBfix19 / 0BPh) without a warning; convert "
                .. "with ParmEd (MDBridge's conversion carries them over as [ nonbond_params ])",
          {"convert", "allow_nbfix_loss"})
  end
  if truthy(data.nbfix) and s.convert == "parmed" then
    issue("info", "NBfix19 / 0BPh pairs are written as [ nonbond_params ] and 1-4 [ pairtypes ] by the "
                  .. "conversion script", {"convert"})
  end
  if truthy(data.mg_pairs) and s.convert == "acpype" then
    issue(loss, "acpype drops the " .. str(data.mg_pairs) .. " Mg²⁺ pair terms (they are off-diagonal "
                .. "Lennard-Jones pairs); convert with ParmEd", {"convert", "allow_nbfix_loss"})
  end
  if truthy(data.mg_pairs) and s.convert == "parmed" then
    issue("info", "the " .. str(data.mg_pairs) .. " Mg²⁺-RNA pair terms are written as [ nonbond_params ] by "
                  .. "the conversion script", {"convert"})
  end
  if data.box == false then
    issue("error", "the topology has no periodic box", {"input:topology"})
  end
  local warn_or_error = s.maxwarn == 0 and "error" or "warning"
  for k, st in ipairs(stages) do
    local key, label = "stages." .. fmt("d", k - 1) .. ".", "stage " .. tags[k]
    local previous = stages[k - 1]
    if count(tags, tags[k]) > 1 then
      issue("error", "stage name '" .. tags[k] .. "' is used twice", {key .. "name"})
    end
    if not dynamic(st) then
      if st.posres and k == 1 and s.convert == "none" then
        issue("info", label .. ": position restraints need POSRES includes in your topology", {key .. "posres"})
      end
    else
      if st.dt > 0.0025 and not truthy(data.hmr) and not s.mass_repartition then
        issue(is_none(data.hmr) and "warning" or "error",
              label .. ": dt = " .. fmt("g", st.dt) .. " ps needs hydrogen mass repartitioning", {key .. "dt"})
      end
      if st.constraints == "none" and st.dt > 0.001 then
        issue("error", label .. ": dt > 0.001 ps needs constraints on bonds to H",
              {key .. "constraints", key .. "dt"})
      end
      if (st.integrator == "md" and st.tcoupl == "Berendsen") or st.pcoupl == "Berendsen" then
        issue(warn_or_error, label .. ": grompp warns about Berendsen coupling and stops unless -maxwarn ≥ 1; "
                             .. "use V-rescale / C-rescale", {key .. "tcoupl", key .. "pcoupl", "maxwarn"})
      end
      local gen_vel = st.velocities == "new"
          or (st.velocities == "auto" and (k == 1 or previous.integrator == "steep"))
      if st.pcoupl == "Parrinello-Rahman" and gen_vel then
        issue(warn_or_error, label .. ": grompp warns about Parrinello-Rahman with new velocities (gen-vel = yes) "
                             .. "and stops; equilibrate with C-rescale first", {key .. "pcoupl", key .. "velocities"})
      end
      if s.gpu and s.update_gpu then
        if st.tcoupl == "Nose-Hoover" and st.integrator == "md" then
          issue("error", label .. ": -update gpu does not support Nose-Hoover", {key .. "tcoupl", "update_gpu"})
        end
        if st.integrator == "sd" then
          issue("info", label .. ": -update gpu needs integrator md; this stage runs the update on the CPU",
                {key .. "integrator"})
        end
      end
      if st.integrator == "sd" and st.tcoupl ~= "V-rescale" then
        issue("info", label .. ": the sd integrator is its own thermostat; tcoupl is ignored", {key .. "tcoupl"})
      end
      local groups = text.strip(st.tc_grps)
      if groups ~= "System" and groups ~= "" then
        issue("warning", label .. ": tc-grps other than System need an index file (add -n index.ndx under "
                         .. "'Extra mdrun flags' / grompp)", {key .. "tc_grps"})
      end
      if st.pcoupl == "Parrinello-Rahman" and k > 1 and previous.pcoupl == "no" then
        issue("warning", label .. ": Parrinello-Rahman straight after NVT can oscillate; equilibrate with "
                         .. "C-rescale first", {key .. "pcoupl"})
      end
      if st.velocities == "continue" and (k == 1 or previous.integrator == "steep") then
        issue("error", label .. ": nothing to continue after a minimisation", {key .. "velocities"})
      end
    end
  end
  if s.gpu and s.update_gpu and truthy(data.four_site_water) then
    issue("error", "-update gpu does not support virtual sites (4-site water such as OPC / TIP4P-Ew)",
          {"update_gpu"})
  end
  if s.mass_repartition and s.gmx_version == "2023" then
    issue("error", "mass-repartition-factor exists only in GROMACS 2024+", {"mass_repartition", "gmx_version"})
  end
  if s.mass_repartition and truthy(data.hmr) then
    issue("error", "the Amber topology already has repartitioned hydrogen masses; do not repartition twice",
          {"mass_repartition"})
  end
  if s.convert == "none" then
    for _, st in ipairs(stages) do
      if st.posres then
        issue("warning", "position restraints are generated only when converting from Amber; your topology "
                         .. "must include its own POSRES blocks", {"convert"})
        break
      end
    end
  end
  if s.maxwarn > 0 then
    issue("warning", "-maxwarn " .. fmt("d", s.maxwarn) .. " hides grompp warnings", {"maxwarn"})
  end
  -- WG-43 (MDATK 0.0.13): the production script runs its stages one after the other, each from the last
  local separate_production = false
  if s.separate_production then
    for _, st in ipairs(stages) do
      separate_production = separate_production or (st.production and dynamic(st))
    end
  end
  if separate_production then
    local seps, between = {}, {}
    for k, st in ipairs(stages) do
      if st.production and dynamic(st) then
        seps[#seps + 1] = k
      end
    end
    for k = seps[1], seps[#seps] do
      if not (stages[k].production and dynamic(stages[k])) then
        between[#between + 1] = k
      end
    end
    if #between > 0 then
      local one = #between == 1
      local later
      for _, k in ipairs(seps) do
        if k > between[1] then
          later = k
          break
        end
      end
      local names, keys, steep = {}, {}, false
      for _, k in ipairs(between) do
        names[#names + 1] = tags[k]
        if stages[k].integrator == "steep" then
          steep = true
          keys[#keys + 1] = "stages." .. fmt("d", k - 1) .. ".integrator"
        else
          keys[#keys + 1] = "stages." .. fmt("d", k - 1) .. ".production"
        end
      end
      issue("error", (one and "stage " or "stages ") .. table.concat(names, ", ") .. " " .. (one and "runs" or "run")
                     .. " in the main script between production stages: stage " .. tags[later] .. " would start "
                     .. "from a structure that the main script writes only once the production script has finished, "
                     .. "so neither could finish; make " .. (one and "it a production stage" or "them production stages")
                     .. " or move " .. (one and "it" or "them") .. " before or after the production stages"
                     .. (steep and " (a minimisation always runs in the main script)" or ""), keys)
    end
  end
  -- the temperatures of the dynamic stages, as a sorted set
  local temps = {}
  for _, st in ipairs(stages) do
    if dynamic(st) then
      local seen = false
      for _, t in ipairs(temps) do
        if t == st.ref_t then
          seen = true
        end
      end
      if not seen then
        temps[#temps + 1] = st.ref_t
      end
    end
  end
  if #temps > 1 then
    table.sort(temps)
    local words = {}
    for _, t in ipairs(temps) do
      words[#words + 1] = fmt("g", t) .. " K"
    end
    issue("warning", "stages use different temperatures: " .. table.concat(words, ", "), {"stages"})
  end
  return out
end

-- the mdp file of one stage
local function mdp(st, gen_vel, continuation, title, hmr)
  local L = {"; " .. title, "; written by " .. mdb.program .. " " .. mdb.version}
  local dyn = dynamic(st)
  if st.posres then
    L[#L + 1] = "define                  = -DPOSRES"
  end
  L[#L + 1] = "integrator              = " .. st.integrator
  L[#L + 1] = "nsteps                  = " .. fmt("d", st.nsteps)
  if not dyn then
    append(L, {"emtol                   = " .. ff(st.emtol), "emstep                  = " .. ff(st.emstep)})
  else
    append(L, {"dt                      = " .. ff(st.dt),
               "continuation            = " .. (continuation and "yes" or "no")})
  end
  append(L, {"", "; output", "nstenergy               = " .. fmt("d", st.nstenergy),
             "nstlog                  = " .. fmt("d", st.nstenergy)})
  if dyn then
    L[#L + 1] = "nstxout-compressed      = " .. fmt("d", st.nstxout_compressed)
  end
  append(L, {"", "; interactions", "cutoff-scheme           = Verlet", "nstlist                 = 10",
             "pbc                     = xyz", "coulombtype             = PME",
             "rcoulomb                = " .. ff(st.cutoff),
             "rvdw                    = " .. ff(st.cutoff),
             "DispCorr                = EnerPres",
             "constraints             = " .. st.constraints})
  if st.constraints ~= "none" then
    L[#L + 1] = "constraint-algorithm    = lincs"
  end
  if hmr then
    L[#L + 1] = "mass-repartition-factor = 3"
  end
  if dyn then
    append(L, {"", "; temperature"})
    if st.integrator == "md" then
      L[#L + 1] = "tcoupl                  = " .. st.tcoupl
    end
    local groups = text.split(st.tc_grps)
    if #groups == 0 then
      groups = {"System"}
    end
    local taus, refs = {}, {}
    for k = 1, #groups do
      taus[k] = ff(st.tau_t)
      refs[k] = ff(st.ref_t)
    end
    append(L, {"tc-grps                 = " .. table.concat(groups, " "),
               "tau-t                   = " .. table.concat(taus, " "),
               "ref-t                   = " .. table.concat(refs, " ")})
    append(L, {"", "; pressure", "pcoupl                  = " .. st.pcoupl})
    if st.pcoupl ~= "no" then
      append(L, {"pcoupltype              = isotropic",
                 "tau-p                   = " .. ff(st.tau_p),
                 "ref-p                   = " .. ff(st.ref_p),
                 "compressibility         = " .. fmt("g", st.compressibility)})
      if st.posres then
        L[#L + 1] = "refcoord-scaling        = com"
      end
    end
    append(L, {"", "; velocities", "gen-vel                 = " .. (gen_vel and "yes" or "no")})
    if gen_vel then
      append(L, {"gen-temp                = " .. ff(st.ref_t), "gen-seed                = -1"})
    end
  end
  local extra = text.extra_lines(st.extra_mdp)
  if #extra > 0 then
    append(L, {"", "; extra"})
    append(L, extra)
  end
  return table.concat(L, "\n") .. "\n"
end

local function written_by()
  return mdb.program .. " " .. mdb.version
end

local function convert_script(s)
  return mdb.helper("convert", mdb.dict({ALLOW_NBFIX_LOSS = s.allow_nbfix_loss and true or false}),
                    "main(sys.argv[1:], ALLOW_NBFIX_LOSS)",
                    "Amber -> GROMACS conversion with ParmEd - written by " .. written_by() .. ".\n\n"
                    .. "Usage: python3 THIS_SCRIPT TOPOLOGY.parm7 COORDINATES.rst7 OUT.top OUT.gro\n"
                    .. "Needs ParmEd (pip install parmed or the AmberTools environment).  Off-diagonal\n"
                    .. "Lennard-Jones pairs (NBfix19 / 0BPh) are carried over as [ nonbond_params ];\n"
                    .. "12-6-4 terms stop the conversion.")
end

local function generate(s, ctx)
  local files = {}
  local n = ctx.name
  local tags = tags_of(s)
  local top, gro = top_name(s, ctx), gro_name(s, ctx)
  local script = n(TAG, "sh")
  local prod_script = n("gromacs-prod", "sh")
  local notes = {"GROMACS " .. (s.gmx_version == "2024" and "2024+" or "2023.3") .. "."}

  local function preamble(title, name, separate)
    local lines = text.script_header(title, ctx, s, name, notes, separate or false)
    local module_name = text.strip(s.module)
    if s.gmx_version == "2023" and module_name ~= "" then
      append(lines, {"module load " .. module_name, ""})
    end
    local gmx = text.strip(s.gmx)
    return append(lines, {'GMX="' .. (gmx ~= "" and gmx or "gmx") .. '"', ""})
  end

  local main = preamble("GROMACS: conversion and MD stages", script)
  local prod_split = false
  if s.separate_production then
    for _, st in ipairs(s.stages) do
      prod_split = prod_split or (st.production and dynamic(st))
    end
  end
  -- WG-44 (MDATK 0.0.13): the main script must not report success while production has not run (mdrun writes a
  -- stage's .gro last); the conversion and the stages production starts from are skipped once it has finished
  local waiting = {}
  local flag = (prod_split and s.waiting_exit == "file") and md.waiting_file(script) or ""
  if prod_split then
    local done = {}
    for k, st in ipairs(s.stages) do
      if st.production and dynamic(st) then
        done[#done + 1] = "[ -s " .. n(tags[k], "gro") .. " ]"
      end
    end
    local head
    head, waiting = md.separate_check(prod_script, done, "the production stages", flag)
    append(main, head)
  end
  local pre_start = #main
  local need_posres = false
  for _, st in ipairs(s.stages) do
    need_posres = need_posres or st.posres
  end
  if s.convert == "parmed" then
    local conv = n("convert", "py")
    files[#files + 1] = mdb.file(conv, convert_script(s), "helper", "ParmEd conversion Amber -> GROMACS")
    append(main, {"# Convert the Amber topology / coordinates with ParmEd",
                  "python3 " .. quote(conv) .. " " .. quote(ctx.inp("topology")) .. " "
                  .. quote(ctx.inp("coordinates")) .. " " .. quote(top) .. " " .. quote(gro),
                  text.require_file(top, "ParmEd"), ""})
  elseif s.convert == "acpype" then
    local base = n("acpype")
    append(main, {"# Convert the Amber topology / coordinates with acpype",
                  "rm -rf " .. quote(base .. ".amb2gmx"),
                  "acpype -p " .. quote(ctx.inp("topology")) .. " -x " .. quote(ctx.inp("coordinates"))
                  .. " -b " .. quote(base),
                  "cp " .. quote(base .. ".amb2gmx/" .. base .. "_GMX.top") .. " " .. quote(top),
                  "cp " .. quote(base .. ".amb2gmx/" .. base .. "_GMX.gro") .. " " .. quote(gro),
                  text.require_file(top, "acpype"), ""})
  end
  if need_posres and s.convert ~= "none" then
    local posre = n("posre", "py")
    local pattern = (n("posre-MOLNAME", "itp"):gsub("MOLNAME", "{mol}"))
    local constants = mdb.dict()
    constants.ITP_PATTERN = pattern
    constants.FORCE = s.posres_fc + 0.0
    files[#files + 1] = mdb.file(posre, mdb.helper("posre", constants, "main(sys.argv[1:], ITP_PATTERN, FORCE)",
                                                   "Add RNA position restraints to a GROMACS topology - written by "
                                                   .. written_by() .. ".\n\nUsage: python3 THIS_SCRIPT TOPOLOGY.top"),
                                 "helper", "adds POSRES includes")
    append(main, {"# Position restraints for the RNA (used by stages with define = -DPOSRES)",
                  "python3 " .. quote(posre) .. " " .. quote(top), ""})
  end
  local prod = prod_split and preamble("GROMACS production", prod_script, true) or main
  local mdrun_flags = {}
  if s.gpu then
    mdrun_flags[#mdrun_flags + 1] = "-nb gpu -pme gpu -bonded gpu"
  end
  if s.ntomp ~= 0 then
    mdrun_flags[#mdrun_flags + 1] = "-ntomp " .. fmt("d", s.ntomp)
  end
  local extra_mdrun = text.strip(s.extra_mdrun)
  if extra_mdrun ~= "" then
    mdrun_flags[#mdrun_flags + 1] = extra_mdrun
  end
  local flags = #mdrun_flags > 0 and (" " .. table.concat(mdrun_flags, " ")) or ""
  local prev_gro, prev_cpt, prev_kind = gro, "", "start"
  local after = {}  -- split production: the stages that continue from it
  local seen_prod = false
  for k, st in ipairs(s.stages) do
    local tag = tags[k]
    local dyn = dynamic(st)
    local gen_vel, cont = false, false
    if dyn then
      local mode = st.velocities
      if mode == "auto" then
        mode = prev_kind == "md" and "continue" or "new"
      end
      gen_vel, cont = mode == "new", mode == "continue"
    end
    files[#files + 1] = mdb.file(n(tag, "mdp"), mdp(st, gen_vel, cont, tag .. ": stage " .. fmt("d", k),
                                                    s.mass_repartition),
                                 "input", "mdp of stage " .. tag)
    local target
    if prod_split and st.production and dyn then
      target, seen_prod = prod, true
    else
      target = seen_prod and after or main
    end
    local ref = st.posres and (" -r " .. quote(prev_gro)) or ""
    local cpt = (dyn and cont and prev_cpt ~= "") and (" -t " .. quote(prev_cpt)) or ""
    local update = (s.gpu and s.update_gpu and st.integrator == "md") and " -update gpu" or ""
    append(target, {"# " .. tag,
                    "$GMX grompp -f " .. n(tag, "mdp") .. " -c " .. quote(prev_gro) .. ref .. cpt .. " -p "
                    .. quote(top) .. " -o " .. n(tag, "tpr") .. " -maxwarn " .. fmt("d", s.maxwarn),
                    "$GMX mdrun -deffnm " .. n(tag) .. flags .. update,
                    text.require_file(n(tag, "gro"), "mdrun (" .. tag .. ")"), ""})
    prev_gro, prev_cpt = n(tag, "gro"), n(tag, "cpt")
    prev_kind = dyn and "md" or "min"
  end
  if prod_split then  -- before production; then wait for it; then the stages that continue from it
    local work = {}
    for k = pre_start + 1, #main do
      work[#work + 1] = main[k]
      main[k] = nil
    end
    append(main, md.skip_when_done(work, "the production stages"))
    if #after > 0 then
      append(main, waiting)
      append(main, after)
      waiting = {}
    end
  end
  append(main, waiting)
  append(main, md.waiting_done(flag))
  files[#files + 1] = mdb.file(script, table.concat(main, "\n"), "run", "runs the GROMACS stages")
  if prod_split then
    files[#files + 1] = mdb.file(prod_script, table.concat(prod, "\n"), "run-separate", "production stages")
  end
  return files
end

return {
  api = 1,
  version = "1.0",
  name = "gromacs",
  output_ports = output_ports,
  check = check,
  output_values = output_values,
  generate = generate,
  describe = describe,
  resources = resources,
}
