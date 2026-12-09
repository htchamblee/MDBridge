"""What MDATK 0.1.4.1's cluster profiles (mdatk/clusters.py) and its `cluster` commands do, for MDBridge's port
(src/workflow/clusters.cpp, src/app/commands/cluster_commands.cpp; milestone 9 C1).

    python3 -I -B tests/parity/make_cluster_cases.py MDATK_0141_CHECKOUT OUT_DIR

MDATK_0141_CHECKOUT is MDATK at version 0.1.4.1 (the commit regenerate_all.py names, MDATK_0141_COMMIT); nothing
is written into it. Standard library only besides MDATK (its cluster module needs nothing else). Writes
OUT_DIR/cluster_cases.json:

* ``logs``      run logs (pmemd.cuda .out files, the OpenMM step's logs, NAMD logs; synthetic, in the formats of
                MDATK's own tests) and what parse_out reads from each (gpu, atoms, dt, s_per_ns, engine; None for
                a log that gives no speed); ``when`` and ``source`` as parse_out gives them for the log written
                into <DIR> (the generator's folder, written so in the record) with the modification time MTIME
* ``files``     profiles files as a user may have edited them: whether they can be read (the profiles window's
                read_profiles), what load_profiles gives, and the text save_profiles writes for those profiles
* ``save``      profiles made in code and the text save_profiles writes
* ``speed``, ``estimate``, ``queue_for``, ``hms``, ``time_line``, ``without_time``, ``module_lines``,
  ``header_module_lines``, ``atoms_in``: the functions on inputs, with their results
* ``cli``       sequences of `mdatk cluster ...` commands on a config folder and run folders: each command's
                arguments (paths under <DIR>), standard output and error, exit status and the profiles file after
                it (None: none)

MDBridge's departures (docs/DIFFERENCES.md) are applied here, as the improvements_*.py of the other generators
apply theirs, so the record holds what MDBridge does: CL-06 (`cluster list` / `learn` on a profiles file that
cannot be read stop with "error: cannot read the cluster profiles <path>: <reason>" instead of reporting no
profiles), CL-07 (the speed lines name every engine, not only OpenMM), CL-04 (folders searched in name order).
The record's cases need no other.
"""

from __future__ import annotations

import contextlib
import dataclasses
import io
import json
import os
import sys
import tempfile

if len(sys.argv) != 3:
    sys.exit("usage: python3 -I -B tests/parity/make_cluster_cases.py MDATK_0141 OUT_DIR")
MDATK, OUT = (os.path.abspath(a) for a in sys.argv[1:3])
sys.dont_write_bytecode = True
sys.path.insert(0, MDATK)

import mdatk  # noqa: E402
from mdatk import clusters, tomlio  # noqa: E402
from mdatk import cli  # noqa: E402

if mdatk.__version__ != "0.1.4.1":
    sys.exit(f"{MDATK} is MDATK {mdatk.__version__}, not 0.1.4.1")

MTIME = 1794830400  # 2026-11-16 12:00 UTC: the same local date wherever the offset is under 12 h


# ---------------------------------------------------------------------------------------------- MDBridge's fixes
def _engine(b):  # CL-07: ENGINE_LABELS for every engine (MDATK 0.1.4.1 named OpenMM's alone)
    return f" ({clusters.ENGINE_LABELS[b.engine]})" if b.engine in clusters.ENGINE_LABELS else ""


def _readable():  # CL-06: what the profiles window's read_profiles reports, for the commands too
    target = clusters.profiles_path()
    if not os.path.exists(target):
        return ""
    try:
        data = tomlio.load(target)
        if not isinstance(data.get("profile", []), list):
            raise ValueError("its 'profile' is not a list of tables ([[profile]])")
    except (OSError, TypeError, ValueError) as exc:
        return str(exc) or type(exc).__name__
    return ""


def _check_readable():
    if _readable():
        raise ValueError(f"cannot read the cluster profiles {clusters.profiles_path()}: {_readable()}")


def cmd_cluster_list(args) -> int:
    _check_readable()
    profiles = clusters.load_profiles()
    if not profiles:
        print(f"no cluster profiles yet ({clusters.profiles_path()}): RNAdo menu > Cluster profiles…")
        return 0
    for p in profiles:
        queues = ", ".join(f"{q.name} (≤ {q.max_hours:g} h)" for q in sorted(p.queues, key=lambda q: q.max_hours))
        print(f"{p.name}: GPU {p.gpu or 'any'}, queues {queues}, cushion {p.cushion:g}%, "
              f"{len(p.speeds())} run speed(s) on its GPU ({len(p.benchmarks)} in all)")
        if args.verbose:
            for b in p.benchmarks:
                print(f"    {b.when}  {b.gpu}{_engine(b)}  {b.atoms:,} atoms  dt {b.dt:g}  {b.s_per_ns:g} s/ns  {b.source}")
    return 0


def cmd_cluster_learn(args) -> int:
    _check_readable()
    profiles = clusters.load_profiles()
    profile = clusters.find(args.profile, profiles)
    if profile is None:
        raise ValueError(f"no cluster profile {args.profile!r} (there are: "
                         f"{', '.join(p.name for p in profiles) or 'none'})")
    new = clusters.learn(profile, args.paths)
    clusters.save_profiles(profiles)
    for b in new:
        print(f"{b.gpu}{_engine(b)}  {b.atoms:,} atoms  dt {b.dt:g}  {b.s_per_ns:g} s/ns  {b.source}")
    print(f"{len(new)} run speed(s) added to {profile.name} ({len(profile.speeds())} on its GPU)")
    return 0


cli.cmd_cluster_list = cmd_cluster_list
cli.cmd_cluster_learn = cmd_cluster_learn

_walk = os.walk


def _sorted_walk(top, *args, **kwargs):  # CL-04: the folders in name order too (os.walk: the file system's order)
    for root, dirs, files in _walk(top, *args, **kwargs):
        dirs.sort()
        yield root, dirs, files


clusters.os.walk = _sorted_walk


# ---------------------------------------------------------------------------------------------- run logs
def pmemd_out(gpu="NVIDIA A100-SXM4-40GB", natom=50000, dt=0.004, s_per_ns=160.0, finished=True, before=""):
    """tests/test_cluster_profiles.py pmemd_out, with an optional echoed input before the report."""
    text = [" Amber 24 PMEMD", "|------------------- GPU DEVICE INFO --------------------",
            f"|                         CUDA Device Name: {gpu}" if gpu else "",
            "", f" NATOM  = {natom:8d} NTYPES =      18 NBONH =   47000 MBONA  =    2400",
            "Molecular dynamics:", "     nstlim  =   5000000, nscm    =      1000, nrespa  =         1",
            f"     t       =   0.00000, dt      =   {dt:.5f}, vlimit  =  -1.00000", "",
            "|     Average timings for last    5000 steps:",
            "|         Elapsed(s) =      10.00 Per Step(ms) =       2.00",
            "|             ns/day =      99.00   seconds/ns =     999.00"]
    if finished:
        text += ["|     Average timings for all steps:",
                 "|         Elapsed(s) =    3200.00 Per Step(ms) =       0.64",
                 f"|             ns/day =     540.00   seconds/ns =     {s_per_ns:.2f}",
                 "|  Final Performance Info:"]
    return before + "\n".join(text) + "\n"


def openmm_log(platform="CUDA", device="NVIDIA A100-SXM4-40GB", atoms=50000, dt=0.004, s_per_ns=120.0, finished=True,
               system=None, parts=1):
    """tests/test_openmm_md.py openmm_log and test_openmm_implicit.py gpu_log: a log of the OpenMM step's run."""
    lines = ["MDATK-OpenMM MDATK 0.1.4 run prod-001: Production", "MDATK-OpenMM openmm: 8.3.1"]
    if system:
        lines.append(f"MDATK-OpenMM system: {system}")
    lines += [f"MDATK-OpenMM atoms: {atoms}", f"MDATK-OpenMM platform: {platform}", f"MDATK-OpenMM device: {device}",
              "MDATK-OpenMM precision: mixed", f"MDATK-OpenMM dt_ps: {dt:g}", "MDATK-OpenMM steps: 500000"]
    for k in range(parts):  # a run continued from a checkpoint logs each part's speed
        rate = s_per_ns * (k + 1)
        lines.append(f"MDATK-OpenMM speed: {86400 / rate:.3f} ns/day = {rate:.2f} s/ns (500000 steps in 240.0 s)")
    if finished:
        lines.append("MDATK-OpenMM: run finished")
    return "\n".join(lines) + "\n"


def namd_log(gpu="NVIDIA A100-SXM4-40GB", atoms=52000, timestep=4, steps=250000, days_per_ns=0.0125, minimize=False,
             finished=True, bench=True):
    """tests/test_cluster_namd.py namd_log: a NAMD 3.0 log."""
    lines = ["Charm++: standalone mode (not using charmrun)",
             "Info: NAMD 3.0.1 for Linux-x86_64-multicore-CUDA",
             f"Pe 0 physical rank 0 binding to CUDA device 0 on gpu123: '{gpu}'  Mem: 40326MB  Rev: 8.0  PCI: 0:7:0"
             if gpu else "Info: Running on 8 processors, 1 nodes, 1 physical nodes.",
             f"Info: TIMESTEP               {timestep}",
             f"Info: {atoms} ATOMS",
             f"TCL: {'Minimizing' if minimize else 'Running'} for {steps} steps"]
    if bench:
        lines.append(f"Info: Benchmark time: 8 CPUs 0.00415 s/step {days_per_ns} days/ns 2048.5 MB memory")
    if finished:
        lines.append("WallClock: 1190.2  CPUTime: 1180.0  Memory: 2048.5 MB")
    return "\n".join(lines) + "\n"


AMBER_GB = "Amber topology (OL3 + CP), generalized Born implicit solvent (GBn2, saltcon 0.1 M)"
AMOEBA = "AMOEBA (amoeba2018.xml, AMOEBA03 water)"
AMOEBA_GK = "AMOEBA (amoeba2018_gk.xml), generalized Kirkwood implicit solvent"

LOGS = {
    "pmemd/prod.out": pmemd_out(natom=52345, s_per_ns=159.73),
    "pmemd/unfinished.out": pmemd_out(finished=False),
    "pmemd/cpu.out": pmemd_out(gpu=""),
    "pmemd/min.out": "NATOM = 100\n minimization\n",
    "pmemd/title-4fs.out": pmemd_out(before=" Here is the input file:\n\nProduction, dt=4fs with HMR\n&cntrl\n"
                                            "  imin=0, nstlim=5000000, dt=0.004,\n/\n\n"),
    "pmemd/fortran-dt.out": pmemd_out(before=" Here is the input file:\n\nProduction\n&cntrl\n"
                                             "  imin=0, nstlim=5000000, dt=4.0d-3,\n/\n\n"),
    "pmemd/comment-dt.out": pmemd_out(before=" Here is the input file:\n\nProduction\n&cntrl\n"
                                             "  imin=0, nstlim=5000000, dt = .004, ! was dt=0.002\n/\n\n"),
    "pmemd/no-run-dt.out": pmemd_out(dt=0.002).replace("     t       =   0.00000, dt      =   0.00200,",
                                                       "     dt=0.002,"),
    "pmemd/no-dt.out": pmemd_out().replace("dt      =   0.00400,", "step =   0.00400,"),
    "pmemd/h100.out": pmemd_out(gpu="NVIDIA H100 80GB HBM3", natom=210000, dt=0.002, s_per_ns=812.5),
    "pmemd/latin1-title.out": pmemd_out(before=" Here is the input file:\n\nGr\xe4ce run\n").encode("latin-1"),
    "pmemd/crlf.out": pmemd_out(natom=61000, s_per_ns=201.5).replace("\n", "\r\n"),
    "pmemd/two-runs.out": pmemd_out(s_per_ns=150.0) + pmemd_out(s_per_ns=170.0),
    "openmm/prod.out": openmm_log(),
    "openmm/unfinished.out": openmm_log(finished=False),
    "openmm/cpu.out": openmm_log(platform="CPU", device="Intel Xeon"),
    "openmm/opencl.out": openmm_log(platform="OpenCL", device="AMD Radeon PRO W7900", s_per_ns=95.5),
    "openmm/hip.out": openmm_log(platform="HIP", device="AMD Instinct MI250X", dt=0.002, s_per_ns=80.0),
    "openmm/continued.out": openmm_log(parts=3),
    "openmm/gb.out": openmm_log(system=AMBER_GB, atoms=2000, dt=0.002, s_per_ns=20.0),
    "openmm/amoeba.out": openmm_log(system=AMOEBA, atoms=40000, dt=0.001, s_per_ns=3000.0),
    "openmm/amoeba-gk.out": openmm_log(system=AMOEBA_GK, atoms=2000, dt=0.001, s_per_ns=900.0),
    "openmm/amoeba14.out": openmm_log(system="AMOEBA14 (AMOEBA14 water)", atoms=40000, dt=0.001, s_per_ns=3100.0),
    "openmm/device-spaces.out": openmm_log(device="NVIDIA RTX A2000 12GB   "),
    "namd/fit.log": namd_log(),
    "namd/nobench.log": namd_log(bench=False),
    "namd/min.log": namd_log(minimize=True),
    "namd/cpu.log": namd_log(gpu=""),
    "namd/unfinished.log": namd_log(finished=False),
    "namd/tleap.log": "Welcome to LEaP!\n",
    "namd/exponent.log": namd_log(days_per_ns="1.25e-2"),
}


def bench_dict(b, folder):
    if b is None:
        return None
    d = dataclasses.asdict(b)
    d["source"] = d["source"].replace(folder, "<DIR>", 1)
    return d


def write_logs(folder, logs):
    for name, text in logs.items():
        path = os.path.join(folder, *name.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as fh:
            fh.write(text if isinstance(text, bytes) else text.encode("utf-8"))
        os.utime(path, (MTIME, MTIME))


def stored(text):
    """A log as the record holds it: text, or bytes as latin-1 code points with a flag."""
    return {"bytes": text.decode("latin-1")} if isinstance(text, bytes) else {"text": text}


def log_cases():
    out = []
    with tempfile.TemporaryDirectory() as folder:
        folder = os.path.realpath(folder)
        write_logs(folder, LOGS)
        for name, text in LOGS.items():
            got = clusters.parse_out(os.path.join(folder, *name.split("/")))
            out.append({"name": name, **stored(text), "result": bench_dict(got, folder)})
    return out


# ---------------------------------------------------------------------------------------------- profiles files
def grace(**kw):
    """tests/test_cluster_profiles.py grace"""
    p = clusters.ClusterProfile(
        name="Grace", header="#SBATCH --nodes=1\n#SBATCH --time=12:00:00\n#SBATCH --gres=gpu:a100:1\n"
                             "#SBATCH --output={job_name}.%j\nmodule purge",
        module_amber="module load Amber/24", gpu="A100", queues=[clusters.Queue("long", 168.0, "#SBATCH --partition=long"),
                                                                 clusters.Queue("gpu", 48.0, "#SBATCH --partition=gpu")],
        benchmarks=[clusters.Benchmark("NVIDIA A100-SXM4-40GB", 50000, 0.004, 160.0, "2026-11-12", "/x/a.out")])
    for k, v in kw.items():
        setattr(p, k, v)
    return p


GRACE_FILE = """[[profile]]
name = "Grace"
header = "#SBATCH --nodes=1"
gpu = "A100"

[[profile.queues]]
name = "gpu"
max_hours = 48.0
directives = "#SBATCH --partition=gpu"

[[profile.benchmarks]]
gpu = "NVIDIA A100"
atoms = 50000
dt = 0.004
s_per_ns = 300
when = "2026-01-01"
source = "/x/prod.out"
"""

FILES = {
    "grace": GRACE_FILE.encode(),
    "odd-values": ('[[profile]]\nname = "Odd"\ngpu = "A100"\ncushion = nan\n'
                   '[[profile.queues]]\nname = "none"\nmax_hours = 0\n'
                   '[[profile.queues]]\nname = "text"\nmax_hours = "72"\n'
                   '[[profile.benchmarks]]\ngpu = "NVIDIA A100"\natoms = 50000\ndt = 0.004\ns_per_ns = 160.0\n'
                   '[[profile.benchmarks]]\ngpu = "NVIDIA A100"\natoms = 0\ndt = 0.004\ns_per_ns = 160.0\n'
                   '[[profile.benchmarks]]\ngpu = "NVIDIA A100"\natoms = "many"\ndt = 0.004\ns_per_ns = 1.0\n'
                   '[[profile]]\nname = "NoQueues"\nqueues = 5\n').encode(),
    "edited-by-hand": (GRACE_FILE.replace('name = "Grace"', "name = 5").replace("max_hours = 48.0", 'max_hours = "72"')
                       .replace('header = "#SBATCH --nodes=1"', "header = 7")
                       + '\n[[profile.queues]]\nname = "long"\nmax_hours = "a week"\n'
                       + '\n[[profile.benchmarks]]\ngpu = "NVIDIA A100"\natoms = "many"\ndt = 0.004\ns_per_ns = 200.0\n'
                       ).encode(),
    "typo": GRACE_FILE.replace('gpu = "A100"', 'gpu = "A100').encode(),
    "latin1": GRACE_FILE.replace("Grace", "Gräce").encode("latin-1"),
    "table-not-array": GRACE_FILE.replace("[[profile]]", "[profile]").encode(),
    "empty": b"",
    "no-profiles": b"profile = []\n",
    "nameless": b'[[profile]]\ngpu = "A100"\n\n[[profile]]\nname = ""\n\n[[profile]]\nname = "Named"\n',
    "cushions": (b'[[profile]]\nname = "a"\ncushion = 0.5\n[[profile]]\nname = "b"\ncushion = 55\n'
                 b'[[profile]]\nname = "c"\ncushion = "12.5"\n[[profile]]\nname = "d"\ncushion = true\n'
                 b'[[profile]]\nname = "e"\ncushion = [1]\n[[profile]]\nname = "f"\ncushion = inf\n'),
    "engines": (b'[[profile]]\nname = "E"\n'
                b'[[profile.benchmarks]]\ngpu = "G"\natoms = 1.7\ndt = 0.002\ns_per_ns = 10\nengine = "openmm"\n'
                b'[[profile.benchmarks]]\ngpu = "G"\natoms = 2000\ndt = 0.002\ns_per_ns = 10\nengine = "gpu-magic"\n'
                b'[[profile.benchmarks]]\ngpu = "G"\natoms = 2000\ndt = 0.002\ns_per_ns = 10\nengine = ""\n'
                b'[[profile.benchmarks]]\ngpu = 7\natoms = 2000\ndt = 0.002\ns_per_ns = 10\nwhen = 2026-01-02\n'
                b'[[profile.benchmarks]]\natoms = 2000\ndt = 0.002\ns_per_ns = 10\n'
                b'[[profile.benchmarks]]\ngpu = "G"\natoms = 2000\ndt = true\ns_per_ns = 10\n'),
    "modules": ('[[profile]]\nname = "M"\nmodule_amber = "module load A; module load B"\n'
                'module_openmm = """\nmodule purge\n  ml OpenMM  \n"""\nmodule_namd = 3\n').encode(),
    "crlf": GRACE_FILE.replace("\n", "\r\n").encode(),
}


def readable(path):
    """The profiles window's read_profiles (mdatk/gui/clusterdialog.py), without GTK: why it cannot be read."""
    try:
        data = tomlio.load(path)
        if not isinstance(data.get("profile", []), list):
            raise ValueError("its 'profile' is not a list of tables ([[profile]])")
    except (OSError, TypeError, ValueError) as exc:
        return False
    return True


def file_cases():
    out = []
    with tempfile.TemporaryDirectory() as folder:
        for name, data in FILES.items():
            path = os.path.join(folder, name + ".toml")
            with open(path, "wb") as fh:
                fh.write(data)
            profiles = clusters.load_profiles(path)
            saved = os.path.join(folder, name + ".saved.toml")
            clusters.save_profiles(profiles, saved)
            with open(saved, encoding="utf-8") as fh:
                text = fh.read()
            out.append({"name": name, "data": data.decode("latin-1"), "readable": readable(path),
                        "profiles": [dataclasses.asdict(p) for p in profiles], "saved": text})
    return out


def save_cases():
    tricky = grace(name='Quote "and" back\\slash', header="#SBATCH --x\n\ttab\nü ß\n\"\"\" three",
                   time_directive="#SBATCH -t {minutes}", submit="sbatch --job-name={name} {file}",
                   cushion=12.5, queues=[], benchmarks=[clusters.Benchmark("G", 1, 1e-05, 0.1 + 0.2, "", "", "namd")],
                   module_gromacs="module load GROMACS/2024.4-CUDA-12.4.1")
    cases = {"grace": [grace()], "grace-example": [clusters.grace_example()], "two": [grace(), grace(name="FASTER",
                                                                                                    gpu="A40")],
             "tricky": [tricky], "none": []}
    out = []
    with tempfile.TemporaryDirectory() as folder:
        for name, profiles in cases.items():
            path = os.path.join(folder, name + ".toml")
            clusters.save_profiles(profiles, path)
            with open(path, encoding="utf-8") as fh:
                out.append({"name": name, "profiles": [dataclasses.asdict(p) for p in profiles], "text": fh.read()})
    return out


# ---------------------------------------------------------------------------------------------- wall time
def bench(atoms, s_per_ns, gpu="NVIDIA A100-SXM4-40GB", dt=0.004, engine="pmemd"):
    return clusters.Benchmark(gpu, atoms, dt, s_per_ns, "", "", engine)


SPEED_PROFILES = {
    "grace": grace(),
    "several": grace(benchmarks=[bench(50000, 160.0), bench(52000, 170.0), bench(49000, 150.0), bench(400000, 9000.0),
                                 bench(50000, 120.0, engine="openmm"), bench(48000, 9.0, gpu="NVIDIA A40")]),
    "even": grace(benchmarks=[bench(50000, 160.0), bench(60000, 200.0)]),
    "any-gpu": grace(gpu="", benchmarks=[bench(50000, 160.0), bench(50000, 100.0, gpu="NVIDIA H100")]),
    "h100": grace(gpu="H100"),
    "one-queue": grace(queues=[clusters.Queue("gpu", 4.0, "#SBATCH --partition=gpu")]),
    "tenths": grace(queues=[clusters.Queue("short", 2.2, "#SBATCH --partition=short")]),
    "amoeba": grace(benchmarks=[bench(40000, 3000.0, dt=0.001, engine="openmm-amoeba"),
                                bench(40000, 250.0, dt=0.002, engine="openmm")]),
    "gb": grace(benchmarks=[bench(2000, 20.0, gpu="NVIDIA A100", dt=0.002, engine="openmm-gb")]),
    "cushion-20": grace(cushion=20.0),
}

ESTIMATES = [
    ("grace", 50000, [(6.0, 0.004), (200.0, 0.004)], 2, "pmemd"),
    ("grace", 100000, [(200.0, 0.002)], 0, "pmemd"),
    ("grace", 50000, [(1200.0, 0.004)], 0, "pmemd"),
    ("grace", 50000, [(5000.0, 0.004)], 0, "pmemd"),
    ("grace", 50000, [], 1, "pmemd"),
    ("grace", 50000, [(1.0, 0.004)], 0, "openmm"),
    ("several", 50000, [(100.0, 0.004)], 3, "pmemd"),
    ("several", 50000, [(100.0, 0.004)], 0, "openmm"),
    ("even", 55000, [(10.0, 0.002)], 0, "pmemd"),
    ("any-gpu", 50000, [(10.0, 0.004)], 0, "pmemd"),
    ("h100", 50000, [(200.0, 0.004)], 0, "pmemd"),
    ("one-queue", 50000, [(200.0, 0.004)], 0, "pmemd"),
    ("tenths", 50000, [(5000.0, 0.004)], 0, "pmemd"),
    ("amoeba", 40000, [(1.0, 0.001)], 1, "openmm-amoeba"),
    ("gb", 2000, [(1.0, 0.002)], 1, "openmm-gb"),
    ("cushion-20", 1234567, [(0.5, 0.0025), (12.25, 0.004)], 4, "pmemd"),
]

SPEEDS = [("grace", 100000, 0.002, "pmemd"), ("grace", 0, 0.004, "pmemd"), ("grace", 50000, 0.0, "pmemd"),
          ("several", 50000, 0.004, "pmemd"), ("several", 50000, 0.004, ""), ("several", 500000, 0.004, "pmemd"),
          ("even", 55000, 0.002, "pmemd"), ("amoeba", 40000, 0.001, "openmm-amoeba"), ("amoeba", 40000, 0.002, "openmm"),
          ("h100", 50000, 0.004, "pmemd")]


def estimate_dict(e):
    if e is None:
        return None
    return {"seconds": e.seconds, "queue": dataclasses.asdict(e.queue), "jobs": e.jobs, "basis": e.basis}


def wall_time_cases():
    profiles = {k: dataclasses.asdict(v) for k, v in SPEED_PROFILES.items()}
    speeds = []
    for name, atoms, dt, engine in SPEEDS:
        got = clusters.speed(SPEED_PROFILES[name], atoms, dt, engine)
        speeds.append({"profile": name, "atoms": atoms, "dt": dt, "engine": engine,
                       "result": None if got is None else {"s_per_ns": got[0],
                                                           "near": [dataclasses.asdict(b) for b in got[1]]}})
    estimates = []
    for name, atoms, md, minimisations, engine in ESTIMATES:
        e = clusters.estimate(SPEED_PROFILES[name], atoms, md, minimisations, engine)
        estimates.append({"profile": name, "atoms": atoms, "md": md, "minimisations": minimisations, "engine": engine,
                          "result": estimate_dict(e)})
    queue_for = []
    for name in ("grace", "one-queue", "tenths"):
        for seconds in (0, 3600, 48 * 3600, 48 * 3600 + 1, 168 * 3600, 200 * 3600, 2.2 * 3600, 2.2 * 3600 + 0.5):
            q, jobs = clusters.queue_for(SPEED_PROFILES[name], seconds)
            queue_for.append({"profile": name, "seconds": seconds, "queue": q.name, "jobs": jobs})
    hms = [{"seconds": s, "result": clusters.hms(s)}
           for s in (0, 1, 59, 60, 61, 3600, 3961, 1.1 * 3600, 4.4 * 3600, 2.2 * 3600, 36900, 168 * 3600, 604800.0004,
                     59.9996, 59.9994)]
    time_lines = []
    for directive in ("", "#SBATCH -t {minutes}", "  #PBS -l walltime={time},nodes=1  ", "{hhmm} {hhmm} {time}"):
        for scheduler in ("Slurm", "PBS / Torque", "LSF", "Grid Engine", "Other"):
            for seconds in (36900, 2.2 * 3600, 90):
                time_lines.append({"time_directive": directive, "scheduler": scheduler, "seconds": seconds,
                                   "result": clusters.time_line(grace(time_directive=directive), scheduler, seconds)})
    without = []
    for lines in (["#$ -cwd", "#$ -l h_rt=10:00:00,gpu=1", "#PBS -l nodes=1:ppn=4,walltime=12:00:00",
                   "#PBS -l walltime=12:00:00", "#SBATCH --time=1:00:00", "module load amber"],
                  ["#SBATCH -t10:00", "#SBATCH -t 1-00:00:00", "#SBATCH --time=1:00:00", "#SBATCH --ntasks=1",
                   "#SBATCH -p gpu"],
                  ["#BSUB -W 10:00", "#BSUB -n 4", "  #SBATCH --time 2:00:00", "#SBATCH --time-min=1:00:00",
                   "#$ -l h_rt=1:00:00", "#PBS -l walltime=1:00:00,h_rt=2:00:00", "#PBS -l nodes=1 extra",
                   "#SBATCH -tx", "#PBS  -l  walltime=3:00:00 "]):
        keep, dropped = clusters.without_time(lines)
        without.append({"lines": lines, "keep": keep, "dropped": dropped})
    module_lines = []
    for text in ("", "module load A", "module purge; module load A B", "a;;b ;\n c\r\nd\x0be", "  ;  ", ";x"):
        p = grace(module_openmm=text)
        module_lines.append({"text": text, "result": p.module_lines("openmm")})
    header_lines = []
    for header in ("#SBATCH --gres=gpu:a100:1\nmodule load Amber/24", "module purge\n  Module Add x\nml OpenMM\nml",
                   "ml av\nmodule swap a b\nmodule list\nmodulex load y\n  ml load z", "ml 9\nmlload\nmodule loadx"):
        header_lines.append({"header": header, "result": clusters.header_module_lines(header)})
    return {"profiles": profiles, "speed": speeds, "estimate": estimates, "queue_for": queue_for, "hms": hms,
            "time_line": time_lines, "without_time": without, "module_lines": module_lines,
            "header_module_lines": header_lines}


ATOMS_FILES = {
    "sys.parm7": "%VERSION\n%FLAG TITLE\n%FORMAT(20a4)\nsys\n%FLAG POINTERS\n%FORMAT(10I8)\n   50000      18\n",
    "sys.prmtop": "%FLAG POINTERS\n%FORMAT(10I8)\n\n",
    "nopointers.parm7": "%VERSION\n%FLAG TITLE\nsys\n",
    "sys.gro": "title\n 52000\n",
    "bad.gro": "title\nmany\n",
    "short.gro": "title\n",
    "sys.pdb": "HEADER\nATOM      1  P    G A   1\nHETATM    2 MG   MG A   2\nTER\nATOMX\n",
    "empty.pdb": "REMARK\n",
    "sys.rst7": "x\n",
}


def atoms_cases():
    out = []
    with tempfile.TemporaryDirectory() as folder:
        for name, text in ATOMS_FILES.items():
            path = os.path.join(folder, name)
            with open(path, "w", encoding="utf-8") as fh:
                fh.write(text)
            out.append({"name": name, "text": text, "result": clusters.atoms_in(path)})
        out.append({"name": "missing.parm7", "text": None, "result": clusters.atoms_in(os.path.join(folder, "x.parm7"))})
    return out


# ---------------------------------------------------------------------------------------------- the commands
CLI_SEQUENCES = {
    "learn-and-list": {
        "config": [grace(benchmarks=[])],
        "logs": {"runs/prod.out": LOGS["pmemd/prod.out"], "runs/heat.out": LOGS["pmemd/unfinished.out"],
                 "runs/superseded/old.out": LOGS["pmemd/h100.out"], "runs/openmm/prod-001.out": LOGS["openmm/prod.out"],
                 "runs/namd/fit.log": LOGS["namd/fit.log"], "runs/openmm/tleap.log": "Welcome to LEaP!\n",
                 "runs/amoeba.out": LOGS["openmm/amoeba.out"], "extra/x.out": LOGS["pmemd/h100.out"]},
        "commands": [["cluster", "list"], ["cluster", "list", "-v"], ["cluster", "learn", "Grace", "<DIR>/runs"],
                     ["cluster", "learn", " Grace ", "<DIR>/runs"], ["cluster", "learn", "Grace", "<DIR>/extra/x.out"],
                     ["cluster", "list", "--verbose"], ["cluster", "learn", "Nope", "<DIR>/runs"],
                     ["cluster", "learn", "Grace", "<DIR>/nothing"]],
    },
    "no-profiles": {
        "config": None, "logs": {"runs/prod.out": LOGS["pmemd/prod.out"]},
        "commands": [["cluster", "list"], ["cluster", "learn", "Grace", "<DIR>/runs"]],
    },
    "two-profiles": {
        "config": [grace(), grace(name="FASTER", gpu="A40", cushion=20.0,
                                  queues=[clusters.Queue("a", 12.0, ""), clusters.Queue("b", 2.5, "")])],
        "logs": {"runs/a40.out": pmemd_out(gpu="NVIDIA A40", natom=30000, s_per_ns=90.0)},
        "commands": [["cluster", "list", "-v"], ["cluster", "learn", "FASTER", "<DIR>/runs"], ["cluster", "list", "-v"],
                     ["cluster", "learn", "Nope", "<DIR>/runs"]],
    },
    "unreadable": {
        "config": FILES["typo"], "logs": {"runs/prod.out": LOGS["pmemd/prod.out"]},
        "commands": [["cluster", "list"], ["cluster", "learn", "Grace", "<DIR>/runs"]],
    },
    "hand-edited": {
        "config": FILES["odd-values"], "logs": {"runs/prod.out": LOGS["pmemd/prod.out"]},
        "commands": [["cluster", "list"], ["cluster", "learn", "Odd", "<DIR>/runs"], ["cluster", "list", "-v"]],
    },
}


def run_command(args, folder):
    out, err = io.StringIO(), io.StringIO()
    words = [a.replace("<DIR>", folder) for a in args]
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        try:
            status = cli.main(words)
        except SystemExit as exc:  # argparse
            status = exc.code
    return status, out.getvalue().replace(folder, "<DIR>"), err.getvalue().replace(folder, "<DIR>")


def cli_cases():
    out = []
    for name, case in CLI_SEQUENCES.items():
        with tempfile.TemporaryDirectory() as folder:
            folder = os.path.realpath(folder)
            os.environ["XDG_CONFIG_HOME"] = os.path.join(folder, "config")
            config = case["config"]
            if isinstance(config, bytes):
                os.makedirs(os.path.dirname(clusters.profiles_path()))
                with open(clusters.profiles_path(), "wb") as fh:
                    fh.write(config)
                stored_config = config.decode("latin-1")
            elif config is not None:
                clusters.save_profiles(config)
                with open(clusters.profiles_path(), "rb") as fh:
                    stored_config = fh.read().decode("latin-1")
            else:
                stored_config = None
            write_logs(folder, case["logs"])
            steps = []
            for args in case["commands"]:
                status, stdout, stderr = run_command(args, folder)
                after = None
                if os.path.exists(clusters.profiles_path()):
                    with open(clusters.profiles_path(), "rb") as fh:
                        after = fh.read().decode("latin-1").replace(folder, "<DIR>")
                steps.append({"args": args, "status": status, "out": stdout, "err": stderr, "config": after})
            out.append({"name": name, "config": stored_config,
                        "logs": {k: stored(v) for k, v in case["logs"].items()}, "commands": steps})
    os.environ.pop("XDG_CONFIG_HOME", None)
    return out


def main():
    os.makedirs(OUT, exist_ok=True)
    record = {"mtime": MTIME, "logs": log_cases(), "files": file_cases(), "save": save_cases(),
              "wall_time": wall_time_cases(), "atoms_in": atoms_cases(), "cli": cli_cases()}
    with open(os.path.join(OUT, "cluster_cases.json"), "w", encoding="utf-8") as fh:
        json.dump(record, fh, indent=1, ensure_ascii=False, allow_nan=True)
        fh.write("\n")


if __name__ == "__main__":
    main()
