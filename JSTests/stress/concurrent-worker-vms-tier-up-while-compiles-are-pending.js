//@ skip if $memoryLimited
//@ defaultRun; runDefault("--numberOfDFGCompilerThreads=1")

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error('bad value: ' + actual + ' expected: ' + expected);
}

const workerSource = `
function leaf(i) {
    return { value: i * 7 };
}
function hot(n) {
    let sum = 0;
    for (let i = 0; i < n; ++i)
        sum = (sum + leaf(i).value) | 0;
    return sum;
}
function makeEphemeral() {
    return new Function("n", "let s = 0; for (let i = 0; i < n; ++i) s = (s + i) | 0; return s;");
}
onmessage = (event) => {
    let result = 0;
    for (let i = 0; i < event.data.calls; ++i) {
        result = (result + hot(event.data.n)) | 0;
        if (i === 1 || i === 25) {
            let ephemeral = makeEphemeral();
            for (let j = 0; j < 20; ++j)
                ephemeral(event.data.n);
            ephemeral = null;
            gc();
        }
    }
    let pending = makeEphemeral();
    for (let j = 0; j < 20; ++j)
        pending(event.data.n);
    postMessage(result);
    close();
};
`;

function expected(calls, n) {
    let sum = 0;
    for (let i = 0; i < n; ++i)
        sum = (sum + i * 7) | 0;
    return Math.imul(sum, calls);
}

const rounds = 2;
const workersPerRound = 6;
const n = Math.min(testLoopCount, 500);
const calls = Math.max(10, Math.floor(testLoopCount / 200));
const expectedResult = expected(calls, n);
asyncTestStart(1);

function runRound(round) {
    let remaining = workersPerRound;
    for (let i = 0; i < workersPerRound; ++i) {
        const worker = new Worker(workerSource, { source: "string" });
        worker.onmessage = (event) => {
            shouldBe(event.data, expectedResult);
            if (--remaining)
                return;
            if (round + 1 === rounds)
                asyncTestPassed();
            else
                runRound(round + 1);
        };
        worker.postMessage({ calls, n });
    }
}
runRound(0);
