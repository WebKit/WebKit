function check(actual, expected, what) {
    if (actual !== expected)
        throw new Error(what + ": expected " + expected + " but got " + actual);
}

let log;

async function awaitsFulfilled(name) {
    log.push(name + "1");
    await 1;
    log.push(name + "2");
    await Promise.resolve(2);
    log.push(name + "3");
    return name;
}

async function awaitsRejected(name) {
    log.push(name + "1");
    try {
        await Promise.reject(new Error(name));
    } catch (error) {
        log.push(name + " caught " + error.message);
    }
    await null;
    log.push(name + "2");
}

async function throwsAfterAwait(name) {
    await undefined;
    log.push(name + " throws");
    throw new Error(name);
}

async function awaitsThenable(name) {
    let value = await { then(resolve) { log.push(name + " then"); resolve(name + " value"); } };
    log.push(value);
}

async function awaitsPending(name, promise) {
    log.push(name + " waits");
    let value = await promise;
    log.push(name + " got " + value);
}

function run(otherRealmAsync) {
    log = [];
    let resolvePending;
    let pending = new Promise(resolve => resolvePending = resolve);

    Promise.resolve().then(() => log.push("reaction1"));
    awaitsFulfilled("a").then(value => log.push("a done " + value));
    awaitsRejected("r");
    throwsAfterAwait("t").catch(error => log.push("t rejected " + error.message));
    awaitsThenable("n");
    awaitsPending("p", pending);
    otherRealmAsync(log).then(value => log.push("o done " + value));
    Promise.resolve().then(() => { log.push("reaction2"); resolvePending("x"); });
    awaitsFulfilled("b").then(value => log.push("b done " + value));
    drainMicrotasks();
    return log.join(",");
}

let other = createGlobalObject();
let otherRealmAsync = other.Function("log", "return (async function () { log.push('o1'); await 1; log.push('o2'); await 2; log.push('o3'); return 'o'; })();");

let expected = [
    "a1", "r1", "p waits", "o1", "b1",
    "reaction1", "a2", "r caught r", "t throws", "n then", "o2", "reaction2", "b2",
    "a3", "r2", "t rejected t", "n value", "o3", "p got x", "b3",
    "a done a", "o done o", "b done b",
].join(",");

for (let i = 0; i < testLoopCount; ++i)
    check(run(otherRealmAsync), expected, "iteration " + i);

// Many concurrently suspended async functions, so that resumptions follow one another in the queue.
async function counter(results, index) {
    let total = 0;
    for (let i = 0; i < 4; ++i)
        total += await i;
    results[index] = total + index;
}

for (let i = 0; i < testLoopCount / 10; ++i) {
    let results = new Array(100);
    for (let j = 0; j < 100; ++j)
        counter(results, j);
    drainMicrotasks();
    for (let j = 0; j < 100; ++j)
        check(results[j], 6 + j, "counter " + j);
}
