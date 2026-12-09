# Installing MDBridge and running its scripts

This page says how to install MDBridge, which programs of other projects each part of it needs, where
the scripts of a plan run and how they find those programs, and what their error messages mean. Building
MDBridge from source is [BUILDING.md](BUILDING.md); running a plan's scripts on a cluster without MDBridge
is [cluster-mode.md](cluster-mode.md).

## Downloads

MDBridge is one download per platform and needs no Python, conda or system packages of its own. Each
build of the repository's CI is attached to its run; from version 0.1 on, tagged versions (`v*`) are
published as GitHub releases.

**Linux** (x86-64; glibc 2.34 or newer: RHEL / Rocky / Alma 9, Ubuntu 22.04 or newer): download
`MDBridge-<version>-x86_64.AppImage`, then

```bash
chmod +x MDBridge-0.1.0-x86_64.AppImage
./MDBridge-0.1.0-x86_64.AppImage                          # RNAdo, the main window
./MDBridge-0.1.0-x86_64.AppImage project.mdatk.toml       # ... with a project
./MDBridge-0.1.0-x86_64.AppImage gui --analysis project.mdatk.toml  # the analysis window alone
./MDBridge-0.1.0-x86_64.AppImage --help                   # the command line (any mdbridge command)
```

With no argument, or a project file alone, the AppImage starts RNAdo, MDBridge's main window (`mdbridge
gui`): the workflow planner, from which *Analysis…* (or *Analyse…* on a step's trajectory) opens the
analysis window on the same project. A project that holds analysis settings only (an analysis without a
plan, or a run's `MDATK_params_log.toml`) opens the analysis window with RNAdo. `gui --analysis` starts
the analysis window alone, `rnado` RNAdo as `gui` does (`rnado ACTION ...`: the workflow commands); with anything else
the AppImage is the `mdbridge` command line. The scripts of a plan written from the AppImage
call it by its path; scripts written by another build (on Windows, say) call `mdbridge` from `PATH`
([below](#how-the-scripts-find-the-programs)). A link named `mdbridge` on your `PATH` serves both, and you:

```bash
mkdir -p ~/.local/bin
ln -s ~/Apps/MDBridge-0.1.0-x86_64.AppImage ~/.local/bin/mdbridge
mdbridge --version          # mdbridge 0.1.0 (reads MDATK 0.0.4.1 project files)
```

A link named `mdbridge-gui` starts RNAdo whatever its arguments; other links (`rnado` among them since
milestone 9 D15) work as the AppImage itself. The
AppImage uses the desktop libraries of the machine it runs on and brings its own copy only of those the
machine lacks, so it also starts on a server or cluster node without a desktop (BUILDING.md,
[AppImage](BUILDING.md#appimage)). An AppImage mounts itself with FUSE; on a machine without FUSE (some
containers and cluster nodes) the AppImage runtime can run it extracted instead (see the AppImage
project's documentation).

**Windows 10 / 11** (64-bit): run `MDBridge-<version>-windows-x64-setup.exe` (per user, no administrator
rights needed; the Start-menu entry *MDBridge*, an optional desktop shortcut, and an optional *Add the
mdbridge command line program to PATH*), or unzip `MDBridge-<version>-windows-x64.zip` anywhere. The
programs are `mdbridge-gui.exe` (RNAdo, the main window; `mdbridge-gui.exe --analysis` the analysis
window alone) and `mdbridge.exe` (the command line). Installing over an older MDBridge removes what it
had and this version has not: the Start-menu entries *RNAdo* and *MDBridge analysis window*, RNAdo's
desktop shortcut and `rnado-gui.exe` (one launcher since milestone 9 D15). The scripts a plan writes are bash scripts for Linux: MDBridge on Windows writes
them but does not run them (see [Windows](#windows-wsl-or-a-linux-machine)).

**macOS** is not supported.

**From source** on Linux or Windows: [BUILDING.md](BUILDING.md).

## What you install yourself

MDBridge analyses trajectories, draws figures and videos, cleans PDB files, builds helices, fits maps
and writes workflow scripts without any other program. Two things need programs of other projects:

- **Trajectory cleaning** (*Run cleaning now*, `mdbridge clean`, `render` with cleaning on) runs
  cpptraj from [AmberTools](https://ambermd.org/AmberTools.php). MDBridge finds it as MDATK does: the
  cleaning options' *cpptraj* path, else `cpptraj` on `PATH`, else `$AMBERHOME/bin/cpptraj`, else a
  conda environment that has `bin/cpptraj` (`mdbridge list` prints those it finds). With a *Conda
  environment* in the cleaning options (`--conda-env AmberTools26` on the command line) every cpptraj
  call runs through `conda run`. Everything else works without cpptraj, e.g. on trajectories that are
  already cleaned.
- **The workflow scripts** run the programs of their steps (table below) on the machine where you run
  them. MDBridge writes the scripts; it installs none of these programs.

| Step type (`mdbridge workflow tools`) | Programs the script runs | MDBridge in the script (default mode) |
|---|---|---|
| `structure-builder` | none with the step's *Python* `python3` (the default) or empty; any other interpreter runs MDATK's builder instead (`<python> -m mdatk build`, MDATK importable) | `build helix`, `build mutate` or `build fit` |
| `amber-build` | AmberTools: `tleap`, `parmed` (and `ambpdb` for the two-pass L-RNA build); AmberTools' data files (`$AMBERHOME/dat/leap`) | `pdb prep`, `pdb clean` (L-RNA names), `amber cp-lib` (the CP library, on by default), `amber tip4p2005` (TIP4P/2005 water) |
| `amber-restraints` | none | `workflow restraints` |
| `amber-md` | `pmemd.cuda`, `pmemd` or `pmemd.MPI` (the step's *Engine*), `cpptraj` | none |
| `gromacs` | `gmx` (the step's *gmx*); for *convert* = `parmed` a `python3` that imports ParmEd (it runs the step's `convert.py`, and `posre.py` for position restraints); for `acpype` the `acpype` program | none |
| `restraint-dicts` | `acedrg` (CCP4) or `phenix.elbow` (Phenix) | `dict finish` |
| `phenix-rsr` | Phenix (`phenix.real_space_refine`) | none |
| `coot-rsr` | Coot | none |
| `farfar2`, `farfar2-models` | Rosetta (`rna_denovo`; `rna_cluster`, `extract_pdbs`), `x3dna-dssr` | none |
| `simrna` | SimRNA (`SimRNA`, `clustering`, `SimRNA_trafl2pdbs`, its `data` directory) | none |
| `rnamake` | RNAMake | none |
| `vmd` | `vmd`, `ffmpeg` | none |

The Amber preparation scripts need no Python of their own: the helpers MDATK writes as Python texts for
them are MDBridge commands (docs/DIFFERENCES.md, WG-28 and WG-29). AmberTools' `parmed` is a Python
program of AmberTools'. The GROMACS conversion and its position restraints stay Python (`convert.py`,
`posre.py`, which need ParmEd), and run where `mdrun` runs.

## How the scripts find the programs

Every script starts in its own directory (`cd "$(dirname "$0")"`) and, except the parallel runs of
FARFAR2 and SimRNA, stops at the first failure (`set -eo pipefail`). Programs are found as follows.

- **The step's *Environment* options.** Every step type that writes a script has *Conda environment*
  (`conda_env`: the script runs `eval "$(conda shell.bash hook)"` and `conda activate <name>` first) and
  *Setup commands* (`env_setup`: shell lines run before any program, e.g. `module load ...` on a cluster
  or `source /opt/amber26/amber.sh` on a workstation). Leave both empty when the programs are already on
  `PATH`; the plan checks then say so (e.g. `no environment setup: pmemd and cpptraj must be on PATH when
  the script runs`).
- **`PATH`**, or the program options of the step: *exe* (FARFAR2, SimRNA, RNAMake), `cluster_exe`,
  `extract_exe`, `dssr_exe`, `coot_exe`, `vmd_exe`, `ffmpeg_exe`, `gmx` (GROMACS; `GMX` in the script),
  the *Phenix installation* (`phenix_dir`: its `phenix_env.sh` is sourced), `ccp4_setup` (sourced before
  acedrg), `simrna_dir` (default `$SIMRNA`) and `rnamake_dir` (default `$RNAMAKE`). `mdbridge workflow
  tools <step type>` lists a step type's options with their defaults.
- **`AMBERHOME`** (amber-build). The CP library and TIP4P/2005 are made from AmberTools' own files
  (`dat/leap/lib/RNA.lib`, `dat/leap/parm/parm10.dat`, `lj_1264_pol.dat`, `dat/leap/lib/tip4pewbox.off`).
  The script uses `$AMBERHOME` when it is set, else the installation of the `tleap` on `PATH`, and stops
  when there is neither or it has not the data. MDBridge bundles none of AmberTools' files. In cluster
  mode the plan check of the CP library says where they are read: on this machine when the plan is
  written (AmberTools found here), or by `mdbridge workflow continue` from the files the cluster packs.
- **`MDBRIDGE`** (structure-builder, amber-build, amber-restraints, restraint-dicts). The scripts call
  MDBridge as `"$MDBRIDGE"`. They set it, unless it is already set, to `mdbridge` on `PATH`, or, for a
  plan written by the AppImage, to that AppImage's path:

  ```bash
  # MDBridge: the AppImage that wrote this script, unless MDBRIDGE names another
  MDBRIDGE="${MDBRIDGE:-/home/me/Apps/MDBridge-0.1.0-x86_64.AppImage}"
  ```

  So a plan written by the AppImage runs on the same machine with nothing else to do; on another machine
  (or after moving the AppImage) set `MDBRIDGE` to the program there, e.g.
  `MDBRIDGE=~/Apps/MDBridge-0.1.0-x86_64.AppImage bash <script>`, or export it in the step's *Setup
  commands*. The plan summary names the program the scripts use (`MDBridge: ...`).
- **The version check** (D3; docs/DIFFERENCES.md WG-30). After setting `MDBRIDGE` the script runs
  `"$MDBRIDGE" --version` and prints the answer, so the step's log names the MDBridge that ran. When it
  is not the version that wrote the plan, the script warns on standard error and goes on (the commands of
  another version may write different files: write the plan again with the version you run). When the
  program cannot be run, the script stops before doing anything.

RNAdo and `mdbridge workflow run` start each script with `bash` and the environment MDBridge has. Started
from the desktop menu (no terminal), MDBridge first reads the environment of an interactive bash
(`~/.bashrc`), where conda and module set-ups usually are; `MDBRIDGE_SHELL_ENV=1` (or `0`) forces that on
(or off). When a script uses conda but conda is not on `PATH`, MDBridge looks for it in the usual places
(`CONDA_EXE` names the conda program to use).

## Where the scripts run

### On this machine (Linux)

With the programs of the steps installed here, RNAdo's *Run…* (or *Run step…*) writes the plan and runs
the main scripts in plan order, logging each run in the project file. On the command line:

```bash
mdbridge workflow template amber -p project.mdatk.toml   # add a template's steps to the plan
mdbridge workflow check -p project.mdatk.toml            # the plan's errors, warnings and notes
mdbridge workflow write -p project.mdatk.toml            # every step's files, the master script, the summary
mdbridge workflow run -p project.mdatk.toml              # run the main scripts, as RNAdo's Run
```

`workflow write` writes into `<output directory>/<project>_workflow` (or `-o DIR`): one directory per
step, the master script `<project>_00_plan_<time>.sh`, which runs every step's main script in order
(`bash <project>_00_plan_<time>.sh`), and the summary `<project>_00_plan_<time>.md`. Scripts marked *run
separately* (production runs meant for a cluster queue) are listed, not started.

### Windows: WSL or a Linux machine

MDBridge on Windows writes the scripts but does not run them (RNAdo's *Run* says so). Run them in WSL
(Windows Subsystem for Linux), on a Linux machine or on a cluster: copy the plan directory there (or open
it in WSL) and run `bash <script>`. The scripts that call MDBridge (table above) need the Linux MDBridge
there: the AppImage with a link named `mdbridge` on `PATH`, as above (a plan written on Windows calls
`mdbridge` from `PATH`). A file picked by a Windows path (`C:\...`) is not found by a script on Linux: the
plan check warns `a Windows path in a script for Linux / WSL` and asks to copy the file next to the plan or
give its Linux path. Alternatively, cluster mode (below) needs no MDBridge where the scripts run.

### On a cluster

**Default mode: install MDBridge on the cluster too.** The scripts of the four step types that call
MDBridge then run there as they run here. Copy the AppImage to the cluster, put a link named `mdbridge`
on `PATH` (or set `MDBRIDGE` in the step's *Setup commands*), copy the whole plan directory (the step
directories read each other's files by relative paths) and run the scripts, or submit them, there; copy
the results back when they are done. Keep the same MDBridge version on both machines, or the version check
warns. Steps without MDBridge (amber-md, gromacs, FARFAR2, ...) need only their own programs.

**Cluster mode: no MDBridge on the cluster** (D12). Tick *Cluster mode* in RNAdo's planner (or set
`cluster_mode = true` under `[workflow]` in the project file) and write the plan again. No script then
calls MDBridge; MDBridge's part of each step runs on this machine:

- **A, when the plan is written**, when everything the command reads exists here then (a file you picked,
  a file the plan writes, the result of an earlier such command, AmberTools' files when `AMBERHOME` or
  `tleap` finds them here). The script keeps the command as a comment and checks with `sha256sum` that its
  input and result are still the ones of write time.
- **D, at a stop**, when the command needs a file only the cluster makes (e.g. the topology the Amber
  build writes, which the helix restraints read; or AmberTools' files when this machine has no
  AmberTools). The step then runs in stages: the cluster stage ends by packing a *return* tarball with a
  SHA-256 list of its files; on this machine `mdbridge workflow continue <tarball>` (RNAdo: *Continue…*)
  checks and unpacks it, runs MDBridge's part and packs an *upload* tarball; the next cluster stage
  refuses to start without the upload tarball and checks it against its list before it unpacks it.

What runs where, per step, is in the plan summary (*Where it runs (cluster mode)*), and the plan checks
say which steps stop. The master script ends at the first stop. In short:

1. Write the plan with cluster mode on, and copy the whole plan directory to the cluster.
2. On the cluster, run the master script (`bash <project>_00_plan_<time>.sh`), or the steps' scripts.
3. At a stop, copy `<project>_<NN>_stage<k>-return_<time>.tar.gz` to this machine and run
   `mdbridge workflow continue <project>_<NN>_stage<k>-return_<time>.tar.gz` there. It finds the plan
   directory above the tarball or the current directory, or give it with `-o <plan directory>` or
   `-p <project file>`.
4. Copy the `<project>_<NN>_stage<k+1>-upload_<time>.tar.gz` it writes into the step's directory on the
   cluster and run the next stage's script (`<step script>-stage<k+1>_<time>.sh`); `continue` prints the
   exact names. Then run the later steps' scripts by hand.

Each stop costs a queue wait and two copies. Installing AmberTools on the machine with MDBridge removes
the stops of the Amber build (its AmberTools files are then read when the plan is written), so only the
MD steps, which never need MDBridge, run on the cluster. On Windows the write-time part and `continue` run
inside MDBridge itself, without WSL (not yet tested on Windows). [cluster-mode.md](cluster-mode.md) has
the details: what each check compares, the tarballs' names and contents, AmberTools' files under
`<step directory>/amberhome/`, stages after the second.

## Checking a machine with real AmberTools and GROMACS

MDBridge's tests include a set that runs the generated scripts of Amber and GROMACS plans with real
AmberTools and GROMACS: the Amber chain (build, restraints, MD), the CP library with TIP4P/2005, 12-6-4,
Mg2+ pair terms reaching GROMACS, a cpptraj strip, tleap's check of the builder's helices, and cluster mode
end to end with no `mdbridge` on the scripts' `PATH`. They need a source build; how to run them (`ctest -L
md-tools` with `MDBRIDGE_TEST_AMBERHOME` and `MDBRIDGE_TEST_GMX`, and how to install the pinned AmberTools
and GROMACS from conda-forge) is in BUILDING.md, [Tests](BUILDING.md#tests).

## Troubleshooting

The scripts print `ERROR: ...` on standard error and stop (exit status 1); a `WARNING: ...` lets them go
on. The step's log (RNAdo's output log, or what `bash` printed) has the lines before it.

**Finding MDBridge and AmberTools**

| Message | What to do |
|---|---|
| `ERROR: MDBridge cannot be run ($MDBRIDGE): install it, or set MDBRIDGE to the program` (with the program's name for `$MDBRIDGE`; bash's `mdbridge: command not found` or `No such file or directory` before it) | Put a link named `mdbridge` on `PATH`, or run the script with `MDBRIDGE=/path/to/MDBridge-<version>-x86_64.AppImage`. A plan written by the AppImage names the AppImage's path at write time: on another machine set `MDBRIDGE`. Or write the plan in cluster mode. |
| `WARNING: this script was written by mdbridge 0.1.0; $MDBRIDGE is $MDBRIDGE_VERSION` (with the program and what it printed) | The MDBridge that runs is another version than the one that wrote the plan. The script goes on; to be safe, write the plan again with the version you run, or run the version that wrote it. |
| `ERROR: AmberTools not found: AMBERHOME is not set and tleap is not on PATH; set AMBERHOME or put tleap on PATH` | Set `AMBERHOME` to the AmberTools installation (the directory with `dat/leap/lib/RNA.lib`), or put its `tleap` on `PATH`, e.g. with the step's *Conda environment* or *Setup commands*. |
| `ERROR: AmberTools data not found under $AMBERHOME; set AMBERHOME` (with the directory for `$AMBERHOME`) | `AMBERHOME` (or the installation of the `tleap` on `PATH`) has no `dat/leap/lib/RNA.lib`: point `AMBERHOME` at the AmberTools installation itself. |
| `ERROR: mdbridge amber cp-lib did not write RNA_CP.lib`, `ERROR: mdbridge pdb prep did not write <file>`, ... `did not write <file>` | The command before it failed; its own message is above. Every program the scripts run is checked this way (`ERROR: tleap did not write <file>`, `ERROR: ParmEd did not write <file>`, `ERROR: pmemd (heat) did not write <file>`, `ERROR: mdrun (nvt) did not write <file>`, ...). |
| `tleap: command not found` (or another program's name) | The program is not on `PATH`: set the step's *Conda environment* or *Setup commands*, or its program option. |
| `ERROR: acedrg not found on PATH`, `ERROR: phenix.real_space_refine not found on PATH`, `ERROR: coot not found on PATH` | The same, for the steps that check their program first; for Phenix set the step's *Phenix installation*, for acedrg its CCP4 set-up. |
| `ERROR: $SIMRNA_DIR/data not found` | Set the SimRNA step's installation directory (`simrna_dir`, default `$SIMRNA`) to the directory that holds SimRNA's `data`. |
| `ERROR: the conversion needs ParmEd, which <python3> cannot import (<reason>): install it (pip install parmed) or run this script in the AmberTools environment` | The GROMACS step's `convert.py` runs with `python3` from `PATH`; give the step the AmberTools environment (*Conda environment*) or install ParmEd for that Python. |
| `ERROR: every rna_denovo run failed (see above)`, `ERROR: every SimRNA run failed (see above)` | Each failed run's log is named above it (`run $N failed - see <log>`); when only some runs failed, a warning says how many and the step goes on with fewer models. |

**Running scripts from MDBridge**

| Message | What to do |
|---|---|
| `The generated scripts are bash scripts for Linux; MDBridge on Windows writes them but cannot run them. ...` | See [Windows](#windows-wsl-or-a-linux-machine). |
| `bash was not found on PATH; the generated scripts need bash (Linux, a cluster or WSL)` | Install bash, or run the scripts elsewhere. |
| `WARNING: MDBridge was started without a terminal, and the environment of an interactive shell (~/.bashrc) could not be read (...)` | Programs set up in `~/.bashrc` may be missing: put their set-up into the step's *Setup commands*, or start MDBridge from a terminal. |
| `WARNING: the script uses conda, but conda is not on PATH here ...` | Set `CONDA_EXE` to the conda program, or start MDBridge from a terminal where conda works. |
| `<input>: a Windows path in a script for Linux / WSL: <path>; copy the file next to the plan or give its Linux path` (plan check) | As it says: the script runs on Linux, where the Windows path names no file. |

**Cluster mode**

| Message | What to do |
|---|---|
| `the CP library and parameters are generated from AmberTools' RNA.lib and parm10.dat on this machine by 'mdbridge workflow continue' (cluster mode; AmberTools not found here: ...)` (plan check) | This machine has no AmberTools, so the Amber build stops once for `continue`. To avoid the stop, set `AMBERHOME` or put `tleap` on `PATH` before writing the plan; the check then says `... on this machine when the plan is written (cluster mode; AmberTools found here)`. |
| `ERROR: the input changed since the plan was written: write the plan again (<path>)` | A file MDBridge read when the plan was written differs on the cluster; write the plan again and copy it again. |
| `ERROR: <file>, written with the plan, is missing or changed: write the plan again` | A result MDBridge wrote with the plan did not reach the cluster unchanged; copy the plan directory again (or write it again). |
| `WARNING: AmberTools' files under $AMBERHOME are not the ones MDBridge read when the plan was written` | The cluster has another AmberTools than this machine; allowed, but the CP library was made from this machine's files. |
| `ERROR: <upload tarball> is not in <directory>: run 'mdbridge workflow continue <return tarball>' on the machine with MDBridge and copy the upload tarball it writes here` | A later stage was started before its upload tarball was copied into the step's directory. |
| `ERROR: <upload tarball> does not match its SHA-256 list: copy it again` | The copy is incomplete or changed. |
| `error: no plan directory with <step directory>/<project>_<NN>_stages_<time>.json found above the tarball or the current directory: give the plan directory` (`workflow continue`) | Run `continue` inside the plan directory, or give it with `-o <plan directory>` or `-p <project file>`. |
| `error: <tarball>: <file> does not match its SHA-256 list (copied incompletely or changed): copy it again`, `error: <tarball>: the archive ends early (not a tar archive, or damaged)` | Copy the return tarball again (in binary mode). |
| `error: <tarball> is not the return tarball of a cluster stage (no <project>_<NN>_stage<k>-return SHA-256 list in it)`, `error: <tarball> is not <name>, which this plan's step expects (another plan or stamp?)` | Give `continue` the `...-return_...` tarball of this plan's step (not an upload tarball, not one of an older plan). |

**Trajectory cleaning**

| Message | What to do |
|---|---|
| `cpptraj ('cpptraj') was not found on PATH. Install AmberTools or set the cpptraj path in the cleaning options.` | Install AmberTools, set the cleaning options' *cpptraj* path or *Conda environment*, or set `AMBERHOME`. |
| `conda environment '<name>' not found or has no cpptraj, and no conda/mamba executable is available to activate it` | Check the environment's name (`mdbridge list` prints the environments with cpptraj it finds), or give its path. |
