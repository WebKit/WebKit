#!/bin/bash
# GC DOM measurement set (GCDOMPlan section 9): build A against build B, interleaved in one session.
# M2 compared flag off (A) with flag on (B) at one revision; M3 compares two revisions (e.g. the Phase 3
# exit with the Phase 4 tip). Follow with analyze_m2.sh (CPU heavy, offline), or use go_measure.sh for
# the whole sequence. README in this directory has the M2 and M3 command lines.
#
# Usage: run_m2.sh <build-A> <build-B> <outdir> [sp3_rounds=10] [mem_rounds=3] [gc_rounds=2] [profile_rounds=2] [profile_count=2]
#   build-A, build-B: CMake Release builds with MiniBrowser (e.g. <worktree>/WebKitBuild/cmake-mac/Release).
#
# Prerequisites, under $GCDOM_MEASURE_HOME (one-time):
#   venv/                python3 venv with pyobjc-core, pyobjc-framework-Cocoa, pyobjc-framework-Quartz
#                        (run-benchmark's macOS drivers import objc)
#   src/Speedometer3.1   git clone --depth 1 -b release/3.1 https://github.com/WebKit/Speedometer.git
#   src/htmlspec         https://html.spec.whatwg.org/ and its subresources rewritten to local paths
#                        (spec.html), plus spec-allwrapped.html (spec.html + a script that keeps a JS
#                        reference to every node). M0.md section 4 describes how they were made.
# Optional environment:
#   GCDOM_PAUSE_FILE     while this file exists, wait before starting the next timed step.
#   GCDOM_NAMES          two labels for A and B, used in the log (default "off on"; M3: "p3 p4").
#
# Ordering is ABBA per pair of rounds (A B, B A, A B, ...) to cancel linear drift. Before each step the
# script waits (up to 3 minutes) for the 1-minute load average to drop below 3 and logs it.
# Steps: Speedometer 3.1 score runs, phys_footprint sampling, xctrace Time Profiler sessions, and
# forced full GCs on the single-page HTML spec (plain and all-wrapped) with JSC_logGC.
set -u
SC=$(cd "$(dirname "$0")" && pwd)
if [ $# -lt 3 ] || [ "$1" = -h ] || [ "$1" = --help ]; then sed -n '2,/^set -u/p' "$0" | sed '$d'; exit 2; fi
: "${GCDOM_MEASURE_HOME:?set GCDOM_MEASURE_HOME (see the header of this script)}"
read -r -a NAMES <<< "${GCDOM_NAMES:-off on}"
[ ${#NAMES[@]} -eq 2 ] || { echo "GCDOM_NAMES must be two labels, got '${GCDOM_NAMES:-}'" >&2; exit 2; }
A=$(cd "$1" && pwd); B=$(cd "$2" && pwd); OUT=$3
NSP=${4:-10}; NMEM=${5:-3}; NGC=${6:-2}; NPROF=${7:-2}; PROFCOUNT=${8:-2}
mkdir -p "$OUT"/{sp3,memory,profile,gcspec}
LOG=$OUT/run_m2.log
log() { echo "$(date '+%F %T') $*" | tee -a "$LOG"; }
build() { [ "$1" = A ] && echo "$A" || echo "$B"; }
order() { [ $(( $1 % 2 )) -eq 1 ] && echo "A B" || echo "B A"; }
quiet() {
  if [ -n "${GCDOM_PAUSE_FILE:-}" ]; then
    while [ -e "$GCDOM_PAUSE_FILE" ]; do sleep 30; done
  fi
  local t=0 l
  while :; do
    l=$(sysctl -n vm.loadavg | awk '{print $2}')
    if awk "BEGIN{exit !($l < 3.0)}"; then break; fi
    [ $t -ge 180 ] && { log "WARNING load still $l after 180 s; continuing"; break; }
    sleep 10; t=$((t + 10))
  done
  log "load $(sysctl -n vm.loadavg) before $*  [top other procs: $(ps -Ao pcpu,comm -r | sed -n '2,4p' | awk '{printf "%s:%s ", $1, $2}')]"
}

log "A (${NAMES[0]}) = $A"
log "B (${NAMES[1]}) = $B"
for s in A B; do
  git -C "$(build $s)" rev-parse HEAD > "$OUT/$s.commit" 2>/dev/null || true
done
printf '%s %s\n' "${NAMES[0]}" "${NAMES[1]}" > "$OUT/names"

# 1. Speedometer score runs: NSP rounds, 1 run (10 iterations) per build per round.
for i in $(seq 1 "$NSP"); do
  for s in $(order $i); do
    n=$(printf %02d $i)
    quiet "sp3 $s round $n"
    "$SC/run_sp3.sh" "$(build $s)" "$OUT/sp3/$s-$n.json" 1 > "$OUT/sp3/$s-$n.log" 2>&1
    rc=$?
    if [ $rc -ne 0 ] || [ ! -s "$OUT/sp3/$s-$n.json" ]; then
      log "sp3 $s $n failed rc=$rc; retrying once"
      quiet "sp3 $s round $n retry"
      "$SC/run_sp3.sh" "$(build $s)" "$OUT/sp3/$s-$n.json" 1 > "$OUT/sp3/$s-$n.retry.log" 2>&1
      rc=$?
    fi
    log "sp3 $s $n rc=$rc"
  done
done

# 2. Memory: NMEM rounds, 1 run per build per round, sampled at 4 Hz.
for i in $(seq 1 "$NMEM"); do
  for s in $(order $i); do
    n=$(printf %02d $i)
    quiet "mem $s round $n"
    "$SC/mem_sp3.sh" "$(build $s)" "$OUT/memory/$s-$n" 1
    log "mem $s $n done"
  done
done

# 3. Time profiles: NPROF rounds, one PROFCOUNT-run profiled session per build per round. Each
#    benchmark process is one sample for the per-bucket Welch intervals (analyze_m2.sh).
for i in $(seq 1 "$NPROF"); do
  for s in $(order $i); do
    n=$(printf %02d $i)
    quiet "profile $s round $n"
    "$SC/profile_sp3.sh" "$(build $s)" "$OUT/profile/$s-$n" "$PROFCOUNT"
    log "profile $s $n done: $(tail -1 "$OUT/profile/$s-$n/sp3-profiled.log")"
  done
done

# 4. GC on the single-page HTML spec, both variants, NGC rounds each, interleaved.
for page in spec spec-allwrapped; do
  for i in $(seq 1 "$NGC"); do
    for s in $(order $i); do
      n=$(printf %02d $i)
      quiet "gcspec $page $s round $n"
      "$SC/gc_spec.sh" "$(build $s)" "$OUT/gcspec/$page-$s-$n" 60 5 $page.html
      python3 -I "$SC/parse_gclog.py" "$OUT/gcspec/$page-$s-$n/gc-log.txt" --csv "$OUT/gcspec/$page-$s-$n/gc-collections.csv" \
        > "$OUT/gcspec/$page-$s-$n/gc-summary.txt" 2>&1
      log "gcspec $page $s $n done"
    done
  done
done
log "timing-sensitive steps done; run analyze_m2.sh $A $B $OUT"
touch "$OUT/measure.done"
