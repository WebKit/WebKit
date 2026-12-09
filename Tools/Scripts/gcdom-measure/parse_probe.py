#!/usr/bin/env python3
"""Summarize pinprobe.lldb output (list sizes at each GCDOMHeap::reconcileAtGCEnd). Usage: parse_probe.py dir [dir ...]
Per process with >= 1 GC end: count by scope, pin-list size (max, mean, at Full), young pins, weak/conditional/
pending-activity/death-callback list sizes (max), compaction count (last), and the pin-list append and construction
counters (GCDOMHeap.cpp g_gcDOM*, cumulative, at the last GC end; RootedNodeVectorRegistrationCount: NodeVectors that
went out of line and registered with the heap, P5-pins). The counters count only in a build with
-DGC_DOM_MEASUREMENT_COUNTERS=1 (GCDOMHeap.cpp); the unpinned-construction counter is gone and shows as "-".
The input dirs are extra_run.sh outdirs run with probe=1 (lldb-<pid>.txt from pinprobe.lldb). A field the
probe did not print (e.g. a member renamed after the build changed) shows as "-"."""
import re, sys, glob, os, statistics as st
if len(sys.argv) < 2 or sys.argv[1] in ('-h', '--help'):
    print(__doc__); sys.exit(0 if len(sys.argv) > 1 else 2)
F = ['m_pins.m_size', 'm_youngPinsBegin', 'm_weak.m_size', 'm_conditional.m_size', 'm_pendingActivity.m_size', 'm_deathCallbacks.m_size', 'm_pinListCompactionCount']
for d in sys.argv[1:]:
    print(f'== {d}')
    for f in sorted(glob.glob(os.path.join(d, 'lldb-*.txt'))):
        t = open(f, errors='replace').read()
        recs = []
        for blk in re.split(r'\(JSC::CollectionScope\) scope = ', t)[1:]:
            r = {'scope': blk.split()[0]}
            for k in F:
                m = re.search(re.escape('this->' + k) + r' = (\d+)', blk)
                r[k] = int(m.group(1)) if m else None
            recs.append(r)
        if not recs: continue
        full = [r for r in recs if r['scope'] == 'Full']; eden = [r for r in recs if r['scope'] == 'Eden']
        vals = lambda k, rs=recs: [r[k] for r in rs if r[k] is not None]
        mx = lambda k, rs=recs: max(vals(k, rs)) if vals(k, rs) else '-'
        mean = lambda xs: f'{st.mean(xs):.0f}' if xs else '-'
        pins = vals('m_pins.m_size')
        young = [r['m_pins.m_size'] - r['m_youngPinsBegin'] for r in recs if r['m_pins.m_size'] is not None and r['m_youngPinsBegin'] is not None]
        last = recs[-1]['m_pinListCompactionCount']
        # Process-wide counters (GCDOMHeap.cpp), cumulative: the last GC end's values.
        counters = {}
        for name in ('PinListAppendCount', 'PinnedConstructionCount', 'UnpinnedConstructionCount', 'RootedNodeVectorRegistrationCount'):
            found = re.findall(r'g_gcDOM' + name + r' = \{\s*Value = (\d+)', t)
            counters[name] = int(found[-1]) if found else None
        print(f"  {os.path.basename(f):18s} GCs {len(recs):4d} (Full {len(full)}, Eden {len(eden)})  pins max {mx('m_pins.m_size')} mean {mean(pins)}"
              f" | young pins max {max(young) if young else '-'} mean {mean(young)} | weak max {mx('m_weak.m_size')} | conditional max {mx('m_conditional.m_size')}"
              f" | pendingActivity max {mx('m_pendingActivity.m_size')} | deathCallbacks max {mx('m_deathCallbacks.m_size')} | compactions {'-' if last is None else last}")
        if any(value is not None for value in counters.values()):
            show = lambda value: '-' if value is None else value
            print(f"      pin-list appends {show(counters['PinListAppendCount'])}, constructions pinned {show(counters['PinnedConstructionCount'])}"
                  f" unpinned {show(counters['UnpinnedConstructionCount'])}, out-of-line NodeVectors {show(counters['RootedNodeVectorRegistrationCount'])} (up to the last GC end)")
        if full:
            print(f"      at Full: pins mean {mean(vals('m_pins.m_size', full))} max {mx('m_pins.m_size', full)}; weak mean {mean(vals('m_weak.m_size', full))}")
