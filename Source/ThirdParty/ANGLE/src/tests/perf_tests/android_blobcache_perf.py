#!/usr/bin/env python3
#
# Copyright 2026 The ANGLE Project Authors. All rights reserved.
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
#
"""Runs VulkanPipelineBinaryPerf on Android with the blob cache limits raised.

The benchmark normally runs every phase in one process against util/test_blob_cache.  On Android,
ANGLE caps how much of its global pipeline cache it syncs to the blob cache, and the platform
blob cache evicts, by limits read from system properties.  This script raises those limits with
debug properties, so that larger caches can be measured, and restores the device's settings
afterwards.

By default it measures Android's own multifile blob cache.  It points the platform EGL loader at
the ANGLE libraries in the test APK and runs each phase's story
(VulkanPipelineBinaryAndroidBenchmark) in a process of its own, so that a warm phase really is a
new process opening what the cold phase stored.  With --test-blob-cache it instead runs every phase
in one process against the test's own blob cache, as the benchmark does by default, with only the
limits raised.

Build angle_perftests first, then run this through the wrapper in the build directory:

  autoninja -C out/AndroidPerformance angle_perftests

  # 100 programs with one pipeline each, all linked before any is drawn, for each cache type
  out/AndroidPerformance/android_blobcache_perf -n 100

  # 10000 programs, each linked and drawn in turn, on one device of several
  out/AndroidPerformance/android_blobcache_perf -n 10000 -w draw_immediately -d <serial>
"""

import argparse
import logging
import os
import pathlib
import re
import shlex
import sys

PY_UTILS = str(pathlib.Path(__file__).resolve().parents[1] / 'py_utils')
if PY_UTILS not in sys.path:
    sys.path.insert(0, PY_UTILS)

import android_helper
import angle_test_util

SUITE = 'angle_perftests'
TEST_PACKAGE = 'com.android.angle.test'
PHASES = ('cold', 'warm', 'partial')
WORKLOADS = ('draw_immediately', 'deferred_draw')
CACHE_TYPES = ('pipeline_cache', 'pipeline_binary')
# Large enough that neither ANGLE's sync of its global pipeline cache nor the platform blob
# cache is limited.  The benchmark sets the same limits on its own blob cache.
BLOB_CACHE_PROPERTIES = {
    'debug.egl.blobcache.multifile_limit': str(1024 * 1024 * 1024),
    'debug.egl.blobcache.multifile_entry_limit': '1000000',
}
# Selects the driver for the test package, loading ANGLE from the test APK itself.
DRIVER_SETTINGS = {
    'angle_gl_driver_selection_pkgs': TEST_PACKAGE,
    'angle_gl_driver_selection_values': 'angle',
    'angle_debug_package': TEST_PACKAGE,
}
# The platform EGL loader doesn't pass display attributes on, so the platform stories get each cache
# type's feature overrides from these properties, which ANGLE reads on Android.
FEATURE_PROPERTIES = {
    'pipeline_cache': {
        'debug.angle.feature_overrides_enabled': '',
        'debug.angle.feature_overrides_disabled': 'preferPipelineBinaries',
    },
    'pipeline_binary': {
        'debug.angle.feature_overrides_enabled': 'allowPipelineBinariesForTesting',
        'debug.angle.feature_overrides_disabled': '',
    },
}
# ANGLE's default angle_libs_suffix on Android.
DEFAULT_LIBS_SUFFIX = '_angle'
# (metric, row label, divisor, units)
METRICS = (
    ('time_to_link_all', 'Time to link all', 1, 'ms'),
    ('time_to_first_draw', 'Time to first draw', 1, 'ms'),
    ('time_to_all_draws', 'Time to all draws', 1, 'ms'),
    ('resident_memory', 'Resident memory', 1024 * 1024, 'MiB'),
    ('disk_cache_size', 'Blob cache on disk', 1024, 'KiB'),
    ('disk_cache_files', 'Blob cache files', 1, ''),
    ('blob_cache_hits', 'Blob cache hits', 1, ''),
    ('blob_cache_stores', 'Blob cache stores', 1, ''),
)


def adb_shell(cmd):
    return android_helper._AdbShell(cmd).decode('utf-8', errors='replace').strip()


def libs_suffix():
    """The angle_libs_suffix of the build directory, which the loader is told to look for."""
    suffix = DEFAULT_LIBS_SUFFIX
    with open('args.gn') as f:
        match = re.search(r'^\s*angle_libs_suffix\s*=\s*"([^"]*)"', f.read(), re.MULTILINE)
    if match:
        suffix = match.group(1)
    return suffix.lstrip('_')


class DeviceSettings:
    """Applies the settings and properties above, and puts the old values back."""

    def __init__(self, settings, properties):
        self.settings = settings
        self.properties = properties
        self.saved_settings = {}
        self.saved_properties = {}

    def apply(self):
        for key, value in self.settings.items():
            old = adb_shell(f'settings get global {key}')
            self.saved_settings[key] = None if old in ('', 'null') else old
            adb_shell(f'settings put global {key} {shlex.quote(value)}')
        for key, value in self.properties.items():
            self.saved_properties[key] = adb_shell(f'getprop {key}')
            adb_shell(f'setprop {key} {shlex.quote(value)}')
            if adb_shell(f'getprop {key}') != value:
                sys.exit(f'{key} did not take the value {value}')
        # Driver selection is read when the process starts.
        adb_shell(f'am force-stop {TEST_PACKAGE}')

    def restore(self):
        for key, value in self.saved_settings.items():
            if value is None:
                adb_shell(f'settings delete global {key}')
            else:
                adb_shell(f'settings put global {key} {shlex.quote(value)}')
        for key, value in self.saved_properties.items():
            adb_shell(f'setprop {key} {shlex.quote(value)}')
        self.saved_settings = {}
        self.saved_properties = {}


def angle_commit_hash():
    """The commit the build directory's ANGLE was built at, which its GL_VERSION reports."""
    with open(os.path.join('gen', 'angle', 'angle_commit.h')) as f:
        match = re.search(r'#define ANGLE_COMMIT_HASH "([0-9a-f]+)"', f.read())
    if not match:
        sys.exit('No ANGLE commit hash in this build directory')
    return match.group(1)


def run_test(gtest_filter, expected_commit):
    """Runs the story in its own process, and returns each phase's metrics and GL_RENDERER.  GL has
    to be the ANGLE built at expected_commit."""
    flags = [
        f'--gtest_filter={gtest_filter}',
        # The large and platform stories are disabled, so they only run when asked for
        '--gtest_also_run_disabled_tests',
        # Prints GL_RENDERER and GL_VERSION
        '--verbose',
    ]
    text = android_helper._RunInstrumentation(flags).decode('utf-8', errors='replace')
    logging.debug(text)

    if '[  FAILED  ]' in text or '[  PASSED  ]' not in text:
        sys.exit(f'{gtest_filter} failed; run with -v for its output')
    if '[  SKIPPED ]' in text:
        sys.exit(f'{gtest_filter} was skipped; run with -v for the reason')

    # The device may ship ANGLE as its own driver, so only the commit tells the test APK's apart
    match = re.search(r'GL_RENDERER: (.*)', text)
    renderer = match.group(1).strip() if match else 'unknown'
    match = re.search(r'GL_VERSION: (.*)', text)
    version = match.group(1).strip() if match else 'unknown'
    if f'git hash: {expected_commit}' not in version:
        sys.exit(f'Expected the ANGLE built at {expected_commit} but GL_VERSION is {version}; is '
                 'the device set up to load ANGLE from the test APK?')

    # e.g. "*RESULT VulkanPipelineBinary_vulkan.warm_time_to_first_draw: <story>= 12.3 ms"
    metrics = {p: {} for p in PHASES}
    for result_phase, metric, value in re.findall(
            r'RESULT \S*\.(cold|warm|partial)_(\w+): \S*= *([0-9.]+)', text):
        metrics[result_phase][metric] = float(value)
    if not any(metrics.values()):
        sys.exit(f'{gtest_filter} reported no results; does the filter name a story?')
    # e.g. "100_deferred_draw_10_partial_pipeline_binary": the partial phase draws 10 programs
    match = re.search(r'RESULT \S*: \S*_(\d+)_partial_\S*=', text)
    partial_programs = match.group(1) if match else '?'
    return metrics, renderer, partial_programs


def print_table(results, phases, phase_labels):
    """One row per metric and phase, one column per cache type."""
    header = ['Metric', 'Phase'] + list(results)
    rows = []
    for metric, label, divisor, units in METRICS:
        for phase in phases:
            values = [results[c][phase].get(metric) for c in results]
            if all(value is None for value in values):
                continue
            cells = [
                '-' if value is None else f'{value / divisor:,.1f} {units}'.strip()
                for value in values
            ]
            rows.append([label, phase_labels[phase]] + cells)
    widths = [max(len(row[i]) for row in [header] + rows) for i in range(len(header))]
    for row in [header] + rows:
        print('  '.join(cell.ljust(width) for cell, width in zip(row, widths)))


def main():
    parser = argparse.ArgumentParser(
        description=__doc__.splitlines()[0],
        epilog='\n'.join(__doc__.splitlines()[2:]),
        formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument(
        '-n',
        '--programs',
        type=int,
        default=100,
        help='Programs in the story: 100, 1000, 10000 or 20000 (default: %(default)s).')
    parser.add_argument(
        '-w',
        '--workload',
        choices=WORKLOADS,
        default='deferred_draw',
        help='Link and draw each program in turn, or link them all first (default: %(default)s).')
    parser.add_argument('-d', '--device', help='Device serial, if more than one is connected.')
    parser.add_argument(
        '--cache-types',
        default=','.join(CACHE_TYPES),
        help='Comma separated cache types (default: %(default)s).')
    parser.add_argument(
        '--test-blob-cache',
        action='store_true',
        help="Run every phase in one process against the test's own blob cache.")
    parser.add_argument('-v', '--verbose', action='store_true', help='Print the test output.')
    args = parser.parse_args()
    angle_test_util.SetupLogging(logging.DEBUG if args.verbose else logging.INFO)

    cache_types = args.cache_types.split(',')
    if any(c not in CACHE_TYPES for c in cache_types):
        sys.exit(f'--cache-types takes a subset of {",".join(CACHE_TYPES)}')
    if args.device:
        os.environ['ANDROID_SERIAL'] = args.device
    story = f'{args.programs}_{args.workload}'

    # Set up the device
    android_helper.Initialize(SUITE)
    if not android_helper.IsAndroid():
        sys.exit(
            f'{SUITE} here is not built for Android; run this from an Android build directory')
    if not args.test_blob_cache and 'true' not in (
            adb_shell('getprop debug.egl.blobcache.multifile'),
            adb_shell('getprop ro.egl.blobcache.multifile')):
        sys.exit('The multifile blob cache is off; turn it on with\n'
                 '  adb shell setprop debug.egl.blobcache.multifile true')
    # Installs the test APK unless it's already there, and creates the directories it needs
    android_helper.PrepareTestSuite(SUITE)

    # The test's own blob cache loads ANGLE directly, so only the limits matter to it
    if args.test_blob_cache:
        settings = DeviceSettings({}, BLOB_CACHE_PROPERTIES)
    else:
        settings = DeviceSettings(DRIVER_SETTINGS, {
            **BLOB_CACHE_PROPERTIES, 'debug.angle.libs.suffix': libs_suffix()
        })

    # Run every phase of every cache type, with the platform blob cache each in its own process
    expected_commit = angle_commit_hash()
    results = {}
    renderer = 'unknown'
    partial_programs = '?'
    try:
        settings.apply()
        for cache_type in cache_types:
            gtest_filter = f'*vulkan_{story}_{cache_type}'
            if args.test_blob_cache:
                logging.info('Running %s', gtest_filter)
                results[cache_type], renderer, partial_programs = run_test(
                    gtest_filter, expected_commit)
                continue
            results[cache_type] = {}
            features = DeviceSettings({}, FEATURE_PROPERTIES[cache_type])
            try:
                features.apply()
                for phase in PHASES:
                    logging.info('Running %s %s', gtest_filter, phase)
                    metrics, renderer, partial_programs = run_test(
                        f'{gtest_filter}_platform_{phase}', expected_commit)
                    results[cache_type][phase] = metrics[phase]
            finally:
                features.restore()
    finally:
        settings.restore()

    print(f'\n{story} on {adb_shell("getprop ro.product.model")}')
    print(f'GL_RENDERER: {renderer}\n')
    # Cold and warm draw every program, and partial only some
    phase_labels = {phase: phase for phase in PHASES}
    phase_labels['partial'] = f'partial ({partial_programs})'
    print_table(results, PHASES, phase_labels)


if __name__ == '__main__':
    main()
