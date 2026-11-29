-- The restraint-dictionary step (MDATK v0.0.4.1 mdatk/workflows/dictstep.py): for every residue
-- code a SMILES file, acedrg (CCP4) or phenix.elbow (Phenix) on it in its own work directory, then
-- `mdbridge dict finish`, which renames the program's atoms to the model's CCD / PDB atom names and
-- sets the component id and group (owner decision D3: MDBridge's own command with MDATK's
-- arguments instead of an embedded copy of MDATK's dictionaries.py, so the milestone 6 fixes and
-- the CCD data reach the scripts). The output port carries one dictionary per code.
--
-- The SMILES come from MDBridge's table (chem/dictionaries: MDATK's SMILES with the CCD's atoms and
-- names; RF-01), from 'code = SMILES' lines typed by the user, or, only when the PubChem option is on and
-- the files are written (not previewed), from PubChem through mdb.pubchem.

local text = mdb.text
local chem = mdb.chem

local COMPONENTS = chem.components()  -- code -> {code, name, smiles, is_variant, leaving ...}, in order

-- Version-dependent details of the programs (dictstep.py PHENIX_VERSIONS ...)
local PHENIX_VERSIONS = {
  ["1.21"] = { label = "Phenix 1.21", env_script = "phenix_env.sh", elbow = "phenix.elbow" },
  ["2.x"] = { label = "Phenix 2.x", env_script = "phenix_env.sh", elbow = "phenix.elbow" },
}
local RESOURCE_IDS = { acedrg = "acedrg", ["phenix.elbow"] = "phenix_elbow" }

-- RF-01 (milestone 6 D13): the texts name MDBridge's table, not MDATK's
local TABLE_NAME = "MDBridge table"

-- PROGRAM_COMMANDS: the command line of the program for one code
local function program_command(program, exe, smi, code, out)
  if program == "phenix.elbow" then
    return exe .. " " .. smi .. " --id=" .. code .. " --output=" .. out
  end
  return exe .. " -i " .. smi .. " -r " .. code .. " -o " .. out
end

-- _CODE_RE: ^[A-Za-z0-9]{1,5}$
local function is_code(code)
  return #code >= 1 and #code <= 5 and string.find(code, "^[A-Za-z0-9]+$") ~= nil
end

local function contains(list, item)
  for _, x in ipairs(list) do
    if x == item then
      return true
    end
  end
  return false
end

local function join(list, sep)
  return table.concat(list, sep)
end

-- dict.fromkeys(list): the items without repeats, in order
local function unique(list)
  local out, seen = {}, {}
  for _, x in ipairs(list) do
    if not seen[x] then
      seen[x] = true
      out[#out + 1] = x
    end
  end
  return out
end

-- os.path.join(dir, name) for the POSIX paths a bash script uses
local function join_path(dir, name)
  if string.sub(dir, -1) == "/" then
    return dir .. name
  end
  return dir .. "/" .. name
end

-- parse_entries: 'code = value' lines -> (entries {code, value} in order, problems); blank lines and
-- # comments are skipped
local function parse_entries(value, what)
  what = what or "SMILES"
  local out, problems = {}, {}
  for k, line in ipairs(text.splitlines(value or "")) do
    line = text.strip(line)
    local k_text = text.str(k)
    if line ~= "" and string.sub(line, 1, 1) ~= "#" then
      local eq = string.find(line, "=", 1, true)
      if eq == nil then
        problems[#problems + 1] = "line " .. k_text .. ": expected 'code = " .. what .. "'"
      else
        local code = text.strip(string.sub(line, 1, eq - 1))
        local val = text.strip(string.sub(line, eq + 1))
        if not is_code(code) then
          problems[#problems + 1] = "line " .. k_text .. ": " .. text.repr(code) ..
            " is not a residue code (1-5 letters / digits)"
        elseif val == "" then
          problems[#problems + 1] = "line " .. k_text .. ": no " .. what .. " for " .. code
        else
          out[#out + 1] = { string.upper(code), val }
        end
      end
    end
  end
  return out, problems
end

-- dict(entries): code -> value (the last value wins), and the codes in their first order
local function entry_map(entries)
  local map, order = {}, {}
  for _, e in ipairs(entries) do
    if map[e[1]] == nil then
      order[#order + 1] = e[1]
    end
    map[e[1]] = e[2]
  end
  return map, order
end

-- re.split(r"[\s,;]+", text.strip()) without empty items, upper-cased. string.upper changes ASCII
-- letters only; a code with other letters is not a residue code either way (is_code).
local function split_codes(value)
  local spaced = string.gsub(text.strip(value or ""), "[,;]", " ")
  local out = {}
  for _, c in ipairs(text.split(spaced)) do
    out[#out + 1] = string.upper(c)
  end
  return out
end

-- variant_codes_in_pdb: the L-RNA terminal variants (0A5 ...) the 'ccd' naming scheme gives the
-- residues of the model; (codes, problem)
local function variant_codes_in_pdb(handle)
  local ok, model = pcall(chem.read_model, handle, { assign = true, scheme = "ccd" })
  if not ok then
    local name = string.match(handle.path, "([^/]*)$")
    return {}, "could not read " .. name .. ": " .. mdb.error_message(model)
  end
  return chem.codes_in_model(model, true), ""
end

local function variants()
  local out = {}
  for code, comp in pairs(COMPONENTS) do  -- lint-allow: pairs (an mdb.dict: the table's order)
    if comp.is_variant then
      out[#out + 1] = code
    end
  end
  return out
end

-- _codes: the residue codes the step writes, and the issues found on the way
local function codes_of(s, ctx)
  local issues = {}
  local mode = s.codes_mode
  local custom_entries = parse_entries(s.custom)
  local _, custom_order = entry_map(custom_entries)
  local codes
  if mode == "list" then
    codes = split_codes(s.codes)
  elseif mode == "all" then
    codes = {}
    for code in pairs(COMPONENTS) do  -- lint-allow: pairs (an mdb.dict: the table's order)
      codes[#codes + 1] = code
    end
  else
    codes = variants()
    if mode == "auto" and ctx.has("structure") then
      local handle = ctx.existing("structure")
      if handle == nil then
        issues[#issues + 1] = mdb.issue("info", "the model does not exist yet; dictionaries for all eight variants " ..
          "are written", { "codes_mode" })
      else
        local found, problem = variant_codes_in_pdb(handle)
        if problem ~= "" then
          issues[#issues + 1] = mdb.issue("warning", problem .. "; writing all eight variants", { "input:structure" })
        else
          codes = found
          if #found == 0 then
            issues[#issues + 1] = mdb.issue("error", "the model has no L-RNA chain ends (0A5/0A3 ... in CCD " ..
              "naming); choose the residues by hand", { "codes_mode", "input:structure" })
          end
        end
      end
    end
    if mode == "auto" then  -- custom codes that are not in the table are wanted as well
      local more = {}
      for _, c in ipairs(custom_order) do
        if COMPONENTS[c] == nil and not contains(codes, c) then
          more[#more + 1] = c
        end
      end
      for _, c in ipairs(more) do
        codes[#codes + 1] = c
      end
    end
  end
  return unique(codes), issues
end

local function resources(s)
  local out = { RESOURCE_IDS[s.program], "ccd" }
  if s.pubchem_fetch and #parse_entries(s.pubchem_ids, "CID") > 0 then
    out[#out + 1] = "pubchem"
  end
  return out
end

local function describe(s)
  local modes = { auto = "variants in the model", variants = "8 variants", all = "12 codes" }
  local mode = modes[s.codes_mode]
  if mode == nil then
    mode = text.strip(s.codes)
    if mode == "" then
      mode = "no codes"
    end
  end
  return s.program .. ": " .. mode
end

local function output_values(s, ctx)
  local codes = codes_of(s, ctx)
  if #codes == 0 then
    return {}
  end
  local paths = {}
  for _, c in ipairs(codes) do
    paths[#paths + 1] = ctx.own(c, "cif")
  end
  return { dictionaries = mdb.port(paths, "cif", mdb.dict({ { "codes", codes }, { "group", s.group } })) }
end

local function check(s, ctx)
  local out = {}
  local function add(level, message, keys)
    out[#out + 1] = mdb.issue(level, message, keys)
  end
  local codes, issues = codes_of(s, ctx)
  for _, i in ipairs(issues) do
    out[#out + 1] = i
  end
  if s.codes_mode == "list" and #codes == 0 then
    add("error", "type the residue codes", { "codes" })
  end
  local bad, long_codes = {}, {}
  for _, c in ipairs(codes) do
    if not is_code(c) then
      bad[#bad + 1] = c
    end
  end
  if #bad > 0 then
    add("error", "not a residue code: " .. join(bad, ", "), { "codes" })
  end
  for _, c in ipairs(codes) do
    if text.utf8.len(c) > 3 and not contains(bad, c) then
      long_codes[#long_codes + 1] = c
    end
  end
  if #long_codes > 0 then
    add("warning", "PDB residue names have at most 3 characters: " .. join(long_codes, ", "), { "codes", "custom" })
  end
  local entries, problems = parse_entries(s.custom)
  for _, p in ipairs(problems) do
    add("error", "Custom SMILES " .. p, { "custom" })
  end
  local custom = entry_map(entries)
  for _, e in ipairs(entries) do
    local code, smiles = e[1], e[2]
    local readable = true
    if COMPONENTS[code] ~= nil then
      local ok, err = pcall(chem.check_smiles, code, smiles)
      if not ok then
        add("error", "custom SMILES for " .. code .. ": " .. mdb.error_message(err), { "custom" })
      end
    else
      local ok, err = pcall(chem.parse_smiles, smiles)
      if not ok then
        add("error", "custom SMILES for " .. code .. ": " .. mdb.error_message(err), { "custom" })
        readable = false
      else
        add("warning", code .. " is not in MDBridge's table: its dictionary keeps the atom names " .. s.program ..
          " invents, which the model must use", { "custom" })
      end
    end
    if readable and not contains(codes, code) then
      add("warning", "custom SMILES for " .. code .. ", which is not generated", { "custom" })
    end
  end
  local missing = {}
  for _, c in ipairs(codes) do
    if COMPONENTS[c] == nil and custom[c] == nil then
      missing[#missing + 1] = c
    end
  end
  local ids, id_problems = parse_entries(s.pubchem_ids, "CID")
  local id_map, id_order = entry_map(ids)
  if #missing > 0 then
    local covered = s.pubchem_fetch
    if covered then
      for _, c in ipairs(missing) do
        if id_map[c] == nil then
          covered = false
        end
      end
    end
    if not covered then
      add("error", "no SMILES for " .. join(missing, ", ") .. ": add 'code = SMILES' lines", { "codes", "custom" })
    end
  end
  if s.pubchem_fetch then
    for _, p in ipairs(id_problems) do
      add("error", "PubChem compounds " .. p, { "pubchem_ids" })
    end
    if #ids == 0 and #id_problems == 0 then
      add("warning", "PubChem is switched on but no 'code = CID' line is given", { "pubchem_ids" })
    elseif #ids > 0 then
      local named = {}
      for _, e in ipairs(ids) do
        named[#named + 1] = e[1]
      end
      add("info", "the SMILES of " .. join(named, ", ") .. " are downloaded from PubChem when the files are " ..
        "written (network access)", { "pubchem_fetch" })
    end
    for _, e in ipairs(ids) do
      local code = e[1]
      if not contains(codes, code) then
        add("warning", "PubChem entry for " .. code .. ", which is not generated", { "pubchem_ids" })
      end
      if custom[code] ~= nil then
        add("info", code .. ": the PubChem SMILES replaces the custom one", { "pubchem_ids" })
      end
    end
  end
  if s.group ~= "RNA" then
    add("info", "non-polymer: Coot / Phenix will not link these residues to their neighbours (no backbone " ..
      "restraints across the link)", { "group" })
  end
  local parents = {}
  for _, c in ipairs(codes) do
    local comp = COMPONENTS[c]
    if comp ~= nil and not comp.is_variant then
      parents[#parents + 1] = c
    end
  end
  if #parents > 0 then
    add("info", join(parents, ", ") .. " are CCD entries that Coot and Phenix already ship; the regenerated " ..
      "dictionaries replace theirs", { "codes_mode" })
  end
  local no_env = text.strip(s.env_setup) == "" and text.strip(s.conda_env) == ""
  if s.program == "phenix.elbow" and text.strip(s.phenix_dir) == "" and no_env then
    add("info", "phenix.elbow must be on PATH (or set the Phenix installation)", { "phenix_dir" })
  end
  if s.program == "acedrg" and text.strip(s.ccp4_setup) == "" and no_env then
    add("info", "acedrg must be on PATH (or set the CCP4 setup script)", { "ccp4_setup" })
  end
  return out
end

-- _smiles: code -> {SMILES, where it comes from}; notes on PubChem problems (PubChem is asked here,
-- only when the files are written, never while they are previewed)
local function smiles_of(s, codes, preview)
  local out, notes = {}, {}
  for _, c in ipairs(codes) do
    local comp = COMPONENTS[c]
    if comp ~= nil then
      out[c] = { comp.smiles, TABLE_NAME }
    end
  end
  for _, e in ipairs(parse_entries(s.custom)) do
    if contains(codes, e[1]) then
      out[e[1]] = { e[2], "custom SMILES" }
    end
  end
  if s.pubchem_fetch then
    for _, e in ipairs(parse_entries(s.pubchem_ids, "CID")) do
      local c, ident = e[1], e[2]
      if contains(codes, c) then
        if preview then  -- the wizard preview: fetched only when the files are written
          notes[#notes + 1] = c .. ": the SMILES of PubChem " .. ident .. " is fetched when the files are written"
        else
          local ok, smiles = pcall(mdb.pubchem, ident, s.pubchem_timeout + 0.0)
          local check = {}
          if ok and COMPONENTS[c] ~= nil then
            ok, check = pcall(chem.check_smiles, c, smiles)
            if not ok then
              smiles = check
            end
          end
          if not ok then
            -- dictionaries.DictionaryError: the compound is not used; any other error is the step's
            if type(smiles) ~= "table" or smiles.type ~= "DictionaryError" then
              error(smiles, 0)
            end
            notes[#notes + 1] = "WARNING: PubChem " .. ident .. " for " .. c .. " not used: " .. mdb.error_message(smiles)
          else
            for _, note in ipairs(check) do  -- e.g. a neutral phosphate (PubChem lists acids)
              notes[#notes + 1] = "WARNING: PubChem " .. ident .. " for " .. c .. ": " .. note ..
                "; the dictionary keeps that protonation (use the " .. TABLE_NAME .. " for the phosphodiester form)"
            end
            out[c] = { smiles, "PubChem " .. ident }
          end
        end
      end
    end
  end
  return out, notes
end

-- The lines that let a script run MDBridge (D3, D6): after the header and its environment block.
-- mdb.text.mdbridge_lines (W2-C, text::mdbridgeLines: also an AppImage's path, quoted when it needs
-- it) once the integration has it; until then the text it writes for "mdbridge" on PATH
local function mdbridge_lines(ctx)
  if text.mdbridge_lines ~= nil then
    return text.mdbridge_lines(ctx)
  end
  return { "# MDBridge: the mdbridge program on PATH, unless MDBRIDGE names another",
           "MDBRIDGE=\"${MDBRIDGE:-" .. ctx.mdbridge .. "}\"", "" }
end

local function generate(s, ctx)
  local codes = codes_of(s, ctx)
  local smiles, notes = smiles_of(s, codes, ctx.preview)
  local program = s.program
  local files = {}
  local script = ctx.name("dicts", "sh")
  local sh = text.script_header("Restraint dictionaries (" .. program .. ") for " .. join(codes, " "), ctx, s, script,
    notes)
  local function add(...)
    for _, line in ipairs({ ... }) do
      sh[#sh + 1] = line
    end
  end
  for _, line in ipairs(mdbridge_lines(ctx)) do
    add(line)
  end
  local exe
  if program == "phenix.elbow" then
    local ver = PHENIX_VERSIONS[s.phenix_version]
    exe = ver.elbow
    if text.strip(s.phenix_dir) ~= "" then
      add("# " .. ver.label, "source " .. text.shell_quote(join_path(text.strip(s.phenix_dir), ver.env_script)), "")
    end
  else
    exe = "acedrg"
    if text.strip(s.ccp4_setup) ~= "" then
      add("# CCP4 (acedrg)", "source " .. text.shell_quote(text.strip(s.ccp4_setup)), "")
    end
  end
  add("command -v " .. exe .. " >/dev/null || { echo \"ERROR: " .. exe .. " not found on PATH\" >&2; exit 1; }", "")
  for _, note in ipairs(notes) do
    add("echo " .. text.shell_quote(note) .. " >&2")
  end
  if #notes > 0 then
    add("")
  end
  local extra = join(text.extra_flags(s.program_args), " ")
  local outputs = {}
  for _, code in ipairs(codes) do
    local found = smiles[code] or { "", "" }
    local comp = COMPONENTS[code]
    local smi = ctx.name(code, "smi")
    files[#files + 1] = mdb.file(smi, found[1] .. "\n", "input", "SMILES of " .. code .. " (" .. found[2] .. ")")
    local work = "work_" .. code
    local out_cif = ctx.name(code, "cif")
    outputs[#outputs + 1] = out_cif
    local cmd = program_command(program, exe, "../" .. smi, code, code)
    if extra ~= "" then
      cmd = cmd .. " " .. extra
    end
    add("# " .. code .. ": " .. (comp ~= nil and comp.name or "custom residue") .. " - SMILES from the " .. found[2])
    if comp ~= nil and #comp.leaving > 0 then
      add("# generated with the leaving atom " .. join(comp.leaving, ", ") .. "; 'finish' removes it")
    end
    local log = work .. "/" .. program .. ".log"
    add("rm -rf " .. work .. " && mkdir -p " .. work,
        "( cd " .. work .. " && " .. cmd .. " ) > " .. log .. " 2>&1 \\",
        "    || { echo \"ERROR: " .. program .. " failed for " .. code .. " (see " .. log .. ")\" >&2; exit 1; }")
    local finish = { work, "--code", code, "--group", s.group, "-o", out_cif }
    if comp == nil then
      finish[#finish + 1] = "--keep-names"
    end
    local words = {}
    for _, a in ipairs(finish) do
      words[#words + 1] = text.shell_quote(a)
    end
    add("\"$MDBRIDGE\" dict finish " .. join(words, " "), text.require_file(out_cif, "mdbridge dict finish"), "")
  end
  add("echo \"Restraint dictionaries: " .. join(outputs, " ") .. "\"", "")
  files[#files + 1] = mdb.file(script, join(sh, "\n"), "run", "runs " .. program .. " and renames the atoms")
  return files
end

return {
  api = 1,
  version = "1.0",
  name = "restraint-dicts",
  pubchem_setting = "pubchem_fetch",  -- LUA-18: lookups only when this setting asks
  check = check,
  output_values = output_values,
  generate = generate,
  describe = describe,
  resources = resources,
}
