#!/bin/bash
# Usage: mem_sp3.sh <build-dir> <outdir> [count=3]
# Samples phys_footprint of the build's WebContent processes every 0.25 s during a run_sp3.sh run.
SC=$(cd "$(dirname "$0")" && pwd)
: "${GCDOM_MEASURE_HOME:?set GCDOM_MEASURE_HOME (holds venv/ and src/; see run_m2.sh)}"
G=$GCDOM_MEASURE_HOME
BUILD=$(cd "$1" && pwd); OUT=$2; COUNT=${3:-3}
mkdir -p "$OUT"; rm -f "$OUT/stop"
python3 -I $SC/memsample.py "$BUILD/WebKit.framework.*WebContent" "$OUT/sp3-mem.csv" 0.25 "$OUT/stop" &
MEM=$!
$SC/run_sp3.sh "$BUILD" "$OUT/sp3-mem-run.json" "$COUNT" > "$OUT/sp3-mem-run.log" 2>&1
echo "benchmark exit=$?" >> "$OUT/sp3-mem-run.log"
touch "$OUT/stop"; wait $MEM
