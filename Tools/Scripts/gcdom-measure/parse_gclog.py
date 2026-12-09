#!/usr/bin/env python3
"""Parse JSC_logGC=1 output (as captured by gc_spec.sh) into per-collection records.

Usage: python3 -I parse_gclog.py gc-log.txt [--heap 0x...] [--csv out.csv]
Default heap: the one with the largest pre-GC capacity (the page's process).
Each collection: scope (Eden/Full), forced (inside a "M0 FORCED FULL GC" window), heap kb before,
kb after, every world-stopped pause p= (ms), cycle wall time (ms), and the following synchronous
"Full sweep" time if any, the GC-end "epilogue" time (where JSC runs heap observers, among them
GCDOMHeap's), and how many times each GC DOM marking constraint executed (Dpin, Dcon, Dact, Drev
abbreviations in the logGC constraint lists; Dact and Drev exist only in builds that have them).
"""
import re, sys, statistics as st, collections

text = open(sys.argv[1], errors='replace').read()
want = sys.argv[sys.argv.index('--heap') + 1] if '--heap' in sys.argv else None

# Split into segments that start with "[GC<heap>: " or a marker line.
tok = re.compile(r'(\[GC<(0x[0-9a-f]+)>: |=== M0 (END )?FORCED FULL GC (\d+)[^\n]*===)')
pos = [(m.start(), m) for m in tok.finditer(text)]
records = collections.defaultdict(list)
open_cycle = {}
forced = None
for i, (start, m) in enumerate(pos):
    end = pos[i + 1][0] if i + 1 < len(pos) else len(text)
    seg = text[m.end():end]
    if m.group(1).startswith('==='):
        forced = None if m.group(3) else int(m.group(4))
        continue
    heap = m.group(2)
    if seg.startswith('START'):
        mm = re.match(r'START (\S+) ([\d.]+)kb => (Full|Eden)Collection', seg)
        open_cycle[heap] = dict(heap=heap, conductor=mm.group(1) if mm else '?', kb_before=float(mm.group(2)) if mm else 0,
                                scope=mm.group(3) if mm else '?', pauses=[], forced=forced, sweep_ms=None,
                                epilogue_ms=None, constraints=collections.Counter())
    if seg.startswith('Full sweep'):
        mm = re.search(r'Full sweep: ([\d.]+)kb => ([\d.]+)kb, ([\d.]+)ms', seg)
        if mm and records[heap]:
            records[heap][-1]['sweep_ms'] = float(mm.group(3))
        continue
    if seg.startswith('epilogue'):
        mm = re.match(r'epilogue ([\d.]+)ms', seg)
        if mm and records[heap] and records[heap][-1]['epilogue_ms'] is None:
            records[heap][-1]['epilogue_ms'] = float(mm.group(1))
        continue
    c = open_cycle.get(heap)
    if c is None:
        continue
    c['constraints'].update(re.findall(r'D(?:pin|con|act|rev)', seg))
    # "p=" is a world-stopped pause; "tp=" is the scheduler's target pause and must not match.
    c['pauses'] += [float(x) for x in re.findall(r'(?<![a-z])p=([\d.]+)ms', seg)]
    mm = re.search(r'=> ([\d.]+)kb, p=[\d.]+ms \(max [\d.]+\), cycle ([\d.]+)ms END\]', seg)
    if mm:
        c['kb_after'] = float(mm.group(1)); c['cycle_ms'] = float(mm.group(2))
        records[heap].append(c); del open_cycle[heap]

if not records:
    sys.exit('no collections found')
if want is None:
    want = max(records, key=lambda h: max(r['kb_before'] for r in records[h]))
recs = records[want]
print(f'heap {want}: {len(recs)} collections (other heaps: ' + ', '.join(f'{h}:{len(v)}' for h, v in records.items() if h != want) + ')')
print(f"{'#':>3} {'scope':5} {'forced':>6} {'kb_before':>10} {'kb_after':>10} {'npause':>6} {'max_p_ms':>8} {'sum_p_ms':>8} {'cycle_ms':>8} {'sweep_ms':>8}")
for i, r in enumerate(recs):
    sw = '' if r['sweep_ms'] is None else f"{r['sweep_ms']:.3f}"
    print(f"{i:3d} {r['scope']:5} {str(r['forced'] or ''):>6} {r['kb_before']:10.0f} {r['kb_after']:10.0f} {len(r['pauses']):6d} {max(r['pauses']):8.3f} {sum(r['pauses']):8.3f} {r['cycle_ms']:8.3f} {sw:>8}")

def summ(name, xs):
    if not xs:
        print(f'{name}: none'); return
    sd = st.stdev(xs) if len(xs) > 1 else 0
    print(f'{name}: n={len(xs)} mean={st.mean(xs):.3f} stdev={sd:.3f} min={min(xs):.3f} max={max(xs):.3f}')

forcedr = [r for r in recs if r['forced']]
natural = [r for r in recs if not r['forced']]
summ('forced full: max pause ms', [max(r['pauses']) for r in forcedr])
summ('forced full: cycle ms', [r['cycle_ms'] for r in forcedr])
summ('forced full: sync sweep ms', [r['sweep_ms'] for r in forcedr if r['sweep_ms'] is not None])
summ('forced full: cycle+sweep ms', [r['cycle_ms'] + (r['sweep_ms'] or 0) for r in forcedr])
summ('natural (load/idle) all pauses ms', [p for r in natural for p in r['pauses']])
summ('natural full: cycle ms', [r['cycle_ms'] for r in natural if r['scope'] == 'Full'])
summ('natural eden: cycle ms', [r['cycle_ms'] for r in natural if r['scope'] == 'Eden'])
summ('all: epilogue ms', [r['epilogue_ms'] for r in recs if r['epilogue_ms'] is not None])
for name in ('Dpin', 'Dcon', 'Dact', 'Drev'):
    summ(f'all: {name} executions per collection', [r['constraints'][name] for r in recs])
if '--csv' in sys.argv:
    with open(sys.argv[sys.argv.index('--csv') + 1], 'w') as f:
        f.write('index,scope,forced,kb_before,kb_after,npauses,max_pause_ms,sum_pause_ms,cycle_ms,sweep_ms,epilogue_ms,Dpin,Dcon,Dact,Drev,pauses_ms\n')
        for i, r in enumerate(recs):
            f.write(f"{i},{r['scope']},{r['forced'] or ''},{r['kb_before']},{r['kb_after']},{len(r['pauses'])},{max(r['pauses'])},{sum(r['pauses']):.4f},{r['cycle_ms']},{'' if r['sweep_ms'] is None else r['sweep_ms']},{'' if r['epilogue_ms'] is None else r['epilogue_ms']},{r['constraints']['Dpin']},{r['constraints']['Dcon']},{r['constraints']['Dact']},{r['constraints']['Drev']},{' '.join(map(str, r['pauses']))}\n")
