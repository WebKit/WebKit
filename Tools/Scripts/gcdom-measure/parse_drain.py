#!/usr/bin/env python3
"""Summarize WEBKIT_GC_DOM_LOG_DEFERRED_WORK=1 lines ("GC DOM deferred work: ..."), one row per file.
Usage: parse_drain.py label=gc-log.txt [label=file ...]   (a bare path is its own label)
The input is extra_run.sh's <outdir>/gc-log.txt (any mode, probe 0 or 1)."""
import re, sys, statistics as st
if len(sys.argv) < 2 or sys.argv[1] in ('-h', '--help'):
    print(__doc__); sys.exit(0 if len(sys.argv) > 1 else 2)
rx = re.compile(r'GC DOM deferred work: ([\d.e+-]+) ms, (\d+) derefs, (\d+) functions, (main VM|other VM)(, sliced)?(, out of time)?, (\d+) left')
def pct(xs, p):
    if not xs: return 0.0
    xs = sorted(xs); k = (len(xs) - 1) * p / 100; f = int(k); c = min(f + 1, len(xs) - 1)
    return xs[f] + (xs[c] - xs[f]) * (k - f)
print(f"{'label':28s} {'drains':>7s} {'max ms':>8s} {'p99 ms':>8s} {'p90 ms':>8s} {'p50 ms':>8s} {'sum ms':>9s} {'>1ms':>5s} {'>4ms':>5s} {'>16ms':>5s} {'>50ms':>5s} {'outoftime':>9s} {'derefs':>9s} {'maxderefs':>9s} {'fns':>7s} {'otherVM':>7s}")
for a in sys.argv[1:]:
    label, path = a.split('=', 1) if '=' in a else (a, a)
    rows = [m.groups() for m in rx.finditer(open(path, errors='replace').read())]
    ms = [float(r[0]) for r in rows]
    if not rows:
        print(f'{label:28s} no drains'); continue
    print(f"{label:28s} {len(ms):7d} {max(ms):8.3f} {pct(ms,99):8.3f} {pct(ms,90):8.3f} {pct(ms,50):8.4f} {sum(ms):9.1f} "
          f"{sum(x>1 for x in ms):5d} {sum(x>4 for x in ms):5d} {sum(x>16 for x in ms):5d} {sum(x>50 for x in ms):5d} "
          f"{sum(1 for r in rows if r[5]):9d} {sum(int(r[1]) for r in rows):9d} {max(int(r[1]) for r in rows):9d} {sum(int(r[2]) for r in rows):7d} {sum(1 for r in rows if r[3]=='other VM'):7d}")
    top = sorted(rows, key=lambda r: -float(r[0]))[:5]
    print('    top 5: ' + '; '.join(f"{float(r[0]):.2f} ms {r[1]}d/{r[2]}f{' sliced' if r[4] else ''}{' OOT' if r[5] else ''}" for r in top))
