#! /usr/bin/env python3
#
# Copyright 2026 The ANGLE Project Authors. All rights reserved.
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
#
'''
Unit tests for frame_times_summary.py, using synthetic --frame-times-file data.

  python3 frame_times_summary_unittest.py
'''

import contextlib
import csv
import io
import os
import tempfile
import unittest

import frame_times_summary

HEADER = 'trial,frame,begin_ms,replay_ms,frame_ms,interval_ms\n'


def frame_row(trial, frame, interval_ms):
    return '%s,%d,0.0,%.1f,%.1f,%.1f\n' % (trial, frame, interval_ms, interval_ms, interval_ms)


def write_run(path, setup_ms, cold, warm):
    # Writes a --cold-run style run: setup, then a cold and a warm pass over the same frames.
    with open(path, 'w') as f:
        f.write(HEADER)
        f.write(frame_row('setup', 0, setup_ms))
        for frame, ms in enumerate(cold, start=1):
            f.write(frame_row('0', frame, ms))
        for frame, ms in enumerate(warm, start=1):
            f.write(frame_row('1', frame, ms))


def read_summary(path):
    with open(path) as f:
        rows = list(csv.reader(f))
    header = [h.replace('\n', ' ') for h in rows[0]]
    return {row[0]: dict(zip(header, row)) for row in rows[1:]}


class FrameTimesSummaryTest(unittest.TestCase):

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.frame_times_dir = os.path.join(self.tmp.name, 'frame_times.test')
        os.mkdir(self.frame_times_dir)

        for loop in range(2):
            write_run(
                os.path.join(self.frame_times_dir, 'trace_a.native.%d.csv' % loop), 100.0,
                [10.0, 3.0, 3.0], [2.0, 2.0, 2.0])
            write_run(
                os.path.join(self.frame_times_dir, 'trace_a.vulkan.%d.csv' % loop), 50.0,
                [40.0, 4.0, 4.0], [2.0, 2.0, 2.0])
            write_run(
                os.path.join(self.frame_times_dir, 'trace_b.native.%d.csv' % loop), 10.0,
                [1.0, 1.0], [1.0, 1.0])
            write_run(
                os.path.join(self.frame_times_dir, 'trace_b.vulkan.%d.csv' % loop), 10.0,
                [1.0, 1.0], [1.0, 1.0])

    def tearDown(self):
        self.tmp.cleanup()

    def summarize(self, trace_filters=None):
        summary = os.path.join(self.tmp.name, 'frame_summary.test.csv')
        with contextlib.redirect_stdout(io.StringIO()):
            frame_times_summary.summarize_frame_times(self.frame_times_dir, summary, trace_filters)
        return summary, read_summary(summary)

    def test_load_frame_times(self):
        setup_ms, frames = frame_times_summary.load_frame_times(
            os.path.join(self.frame_times_dir, 'trace_a.vulkan.0.csv'))
        self.assertEqual(setup_ms, 50.0)
        self.assertEqual(frames['interval_ms'], {1: (40.0, 2.0), 2: (4.0, 2.0), 3: (4.0, 2.0)})

    def test_summary(self):
        _, rows = self.summarize()
        self.assertEqual(sorted(rows), ['trace_a', 'trace_b'])

        a = rows['trace_a']
        self.assertEqual(a['Frames'], '3')
        self.assertEqual(a['Loops (Native/ ANGLE)'], '2/2')
        self.assertEqual(a['Native setup (ms)'], '100.0')
        self.assertEqual(a['ANGLE setup (ms)'], '50.0')
        self.assertEqual(a['setup compare'], '200.00%')
        self.assertEqual(a['Native first frame cold (ms)'], '10.0')
        self.assertEqual(a['ANGLE first frame cold (ms)'], '40.0')
        self.assertEqual(a['first frame cold compare'], '25.00%')
        self.assertEqual(a['first frame warm compare'], '100.00%')
        self.assertEqual(a['Native remaining frames total cold (ms)'], '6.0')
        self.assertEqual(a['ANGLE remaining frames total cold (ms)'], '8.0')
        self.assertEqual(a['remaining frames total cold compare'], '75.00%')
        self.assertEqual(a['ANGLE remaining frames total warm (ms)'], '4.0')
        self.assertEqual(a['ANGLE setup variance'], '0.00%')

    def test_details(self):
        summary, _ = self.summarize()
        details = os.path.splitext(summary)[0] + '.frames.csv'
        with open(details) as f:
            rows = list(csv.reader(f))
        self.assertEqual(len(rows), 1 + 3 + 2)
        self.assertEqual(rows[1][:2], ['trace_a', '1'])

    def test_filter(self):
        _, rows = self.summarize(['trace_b'])
        self.assertEqual(list(rows), ['trace_b'])

    def test_average_and_variance(self):
        self.assertEqual(frame_times_summary.average_and_variance([1.0]), (1.0, None))
        average, variance = frame_times_summary.average_and_variance([1.0, 2.0, 3.0])
        self.assertEqual(average, 2.0)
        self.assertAlmostEqual(variance, 0.5)
        # With 5 or more loops, the high and low are dropped.
        average, _ = frame_times_summary.average_and_variance([0.0, 2.0, 2.0, 2.0, 100.0])
        self.assertEqual(average, 2.0)

    def test_cold_pass_mean_ms(self):
        mean = frame_times_summary.cold_pass_mean_ms(
            os.path.join(self.frame_times_dir, 'trace_a.native.0.csv'))
        self.assertAlmostEqual(mean, 16.0 / 3)

    def test_default_summary_name(self):
        self.assertEqual(
            frame_times_summary.default_summary_name(os.path.join('a', 'frame_times.tag')),
            os.path.join('a', 'frame_summary.tag.csv'))


if __name__ == '__main__':
    unittest.main()
