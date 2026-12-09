#!/usr/bin/env python3
"""Summarise memsample.py output for a Speedometer run.

Usage: python3 -I mem_stats.py sp3-mem.csv [--csv per-iteration.csv]
Each MiniBrowser launch (one per run-benchmark iteration) spawns several WebContent processes;
the benchmark process is the one with the largest lifetime-max footprint in its launch group.
Peak   = lifetime_max_phys_footprint of that process (kernel high-water mark, not sampled).
Steady = median of the sampled phys_footprint over the second half of that process's samples
         (Speedometer runs suites back to back, so this is "the running level" rather than a true plateau).
"""
import csv, sys, statistics as st, collections
d = collections.defaultdict(list)
rows_out = []
for r in csv.DictReader(open(sys.argv[1])):
    d[int(r['pid'])].append((float(r['t']), int(r['phys_footprint']), int(r['lifetime_max_phys_footprint'])))
# group processes by launch: start times within 3 s of each other
procs = sorted(d.items(), key=lambda kv: kv[1][0][0])
groups, cur, t0 = [], [], None
for pid, v in procs:
    if t0 is None or v[0][0] - t0 > 3:
        if cur: groups.append(cur)
        cur, t0 = [], v[0][0]
    cur.append((pid, v))
if cur: groups.append(cur)
MB = 1024 * 1024
peaks, steadies, means = [], [], []
print(f"{'iter':>4} {'pid':>7} {'samples':>7} {'dur_s':>6} {'peak_MB':>8} {'steady_MB':>9} {'mean_MB':>8} {'end_MB':>7}  other WebContent pids (peak MB)")
for i, g in enumerate(groups):
    pid, v = max(g, key=lambda kv: max(x[2] for x in kv[1]))
    peak = max(x[2] for x in v) / MB
    half = [x[1] for x in v[len(v) // 2:]]
    steady = st.median(half) / MB
    mean = st.mean(x[1] for x in v) / MB
    peaks.append(peak); steadies.append(steady); means.append(mean)
    rows_out.append((i + 1, pid, peak, steady, mean))
    others = ', '.join(f'{p}({max(x[2] for x in vv) / MB:.0f})' for p, vv in g if p != pid)
    print(f'{i + 1:4d} {pid:7d} {len(v):7d} {v[-1][0] - v[0][0]:6.1f} {peak:8.1f} {steady:9.1f} {mean:8.1f} {v[-1][1] / MB:7.1f}  {others}')
def s(name, xs):
    print(f'{name}: mean={st.mean(xs):.1f} MB stdev={st.stdev(xs) if len(xs) > 1 else 0:.1f} MB  per-iter=' + ', '.join(f'{x:.1f}' for x in xs))
s('peak (lifetime max phys_footprint)', peaks)
s('steady (median, 2nd half)', steadies)
s('mean over run', means)
if '--csv' in sys.argv:
    with open(sys.argv[sys.argv.index('--csv') + 1], 'w') as f:
        f.write('iteration,pid,peak_mb,steady_mb,mean_mb\n')
        for row in rows_out:
            f.write('%d,%d,%.3f,%.3f,%.3f\n' % row)
