#! /usr/bin/env vpython3
#
# Copyright 2023 The ANGLE Project Authors. All rights reserved.
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
#
# angle_android_test_runner.py:
#   Runs (a subset of) ANGLE tests on Android using android_helper
#   instead of chromium test_runner scripts. This script is integrated into
#   gn builds via the android_test_runner_script var, which creates wrappers
#   (out/<config>/angle_trace_tests) calling into this script
#   with additional args like --output-directory=out/<config> etc

import argparse
import json
import logging
import os
import pathlib
import subprocess
import sys

PY_UTILS = str(pathlib.Path(__file__).resolve().parent / 'py_utils')
if PY_UTILS not in sys.path:
    os.stat(PY_UTILS) and sys.path.insert(0, PY_UTILS)
import android_helper
import angle_path_util
import angle_test_util


def AddCommonParserArgs(parser):
    parser.add_argument(
        '--suite',
        help='Test suite to run.',
        required=True,
        choices=[
            'angle_end2end_tests',
            'angle_perftests',
            'angle_trace_tests',
            'angle_unittests',
            # dEQP - grep \"angle_deqp infra/config/generated/testing/gn_isolate_map.pyl
            'angle_deqp_egl_tests',
            'angle_deqp_gles2_tests',
            'angle_deqp_gles31_rotate180_tests',
            'angle_deqp_gles31_rotate270_tests',
            'angle_deqp_gles31_rotate90_tests',
            'angle_deqp_gles31_tests',
            'angle_deqp_gles3_rotate180_tests',
            'angle_deqp_gles3_rotate270_tests',
            'angle_deqp_gles3_rotate90_tests',
            'angle_deqp_gles3_tests',
            'angle_deqp_khr_gles2_tests',
            'angle_deqp_khr_gles31_tests',
            'angle_deqp_khr_gles32_tests',
            'angle_deqp_khr_gles3_tests',
            'angle_deqp_khr_glesext_tests',
            'angle_deqp_khr_noctx_gles2_tests',
            'angle_deqp_khr_noctx_gles32_tests',
            'angle_deqp_khr_single_gles32_tests',
        ])
    parser.add_argument('-l', '--log', help='Logging level.', default='info')
    parser.add_argument(
        '--trace-per-apk',
        help='Run angle_trace_tests from the trace APKs of a build with '
        'angle_trace_per_apk = true.',
        action='store_true')
    parser.add_argument(
        '--keep-trace-apks',
        help='With --trace-per-apk: keep each trace APK installed after its tests, instead of '
        'uninstalling it before the next trace and at the end of the run.',
        action='store_true')
    parser.add_argument(
        '-f',
        '--filter',
        '--isolated-script-test-filter',
        '--gtest_filter',
        type=str,
        help='Test filter.')
    mode_group = parser.add_mutually_exclusive_group()
    mode_group.add_argument('--list-tests', help='List tests.', action='store_true')
    mode_group.add_argument(
        '--prepare-only',
        help='Only prepare traces, but do not actually run them.',
        action='store_true')
    mode_group.add_argument(
        '--skip-prepare',
        help='Skip test enumeration and trace preparation, and run tests directly.',
        action='store_true')


def _MergeTestResults(merged, results):
    """Merges per-trace JSON test results."""
    if not merged:
        return json.loads(json.dumps(results))

    def merge_tests(dst, src):
        for key, value in src.items():
            if key in dst and isinstance(value, dict) and 'actual' not in value:
                merge_tests(dst[key], value)
            else:
                dst[key] = value

    merge_tests(merged.setdefault('tests', {}), results.get('tests', {}))
    for result_type, count in results.get('num_failures_by_type', {}).items():
        failures = merged.setdefault('num_failures_by_type', {})
        failures[result_type] = failures.get(result_type, 0) + count
    merged['interrupted'] = merged.get('interrupted', False) or results.get('interrupted', False)
    return merged


def _MissingTraceResult(test_name):
    """Result for a trace that produced no results to prevent silent failures."""
    return {
        'version': 3,
        'interrupted': False,
        'path_delimiter': '.',
        'num_failures_by_type': {
            'FAIL': 1
        },
        'tests': {
            test_name: {
                'actual': 'FAIL',
                'expected': 'PASS',
                'is_unexpected': True,
            }
        },
    }


def _RunTracePerApks(args, traces, extra_args):
    """Trace-per-APK builds: each trace runs from its own APK, one after the other."""
    output_flag = '--isolated-script-test-output='
    output_paths = [a[len(output_flag):] for a in extra_args if a.startswith(output_flag)]
    extra_args = [a for a in extra_args if not a.startswith(output_flag)]

    perf_output_flag = '--isolated-script-test-perf-output='
    if len(traces) > 1 and any(a.startswith(perf_output_flag) for a in extra_args):
        logging.warning(
            '%s is not merged across traces: it will only contain the results of the last '
            'trace (%s). Use run_perf_tests.py for perf results of multiple traces.',
            perf_output_flag.rstrip('='), traces[-1])

    rc = 0
    merged_results = {}
    try:
        for index, trace in enumerate(traces):
            logging.info('Trace %d/%d: %s', index + 1, len(traces), trace)
            android_helper.PrepareRestrictedTraces([trace])
            if args.prepare_only:
                continue

            test_name = 'TraceTest.' + trace
            flags = ['--gtest_filter=' + test_name]
            trace_rc, _, results = android_helper.RunTests(args.suite, flags + extra_args)
            rc = rc or trace_rc

            if not results or test_name not in results.get('tests', {}):
                # Happens if app crashes before writing results. Record a failure so the trace
                # isn't silently missing from the merged result
                logging.error('No test results for %s, recording it as failed', test_name)
                rc = rc or 1
                results = _MissingTraceResult(test_name)
            merged_results = _MergeTestResults(merged_results, results)
    finally:
        android_helper.UninstallCurrentTraceApk()

    if args.prepare_only:
        print('Prepared traces: %s' % traces)
        return 0

    for output_path in output_paths:
        with open(output_path, 'w') as f:
            json.dump(merged_results, f, indent=2)

    return rc


def RunWithAngleTestRunner(args, extra_args):
    angle_test_util.SetupLogging(args.log.upper())

    android_helper.Initialize(args.suite, args.trace_per_apk)
    assert android_helper.IsAndroid()

    if android_helper.IsTracePerApkMode():
        # --prepare-only is for running the installed APKs later
        android_helper.SetKeepTraceApks(args.keep_trace_apks or args.prepare_only)
        # Trace-per-APK mode always lists and prepares -- lists to pick which APKs to run, and
        # prepares to install APK if needed and to select it as the package to run
        args.skip_prepare = False

    if not args.skip_prepare:
        rc, output, _ = android_helper.RunTests(
            args.suite, ['--list-tests', '--verbose'] + extra_args, log_output=False)
        if rc != 0:
            logging.fatal('Could not find test list from test output:\n%s' % output)
            return rc

        tests = angle_test_util.GetTestsFromOutput(output)
        if not tests:
            logging.fatal('Could not find test list from test output:\n%s' % output)
            return 1

        if args.filter:
            tests = angle_test_util.FilterTests(tests, args.filter)

        if args.list_tests:
            print('\n'.join(['Tests list:'] + tests + ['End tests list.']))
            return 0

        if args.suite == 'angle_trace_tests':
            traces = set(android_helper.GetTraceFromTestName(test) for test in tests)
            if android_helper.IsTracePerApkMode():
                # In the build's order, like the tests of angle_trace_tests
                ordered_traces = [t for t in android_helper.TracePerApkTraces() if t in traces]
                return _RunTracePerApks(args, ordered_traces, extra_args)

            android_helper.PrepareRestrictedTraces(traces)

            if args.prepare_only:
                print('Prepared traces: %s' % traces)
                return 0

    flags = ['--gtest_filter=' + args.filter] if args.filter else []
    return android_helper.RunTests(args.suite, flags + extra_args)[0]


def RunWithChromiumTestRunner():
    # Import only here to avoid breaking trace bundles and other catapult imports
    angle_path_util.AddDepsDirToPath('build/android')
    import test_runner

    # Workaround from test_runner's __main__
    exit_code = test_runner.main()
    if exit_code == test_runner.constants.INFRA_EXIT_CODE:
        sys.stdout.flush()
        sys.stderr.flush()
        os._exit(exit_code)
    return exit_code


def CheckDeviceScreenState():
    screen_state = subprocess.check_output(
        [android_helper.FindAdb(), 'shell',
         'dumpsys deviceidle | grep mScreen || true']).decode().split()
    expected_screen_state = ['mScreenOn=true', 'mScreenLocked=false']
    if not set(expected_screen_state).issubset(screen_state):
        raise Exception('Unexpected device screen state: %s; expected: %s' %
                        (screen_state, expected_screen_state))


def main():
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument('-h', '--help', action='store_true')
    parser.add_argument('test_type', choices=['gtest'])
    parser.add_argument('--output-directory', required=True)
    parser.add_argument('--wrapper-script-args')
    parser.add_argument('--runtime-deps-path')
    AddCommonParserArgs(parser)

    parser.add_argument(
        '--angle-test-runner',
        help='Use ANGLE test runner instead of Chromium/catapult',
        action='store_true')

    args, extra_args = parser.parse_known_args()

    if args.trace_per_apk and args.suite != 'angle_trace_tests':
        parser.error('--trace-per-apk only applies to --suite=angle_trace_tests')

    if not args.help:
        CheckDeviceScreenState()

    if args.angle_test_runner or args.suite == 'angle_trace_tests':
        if args.help:
            parser.print_help()
        else:
            os.chdir(args.output_directory)
            return RunWithAngleTestRunner(args, extra_args)
    else:
        # Chromium runner parses args by itself, including --help
        return RunWithChromiumTestRunner()


if __name__ == "__main__":
    sys.exit(main())
