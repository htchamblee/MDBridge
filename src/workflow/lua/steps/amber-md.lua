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
--   WG-42 ... WG-47 (milestone 9 B1; MDATK 0.0.13's stage model as MDATK 0.1.4.1 has it, amber.py
--          AmberMDTool, its own code ported): the stage options separate / export / dry / dry_pdb (StageRoles),
--          the dry copies right after their stages (<file>.part, renamed once complete; the main script's
--          copies held after the part it skips once the separate script has finished), the outputs and their
--          data (trajectory and dry trajectories: stages; restart: temp0), the waiting exit of the main script
--          (exit status 75 or exit 0 + <main script>.waiting), the separate script's conda lines (MDATK_LOCAL)
--          and 0.0.13's checks (a main stage between separately run ones, dry labels, the ramp from the
--          previous temperature)

local common = mdb.require("amber_common")
local md = mdb.require("md_common")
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

-- ---- the stage roles (MDATK 0.0.13, WG-42) --------------------------------------------------------------

local DRY_PROD = "prod"  -- the dry label of the step's dry production trajectory (dry-prod.nc)
local PART_EXT = ".part"
local STAGES_RAN = "STAGES_RAN"
local BOOLEAN_WORDS = {"true", "false", "yes", "no", "on", "off"}
local FINISHED_FN = {"# a stage counts as finished when its output has the final timing lines",
                     '# (pmemd: "Total wall time", sander: "Run   done at")',
                     'finished() { [ -s "$1" ] && grep -qE "Total wall time|Run +done at" "$1"; }', ""}
local OUT_OF_DATE_FN = {"# a dry copy is out of date when it is missing or older than the output of one of its runs",
                        'dry_out_of_date() { [ -s "$1" ] || return 0; local f="$1" o; shift; '
                        .. 'for o in "$@"; do [ "$f" -ot "$o" ] && return 0; done; return 1; }', ""}

-- a stage's Auto / Yes / No option; only MD stages have them (a minimisation stage: Auto)
local function choice(st, key)
    local value = st[key]
    if st.kind == "md" and (value == "yes" or value == "no") then
        return value
    end
    return "auto"
end

-- the stage's own dry label as given ("": none; only MD stages have one)
local function dry_label(st)
    if st.kind == "md" and type(st.dry) == "string" then
        return text.strip(st.dry)
    end
    return ""
end

-- why `label` (not empty) cannot be one: the end of the check's message, or "" when it can
local function dry_label_problem(label)
    if not label:match("^[A-Za-z0-9_%-]+$") then
        return "may hold only letters, digits, '-' and '_'"
    end
    if label == "pdb" or label == "topology" or label == "trajectory" or label:sub(1, 4) == "pdb_" then
        return "is reserved: dry_pdb, dry_topology, dry_trajectory and dry_pdb_<stage> name the step's other dry outputs"
    end
    if common.contains(BOOLEAN_WORDS, text.lower(label)) then
        return "reads as a true/false value: give a name (e.g. the stage's) or leave it empty"
    end
    return ""
end

-- 'stage relax1', 'stages heat1, hold1'
local function stage_list(names)
    return (#names == 1 and "stage " or "stages ") .. join(names, ", ")
end

local function index_of(list, x)
    for k, y in ipairs(list) do
        if y == x then
            return k
        end
    end
    return nil
end

-- roles: what each stage does besides running (1-based stage indices). separate[k]: runs in the separate
-- script; exported: the stages whose trajectory goes out on 'trajectory'; dry_labels (in the order they first
-- occur) with dry[label] = the stages dried into its file, in stage order; dry_pdbs: the stages with a dry PDB.
-- A label the check refuses is no label.
local function roles(s)
    local stages = s.stages or {}
    local r = {separate = {}, exported = {}, dry = {}, dry_labels = {}, dry_pdbs = {}, main = {}}
    for k, st in ipairs(stages) do
        local mode = choice(st, "separate")
        if mode == "auto" then
            r.separate[k] = (s.separate_production and st.production) and true or false
        else
            r.separate[k] = mode == "yes"
        end
        if not r.separate[k] then
            r.main[#r.main + 1] = k
        end
    end
    r.split = #r.main < #stages
    local traj = {}
    for k, st in ipairs(stages) do
        if st.kind == "md" and (st.ntwx or 0) > 0 then
            traj[#traj + 1] = k
        end
    end
    local all_auto = true
    for _, st in ipairs(stages) do
        if choice(st, "export") ~= "auto" then
            all_auto = false
        end
    end
    for _, k in ipairs(traj) do
        local export = choice(stages[k], "export")
        if (export == "auto" and stages[k].production) or export == "yes" then
            r.exported[#r.exported + 1] = k
        end
    end
    if #r.exported == 0 and all_auto and #traj > 0 then
        r.exported = {traj[#traj]}  -- as before: the last MD stage with a trajectory
    end
    for _, k in ipairs(traj) do
        local label = dry_label(stages[k])
        if label ~= "" and dry_label_problem(label) ~= "" then
            label = ""
        end
        if label == "" and s.dry_traj and stages[k].production then
            label = DRY_PROD
        end
        if label ~= "" then
            if r.dry[label] == nil then
                r.dry[label] = {}
                r.dry_labels[#r.dry_labels + 1] = label
            end
            local members = r.dry[label]
            members[#members + 1] = k
        end
    end
    for k, st in ipairs(stages) do
        if st.kind == "md" and st.dry_pdb then
            r.dry_pdbs[#r.dry_pdbs + 1] = k
        end
    end
    return r
end

local function tags_of(s)
    local tags = {}
    for k, st in ipairs(s.stages or {}) do
        tags[k] = stage_tag(st, k)
    end
    return tags
end

-- ---- checks -------------------------------------------------------------------------------------------

local function check(s, ctx)
    local out = {}
    local stages = s.stages
    if #stages == 0 then
        return {mdb.issue("error", "add at least one stage", {"stages"})}
    end
    local tags = tags_of(s)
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
    local jumps = false  -- an MD stage changes the temperature without a ramp from the previous one's
    -- the temperature a continued run starts at: the previous MD stage's temp0, for the first stage the one the
    -- input restart was run at when its step says so (an Amber MD step's restart output)
    local prev_temp = nil
    if input_velocities(s, ctx) then
        local t0 = ctx.data("coordinates").temp0
        if present(t0) then
            prev_temp = t0
        end
    end
    local prev_name = "the input restart"
    local no_frames = {}  -- production stages on Auto without trajectory frames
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
            prev_temp = nil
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
                -- WG-43 (MDATK 0.0.13): a continued run is at the previous temperature: fine when the ramp starts
                -- there (tempi); when that temperature is not known, only a heating ramp is warned
                local off
                if prev_temp == nil then
                    off = st.tempi <= st.temp0
                else
                    off = math.abs(st.tempi - prev_temp) >= 1e-6
                end
                if irest == 1 and off then
                    if prev_temp == nil then
                        issue(out, "warning", label .. ": a ramp from tempi on a continued run starts "
                            .. "below the current temperature", {key .. "ramp"})
                    else
                        issue(out, "warning", label .. ": the ramp starts at tempi = " .. text.format("g", st.tempi)
                            .. " K, but " .. prev_name .. " ended at " .. text.format("g", prev_temp) .. " K",
                            {key .. "ramp", key .. "tempi"})
                    end
                end
            end
            -- WG-36 (MDATK 0.1.1's condition; 0.1.4 greys tempi out by the same rule): a ramp starts at tempi
            if irest == 1 and not st.ramp and st.tempi ~= 0.0 and st.tempi ~= st.temp0 and st.restart ~= "new" then
                issue(out, "info", label .. ": tempi is ignored when velocities are continued", {key .. "tempi"})
            end
            local export = choice(st, "export")
            if st.ntwx == 0 and export == "yes" then
                issue(out, "error", label .. ": its trajectory is to be passed on ('Pass the trajectory on': Yes), "
                    .. "but it writes none (ntwx=0): set ntwx above 0, or 'Pass the trajectory on' to No",
                    {key .. "ntwx", key .. "export"})
            elseif st.ntwx == 0 and export == "auto" and st.production then
                no_frames[#no_frames + 1] = k  -- warned below, with what goes out instead
            end
            local dry = dry_label(st)
            if dry ~= "" then
                local problem = dry_label_problem(dry)
                if problem ~= "" then
                    issue(out, "error", label .. ": the dry label '" .. dry .. "' " .. problem, {key .. "dry"})
                end
                if st.ntwx == 0 then
                    issue(out, "error", label .. ": the dry label '" .. dry .. "' needs a trajectory: set "
                        .. "'Trajectory frame every (ntwx)' above 0", {key .. "dry", key .. "ntwx"})
                end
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
            -- WG-43: a change of temperature from the previous MD stage is deliberate when the stage ramps from there
            if #temps > 0 then
                local last = temps[#temps][3]
                if math.abs(st.temp0 - last) >= 1e-6 and not (st.ramp and math.abs(st.tempi - last) < 1e-6) then
                    jumps = true
                end
            end
            temps[#temps + 1] = {k, tags[k], st.temp0}
            prev_kind = "md"
            prev_temp, prev_name = st.temp0, label
            local dup = duplicated_keys(st.extra_cntrl)
            if #dup > 0 then
                issue(out, "warning", label .. ": extra &cntrl settings override generated ones: "
                    .. join(dup, ", "), {key .. "extra_cntrl"})
            end
        end
    end
    local r = roles(s)
    -- a production stage without frames: say what the 'Trajectory' output carries instead
    local asked = {}
    for _, j in ipairs(r.exported) do
        if stages[j].production or choice(stages[j], "export") == "yes" then
            asked[#asked + 1] = j
        end
    end
    for _, k in ipairs(no_frames) do
        local instead = ""
        if #asked == 0 then
            if #r.exported > 0 then
                instead = ": the 'Trajectory' output carries stage " .. tags[r.exported[1]] .. " instead"
            else
                instead = ": the step passes no trajectory on"
            end
        end
        issue(out, "warning", "stage " .. tags[k] .. ": production stage without trajectory output (ntwx=0)" .. instead,
            {"stages." .. str(k - 1) .. ".ntwx"})
    end
    -- the fallback of Auto everywhere passes on an earlier stage when the last MD stages write no frames
    local md_stages = {}
    for j, x in ipairs(stages) do
        if x.kind == "md" then
            md_stages[#md_stages + 1] = j
        end
    end
    if #r.exported > 0 and #asked == 0 and #no_frames == 0 and r.exported[#r.exported] ~= md_stages[#md_stages] then
        local fell = r.exported[#r.exported]
        local later, names, keys = {}, {}, {}
        for _, j in ipairs(md_stages) do
            if j > fell then
                later[#later + 1] = j
                names[#names + 1] = tags[j]
                keys[#keys + 1] = "stages." .. str(j - 1) .. ".ntwx"
            end
        end
        keys[#keys + 1] = "stages." .. str(fell - 1) .. ".export"
        issue(out, "warning", stage_list(names) .. " " .. (#later == 1 and "writes" or "write") .. " no trajectory "
            .. "frames (ntwx=0), so the 'Trajectory' output carries stage " .. tags[fell] .. " instead: set ntwx above "
            .. "0, or say with 'Pass the trajectory on' which stage goes out (No on every stage: none)", keys)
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
    -- WG-43: dry copies that would write one file, or a stage's own trajectory
    local file_tags, file_labels = {}, {}
    for _, label in ipairs(r.dry_labels) do
        local ftag = common.sanitize_tag("dry-" .. label)
        if file_labels[ftag] == nil then
            file_labels[ftag] = {}
            file_tags[#file_tags + 1] = ftag
        end
        local labels = file_labels[ftag]
        labels[#labels + 1] = label
    end
    local raw = {}
    for _, run in ipairs(segments(s, ctx)) do
        if run.nc ~= "" then
            raw[run.rtag] = run
        end
    end
    for _, ftag in ipairs(file_tags) do
        local labels = file_labels[ftag]
        local keys, shown = {}, {}
        for _, label in ipairs(labels) do
            shown[#shown + 1] = text.repr(label)
            for _, k in ipairs(r.dry[label]) do
                keys[#keys + 1] = "stages." .. str(k - 1) .. ".dry"
            end
        end
        if #labels > 1 then
            issue(out, "error", "the dry labels " .. join(shown, ", ") .. " would write the same file ("
                .. ctx.name(ftag, "nc") .. "); give them one label or distinct ones", keys)
        end
        local run = raw[ftag]
        if run ~= nil then
            local what
            if #labels == 1 and labels[1] == DRY_PROD then
                what = "the dry production trajectory"
            else
                what = "the dry label" .. (#labels > 1 and "s" or "") .. " " .. join(shown, ", ")
            end
            local seg = run.nseg > 1 and (" (segment " .. str(run.seg) .. ")") or ""
            local more = {}
            for _, key in ipairs(keys) do
                more[#more + 1] = key
            end
            more[#more + 1] = "stages." .. str(run.index - 1) .. ".name"
            if common.contains(labels, DRY_PROD) and s.dry_traj then
                more[#more + 1] = "dry_traj"
            end
            issue(out, "error", what .. " would write " .. ctx.name(ftag, "nc") .. ", the trajectory of stage "
                .. tags[run.index] .. seg .. ": rename one of them", more)
        end
    end
    -- WG-43: the separately run stages follow one another (a stage of the main script between two of them
    -- would make the later one wait for a restart the main script writes only after the separate script)
    local seps = {}
    for k = 1, #stages do
        if r.separate[k] then
            seps[#seps + 1] = k
        end
    end
    local between = {}
    if #seps > 0 then
        for k = seps[1], seps[#seps] do
            if not r.separate[k] then
                between[#between + 1] = k
            end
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
        local all_min, any_min = true, false
        for _, k in ipairs(between) do
            if stages[k].kind == "min" then
                any_min = true
            else
                all_min = false
            end
        end
        local fix
        if all_min then
            fix = "move " .. (one and "it" or "them") .. " before or after the separately run stages (a minimisation "
                .. "always runs in the main script)"
        else
            fix = "set 'Run in the separate script' to Yes for " .. (one and "it" or "them") .. ", or move "
                .. (one and "it" or "them") .. " before or after the separately run stages"
                .. (any_min and " (a minimisation always runs in the main script)" or "")
        end
        local names, keys = {}, {}
        for _, k in ipairs(between) do
            names[#names + 1] = tags[k]
            keys[#keys + 1] = "stages." .. str(k - 1) .. "." .. (stages[k].kind == "min" and "kind" or "separate")
        end
        issue(out, "error", stage_list(names) .. " " .. (one and "runs" or "run") .. " in the main script between "
            .. "stages of the separate script: stage " .. tags[later] .. " would start from a restart that the main "
            .. "script writes only once the separate script has finished, so neither could finish; " .. fix, keys)
    end
    if jumps then  -- changes of temperature through ramps from the previous stage's are deliberate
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
    if s.separate_production and not r.split then
        local production = false
        for _, st in ipairs(stages) do
            if st.kind == "md" and st.production then
                production = true
            end
        end
        if not production then
            issue(out, "info", "no stage is marked as production; everything runs in one script", {"separate_production"})
        else
            issue(out, "info", "every production stage runs in the main script ('Run in the separate script': No); "
                .. "everything runs in one script", {"separate_production"})
        end
    end
    if not common.env_has_amber(s) then
        issue(out, "info", "no environment setup: pmemd and cpptraj must be on PATH when the "
            .. "script runs", {"env_setup"})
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
    local r = roles(s)
    local tags = tags_of(s)
    local ports = {{name = "topology", label = "Topology (parm7)", kinds = {"parm7"}},
                   {name = "restart", label = "Final restart (rst7)", kinds = {"rst7"}}}
    if #r.exported > 0 then
        ports[#ports + 1] = {name = "trajectory", label = "Trajectory", kinds = {"nc"}, multiple = true}
    end
    if s.dry_pdb and #r.main > 0 then
        ports[#ports + 1] = {name = "dry_pdb", label = "Dry final PDB", kinds = {"pdb"}}
    end
    if #r.dry_labels > 0 then
        ports[#ports + 1] = {name = "dry_topology", label = "Dry topology", kinds = {"parm7"}}
    end
    if r.dry[DRY_PROD] ~= nil then
        ports[#ports + 1] = {name = "dry_trajectory", label = "Dry trajectory", kinds = {"nc"}}
    end
    for _, label in ipairs(r.dry_labels) do
        if label ~= DRY_PROD then
            local names = {}
            for _, k in ipairs(r.dry[label]) do
                names[#names + 1] = tags[k]
            end
            local shown = "Dry trajectory " .. label
            if not (#names == 1 and names[1] == label) then
                shown = shown .. " (" .. join(names, ", ") .. ")"
            end
            ports[#ports + 1] = {name = "dry_" .. label, label = shown, kinds = {"nc"},
                                 tooltip = "Dry, imaged trajectory of " .. stage_list(names) .. " (dry label " .. label .. ")"}
        end
    end
    for _, k in ipairs(r.dry_pdbs) do
        ports[#ports + 1] = {name = "dry_pdb_" .. tags[k], label = "Dry PDB of " .. tags[k], kinds = {"pdb"},
                             tooltip = "Dry PDB of the last frame of stage " .. tags[k]}
    end
    -- one port per name, as output_values has one value (two stages of one name are an error)
    local seen, out = {}, {}
    for _, p in ipairs(ports) do
        if not seen[p.name] then
            seen[p.name] = true
            out[#out + 1] = p
        end
    end
    return out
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
        local data = mdb.dict{{"velocities", last.stage.kind == "md"}}
        if last.stage.kind == "md" then  -- the temperature it ends at (a ramp ends at temp0): continued runs start there
            data.temp0 = last.stage.temp0
        end
        out.restart = mdb.port({ctx.own(last.rtag, "rst7")}, "rst7", data)
    end
    local r = roles(s)
    local tags = tags_of(s)
    local function names_of(list)
        local names = {}
        for _, k in ipairs(list) do
            names[#names + 1] = tags[k]
        end
        return mdb.list(names)
    end
    if #r.exported > 0 then
        local paths = {}
        for _, run in ipairs(runs) do
            if index_of(r.exported, run.index) then
                paths[#paths + 1] = ctx.from_own(run.nc)
            end
        end
        out.trajectory = mdb.port(paths, "nc", mdb.dict{{"stages", names_of(r.exported)}})
    end
    if s.dry_pdb and #r.main > 0 then
        out.dry_pdb = mdb.port({ctx.own("dry", "pdb")}, "pdb")
    end
    if #r.dry_labels > 0 then
        out.dry_topology = mdb.port({ctx.own("dry", "parm7")}, "parm7", mdb.dict{{"box", false}})
    end
    if r.dry[DRY_PROD] ~= nil then
        out.dry_trajectory = mdb.port({ctx.own("dry-prod", "nc")}, "nc", mdb.dict{{"stages", names_of(r.dry[DRY_PROD])}})
    end
    for _, label in ipairs(r.dry_labels) do
        if label ~= DRY_PROD then
            out["dry_" .. label] = mdb.port({ctx.own("dry-" .. label, "nc")}, "nc",
                mdb.dict{{"stages", names_of(r.dry[label])}, {"label", label}})
        end
    end
    for _, k in ipairs(r.dry_pdbs) do
        out["dry_pdb_" .. tags[k]] = mdb.port({ctx.own("dry-" .. tags[k], "pdb")}, "pdb", mdb.dict{{"stage", tags[k]}})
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
    local dry = s.dry_pdb or s.dry_traj
    for _, st in ipairs(s.stages or {}) do
        if st.kind == "md" and (dry_label(st) ~= "" or st.dry_pdb) then
            dry = true
        end
    end
    if dry then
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

-- the shell tests that succeed once the separate script has finished: its stages, then the dry copies it makes, in
-- its order (the dry production trajectory last)
local function separate_done(s, ctx, runs, r)
    local tags = tags_of(s)
    local tests, ks, seen = {}, {}, {}
    for _, run in ipairs(runs) do
        if r.separate[run.index] then
            tests[#tests + 1] = "finished " .. run.out
            if not seen[run.index] then
                seen[run.index] = true
                ks[#ks + 1] = run.index
            end
        end
    end
    table.sort(ks)
    for _, k in ipairs(ks) do
        for _, label in ipairs(r.dry_labels) do
            local members = r.dry[label]
            if label ~= DRY_PROD and members[#members] == k then
                tests[#tests + 1] = "[ -s " .. ctx.name("dry-" .. label, "nc") .. " ]"
            end
        end
        if index_of(r.dry_pdbs, k) then
            tests[#tests + 1] = "[ -s " .. ctx.name("dry-" .. tags[k], "pdb") .. " ]"
        end
    end
    local prod = r.dry[DRY_PROD]
    if prod ~= nil and r.separate[prod[#prod]] then
        tests[#tests + 1] = "[ -s " .. ctx.name("dry-prod", "nc") .. " ]"
    end
    return tests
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
    local r = roles(s)
    local sep = r.separate
    local prod_split = r.split  -- some stage runs in the separate script
    local tags = tags_of(s)

    local function preamble(title, script, separate)
        local lines = text.script_header(title, ctx, s, script, {"Amber " .. s.amber_version .. "; engine " .. engine .. "."},
                                         separate or false)
        if engine == "pmemd.cuda" and text.strip(s.gpu) ~= "" then
            extend(lines, {"export CUDA_VISIBLE_DEVICES=" .. text.strip(s.gpu), ""})
        end
        extend(lines, {'PMEMD="' .. pmemd .. '"', "TOP=" .. top_word, ""})
        if s.resume then
            extend(lines, FINISHED_FN)
        end
        return lines
    end

    local main_name = ctx.name(TAG, "sh")
    local prod_name = ctx.name("amber-prod", "sh")
    local what = "the production stages"
    for k, st in ipairs(s.stages) do
        if sep[k] and not st.production then
            what = "the separately run stages"
        end
    end
    local main = preamble("Amber MD stages", main_name)
    local prod = main
    if prod_split then
        prod = preamble(what == "the production stages" and "Amber production" or "Amber MD stages run separately",
                        prod_name, true)
    end
    local flag = (prod_split and s.waiting_exit == "file") and md.waiting_file(main_name) or ""
    local waiting = {}
    -- split production: the main script's stages before it (production starts from them) and after it
    local before, after = {}, {}
    if prod_split then  -- the main script must not report success while production has not run
        local head
        head, waiting = md.separate_check(prod_name, separate_done(s, ctx, runs, r), what, flag)
        if not s.resume then
            extend(main, FINISHED_FN)
        end
        extend(main, head)
    end
    local strip_mask = s.strip_mask:gsub(" +", "")
    local dry_mask = s.dry_mask:gsub(" +", "")
    local parm_written = {}  -- the scripts whose first dry trajectory writes the dry topology (parmout)

    -- the lines after cpptraj wrote `path`.part: renamed once complete
    local function made(path)
        return {text.require_file(path .. PART_EXT, "cpptraj"), "mv -f " .. path .. PART_EXT .. " " .. path, ""}
    end

    -- {file, the output files of the runs it is made from, cpptraj lines} of the dry copies made right after
    -- stage k: the dry trajectories whose last stage it is and its dry PDB
    local function dry_copies(k, script)
        local out = {}
        for _, label in ipairs(r.dry_labels) do
            local members = r.dry[label]
            if label ~= DRY_PROD and members[#members] == k then
                local nc = ctx.name("dry-" .. label, "nc")
                local parm = not parm_written[script]
                parm_written[script] = true
                local names, outs = {}, {}
                for _, m in ipairs(members) do
                    names[#names + 1] = tags[m]
                end
                local lines = {"# Dry, imaged copy of the trajectory of " .. stage_list(names) .. " (dry label " .. label
                               .. ")" .. (parm and " and the dry topology" or ""), "cpptraj << EOF", 'parm "$TOP"'}
                for _, run in ipairs(runs) do
                    if index_of(members, run.index) then
                        lines[#lines + 1] = "trajin " .. run.nc
                        outs[#outs + 1] = run.out
                    end
                end
                extend(lines, {"autoimage", "strip " .. dry_mask .. (parm and (" parmout " .. ctx.name("dry", "parm7")) or ""),
                               "trajout " .. nc .. PART_EXT .. " netcdf", "run", "EOF"})
                extend(lines, made(nc))
                out[#out + 1] = {nc, outs, lines}
            end
        end
        if index_of(r.dry_pdbs, k) then
            local last
            for _, run in ipairs(runs) do
                if run.index == k then
                    last = run
                end
            end
            local pdb = ctx.name("dry-" .. tags[k], "pdb")
            local lines = {"# Strip a dry PDB of the last frame of " .. tags[k] .. " for visual checks",
                           "cpptraj << EOF", 'parm "$TOP"', "trajin " .. last.rst, "strip " .. strip_mask,
                           "trajout " .. pdb .. PART_EXT .. " pdb", "run", "EOF"}
            extend(lines, made(pdb))
            out[#out + 1] = {pdb, {last.out}, lines}
        end
        return out
    end

    -- the dry copies of the stages before the separate script come after them, outside the part that is not
    -- run again once it has finished: made when one of those stages' pmemd runs ran, and when missing or older
    -- than the output of one of its runs
    local held = {}
    local first_sep = #sep + 1
    for k = 1, #sep do
        if sep[k] then
            first_sep = k
            break
        end
    end
    local prod_group = r.dry[DRY_PROD]
    local prod_held = prod_split and prod_group ~= nil and prod_group[#prod_group] < first_sep
    local mark_runs = false
    if prod_split then
        for _, label in ipairs(r.dry_labels) do
            local members = r.dry[label]
            if members[#members] < first_sep then
                mark_runs = true
            end
        end
        for _, k in ipairs(r.dry_pdbs) do
            if k < first_sep then
                mark_runs = true
            end
        end
    end
    local prev_rst = crd
    local seen_prod = false
    for _, run in ipairs(runs) do
        local st = run.stage
        local target
        if prod_split and sep[run.index] then
            target, seen_prod = prod, true
        elseif prod_split then
            target = seen_prod and after or before
        else
            target = main
        end
        local ref = s.restraint_ref == "initial" and crd or prev_rst
        local exe = st.kind == "min" and min_pmemd or "$PMEMD"
        local seg = run.nseg > 1 and (" (segment " .. str(run.seg) .. "/" .. str(run.nseg) .. ")") or ""
        local cmd = exe .. " -O -i " .. mdin_of[run.index][run.seg] .. ' -p "$TOP" -c ' .. prev_rst .. " -ref " .. ref
            .. " -o " .. run.out .. " -r " .. run.rst .. (run.nc ~= "" and (" -x " .. run.nc) or "") .. " -inf " .. run.inf
        local title = st.title
        if not present(title) or title == "" then
            title = st.name
        end
        target[#target + 1] = "# " .. run.rtag .. seg .. ": " .. title
        local ran = (mark_runs and target == before) and (STAGES_RAN .. "=1") or nil
        if s.resume then
            extend(target, {"if finished " .. run.out .. "; then", '  echo "' .. run.rtag .. ': already finished - skipping"',
                            "else", "  " .. cmd})
            if ran then
                target[#target + 1] = "  " .. ran
            end
            target[#target + 1] = "fi"
        else
            target[#target + 1] = cmd
            if ran then
                target[#target + 1] = ran
            end
        end
        extend(target, {text.require_file(run.rst, "pmemd (" .. run.rtag .. ")"), ""})
        prev_rst = run.rst
        if run.seg == run.nseg then  -- after the stage's last segment: its dry copies, in its script part
            local in_sep = prod_split and sep[run.index]
            local copies = dry_copies(run.index, in_sep and "separate" or "main")
            if prod_split and not in_sep and not seen_prod then
                extend(held, copies)
            else
                for _, copy in ipairs(copies) do
                    extend(target, copy[3])
                end
            end
        end
    end
    local prod_lines = {}
    local prod_outs = {}
    if prod_group ~= nil then
        prod_lines = {"# Dry, imaged copy of the production trajectory (and its topology)", "cpptraj << EOF", 'parm "$TOP"'}
        for _, run in ipairs(runs) do
            if index_of(prod_group, run.index) then
                prod_lines[#prod_lines + 1] = "trajin " .. run.nc
                prod_outs[#prod_outs + 1] = run.out
            end
        end
        extend(prod_lines, {"autoimage", "strip " .. dry_mask .. " parmout " .. ctx.name("dry", "parm7")})
    end
    if prod_held then  -- its stages run before the separate script: made with their other dry copies
        local dry_prod = ctx.name("dry-prod", "nc")
        local lines = extend(extend({}, prod_lines), {"trajout " .. dry_prod .. PART_EXT .. " netcdf", "run", "EOF"})
        extend(lines, made(dry_prod))
        held[#held + 1] = {dry_prod, prod_outs, lines}
    end
    if prod_split then  -- before production; then wait for it; then the stages that continue from it
        extend(main, md.skip_when_done(before, what))
        if #held > 0 then
            extend(main, OUT_OF_DATE_FN)
        end
        for _, copy in ipairs(held) do
            main[#main + 1] = 'if [ -n "${' .. STAGES_RAN .. ':-}" ] || dry_out_of_date ' .. copy[1] .. " "
                .. join(copy[2], " ") .. "; then"
            local lines = copy[3]
            for k = 1, #lines - 1 do
                main[#main + 1] = lines[k]
            end
            extend(main, {"fi", ""})
        end
        if #after > 0 then
            extend(main, waiting)
            extend(main, after)
            waiting = {}
        end
    end
    local main_runs = {}
    for _, run in ipairs(runs) do
        if not (prod_split and sep[run.index]) then
            main_runs[#main_runs + 1] = run
        end
    end
    if #main_runs > 0 and s.dry_pdb then
        local dry = ctx.name("dry", "pdb")
        local last = main_runs[#main_runs]
        extend(main, {"# Strip a dry PDB of " .. last.rtag .. " for visual checks", "cpptraj << EOF", 'parm "$TOP"',
                      "trajin " .. last.rst, "strip " .. strip_mask, "trajout " .. dry .. " pdb", "run",
                      "EOF", text.require_file(dry, "cpptraj"), ""})
    end
    if prod_group ~= nil and not prod_held then  -- where it always was: at the end of the script that runs its last stage
        local last = (prod_split and sep[prod_group[#prod_group]]) and prod or main
        extend(last, prod_lines)
        extend(last, {"trajout " .. ctx.name("dry-prod", "nc") .. " netcdf", "run", "EOF",
                      text.require_file(ctx.name("dry-prod", "nc"), "cpptraj"), ""})
    end
    extend(main, waiting)
    extend(main, md.waiting_done(flag))
    files[#files + 1] = mdb.file(main_name, join(main, "\n"), "run", "runs the MD stages")
    if prod_split then
        files[#files + 1] = mdb.file(prod_name, join(prod, "\n"), "run-separate", "runs " .. what)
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
