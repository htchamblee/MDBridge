-- The real-space refinement steps (MDATK v0.0.4.1 mdatk/workflows/refine.py, MDATK's own code,
-- ported):
--
-- * phenix-rsr writes a shell script running phenix.real_space_refine (Phenix 1.21 / 2.x) on a
--   model and a cryo-EM map, and on request a parameter (.eff) file with explicit base-pair
--   restraints from a dot-bracket (secstruct.lua) or from the REMARK 950 annotation of the model
--   (`mdbridge pdb annotate`). The refined model is found by globbing Phenix's output names and
--   copied to the step's own file.
-- * coot-rsr writes one Python script that runs in Coot 0.9 and Coot 1.x without graphics: every
--   Coot function is looked up through a small shim, and each chain is refined in overlapping
--   windows of residues.
--
-- L-RNA models need restraint dictionaries for the 5'/3' variants 0A5/0A3 ... (restraint-dicts,
-- dicts.lua); the checks name missing codes and residue names the programs will not recognise.
-- Messages that name a command name MDBridge's (RF-02, milestone 6 D13).

local text = mdb.text
local chem = mdb.chem

-- the secondary-structure rules shared with amber-restraints and simrna (W2-A's module)
local secstruct = mdb.require("secstruct")

-- ---- version-dependent details ------------------------------------------------------------------

-- PHENIX_VERSIONS: no difference between 1.21 and 2.x is known; the parameter paths are shared
local PHENIX = {
  program = "phenix.real_space_refine",
  env_script = "phenix_env.sh",
  ss_scopes = { "pdb_interpretation", "secondary_structure" },
  ss_scope = "pdb_interpretation.secondary_structure",
  cif_as_pdb = "phenix.cif_as_pdb",
}
local PHENIX_LABELS = { ["1.21"] = "Phenix 1.21", ["2.x"] = "Phenix 2.x" }

-- RUN_STRATEGIES: (option key, PHIL value)
local RUN_STRATEGIES = {
  { "run_minimization_global", "minimization_global" },
  { "run_rigid_body", "rigid_body" },
  { "run_local_grid_search", "local_grid_search" },
  { "run_morphing", "morphing" },
  { "run_simulated_annealing", "simulated_annealing" },
  { "run_adp", "adp" },
}
-- Saenger classes of the base pairs written as explicit restraints
local SAENGER = { GC = 19, CG = 19, AU = 20, UA = 20, GU = 28, UG = 28 }

local COOT_VERSIONS = {
  ["0.9"] = { label = "Coot 0.9", flags = " --no-graphics --no-guano --script " },
  ["1.x"] = { label = "Coot 1.x", flags = " --no-graphics --script " },
}
-- COOT_API: role -> names tried in order, required
local COOT_API = {
  { "read_pdb", { "read_pdb" }, true },
  { "read_map", { "handle_read_ccp4_map" }, true },
  { "set_refinement_map", { "set_imol_refinement_map" }, true },
  { "read_dictionary", { "read_cif_dictionary" }, true },
  { "immediate_replacement", { "set_refinement_immediate_replacement" }, true },
  { "refine_zone", { "refine_zone" }, true },
  { "accept", { "accept_regularizement", "accept_moving_atoms" }, true },
  { "write_pdb", { "write_pdb_file" }, true },
  { "set_weight", { "set_matrix" }, false },
  { "auto_weight", { "auto_weight_for_refinement" }, false },
  { "torsions", { "set_refine_with_torsion_restraints" }, false },
  { "exit", { "coot_real_exit" }, false },
}

-- Nucleotide names Phenix and Coot know from the Chemical Component Dictionary
local CCD_NUCLEOTIDES = {}
for _, n in ipairs({ "A", "C", "G", "U", "I", "N", "DA", "DC", "DG", "DT", "DI", "DN" }) do
  CCD_NUCLEOTIDES[n] = true
end
local L_PARENTS = { ["0A"] = true, ["0C"] = true, ["0G"] = true, ["0U"] = true }
-- RF-05 (MDATK 0.1.2): the CCD's 2'-deoxy-L-ribonucleotides, which MDBridge reads (NA-01); L-DNA has no
-- 5'/3' variants there
local L_DNA_PARENTS = { ["0DA"] = true, ["0DC"] = true, ["0DG"] = true, ["0DT"] = true }
local L_VARIANTS = {}
for _, p in ipairs({ "0A", "0C", "0G", "0U" }) do
  L_VARIANTS[p .. "5"] = true
  L_VARIANTS[p .. "3"] = true
end

-- RF-02 (milestone 6 D13): the command that fixes the residue names is MDBridge's
local CLEAN_HINT = "'mdbridge pdb clean --scheme ccd'"
-- RF-05 (MDATK 0.1.2's DNA_FIX): 'pdb clean' renames RNA only
local DNA_FIX = "rename them to the CCD components DA, DC, DG, DT (L-DNA: 0DA, 0DC, 0DG, 0DT; no 5'/3' variants) " ..
  "first: 'mdbridge pdb clean' renames RNA only"

-- ---- small helpers ------------------------------------------------------------------------------

local function join(list, sep)
  return table.concat(list, sep)
end

local function basename(path)
  return (string.match(path, "([^/]*)$"))
end

local function ends_with(s, suffix)
  return #s >= #suffix and string.sub(s, -#suffix) == suffix
end

local function is_cif(path)
  local lower = text.lower(path)
  return ends_with(lower, ".cif") or ends_with(lower, ".mmcif")
end

local function sorted_keys(set)
  local out = {}
  for k in mdb.sorted_pairs(set) do
    out[#out + 1] = k
  end
  return out
end

-- os.path.isabs as the plan writes paths (WP-03): '/...', and on Windows 'D:/...' (MO-04; MDATK: '/' only)
local function is_abs(path)
  return string.sub(path, 1, 1) == "/" or string.find(path, "^%a:[/\\]") ~= nil
end

-- _listing: the first `limit` items and "and N more"
local function listing(items, limit)
  limit = limit or 8
  local shown = {}
  for k = 1, math.min(limit, #items) do
    shown[#shown + 1] = items[k]
  end
  local out = join(shown, ", ")
  if #items > limit then
    out = out .. " and " .. text.str(#items - limit) .. " more"
  end
  return out
end

local function guarded(ids)  -- resources that the citation table lists
  local out = {}
  for _, id in ipairs(ids) do
    if mdb.citations.has(id) then
      out[#out + 1] = id
    end
  end
  return out
end

-- Python's str.isspace for one character (a cache of mdb.text.strip's answer)
local space_cache = {}
local function is_space(ch)
  local known = space_cache[ch]
  if known == nil then
    known = text.strip(ch) == ""
    space_cache[ch] = known
  end
  return known
end

-- the characters (code points as strings) of a UTF-8 text
local function chars(s)
  local out = {}
  for ch in string.gmatch(s, utf8.charpattern) do
    out[#out + 1] = ch
  end
  return out
end

-- ---- the model: residue names, chirality, annotation --------------------------------------------

-- model_report: what the checks need to know about a model PDB file
local function model_report(handle)
  local report = {
    l_parents = {}, l_variants = {}, foreign = {}, foreign_order = {}, l_with_d_names = {},
    foreign_dna = {}, foreign_dna_order = {}, l_dna_with_d_names = {},
    phosphate5 = {}, nucleotides = {}, pairs = {}, stacks = {}, annotated = false, problem = "",
  }
  local ok, model = pcall(chem.read_model, handle, { assign = true })
  if not ok then
    report.problem = "could not read " .. basename(handle.path) .. ": " .. mdb.error_message(model)
    return report
  end
  for _, line in ipairs(model.header) do
    if string.sub(line, 1, 10) == "REMARK 950" then
      report.annotated = true
    end
  end
  local annotation = chem.read_annotation(model.header)
  report.pairs, report.stacks = annotation.pairs, annotation.stacks
  local parents, variants = {}, {}
  for _, res in ipairs(model.residues) do
    local nt = res.nucleotide
    if nt ~= mdb.null then
      local name = string.upper(text.strip(res.name))
      report.nucleotides[#report.nucleotides + 1] = { res.chain, res.number, text.strip(res.icode), nt.base }
      if L_PARENTS[name] or L_DNA_PARENTS[name] then
        parents[name] = true
      elseif L_VARIANTS[name] then
        variants[name] = true
        if string.sub(name, -1) == "5" then
          for _, atom in ipairs(res.atoms) do
            if atom == "P" or atom == "OP1" or atom == "OP2" or atom == "OP3" then
              report.phosphate5[#report.phosphate5 + 1] = res.label
              break
            end
          end
        end
      elseif not CCD_NUCLEOTIDES[name] then
        local counts, order = report.foreign, report.foreign_order
        if nt.sugar == "dna" then  -- RF-05
          counts, order = report.foreign_dna, report.foreign_dna_order
        end
        if counts[name] == nil then
          counts[name] = 0
          order[#order + 1] = name
        end
        counts[name] = counts[name] + 1
      end
      -- an L sugar under a D name (e.g. cpptraj output)
      if nt.chirality == "D" and res.chirality == "L" then
        local list = nt.sugar == "dna" and report.l_dna_with_d_names or report.l_with_d_names
        list[#list + 1] = res.label
      end
    end
  end
  report.l_parents = sorted_keys(parents)
  report.l_variants = sorted_keys(variants)
  return report
end

-- re.findall(r"^<tag>\s+(\S+)", text, re.M) (and r"^data_comp_(\S+)" with gap = false)
local function tagged_words(content, tag, gap)
  local out = {}
  local start = 1
  while true do
    local at = string.find(content, tag, start, true)
    if at == nil then
      break
    end
    start = at + 1
    if at == 1 or string.sub(content, at - 1, at - 1) == "\n" then
      -- (the next 1000 bytes: a code is a short word, and the dictionaries hold few such lines)
      local rest = string.sub(content, at + #tag, at + #tag + 999)
      local stripped = text.lstrip(rest)
      local spaced = #stripped < #rest
      if stripped ~= "" and spaced == gap then
        out[#out + 1] = text.split(stripped)[1]
      end
    end
  end
  return out
end

-- dictionary_codes: the residue codes the connected / chosen dictionaries cover, and whether that is
-- complete (false when a dictionary does not exist yet and its producer did not say what it writes)
local function dictionary_codes(ctx)
  local value = ctx.value("dictionaries")
  local codes = {}
  if value == nil or #value.paths == 0 then
    return codes, true
  end
  local listed = value.data.codes
  if listed ~= nil and listed ~= mdb.null and #listed > 0 then
    for _, c in ipairs(listed) do
      codes[string.upper(text.str(c))] = true
    end
    return codes, true
  end
  local complete = true
  for k in ipairs(value.paths) do
    local handle = ctx.existing("dictionaries", k)
    local ok, content = false, nil
    if handle ~= nil then
      ok, content = pcall(mdb.read_text, handle)
    end
    if not ok then
      complete = false
    else
      for _, m in ipairs(tagged_words(content, "data_comp_", false)) do
        if text.lower(m) ~= "list" then
          codes[string.upper(m)] = true
        end
      end
      for _, m in ipairs(tagged_words(content, "_chem_comp.id", true)) do
        codes[(string.gsub(string.upper(m), "^['\"]*(.-)['\"]*$", "%1"))] = true
      end
    end
  end
  return codes, complete
end

-- model_issues: the checks both refinement steps share (files, residue names, dictionaries)
local function model_issues(s, ctx, program)
  local out = {}
  local function add(level, message, keys)
    out[#out + 1] = mdb.issue(level, message, keys)
  end
  for _, pw in ipairs({ { "model", "model" }, { "map", "map" } }) do
    local port, what = pw[1], pw[2]
    local value = ctx.value(port)
    -- hand-picked files are checked by the planner; files of an 'Existing file' step are absolute
    if value ~= nil and #value.paths > 0 and value.source ~= "" and is_abs(value.paths[1])
        and ctx.existing(port) == nil then
      add("warning", what .. " file not found (yet): " .. value.paths[1], { "input:" .. port })
    end
  end
  if not ctx.has("model") then
    return out
  end
  local dict_codes, complete = dictionary_codes(ctx)
  local have_dicts = ctx.has("dictionaries")
  local handle = ctx.existing("model")
  if handle == nil then
    if not have_dicts and ctx.data("model").chirality == "L" then
      add("warning", "the model is L-RNA: " .. program .. " needs restraint dictionaries for its 5'/3' variants " ..
        "(0A5/0A3 ...) - connect a 'restraint-dicts' step", { "input:dictionaries" })
    elseif ctx.value("model").source ~= "" then
      add("info", "residue names are checked once the model exists", { "input:model" })
    end
    return out
  end
  if is_cif(handle.path) then
    add("info", "mmCIF model: residue names are not checked", { "input:model" })
    return out
  end
  local report = model_report(handle)
  if report.problem ~= "" then
    add("warning", report.problem, { "input:model" })
    return out
  end
  local fix = "convert with " .. CLEAN_HINT .. " first"
  -- "NAME xCOUNT" by count, most first; equal counts in the order of the file (a stable sort)
  local function counted(counts, names_in_order)
    local order = {}
    for k, name in ipairs(names_in_order) do
      order[k] = { name, k }
    end
    table.sort(order, function(a, b)
      local ca, cb = counts[a[1]], counts[b[1]]
      if ca ~= cb then
        return ca > cb
      end
      return a[2] < b[2]
    end)
    local names = {}
    for _, item in ipairs(order) do
      names[#names + 1] = item[1] .. " x" .. text.str(counts[item[1]])
    end
    return names
  end
  if #report.foreign_order > 0 then
    add("warning", program .. " does not recognise the residue names " ..
      listing(counted(report.foreign, report.foreign_order)) .. " (Amber-style names); " .. fix, { "input:model" })
  end
  if #report.foreign_dna_order > 0 then
    add("warning", program .. " does not recognise the DNA residue names " ..
      listing(counted(report.foreign_dna, report.foreign_dna_order)) .. " (Amber-style names); " .. DNA_FIX,
      { "input:model" })
  end
  if #report.l_with_d_names > 0 then
    add("warning", text.str(#report.l_with_d_names) .. " residues have L sugars but D names (e.g. cpptraj output) " ..
      "and would be restrained as D: " .. listing(report.l_with_d_names, 4) .. "; " .. fix, { "input:model" })
  end
  if #report.l_dna_with_d_names > 0 then
    add("warning", text.str(#report.l_dna_with_d_names) .. " DNA residues have L sugars but D names and would be " ..
      "restrained as D-DNA: " .. listing(report.l_dna_with_d_names, 4) .. "; " .. DNA_FIX, { "input:model" })
  end
  if #report.phosphate5 > 0 then
    add("warning", "5'-terminal residues named as 5'-OH variants carry a phosphate: " .. listing(report.phosphate5, 4) ..
      "; the 0A5 ... dictionaries have no P/OP1/OP2/OP3 - rename them to the CCD components (0A ...) with " ..
      "'mdbridge pdb clean --scheme ccd'", { "input:model" })
  end
  if #report.l_variants > 0 then
    if not have_dicts then
      add("warning", "the model contains " .. join(report.l_variants, ", ") .. ", which the Chemical Component " ..
        "Dictionary does not define (it knows 0A/0C/0G/0U): connect a 'restraint-dicts' step with their " ..
        "dictionaries", { "input:dictionaries" })
    elseif complete then
      local missing = {}
      for _, c in ipairs(report.l_variants) do
        if not dict_codes[c] then
          missing[#missing + 1] = c
        end
      end
      if #missing > 0 then
        add("warning", "no restraint dictionary for " .. join(missing, ", ") .. " among the connected dictionaries",
          { "input:dictionaries" })
      end
    end
  end
  if #report.l_parents > 0 and not have_dicts then
    add("info", join(report.l_parents, ", ") .. " are Chemical Component Dictionary entries; " .. program ..
      " reads them from its monomer library (connect dictionaries if yours lacks them)", { "input:dictionaries" })
  end
  return out
end

local function resolution_issues(value)
  if value == mdb.null or value == nil then
    return { mdb.issue("error", "give the resolution of the map (Å)", { "resolution" }) }
  end
  if not (value >= 1.0 and value <= 20.0) then
    return { mdb.issue("warning", "a resolution of " .. text.format("g", value) ..
      " Å is outside the usual 1-20 Å of cryo-EM maps", { "resolution" }) }
  end
  return {}
end

-- ---- Phenix: explicit base pairs (.eff) ------------------------------------------------------------

-- a residue {chain, resseq, icode} as a PHIL selection
local function phil_selection(res)
  local chain = res[1]
  if chain == "" then
    chain = " "
  end
  return "chain '" .. chain .. "' and resid " .. text.str(res[2]) .. res[3]
end

local function eff_text(bps, stacks, version, source)
  local lines = { "# Base-pair restraints for " .. PHENIX.program .. " (" .. PHENIX_LABELS[version] ..
    ") - written by " .. mdb.program .. " " .. mdb.version, "# Source: " .. source }
  for k, name in ipairs(PHENIX.ss_scopes) do
    lines[#lines + 1] = string.rep("  ", k - 1) .. name .. " {"
  end
  local ind = string.rep("  ", #PHENIX.ss_scopes)
  lines[#lines + 1] = ind .. "enabled = True"
  lines[#lines + 1] = ind .. "nucleic_acid {"
  for _, p in ipairs(bps) do
    lines[#lines + 1] = ind .. "  base_pair {"
    lines[#lines + 1] = ind .. "    base1 = \"" .. phil_selection(p[1]) .. "\""
    lines[#lines + 1] = ind .. "    base2 = \"" .. phil_selection(p[2]) .. "\""
    lines[#lines + 1] = ind .. "    saenger_class = " .. text.str(p[3])
    lines[#lines + 1] = ind .. "  }"
  end
  for _, p in ipairs(stacks) do
    lines[#lines + 1] = ind .. "  stacking_pair {"
    lines[#lines + 1] = ind .. "    base1 = \"" .. phil_selection(p[1]) .. "\""
    lines[#lines + 1] = ind .. "    base2 = \"" .. phil_selection(p[2]) .. "\""
    lines[#lines + 1] = ind .. "  }"
  end
  lines[#lines + 1] = ind .. "}"
  for k = #PHENIX.ss_scopes, 1, -1 do
    lines[#lines + 1] = string.rep("  ", k - 1) .. "}"
  end
  return join(lines, "\n") .. "\n"
end

local function strategies(s)
  local out = {}
  for _, st in ipairs(RUN_STRATEGIES) do
    if s[st[1]] then
      out[#out + 1] = st[2]
    end
  end
  return out
end

-- output.prefix: the typed prefix with characters other than A-Z a-z 0-9 . _ + - as "_" (one per
-- character), or the step's own name
local function phenix_prefix(s, ctx)
  local typed = text.strip(s.prefix)
  local out = {}
  for _, ch in ipairs(chars(typed)) do
    if string.find(ch, "^[A-Za-z0-9._+-]$") then
      out[#out + 1] = ch
    else
      out[#out + 1] = "_"
    end
  end
  local prefix = join(out, "")
  if prefix == "" then
    return ctx.name("phenix-rsr")
  end
  return prefix
end

local function remark_id(r)  -- a REMARK 950 residue as {chain, resseq, icode}
  return { r.chain, r.number, r.icode }
end

local function annotation_pairs(s, ctx)
  local issues = {}
  local function add(level, message, keys)
    issues[#issues + 1] = mdb.issue(level, message, keys)
  end
  local handle = ctx.existing("model")
  if handle == nil then
    add("error", "the model must exist when the files are written: its REMARK 950 annotation is read then",
      { "pairs_source", "input:model" })
    return {}, {}, "", issues
  end
  local report = model_report(handle)
  if report.problem ~= "" then
    add("error", report.problem, { "input:model" })
    return {}, {}, "", issues
  end
  if #report.pairs == 0 then
    add("warning", "the model has no REMARK 950 base-pair records; annotate it with 'mdbridge pdb annotate'",
      { "pairs_source", "input:model" })
    return {}, {}, "", issues
  end
  local bps, skipped = {}, 0
  for _, p in ipairs(report.pairs) do
    local na, nb = chem.parse_residue_name(p.a.name), chem.parse_residue_name(p.b.name)
    local kind = ""
    if na ~= nil and nb ~= nil then
      kind = na.base .. nb.base
    end
    local wobble = kind == "GU" or kind == "UG"
    if chem.lw_kind(p.code) == chem.OTHER or SAENGER[kind] == nil or (wobble and not s.wobble) then
      skipped = skipped + 1
    else
      bps[#bps + 1] = { remark_id(p.a), remark_id(p.b), SAENGER[kind] }
    end
  end
  if skipped > 0 then
    add("info", text.str(skipped) .. " annotated pair(s) are not Watson-Crick / G·U pairs (or G·U is off) and are " ..
      "not restrained", { "wobble" })
  end
  local stacks = {}
  if s.stacking then
    for _, p in ipairs(report.stacks) do
      stacks[#stacks + 1] = { remark_id(p.a), remark_id(p.b) }
    end
    if #report.stacks == 0 then
      -- RF-03: MDBridge's annotation writes no STACK records (CH-14)
      add("info", "the annotation has no STACK records (they come from MDATK's barnaba engine; 'mdbridge pdb " ..
        "annotate' writes none)", { "stacking" })
    end
  end
  if #bps == 0 and #stacks == 0 then
    add("warning", "no restrainable pairs in the annotation", { "pairs_source" })
  end
  return bps, stacks, "REMARK 950 annotation of " .. basename(handle.path), issues
end

-- explicit_pairs: (base pairs {a, b, Saenger class}, stacking pairs, source description, issues)
local function explicit_pairs(s, ctx)
  local mode = s.pairs_source
  if mode == "none" then
    local issues = {}
    if ctx.has("secstruct") then
      issues[1] = mdb.issue("info", "the connected secondary structure is not used (explicit base pairs: none)",
        { "pairs_source" })
    end
    return {}, {}, "", issues
  end
  if mode == "annotation" then
    return annotation_pairs(s, ctx)
  end
  local model, source, issues = secstruct.secondary_structure(s, ctx)
  local function add(level, message, keys)
    issues[#issues + 1] = mdb.issue(level, message, keys)
  end
  if model == nil or #model.pairs == 0 then
    if model ~= nil and #issues == 0 then
      add("warning", "the secondary structure has no base pairs", { "dotbracket" })
    end
    return {}, {}, "", issues
  end
  local residues = {}
  local handle = ctx.existing("model")
  local cif = handle ~= nil and is_cif(handle.path)
  local report = nil
  if handle ~= nil and not cif then
    report = model_report(handle)
  end
  local length = mdb.rna.length(model)
  if s.numbering == "model" and cif then
    add("error", "numbering from the model needs a PDB model (mmCIF is not read here); choose continuous or " ..
      "per-chain numbering", { "numbering", "input:model" })
    return {}, {}, "", issues
  end
  if s.numbering == "model" and report ~= nil and report.problem == "" then
    local nts = report.nucleotides
    if #nts ~= length then
      add("error", "the secondary structure has " .. text.str(length) .. " nucleotides, the model " ..
        text.str(#nts), { "dotbracket", "input:secstruct" })
      return {}, {}, "", issues
    end
    local wrong = {}
    for k, nt in ipairs(nts) do
      residues[k] = { nt[1], nt[2], nt[3] }
      if nt[4] ~= mdb.rna.base(model, k) then
        wrong[#wrong + 1] = k
      end
    end
    if #wrong > 0 then
      add("warning", "the sequence differs from the model at " .. text.str(#wrong) .. " position(s), e.g. " ..
        text.str(wrong[1]), { "sequence", "input:secstruct" })
    end
    source = source .. ", residues of the model in file order"
  elseif s.numbering == "chain" then
    for _, c in ipairs(model.chains) do
      for k = 1, text.utf8.len(c.sequence) do
        residues[#residues + 1] = { c.id, k, "" }
      end
    end
    source = source .. ", numbered from 1 in every chain"
  else
    for _, c in ipairs(model.chains) do
      for k = 1, text.utf8.len(c.sequence) do
        residues[#residues + 1] = { c.id, c.start + k - 1, "" }
      end
    end
    source = source .. ", numbered continuously from 1"
  end
  local keep, skip = mdb.rna.classify_pairs(model, s.wobble)
  if #skip > 0 then
    local kinds, wobble = {}, false
    for _, p in ipairs(skip) do
      kinds[p[3]] = true
      if p[3] == "GU" or p[3] == "UG" then
        wobble = true
      end
    end
    add("info", text.str(#skip) .. " base pair(s) not restrained (" .. join(sorted_keys(kinds), ", ") .. ")",
      wobble and { "wobble" } or { "dotbracket" })
  end
  local bps = {}
  for _, p in ipairs(keep) do
    bps[#bps + 1] = { residues[p[1]], residues[p[2]], SAENGER[p[3]] }
  end
  return bps, {}, source, issues
end

local function phenix_source_lines(s)
  if text.strip(s.phenix_dir) == "" then
    return {}
  end
  local dir = text.strip(s.phenix_dir)
  local path = string.sub(dir, -1) == "/" and dir .. PHENIX.env_script or dir .. "/" .. PHENIX.env_script
  return { "# " .. PHENIX_LABELS[s.phenix_version], "source " .. text.shell_quote(path), "" }
end

local function found_on_path(exe)
  return "command -v " .. exe .. " >/dev/null || { echo \"ERROR: " .. exe .. " not found on PATH\" >&2; exit 1; }"
end

local function no_environment(s)
  return text.strip(s.phenix_dir or "") == "" and text.strip(s.env_setup) == "" and text.strip(s.conda_env) == ""
end

local phenix = {
  name = "phenix-rsr",
  resources = function(s)
    return guarded({ "phenix", "phenix_rsr" })
  end,
  describe = function(s)
    local res = "resolution?"
    if s.resolution ~= mdb.null then
      res = text.format("g", s.resolution) .. " Å"
    end
    return PHENIX_LABELS[s.phenix_version] .. ": " .. res .. ", " .. text.str(s.macro_cycles) .. " macro cycles"
  end,
  output_values = function(s, ctx)
    return mdb.dict({
      { "refined", mdb.port({ ctx.own("refined", "pdb") }, "pdb", ctx.data("model")) },
      { "log", mdb.port({ ctx.own("phenix-rsr", "log") }, "text") },
    })
  end,
  check = function(s, ctx)
    local out = model_issues(s, ctx, "Phenix")
    local function add(level, message, keys)
      out[#out + 1] = mdb.issue(level, message, keys)
    end
    for _, i in ipairs(resolution_issues(s.resolution)) do
      out[#out + 1] = i
    end
    if #strategies(s) == 0 then
      local keys = {}
      for _, st in ipairs(RUN_STRATEGIES) do
        keys[#keys + 1] = st[1]
      end
      add("error", "tick at least one run strategy", keys)
    end
    local bps, _, _, issues = explicit_pairs(s, ctx)
    for _, i in ipairs(issues) do
      out[#out + 1] = i
    end
    if s.resolution ~= mdb.null and s.resolution > 4.0 and not s.na_ss and #bps == 0 then
      add("info", "no base-pair restraints: at resolutions worse than 4 Å RNA helices tend to deform",
        { "na_ss", "pairs_source" })
    end
    if #bps > 0 and s.na_ss then
      add("info", "explicit base pairs are given: Phenix restrains those; whether it also searches for more " ..
        "depends on the version", { "na_ss", "pairs_source" })
    end
    if s.run_simulated_annealing and s.run_morphing then
      add("info", "morphing and simulated annealing both move the model a lot; use them for models far from the " ..
        "map", { "run_morphing", "run_simulated_annealing" })
    end
    if no_environment(s) then
      add("info", "phenix.real_space_refine must be on PATH (or set the Phenix installation)", { "phenix_dir" })
    end
    local typed = text.strip(s.prefix)
    if typed ~= "" and phenix_prefix(s, ctx) ~= typed then
      add("info", "output prefix written as " .. phenix_prefix(s, ctx), { "prefix" })
    end
    return out
  end,
  generate = function(s, ctx)
    local label = PHENIX_LABELS[s.phenix_version]
    local program = PHENIX.program
    local files = {}
    local script = ctx.name("phenix-rsr", "sh")
    local log = ctx.name("phenix-rsr", "log")
    local refined = ctx.name("refined", "pdb")
    local refined_cif = ctx.name("refined", "cif")
    local prefix = phenix_prefix(s, ctx)
    local bps, stacks, source = explicit_pairs(s, ctx)
    local eff = ""
    if #bps > 0 or #stacks > 0 then
      eff = ctx.name("basepairs", "eff")
      files[#files + 1] = mdb.file(eff, eff_text(bps, stacks, s.phenix_version, source), "input",
        text.str(#bps) .. " base-pair / " .. text.str(#stacks) .. " stacking restraints")
    end
    local notes = { label .. ": " .. join(strategies(s), ", ") .. "; " .. text.str(s.macro_cycles) .. " macro cycles." }
    local sh = text.script_header("Phenix real-space refinement (" .. label .. ")", ctx, s, script, notes)
    local function add(...)
      for _, line in ipairs({ ... }) do
        sh[#sh + 1] = line
      end
    end
    for _, line in ipairs(phenix_source_lines(s)) do
      add(line)
    end
    add(found_on_path(program), "")
    local args = { text.shell_quote(ctx.inp("model")), text.shell_quote(ctx.inp("map")) }
    for _, p in ipairs(ctx.inps("dictionaries")) do
      args[#args + 1] = text.shell_quote(p)
    end
    if eff ~= "" then
      args[#args + 1] = eff
    end
    if s.resolution ~= mdb.null then
      args[#args + 1] = "resolution=" .. text.fortran_float(s.resolution)
    end
    args[#args + 1] = "run=" .. join(strategies(s), "+")
    args[#args + 1] = "macro_cycles=" .. text.str(s.macro_cycles)
    if s.na_ss then
      args[#args + 1] = PHENIX.ss_scope .. ".enabled=True"
    end
    if s.nproc > 1 then
      args[#args + 1] = "nproc=" .. text.str(s.nproc)
    end
    if s.random_seed ~= mdb.null then
      args[#args + 1] = "random_seed=" .. text.str(s.random_seed)
    end
    args[#args + 1] = "output.prefix=" .. prefix
    for _, flag in ipairs(text.extra_flags(s.extra)) do
      args[#args + 1] = flag
    end
    add("# real-space refinement (Phenix's own log: " .. prefix .. "*real_space_refined*.log)", program .. " \\")
    for _, a in ipairs(args) do
      add("    " .. a .. " \\")
    end
    add("    > " .. log .. " 2>&1 || { echo \"ERROR: " .. program .. " failed (see " .. log .. ")\" >&2; exit 1; }", "")
    add("# the refined model: Phenix names it <prefix>_real_space_refined_NNN.pdb (newest first)",
      "OUT=$(ls -t " .. prefix .. "*real_space_refined*.pdb 2>/dev/null | head -n 1 || true)",
      "CIF=$(ls -t " .. prefix .. "*real_space_refined*.cif 2>/dev/null | head -n 1 || true)",
      "[ -n \"$CIF\" ] && cp \"$CIF\" " .. refined_cif,
      "if [ -z \"$OUT\" ] && [ -n \"$CIF\" ]; then",
      "  # only mmCIF output (e.g. names that do not fit the PDB format): convert it",
      "  " .. PHENIX.cif_as_pdb .. " \"$CIF\" >> " .. log .. " 2>&1 || true",
      "  [ -s \"${CIF%.cif}.pdb\" ] && OUT=\"${CIF%.cif}.pdb\"",
      "fi",
      "[ -n \"$OUT\" ] || { echo \"ERROR: no " .. prefix .. "*real_space_refined*.pdb found (see " .. log ..
        ")\" >&2; exit 1; }",
      "cp \"$OUT\" " .. refined,
      text.require_file(refined, program), "",
      "# final model statistics",
      "grep -E \"CC_mask|Clashscore|MolProbity score\" " .. log .. " | tail -n 6 || true",
      "echo \"Refined model: " .. refined .. "\"", "")
    files[#files + 1] = mdb.file(script, join(sh, "\n"), "run", "runs " .. program)
    return files
  end,
}

-- ---- Coot batch real-space refinement --------------------------------------------------------------

-- Python's int() of a residue-number field: blanks around, a sign, digits with single underscores
local function python_int(field)
  local s = text.strip(field)
  local sign, digits = string.match(s, "^([+-]?)([0-9][0-9_]*)$")
  if digits == nil or string.find(digits, "__", 1, true) or string.sub(digits, -1) == "_" then
    return nil
  end
  local n = math.tointeger(tonumber((string.gsub(digits, "_", ""))))
  if n == nil then
    return nil
  end
  return sign == "-" and -n or n
end

-- line[a:b] of Python (code points; most PDB lines are ASCII)
local function slice(line, a, b)
  if not string.find(line, "[\128-\255]") then
    return string.sub(line, a + 1, b)
  end
  return text.utf8.slice(line, a, b)
end

local WATER = {}
for _, w in ipairs({ "HOH", "WAT", "H2O", "DOD", "SOL", "TIP", "TIP3", "T3P", "T4P", "SPC", "OPC" }) do
  WATER[w] = true
end

-- pdb_residues: {chain, {residue numbers in file order}} of the polymer residues of PDB text (first
-- model); water and single-atom residues (ions) are left out
local function pdb_residues(content)
  local counts, order = {}, {}
  for _, line in ipairs(text.splitlines(content)) do
    local record = text.strip(slice(line, 0, 6))
    if record == "ENDMDL" then
      break
    end
    if (record == "ATOM" or record == "HETATM") and text.utf8.len(line) >= 26 then
      local name, chain = text.strip(slice(line, 17, 20)), slice(line, 21, 22)
      local resseq = python_int(slice(line, 22, 26))
      if resseq ~= nil then
        local key = chain .. "\0" .. text.str(resseq) .. "\0" .. slice(line, 26, 27)
        if counts[key] == nil then
          counts[key] = 0
          order[#order + 1] = { key = key, chain = chain, resseq = resseq, name = name }
        end
        counts[key] = counts[key] + 1
      end
    end
  end
  local chains, seen_numbers = {}, {}
  for _, r in ipairs(order) do
    if not WATER[string.upper(r.name)] and counts[r.key] >= 2 then
      if chains[r.chain] == nil then
        chains[r.chain] = {}
        seen_numbers[r.chain] = {}
      end
      if not seen_numbers[r.chain][r.resseq] then
        seen_numbers[r.chain][r.resseq] = true
        local numbers = chains[r.chain]
        numbers[#numbers + 1] = r.resseq
      end
    end
  end
  local out, seen = {}, {}
  for _, r in ipairs(order) do
    if chains[r.chain] ~= nil and not seen[r.chain] then
      seen[r.chain] = true
      out[#out + 1] = { r.chain, chains[r.chain] }
    end
  end
  return out
end

-- refinement_zones: overlapping windows {chain, first, last} of `size` residues sharing `overlap`
local function refinement_zones(residues, ranges, size, overlap)
  local step = math.max(1, size - overlap)
  local zones = {}
  for _, cr in ipairs(residues) do
    local chain, numbers = cr[1], cr[2]
    local stretches, current = {}, {}
    for _, n in ipairs(numbers) do
      local wanted = #ranges == 0
      for _, r in ipairs(ranges) do
        if (r[1] == mdb.null or r[1] == chain) and r[2] <= n and n <= r[3] then
          wanted = true
          break
        end
      end
      if wanted then
        current[#current + 1] = n
      elseif #current > 0 then
        stretches[#stretches + 1] = current
        current = {}
      end
    end
    if #current > 0 then
      stretches[#stretches + 1] = current
    end
    for _, stretch in ipairs(stretches) do
      local start = 0
      while true do
        local last = math.min(start + size, #stretch)
        zones[#zones + 1] = { chain, stretch[start + 1], stretch[last] }
        if start + size >= #stretch then
          break
        end
        start = start + step
        if start + size > #stretch then
          start = math.max(0, #stretch - size)
        end
      end
    end
  end
  return zones
end

-- re.sub(r"\s*([-:])\s*", r"\1", text): no white space around - and :
local function tighten(value)
  local cs = chars(value)
  local keep = {}
  for k, ch in ipairs(cs) do
    keep[k] = true
  end
  for k, ch in ipairs(cs) do
    if ch == "-" or ch == ":" then
      local j = k - 1
      while j >= 1 and is_space(cs[j]) do
        keep[j] = false
        j = j - 1
      end
      j = k + 1
      while j <= #cs and is_space(cs[j]) do
        keep[j] = false
        j = j + 1
      end
    end
  end
  local out = {}
  for k, ch in ipairs(cs) do
    if keep[k] then
      out[#out + 1] = ch
    end
  end
  return join(out, "")
end

-- re.split(r"[,;\s]+", text)
local function split_tokens(value)
  local cs = chars(value)
  local out, current = {}, {}
  for _, ch in ipairs(cs) do
    if ch == "," or ch == ";" or is_space(ch) then
      if #current > 0 then
        out[#out + 1] = join(current, "")
        current = {}
      end
    else
      current[#current + 1] = ch
    end
  end
  if #current > 0 then
    out[#out + 1] = join(current, "")
  end
  return out
end

-- ranges: 'A:1-20' and 'A' (a whole chain) -> {chain or mdb.null, first, last}
local function coot_ranges(s)
  local value = tighten(text.strip(s.residues))
  local tokens = split_tokens(value)
  local whole, is_whole = {}, {}
  for _, tok in ipairs(tokens) do
    if string.find(tok, "^[A-Za-z]$") then
      whole[#whole + 1] = tok
      is_whole[tok] = true
    end
  end
  local rest = {}
  for _, tok in ipairs(tokens) do
    if not is_whole[tok] then
      rest[#rest + 1] = tok
    end
  end
  local ok, parsed = pcall(mdb.selections.parse_residue_ranges, join(rest, " "))
  if not ok then
    if type(parsed) ~= "table" or parsed.type == nil then
      error(parsed, 0)
    end
    return {}, { mdb.issue("error", "Residues: " .. mdb.error_message(parsed), { "residues" }) }
  end
  local out = {}
  for _, r in ipairs(parsed) do
    out[#out + 1] = { r.chain, r.first, r.last }
  end
  for _, c in ipairs(whole) do
    out[#out + 1] = { c, -99999, 99999 }
  end
  return out, {}
end

-- zones: the windows computed now when the model exists (nil: the script finds them)
local function coot_zones(s, ctx)
  local handle = ctx.existing("model")
  if handle == nil or is_cif(handle.path) then
    return nil
  end
  local ranges, issues = coot_ranges(s)
  if #issues > 0 then
    return nil
  end
  local ok, content = pcall(mdb.read_text, handle)
  if not ok then
    return nil
  end
  return refinement_zones(pdb_residues(content), ranges, s.zone_size, math.min(s.overlap, s.zone_size - 1))
end

-- The Python texts of pdb_residues and refinement_zones (refine.py, inspect.getsource), copied into
-- the Coot script; plain Python 2.7 / 3
local PDB_RESIDUES_SOURCE = [==[
def pdb_residues(text):
    """[(chain, [residue numbers in file order])] of the polymer residues of PDB text (first model).

    Water and single-atom residues (ions) are left out."""
    water = ("HOH", "WAT", "H2O", "DOD", "SOL", "TIP", "TIP3", "T3P", "T4P", "SPC", "OPC")
    chains, counts, order = {}, {}, []
    for line in text.splitlines():
        record = line[:6].strip()
        if record == "ENDMDL":
            break
        if record not in ("ATOM", "HETATM") or len(line) < 26:
            continue
        name, chain = line[17:20].strip(), line[21:22]
        try:
            resseq = int(line[22:26])
        except ValueError:
            continue
        key = (chain, resseq, line[26:27])
        if key not in counts:
            counts[key] = 0
            order.append((key, name))
        counts[key] += 1
    for key, name in order:
        if name.upper() in water or counts[key] < 2:
            continue
        numbers = chains.setdefault(key[0], [])
        if key[1] not in numbers:
            numbers.append(key[1])
    seen = []
    for key, _name in order:
        if key[0] in chains and key[0] not in seen:
            seen.append(key[0])
    return [(c, chains[c]) for c in seen]]==]
local REFINEMENT_ZONES_SOURCE = [==[
def refinement_zones(residues, ranges, size, overlap):
    """Overlapping windows [(chain, first, last)] of ``size`` residues sharing ``overlap`` residues.

    ``residues`` is the output of pdb_residues; ``ranges`` a list of (chain or None, first, last) limiting
    the refined residues (empty: everything; chain None: every chain).  Windows never span residues that
    are not refined; the last window of a stretch ends at its last residue."""
    step = max(1, size - overlap)
    zones = []
    for chain, numbers in residues:
        stretches, current = [], []
        for n in numbers:
            wanted = not ranges or any((c is None or c == chain) and a <= n <= b for c, a, b in ranges)
            if wanted:
                current.append(n)
            elif current:
                stretches.append(current)
                current = []
        if current:
            stretches.append(current)
        for stretch in stretches:
            start = 0
            while True:
                window = stretch[start:start + size]
                zones.append((chain, window[0], window[-1]))
                if start + size >= len(stretch):
                    break
                start += step
                if start + size > len(stretch):
                    start = max(0, len(stretch) - size)
    return zones]==]

local function pylist(items)
  local out = {}
  for _, i in ipairs(items) do
    out[#out + 1] = text.repr(i)
  end
  return "[" .. join(out, ", ") .. "]"
end

local function coot_script(model, map_path, dictionaries, output, ranges, size, overlap, cycles, weight_mode, weight,
                           torsions, version, zones)
  local api = { "{\n" }
  local required = {}
  for _, entry in ipairs(COOT_API) do
    local names = {}
    for _, n in ipairs(entry[2]) do
      names[#names + 1] = text.repr(n)
    end
    if #names == 1 then
      api[#api + 1] = "    " .. text.repr(entry[1]) .. ": (" .. join(names, ", ") .. ",),\n"
    else
      api[#api + 1] = "    " .. text.repr(entry[1]) .. ": (" .. join(names, ", ") .. "),\n"
    end
    if entry[3] then
      required[#required + 1] = entry[1]
    end
  end
  api[#api + 1] = "}"
  local range_items = {}
  for _, r in ipairs(ranges) do
    range_items[#range_items + 1] = mdb.tuple(r[1], r[2], r[3])
  end
  local zone_text = "None  # found in the model when the script runs"
  if zones ~= nil then
    local z = { "[\n" }
    for _, zone in ipairs(zones) do
      z[#z + 1] = "    " .. text.repr(mdb.tuple(zone[1], zone[2], zone[3])) .. ",\n"
    end
    z[#z + 1] = "]"
    zone_text = join(z, "")
  end
  local lines = {
    "# Coot batch real-space refinement - written by " .. mdb.program .. " " .. mdb.version .. " for " ..
      COOT_VERSIONS[version].label .. " (runs in Coot 0.9 and 1.x).",
    "# Started without graphics by the step's shell script; for interactive refinement open the model",
    "# and the map in Coot yourself.",
    "from __future__ import print_function",
    "",
    "import sys",
    "import traceback",
    "",
    "MODEL = " .. text.repr(model),
    "MAP = " .. text.repr(map_path),
    "DICTIONARIES = " .. pylist(dictionaries),
    "OUTPUT = " .. text.repr(output),
    "RANGES = " .. pylist(range_items) .. "  # (chain or None, first, last); empty: every residue",
    "ZONE_SIZE = " .. text.str(size),
    "OVERLAP = " .. text.str(overlap),
    "CYCLES = " .. text.str(cycles),
    "WEIGHT_MODE = " .. text.repr(weight_mode) .. "  # 'default', 'auto' or 'fixed'",
    "WEIGHT = " .. text.repr(weight),
    "TORSIONS = " .. text.repr(torsions),
    "ZONES = " .. zone_text,
    "",
    "# Coot functions: tried in this order in the 'coot' module (Coot 1.x; also present in 0.9) and",
    "# among the global functions Coot 0.9 defines for scripts.",
    "API_NAMES = " .. join(api, ""),
    "REQUIRED = " .. pylist(required),
    "",
    "",
    "def _namespaces():",
    "    spaces = []",
    "    for module in ('coot', 'coot_utils'):",
    "        try:",
    "            spaces.append(vars(__import__(module)))",
    "        except ImportError:",
    "            pass",
    "    spaces.append(globals())",
    "    try:",
    "        import __main__",
    "        spaces.append(vars(__main__))",
    "    except ImportError:",
    "        pass",
    "    return spaces",
    "",
    "",
    "def coot_api():",
    "    \"\"\"{role: function} for the Coot functions this script uses (None for missing optional ones).\"\"\"",
    "    spaces = _namespaces()",
    "    api, missing = {}, []",
    "    for role, names in API_NAMES.items():",
    "        api[role] = None",
    "        for name in names:",
    "            found = [space[name] for space in spaces if callable(space.get(name))]",
    "            if found:",
    "                api[role] = found[0]",
    "                break",
    "        if api[role] is None and role in REQUIRED:",
    "            missing.append('/'.join(names))",
    "    if missing:",
    "        raise RuntimeError('Coot functions not found: ' + ', '.join(missing))",
    "    return api",
    "",
    "",
    PDB_RESIDUES_SOURCE,
    "",
    "",
    REFINEMENT_ZONES_SOURCE,
    "",
    "",
    "def _mdatk_main(api):",
    "    for path in DICTIONARIES:",
    "        print('Reading dictionary', path)",
    "        api['read_dictionary'](path)",
    "    imol = api['read_pdb'](MODEL)",
    "    if imol is None or imol < 0:",
    "        raise RuntimeError('Coot could not read the model ' + MODEL)",
    "    imap = api['read_map'](MAP, 0)",
    "    if imap is None or imap < 0:",
    "        raise RuntimeError('Coot could not read the map ' + MAP)",
    "    api['set_refinement_map'](imap)",
    "    api['immediate_replacement'](1)",
    "    if TORSIONS:",
    "        if api['torsions'] is None:",
    "            print('WARNING: this Coot has no set_refine_with_torsion_restraints; torsions not restrained')",
    "        else:",
    "            api['torsions'](1)",
    "    if WEIGHT_MODE == 'fixed' and WEIGHT is not None:",
    "        if api['set_weight'] is None:",
    "            print('WARNING: this Coot has no set_matrix; keeping its default map weight')",
    "        else:",
    "            api['set_weight'](float(WEIGHT))",
    "            print('Map weight', WEIGHT)",
    "    zones = ZONES",
    "    if zones is None:",
    "        with open(MODEL) as fh:",
    "            zones = refinement_zones(pdb_residues(fh.read()), RANGES, ZONE_SIZE, OVERLAP)",
    "    if not zones:",
    "        raise RuntimeError('no residues to refine')",
    "    if WEIGHT_MODE == 'auto':",
    "        if api['auto_weight'] is None:",
    "            print('WARNING: this Coot has no auto_weight_for_refinement; keeping its default map weight')",
    "        else:",
    "            api['auto_weight']()",
    "    for cycle in range(CYCLES):",
    "        for k, (chain, first, last) in enumerate(zones):",
    "            print('Cycle %d/%d, zone %d/%d: chain %s residues %d-%d'",
    "                  % (cycle + 1, CYCLES, k + 1, len(zones), chain or '_', first, last))",
    "            sys.stdout.flush()",
    "            api['refine_zone'](imol, chain, first, last, '')",
    "            api['accept']()",
    "    api['write_pdb'](imol, OUTPUT)",
    "    print('Wrote', OUTPUT)",
    "",
    "",
    "def _mdatk_finish(status):",
    "    sys.stdout.flush()",
    "    try:",
    "        exit_coot = _mdatk_exit_function()",
    "    except Exception:",
    "        exit_coot = None",
    "    if exit_coot is not None:",
    "        exit_coot(status)",
    "    sys.exit(status)",
    "",
    "",
    "def _mdatk_exit_function():",
    "    for space in _namespaces():",
    "        for name in API_NAMES['exit']:",
    "            if callable(space.get(name)):",
    "                return space[name]",
    "    return None",
    "",
    "",
    "try:",
    "    _mdatk_main(coot_api())",
    "except Exception:",
    "    traceback.print_exc()",
    "    print('ERROR: Coot refinement failed')",
    "    _mdatk_finish(1)",
    "_mdatk_finish(0)",
  }
  return join(lines, "\n") .. "\n"
end

local coot = {
  name = "coot-rsr",
  resources = function(s)
    return guarded({ "coot" })
  end,
  describe = function(s)
    return COOT_VERSIONS[s.coot_version].label .. ": " .. text.str(s.zone_size) .. "-residue zones × " ..
      text.str(s.cycles)
  end,
  output_values = function(s, ctx)
    return mdb.dict({
      { "refined", mdb.port({ ctx.own("refined", "pdb") }, "pdb", ctx.data("model")) },
      { "log", mdb.port({ ctx.own("coot-rsr", "log") }, "text") },
    })
  end,
  check = function(s, ctx)
    local out = model_issues(s, ctx, "Coot")
    local function add(level, message, keys)
      out[#out + 1] = mdb.issue(level, message, keys)
    end
    if is_cif(ctx.inp("model")) then
      add("error", "the Coot step reads the model as PDB (residues and refinement zones); give a PDB file",
        { "input:model" })
    end
    local ranges, issues = coot_ranges(s)
    for _, i in ipairs(issues) do
      out[#out + 1] = i
    end
    if s.overlap >= s.zone_size then
      add("error", "the zone overlap must be smaller than the zone size", { "overlap", "zone_size" })
    end
    if text.strip(s.coot_exe) == "" then
      add("error", "give the Coot executable", { "coot_exe" })
    end
    for _, r in ipairs(ranges) do
      if r[1] == mdb.null then
        add("info", "ranges without a chain id apply to every chain", { "residues" })
        break
      end
    end
    if s.zone_size > 30 then
      add("info", "large zones refine slowly in Coot; 5-15 residues is usual", { "zone_size" })
    end
    local zones = nil
    if #issues == 0 and s.overlap < s.zone_size then
      zones = coot_zones(s, ctx)
    end
    if zones ~= nil and #zones == 0 then
      add("error", "no residue of the model matches the residues to refine", { "residues" })
    elseif zones == nil and ctx.has("model") and #issues == 0 then
      add("info", "the refinement zones are found in the model when the script runs", { "residues" })
    end
    return out
  end,
  generate = function(s, ctx)
    local ver = COOT_VERSIONS[s.coot_version]
    local script = ctx.name("coot-rsr", "sh")
    local pyscript = ctx.name("coot-rsr", "py")
    local log = ctx.name("coot-rsr", "log")
    local refined = ctx.name("refined", "pdb")
    local ranges = coot_ranges(s)
    local overlap = math.min(s.overlap, s.zone_size - 1)
    local zones = coot_zones(s, ctx)
    local weight = mdb.null
    if s.weight_mode == "fixed" then
      weight = s.weight
    end
    local py = coot_script(ctx.inp("model"), ctx.inp("map"), ctx.inps("dictionaries"), refined, ranges, s.zone_size,
      overlap, s.cycles, s.weight_mode, weight, s.torsions, s.coot_version, zones)
    local exe = text.strip(s.coot_exe)
    if exe == "" then
      exe = "coot"
    end
    local what = "zones found at run time"
    if zones ~= nil then
      what = text.str(#zones) .. " zones"
    end
    local sh = text.script_header("Coot batch real-space refinement (" .. ver.label .. ")", ctx, s, script,
      { text.str(s.zone_size) .. "-residue zones overlapping by " .. text.str(overlap) .. ", " .. text.str(s.cycles) ..
        " cycle(s), " .. what .. "." })
    local quoted = text.shell_quote(exe)
    for _, line in ipairs({
      found_on_path(quoted), "",
      "rm -f " .. refined,
      quoted .. ver.flags .. pyscript .. " < /dev/null > " .. log .. " 2>&1 \\",
      "    || { echo \"ERROR: Coot failed (see " .. log .. ")\" >&2; exit 1; }",
      text.require_file(refined, "Coot"),
      "echo \"Refined model: " .. refined .. "\"", "",
    }) do
      sh[#sh + 1] = line
    end
    return {
      mdb.file(pyscript, py, "input", "Coot Python script (0.9 and 1.x)"),
      mdb.file(script, join(sh, "\n"), "run", "runs Coot without graphics"),
    }
  end,
}

return { api = 1, version = "1.0", steps = { phenix, coot } }
