#!/bin/bash
# One whole measurement point, build A against build B: the timed set (run_m2.sh), the non-timed extras
# (extra_run.sh, one build at a time), their summaries, then the offline analysis (analyze_m2.sh).
# M2 ran this sequence as go_m2.sh; README in this directory has the M2 and M3 command lines.
#
# Usage: go_measure.sh <build-A> <build-B> <outdir> [sp3_rounds mem_rounds gc_rounds profile_rounds profile_count]
#   The rounds are passed to run_m2.sh; the default is M2's "12 4 2 3 2".
# Environment:
#   GCDOM_MEASURE_HOME   required (venv/ and src/, see run_m2.sh)
#   GCDOM_PAUSE_FILE     while this file exists, wait before each step (run_m2.sh also waits before each timed step)
#   GCDOM_NAMES          labels of A and B (default "off on"): see run_m2.sh
#   GCDOM_STEPS          which steps to run, in this order: any of "timed extras summary analyze" (default all),
#                        e.g. GCDOM_STEPS="summary analyze" to redo the offline part of a finished run
#   KEEP_TRACES=1        passed to analyze_m2.sh
# Writes <outdir>/go.log (this driver, run_m2.sh and the extras), <outdir>/analyze.log, and touches
# <outdir>/go.done at the end. Extras go to <outdir>/extra/{log,probe}-<mode>-<A|B>/, their summaries to
# <outdir>/extra/{gcsp3,drain,probe}-summary.txt.
set -u
SC=$(cd "$(dirname "$0")" && pwd)
if [ $# -lt 3 ] || [ "$1" = -h ] || [ "$1" = --help ]; then sed -n '2,/^set -u/p' "$0" | sed '$d'; exit 2; fi
: "${GCDOM_MEASURE_HOME:?set GCDOM_MEASURE_HOME (see run_m2.sh)}"
export GCDOM_MEASURE_HOME
A=$(cd "$1" && pwd) || exit 1; B=$(cd "$2" && pwd) || exit 1; OUT=$3; shift 3
ROUNDS=("$@"); [ ${#ROUNDS[@]} -gt 0 ] || ROUNDS=(12 4 2 3 2)
STEPS=" ${GCDOM_STEPS:-timed extras summary analyze} "
read -r -a NAMES <<< "${GCDOM_NAMES:-off on}"
[ ${#NAMES[@]} -eq 2 ] || { echo "GCDOM_NAMES must be two labels, got '${GCDOM_NAMES:-}'" >&2; exit 2; }
mkdir -p "$OUT/extra"
GOLOG=$OUT/go.log
step() { case "$STEPS" in *" $1 "*) return 0;; esac; return 1; }
waitpause() { [ -z "${GCDOM_PAUSE_FILE:-}" ] && return; while [ -e "$GCDOM_PAUSE_FILE" ]; do sleep 30; done; }
build() { [ "$1" = A ] && echo "$A" || echo "$B"; }
name() { [ "$1" = A ] && echo "${NAMES[0]}" || echo "${NAMES[1]}"; }
echo "go_measure start $(date): A=$A B=$B names=${NAMES[*]} rounds=${ROUNDS[*]} steps=$STEPS" >> "$GOLOG"

if step timed; then
  waitpause
  "$SC/run_m2.sh" "$A" "$B" "$OUT" "${ROUNDS[@]}" >> "$GOLOG" 2>&1
  echo "timed done $(date)" >> "$GOLOG"
fi

if step extras; then
  for s in A B; do
    for m in sp3 spec spec-allwrapped; do waitpause; "$SC/extra_run.sh" "$(build $s)" "$OUT/extra/log-$m-$s" $m 0 >> "$GOLOG" 2>&1; done
    for m in sp3 spec; do waitpause; "$SC/extra_run.sh" "$(build $s)" "$OUT/extra/probe-$m-$s" $m 1 >> "$GOLOG" 2>&1; done
  done
  echo "extras done $(date)" >> "$GOLOG"
fi

if step summary; then
  X=$OUT/extra
  stats=(); drains=(); probes=()
  for s in A B; do
    d=$X/log-sp3-$s
    if [ -s "$d/gc-log.txt" ]; then
      python3 -I "$SC/parse_gclog.py" "$d/gc-log.txt" --csv "$d/gc-collections.csv" > "$d/gc-summary.txt" 2>&1
      [ -s "$d/gc-collections.csv" ] && stats+=("sp3-$(name $s)=$d/gc-collections.csv")
    fi
    for kind in log probe; do
      for m in sp3 spec spec-allwrapped; do
        d=$X/$kind-$m-$s
        [ -s "$d/gc-log.txt" ] && drains+=("$kind-$m-$(name $s)=$d/gc-log.txt")
        [ $kind = probe ] && [ -d "$d" ] && probes+=("$d")
      done
    done
  done
  [ ${#stats[@]} -gt 0 ] && python3 -I "$SC/gcsp3_stats.py" "${stats[@]}" > "$X/gcsp3-summary.txt" 2>&1
  [ ${#drains[@]} -gt 0 ] && python3 -I "$SC/parse_drain.py" "${drains[@]}" > "$X/drain-summary.txt" 2>&1
  [ ${#probes[@]} -gt 0 ] && python3 -I "$SC/parse_probe.py" "${probes[@]}" > "$X/probe-summary.txt" 2>&1
  echo "summaries done $(date): $X/{gcsp3,drain,probe}-summary.txt" >> "$GOLOG"
fi

if step analyze; then
  waitpause
  "$SC/analyze_m2.sh" "$A" "$B" "$OUT" >> "$OUT/analyze.log" 2>&1
  echo "analysis done $(date)" >> "$GOLOG"
fi
touch "$OUT/go.done"
