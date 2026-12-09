#!/usr/bin/env python3
"""Flag-off (A) vs flag-on (B) comparison with Welch's t-test and 95% confidence intervals.

Usage:
  python3 -I compare_metrics.py --memory  --a A-mem-1.csv ... --b B-mem-1.csv ...   [--names off on] [--csv out.csv]
  python3 -I compare_metrics.py --gc      --a A-gc-1.csv ...  --b B-gc-1.csv ...    [...]
  python3 -I compare_metrics.py --buckets --a A-perproc.csv ... --b B-perproc.csv ... [...]

--memory  mem_stats.py --csv files; one sample per benchmark iteration: peak, steady, mean (MB).
--gc      parse_gclog.py --csv files; one sample per forced full collection: max pause, cycle, sync
          sweep, cycle + sweep, epilogue (ms), and Dpin/Dact/Drev executions per collection; plus one
          sample per natural collection for "natural: max pause".
--buckets bucket_profile_m2.py --per-process-csv files; one sample per benchmark WebContent process
          (processes with fewer than --min-samples-ms samples, i.e. prewarmed ones, are dropped):
          self % (GC-first) and inclusive % per bucket.
Delta is B - A, also as % of A where A's mean is non-zero. Lower is better for every metric here.
Speedometer scores are compared by sp3_compare.py.
"""
import csv
import os
import statistics as st
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # python3 -I drops the script directory
from gcdom_stats import holm, significance, welch  # noqa: E402


def take(args, flag):
    if flag not in args:
        return []
    i = args.index(flag) + 1
    out = []
    while i < len(args) and not args[i].startswith('--'):
        out.append(args[i])
        i += 1
    return out


def rows(paths):
    for p in paths:
        with open(p) as f:
            for r in csv.DictReader(f):
                yield r


def memory_samples(paths):
    out = {}
    for r in rows(paths):
        for k in ('peak_mb', 'steady_mb', 'mean_mb'):
            out.setdefault('memory: ' + k.replace('_mb', ' (MB)'), []).append(float(r[k]))
    return out


def gc_samples(paths):
    out = {}
    def add(name, value):
        out.setdefault(name, []).append(value)
    for r in rows(paths):
        if r['forced']:
            add('forced full: max pause (ms)', float(r['max_pause_ms']))
            add('forced full: cycle (ms)', float(r['cycle_ms']))
            if r['sweep_ms']:
                add('forced full: sync sweep (ms)', float(r['sweep_ms']))
                add('forced full: cycle + sweep (ms)', float(r['cycle_ms']) + float(r['sweep_ms']))
            if r.get('epilogue_ms'):
                add('forced full: epilogue (ms)', float(r['epilogue_ms']))
            for c in ('Dpin', 'Dact', 'Drev'):
                if c in r:
                    add('forced full: %s executions' % c, float(r[c]))
        else:
            add('natural %s: max pause (ms)' % r['scope'], float(r['max_pause_ms']))
            add('natural %s: cycle (ms)' % r['scope'], float(r['cycle_ms']))
    return out


def bucket_samples(paths, min_samples_ms):
    out = {}
    for r in rows(paths):
        if float(r['samples_ms']) < min_samples_ms:
            continue
        out.setdefault('self %% %s' % r['bucket'], []).append(float(r['self_pct_gc_first']))
        out.setdefault('incl %% %s' % r['bucket'], []).append(float(r['incl_pct']))
    return out


def main(args):
    names = take(args, '--names') or ['A', 'B']
    min_samples_ms = float((take(args, '--min-samples-ms') or ['2000'])[0])
    if '--memory' in args:
        load = memory_samples
    elif '--gc' in args:
        load = gc_samples
    elif '--buckets' in args:
        load = lambda paths: bucket_samples(paths, min_samples_ms)
    else:
        sys.exit(__doc__)
    A, B = load(take(args, '--a')), load(take(args, '--b'))
    out_csv = take(args, '--csv')
    print(f"{'metric':44s} {names[0] + ' mean':>11s} {'sd':>8s} {'n':>3s} {names[1] + ' mean':>11s} {'sd':>8s} {'n':>3s} {'delta':>9s} {'95% CI of delta':>21s} {'delta%':>7s} {'p':>7s}")
    result, pvalues = [], []
    for k in sorted(set(A) | set(B)):
        a, b = A.get(k, []), B.get(k, [])
        if len(a) < 2 or len(b) < 2:
            if a or b:
                print(f"{k:44s} (not enough samples: n={len(a)}/{len(b)})")
            continue
        if not any(a) and not any(b):
            continue
        d, lo, hi, p, df = welch(a, b)
        ma = st.mean(a)
        pct = f'{100 * d / ma:7.2f}' if ma else '     --'
        print(f"{k:44s} {ma:11.4f} {st.stdev(a):8.4f} {len(a):3d} {st.mean(b):11.4f} {st.stdev(b):8.4f} {len(b):3d} {d:9.4f} [{lo:9.4f},{hi:9.4f}] {pct} {p:7.4f} {significance(p)}")
        result.append((k, ma, st.stdev(a), len(a), st.mean(b), st.stdev(b), len(b), d, lo, hi, p))
        pvalues.append((p, k))
    for k in holm(pvalues):
        print('  Holm-significant: ' + k)
    if out_csv:
        with open(out_csv[0], 'w') as f:
            f.write('metric,a_mean,a_sd,a_n,b_mean,b_sd,b_n,delta,ci_lo,ci_hi,p\n')
            for r in result:
                f.write('"%s",%.6f,%.6f,%d,%.6f,%.6f,%d,%.6f,%.6f,%.6f,%.6f\n' % r)


if __name__ == '__main__':
    main(sys.argv[1:])
