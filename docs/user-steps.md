# User step types

The Project Planner's step types (Amber build, Amber MD, VMD, ...) are small Lua programs that
MDBridge compiles in. You can add your own: a `.lua` file that declares a step type appears in the
planner's *Add step* list beside the built-in ones, and the plan writes its files like any other
step's. This page says where such files go, what they contain and what they may do. A complete
example is [`docs/user-steps/example-rmsd.lua`](user-steps/example-rmsd.lua) (an RMSD analysis with
cpptraj); MDBridge's tests load it and write a plan with it.

## Where MDBridge looks

Every `*.lua` file directly in these directories is read when a project opens (not in their
subdirectories; in byte order of the file names), in this order of precedence:

1. the project's own `steps/` directory, beside the project file;
2. the directories the project lists, relative to the project file (or absolute, or starting with
   `~`):
   ```toml
   [workflow]
   user_step_dirs = ["../shared-steps", "/opt/lab/steps"]
   ```
3. the directories your settings list, in `settings.toml` of MDBridge's settings directory
   (`~/.config/mdbridge` on Linux, or `$XDG_CONFIG_HOME/mdbridge`; `%APPDATA%\MDBridge` on Windows),
   relative to that directory (or absolute, or starting with `~`):
   ```toml
   [user_steps]
   dirs = ["~/lab/steps"]
   ```
4. your user directory, `steps/` in MDBridge's settings directory (`~/.config/mdbridge/steps`).

A project without a file (not saved yet) has only 3 and 4. A directory named twice keeps its first
place. So a project and its steps travel together: copy the project directory with its `steps/` and
the steps come along. A step type defined in more than one of these places is taken from the first
one, and a warning names every file that defines it. A file with an error (it cannot be read or is
larger than 4 MiB, a syntax error, a missing declaration, the name of a built-in step type) is left
out with its error; the other files load as usual (a step type named twice in one file: that step
only). A file that declares no step type is a warning, and so is a listed directory that does not
exist; the project's `steps/` and the user directory may be missing.

RNAdo's menu *User step types…* lists every directory with where it comes from, every file found
there, the step types each gave and its errors and warnings (all of them and the file's SHA-256 in
the tooltip), with *Reload*. The `workflow` commands print the same problems as `error:` /
`warning:` lines on stderr: `workflow tools` loads your own step types (3 and 4), `check`, `write`,
`run` and `generate` also those of the project given with `-p`.

Each open project has its own step types: two projects that both have a step type `my-step` each see
their own, and closing a project (or opening another) drops its step types. *Save as* into another
directory loads the steps of the new place (its `steps/`).

## What a file contains

A file returns one table: the step, or several steps under `steps = {...}`.

```lua
return {
  api = 1,            -- the Lua API version the file is written for (this MDBridge: 1)
  version = "1.0",    -- the file's own version
  name = "my-step", label = "My step", category = "Analysis", tag = "mine",
  description = "What it does. More text for the tooltip.",
  inputs = {{name = "structure", label = "Structure", kinds = {"pdb"}}},
  outputs = {{name = "out", label = "Model", kind = "pdb"}},
  sections = {{key = "main", title = "Settings", options = {
    {key = "n", label = "Count", kind = "int", default = 1, minimum = 0}}}},
  check = function(s, ctx) ... end,          -- a list of mdb.issue(level, message, keys)
  output_values = function(s, ctx) ... end,  -- {port = mdb.port(paths, kind, data)}
  generate = function(s, ctx) ... end,       -- a list of mdb.file(name, content, role, description)
  describe = function(s) ... end,            -- the text on the planner's box
  resources = function(s) ... end,           -- program ids for the citation table
}
```

- `name` is the key project files store (`tool = "my-step"`); it must not be a built-in step's name.
- `category` is one of the planner's categories (*Structure building*, *Simulation*, *Analysis*, ...);
  any other goes under *Other*.
- The settings (`sections`, each with `options`) have the fields of the built-in step types: `key`,
  `label`, `kind` (`bool`, `choice`, `radio`, `int`, `float`, `text`, `multiline`, `file`),
  `default`, `tooltip`, `choices`, `minimum`, `maximum`, `step`, `digits`, `optional`, `placeholder`,
  `unit`, `requires`; a section with `["repeat"] = true` is a list of records. `path_settings` names
  the settings that hold paths relative to the project file. `requires` is a table of settings that must
  all hold (`true`: set, `false`: not set, a list: one of its values, anything else: that value); its key
  `mdb.ANY` holds alternatives, of which one must hold: `requires = {kind = "md", [mdb.ANY] =
  {{restart = {"auto", "new"}}, {ramp = true}}}` (the wizard greys the option out otherwise).
- `s` is the step's settings, checked and filled in with the defaults; `ctx` is the planner's context:
  `ctx.name(tag, ext)` / `ctx.own(tag, ext)` (file names in the step's directory), `ctx.has(port)`,
  `ctx.inp(port)` / `ctx.inps(port)` (input paths as seen from the step's directory), `ctx.data(port)`,
  `ctx.rel(path)`, `ctx.existing(port)` (a handle to an input file for `mdb.read_text` and
  `mdb.chem`), `ctx.existing_path(path)` (a handle to a regular file inside the plan directory, else
  nil), `ctx.path_kind(key)` (`"file"`, `"directory"` or `"missing"` for a setting of kind file),
  `ctx.consumers([port])` (the steps the step's outputs, or output `port`, feed: each a table
  `{node_id, label, tool, input, output, settings}` with the step's settings filled in, so a step can
  prepare its output for what reads it; none in the stand-alone wizard),
  `ctx.cluster_mode` (the plan's scripts call no MDBridge, [cluster-mode.md](cluster-mode.md)) and
  `ctx.ambertools_here` (in cluster mode: AmberTools was found on this machine, so MDBridge's commands
  that read its files run when the plan is written).
- `mdb.text` writes numbers and quotes text the way the built-in steps do (`mdb.text.format("d", n)`,
  `shell_quote`, `script_header` ...); see `src/workflow/lua/include/mdbridge/workflow/lua/api.hpp`
  for the whole API. A script the step marks `run-separate` (run on a cluster, say) gets its header with
  `mdb.text.script_header(title, ctx, s, script, notes, true)`: its conda lines then run only when MDBridge runs
  it here (`MDATK_LOCAL`), unless the settings' `conda_separate` is true (`mdb.text.env_lines(s, true)` alike).
  Its main script waits for it as the built-in MD steps' do with `mdb.require("md_common")`
  (`separate_check`, `skip_when_done`, `waiting_file`, `waiting_done`): it exits with status 75, or exits 0
  leaving `<script>.waiting`, until the separate script has finished, and MDBridge reports the step as waiting.
- A script that runs MDBridge's own commands, as the built-in Amber steps do (`"$MDBRIDGE" pdb prep`,
  `amber cp-lib`, `amber tip4p2005`, `workflow restraints --pairs`), starts with the lines of
  `mdb.text.mdbridge_lines(ctx)`, and the plan summary then names the MDBridge it starts. The helix
  restraints' pairs file is `mdb.restraints.pairs_file(pairs, s, source)` (the pairs of
  `mdb.restraints.pairs`, the window and `res_offset` of the settings `s`); `mdb.chem.is_water(name)`
  says whether `pdb prep` removes a residue name as water. `mdb.helper(name, ...)` still embeds
  MDATK's helper scripts (`helix`, `prep`, `cp-lib`, `tip4p2005`, `convert`, `posre`) for steps that
  want a Python text.

## What a step may do

A step only *plans*: it returns the files to write, and the plan writes them into the step's directory
(`NN_<tag>/`) of the plan directory; running the scripts is up to you. User steps run in a sandbox, so a
project from someone else cannot harm your files by being opened:

- no `io`, `os`, `package` or `debug`: a step cannot open files, start programs, read the clock or
  the environment;
- the files it writes stay in its step directory, and the paths it passes on are inside the plan directory
  or its own inputs;
- it reads only its own inputs (`ctx.existing`) and files inside the plan directory
  (`ctx.existing_path`);
- each call has a time and memory budget (`the generator ran out of time` / `memory`);
- it cannot take a built-in step's name.

A project counts as opened from another place when the absolute path of its project file changes:
it was copied, moved, downloaded, cloned or opened on another machine. When such a project names files
outside its directory (a hand-picked input, a file setting, a file a built-in step passes on, the plan
directory itself), RNAdo asks before any user step sees them: one question names every such path
with the places that use it (*Use them as written* or *Choose for each…*), then for each path *Use as
written* or *Choose another location…* (a new location is one undo step, stored relative when it is
inside the project directory). The `workflow` commands print `warning: <path> is outside the project
directory ...` for each such path whenever the project has user steps.

The step log of `workflow write` records each user step the plan uses with its file and the file's
SHA-256, so a run can be reproduced elsewhere.
