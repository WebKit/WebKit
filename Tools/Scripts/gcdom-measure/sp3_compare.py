#!/usr/bin/env python3
"""A/B comparison of Speedometer 3 run-benchmark JSONs with Welch's t-test.

Usage: python3 -I sp3_compare.py --a A1.json A2.json ... --b B1.json B2.json ... [--csv out.csv] [--names A B]
Each JSON may hold one or more runs. A run's value is the mean of its 10 inner iterations
(same as M0's sp3_stats.py). Per metric: mean, stdev, n for each side, delta = B - A (absolute and
% of A), its 95% Welch confidence interval, Welch p-value. For the Score, higher is better; for
subtest times (ms), lower is better.
"""
import json, math, os, sys, statistics as st

def leaf_series(node):
    m = node.get('metrics', {}).get('Time')
    if isinstance(m, dict) and 'current' in m:
        return m['current']
    parts = [leaf_series(c) for c in node['tests'].values()]
    return [[sum(p[r][i] for p in parts) for i in range(len(parts[0][r]))] for r in range(len(parts[0]))]

def runs_of(paths):
    out = {}
    for p in paths:
        top = json.load(open(p))['Speedometer-3']
        out.setdefault('Score (pt)', []).extend(st.mean(r) for r in top['metrics']['Score']['current'])
        for name, t in top['tests'].items():
            out.setdefault(name + ' (ms)', []).extend(st.mean(r) for r in leaf_series(t))
    return out

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # python3 -I drops the script directory
from gcdom_stats import welch  # noqa: E402

args = sys.argv[1:]
def take(flag):
    if flag not in args: return []
    i = args.index(flag) + 1; out = []
    while i < len(args) and not args[i].startswith('--'):
        out.append(args[i]); i += 1
    return out
A, B = runs_of(take('--a')), runs_of(take('--b'))
names = take('--names') or ['A', 'B']
csv = take('--csv')
rows = []
print(f"{'metric':46s} {names[0]+' mean':>10s} {'sd':>6s} {names[1]+' mean':>10s} {'sd':>6s} {'delta':>8s} {'delta%':>7s} {'95% CI of delta%':>18s} {'p':>7s}  sig  (nA={len(A['Score (pt)'])}, nB={len(B['Score (pt)'])})")
for k in A:
    a, b = A[k], B[k]
    d, lo, hi, p, df = welch(a, b)
    ma = st.mean(a)
    better = (d > 0) if k.startswith('Score') else (d < 0)
    sig = '*' if p < 0.05 else ''
    if p < 0.01: sig = '**'
    if p < 0.001: sig = '***'
    tag = (' better' if better else ' worse') if sig else ''
    print(f"{k:46s} {ma:10.2f} {st.stdev(a):6.2f} {st.mean(b):10.2f} {st.stdev(b):6.2f} {d:8.2f} {100*d/ma:7.2f} [{100*lo/ma:7.2f},{100*hi/ma:7.2f}] {p:7.4f}  {sig:3s}{tag}")
    rows.append((k, ma, st.stdev(a), st.mean(b), st.stdev(b), d, 100 * d / ma, 100 * lo / ma, 100 * hi / ma, p, a, b))
if csv:
    with open(csv[0], 'w') as f:
        f.write('metric,a_mean,a_sd,b_mean,b_sd,delta,delta_pct,ci_lo_pct,ci_hi_pct,p,a_runs,b_runs\n')
        for r in rows:
            f.write(f'"{r[0]}",' + ','.join(f'{x:.5f}' for x in r[1:10]) + ',' + ' '.join(f'{x:.4f}' for x in r[10]) + ',' + ' '.join(f'{x:.4f}' for x in r[11]) + '\n')
print('\nNote: per-subtest p-values are not corrected for multiple comparisons (21 metrics); with alpha 0.05 about one false positive is expected by chance. A Holm-corrected verdict is listed below.')
ps = sorted((r[9], r[0]) for r in rows)
m = len(ps)
for i, (p, k) in enumerate(ps):
    thr = 0.05 / (m - i)
    if p > thr: break
    print(f'  Holm-significant: {k} (p={p:.5f} <= {thr:.5f})')
