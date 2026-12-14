//@ requireOptions("--usePollingTraps=true", "--watchdog=20")
// terminate() must wake a worker parked in Atomics.wait even when another trap is already pending for it.
// The watchdog's timer fires on the parked worker, and with polling traps nothing services that trap, so the
// worker's stop request is already set when terminate() fires. If the worker is not woken, the shell never exits.
const worker = new Worker(`
    postMessage("waiting");
    Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0);
`, { source: "string" });

worker.onmessage = function () {
    setTimeout(() => worker.terminate(), 100);
};
