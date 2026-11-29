-- Rosetta FARFAR2 (rna_denovo) and the follow-up step that clusters, extracts and annotates its
-- models: MDATK v0.0.4.1's mdatk/workflows/farfar2.py (MDATK's own code, ported to the Lua API of
-- docs/specs/m7-plan.md 4.4). The schemas (options, ports) are core's (owner decision D2).
--
-- `farfar2` writes the Rosetta FASTA / secstruct files from a typed sequence and dot-bracket, a
-- flags file and a script that runs independent seeds in parallel (xargs -P), each in its own directory
-- (runs/rNN), one silent file per run. `farfar2-models` clusters the silent files with rna_cluster
-- (or ranks every model by score), extracts the best models with extract_pdbs and annotates them
-- with x3dna-dssr.
--
-- MDBridge's differences (docs/DIFFERENCES.md; the MDATK version whose design they follow):
--   WG-01 (0.1.0) hand-picked silent files in the models script are written through shell_quote
--   WG-07 (0.1.0) the run script ends with an error when every rna_denovo run failed, and warns
--         with the number of failed runs otherwise
--   WG-09 (0.1.0) the models script removes the models (and their list) of an earlier run first
--   WG-19 (0.1.0) the models script annotates every extracted model with DSSR, also models 100 on
--   MO-01 existing FASTA / secstruct files (make_inputs off) are not read at plan time (MDATK read
--         them relative to the program's current directory); the runs read them as before
--   MO-04 a plan written on Windows keeps its absolute paths ('D:/...') absolute in the flags (MDATK
--         prefixed them with ../../)

local T = mdb.text
local RNA = mdb.rna

local RUN_DIR = "runs"
local UP = "../.." -- from runs/rNN back to the step directory

-- ---- small helpers ---------------------------------------------------------------------------------

local strip = T.strip

-- every occurrence of `old` in `text` replaced by `new` (plain text)
-- MO-04: absolute as the plan writes paths (WP-03): '/...', and on Windows 'D:/...' (MDATK: '/' only)
local function is_absolute(path)
    return string.sub(path, 1, 1) == "/" or string.find(path, "^%a:[/\\]") ~= nil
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

local function append(list, items)
    for _, item in ipairs(items) do
        list[#list + 1] = item
    end
    return list
end

local function contains(list, value)
    for _, item in ipairs(list) do
        if item == value then
            return true
        end
    end
    return false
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

local function flag_bool(value)
    return value and "true" or "false"
end

local function d02(n)
    return T.format("02d", n)
end

-- posixpath.normpath of a relative path
local function normpath(path)
    local parts = {}
    for part in string.gmatch(path, "[^/]+") do
        if part == ".." then
            if #parts > 0 and parts[#parts] ~= ".." then
                parts[#parts] = nil
            else
                parts[#parts + 1] = part
            end
        elseif part ~= "." then
            parts[#parts + 1] = part
        end
    end
    if #parts == 0 then
        return "."
    end
    return table.concat(parts, "/")
end

-- f(...), or nil and the message of the ValueError (and, with `os_error`, OSError) it raised
local function attempt(os_error, f, ...)
    local ok, result = pcall(f, ...)
    if ok then
        return result
    end
    if type(result) == "table" and (result.type == "ValueError" or (os_error and result.type == "OSError")) then
        return nil, mdb.error_message(result)
    end
    error(result, 0)
end

-- ---- farfar2 -------------------------------------------------------------------------------------------

local farfar = { name = "farfar2" }
local TAG = "farfar2"

-- The text of a file setting: "" for an empty one; a named file is not read (MO-01: a generator
-- reads only its own inputs, through ctx.existing handles), as MDATK treats a file it cannot read.
local function setting_text(path)
    if path == "" then
        return ""
    end
    return nil
end

-- FarfarTool.model: the RNA model of the settings (nil when there is none) and its issues
local function farfar_model(s, ctx)
    if not s.make_inputs then
        local seq = setting_text(strip(s.fasta_file))
        local db = setting_text(strip(s.secstruct_file))
        if seq == nil or db == nil then
            return nil, {}
        end
        return (attempt(false, RNA.build_model, seq, db)), {}
    end
    local model, message = attempt(false, RNA.build_model, s.sequence, s.dotbracket)
    if model == nil then
        return nil, { mdb.issue("error", message, { "sequence", "dotbracket" }) }
    end
    return model, {}
end

-- the FASTA and secstruct files the runs read ("" for none)
local function farfar_inputs(s, ctx)
    if s.make_inputs then
        return ctx.name(TAG, "fasta"), ctx.name(TAG, "secstruct")
    end
    return strip(s.fasta_file), strip(s.secstruct_file)
end

-- the flags shared by all runs; `up` is the path from a run directory to the step directory
local function farfar_flags(s, ctx, up)
    local function rel(path)
        if path == "" or is_absolute(path) then
            return path
        end
        if up ~= "" then
            return normpath(up .. "/" .. path)
        end
        return path
    end

    local fasta, ss = farfar_inputs(s, ctx)
    local flags = {}
    if strip(s.database) ~= "" then
        flags[#flags + 1] = "-database " .. strip(s.database)
    end
    flags[#flags + 1] = "-fasta " .. rel(fasta)
    if ss ~= "" then
        flags[#flags + 1] = "-secstruct_file " .. rel(ss)
    end
    flags[#flags + 1] = "-nstruct " .. T.str(s.nstruct)
    flags[#flags + 1] = "-cycles " .. T.str(s.cycles)
    flags[#flags + 1] = "-minimize_rna " .. flag_bool(s.minimize_rna)
    if s.fixed_stems then
        flags[#flags + 1] = "-fixed_stems"
    end
    flags[#flags + 1] = "-rna:denovo:bps_moves " .. flag_bool(s.bps_moves)
    if s.heat then
        flags[#flags + 1] = "-heat"
    end
    if s.close_loops then
        flags[#flags + 1] = "-close_loops"
    end
    if s.fuzz_fragments ~= 0 then
        flags[#flags + 1] = "-fuzz_fragments " .. T.str(s.fuzz_fragments)
    end
    flags[#flags + 1] = "-autofilter " .. flag_bool(s.autofilter)
    flags[#flags + 1] = "-filter_lores_base_pairs " .. flag_bool(s.filter_lores_base_pairs)
    flags[#flags + 1] = "-filter_chain_closure " .. flag_bool(s.filter_chain_closure)
    if s.filter_chain_closure then
        flags[#flags + 1] = "-filter_chain_closure_halfway " .. flag_bool(s.filter_chain_closure_halfway)
        flags[#flags + 1] = "-filter_chain_closure_distance " .. T.fortran_float(s.filter_chain_closure_distance)
    end
    if s.coord_csts then
        flags[#flags + 1] = "-rna:denovo:minimize:minimizer_use_coordinate_constraints"
    end
    if s.dump then
        flags[#flags + 1] = "-rna:denovo:out:dump"
    end
    if ctx.has("structure") then
        flags[#flags + 1] = "-s " .. rel(ctx.inp("structure"))
        if s.input_res_mode == "stems" then
            local model = farfar_model(s, ctx)
            if model ~= nil then
                local residues = {}
                for _, pair in ipairs(model.pairs) do
                    residues[#residues + 1] = pair[1]
                    residues[#residues + 1] = pair[2]
                end
                flags[#flags + 1] = "-input_res " .. RNA.ranges(model, residues)
            end
        elseif strip(s.input_res) ~= "" then
            flags[#flags + 1] = "-input_res " .. strip(s.input_res)
        end
    end
    local weights = {}
    if ctx.has("map") then
        if s.cryoem_scatterers then
            flags[#flags + 1] = "-edensity:cryoem_scatterers"
        end
        flags[#flags + 1] = "-edensity:mapfile " .. rel(ctx.inp("map"))
        flags[#flags + 1] = "-edensity:mapreso " .. T.fortran_float(s.map_reso)
        if s.w_density ~= 0 then
            weights[#weights + 1] = "elec_dens_fast " .. T.fortran_float(s.w_density)
        end
    end
    if s.w_coordinate_constraint ~= 0 then
        weights[#weights + 1] = "coordinate_constraint " .. T.format("g", s.w_coordinate_constraint)
    end
    if s.w_linear_chainbreak ~= 0 then
        weights[#weights + 1] = "linear_chainbreak " .. T.fortran_float(s.w_linear_chainbreak)
    end
    if #weights > 0 then
        flags[#flags + 1] = "-set_weights " .. table.concat(weights, " ")
    end
    if s.constant_seed then
        flags[#flags + 1] = "-run:constant_seed"
    end
    return flags
end

local function generated_flags(s, ctx)
    local out = {}
    for _, flag in ipairs(farfar_flags(s, ctx, "")) do
        out[#out + 1] = T.split(flag)[1]
    end
    return out
end

function farfar.check(s, ctx)
    local out = {}
    local function add(level, message, keys)
        out[#out + 1] = mdb.issue(level, message, keys)
    end
    if s.make_inputs then
        local model, issues = farfar_model(s, ctx)
        append(out, issues)
        if model ~= nil then
            if #model.chains == 0 then
                add("error", "enter the RNA sequence", { "sequence" })
            end
            if model.dotbracket == "" and s.fixed_stems then
                add("warning", "-fixed_stems needs a secondary structure", { "dotbracket", "fixed_stems" })
            end
            local complementary = append(append({}, RNA.CANONICAL), RNA.WOBBLE)
            for _, pair in ipairs(model.pairs) do
                local i, j = pair[1], pair[2]
                local kind = RNA.pair_type(model, i, j)
                if not contains(complementary, kind) then
                    add("error", "residues " .. T.str(i) .. " and " .. T.str(j) .. " (" .. string.sub(kind, 1, 1) ..
                        "–" .. string.sub(kind, 2, 2) .. ") are paired in the dot-bracket but not complementary; " ..
                        "rna_denovo stops on this", { "dotbracket" })
                    break
                end
            end
            if #model.pairs == 0 and #model.chains > 0 and strip(s.dotbracket) ~= "" then
                add("info", "the dot-bracket contains no pairs", { "dotbracket" })
            end
        end
    elseif strip(s.fasta_file) == "" then
        add("error", "choose the FASTA file", { "fasta_file" })
    end
    if ctx.has("map") then
        if s.w_density <= 0 then
            add("warning", "a density map is connected but its score weight is 0", { "w_density" })
        end
    elseif s.w_density ~= 20.0 or s.map_reso ~= 4.3 then
        add("info", "density options are ignored without a map", { "map_reso" })
    end
    if ctx.has("structure") then
        if s.input_res_mode == "typed" and strip(s.input_res) == "" then
            add("error", "say which residues the fixed-helix PDB provides (-input_res) or choose 'All helix residues'",
                { "input_res" })
        end
    elseif strip(s.input_res) ~= "" or s.input_res_mode == "stems" then
        add("warning", "-input_res is set but no fixed-helix PDB (-s) is connected", { "input_res", "input_res_mode" })
    end
    if s.input_res_mode == "stems" then
        local model = farfar_model(s, ctx)
        if model == nil or #model.pairs == 0 then
            add("error", "'All helix residues' needs a secondary structure", { "input_res_mode" })
        end
    end
    if s.coord_csts and s.w_coordinate_constraint == 0 then
        add("warning", "minimiser coordinate constraints are on but their weight is 0", { "w_coordinate_constraint" })
    end
    if s.parallel > s.runs then
        add("info", "more parallel slots than runs", { "parallel" })
    end
    if s.autofilter and s.nstruct < 20 then
        add("info", "autofilter keeps few models when -nstruct is small", { "autofilter" })
    end
    if not s.minimize_rna then
        add("warning", "without -minimize_rna the models are low-resolution only", { "minimize_rna" })
    end
    for _, flag in ipairs(T.extra_flags(s.extra)) do
        local name = T.split(flag)[1]
        if contains(generated_flags(s, ctx), name) then
            add("warning", "extra flag " .. name .. " repeats a generated flag", { "extra" })
        end
    end
    return out
end

function farfar.output_values(s, ctx)
    local fasta, ss = farfar_inputs(s, ctx)
    local model = farfar_model(s, ctx)
    local function data()
        if model == nil then
            return mdb.dict()
        end
        return mdb.dict { { "rna_model", model } }
    end
    local silent = {}
    for k = 1, s.runs do
        silent[#silent + 1] = ctx.own(TAG .. "-r" .. d02(k), "out")
    end
    local out = { silent = mdb.port(silent, "silent", data()) }
    if fasta ~= "" then
        out.fasta = mdb.port({ s.make_inputs and ctx.from_own(fasta) or fasta }, "fasta", data())
    end
    if ss ~= "" then
        out.secstruct = mdb.port({ s.make_inputs and ctx.from_own(ss) or ss }, "secstruct", data())
    end
    return out
end

-- FarfarTool.output_ports (MDATK declares them by a method, so core's schema has none)
local FARFAR_OUTPUTS = {
    { name = "silent", label = "Silent files", kinds = { "silent" }, multiple = true },
    { name = "fasta", label = "FASTA", kinds = { "fasta" } },
    { name = "secstruct", label = "Secondary structure", kinds = { "secstruct" } },
}

function farfar.output_ports(s)
    return FARFAR_OUTPUTS
end

function farfar.resources(s)
    return { "rosetta", "farfar2" }
end

function farfar.describe(s)
    local model = farfar_model(s, nil)
    local size = ""
    if model ~= nil and #model.chains > 0 then
        size = T.str(RNA.length(model)) .. " nt, "
    end
    return size .. T.str(s.runs) .. " runs × " .. T.str(s.nstruct) .. " models"
end

function farfar.generate(s, ctx)
    local files = {}
    local model = farfar_model(s, ctx)
    local fasta_name = strip(s.fasta_name ~= "" and s.fasta_name or ctx.project)
    if s.make_inputs and model ~= nil then
        files[#files + 1] = mdb.file(ctx.name(TAG, "fasta"), RNA.fasta_text(model, fasta_name), "input",
            "Rosetta FASTA (one entry per chain)")
        if model.dotbracket ~= "" then
            files[#files + 1] = mdb.file(ctx.name(TAG, "secstruct"), RNA.secstruct_text(model), "input",
                "secondary structure (line 1 is read)")
        end
    end
    local flags_name = ctx.name(TAG, "flags")
    local flag_lines = {
        "# rna_denovo flags written by MDBridge " .. mdb.version .. " for project " .. ctx.project .. ", step " ..
            d02(ctx.step),
        "# paths are relative to the run directories (runs/rNN)",
    }
    append(flag_lines, farfar_flags(s, ctx, UP))
    append(flag_lines, T.extra_flags(s.extra))
    files[#files + 1] = mdb.file(flags_name, table.concat(flag_lines, "\n") .. "\n", "input", "rna_denovo flags")

    local script = ctx.name(TAG, "sh")
    local silent = replace(ctx.name(TAG .. "-rRUNNUM", "out"), "RUNNUM", "${N}")
    local log = replace(ctx.name(TAG .. "-rRUNNUM", "log"), "RUNNUM", "${N}")
    local nice = s.nice and "nice " or ""
    local seed = s.constant_seed and (" -run:jran $((" .. T.str(s.seed_base) .. " + I))") or ""
    local runs = T.str(s.runs)
    local sh = T.script_header("Rosetta FARFAR2: " .. runs .. " rna_denovo runs, " .. T.str(s.parallel) .. " at a time",
        ctx, s, script, { "Each run works in runs/rNN and writes ../../" .. replace(silent, "${N}", "NN") .. "." })
    sh = without(sh, "set -eo pipefail") -- a failed run must not stop the others
    append(sh, {
        "FLAGS=" .. flags_name,
        "",
        "run_one() {",
        "  I=$1",
        '  N=$(printf "%02d" "$I")',
        '  mkdir -p "' .. RUN_DIR .. '/r$N" && cd "' .. RUN_DIR .. '/r$N" || return 1',
        "  " .. nice .. strip(s.exe) .. " @" .. UP .. "/$FLAGS -out:file:silent " .. UP .. "/" .. silent .. seed .. " \\",
        -- WG-07: a failed run is counted in $FAILED
        "    > " .. UP .. "/" .. log .. ' 2>&1 || { echo "run $N failed - see ' .. log .. '" >&2; : > "$FAILED/$N"; ' ..
            "return 1; }",
        "}",
        "export -f run_one",
        "FAILED=$(mktemp -d)",
        "export FLAGS FAILED",
        "",
        "# a failed run does not stop the others and leaves fewer models; the step fails when every run failed",
        "seq 1 " .. runs .. " | xargs -P " .. T.str(s.parallel) .. " -I{} bash -c 'run_one {}' || true",
        'NFAILED=$(ls "$FAILED" | wc -l); rm -rf "$FAILED"',
        'if [ "$NFAILED" -ge ' .. runs .. ' ]; then echo "ERROR: every rna_denovo run failed (see above)" >&2; exit 1; fi',
        'if [ "$NFAILED" -gt 0 ]; then echo "WARNING: $NFAILED of ' .. runs ..
            ' rna_denovo runs failed (see above): their models are missing" >&2; fi',
        "",
        'echo "Silent files: ' .. replace(ctx.name(TAG .. "-rRUNNUM", "out"), "RUNNUM", "*") .. '"',
        "",
    })
    files[#files + 1] = mdb.file(script, table.concat(sh, "\n"), "run", "runs rna_denovo")
    return files
end

-- ---- farfar2-models ----------------------------------------------------------------------------------

local models = { name = "farfar2-models" }
local MODELS_TAG = "farfar2-models"

local RANK_AWK = [[awk -v f="$1" '$1=="SCORE:" { if ($0 ~ /description/) { s=2; d=NF; for (i=2; i<=NF; i++) { if ($i=="score") s=i; if ($i=="description") d=i }; next } print $s, $d, f }' "$1"]]

function models.resources(s)
    local out = { "rosetta", "farfar2" }
    if s.dssr then
        out[#out + 1] = "dssr"
    end
    return out
end

function models.describe(s)
    local head = s.cluster and ("rna_cluster " .. T.format("g", s.radius) .. " Å, ") or "by score, "
    return head .. "top " .. T.str(s.n_models)
end

function models.output_values(s, ctx)
    local paths = {}
    for k = 1, s.n_models do
        paths[#paths + 1] = ctx.own("model-" .. d02(k), "pdb")
    end
    return {
        best = mdb.port({ paths[1] }, "pdb", mdb.dict(ctx.data("silent"))),
        models = mdb.port(paths, "pdb", mdb.dict(ctx.data("silent"))),
    }
end

function models.check(s, ctx)
    local out = {}
    local n_files = #ctx.inps("silent")
    if s.cluster and s.n_models > s.max_clusters then
        out[#out + 1] = mdb.issue("warning", "more models requested than clusters written", { "n_models" })
    end
    if not s.cluster and n_files > 1 then
        out[#out + 1] = mdb.issue("info", "models of " .. T.str(n_files) .. " runs are ranked together by total score",
            { "cluster" })
    end
    if s.dssr then
        out[#out + 1] = mdb.issue("info", "x3dna-dssr needs its own (free academic) licence and binary", { "dssr" })
    end
    return out
end

function models.generate(s, ctx)
    local n = ctx.name
    local script = n(MODELS_TAG, "sh")
    local silents = {}
    for _, path in ipairs(ctx.inps("silent")) do
        silents[#silents + 1] = T.shell_quote(path) -- WG-01
    end
    local all = table.concat(silents, " ")
    local db = strip(s.database) ~= "" and (" -database " .. strip(s.database)) or ""
    local sh = T.script_header("FARFAR2 models: cluster, extract, annotate", ctx, s, script)
    append(sh, { "# rank_models FILE: prints 'score tag file' for every model in a silent file",
        "rank_models() {", "  " .. RANK_AWK, "}", "" })
    local ranking = n("ranking", "txt")
    if s.cluster then
        local clustered = n("cluster", "out")
        local flags = { "-cluster:radius " .. T.fortran_float(s.radius), "-nstruct " .. T.str(s.max_clusters) }
        if s.score_diff_cut ~= mdb.null then
            flags[#flags + 1] = "-cluster:score_diff_cut " .. T.format("g", s.score_diff_cut)
        end
        append(flags, T.extra_flags(s.cluster_extra))
        append(sh, {
            "# Cluster all models (best cluster first)",
            "rm -f " .. clustered,
            strip(s.cluster_exe) .. db .. " -in:file:silent " .. all .. " -out:file:silent " .. clustered .. " " ..
                table.concat(flags, " ") .. " > " .. n("cluster", "log") .. " 2>&1",
            T.require_file(clustered, "rna_cluster"),
            "rank_models " .. clustered .. " > " .. ranking,
            "",
        })
    else
        append(sh, {
            "# Rank every model of every run by total score",
            "for f in " .. all .. '; do rank_models "$f"; done | sort -g -k1,1 > ' .. ranking,
            "",
        })
    end
    local model = replace(n("model-MODELNUM", "pdb"), "MODELNUM", "${N}")
    local every = replace(n("model-MODELNUM", "pdb"), "MODELNUM", "[0-9]*") -- WG-09, WG-19
    local n_models = T.str(s.n_models)
    append(sh, {
        "# Extract the best " .. n_models .. " models as numbered PDB files (those of an earlier run go first)",
        "rm -f " .. n("models", "txt") .. " " .. every,
        "K=0",
        "while read -r SCORE TAG FILE; do",
        "  K=$((K + 1))",
        "  [ $K -gt " .. n_models .. " ] && break",
        '  N=$(printf "%02d" "$K")',
        '  rm -f "$TAG.pdb"',
        "  " .. strip(s.extract_exe) .. db .. ' -in:file:silent "$FILE" -in:file:tags "$TAG" > /dev/null || true',
        '  if [ -s "$TAG.pdb" ]; then mv "$TAG.pdb" "' .. model .. '"; echo "$N $SCORE $TAG $FILE" >> ' ..
            n("models", "txt") .. '; else echo "could not extract $TAG from $FILE" >&2; fi',
        "done < " .. ranking,
        "",
    })
    if s.dssr then
        local exe = strip(s.dssr_exe)
        if exe == "" then
            exe = "x3dna-dssr"
        end
        local annotate = "  " .. exe .. ' -i="$f" -o="${f%.pdb}.dssr"'
        if s.dssr_json then
            annotate = annotate .. "\n  " .. exe .. ' -i="$f" --json -o="${f%.pdb}.json"'
        end
        append(sh, {
            "# Annotate every model with DSSR",
            "for f in " .. every .. "; do",
            '  [ -e "$f" ] || continue',
            annotate,
            "done",
            exe .. " --cleanup > /dev/null 2>&1 || true",
            "",
        })
    end
    append(sh, {
        T.require_file(n("model-01", "pdb"), "the extraction"),
        'echo "Best model: ' .. n("model-01", "pdb") .. " (ranking in " .. n("models", "txt") .. ')"',
        "",
    })
    return { mdb.file(script, table.concat(sh, "\n"), "run", "clusters and extracts the models") }
end

return { api = 1, version = "1.0", steps = { farfar, models } }
