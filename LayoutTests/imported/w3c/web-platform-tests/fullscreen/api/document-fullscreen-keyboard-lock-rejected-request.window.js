// META: script=/resources/testdriver.js
// META: script=/resources/testdriver-actions.js
// META: script=/resources/testdriver-vendor.js
// META: timeout=long

// requestFullscreen() can resolve before fullscreenchange dispatches, so a late enter event would otherwise trip the unexpected-exit listener.
async function enterFullscreenWithKeyboardLock(t) {
  const { promise: entered, resolve } = Promise.withResolvers();
  document.addEventListener("fullscreenchange", resolve, { once: true, signal: t.get_signal() });
  await test_driver.bless("requestFullscreen", () => document.body.requestFullscreen({ keyboardLock: "browser" }));
  await entered;
  assert_equals(document.fullscreenElement, document.body, "fullscreen should activate");
}

// exitFullscreen() can resolve before fullscreenchange dispatches, so a stale exit event would otherwise leak into the next test.
async function exitFullscreenIfActive() {
  if (!document.fullscreenElement)
    return;
  const { promise: exited, resolve } = Promise.withResolvers();
  const controller = new AbortController();
  document.addEventListener("fullscreenchange", resolve, { once: true, signal: controller.signal });
  try {
    await document.exitFullscreen();
    await exited;
  } catch {
    controller.abort();
  }
}

// Resolves when Escape reaches the page, and rejects if fullscreen exits first.
async function tapEscapeAndExpectItReachesPage(t) {
  const { promise: keydown, resolve } = Promise.withResolvers();
  const signal = t.get_signal();
  document.addEventListener("keydown", e => { if (e.key == "Escape") resolve(); }, { signal });
  document.addEventListener("fullscreenchange", t.unreached_func("fullscreen should not exit"), { signal });
  await test_driver.send_keys(document.body, '\uE00C');
  await keydown;
}

promise_test(async t => {
  t.add_cleanup(exitFullscreenIfActive);

  await enterFullscreenWithKeyboardLock(t);

  // The transient activation is spent, so this request is rejected before it can start a session.
  await promise_rejects_js(t, TypeError, document.createElement("div").requestFullscreen());

  await tapEscapeAndExpectItReachesPage(t);
  assert_equals(document.fullscreenElement, document.body, "fullscreen should stay");
}, "A request rejected synchronously should not change the keyboard lock of the active session");

promise_test(async t => {
  t.add_cleanup(exitFullscreenIfActive);

  await enterFullscreenWithKeyboardLock(t);

  // This request passes the synchronous checks and is then rejected by the queued task.
  const removed = document.createElement("div");
  document.body.appendChild(removed);
  await test_driver.bless("requestFullscreen", async () => {
    const request = removed.requestFullscreen();
    removed.remove();
    await promise_rejects_js(t, TypeError, request);
  });

  await tapEscapeAndExpectItReachesPage(t);
  assert_equals(document.fullscreenElement, document.body, "fullscreen should stay");
}, "A request rejected by the queued task should not change the keyboard lock of the active session");
