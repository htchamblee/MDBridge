-- amber-md: pmemd input files (minimisation, heating, equilibration, production) and the scripts that
-- run them with pmemd, pmemd.cuda or pmemd.MPI. A port of MDATK v0.0.4.1's AmberMDTool
-- (mdatk/workflows/amber.py:1186-1607, MDATK's own code) with MDBridge's changes
-- (docs/DIFFERENCES.md):
--   WG-01  (MDATK 0.1.0) hand-picked coordinates in the pmemd lines through shell_quote; a DISANG
--          path with white space is an error (the mdin namelist cannot hold it)
--   WG-04  (MDATK 0.1.0) a stage in segments ramps its temperature in the first segment only
--   WG-05  (MDATK 0.1.0) a stage named like another stage's segment run or continuation input is an error
--   WC-04  (owner decision of 2026-11-29) TOP= through shell_quote when the topology's path has a
--          character double quotes do not protect ('$', '"', a backtick, '\\'): TOP='...'; every other
--          path (spaces, quotes ' included) keeps MDATK's TOP="..."

local common = mdb.require("amber_common")
local text = mdb.text
local ff = text.fortran_float
local str = text.str
local join = common.join
local extend = common.extend

local TAG = "amber-md"

local function issue(out, level, message, keys)
    out[#out + 1] = mdb.issue(level, message, keys)
end

local function present(v)
    return v ~= nil and v ~= mdb.null
end

-- Python's truth value of a port fact
local function truthy(v)
    return present(v) and v ~= false and v ~= 0 and v ~= ""
end

local function stage_tag(st, k)
    local name = st.name
    if not present(name) or name == "" then
        name = "stage" .. str(k)
    end
    return common.sanitize_tag(name)
end

local function nseg_of(st)
    return st.kind == "md" and st.segments or 1
end

-- _segments: the stages expanded into runs
local function segments(s, ctx)
    local runs = {}
    for k, st in ipairs(s.stages) do
        local tag = stage_tag(st, k)
        local nseg = nseg_of(st)
        for seg = 1, nseg do
            local rtag = nseg > 1 and (tag .. "-" .. text.format("03d", seg)) or tag
            runs[#runs + 1] = {stage = st, index = k, seg = seg, nseg = nseg, tag = tag, rtag = rtag,
                               out = ctx.name(rtag, "out"), rst = ctx.name(rtag, "rst7"),
                               nc = (st.kind == "md" and st.ntwx > 0) and ctx.name(rtag, "nc") or "",
                               inf = ctx.name(rtag, "mdinfo")}
        end
    end
    return runs
end

local function input_velocities(s, ctx)
    local v = ctx.data("coordinates").velocities
    if v == nil then
        v = s.input_velocities
    end
    return truthy(v)
end

-- _restart_modes: {irest, ntx} of every stage (minimisation stages get {0, 1})
local function restart_modes(s, ctx)
    local has_vel = input_velocities(s, ctx)
    local modes = {}
    for _, st in ipairs(s.stages) do
        if st.kind == "min" then
            modes[#modes + 1] = {0, 1}
            has_vel = false
        else
            local mode = st.restart
            if mode == "auto" then
                mode = has_vel and "continue" or "new"
            end
            modes[#modes + 1] = mode == "continue" and {1, 5} or {0, 1}
            has_vel = true
        end
    end
    return modes
end

local function solute_mask(ctx)
    local nres = ctx.data("topology").solute_residues
    if truthy(nres) then
        return ":1-" .. str(nres)
    end
    return common.SOLVENT_MASK
end

local GENERATED = {}
for _, key in ipairs({"imin", "irest", "ntx", "nstlim", "dt", "ntc", "ntf", "tol", "ntb", "ntp", "pres0", "taup",
                      "barostat", "mcbarint", "cut", "ntt", "gamma_ln", "tautp", "vrand", "tempi", "temp0", "ig",
                      "ntr", "restraint_wt", "restraintmask", "nmropt", "ntpr", "ntwx", "ntwr", "ioutfm", "iwrap",
                      "maxcyc", "ncyc", "ntmin"}) do
    GENERATED[key] = true
end

-- _duplicated_keys: the generated &cntrl names the extra settings set again (sorted)
local function duplicated_keys(extra)
    local found = {}
    for key in (extra or ""):gmatch("([A-Za-z_][A-Za-z0-9_]*)%s*=") do
        if GENERATED[key:lower()] then
            found[key] = true
        end
    end
    local out = {}
    for key in mdb.sorted_pairs(found) do
        out[#out + 1] = key
    end
    return out
end

local function count(list, x)
    local n = 0
    for _, y in ipairs(list) do
        if y == x then
            n = n + 1
        end
    end
    return n
end

-- ---- checks -------------------------------------------------------------------------------------------

local function check(s, ctx)
    local out = {}
    local stages = s.stages
    if #stages == 0 then
        return {mdb.issue("error", "add at least one stage", {"stages"})}
    end
    local tags = {}
    for k, st in ipairs(stages) do
        tags[k] = stage_tag(st, k)
    end
    for k, st in ipairs(stages) do
        local key0 = "stages." .. str(k - 1) .. "."
        if count(tags, tags[k]) > 1 then
            issue(out, "error", "stage name '" .. tags[k] .. "' is used twice", {key0 .. "name"})
        end
        if present(st.name) and st.name ~= "" and tags[k] ~= st.name then
            issue(out, "info", "stage '" .. st.name .. "' is written as '" .. tags[k] .. "' in file names", {key0 .. "name"})
        end
    end
    local top = ctx.data("topology")
    if top.box == false then
        issue(out, "error", "the topology has no periodic box; these stages need one (ntb>0)", {"input:topology"})
    end
    local needs = {}
    for k, st in ipairs(stages) do
        if st.distres then
            needs[#needs + 1] = k
        end
    end
    if #needs > 0 and not ctx.has("restraints") then
        local names, keys = {}, {}
        for _, k in ipairs(needs) do
            names[#names + 1] = tags[k]
            keys[#keys + 1] = "stages." .. str(k - 1) .. ".distres"
        end
        keys[#keys + 1] = "input:restraints"
        issue(out, "error", "stages " .. join(names, ", ") .. " use helix distance "
            .. "restraints but no DISANG file is connected or chosen (an 'Amber · "
            .. "helix restraints' step writes one)", keys)
    end
    local modes = restart_modes(s, ctx)
    local prev_kind = nil
    local temps = {}
    for k, st in ipairs(stages) do
        local key = "stages." .. str(k - 1) .. "."
        local label = "stage " .. tags[k]
        if st.posres and st.posres_wt <= 0 then
            issue(out, "error", label .. ": positional restraints need a positive weight", {key .. "posres_wt"})
        end
        if st.kind == "min" then
            if st.ncyc > st.maxcyc and st.ntmin == "1" then
                issue(out, "warning", label .. ": ncyc exceeds maxcyc, so conjugate gradient never starts", {key .. "ncyc"})
            end
            prev_kind = "min"
        else
            local irest = modes[k][1]
            if st.restart == "continue" and prev_kind == "min" then
                issue(out, "error", label .. ": cannot continue velocities after a minimisation "
                    .. "(use Auto or New)", {key .. "restart"})
            end
            if st.restart == "continue" and prev_kind == nil and not input_velocities(s, ctx) then
                issue(out, "error", label .. ": the starting coordinates have no velocities to "
                    .. "continue (tick 'Input coordinates have velocities' or use New)", {key .. "restart", "input_velocities"})
            end
            if st.dt > 0.001 and not st.shake then
                issue(out, "error", label .. ": dt > 0.001 ps needs SHAKE", {key .. "dt", key .. "shake"})
            end
            if st.dt > 0.0025 and not truthy(top.hmr) then
                local level = present(top.hmr) and "error" or "warning"
                issue(out, level, label .. ": dt = " .. text.format("g", st.dt) .. " ps needs hydrogen mass "
                    .. "repartitioning in the topology", {key .. "dt"})
            end
            if st.dt > 0.0045 then
                issue(out, "error", label .. ": dt above 0.004 ps is unstable", {key .. "dt"})
            end
            if st.thermostat == "langevin" and st.gamma_ln <= 0 then
                issue(out, "error", label .. ": Langevin needs gamma_ln > 0", {key .. "gamma_ln"})
            end
            if st.ensemble == "npt" and irest == 0 and st.tempi < 50 then
                issue(out, "warning", label .. ": heating from " .. text.format("g", st.tempi) .. " K at constant "
                    .. "pressure can collapse the box; heat in NVT first", {key .. "ensemble"})
            end
            if st.ramp then
                if st.ramp_steps > st.nstlim then
                    issue(out, "error", label .. ": the ramp is longer than the stage", {key .. "ramp_steps"})
                end
                if irest == 1 then
                    issue(out, "warning", label .. ": a ramp from tempi on a continued run starts "
                        .. "below the current temperature", {key .. "ramp"})
                end
            end
            -- WG-36 (MDATK 0.1.1's condition; 0.1.4 greys tempi out by the same rule): a ramp starts at tempi
            if irest == 1 and not st.ramp and st.tempi ~= 0.0 and st.tempi ~= st.temp0 and st.restart ~= "new" then
                issue(out, "info", label .. ": tempi is ignored when velocities are continued", {key .. "tempi"})
            end
            if st.ntwx == 0 and st.production then
                issue(out, "warning", label .. ": production stage without trajectory output (ntwx=0)", {key .. "ntwx"})
            end
            if st.ntwx ~= 0 and st.nstlim % st.ntwx ~= 0 then
                issue(out, "info", label .. ": nstlim is not a multiple of ntwx", {key .. "ntwx"})
            end
            if not st.netcdf and st.ntwx ~= 0 then
                issue(out, "warning", label .. ": ASCII trajectories are large and slow; NetCDF "
                    .. "(ioutfm=1) is recommended", {key .. "netcdf"})
            end
            if present(st.ig) and st.ig ~= -1 and st.segments > 1 and st.thermostat == "langevin" then
                issue(out, "warning", label .. ": a fixed Langevin seed repeats the same random "
                    .. "forces in every segment (use ig=-1)", {key .. "ig"})
            end
            if st.ensemble == "npt" and st.barostat == "mc" and st.taup ~= 1.0 then
                issue(out, "info", label .. ": taup has no effect with the Monte Carlo barostat", {key .. "taup"})
            end
            temps[#temps + 1] = {k, tags[k], st.temp0}
            prev_kind = "md"
            local dup = duplicated_keys(st.extra_cntrl)
            if #dup > 0 then
                issue(out, "warning", label .. ": extra &cntrl settings override generated ones: "
                    .. join(dup, ", "), {key .. "extra_cntrl"})
            end
        end
    end
    local different = false
    for _, t in ipairs(temps) do
        if t[3] ~= temps[1][3] then
            different = true
        end
    end
    if different then
        local listing, keys = {}, {}
        for _, t in ipairs(temps) do
            listing[#listing + 1] = t[2] .. " " .. text.format("g", t[3]) .. " K"
            keys[#keys + 1] = "stages." .. str(t[1] - 1) .. ".temp0"
        end
        issue(out, "warning", "MD stages use different temperatures (" .. join(listing, ", ") .. ")", keys)
    end
    if s.engine == "pmemd.MPI" and not common.find(s.mpi_launcher, "{n}")
            and not common.find(s.mpi_launcher, str(s.nproc)) then
        issue(out, "warning", "the MPI launcher does not contain {n}; the process count is not passed", {"mpi_launcher"})
    end
    if s.engine == "pmemd" then
        for _, st in ipairs(stages) do
            if st.kind == "md" and st.nstlim * st.dt > 10000 then
                issue(out, "info", "single-core pmemd is slow for long runs; consider pmemd.cuda or "
                    .. "pmemd.MPI", {"engine"})
                break
            end
        end
    end
    local production = false
    for _, st in ipairs(stages) do
        if st.kind == "md" and st.production then
            production = true
        end
    end
    if not production and s.separate_production then
        issue(out, "info", "no stage is marked as production; everything runs in one script", {"separate_production"})
    end
    if not common.env_has_amber(s) then
        issue(out, "info", "no environment setup: pmemd and cpptraj must be on PATH when the "
            .. "script runs", {"env_setup"})
    end
    -- WG-05 (MDATK 0.1.0): a stage named like another stage's segment run or continuation input
    for k, st in ipairs(stages) do
        local nseg = nseg_of(st)
        if nseg >= 2 and count(tags, tags[k]) <= 1 then
            local parts = {}
            for seg = 1, nseg do
                parts[#parts + 1] = {tags[k] .. "-" .. text.format("03d", seg), "segment " .. str(seg), false}
            end
            if modes[k][1] == 0 or st.ramp then
                parts[#parts + 1] = {tags[k] .. "-cont", "its input for segments 2-" .. str(nseg), true}
            end
            for _, part in ipairs(parts) do
                local tag, what, is_input = part[1], part[2], part[3]
                for j, other in ipairs(stages) do
                    local one_run = other.kind ~= "md" or other.segments < 2
                    if tags[j] == tag and (is_input or one_run) then
                        issue(out, "error", "stages " .. tags[k] .. " (" .. what .. ") and " .. tag .. " would write the same "
                            .. "files (" .. ctx.project .. "_" .. text.format("02d", ctx.step) .. "_" .. tag .. "_…): "
                            .. "rename one of them", {"stages." .. str(k - 1) .. ".name", "stages." .. str(j - 1) .. ".name"})
                    end
                end
            end
        end
    end
    -- WG-01 (MDATK 0.1.0): DISANG= cannot hold white space
    local disang = ctx.inp("restraints")
    if #needs > 0 and disang ~= "" and (#text.split(disang) ~= 1 or text.strip(disang) ~= disang) then
        local keys = {}
        for _, k in ipairs(needs) do
            keys[#keys + 1] = "stages." .. str(k - 1) .. ".distres"
        end
        keys[#keys + 1] = "input:restraints"
        issue(out, "error", "Restraints (DISANG): pmemd reads DISANG= up to the first space, and this path "
            .. "has one: " .. disang .. "; give the file a path without spaces", keys)
    end
    return out
end

-- ---- ports, values, box text ----------------------------------------------------------------------------

local function output_ports(s)
    local ports = {{name = "topology", label = "Topology (parm7)", kinds = {"parm7"}},
                   {name = "restart", label = "Final restart (rst7)", kinds = {"rst7"}}}
    for _, st in ipairs(s.stages or {}) do
        if st.kind == "md" and st.ntwx > 0 then
            ports[#ports + 1] = {name = "trajectory", label = "Trajectory", kinds = {"nc"}, multiple = true}
            break
        end
    end
    if s.dry_pdb then
        ports[#ports + 1] = {name = "dry_pdb", label = "Dry final PDB", kinds = {"pdb"}}
    end
    if s.dry_traj then
        ports[#ports + 1] = {name = "dry_topology", label = "Dry topology", kinds = {"parm7"}}
        ports[#ports + 1] = {name = "dry_trajectory", label = "Dry trajectory", kinds = {"nc"}}
    end
    return ports
end

local function output_values(s, ctx)
    local runs = segments(s, ctx)
    local out = mdb.dict()
    local top = ctx.value("topology")
    if top ~= nil and #top.paths > 0 then
        local paths = {}
        for _, p in ipairs(top.paths) do
            paths[#paths + 1] = p
        end
        out.topology = mdb.port(paths, "parm7", mdb.dict(top.data))
    end
    if #runs > 0 then
        local last = runs[#runs]
        out.restart = mdb.port({ctx.own(last.rtag, "rst7")}, "rst7", mdb.dict{{"velocities", last.stage.kind == "md"}})
    end
    local prod = {}
    for _, r in ipairs(runs) do
        if r.nc ~= "" and r.stage.production then
            prod[#prod + 1] = r
        end
    end
    if #prod == 0 then
        local md = {}
        for _, r in ipairs(runs) do
            if r.nc ~= "" then
                md[#md + 1] = r
            end
        end
        if #md > 0 then
            for _, r in ipairs(md) do
                if r.index == md[#md].index then
                    prod[#prod + 1] = r
                end
            end
        end
    end
    if #prod > 0 then
        local paths = {}
        for _, r in ipairs(prod) do
            paths[#paths + 1] = ctx.from_own(r.nc)
        end
        out.trajectory = mdb.port(paths, "nc")
    end
    local main_runs = 0
    for _, r in ipairs(runs) do
        if not (s.separate_production and r.stage.production) then
            main_runs = main_runs + 1
        end
    end
    if s.dry_pdb and main_runs > 0 then
        out.dry_pdb = mdb.port({ctx.own("dry", "pdb")}, "pdb")
    end
    if s.dry_traj and #prod > 0 then
        out.dry_topology = mdb.port({ctx.own("dry", "parm7")}, "parm7", mdb.dict{{"box", false}})
        out.dry_trajectory = mdb.port({ctx.own("dry-prod", "nc")}, "nc")
    end
    return out
end

local function describe(s)
    local names = {}
    for k, st in ipairs(s.stages or {}) do
        names[#names + 1] = stage_tag(st, k)
    end
    return str(s.engine) .. ": " .. join(names, " → ")
end

local function resources(s)
    local out = {"ambertools", "pmemd"}
    if s.dry_pdb or s.dry_traj then
        out[#out + 1] = "cpptraj"
    end
    return out
end

-- ---- files --------------------------------------------------------------------------------------------

local THERMOSTATS = {
    langevin = function(st) return "ntt=3, gamma_ln=" .. ff(st.gamma_ln) end,
    berendsen = function(st) return "ntt=1, tautp=" .. ff(st.tautp) end,
    andersen = function(st) return "ntt=2, vrand=" .. str(st.vrand) end,
}

-- mdin(st, irest, ntx, disang, solute_mask); `ramp` overrides the stage's ramp (WG-04's continuation)
local function mdin(st, irest, ntx, disang, solute, ramp)
    if ramp == nil then
        ramp = st.ramp
    end
    local cntrl = {}
    if st.kind == "min" then
        cntrl[#cntrl + 1] = "imin=1, maxcyc=" .. str(st.maxcyc) .. ", ncyc=" .. str(st.ncyc) .. ","
        cntrl[#cntrl + 1] = "ntmin=" .. st.ntmin .. ","
        cntrl[#cntrl + 1] = "ntb=1, ntp=0, cut=" .. ff(st.cut) .. ","
        cntrl[#cntrl + 1] = "ntc=1, ntf=1,"
    else
        cntrl[#cntrl + 1] = "imin=0, irest=" .. str(irest) .. ", ntx=" .. str(ntx) .. ","
        cntrl[#cntrl + 1] = "nstlim=" .. str(st.nstlim) .. ", dt=" .. ff(st.dt) .. ","
        if st.shake then
            local tol = present(st.tol) and (", tol=" .. ff(st.tol)) or ""
            cntrl[#cntrl + 1] = "ntc=2, ntf=2" .. tol .. ","
        else
            cntrl[#cntrl + 1] = "ntc=1, ntf=1,"
        end
        local wrap = st.iwrap and ", iwrap=1" or ""
        if st.ensemble == "npt" then
            local baro = st.barostat == "mc" and (", barostat=2, mcbarint=" .. str(st.mcbarint)) or ""
            local taup = st.barostat == "berendsen" and (", taup=" .. ff(st.taup)) or ""
            cntrl[#cntrl + 1] = "ntb=2, ntp=" .. st.ntp .. baro .. ", pres0=" .. ff(st.pres0) .. taup .. ", cut="
                .. ff(st.cut) .. wrap .. ","
        else
            cntrl[#cntrl + 1] = "ntb=1, ntp=0, cut=" .. ff(st.cut) .. wrap .. ","
        end
        local thermo = THERMOSTATS[st.thermostat](st)
        local tempi = irest == 0 and (", tempi=" .. ff(st.tempi)) or ""
        local temp0 = ramp and st.tempi or st.temp0
        local seed = present(st.ig) and (", ig=" .. str(st.ig)) or ""
        cntrl[#cntrl + 1] = thermo .. tempi .. ", temp0=" .. ff(temp0) .. seed .. ","
    end
    if st.posres then
        local mask = text.strip(present(st.posres_mask) and st.posres_mask or "")
        if mask == "" then
            mask = solute
        end
        cntrl[#cntrl + 1] = "ntr=1, restraint_wt=" .. ff(st.posres_wt) .. ","
        cntrl[#cntrl + 1] = "restraintmask='" .. mask .. "',"
    else
        cntrl[#cntrl + 1] = "ntr=0,"
    end
    local nmr = st.distres or (st.kind == "md" and ramp)
    if nmr then
        cntrl[#cntrl + 1] = "nmropt=1,"
    end
    if st.kind == "min" then
        cntrl[#cntrl + 1] = "ntpr=" .. str(st.ntpr) .. ","
    else
        cntrl[#cntrl + 1] = "ntpr=" .. str(st.ntpr) .. ", ntwx=" .. str(st.ntwx) .. ", ntwr=" .. str(st.ntwr) .. ","
        if st.netcdf then
            cntrl[#cntrl + 1] = "ioutfm=1,"
        end
    end
    for _, line in ipairs(text.extra_lines(st.extra_cntrl)) do
        line = text.strip(line)
        cntrl[#cntrl + 1] = line:sub(-1) == "," and line or (line .. ",")
    end
    local title = st.title
    if not present(title) or title == "" then
        title = present(st.name) and st.name ~= "" and st.name or "stage"
    end
    local lines = {title, "&cntrl"}
    for _, c in ipairs(cntrl) do
        lines[#lines + 1] = "  " .. c
    end
    lines[#lines + 1] = "/"
    extend(lines, text.extra_lines(st.extra_namelists))
    if nmr then
        if st.kind == "md" and ramp then
            local n1 = st.ramp_steps
            lines[#lines + 1] = "&wt type='TEMP0', istep1=0, istep2=" .. str(n1) .. ", value1=" .. ff(st.tempi)
                .. ", value2=" .. ff(st.temp0) .. " /"
            if n1 < st.nstlim then
                lines[#lines + 1] = "&wt type='TEMP0', istep1=" .. str(n1 + 1) .. ", istep2=" .. str(st.nstlim)
                    .. ", value1=" .. ff(st.temp0) .. ", value2=" .. ff(st.temp0) .. " /"
            end
        end
        lines[#lines + 1] = "&wt type='END' /"
        if st.distres then
            lines[#lines + 1] = "DISANG=" .. disang
            if st.listout then
                lines[#lines + 1] = "LISTOUT=POUT"
            end
        end
    end
    return join(lines, "\n") .. "\n"
end

local function generate(s, ctx)
    local files = {}
    local runs = segments(s, ctx)
    local modes = restart_modes(s, ctx)
    local disang = ctx.inp("restraints")
    local solute = solute_mask(ctx)
    local top, crd = ctx.inp("topology"), ctx.inp("coordinates")
    -- WC-04: a path the shell would read otherwise inside double quotes ($, ", `, \) in single quotes
    local top_word = top:find('[$"`\\]') and text.shell_quote(top) or ('"' .. top .. '"')
    local coordinates = ctx.value("coordinates")
    if coordinates ~= nil and coordinates.source == "" then  -- WG-01: a hand-picked path as a shell word
        crd = text.shell_quote(crd)
    end
    local mdin_of = {}
    for k, st in ipairs(s.stages) do
        local irest, ntx = modes[k][1], modes[k][2]
        local tag = stage_tag(st, k)
        local name = ctx.name(tag, "in")
        files[#files + 1] = mdb.file(name, mdin(st, irest, ntx, disang, solute), "input", "pmemd input of stage " .. tag)
        local nseg = nseg_of(st)
        mdin_of[k] = {}
        for seg = 1, nseg do
            mdin_of[k][seg] = name
        end
        if nseg > 1 and (irest == 0 or st.ramp) then  -- WG-04: the continuation without the ramp
            local cont = ctx.name(tag .. "-cont", "in")
            files[#files + 1] = mdb.file(cont, mdin(st, 1, 5, disang, solute, false), "input",
                "pmemd input of stage " .. tag .. ", segments 2-" .. str(nseg))
            for seg = 2, nseg do
                mdin_of[k][seg] = cont
            end
        end
    end
    local engine = s.engine
    local pmemd
    if engine == "pmemd.MPI" then
        local launcher = text.strip((s.mpi_launcher:gsub("{n}", str(s.nproc))))
        pmemd = text.strip(launcher .. " pmemd.MPI")
    else
        pmemd = engine
    end
    local min_pmemd = s.min_engine == "pmemd" and "pmemd" or "$PMEMD"
    local any_production = false
    for _, r in ipairs(runs) do
        if r.stage.production then
            any_production = true
        end
    end
    local prod_split = s.separate_production and any_production

    local function preamble(title, script)
        local lines = text.script_header(title, ctx, s, script, {"Amber " .. s.amber_version .. "; engine " .. engine .. "."})
        if engine == "pmemd.cuda" and text.strip(s.gpu) ~= "" then
            extend(lines, {"export CUDA_VISIBLE_DEVICES=" .. text.strip(s.gpu), ""})
        end
        extend(lines, {'PMEMD="' .. pmemd .. '"', "TOP=" .. top_word, ""})
        if s.resume then
            extend(lines, {"# a stage counts as finished when its output has the final timing lines",
                           '# (pmemd: "Total wall time", sander: "Run   done at")',
                           'finished() { [ -s "$1" ] && grep -qE "Total wall time|Run +done at" "$1"; }', ""})
        end
        return lines
    end

    local main_name = ctx.name(TAG, "sh")
    local prod_name = ctx.name("amber-prod", "sh")
    local main = preamble("Amber MD stages", main_name)
    local prod = prod_split and preamble("Amber production", prod_name) or main
    local prev_rst = crd
    for _, r in ipairs(runs) do
        local st = r.stage
        local target = (prod_split and st.production) and prod or main
        local ref = s.restraint_ref == "initial" and crd or prev_rst
        local exe = st.kind == "min" and min_pmemd or "$PMEMD"
        local seg = r.nseg > 1 and (" (segment " .. str(r.seg) .. "/" .. str(r.nseg) .. ")") or ""
        local cmd = exe .. " -O -i " .. mdin_of[r.index][r.seg] .. ' -p "$TOP" -c ' .. prev_rst .. " -ref " .. ref
            .. " -o " .. r.out .. " -r " .. r.rst .. (r.nc ~= "" and (" -x " .. r.nc) or "") .. " -inf " .. r.inf
        local title = st.title
        if not present(title) or title == "" then
            title = st.name
        end
        target[#target + 1] = "# " .. r.rtag .. seg .. ": " .. title
        if s.resume then
            extend(target, {"if finished " .. r.out .. "; then", '  echo "' .. r.rtag .. ': already finished - skipping"',
                            "else", "  " .. cmd, "fi"})
        else
            target[#target + 1] = cmd
        end
        extend(target, {text.require_file(r.rst, "pmemd (" .. r.rtag .. ")"), ""})
        prev_rst = r.rst
    end
    local main_runs = {}
    for _, r in ipairs(runs) do
        if not (prod_split and r.stage.production) then
            main_runs[#main_runs + 1] = r
        end
    end
    if #main_runs > 0 and s.dry_pdb then
        local dry = ctx.name("dry", "pdb")
        local last = main_runs[#main_runs]
        extend(main, {"# Strip a dry PDB of " .. last.rtag .. " for visual checks", "cpptraj << EOF", 'parm "$TOP"',
                      "trajin " .. last.rst, "strip " .. (s.strip_mask:gsub(" +", "")), "trajout " .. dry .. " pdb", "run",
                      "EOF", text.require_file(dry, "cpptraj"), ""})
    end
    local prod_runs = {}
    for _, r in ipairs(runs) do
        if r.nc ~= "" and r.stage.production then
            prod_runs[#prod_runs + 1] = r
        end
    end
    if s.dry_traj and #prod_runs > 0 then
        local last = prod_split and prod or main
        extend(last, {"# Dry, imaged copy of the production trajectory (and its topology)", "cpptraj << EOF", 'parm "$TOP"'})
        for _, r in ipairs(prod_runs) do
            last[#last + 1] = "trajin " .. r.nc
        end
        extend(last, {"autoimage", "strip " .. (s.dry_mask:gsub(" +", "")) .. " parmout " .. ctx.name("dry", "parm7"),
                      "trajout " .. ctx.name("dry-prod", "nc") .. " netcdf", "run", "EOF",
                      text.require_file(ctx.name("dry-prod", "nc"), "cpptraj"), ""})
    end
    files[#files + 1] = mdb.file(main_name, join(main, "\n"), "run", "runs the MD stages")
    if prod_split then
        files[#files + 1] = mdb.file(prod_name, join(prod, "\n"), "run-separate", "runs the production stages")
    end
    return files
end

return {
    api = 1,
    version = "1.0",
    name = "amber-md",
    output_ports = output_ports,
    check = check,
    output_values = output_values,
    generate = generate,
    describe = describe,
    resources = resources,
}
