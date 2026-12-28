// META: script=/common/gc.js
'use strict';

promise_test(async () => {
  const controller = new AbortController();
  let subscriber = null;
  let teardownCalls = 0;
  let gcPromise = null;

  const source = new Observable(s => {
    subscriber = s;
    s.addTeardown(() => {
      teardownCalls++;
      gcPromise = garbageCollect();
    });
  });

  source.subscribe({}, {signal: controller.signal});
  assert_equals(teardownCalls, 0, "teardown does not run before abort");

  controller.abort();
  assert_equals(teardownCalls, 1,
      "teardown runs once, synchronously, as part of abort");
  assert_not_equals(gcPromise, null,
      "garbage collection was started from inside teardown");

  await gcPromise;
  assert_equals(teardownCalls, 1, "teardown does not run again after GC");
  assert_false(subscriber.active, "subscriber is inactive after abort");
  assert_true(subscriber.signal.aborted, "subscriber's signal is aborted");
}, "Garbage collection inside a teardown run by aborting the subscription " +
   "does not crash or hang");
