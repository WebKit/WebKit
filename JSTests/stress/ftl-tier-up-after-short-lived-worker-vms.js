//@ skip if not $jitTests or not $isFTLPlatform
//@ runFTLEager("--ftlMinimumExpectedVMLifetimeMS=1000000")
//@ runFTLEagerNoCJITValidate("--ftlMinimumExpectedVMLifetimeMS=1000000")

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error('bad value: ' + actual + ' expected: ' + expected);
}

const workerSource = `
let sawFTL = false;
function hot(n) {
    let sum = 0;
    for (let i = 0; i < n; ++i)
        sum = (sum + i * 3) | 0;
    if ($vm.ftlTrue())
        sawFTL = true;
    return sum;
}
onmessage = (event) => {
    let result = 0;
    for (let i = 0; i < event.data.calls; ++i)
        result = (result + hot(event.data.n)) | 0;
    // The VM drops this waiter only when it is destroyed, which lets the parent observe that.
    Atomics.waitAsync(new Int32Array(event.data.buffer), 0, 0);
    postMessage({ result, sawFTL });
};
`;

function expected(calls, n) {
    let sum = 0;
    for (let i = 0; i < n; ++i)
        sum = (sum + i * 3) | 0;
    let result = 0;
    for (let i = 0; i < calls; ++i)
        result = (result + sum) | 0;
    return result;
}

const buffer = new SharedArrayBuffer(4);
const flag = new Int32Array(buffer);
const shortLivedWorkers = 3;
asyncTestStart(1);

function run(index) {
    const isLast = index === shortLivedWorkers;
    const calls = isLast ? 500 : 30;
    const n = isLast ? 5000 : 1000;
    const worker = new Worker(workerSource, { source: "string" });
    worker.onmessage = (event) => {
        shouldBe(event.data.result, expected(calls, n));
        shouldBe(waiterListSize(flag, 0), 1);
        worker.terminate();
        if (isLast) {
            if (event.data.sawFTL)
                throw new Error("a young worker VM ran FTL code after earlier worker VMs died young");
            asyncTestPassed();
            return;
        }
        while (waiterListSize(flag, 0)) { }
        run(index + 1);
    };
    worker.postMessage({ calls, n, buffer });
}
run(0);
