//@ requireOptions("--useDollarVM=1")

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

function* gen(seed) {
    let a = seed + 1;
    let b = { value: seed + 2 };
    let c = [seed + 3];
    let d = `${seed + 4}`;
    let e = seed + 5;
    let resumed = yield a;
    yield a + b.value + c[0] + Number(d) + e + resumed;
    return a + b.value + c[0] + Number(d) + e;
}

async function* asyncGen(seed) {
    let a = seed + 1;
    let b = { value: seed + 2 };
    let c = [seed + 3];
    let d = `${seed + 4}`;
    let e = seed + 5;
    let resumed = yield a;
    let awaited = await (resumed + b.value);
    yield a + c[0] + Number(d) + e + awaited;
    return a + b.value + c[0] + Number(d) + e;
}

async function asyncFn(seed, p1, p2) {
    let a = seed + 1;
    let b = { value: seed + 2 };
    let c = [seed + 3];
    let d = `${seed + 4}`;
    let e = seed + 5;
    let first = await p1;
    let second = await p2;
    return a + b.value + c[0] + Number(d) + e + first + second;
}

asyncTestStart(1);

let g = gen(10);
let ag = asyncGen(10);
let resolveAsyncFn1;
let resolveAsyncFn2;
let afResult;
let afError;
asyncFn(
    10,
    new Promise((resolve) => { resolveAsyncFn1 = resolve; }),
    new Promise((resolve) => { resolveAsyncFn2 = resolve; })
).then((value) => { afResult = value; }, (error) => { afError = error; });

let agError;

// Regenerate bodies in the same CodeGenerationMode before first resume (gen, asyncGen)
// and before first await resume (asyncFn).
$vm.deleteAllCodeWhenIdle();
setTimeout(() => {
    fullGC();

    shouldBe(g.next().value, 11);

    let agFirst;
    ag.next().then((result) => { agFirst = result; }, (error) => { agError = error; });
    resolveAsyncFn1(100);
    drainMicrotasks();

    if (agError)
        throw agError;
    if (afError)
        throw afError;
    shouldBe(agFirst.value, 11);
    shouldBe(agFirst.done, false);

    // Regenerate again in the same CodeGenerationMode while all three are suspended mid-body.
    $vm.deleteAllCodeWhenIdle();
    setTimeout(() => {
        fullGC();

        shouldBe(g.next(100).value, 11 + 12 + 13 + 14 + 15 + 100);
        let last = g.next();
        shouldBe(last.value, 11 + 12 + 13 + 14 + 15);
        shouldBe(last.done, true);

        let agSecond;
        let agThird;
        ag.next(100).then((result) => { agSecond = result; }, (error) => { agError = error; });
        ag.next().then((result) => { agThird = result; }, (error) => { agError = error; });
        resolveAsyncFn2(200);
        drainMicrotasks();

        if (agError)
            throw agError;
        if (afError)
            throw afError;
        shouldBe(agSecond.value, 11 + 12 + 13 + 14 + 15 + 100);
        shouldBe(agSecond.done, false);
        shouldBe(agThird.value, 11 + 12 + 13 + 14 + 15);
        shouldBe(agThird.done, true);
        shouldBe(afResult, 11 + 12 + 13 + 14 + 15 + 100 + 200);

        for (let i = 0; i < testLoopCount; ++i) {
            let iter = gen(i);
            shouldBe(iter.next().value, i + 1);
            shouldBe(iter.next(10).value, 5 * i + 25);
            let done = iter.next();
            shouldBe(done.value, 5 * i + 15);
            shouldBe(done.done, true);
        }

        asyncTestPassed();
    }, 0);
}, 0);
