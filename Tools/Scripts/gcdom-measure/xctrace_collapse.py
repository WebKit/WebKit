#!/usr/bin/env python3
"""Stream an `xctrace export` of the time-profile table and write collapsed stacks.

Usage:
  xcrun xctrace export --input X.trace \
     --xpath '/trace-toc/run[@number="1"]/data/table[@schema="time-profile"]' \
   | python3 -I xctrace_collapse.py PROC_SUBSTRING > collapsed.tsv

Output lines (tab separated):  pid  thread-name  weight_ns  leaf_binpath  leaf_loadaddr  leaf_addr  frame_leaf;frame;...;frame_root
Each frame is "symbol`binary". Only rows whose process name contains PROC_SUBSTRING are kept.
leaf_addr is the sampled PC (in a tagged-backtrace the leaf is reported as PC|1; non-leaf frames as return address - 1).
"""
import sys, re, collections
import xml.etree.ElementTree as ET

want = sys.argv[1] if len(sys.argv) > 1 else 'WebContent'
ids = {}          # id -> python value
agg = collections.Counter()

def resolve(el, parse):
    r = el.get('ref')
    if r is not None:
        return ids[r]
    v = parse(el)
    i = el.get('id')
    if i is not None:
        ids[i] = v
    return v

def parse_binary(el):
    return (el.get('name') or '?', el.get('path') or '?', el.get('load-addr') or '0x0')

def parse_frame(el):
    name = el.get('name') or el.get('addr') or '?'
    b = el.find('binary')
    bn = resolve(b, parse_binary) if b is not None else ('?', '?', '0x0')
    return (f'{name}`{bn[0]}', bn[1], bn[2], el.get('addr') or '0x0')

def parse_backtrace(el):
    return tuple(resolve(f, parse_frame) for f in el.findall('frame'))

def parse_process(el):
    return el.get('fmt') or ''

def parse_thread(el):
    fmt = el.get('fmt') or ''
    p = el.find('process')
    proc = resolve(p, parse_process) if p is not None else ''
    tname = re.sub(r'\s*0x[0-9a-fA-F]+', '', fmt.split(' (')[0]).strip() or 'thread'
    return (proc, tname)

def parse_int(el):
    try:
        return int(el.text)
    except (TypeError, ValueError):
        return 0

ctx = ET.iterparse(sys.stdin.buffer, events=('end',))
for ev, el in ctx:
    if el.tag != 'row':
        continue
    th = el.find('thread')
    bt = el.find('tagged-backtrace')
    if bt is None:
        bt = el.find('backtrace')
    wt = el.find('weight')
    if th is None:
        el.clear(); continue
    proc, tname = resolve(th, parse_thread)
    # Always resolve the other children so that their ids are registered for later refs.
    stack = resolve(bt, parse_backtrace) if bt is not None else ()
    w = resolve(wt, parse_int) if wt is not None else 1
    for child in el:
        if child.tag not in ('thread', 'backtrace', 'tagged-backtrace', 'weight') and child.get('id') is not None and child.get('ref') is None:
            ids[child.get('id')] = child.text
    if want in proc:
        m = re.search(r'\((\d+)\)', proc)
        pid = m.group(1) if m else proc
        if stack:
            leaf = stack[0]
            a = int(leaf[3], 16)
            a = a & ~1  # tagged-backtrace: the leaf PC carries a low tag bit (PC|1)
            key = (pid, tname, leaf[1], leaf[2], hex(a), ';'.join(f[0] for f in stack))
        else:
            key = (pid, tname, '?', '0x0', '0x0', '')
        agg[key] += w
    el.clear()

out = sys.stdout
for (pid, tname, bp, la, a, stack), w in agg.items():
    out.write(f'{pid}\t{tname}\t{w}\t{bp}\t{la}\t{a}\t{stack}\n')
