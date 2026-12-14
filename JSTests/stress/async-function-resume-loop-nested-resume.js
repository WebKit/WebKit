function check(actual, expected, what) {
    if (actual !== expected)
        throw new Error(what + ": expected " + expected + " but got " + actual);
}

let log;

async function queued(name) {
    log.push(name + "1");
    await 0;
    log.push(name + "2");
}

// Reading the awaited promise's constructor throws, so the await resumes this function synchronously, inside the job
// that called it. That must not also run the resumptions queued behind it.
async function resumedInsideJob(name) {
    const promise = Promise.resolve(0);
    Object.defineProperty(promise, "constructor", { get() { throw new Error(name); } });
    try {
        await promise;
    } catch (error) {
        log.push(name + " caught " + error.message);
    }
    log.push(name + " done");
}

function run() {
    log = [];
    Promise.resolve().then(() => {
        queued("a");
        queued("b");
        resumedInsideJob("f");
        log.push("job end");
    });
    drainMicrotasks();
    return log.join(",");
}

const expected = "a1,b1,f caught f,f done,job end,a2,b2";
for (let i = 0; i < testLoopCount; ++i)
    check(run(), expected, "iteration " + i);
