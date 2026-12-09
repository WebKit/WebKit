# gcdom-measure

These are the measurement scripts for the GC DOM project (GCDOMPlan section 9: M0, M1, M2, M3). Each
point compares two CMake Release builds with MiniBrowser, A and B, in one interleaved session:
- M2: flag off (A) against flag on (B) at one revision.
- M3: the Phase 3 exit (A) against the Phase 4 tip (B). Both sides are GC DOM builds.

Only deltas measured within one session can be compared. Sessions differ by 2 to 4%.

Every script prints its usage with `--help`, and its header comment documents its inputs and outputs.

## Setup (one time)

`$GCDOM_MEASURE_HOME` must contain:
- `venv/`: a python3 venv for run-benchmark's macOS drivers, which import objc:
  `python3 -m venv venv && venv/bin/pip install pyobjc-core==13.1 pyobjc-framework-Cocoa==13.1 pyobjc-framework-Quartz==13.1`
  (M2 used Python 3.11).
- `src/Speedometer3.1`: `git clone --depth 1 -b release/3.1 https://github.com/WebKit/Speedometer.git` (M0 used 1386415b).
- `src/htmlspec/spec.html` and `spec-allwrapped.html`:
  - `spec.html` is https://html.spec.whatwg.org/ with its stylesheets and scripts saved locally, and its absolute URLs rewritten to local paths.
  - `spec-allwrapped.html` is the same page plus a script that keeps a JS reference to every node.
  - M0.md section 4 describes how they were made.

Run the scripts from a full checkout: `run_sp3.sh` calls `Tools/Scripts/run-benchmark` relative to this directory.

## Environment

| variable | used by | meaning |
|---|---|---|
| `GCDOM_MEASURE_HOME` | all drivers | required; holds `venv/` and `src/` |
| `GCDOM_PAUSE_FILE` | run_m2, go_measure | while this file exists, wait before the next step |
| `GCDOM_NAMES` | run_m2, analyze_m2, go_measure | two labels for A and B. Default `off on`. run_m2 writes them to `<outdir>/names`, and analyze_m2 falls back to that file. |
| `GCDOM_STEPS` | go_measure | a subset of `timed extras summary analyze`. Default: all four. |
| `KEEP_TRACES` | analyze_m2 | `1` keeps the `.trace` bundles (about 200 MB per benchmark run) |
| `GCDOM_PROBE_SCRIPT`, `GCDOM_EXTRA_PORT` | extra_run | lldb command file (default `pinprobe.lldb`); http port for the spec pages (default 8766) |

## Scripts

Drivers:
- `go_measure.sh A B OUT [rounds]` runs a whole point:
  1. `run_m2.sh`;
  2. the extras, one build at a time;
  3. the extras summaries;
  4. `analyze_m2.sh`.
  The default rounds are M2's: `12 4 2 3 2`. It logs to `OUT/go.log` and `OUT/analyze.log`, and touches `OUT/go.done` when it finishes.
- `run_m2.sh A B OUT [sp3 mem gc profile count]` runs the timed set. The order is ABBA.
  - Speedometer 3.1 scores: `run_sp3.sh`.
  - phys_footprint: `mem_sp3.sh`, `memsample.py`.
  - xctrace Time Profiler: `profile_sp3.sh`.
  - Forced full GCs on the spec pages: `gc_spec.sh`, `parse_gclog.py`.
- `analyze_m2.sh A B OUT` is the offline analysis, and it is CPU heavy. It gives Welch 95% CIs of B - A, using `sp3_compare.py`, `compare_metrics.py`, `xctrace_collapse.py`, `symbolize_leaves.py` and `bucket_profile_m2.py`.
  - `bucket_profile_m2.py` loads `bucket_profile.py`, M0's buckets, verbatim. Keep M0's regexes unchanged.
  - Outputs: `sp3-compare`, `memory-compare`, `gc-spec-compare`, `gc-spec-allwrapped-compare`, `buckets-compare` and `check-symbols-on`.
- `extra_run.sh BUILD OUT MODE [probe]` runs the non-timed extras:
  - `MODE` is `sp3`, `spec` or `spec-allwrapped`;
  - the extras run with `JSC_logGC=1` and `WEBKIT_GC_DOM_LOG_DEFERRED_WORK=1`;
  - with `probe=1`, lldb attaches to this run's WebContent processes and runs `pinprobe.lldb`, which logs the `GCDOMHeap` list sizes at every `reconcileAtGCEnd`. Probed timings are perturbed.

Summaries of the extras (go_measure's `summary` step runs them):
- `parse_drain.py label=gc-log.txt ...` summarizes the deferred-work drain times.
- `parse_probe.py dir ...` summarizes the pinprobe list sizes. If the `GCDOMHeap` members change, update `pinprobe.lldb` and the field list `F` in `parse_probe.py`. Missing fields print as `-`.
- `gcsp3_stats.py label=gc-collections.csv ...` reads `parse_gclog.py --csv` output from a Speedometer logGC run and summarizes its GC pauses and cycles.

Leaks (not timed; take the results directories of `run-webkit-tests --world-leaks`):
- `leak_compare.py [--names A B] dirA dirB`
- `leak_matrix.py A:dir ... B:dir ...` takes two side labels. The first label seen is the baseline.

## M2 (as run)

```sh
G=<measure home>; export GCDOM_MEASURE_HOME=$G GCDOM_PAUSE_FILE=$G/PAUSE
T=<flag-off worktree>/Tools/Scripts/gcdom-measure
$T/go_measure.sh <flag-off worktree>/WebKitBuild/cmake-mac/Release <flag-on worktree>/WebKitBuild/cmake-mac/Release $G/M2/data 12 4 2 3 2
$T/leak_matrix.py off:<off results 1> off:<off results 2> on:<on results 1> on:<on results 2>
```

## M3 (phase45-spec section B.8)

```sh
G=<measure home>
export GCDOM_MEASURE_HOME=$G GCDOM_PAUSE_FILE=$G/PAUSE GCDOM_NAMES="p3 p4"
T=<Phase 4 worktree>/Tools/Scripts/gcdom-measure
A=<Phase 3 exit worktree>/WebKitBuild/cmake-mac/Release
B=<Phase 4 worktree>/WebKitBuild/cmake-mac/Release
mkdir -p $G/M3/data

# Everything in one go (the same rounds as M2):
$T/go_measure.sh $A $B $G/M3/data 12 4 2 3 2

# Or step by step:
$T/run_m2.sh $A $B $G/M3/data 12 4 2 3 2
GCDOM_STEPS="extras summary" $T/go_measure.sh $A $B $G/M3/data
$T/analyze_m2.sh $A $B $G/M3/data         # CPU heavy; KEEP_TRACES=1 keeps the .trace bundles

# Session 2 (whole project): A = a Release build of the M0 revision b7528fa1dc7e, B as above,
# with GCDOM_NAMES="m0 p4" and its own output directory.

# Leaks at the Phase 4 tip against the Phase 3 exit build:
$T/leak_matrix.py p3:<p3 results 1> p3:<p3 results 2> p4:<p4 results 1> p4:<p4 results 2>
```

Create the `QUIET-M3` marker file by hand for the duration of the run. The scripts only honour `GCDOM_PAUSE_FILE`.
