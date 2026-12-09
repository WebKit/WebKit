#!/usr/bin/env python3
"""Inline-aware symbolization of leaf PCs from xctrace_collapse.py output.

Usage: python3 -I symbolize_leaves.py collapsed.tsv BUILD_DIR leaf-inline.tsv
For every distinct leaf (binary, load address, PC) whose binary lives under BUILD_DIR, runs
`atos -i` (which follows the build's N_OSO debug map into the object files) and writes
   binpath  loadaddr  pc  frame_innermost|frame|...|containing_function
"""
import collections, subprocess, sys, os, re, tempfile
src, build, out = sys.argv[1], os.path.realpath(sys.argv[2]), sys.argv[3]
groups = collections.defaultdict(set)
for line in open(src):
    pid, th, w, bp, la, a, stack = line.rstrip('\n').split('\t', 6)
    if bp.startswith(build):
        groups[(bp, la)].add(a)
strip = re.compile(r' \(in [^)]*\)( \([^)]*\))?$')
with open(out, 'w') as f:
    for (bp, la), addrs in groups.items():
        addrs = sorted(addrs)
        # atos prints nothing for some PCs and blank-line-separates others inconsistently, so a
        # sentinel address beyond the image (echoed back verbatim) follows every PC.
        sentinel = hex(int(la, 16) + 0x7fffffff0)
        with tempfile.NamedTemporaryFile('w', delete=False) as tf:
            for a in addrs:
                tf.write(a + '\n' + sentinel + '\n')
        r = subprocess.run(['atos', '-i', '-o', bp, '-l', la, '-f', tf.name], capture_output=True, text=True)
        os.unlink(tf.name)
        blocks, cur = [], []
        for l in r.stdout.split('\n'):
            l = l.strip()
            if l == sentinel:
                blocks.append(cur); cur = []
            elif l:
                cur.append(l)
        if len(blocks) != len(addrs):
            print(f'warning: {bp} {la}: {len(addrs)} addrs but {len(blocks)} atos blocks; skipping', file=sys.stderr)
            continue
        for a, b in zip(addrs, blocks):
            frames = [strip.sub('', l) for l in b if not l.startswith('0x')]
            if frames:
                f.write(f"{bp}\t{la}\t{a}\t{'|'.join(frames)}\n")
        print(f'{os.path.basename(bp)} @{la}: {len(addrs)} leaf PCs', file=sys.stderr)
