#!/bin/bash
# Non-timed extras of a measurement point, one build at a time (never run during a timed step).
# Usage: extra_run.sh <build> <outdir> <mode> [probe=0|1]
#   mode sp3            : 1 Speedometer run (10 iterations) with JSC_logGC=1 and WEBKIT_GC_DOM_LOG_DEFERRED_WORK=1
#   mode spec|spec-allwrapped : the HTML spec page ($GCDOM_MEASURE_HOME/src/htmlspec/<mode>.html), 60 s settle,
#                         3 forced full GCs, same logging, then a footprint of this run's WebContent processes
#   probe=1             : also attach lldb ($GCDOM_PROBE_SCRIPT, default pinprobe.lldb next to this script) to
#                         this run's WebContent processes, found by the marker env var GCDOM_MEASURE_PROBE, and
#                         log GCDOMHeap list sizes at every GC end. With probe=1 the logGC timings are perturbed;
#                         use them only for list sizes.
# Environment: GCDOM_MEASURE_HOME (required; holds src/ and venv/, see run_m2.sh),
#   GCDOM_PROBE_SCRIPT (optional lldb command file), GCDOM_EXTRA_PORT (http port for the spec pages, default 8766).
# Outputs in <outdir>: gc-log.txt (logGC + deferred-work lines; feed to parse_gclog.py and parse_drain.py),
#   sp3.json/sp3.log or mb-stdout.txt/footprint-final.txt, lldb-<pid>.txt with probe=1 (feed to parse_probe.py).
SC=$(cd "$(dirname "$0")" && pwd)
if [ $# -lt 3 ] || [ "$1" = -h ] || [ "$1" = --help ]; then sed -n '2,/^SC=/p' "$0" | sed '$d'; exit 2; fi
: "${GCDOM_MEASURE_HOME:?set GCDOM_MEASURE_HOME (holds venv/ and src/; see run_m2.sh)}"
G=$GCDOM_MEASURE_HOME
PROBE_SCRIPT=${GCDOM_PROBE_SCRIPT:-$SC/pinprobe.lldb}
PORT=${GCDOM_EXTRA_PORT:-8766}
BUILD=$(cd "$1" && pwd) || exit 1; OUT=$2; MODE=$3; PROBE=${4:-0}
case "$MODE" in
  sp3) ;;
  spec|spec-allwrapped) [ -f "$G/src/htmlspec/$MODE.html" ] || { echo "missing $G/src/htmlspec/$MODE.html" >&2; exit 1; } ;;
  *) echo "unknown mode '$MODE' (sp3, spec, spec-allwrapped)" >&2; exit 2 ;;
esac
[ "$PROBE" != 1 ] || [ -f "$PROBE_SCRIPT" ] || { echo "missing lldb script $PROBE_SCRIPT" >&2; exit 1; }
mkdir -p "$OUT"
MARK=gcdom$$x$RANDOM
export __XPC_GCDOM_MEASURE_PROBE=$MARK __XPC_JSC_logGC=1 __XPC_WEBKIT_GC_DOM_LOG_DEFERRED_WORK=1
ours() { ps -wwE -p "$1" 2>/dev/null | grep -q "GCDOM_MEASURE_PROBE=$MARK"; }
probe_loop() { # attach to marked WebContent processes until $OUT/stop exists
  local att=" "
  while [ ! -e "$OUT/stop" ]; do
    for p in $(pgrep -f "$BUILD/WebKit.framework.*WebContent"); do
      case "$att" in *" $p "*) continue;; esac
      if ours $p; then
        att="$att$p "
        lldb -b -p $p -s "$PROBE_SCRIPT" > "$OUT/lldb-$p.txt" 2>&1 &
      fi
    done
    sleep 0.2
  done
}
rm -f "$OUT/stop"; : > "$OUT/gc-log.txt"
if [ "$PROBE" = 1 ]; then probe_loop & PL=$!; fi
if [ "$MODE" = sp3 ]; then
  "$SC/run_sp3.sh" "$BUILD" "$OUT/sp3.json" 1 > "$OUT/sp3.log" 2> "$OUT/gc-log.txt"
  echo "benchmark exit=$?" >> "$OUT/sp3.log"
else
  /usr/bin/python3 -I -m http.server --bind 127.0.0.1 --directory "$G/src/htmlspec" $PORT > "$OUT/httpd.log" 2>&1 &
  HTTPD=$!; sleep 1
  env DYLD_FRAMEWORK_PATH="$BUILD" DYLD_LIBRARY_PATH="$BUILD" __XPC_DYLD_FRAMEWORK_PATH="$BUILD" __XPC_DYLD_LIBRARY_PATH="$BUILD" \
    "$BUILD/MiniBrowser.app/Contents/MacOS/MiniBrowser" --url "http://127.0.0.1:$PORT/$MODE.html" > "$OUT/mb-stdout.txt" 2>> "$OUT/gc-log.txt" &
  MB=$!
  sleep 60
  for i in 1 2 3; do echo "=== M0 FORCED FULL GC $i (all processes) ===" >> "$OUT/gc-log.txt"; notifyutil -p com.apple.WebKit.fullGC; sleep 6
    echo "=== M0 END FORCED FULL GC $i ===" >> "$OUT/gc-log.txt"; done
  for p in $(pgrep -f "$BUILD/WebKit.framework.*WebContent"); do
    ours $p && footprint -p $p --noCategories >> "$OUT/footprint-final.txt" 2>&1
  done
  kill $MB; sleep 3; kill $HTTPD
fi
touch "$OUT/stop"
[ -n "${PL:-}" ] && wait $PL
# lldb instances exit when their process exits; give them a moment, then make sure none is left.
sleep 5
for f in "$OUT"/lldb-*.txt; do [ -e "$f" ] || continue; p=$(basename "$f" .txt | cut -d- -f2); pkill -f "lldb -b -p $p " 2>/dev/null; done
echo "extra $MODE probe=$PROBE done"
