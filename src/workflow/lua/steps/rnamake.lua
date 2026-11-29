-- RNAMake design: motif / helix paths between two base pairs of a scaffold, sequence optimisation and
-- optional thermal-fluctuation scoring, with design_rna_scaffold (current RNAMake, --options) or the
-- legacy design_rna (-options). MDATK v0.0.4.1's mdatk/workflows/rnamake.py (MDATK's own code,
-- ported to the Lua API of docs/specs/m7-plan.md 4.4); the schema is core's (owner decision D2).
--
-- MDBridge's differences (docs/DIFFERENCES.md; the MDATK version whose design they follow):
--   WG-01 (0.1.0) the scaffold PDB is written through shell_quote (a hand-picked path with spaces)
--   WG-09 (0.1.0) the script removes the design PDBs of an earlier run first
--   MO-02 a base pair is read with ASCII digits only (MDATK's \d also took other Unicode digits,
--         which RNAMake does not read)

local T = mdb.text
local strip = T.strip

local TAG = "rnamake"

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

-- BP_RE: <chain><residue>-<chain><residue>, e.g. A222-A251 (chain: a letter or digit; the residue
-- number may be negative and carry an insertion code)
local function is_base_pair(text)
    return string.find(text, "^%w%-?%d+%a?%-%w%-?%d+%a?$") ~= nil
end

local step = { name = "rnamake" }

function step.resources(s)
    return { "rnamake" }
end

function step.describe(s)
    local start = s.start_bp ~= "" and s.start_bp or "?"
    local finish = s.end_bp ~= "" and s.end_bp or "?"
    return s.app .. ": " .. start .. " → " .. finish .. ", " .. T.str(s.designs) .. " designs"
end

function step.output_values(s, ctx)
    if not s.dump_pdbs then
        return mdb.dict()
    end
    local designs = {}
    for k = 1, s.designs do
        designs[#designs + 1] = ctx.own("design-" .. T.format("02d", k), "pdb")
    end
    return { designs = mdb.port(designs, "pdb"), best = mdb.port({ designs[1] }, "pdb") }
end

local OUTPUTS = {
    { name = "designs", label = "Design models (PDB)", kinds = { "pdb" }, multiple = true },
    { name = "best", label = "First design (PDB)", kinds = { "pdb" } },
}

function step.output_ports(s)
    if s.dump_pdbs then
        return OUTPUTS
    end
    return {}
end

function step.check(s, ctx)
    local out = {}
    local function add(level, message, keys)
        out[#out + 1] = mdb.issue(level, message, keys)
    end
    for _, key in ipairs({ "start_bp", "end_bp" }) do
        local bp = strip(s[key])
        if bp == "" then
            add("error", "give the " .. replace(key, "_", " ") .. " (e.g. A222-A251)", { key })
        elseif not is_base_pair(bp) then
            add("error", T.repr(bp) .. " is not a base pair like A222-A251", { key })
        end
    end
    if strip(s.start_bp) ~= "" and strip(s.start_bp) == strip(s.end_bp) then
        add("error", "start and end base pairs are the same", { "start_bp", "end_bp" })
    end
    if s.app == "design_rna" then
        local changed = {}
        for _, key in ipairs({ "extra_pdbs", "motif_path" }) do
            if strip(s[key]) ~= "" then
                changed[#changed + 1] = key
            end
        end
        for _, key in ipairs({ "thermo_fluc", "no_bp_checks", "dump_scaffold" }) do
            if s[key] then
                changed[#changed + 1] = key
            end
        end
        if s.search_type == "exhaustive" then
            changed[#changed + 1] = "search_type"
        end
        if #changed > 0 then
            add("warning", "design_rna (legacy) ignores: " .. table.concat(changed, ", "), changed)
        end
    end
    if s.min_helix > s.max_helix then
        add("error", "minimum helix length exceeds the maximum", { "min_helix", "max_helix" })
    end
    if s.search_type == "exhaustive" and s.search_max_size > 100000 then
        add("warning", "an exhaustive search with a large maximum size can run for a very long time",
            { "search_max_size" })
    end
    if not s.dump_pdbs then
        add("info", "without design PDBs only the score / out files are written; later steps cannot use the designs",
            { "dump_pdbs" })
    end
    if strip(s.rnamake_dir) == "" then
        add("error", "RNAMake needs the RNAMAKE directory", { "rnamake_dir" })
    end
    return out
end

local function command(s, ctx)
    local new = s.app == "design_rna_scaffold"
    local d = new and "--" or "-"
    local exe = strip(s.exe)
    if exe == "" then
        exe = s.app
    end
    local args = { exe, d .. "pdb " .. T.shell_quote(ctx.inp("structure")), -- WG-01
        d .. "start_bp " .. strip(s.start_bp), d .. "end_bp " .. strip(s.end_bp), d .. "designs " .. T.str(s.designs),
        d .. "out_file " .. ctx.name("design", "out"), d .. "score_file " .. ctx.name("design", "scores") }
    local function add(arg)
        args[#args + 1] = arg
    end
    if new then
        if s.search_type ~= "path_finding" then
            add("--search_type " .. s.search_type)
        end
        add("--search_cutoff " .. T.fortran_float(s.search_cutoff))
        add("--search_max_size " .. T.str(s.search_max_size))
        add("--search_max_motifs " .. T.str(s.search_max_motifs))
        if strip(s.motif_path) ~= "" then
            add("--motif_path " .. strip(s.motif_path))
        end
        add("--min_helix_length " .. T.str(s.min_helix) .. " --max_helix_length " .. T.str(s.max_helix))
        if strip(s.extra_pdbs) ~= "" then
            add("--extra_pdbs " .. strip(s.extra_pdbs))
        end
        if s.no_sterics then
            add("--no_sterics")
        end
        if s.no_bp_checks then
            add("--no_basepair_checks")
        end
        if s.skip_seq_opt then
            add("--skip_sequence_optimization")
        else
            add("--sequences_per_design " .. T.str(s.seqs_per_design))
            add("--seq_opt_steps " .. T.str(s.seq_opt_steps) .. " --seq_opt_cutoff " .. T.fortran_float(s.seq_opt_cutoff))
        end
        if s.thermo_fluc then
            add("--thermo_fluc --thermo_fluc_steps " .. T.str(s.thermo_fluc_steps))
        end
        if s.dump_pdbs then
            add("--dump_pdbs")
        end
        if s.dump_scaffold then
            add("--dump_scaffold_pdbs")
        end
    else
        if s.search_type == "mc" then
            add("-mc")
        end
        add("-search.max_size " .. T.str(s.search_max_size))
        if s.no_sterics then
            add("-no_sterics")
        end
        if s.skip_seq_opt then
            add("-only_ideal")
        else
            add("-seqs_per_design " .. T.str(s.seqs_per_design))
        end
        if s.dump_pdbs then
            add("-pdbs")
        end
    end
    return append(args, T.extra_flags(s.extra))
end

function step.generate(s, ctx)
    local n = ctx.name
    local script = n(TAG, "sh")
    local sh = T.script_header("RNAMake " .. s.app, ctx, s, script)
    local rdir = strip(s.rnamake_dir)
    if rdir == "$RNAMAKE" then
        sh[#sh + 1] = 'export RNAMAKE="${RNAMAKE:?set RNAMAKE to the RNAMake directory}"'
    else
        sh[#sh + 1] = 'export RNAMAKE="' .. rdir .. '"'
    end
    if s.dump_pdbs then -- WG-09
        append(sh, { "", "# The design PDBs of an earlier run go first",
            "rm -f design.*.pdb " .. replace(n("design-MODELNUM", "pdb"), "MODELNUM", "[0-9]*") })
    end
    append(sh, { "", "# Build motif paths between the base pairs, optimise sequences, score designs",
        table.concat(command(s, ctx), " \\\n  ") .. " > " .. n("design", "log") .. " 2>&1",
        T.require_file(n("design", "scores"), s.app), "" })
    if s.dump_pdbs then
        local model = replace(n("design-MODELNUM", "pdb"), "MODELNUM", "${N}")
        append(sh, { "# Number the design PDBs (RNAMake writes design.0.pdb, design.1.pdb ...)",
            "for f in design.*.pdb; do",
            '  [ -e "$f" ] || continue',
            "  K=${f#design.}; K=${K%.pdb}",
            '  N=$(printf "%02d" $((K + 1)))',
            '  mv "$f" "' .. model .. '"',
            "done", "" })
    end
    return { mdb.file(script, table.concat(sh, "\n"), "run", "runs RNAMake") }
end

return { api = 1, version = "1.0", steps = { step } }
