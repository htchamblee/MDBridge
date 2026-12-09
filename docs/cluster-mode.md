# Cluster mode: plans whose scripts run where MDBridge is not installed

By default the scripts of a plan run MDBridge's own commands (`"$MDBRIDGE" pdb prep`, `amber cp-lib`,
`workflow restraints`, `dict finish`, `build ...`), so `mdbridge` must be installed on the machine that
runs them. Each such script logs the MDBridge it runs (`mdbridge --version`) and warns when it is not
the version that wrote the plan; it stops with `ERROR: MDBridge cannot be run` when there is none
([installing.md](installing.md) says how the scripts find MDBridge and the other programs, and how to run
them in the default mode).

**Cluster mode** is for clusters without MDBridge. Turn it on with *Cluster mode* in the planner's
naming bar (RNAdo), or in the project file:

```toml
[workflow]
cluster_mode = true
```

No script then calls MDBridge. Its part of each step runs on the machine where MDBridge is installed,
in one of two ways. The plan summary (`<project>_00_plan_<stamp>.md`, section *Where it runs (cluster
mode)* of each step) and the plan checks say which.

## When the plan is written (no stop)

When everything an MDBridge command reads already exists while the plan is written (a PDB you picked,
a file the plan itself writes, an upstream result already on this machine, AmberTools' files when
`AMBERHOME` is set or `tleap` is on PATH here), MDBridge runs it right then and writes its result into
the step directory. The script keeps the command as a comment and checks with `sha256sum` that:

- its input, if the file is on the cluster too, is the one the result was made from; otherwise it
  stops with `ERROR: the input changed since the plan was written: write the plan again`;
- the result written with the plan is there and unchanged.

Copy the whole plan directory to the cluster after writing the plan.

## Stops (when the cluster makes the input)

When a command needs a file only the cluster makes (for example the topology an amber-build step
writes, which amber-restraints reads, or AmberTools' files when this machine has no AmberTools), the
step runs in stages:

1. On the cluster, `bash <step script>.sh` (stage 1). It ends by packing what MDBridge needs into
   `<project>_<NN>_stage1-return_<stamp>.tar.gz` with a SHA-256 list, and prints what to do next.
2. Copy that tarball to the machine with MDBridge and run
   `mdbridge workflow continue <tarball>` (RNAdo: menu > *Continue…*). It checks every file against
   the list, unpacks it into the plan directory (found above the tarball or the current directory, or
   given with `-o <plan directory>` / `-p <project file>`), runs MDBridge's part and writes
   `<project>_<NN>_stage2-upload_<stamp>.tar.gz` into the step directory.
3. Copy the upload tarball into the step's directory on the cluster and run
   `bash <step script>-stage2_<stamp>.sh`. It refuses to start without the tarball, checks it against
   its list and unpacks it before it goes on.

A step can stop more than once (stage 3, 4 ...). AmberTools' files go into the return tarball under
`<step directory>/amberhome/` with their `$AMBERHOME`-relative paths; MDBridge bundles none of them.

The master script `<project>_00_plan_<stamp>.sh` runs the steps up to the first stage of the first step
that stops and ends there; run the later stages and steps by hand. Each stop costs a queue wait and two
copies: install AmberTools on the machine with MDBridge to avoid the stops of the Amber build (its
AmberTools files are then read when the plan is written), and only the MD steps, which never need
MDBridge, run on the cluster.

## MD steps with a separately run script (both modes)

The Amber MD and GROMACS steps never call MDBridge, so cluster mode leaves their scripts as they are. A step
whose stages run partly in its separate script (*Separate production script*, a stage's *Run in the separate
script*) writes a main script that runs the stages before the separate ones, then stops with exit status 75
(*WAITING*, naming the script to run) until the separate script has finished; run that script (`bash
<project>_<NN>_amber-prod_<stamp>.sh`, on the cluster or here), then the main script again for the rest of the
step. With *While the separate script has not finished: Exit 0 + .waiting file* the main script exits 0 and
leaves `<main script>.waiting` instead, so a batch chain (`sbatch --dependency=afterok`) is not cancelled. The
master script stops after a waiting step either way, as it stops at a cluster-mode stop: the steps after it are
run by hand. The separate script activates the step's conda environment only when MDBridge runs it here
(`MDATK_LOCAL=1`); a cluster job skips those lines unless *Conda in the separate script on a cluster too* is
ticked, and *Setup commands* (`module load ...`) run everywhere. `mdbridge workflow run --include-separate`
(RNAdo: *Also run the scripts marked 'run separately' here*) runs the separate scripts here, each after its
step's main script, which then runs again.
