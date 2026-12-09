#!/bin/bash
# Usage: run_sp3.sh <build-dir> <out-json> <count> [extra run-benchmark args...]
# Runs Speedometer 3.1 (local clone, release/3.1 @1386415b) in the CMake-built MiniBrowser.
set -e
SC=$(cd "$(dirname "$0")" && pwd)
: "${GCDOM_MEASURE_HOME:?set GCDOM_MEASURE_HOME (holds venv/ and src/; see run_m2.sh)}"
G=$GCDOM_MEASURE_HOME
BUILD=$1; OUT=$2; COUNT=$3; shift 3
cd "$SC/../../.."
exec $G/venv/bin/python Tools/Scripts/run-benchmark --plan speedometer3 --browser minibrowser \
  --build-directory "$BUILD" --local-copy $G/src/Speedometer3.1 --count "$COUNT" \
  --output-file "$OUT" --diagnose-directory "$(dirname $OUT)/diag-$(basename $OUT .json)" "$@"
