#!/bin/bash
# Offline analysis of run_m2.sh output: Welch 95% confidence intervals of B - A.
# CPU heavy (each profile session: ~2 min xctrace export, ~1 min bucketing); run with the machine idle
# only if other measurements are running.
# Usage: analyze_m2.sh <build-A> <build-B> <outdir>
#   KEEP_TRACES=1 keeps the .trace bundles after they are collapsed (they are ~200 MB per benchmark run).
#   GCDOM_NAMES="<A> <B>" labels the two sides in the reports (default: <outdir>/names as written by
#   run_m2.sh, else "off on").
# Writes into <outdir>:
#   sp3-compare.txt/.csv            Speedometer score and subtests (sp3_compare.py)
#   memory-compare.txt/.csv         peak / steady / mean phys_footprint per iteration
#   gc-<page>-compare.txt/.csv      forced full GC pause, cycle, sweep, epilogue, constraint executions
#   buckets-compare.txt/.csv        self/inclusive % per bucket, one sample per benchmark process
#   check-symbols-on.txt            bucket_profile_m2.py --check-symbols against build B
#   profile/<side>-<round>/buckets-m2.txt   the full bucket report of each session (M0-order and GC-first)
set -u
SC=$(cd "$(dirname "$0")" && pwd)
if [ $# -lt 3 ] || [ "$1" = -h ] || [ "$1" = --help ]; then sed -n '2,/^set -u/p' "$0" | sed '$d'; exit 2; fi
A=$(cd "$1" && pwd); B=$(cd "$2" && pwd); OUT=$3
if [ -n "${GCDOM_NAMES:-}" ]; then N=$GCDOM_NAMES
elif [ -s "$OUT/names" ]; then N=$(head -1 "$OUT/names")
else N="off on"; fi
read -r -a NAMES <<< "$N"
[ ${#NAMES[@]} -eq 2 ] || { echo "GCDOM_NAMES must be two labels, got '$N'" >&2; exit 2; }
build() { [ "$1" = A ] && echo "$A" || echo "$B"; }

# Speedometer
python3 -I "$SC/sp3_compare.py" --names "${NAMES[@]}" --a "$OUT"/sp3/A-*.json --b "$OUT"/sp3/B-*.json \
  --csv "$OUT/sp3-compare.csv" > "$OUT/sp3-compare.txt"

# Memory: one sample per benchmark iteration.
for d in "$OUT"/memory/*-*/; do
  [ -f "$d/sp3-mem.csv" ] && python3 -I "$SC/mem_stats.py" "$d/sp3-mem.csv" --csv "$d/mem-iterations.csv" > "$d/mem-summary.txt"
done
python3 -I "$SC/compare_metrics.py" --memory --names "${NAMES[@]}" --a "$OUT"/memory/A-*/mem-iterations.csv \
  --b "$OUT"/memory/B-*/mem-iterations.csv --csv "$OUT/memory-compare.csv" > "$OUT/memory-compare.txt"

# GC on the HTML spec: one sample per forced full collection.
for page in spec spec-allwrapped; do
  python3 -I "$SC/compare_metrics.py" --gc --names "${NAMES[@]}" --a "$OUT"/gcspec/$page-A-*/gc-collections.csv \
    --b "$OUT"/gcspec/$page-B-*/gc-collections.csv --csv "$OUT/gc-$page-compare.csv" > "$OUT/gc-$page-compare.txt"
done

# Profiles.
for d in "$OUT"/profile/*-*/; do
  d=${d%/}; s=$(basename "$d" | cut -d- -f1)
  (
    cd "$d" || exit 1
    [ -s webcontent-collapsed.tsv ] || xcrun xctrace export --input sp3-timeprofile.trace \
      --xpath '/trace-toc/run[@number="1"]/data/table[@schema="time-profile"]' 2> export.err \
      | python3 -I "$SC/xctrace_collapse.py" 'WebContent.Dev' > webcontent-collapsed.tsv
    [ -s leaf-inline.tsv ] || python3 -I "$SC/symbolize_leaves.py" webcontent-collapsed.tsv "$(build $s)" leaf-inline.tsv 2> symbolize.err
    python3 -I "$SC/bucket_profile_m2.py" webcontent-collapsed.tsv leaf-inline.tsv --top 15 --unmatched 60 --depth 4 \
      --per-process-csv buckets-per-process.csv \
      --callers 'WebCore::GCObject::pinListAppendSlow|WebCore::GCDOMHeap::appendPin' \
      --callers 'WebCore::GCDOMHeap::reconcileAtGCEnd' \
      --callers 'WebCore::GCDOMHeap::visitRoots' \
      --callers '[Ww]riteBarrier\w*[Ss]low|JSC::Heap::addToRememberedSet' \
      > buckets-m2.txt
    if [ -s webcontent-collapsed.tsv ] && [ "${KEEP_TRACES:-0}" != 1 ]; then rm -rf sp3-timeprofile.trace; fi
  )
done
python3 -I "$SC/compare_metrics.py" --buckets --names "${NAMES[@]}" --a "$OUT"/profile/A-*/buckets-per-process.csv \
  --b "$OUT"/profile/B-*/buckets-per-process.csv --csv "$OUT/buckets-compare.csv" > "$OUT/buckets-compare.txt"
python3 -I "$SC/bucket_profile_m2.py" --check-symbols "$B" > "$OUT/check-symbols-on.txt" 2>&1
echo "analysis done: $OUT/{sp3,memory,gc-spec,gc-spec-allwrapped,buckets}-compare.txt"
