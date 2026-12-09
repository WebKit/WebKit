#!/usr/bin/env python3
"""Compare two run-webkit-tests --world-leaks results directories (A, then B).
Usage: leak_compare.py [--names A B] A_results_dir B_results_dir      (default names: off on)
Lists the tests that leaked only in B, only in A, and in both (with the disallowed GC DOM pins B reported),
then crashes and unexpected non-leak failures per side."""
import json, sys, collections
args = sys.argv[1:]
if len(args) < 2 or args[0] in ('-h', '--help'):
    print(__doc__); sys.exit(0 if args else 2)
names = ['off', 'on']
if args[0] == '--names':
    names = args[1:3]; args = args[3:]
if len(args) != 2 or len(names) != 2:
    print(__doc__); sys.exit(2)
def load(d):
    t = open(d + '/full_results.json').read()
    t = t[t.index('(') + 1:t.rindex(')')] if t.lstrip().startswith('ADD_RESULTS') else t
    j = json.loads(t); out = {}
    def walk(node, path):
        if 'actual' in node and isinstance(node['actual'], str):
            out['/'.join(path)] = node; return
        for k, v in node.items(): walk(v, path + [k])
    walk(j['tests'], [])
    return j, out
data = [load(d) for d in args]
leak = []; crash = []; fail = []
for (j, tests) in data:
    lk = {t: n['actual'] for t, n in tests.items() if 'LEAK' in n['actual'].split()}
    leak.append(lk)
    crash.append({t: n['actual'] for t, n in tests.items() if 'CRASH' in n['actual'].split()})
    fail.append({t: n['actual'] for t, n in tests.items() if n.get('report') == 'REGRESSION' and not set(n['actual'].split()) <= {'PASS', 'LEAK'}})
    print(f"{names[len(leak)-1]}: {j.get('num_passes')} passes, {j.get('num_regressions')} regressions, {j.get('num_flaky')} flaky, tests listed {len(tests)}; "
          f"leaking (any try) {len(lk)}, persistent (every try leaked) {sum(1 for a in lk.values() if all(x == 'LEAK' for x in a.split()))}, crashes {len(crash[-1])}")
def bydir(s):
    c = collections.Counter('/'.join(t.split('/')[:2]) for t in s); return ', '.join(f'{k} {v}' for k, v in c.most_common())
b_only = sorted(set(leak[1]) - set(leak[0])); a_only = sorted(set(leak[0]) - set(leak[1])); both = sorted(set(leak[0]) & set(leak[1]))
print(f'\nleaking {names[1]} only: {len(b_only)}  ({bydir(b_only)})')
for t in b_only:
    n = data[1][1][t]; pins = ', '.join(f"{x['type']}x{x['pins']}" for x in n.get('gc_dom_pins', []) if not x.get('allowed', True))
    print(f'  {t}  [{leak[1][t]}]' + (f'  disallowed pins: {pins}' if pins else ''))
print(f'\nleaking {names[0]} only: {len(a_only)}  ({bydir(a_only)})')
for t in a_only: print(f'  {t}  [{leak[0][t]}]')
print(f'\nleaking in both: {len(both)}')
for t in both: print(f'  {t}  [{names[0]}: {leak[0][t]}; {names[1]}: {leak[1][t]}]')
for i, n in enumerate(names):
    print(f'\ncrashes {n}: {len(crash[i])}'); [print(f'  {t} [{a}]') for t, a in sorted(crash[i].items())]
    print(f'unexpected non-leak failures {n}: {len(fail[i])}'); [print(f'  {t} [{a}]') for t, a in sorted(fail[i].items())]
