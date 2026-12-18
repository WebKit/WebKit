#! /usr/bin/env python3
#
# Copyright 2026 The ANGLE Project Authors. All rights reserved.
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
#
'''
Summarizes per-frame times collected with:

  restricted_trace_perf.py --cold-run --compare-frame-times --output-tag <tag> ...

which saves frame_times.<tag>/<trace>.<renderer>.<loop>.csv (written by the trace tests'
--frame-times-file) and calls this script when it's done.  It can also be run directly on an
existing frame_times directory:

  python3 frame_times_summary.py frame_times.<tag> [frame_summary.<tag>.csv] [-f <trace>...]

Prints a comparison of native and ANGLE to the terminal, and writes the summary CSV plus a
.frames.csv with every frame's data.
'''

import argparse
import csv
import fnmatch
import logging
import os
import statistics
import sys

from collections import defaultdict

# Each run replays the trace at least twice in the same process.  The first pass through each frame
# is "cold" (e.g. with --cold-run, the blob cache starts empty), and later passes are "warm" (their
# median is used if there are several).  For each run, the following wall times are measured:
#
#   setup                        the trace's setup (loading resources, linking programs), which runs
#                                once before the first frame
#   first frame cold / warm      the first frame, the first draws with every program linked during
#                                setup
#   remaining frames total       the sum of all the other frames
#   cold / warm
#
# As in restricted_trace_perf.py's summary, each is averaged across loops (dropping the high and
# low) and reported with its variance (stdev / mean) to show whether it is within the noise.  The
# compare columns are native / ANGLE, so higher is better for ANGLE.  Note that clocks may differ
# between the cold and warm passes; lock them if that becomes a concern.

FRAME_TIMES_METRIC = 'interval_ms'
FRAME_TIMES_METRICS = ['interval_ms', 'replay_ms']
FRAME_TIMES_RENDERERS = {'native': 'Native', 'vulkan': 'ANGLE'}
FRAME_TIMES_MEASURES = [
    ('setup', 'setup'),
    ('first_cold', 'first frame\ncold'),
    ('first_warm', 'first frame\nwarm'),
    ('remaining_cold', 'remaining\nframes\ntotal cold'),
    ('remaining_warm', 'remaining\nframes\ntotal warm'),
]


def load_frame_times(path):
    # Returns (setup_ms, {metric: {frame: (cold, warm)}}), where cold is the first occurrence of
    # each frame and warm is the median of its later occurrences.  setup_ms is None if missing.
    setup_ms = None
    first = defaultdict(dict)
    later = defaultdict(lambda: defaultdict(list))
    with open(path) as f:
        for row in csv.DictReader(f):
            if row['trial'] == 'setup':
                setup_ms = float(row['replay_ms'])
                continue
            frame = int(row['frame'])
            for metric in FRAME_TIMES_METRICS:
                value = float(row[metric])
                if frame in first[metric]:
                    later[metric][frame].append(value)
                else:
                    first[metric][frame] = value
    return setup_ms, {
        metric: {
            frame: (first[metric][frame], statistics.median(values))
            for frame, values in later[metric].items()
        } for metric in FRAME_TIMES_METRICS
    }


def summarize_run(setup_ms, frames):
    # The measures of one run, from {frame: (cold, warm)}
    first = min(frames)
    remaining = [times for frame, times in frames.items() if frame != first]
    return {
        'setup': setup_ms,
        'first_cold': frames[first][0],
        'first_warm': frames[first][1],
        'remaining_cold': sum(cold for cold, _ in remaining),
        'remaining_warm': sum(warm for _, warm in remaining),
    }


def average_and_variance(values):
    # Like drop_high_low_and_average in restricted_trace_perf.py, but only drops the high and low
    # with at least 5 loops, so that 3 loops still have a variance
    values = sorted(v for v in values if v is not None)
    if not values:
        return None, None
    if len(values) >= 5:
        values = values[1:-1]
    average = statistics.mean(values)
    # Undefined (reported blank) with a single loop
    variance = None
    if len(values) >= 2:
        variance = statistics.stdev(values) / abs(average) if average != 0 else 0
    return average, variance


def find_raw_data_for_frame_times(frame_times_dir):
    # frame_times.<tag> sits next to raw_data.<tag>.csv
    name = os.path.basename(os.path.normpath(frame_times_dir))
    if not name.startswith('frame_times.'):
        return None
    path = os.path.join(
        os.path.dirname(os.path.normpath(frame_times_dir)),
        'raw_data.%s.csv' % name[len('frame_times.'):])
    return path if os.path.exists(path) else None


def print_frame_times_table(header, rows):
    # Headers may span multiple lines, as in the summary spreadsheets
    header_lines = [h.split('\n') for h in header]
    height = max(len(lines) for lines in header_lines)
    header_lines = [[''] * (height - len(lines)) + lines for lines in header_lines]
    widths = [
        max([len(line)
             for line in lines] + [len(str(row[i]))
                                   for row in rows])
        for i, lines in enumerate(header_lines)
    ]
    fmt = '  '.join('{:>%d}' % w for w in widths)
    for i in range(height):
        print(fmt.format(*[lines[i] for lines in header_lines]))
    print(fmt.format(*['-' * w for w in widths]))
    for row in rows:
        print(fmt.format(*row))
    print()


def percent(x):
    return '%.2f%%' % (x * 100)


def summarize_frame_times(frame_times_dir, summary_filename, trace_filters=None):
    # {(trace, renderer): [(setup_ms, {metric: {frame: (cold, warm)}}), ...]}, one entry per loop
    runs = defaultdict(list)
    for name in sorted(os.listdir(frame_times_dir)):
        parts = name[:-len('.csv')].rsplit('.', 2) if name.endswith('.csv') else []
        if len(parts) != 3:
            continue
        trace, renderer, _ = parts
        if trace_filters and not any(fnmatch.fnmatch(trace, f) for f in trace_filters):
            continue
        setup_ms, frames = load_frame_times(os.path.join(frame_times_dir, name))
        if not frames[FRAME_TIMES_METRIC]:
            logging.warning('Skipping %s: no frame was replayed more than once', name)
            continue
        runs[(trace, renderer)].append((setup_ms, frames))

    native, angle = FRAME_TIMES_RENDERERS
    names = FRAME_TIMES_RENDERERS
    traces = sorted({t for t, _ in runs if (t, native) in runs and (t, angle) in runs})
    if not traces:
        logging.warning('No traces with both native and vulkan frame times in %s', frame_times_dir)
        return

    # Per-trace results, averaged across loops
    results = {}
    for key, loops in runs.items():
        per_run = [
            summarize_run(setup_ms, frames[FRAME_TIMES_METRIC]) for setup_ms, frames in loops
        ]
        results[key] = {
            measure: average_and_variance([r[measure] for r in per_run])
            for measure, _ in FRAME_TIMES_MEASURES
        }
        results[key]['loops'] = len(loops)
        results[key]['frames'] = len(loops[0][1][FRAME_TIMES_METRIC])

    def fmt_ms(value):
        return '' if value is None else '%.1f' % value

    def fmt_variance(value):
        return '' if value is None else percent(value)

    def fmt_compare(native_value, angle_value):
        # Higher is better for ANGLE
        if native_value is None or not angle_value:
            return ''
        return percent(native_value / angle_value)

    header = ['Trace', 'Frames', 'Loops\n(Native/\nANGLE)']
    for _, label in FRAME_TIMES_MEASURES:
        header += [
            'Native\n%s\n(ms)' % label,
            'Native\n%s\nvariance' % label,
            'ANGLE\n%s\n(ms)' % label,
            'ANGLE\n%s\nvariance' % label,
            '%s\ncompare' % label,
        ]

    rows = []
    for t in traces:
        n, a = results[(t, native)], results[(t, angle)]
        row = [t, a['frames'], '%d/%d' % (n['loops'], a['loops'])]
        for measure, _ in FRAME_TIMES_MEASURES:
            row += [
                fmt_ms(n[measure][0]),
                fmt_variance(n[measure][1]),
                fmt_ms(a[measure][0]),
                fmt_variance(a[measure][1]),
                fmt_compare(n[measure][0], a[measure][0])
            ]
        rows.append(row)

    # Print a condensed version to the terminal, with the variance in parentheses
    print(
        '\nFrame times (wall time, ms), averaged across loops with the variance in parentheses.  '
        'compare = Native / ANGLE, higher is better for ANGLE.\n')
    condensed_header = ['Trace', 'Frames']
    for _, label in FRAME_TIMES_MEASURES:
        condensed_header += ['Native\n%s' % label, 'ANGLE\n%s' % label, '%s\ncompare' % label]
    condensed = []
    for row in rows:
        out = row[:2]
        for i in range(len(FRAME_TIMES_MEASURES)):
            base = 3 + 5 * i
            with_variance = lambda v, var: v + (' (%s)' % var if var else '')
            out += [
                with_variance(row[base], row[base + 1]),
                with_variance(row[base + 2], row[base + 3]), row[base + 4]
            ]
        condensed.append(out)
    print_frame_times_table(condensed_header, condensed)

    if not summary_filename:
        return

    metadata = []
    raw_data = find_raw_data_for_frame_times(frame_times_dir)
    if raw_data:
        with open(raw_data) as f:
            metadata = [f.readline().strip() for _ in range(4)]
            metadata[2] = os.path.basename(raw_data)  # Source

    with open(summary_filename, 'w', newline='') as f:
        for line in metadata:
            f.write(line + '\n')
        writer = csv.writer(f)
        writer.writerow(header)
        writer.writerows(rows)
    print('Frame times summary written to %s' % summary_filename)

    # All the per-frame data (median across loops), for sorting and plotting
    per_frame = {}
    for key, loops in runs.items():
        per_frame[key] = {}
        for metric in FRAME_TIMES_METRICS:
            frames = set.intersection(*[set(run[metric]) for _, run in loops])
            per_frame[key][metric] = {
                frame: (statistics.median(run[metric][frame][0]
                                          for _, run in loops),
                        statistics.median(run[metric][frame][1]
                                          for _, run in loops)) for frame in frames
            }

    details_filename = os.path.splitext(summary_filename)[0] + '.frames.csv'
    with open(details_filename, 'w', newline='') as f:
        writer = csv.writer(f)
        writer.writerow(['Trace', 'Frame'] + [
            '%s\n%s %s\n(ms)' % (names[r], metric.replace('_ms', ''), kind)
            for metric in FRAME_TIMES_METRICS
            for r in names
            for kind in ('cold', 'warm')
        ])
        for t in traces:
            frames = sorted(
                set.intersection(*[
                    set(per_frame[(t, r)][metric]) for r in names for metric in FRAME_TIMES_METRICS
                ]))
            for frame in frames:
                row = [t, frame]
                for metric in FRAME_TIMES_METRICS:
                    for r in names:
                        cold, warm = per_frame[(t, r)][metric][frame]
                        row += ['%.4f' % cold, '%.4f' % warm]
                writer.writerow(row)
    print('Per-frame times written to %s' % details_filename)


def cold_pass_mean_ms(frame_times_path):
    # Mean interval_ms of the first trial (the cold pass with --cold-run), excluding setup
    with open(frame_times_path) as f:
        rows = [r for r in csv.DictReader(f) if r['trial'] == '0']
    if not rows:
        return None
    return sum(float(r['interval_ms']) for r in rows) / len(rows)


def default_summary_name(frame_times_dir):
    # frame_times.<tag> -> frame_summary.<tag>.csv, next to the directory
    path = os.path.normpath(frame_times_dir)
    name = os.path.basename(path)
    tag = name[len('frame_times'):] if name.startswith('frame_times') else '.' + name
    return os.path.join(os.path.dirname(path), 'frame_summary%s.csv' % tag)


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('frame_times_dir', help='frame_times.<tag> directory')
    parser.add_argument(
        'summary',
        nargs='?',
        help='Summary CSV to write.  Defaults to frame_summary.<tag>.csv next to the directory.')
    parser.add_argument(
        '-f',
        '--filter',
        nargs='+',
        help='Only summarize traces matching any of these patterns, e.g. -f ace_racer "asphalt*"')
    args = parser.parse_args()

    logging.basicConfig(level=logging.INFO)
    summarize_frame_times(args.frame_times_dir, args.summary or
                          default_summary_name(args.frame_times_dir), args.filter)
    return 0


if __name__ == '__main__':
    sys.exit(main())
