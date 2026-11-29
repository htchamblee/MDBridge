-- SimRNA folding: the config file, sequence / secondary-structure / restraint files, parallel
-- replica-exchange runs and the clustering / all-atom reconstruction that follows (clustering,
-- SimRNA_trafl2pdbs). MDATK v0.0.4.1's mdatk/workflows/simrna.py (MDATK's own code, ported to the
-- Lua API of docs/specs/m7-plan.md 4.4); the schema is core's (owner decision D2), the secondary
-- structure is read as the restraint steps read it (secstruct.lua).
--
-- MDBridge's differences (docs/DIFFERENCES.md; the MDATK version whose design they follow):
--   WG-01 (0.1.0) a hand-picked start PDB is written through shell_quote
--   WG-07 (0.1.0) the run script ends with an error when every SimRNA run failed, and warns with the
--         number of failed runs otherwise
--   WG-08 (0.1.0) the clustering script's first-frame lookup cannot end it silently (SIGPIPE of ls
--         under pipefail)
--   WG-09 (0.1.0) the clustering script removes the clusters and models of an earlier run first
--   WG-10 (0.1.0) a secondary-structure file without a sequence line is an error that says so
--         (secstruct.lua)
--   WG-20 (0.1.0) without clustering, the run script writes the promised output 'trajectory' itself
--   MO-02 restraint keywords (SLOPE, WELL, DISTANCE) are compared in ASCII upper case (MDATK's
--         Unicode upper case also took e.g. "ſlope")
--   MO-04 a plan written on Windows keeps its absolute paths ('D:/...') absolute in the runs (MDATK
--         prefixed them with ../../)

local T = mdb.text
local RNA = mdb.rna
local secstruct = mdb.require("secstruct")
local strip = T.strip

local TAG = "simrna"

local function append(list, items)
    for _, item in ipairs(items) do
        list[#list + 1] = item
    end
    return list
end

local function replace(text, old, new)
    local out, from = {}, 1
    while true do
        local i, j = string.find(text, old, from, true)
        if i == nil then
            out[#out + 1] = string.sub(text, from)
            return table.concat(out)
        end
        out[#out + 1] = string.sub(text, from, i - 1)
        out[#out + 1] = new
        from = j + 1
    end
end

local function without(list, value)
    local out = {}
    for _, item in ipairs(list) do
        if item ~= value then
            out[#out + 1] = item
        end
    end
    return out
end

local function contains(list, value)
    for _, item in ipairs(list) do
        if item == value then
            return true
        end
    end
    return false
end

local function is_null(value)
    return value == nil or value == mdb.null
end

-- MO-04: absolute as the plan writes paths (WP-03): '/...', and on Windows 'D:/...' (MDATK: '/' only)
local function is_absolute(path)
    return string.sub(path, 1, 1) == "/" or string.find(path, "^%a:[/\\]") ~= nil
end

-- a step-relative path as seen from runs/rNN
local function up(path)
    if path == "" or is_absolute(path) then
        return path
    end
    return "../../" .. path
end

-- ss_lines: the SimRNA secondary structure, one "()" line per bracket type (pseudoknots on extra
-- lines), chains separated by spaces
local function ss_lines(model)
    if #model.pairs == 0 then
        return {}
    end
    local by_opener = {}
    for _, pair in ipairs(model.pairs) do
        local opener = string.sub(model.dotbracket, pair[1], pair[1])
        local list = by_opener[opener]
        if list == nil then
            list = {}
            by_opener[opener] = list
        end
        list[#list + 1] = pair
    end
    local length = RNA.length(model)
    local lines = {}
    for _, opener in ipairs({ "(", "[", "{", "<" }) do
        local pairs_of = by_opener[opener]
        if pairs_of ~= nil then
            local chars = {}
            for k = 1, length do
                chars[k] = "."
            end
            for _, pair in ipairs(pairs_of) do
                chars[pair[1]] = "("
                chars[pair[2]] = ")"
            end
            lines[#lines + 1] = RNA.split(model, table.concat(chars))
        end
    end
    return lines
end

-- SimRNATool.model: the secondary structure (a file wins over the typed fields), else the typed
-- sequence alone; nil when there is none
local function simrna_model(s, ctx)
    local model, _, issues = secstruct.secondary_structure(s, ctx)
    if model == nil and #issues == 0 and strip(s.sequence) ~= "" then
        local ok, result = pcall(RNA.build_model, s.sequence, "")
        if ok then
            model = result
        elseif type(result) == "table" and result.type == "ValueError" then
            issues[#issues + 1] = mdb.issue("error", mdb.error_message(result), { "sequence" })
        else
            error(result, 0)
        end
    end
    return model, issues
end

-- round(x, 2) of Python: the float nearest to x's correctly rounded two-decimal text
local function round2(x)
    return tonumber(T.format(".2f", x))
end

local function threshold(s, model)
    if not is_null(s.threshold) then
        return s.threshold + 0.0
    end
    return round2(0.1 * (model ~= nil and RNA.length(model) or 50))
end

local step = { name = "simrna" }

function step.resources(s)
    return { "simrna" }
end

function step.describe(s)
    return T.str(s.runs) .. " runs × " .. T.str(s.replicas) .. " replicas"
end

local BEST = { name = "best", label = "Best model (PDB)", kinds = { "pdb" } }
local MODELS = { name = "models", label = "Models (PDB)", kinds = { "pdb" }, multiple = true }
local TRAJECTORY = { name = "trajectory", label = "SimRNA trajectories", kinds = { "trafl" }, multiple = true }

function step.output_ports(s)
    if s.cluster then
        return { BEST, MODELS, TRAJECTORY }
    end
    return { TRAJECTORY }
end

function step.output_values(s, ctx)
    -- MDATK's order: trajectory, then best and models
    local out = mdb.dict { { "trajectory", mdb.port({ ctx.own("simrna-all", "trafl") }, "trafl") } }
    if s.cluster then
        local models = {}
        for k = 1, s.n_models do
            models[#models + 1] = ctx.own("model-" .. T.format("02d", k), "pdb")
        end
        out.best = mdb.port({ models[1] }, "pdb")
        out.models = mdb.port(models, "pdb")
    end
    return out
end

function step.check(s, ctx)
    local model, out = simrna_model(s, ctx)
    local function add(level, message, keys)
        out[#out + 1] = mdb.issue(level, message, keys)
    end
    if model == nil and not ctx.has("structure") then
        if #out == 0 then
            add("error", "enter the sequence (or connect a starting PDB)", { "sequence" })
        end
        return out
    end
    if model ~= nil and #model.pairs > 0 and not s.use_ss then
        add("info", "the secondary structure is entered but not used as restraints", { "use_ss" })
    end
    if model ~= nil and #model.pairs == 0 and s.use_ss and not ctx.has("structure") then
        add("warning", "no secondary structure: folding without restraints rarely converges for more than ~30 " ..
            "nucleotides", { "dotbracket" })
    end
    if model ~= nil then
        local complementary = append(append({}, RNA.CANONICAL), RNA.WOBBLE)
        for _, pair in ipairs(model.pairs) do
            local kind = RNA.pair_type(model, pair[1], pair[2])
            if not contains(complementary, kind) then
                add("warning", "residues " .. T.str(pair[1]) .. "-" .. T.str(pair[2]) .. " (" .. kind ..
                    ") are paired but not complementary", { "dotbracket" })
                break
            end
        end
        if #model.chains > 1 and is_null(s.sphere_radius) then
            add("info", "several chains: LIMITING_SPHERE_RADIUS keeps them from drifting apart", { "sphere_radius" })
        end
    end
    if is_null(s.sphere_radius) ~= is_null(s.sphere_weight) then
        add("warning", "set both LIMITING_SPHERE_RADIUS and LIMITING_SPHERE_WEIGHT", { "sphere_radius", "sphere_weight" })
    end
    if s.write_every > s.iterations then
        add("error", "the trajectory interval exceeds the number of iterations", { "write_every" })
    end
    local frames = s.iterations // math.max(1, s.write_every)
    if s.cluster and frames * s.runs * s.replicas * s.fraction < 20 then
        add("warning", "fewer than 20 frames would be clustered; raise the fraction or the number of frames",
            { "fraction" })
    end
    if s.init_temp < s.final_temp then
        add("info", "the temperature rises during the run (INIT_TEMP < FINAL_TEMP)", { "init_temp", "final_temp" })
    end
    for _, line in ipairs(T.extra_lines(s.restraints)) do
        local keyword = string.upper(T.split(line)[1])
        if keyword ~= "SLOPE" and keyword ~= "WELL" and keyword ~= "DISTANCE" then
            add("warning", "restraint line not understood: " .. strip(line), { "restraints" })
            break
        end
    end
    if strip(s.simrna_dir) == "" then
        add("error", "give the SimRNA directory (its data/ directory is needed)", { "simrna_dir" })
    end
    return out
end

-- the run script's lines after its header: the runs and their failures (WG-07)
local function run_lines(s, args, out_base)
    local runs = T.str(s.runs)
    local exe = strip(s.exe)
    if exe == "" then
        exe = "SimRNA"
    end
    local nice = s.nice and "nice " or ""
    return {
        '[ -d "$SIMRNA_DIR/data" ] || { echo "ERROR: $SIMRNA_DIR/data not found" >&2; exit 1; }', "",
        "run_one() {", "  I=$1", '  N=$(printf "%02d" "$I")',
        '  mkdir -p "runs/r$N" && cd "runs/r$N" || return 1',
        '  ln -sfn "$SIMRNA_DIR/data" data',
        "  " .. nice .. exe .. " " .. table.concat(args, " ") .. " -R $((" .. T.str(s.seed_base) .. " + I)) -o " ..
            out_base .. " \\",
        "    > ../../" .. out_base .. '.log 2>&1 || { echo "run $N failed - see ' .. out_base ..
            '.log" >&2; : > "$FAILED/$N"; return 1; }',
        "}", "export -f run_one", "FAILED=$(mktemp -d)", "export SIMRNA_DIR FAILED", "",
        "# a failed run does not stop the others and leaves fewer frames; the step fails when every run failed",
        "seq 1 " .. runs .. " | xargs -P " .. T.str(s.parallel) .. " -I{} bash -c 'run_one {}' || true",
        'NFAILED=$(ls "$FAILED" | wc -l); rm -rf "$FAILED"',
        'if [ "$NFAILED" -ge ' .. runs .. ' ]; then echo "ERROR: every SimRNA run failed (see above)" >&2; exit 1; fi',
        'if [ "$NFAILED" -gt 0 ]; then echo "WARNING: $NFAILED of ' .. runs ..
            ' SimRNA runs failed (see above): their trajectories are missing" >&2; fi',
        "",
    }
end

local function cluster_script(s, ctx, model)
    local n = ctx.name
    local script = n("simrna-cluster", "sh")
    local all_trafl = n("simrna-all", "trafl")
    local thr = T.format("g", threshold(s, model))
    local sh = T.script_header("SimRNA: cluster the lowest-energy frames and rebuild all-atom models", ctx, s, script)
    if strip(s.simrna_dir) == "$SIMRNA" then
        sh[#sh + 1] = 'SIMRNA_DIR="${SIMRNA:?set SIMRNA to the SimRNA installation directory}"'
    else
        sh[#sh + 1] = 'SIMRNA_DIR="' .. strip(s.simrna_dir) .. '"'
    end
    local cluster_exe = strip(s.cluster_exe)
    if cluster_exe == "" then
        cluster_exe = "clustering"
    end
    local trafl2pdbs = strip(s.trafl2pdbs_exe)
    if trafl2pdbs == "" then
        trafl2pdbs = "SimRNA_trafl2pdbs"
    end
    local stem = string.sub(all_trafl, 1, -7) -- without ".trafl"
    append(sh, {
        'ln -sfn "$SIMRNA_DIR/data" data', "",
        "# all replica trajectories of all runs",
        "cat runs/r*/*.trafl > " .. all_trafl, T.require_file(all_trafl, "SimRNA"),
        "REF=$(ls runs/r*/*-000001.pdb 2>/dev/null | head -n 1 || true)", -- WG-08
        '[ -n "$REF" ] || { echo "ERROR: no first-frame PDB found in runs/" >&2; exit 1; }', "",
        -- WG-09
        "# the clusters and models of an earlier run go first: another threshold names its clusters",
        "# differently, and the loop below would read them",
        "rm -f " .. stem .. "_thrs*_clust* " .. replace(n("model-MODELNUM", "pdb"), "MODELNUM", "[0-9]*"),
        "# cluster the lowest " .. T.format("g", s.fraction * 100) .. " % of frames at " .. thr .. " Å",
        cluster_exe .. " " .. all_trafl .. " " .. T.format("g", s.fraction) .. " " .. thr .. " > " ..
            n("simrna-cluster", "log") .. " 2>&1", "",
        "# rebuild the first " .. T.str(s.n_models) .. " cluster representatives as all-atom models",
        "K=0",
        "for C in " .. stem .. "_thrs*_clust[0-9][0-9].trafl; do",
        '  [ -e "$C" ] || continue',
        "  K=$((K + 1))",
        "  [ $K -gt " .. T.str(s.n_models) .. " ] && break",
        '  N=$(printf "%02d" "$K")',
        "  " .. trafl2pdbs .. ' "$REF" "$C" 1 AA > /dev/null',
        '  AA="${C%.trafl}-000001_AA.pdb"',
        '  [ -s "$AA" ] && mv "$AA" "' .. replace(n("model-MODELNUM", "pdb"), "MODELNUM", "${N}") .. '"',
        "done",
        T.require_file(n("model-01", "pdb"), "SimRNA_trafl2pdbs"), "",
    })
    return mdb.file(script, table.concat(sh, "\n"), "run", "clusters and rebuilds models")
end

function step.generate(s, ctx)
    local n = ctx.name
    local files = {}
    local model = simrna_model(s, ctx)
    local ff = T.fortran_float
    local cfg = { "NUMBER_OF_ITERATIONS " .. T.str(s.iterations),
        "TRA_WRITE_IN_EVERY_N_ITERATIONS " .. T.str(s.write_every),
        "INIT_TEMP " .. ff(s.init_temp),
        "FINAL_TEMP " .. ff(s.final_temp),
        "",
        "BONDS_WEIGHT " .. ff(s.bonds_weight),
        "ANGLES_WEIGHT " .. ff(s.angles_weight),
        "TORS_ANGLES_WEIGHT " .. ff(s.tors_weight),
        "ETA_THETA_WEIGHT " .. ff(s.eta_theta_weight) }
    if not is_null(s.ss_weight) then
        cfg[#cfg + 1] = "SECOND_STRC_RESTRAINTS_WEIGHT " .. ff(s.ss_weight)
    end
    if not is_null(s.sphere_radius) then
        cfg[#cfg + 1] = "LIMITING_SPHERE_RADIUS " .. ff(s.sphere_radius)
    end
    if not is_null(s.sphere_weight) then
        cfg[#cfg + 1] = "LIMITING_SPHERE_WEIGHT " .. ff(s.sphere_weight)
    end
    for _, line in ipairs(T.extra_lines(s.extra_config)) do
        cfg[#cfg + 1] = strip(line)
    end
    local config = n(TAG, "config")
    files[#files + 1] = mdb.file(config, table.concat(cfg, "\n") .. "\n", "input", "SimRNA config.dat")
    local args = { "-c ../../" .. config }
    if ctx.has("structure") then
        args[#args + 1] = "-p " .. T.shell_quote(up(ctx.inp("structure"))) -- WG-01
    elseif model ~= nil then
        local seq = n(TAG, "seq")
        files[#files + 1] = mdb.file(seq, RNA.split(model, T.lower(RNA.sequence(model))) .. "\n", "input",
            "sequence (chains separated by spaces)")
        args[#args + 1] = "-s ../../" .. seq
    end
    if model ~= nil and s.use_ss then
        local lines = ss_lines(model)
        if #lines > 0 then
            local ss = n(TAG, "ss")
            files[#files + 1] = mdb.file(ss, table.concat(lines, "\n") .. "\n", "input", "secondary-structure restraints")
            args[#args + 1] = "-S ../../" .. ss
        end
    end
    local restraints = T.extra_lines(s.restraints)
    if #restraints > 0 then
        local rfile = n(TAG, "restraints")
        local stripped = {}
        for _, line in ipairs(restraints) do
            stripped[#stripped + 1] = strip(line)
        end
        files[#files + 1] = mdb.file(rfile, table.concat(stripped, "\n") .. "\n", "input", "distance restraints")
        args[#args + 1] = "-r ../../" .. rfile
    end
    if s.replicas > 1 then
        args[#args + 1] = "-E " .. T.str(s.replicas)
    end
    local out_base = replace(n(TAG .. "-rRUNNUM"), "RUNNUM", "${N}")
    local script = n(TAG, "sh")
    local sh = T.script_header("SimRNA: " .. T.str(s.runs) .. " runs × " .. T.str(s.replicas) .. " replicas, " ..
        T.str(s.parallel) .. " at a time", ctx, s, script, { "Each run works in runs/rNN with a link to SimRNA's data directory." })
    sh = without(sh, "set -eo pipefail") -- a failed run must not stop the others
    local sdir = strip(s.simrna_dir)
    if sdir == "$SIMRNA" then
        sh[#sh + 1] = 'SIMRNA_DIR="${SIMRNA:?set SIMRNA to the SimRNA installation directory (it contains data/)}"'
    else
        sh[#sh + 1] = 'SIMRNA_DIR="' .. sdir .. '"'
    end
    append(sh, run_lines(s, args, out_base))
    if not s.cluster then -- WG-20: the output 'trajectory' (with clustering, its script writes it)
        local all_trafl = n("simrna-all", "trafl")
        append(sh, { "# all replica trajectories of all runs", "cat runs/r*/*.trafl > " .. all_trafl,
            T.require_file(all_trafl, "SimRNA"), "" })
    end
    files[#files + 1] = mdb.file(script, table.concat(sh, "\n"), "run", "runs SimRNA")
    if s.cluster then
        files[#files + 1] = cluster_script(s, ctx, model)
    end
    return files
end

return { api = 1, version = "1.0", steps = { step } }
