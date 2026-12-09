#!/bin/bash
# Usage: profile_sp3.sh <build-dir> <outdir> [count=3]
# Records an all-process xctrace Time Profiler trace while run_sp3.sh runs
# Speedometer 3 <count> times, then stops the recording.
SC=$(cd "$(dirname "$0")" && pwd)
: "${GCDOM_MEASURE_HOME:?set GCDOM_MEASURE_HOME (holds venv/ and src/; see run_m2.sh)}"
G=$GCDOM_MEASURE_HOME
BUILD=$1; OUT=$2; COUNT=${3:-3}
mkdir -p "$OUT"
xcrun xctrace record --template 'Time Profiler' --all-processes --time-limit 600s \
  --output "$OUT/sp3-timeprofile.trace" --no-prompt > "$OUT/xctrace-record.log" 2>&1 &
XPID=$!
sleep 5
$SC/run_sp3.sh "$BUILD" "$OUT/sp3-profiled.json" "$COUNT" > "$OUT/sp3-profiled.log" 2>&1
echo "benchmark exit=$?" >> "$OUT/sp3-profiled.log"
kill -INT $XPID
wait $XPID
echo "xctrace exit=$?" >> "$OUT/xctrace-record.log"
