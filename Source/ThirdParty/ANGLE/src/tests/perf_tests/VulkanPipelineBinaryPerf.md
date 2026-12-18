# VulkanPipelineBinaryPerf

`VulkanPipelineBinaryBenchmark` in `angle_perftests` measures how quickly an application gets its
Vulkan pipelines back on a later run. It compares ANGLE's two ways of storing pipelines in the
blob cache:

- **Pipeline cache:** ANGLE creates pipelines against `VkPipelineCache`. Depending on the device,
  it stores each program's pipeline cache data in the program's binary, or keeps one global
  `VkPipelineCache` and periodically syncs all of it, compressed and split into chunks, to the
  blob cache. A later run reads that back before it creates its first pipeline.
- **Pipeline binaries:** with `VK_KHR_pipeline_binary` (the `preferPipelineBinaries` feature),
  ANGLE stores one blob cache entry per driver pipeline key as pipelines are created. A later run
  reads back only the pipelines it creates.

The benchmark is meant to show what switching from the pipeline cache to pipeline binaries
does for an application: how long loading takes, how much memory the process uses, and how much
storage the cache takes. See [Pipeline Binary Caching](../../libANGLE/renderer/vulkan/doc/PipelineBinaryCaching.md)
for the design.

## What It Does

Each story runs three phases, in order, against one blob cache:

| Phase     | What it models                                                                  |
| --------- | ------------------------------------------------------------------------------- |
| `cold`    | The first run. Every pipeline is created from scratch and stored.               |
| `warm`    | A later run that creates every pipeline again, all found in the cache.          |
| `partial` | A later run that creates about 5% of them, at least 10, as loading one level would. |

Each phase gets a new Display, and the cache's directory is reopened, which is what a process
restart looks like to ANGLE. The phases are one test, so that sharding can never separate a warm
phase from the cold phase that filled its cache.

Stories are named `<N>_<workload>_<cache type>`, as in `100_deferred_draw_pipeline_binary`, and
cold and warm draw all N programs. Partial draws only M of them, so its results are recorded for a
story that says so, as in `100_deferred_draw_10_partial_pipeline_binary`. Compare partial's numbers
with each other, not with warm's.

### Workloads

Every story compiles, links and draws N programs with one pipeline each, from source in every
phase, so ANGLE's own shader and program blobs come from the blob cache too. The shaders are
composed per program from a set of snippets, so programs differ in code as well as constants. The
workloads differ in when programs are linked:

- `draw_immediately`: each program is linked and drawn in turn, so ANGLE creates each pipeline
  as it's drawn. Some applications do this while they run, and it shouldn't be slow.
- `deferred_draw`: every program is linked before any is drawn, as applications do while
  loading. Draws then shouldn't wait on pipelines.

Applications that keep their own program binaries load them with `glProgramBinary`. That isn't
measured yet: in later phases ANGLE already loads each program from its own program blob in the
same way.

### Cache Types

Each workload comes as `..._pipeline_binary`, and as `..._pipeline_cache` to compare it with. The
pipeline cache stories are disabled, so they run only when asked for.

- Every story runs with the device's defaults otherwise, such as `warmUpPipelineCacheAtLink` and
  graphics pipeline libraries, so that the results reflect what the device ships.
- `pipeline_cache` turns `preferPipelineBinaries` off.
- `pipeline_binary` turns `allowPipelineBinariesForTesting` on. The story is skipped if ANGLE
  didn't enable `VK_KHR_pipeline_binary` on the device.

### Modelling an Application

The benchmark models an application wherever that decides what the cache does:

- Frames are presented every 16.7 ms while loading, and for two seconds after the last new
  pipeline. Where ANGLE syncs its global pipeline cache, it does so every 60 frames, so presenting
  after every draw would sync it far more often than an application does, and not presenting at
  all would sync it only at the end.
- On Linux and Android, the blob cache is dropped from the kernel's page cache before each phase,
  so entries are read from storage, as they are after a reboot or under memory pressure. Without
  this, a later phase reads the cache from memory and the results look much better than any real
  restart.
- On Linux, the cache is kept under `$XDG_CACHE_HOME` or `~/.cache`, because `/tmp` is often a
  memory-backed `tmpfs` that can't be evicted. The benchmark warns if part of the cache is still
  resident after eviction.
- Each story salts its shaders with the time it started, in nanoseconds, which changes every
  shader's SPIR-V. Drivers keep shader caches of their own that outlive the process, and the
  stories draw the same programs, so without the salt a cold phase could find its pipelines in the
  driver's cache from an earlier run or story. There is no portable way to turn those caches off.
- The test's blob cache, `util/test_blob_cache`, uses Android's multifile format and eviction, with
  its limits raised to 1 GiB, so that it doesn't evict with most drivers.

### Checks

The benchmark stops at the first thing that would make a measurement meaningless:

- A program that fails to link fails the story, as it would draw nothing and report a very good
  time.
- The cold phase has to store entries, and later phases have to find entries and store none. A
  later phase that stores entries didn't find what the cold phase stored, and so measured a cold
  cache.
- Pipeline binary stories are skipped on Linux Intel, where the driver can report a different
  global pipeline key for a later phase's device than for the cold phase's, which makes the
  pipeline binaries the cold phase stored of no use.
- If the cold phase stores more than the test's blob cache holds, the story is skipped, as later
  phases would find only part of it. Some drivers give binaries large enough for this.

## Metrics

Each metric is reported per phase, as `<phase>_<metric>`:

| Metric                   | Units | Meaning                                                           |
| ------------------------ | ----- | ----------------------------------------------------------------- |
| `time_to_link_all`       | ms    | Linking every program. `deferred_draw` only.                      |
| `time_to_first_draw`     | ms    | Until the first draw has finished on the GPU.                     |
| `time_to_all_draws`      | ms    | Until the last draw has finished on the GPU.                      |
| `resident_memory`        | bytes | The process's resident memory at the end of the phase.            |
| `disk_cache_size`        | bytes | The blob cache's size on disk after the phase.                    |
| `disk_cache_files`       | count | The number of files it's stored in.                               |
| `blob_cache_hits`        | count | Entries the phase found in the blob cache.                        |
| `blob_cache_stores`      | count | Entries the phase stored.                                         |

In `draw_immediately`, linking happens as each program is first drawn, so `time_to_all_draws`
includes it. In `deferred_draw`, `time_to_all_draws` starts after `time_to_link_all`, and the
two add up to the phase's loading time.

## Running It

Build `angle_perftests` with `is_debug=false`:

```sh
autoninja -C out/Release angle_perftests
out/Release/angle_perftests --gtest_filter='*VulkanPipelineBinaryBenchmark*'
```

The default stories are pipeline binary stories of 100 and 1000 programs. Stories of 10000 and 20000
are disabled, as filling them takes minutes, and so are the pipeline cache stories; to run them,
add `--gtest_also_run_disabled_tests`:

```sh
# 10000 programs, linked before drawing, with pipeline binaries
out/Release/angle_perftests --gtest_also_run_disabled_tests \
    --gtest_filter='*VulkanPipelineBinaryLargeBenchmark*10000_deferred_draw*'

# The same with the pipeline cache, to compare
out/Release/angle_perftests --gtest_also_run_disabled_tests \
    --gtest_filter='*VulkanPipelineBinaryPipelineCacheBenchmark*10000_deferred_draw*'
```

On Android, run it through the usual runner, with a longer shard timeout for the larger stories.
The results are in the JSON results file:

```sh
autoninja -C out/Android angle_perftests
out/Android/bin/run_angle_perftests -d <serial> --shard-timeout=3000 \
    --gtest_filter='*VulkanPipelineBinaryBenchmark*' --json-results-file=results.json
```

### Raising Android's Limits

On Android, ANGLE stops syncing its global pipeline cache once it's larger than twice the blob
cache's size limit, which comes from `ro.egl.blobcache.multifile_limit` and defaults to 32 MB.
Where ANGLE syncs it, large pipeline cache stories therefore measure that cap, which is what a
shipping device does. To measure
beyond it, `android_blobcache_perf.py` raises the limits with debug properties, runs a story for
each cache type, prints a table, and restores the device's settings afterwards:

```sh
autoninja -C out/Android angle_perftests

# Android's own multifile blob cache, one phase per process
out/Android/android_blobcache_perf -n 10000 -d <serial>

# Every phase in one process against the test's blob cache, with the limits raised, linking and
# drawing each program in turn
out/Android/android_blobcache_perf -n 10000 -w draw_immediately --test-blob-cache
```

By default the script measures Android's own blob cache. The platform EGL loader loads ANGLE from
the test APK, so the device has to allow that, and the multifile blob cache has to be on. The
platform blob cache lives as long as the process, so each phase runs in a process of its own, as a
disabled `VulkanPipelineBinaryAndroidBenchmark` story of its own, and the hit and store counts
aren't available. The loader doesn't pass display attributes on, so the script sets each cache
type's feature overrides with debug properties. The script checks that `GL_VERSION` reports the
commit the build directory's ANGLE was built at, so a device that loads another driver, including an
ANGLE of its own, fails rather than reporting the wrong numbers.

## Using It Effectively

- **Compare cache types on one device.** The two cache types of a story run the same work on the
  same device, so their ratio is the useful number. Absolute times vary a lot between devices and
  drivers.
- **Look at warm and partial together.** Warm shows the cost of getting everything back; partial
  shows what an application that needs only some of its pipelines pays. A global pipeline cache
  is read back whole regardless, so it tends to look best when the whole cache is small and is all
  needed, and pipeline binaries tend to look best in partial phases and large caches.
- **Use the large stories for scale.** 100 and 1000 programs fit comfortably in any cache. Large
  applications have many thousands of pipelines, which is where reading only what's needed, and
  the global pipeline cache's size cap, matter.
- **Repeat runs.** Loading times depend on storage, CPU frequency and thermal state. Run each story
  several times, ideally on an idle device at a stable temperature, and compare medians.
- **Check the cold phase.** Cold times should be about the same for both cache types, since both
  create every pipeline from scratch. A large difference points at something other than the cache.
- **Watch for the eviction warning.** If the benchmark warns that the cache is still resident, its
  storage is in memory and later phases are reading memory rather than storage.
