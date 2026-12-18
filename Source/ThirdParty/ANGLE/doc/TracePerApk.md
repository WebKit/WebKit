# ANGLE Trace-Per-APK Builds

On Android, the restricted traces can also be built as one self-contained APK per trace, in
addition to the `angle_trace_tests` APK. Each APK contains the test harness, the compiled trace
library, the trace data and the trace test expectations. Once the APK is installed, the trace
runs from its icon in the app drawer or with `adb shell am instrument`, and no other files need to
be pushed to the device.

Usually the traces are run with the ANGLE scripts, see
[Running traces with the ANGLE scripts](#running-traces-with-the-angle-scripts).

The trace APKs are separate from `angle_trace_tests`, which is built and runs as before.

By default the APKs also contain the ANGLE built in the output directory, and the Vulkan debug
layers it uses. With gn arg `angle_trace_apks_trimmed = true` the APKs are trimmed to what's needed
to run the trace, without ANGLE, the debug layers or other extra libraries. The trace then runs on
the device's GLES driver, which is the device's ANGLE if it is selected for the trace's package
through Android's ANGLE driver-selection settings.

## Building

Follow [restricted_traces/README.md](../src/tests/restricted_traces/README.md) to get the traces
and [DevSetupAndroid.md](DevSetupAndroid.md) for the Android build setup. Then add these GN args:

```
# Enables the trace targets but doesn't build them
build_angle_trace_perf_tests = true
# Adds the trace APK targets to be built
angle_trace_per_apk = true

# Optional: only build some traces. Without it, all traces are built.
angle_restricted_traces = [ "modern_combat_5 3", "1945_air_force 1" ]

# Optional: trim the APKs (no ANGLE or debug layers), to run on the device's GLES driver or ANGLE
# angle_trace_apks_trimmed = true
```

Build the trace APKs:

```
autoninja -C out/Android angle_trace_per_apk_tests
```

This produces `out/Android/angle_trace_apks/angle_trace_<trace>.apk` for each trace. The package
name of each APK is `com.android.angle.test.trace_<trace>`, so the APKs of different traces can be
installed at the same time. `out/Android/gen/trace_apks.json` lists the traces with their APK and
package suffix.

To build a single trace's APK, use its target, e.g. `angle_trace_apk_modern_combat_5`.

Note: the trace APKs can be built alongside the other trace tests in the same output directory.
`angle_trace_per_apk_tests` doesn't build `angle_trace_tests`; to build both, pass both targets:
`autoninja -C out/Android angle_trace_perf_tests angle_trace_per_apk_tests`. Running `autoninja`
with no target builds everything, including both.

## Running traces with the ANGLE scripts

With `--trace-per-apk`, the ANGLE scripts install, set up and run each trace's APK in turn. Except
for `restricted_trace_perf.py`, they don't change the device's driver settings: for trimmed APKs,
select ANGLE for each trace's package first if that's what you want to run on (see [Trimmed APKs](#trimmed-apks)).

Examples:

```
cd out/Android
../../src/tests/run_angle_android_test.py --suite=angle_trace_tests --trace-per-apk --filter='*modern_combat_5' --verbose
../../src/tests/run_perf_tests.py -T --trace-per-apk --filter='*modern_combat_5'
../../src/tests/restricted_traces/restricted_trace_gold_tests.py --trace-per-apk
```

Without `--trace-per-apk`, the scripts run `angle_trace_tests` as usual.

The gold tests (`restricted_trace_gold_tests.py`) compare screenshots of the ANGLE built in the
output directory, so they don't support `angle_trace_apks_trimmed = true`. With it, the
script stops with an error before running any trace.

`restricted_trace_perf.py` also takes `--trace-per-apk`. For example, to measure
`modern_combat_5` for 10 seconds:

```
out/Android/restricted_trace_perf --trace-per-apk --filter='modern_combat_5' --fixedtime 10 --output-tag mc5
```

See the usage notes at the top of `src/tests/restricted_traces/restricted_trace_perf.py` and its
`--help` for the other options. In trace-per-APK mode, the default `--angle-package` is the
trace's own APK if it bundles ANGLE, and the ANGLE on the device (`system`) for trimmed APKs.
It selects the driver for each `--renderer` itself, and deletes the driver-selection settings
when it finishes without restoring their previous values.

The scripts uninstall each trace's APK when they're done with the trace to conserve space, so
that only one trace APK is installed at a time. To instead keep the APKs installed, add 
`--keep-trace-apks`. A kept APK is only reinstalled when it changes. To uninstall a kept
trace APK:

```
adb uninstall com.android.angle.test.trace_modern_combat_5
```

## Running a trace with adb only

The trace APKs don't need the ANGLE scripts. This is for environments that can't run them, such
as Tradefed, or for running one trace by hand. These steps use `modern_combat_5` as an example.

Install the APK:

```
adb install -r -d out/Android/angle_trace_apks/angle_trace_modern_combat_5.apk
```

Run the trace. Test arguments go in `CommandLineFlags`, separated by `\ ` (for example
`--verbose\ --fixed-test-time-with-warmup\ 10`):

```
adb shell am instrument -w \
    -e org.chromium.native_test.NativeTestInstrumentationTestRunner.StdoutFile /data/user/0/com.android.angle.test.trace_modern_combat_5/files/out.txt \
    -e org.chromium.native_test.NativeTest.CommandLineFlags "--verbose" \
    -e org.chromium.native_test.NativeTestInstrumentationTestRunner.ShardNanoTimeout 1000000000000000000 \
    -e org.chromium.native_test.NativeTestInstrumentationTestRunner.NativeTestActivity com.android.angle.test.AngleUnitTestActivity \
    com.android.angle.test.trace_modern_combat_5/org.chromium.build.gtest_apk.NativeTestInstrumentationTestRunner
```

Read the test output:

```
adb shell run-as com.android.angle.test.trace_modern_combat_5 cat files/out.txt
```

The trace can also be started from the app's launcher icon (labeled with the trace name) or with
`adb shell am start -n com.android.angle.test.trace_modern_combat_5/com.android.angle.test.AngleUnitTestActivity`.
It then runs with the default test arguments and writes its output to `files/stdout.txt`.

## Trimmed APKs

An APK built with `angle_trace_apks_trimmed = true` runs on the device's default GLES driver.
To run it on the device's ANGLE instead, select ANGLE for the trace's package before running it.
`angle_debug_package`, if set, selects which ANGLE APK is used; delete it to use the ANGLE that is
part of the system image.

```
adb shell settings put global angle_gl_driver_selection_pkgs com.android.angle.test.trace_modern_combat_5
adb shell settings put global angle_gl_driver_selection_values angle
```
