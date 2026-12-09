#!/usr/bin/env python3
"""Leak matrix over several run-webkit-tests --world-leaks results directories of two builds.
Usage: leak_matrix.py A:dir1 A:dir2 ... B:dir3 B:dir4 ...
  Each argument is <side>:<results dir>. Exactly two side labels; the first one seen is the baseline (A).
  M2: off:dir off:dir on:dir on:dir.  M3: p3:dir ... p4:dir ...
Classifies every test that leaked in some run by (A runs leaked, B runs leaked) and lists the tests that leak
in every B run but never in A (with B's disallowed GC DOM pins), the reverse, and the intermittent B-only ones."""
import json, sys, collections
args = sys.argv[1:]
if not args or args[0] in ('-h', '--help'):
    print(__doc__); sys.exit(0 if args else 2)
def load(d):
    t = open(d + '/full_results.json').read()
    if t.lstrip().startswith('ADD_RESULTS'): t = t[t.index('(') + 1:t.rindex(')')]
    j = json.loads(t); out = {}
    def walk(node, path):
        if 'actual' in node and isinstance(node['actual'], str): out['/'.join(path)] = node; return
        for k, v in node.items(): walk(v, path + [k])
    walk(j['tests'], []); return j, out
if any(':' not in a for a in args):
    sys.exit('every argument must be <side>:<results dir>')
sides = list(dict.fromkeys(a.split(':', 1)[0] for a in args))
if len(sides) != 2:
    sys.exit(f'need exactly two side labels, got {sides}')
SA, SB = sides
runs = [(a.split(':', 1)[0], a.split(':', 1)[1], *load(a.split(':', 1)[1])) for a in args]
leaks = collections.defaultdict(lambda: collections.Counter()); pins = collections.defaultdict(set); actual = collections.defaultdict(list)
crashes = collections.defaultdict(list); tries = collections.Counter()
for side, d, j, tests in runs:
    nleak = 0; tries[side] += 1
    for t, n in tests.items():
        toks = n['actual'].split()
        if 'LEAK' in toks:
            leaks[t][side] += 1; nleak += 1
            for p in n.get('gc_dom_pins', []):
                if not p.get('allowed', True): pins[t].add(f"{p['type']}x{p['pins']}")
        if 'CRASH' in toks: crashes[t].append(f'{side}:{n["actual"]}')
        actual[t].append(f"{side}:{n['actual']}")
    allpins = collections.Counter(p['type'] for n in tests.values() for p in n.get('gc_dom_pins', []) if not p.get('allowed', True))
    print(f"{side} {d.rstrip('/').rsplit('/',1)[-1]}: passes {j.get('num_passes')}, tests that leaked on some try {nleak}, every-try leaks "
          f"{sum(1 for n in tests.values() if n['actual'].split() and all(x == 'LEAK' for x in n['actual'].split()))}, crashes "
          f"{sum(1 for n in tests.values() if 'CRASH' in n['actual'].split())}, disallowed pin types {dict(allpins)}")
na, nb = tries[SA], tries[SB]
cls = collections.defaultdict(list)
for t, c in leaks.items():
    key = (c[SA], c[SB]); cls[key].append(t)
print(f'\nleaking tests by ({SA} runs leaked / {na}, {SB} runs leaked / {nb}):')
for key in sorted(cls, key=lambda k: (-k[1], k[0])):
    print(f'  {SA} {key[0]}/{na}, {SB} {key[1]}/{nb}: {len(cls[key])}')
print(f'\n{SB} in every {SB} run, never {SA} (consistent {SB}-only):')
for t in sorted(cls.get((0, nb), [])): print(f'  {t}  {" ".join(actual[t])}' + (f'  disallowed pins: {", ".join(sorted(pins[t]))}' if pins[t] else ''))
print(f'\n{SA} in every {SA} run, never {SB}:')
for t in sorted(cls.get((na, 0), [])): print(f'  {t}  {" ".join(actual[t])}')
print(f'\n{SB}-only, some {SB} runs:')
for k in sorted(cls):
    if k[0] == 0 and 0 < k[1] < nb:
        for t in sorted(cls[k]): print(f'  {t}  {" ".join(actual[t])}' + (f'  disallowed pins: {", ".join(sorted(pins[t]))}' if pins[t] else ''))
print(f'\nunion: {SB}-only {sum(len(v) for k, v in cls.items() if k[0] == 0)}, {SA}-only {sum(len(v) for k, v in cls.items() if k[1] == 0)}, both {sum(len(v) for k, v in cls.items() if k[0] and k[1])}')
print('crashes:', dict(crashes) or 'none')
