#!/usr/bin/env python3
"""Summarise a run-benchmark Speedometer 3 JSON: per-run value (mean of the
inner iterations) for Score and each suite's Time:Total, then mean/stdev across runs.
Usage: python3 -I sp3_stats.py result.json [--csv out.csv]"""
import json, sys, statistics as st

def leaf_series(node):
    """Return [run][inner] Time series for node (sum of children for Total)."""
    m = node.get('metrics', {}).get('Time')
    if isinstance(m, dict) and 'current' in m:
        return m['current']
    parts = [leaf_series(c) for c in node['tests'].values()]
    return [[sum(p[r][i] for p in parts) for i in range(len(parts[0][r]))] for r in range(len(parts[0]))]

def summarize(per_run):
    mean = st.mean(per_run)
    sd = st.stdev(per_run) if len(per_run) > 1 else 0.0
    return mean, sd, 100.0 * sd / mean

d = json.load(open(sys.argv[1]))
top = d['Speedometer-3']
rows = []
score_runs = [st.mean(r) for r in top['metrics']['Score']['current']]
rows.append(('Score (pt)', score_runs))
for name, t in top['tests'].items():
    s = leaf_series(t)
    rows.append((name + ' (ms)', [st.mean(r) for r in s]))
print(f"{'metric':48s} {'mean':>9s} {'stdev':>8s} {'cv%':>6s}  per-run")
out = []
for name, runs in rows:
    m, sd, cv = summarize(runs)
    print(f"{name:48s} {m:9.2f} {sd:8.2f} {cv:6.2f}  " + ', '.join(f'{x:.2f}' for x in runs))
    out.append((name, m, sd, cv, runs))
if '--csv' in sys.argv:
    with open(sys.argv[sys.argv.index('--csv') + 1], 'w') as f:
        f.write('metric,mean,stdev,cv_pct,' + ','.join(f'run{i+1}' for i in range(len(out[0][4]))) + '\n')
        for name, m, sd, cv, runs in out:
            f.write(f'"{name}",{m:.4f},{sd:.4f},{cv:.3f},' + ','.join(f'{x:.4f}' for x in runs) + '\n')
