#!/bin/bash
# Usage: gc_spec.sh <build-dir> <outdir> [settle_seconds=60] [forced_full_gcs=5] [page=spec.html or spec-allwrapped.html]
# Loads the hermetic single-page HTML spec copy in the built MiniBrowser with JSC_logGC=1,
# lets it settle, then forces synchronous full collections via the
# com.apple.WebKit.fullGC notification (WebCore::registerMemoryReleaseNotifyCallbacks ->
# GarbageCollectionController::garbageCollectNow -> heap.collectNow(Sync, Full)).
SC=$(cd "$(dirname "$0")" && pwd)
: "${GCDOM_MEASURE_HOME:?set GCDOM_MEASURE_HOME (holds venv/ and src/; see run_m2.sh)}"
G=$GCDOM_MEASURE_HOME
BUILD=$(cd "$1" && pwd); OUT=$2; SETTLE=${3:-60}; NFULL=${4:-5}; PAGEFILE=${5:-spec.html}
PORT=8765
mkdir -p "$OUT"; rm -f "$OUT/stop"
pkill -x MiniBrowser; sleep 1
/usr/bin/python3 -I -m http.server --bind 127.0.0.1 --directory $G/src/htmlspec $PORT > "$OUT/httpd.log" 2>&1 &
HTTPD=$!
sleep 1
python3 -I $SC/memsample.py "$BUILD/WebKit.framework.*WebContent" "$OUT/spec-mem.csv" 0.5 "$OUT/stop" &
MEM=$!
: > "$OUT/gc-log.txt"
env DYLD_FRAMEWORK_PATH="$BUILD" DYLD_LIBRARY_PATH="$BUILD" \
    __XPC_DYLD_FRAMEWORK_PATH="$BUILD" __XPC_DYLD_LIBRARY_PATH="$BUILD" \
    __XPC_JSC_logGC=1 \
    "$BUILD/MiniBrowser.app/Contents/MacOS/MiniBrowser" --url "http://127.0.0.1:$PORT/$PAGEFILE" \
    > "$OUT/minibrowser-stdout.txt" 2>> "$OUT/gc-log.txt" &
MB=$!
echo "launch $(date +%s.%N 2>/dev/null || date +%s)" > "$OUT/events.txt"
sleep "$SETTLE"
echo "settled $(date +%s)" >> "$OUT/events.txt"
# The page's WebContent process is the one with the largest footprint. Other WebContent
# processes (prewarmed) also receive the notification; SIGSTOP them while the page process
# collects so their GC log lines do not interleave with the page's, then let them collect.
PAGE=""; BEST=0
for p in $(pgrep -f "$BUILD/WebKit.framework.*WebContent"); do
  fp=$(footprint -p $p --noCategories -f bytes 2>/dev/null | awk '/phys_footprint:/{print $2; exit}')
  if [ -n "$fp" ] && [ "$fp" -gt "$BEST" ]; then BEST=$fp; PAGE=$p; fi
done
OTHERS=$(pgrep -f "$BUILD/WebKit.framework.*WebContent" | grep -vx "$PAGE" | tr '\n' ' ')
echo "page_pid $PAGE footprint_bytes $BEST others $OTHERS" >> "$OUT/events.txt"
for i in $(seq 1 "$NFULL"); do
  [ -n "$OTHERS" ] && kill -STOP $OTHERS
  echo "forceFullGC $i $(date +%s)" >> "$OUT/events.txt"
  echo "=== M0 FORCED FULL GC $i (page process only) ===" >> "$OUT/gc-log.txt"
  notifyutil -p com.apple.WebKit.fullGC
  sleep 4
  echo "=== M0 END FORCED FULL GC $i; resuming other WebContent processes ===" >> "$OUT/gc-log.txt"
  [ -n "$OTHERS" ] && kill -CONT $OTHERS
  sleep 2
done
echo "done $(date +%s)" >> "$OUT/events.txt"
touch "$OUT/stop"; wait $MEM
for p in $(pgrep -f "$BUILD/WebKit.framework.*WebContent"); do footprint -p $p --noCategories >> "$OUT/footprint-final.txt" 2>&1; done
kill $MB; sleep 2; pkill -x MiniBrowser
kill $HTTPD
