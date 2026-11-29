# User step types

The Project Planner's step types (Amber build, Amber MD, VMD, ...) are small Lua programs that
MDBridge compiles in. You can add your own: a `.lua` file that declares a step type appears in the
planner's *Add step* list beside the built-in ones, and the plan writes its files like any other
step's. This page says where such files go, what they contain and what they may do. A complete
example is [`docs/user-steps/example-rmsd.lua`](user-steps/example-rmsd.lua) (an RMSD analysis with
cpptraj); MDBridge's tests load it and write a plan with it.

## Where MDBridge looks

Every `*.lua` file directly in these folders is read when a project opens (no subfolders, in the
order of the file names), in this order of precedence:

1. the project's own `steps/` folder, beside the project file;
2. the folders the project lists, relative to the project file:
   ```toml
   [workflow]
   user_step_folders = ["../shared-steps", "/opt/lab/steps"]
   ```
3. the folders your settings list, in `settings.toml` of MDBridge's settings folder
   (`~/.config/mdbridge` on Linux, or `$XDG_CONFIG_HOME/mdbridge`; `%APPDATA%\MDBridge` on Windows),
   relative to that folder:
   ```toml
   [user_steps]
   folders = ["~/lab/steps"]
   ```
4. your user folder, `steps/` in MDBridge's settings folder (`~/.config/mdbridge/steps`).

So a project and its steps travel together: copy the project folder with its `steps/` and the steps
come along. A step type defined in more than one of these places is taken from the first one, and a
warning names every file that defines it. A file with an error (a syntax error, a missing
declaration, the name of a built-in step type) is left out with its error; the other files load as
usual. *User step types* in the settings lists every folder, every file found there, the step types
each gave and its errors; the `workflow` commands print the same problems as `error:` / `warning:`
lines.

Each open project has its own step types: two projects that both have a step type `my-step` each see
their own, and closing a project drops its step types.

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
  the settings that hold paths relative to the project file.
- `s` is the step's settings, checked and filled in with the defaults; `ctx` is the planner's context:
  `ctx.name(tag, ext)` / `ctx.own(tag, ext)` (file names in the step's folder), `ctx.has(port)`,
  `ctx.inp(port)` / `ctx.inps(port)` (input paths as seen from the step's folder), `ctx.data(port)`,
  `ctx.rel(path)`, `ctx.existing(port)` (a handle to an input file for `mdb.read_text` and
  `mdb.chem`), `ctx.path_kind(key)` (`"file"`, `"folder"` or `"missing"` for a setting of kind file).
- `mdb.text` writes numbers and quotes text the way the built-in steps do (`mdb.text.format("d", n)`,
  `shell_quote`, `script_header` ...); see `src/workflow/lua/include/mdbridge/workflow/lua/api.hpp`
  for the whole API.

## What a step may do

A step only *plans*: it returns the files to write, and the plan writes them into the step's folder
(`NN_<tag>/`) of the plan folder; running the scripts is up to you. User steps run in a sandbox, so a
project from someone else cannot harm your files by being opened:

- no `io`, `os`, `package` or `debug`: a step cannot open files, start programs, read the clock or
  the environment;
- the files it writes stay in its step folder, and the paths it passes on are inside the plan folder
  or its own inputs;
- it reads only its own inputs (`ctx.existing`) and files inside the plan folder;
- each call has a time and memory budget (`the generator ran out of time` / `memory`);
- it cannot take a built-in step's name.

When a project opened from another place (copied, downloaded, cloned) names files outside its
folder (a hand-picked input, a file setting, the plan folder), MDBridge names each such path and lets
you use it as written or choose another location before the plan's steps see it; the `workflow`
commands print a warning line for each.

The step log of `workflow write` records each user step the plan uses with its file and the file's
SHA-256, so a run can be reproduced elsewhere.
