#!/usr/bin/env python3
"""Summarize parse_gclog.py --csv output of a Speedometer logGC run (benchmark process heap), one row per file.
Usage: gcsp3_stats.py label=collections.csv [label=collections.csv ...]   (a bare path is its own label)
Make the CSV with: parse_gclog.py <extra_run.sh sp3 outdir>/gc-log.txt --csv collections.csv"""
import csv, sys, statistics as st
if len(sys.argv) < 2 or sys.argv[1] in ('-h', '--help'):
    print(__doc__); sys.exit(0 if len(sys.argv) > 1 else 2)
def pct(xs, p):
    if not xs: return 0.0
    xs = sorted(xs); k = (len(xs) - 1) * p / 100; f = int(k); c = min(f + 1, len(xs) - 1)
    return xs[f] + (xs[c] - xs[f]) * (k - f)
print(f"{'label':22s} {'GCs':>5s} {'Full':>5s} {'Eden':>5s} {'pauses':>7s} {'max p':>7s} {'p99 p':>7s} {'p50 p':>7s} {'sum p':>8s} {'Full cyc mean':>13s} {'Full cyc max':>12s} {'Eden cyc mean':>13s} {'epi mean':>8s} {'epi max':>8s} {'Full epi mean':>13s} {'Full maxp mean':>14s} {'Eden maxp mean':>14s}")
for a in sys.argv[1:]:
    label, path = a.split('=', 1) if '=' in a else (a, a)
    rows = list(csv.DictReader(open(path)))
    pauses = [float(x) for r in rows for x in r['pauses_ms'].split()]
    full = [r for r in rows if r['scope'] == 'Full']; eden = [r for r in rows if r['scope'] == 'Eden']
    epi = [float(r['epilogue_ms']) for r in rows if r.get('epilogue_ms')]
    fepi = [float(r['epilogue_ms']) for r in full if r.get('epilogue_ms')]
    m = lambda xs: st.mean(xs) if xs else 0.0
    print(f"{label:22s} {len(rows):5d} {len(full):5d} {len(eden):5d} {len(pauses):7d} {max(pauses or [0]):7.2f} {pct(pauses,99):7.2f} {pct(pauses,50):7.3f} {sum(pauses):8.1f} "
          f"{m([float(r['cycle_ms']) for r in full]):13.2f} {max([float(r['cycle_ms']) for r in full] or [0]):12.2f} {m([float(r['cycle_ms']) for r in eden]):13.2f} "
          f"{m(epi):8.3f} {max(epi or [0]):8.3f} {m(fepi):13.3f} {m([float(r['max_pause_ms']) for r in full]):14.2f} {m([float(r['max_pause_ms']) for r in eden]):14.2f}")
