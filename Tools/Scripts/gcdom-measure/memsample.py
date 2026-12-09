#!/usr/bin/env python3
"""Sample phys_footprint of every process whose command line matches a regex.

Usage: python3 -I memsample.py <regex> <out.csv> [interval_s=0.25] [stopfile]
Writes CSV rows: t_wall, pid, phys_footprint_bytes, lifetime_max_phys_footprint_bytes, cpu_ns
Stops when <stopfile> exists (or on SIGINT/SIGTERM).
phys_footprint is the same number `footprint`/Activity Monitor "Memory" reports.
"""
import ctypes, ctypes.util, os, re, signal, subprocess, sys, time

libc = ctypes.CDLL(ctypes.util.find_library('c'), use_errno=True)
RUSAGE_INFO_V4 = 4
class RU(ctypes.Structure):
    _fields_ = [('uuid', ctypes.c_uint8 * 16), ('f', ctypes.c_uint64 * 64)]

def rusage(pid):
    ru = RU()
    if libc.proc_pid_rusage(pid, RUSAGE_INFO_V4, ctypes.byref(ru)) != 0:
        return None
    f = ru.f
    return f[7], f[28], f[0] + f[1]   # phys_footprint, lifetime_max_phys_footprint, user+sys (mach abs units = ns on arm64? see note)

pattern, out = sys.argv[1], sys.argv[2]
interval = float(sys.argv[3]) if len(sys.argv) > 3 else 0.25
stopfile = sys.argv[4] if len(sys.argv) > 4 else None
stop = False
def handler(*_):
    global stop; stop = True
signal.signal(signal.SIGINT, handler); signal.signal(signal.SIGTERM, handler)

pids, last_scan = [], 0
with open(out, 'w') as f:
    f.write('t,pid,phys_footprint,lifetime_max_phys_footprint,cpu_time\n')
    while not stop and not (stopfile and os.path.exists(stopfile)):
        now = time.time()
        if now - last_scan > 1.0:
            r = subprocess.run(['/usr/bin/pgrep', '-f', pattern], capture_output=True, text=True)
            pids = [int(x) for x in r.stdout.split()]
            last_scan = now
        for pid in pids:
            v = rusage(pid)
            if v:
                f.write(f'{now:.3f},{pid},{v[0]},{v[1]},{v[2]}\n')
        f.flush()
        time.sleep(interval)
