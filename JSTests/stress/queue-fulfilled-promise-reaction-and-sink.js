function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`Expected ${expected}, got ${actual}`);
}

// 1. Primitive fulfilled promise + .then() (FulfillHandler)
function chainPrimitive(x) {
    return Promise.resolve(x).then(v => v + 1);
}
noInline(chainPrimitive);

// 2. Non-thenable object fulfilled promise + .then() (FulfillHandler)
function Plain(v) { this.v = v; }
const plainObj = new Plain(41);
function chainObject() {
    return Promise.resolve(plainObj).then(o => o.v + 1);
}
noInline(chainObject);

// 3. Fulfilled promise + .catch() (RejectHandler)
function chainCatch(x) {
    return Promise.resolve(x).catch(e => -1);
}
noInline(chainCatch);

// 4. OSR exit while NewResolvedPromise is sunk as PhantomNewPromise
let shouldExit = false;
function checkExit(p, flag) {
    if (flag) {
        OSRExit();
        return p;
    }
    return null;
}
function osrExitWithSunkResolvedPromise(x, flag) {
    const p = Promise.resolve(x);
    const escaped = checkExit(p, flag);
    if (escaped)
        return escaped;
    return p.then(v => v * 2);
}
noInline(osrExitWithSunkResolvedPromise);

// 5. OSR exit with a sunk NewObject inside a sunk NewResolvedPromise
function osrExitSunkObjectInsideResolvedPromise(x, flag) {
    const obj = { value: x };
    const p = Promise.resolve(obj);
    if (flag) {
        OSRExit();
        return p;
    }
    return p.then(o => o.value + 10);
}
noInline(osrExitSunkObjectInsideResolvedPromise);

// 5b. Cyclic reference between sunk NewObject and sunk NewResolvedPromise on OSR exit
function osrExitCyclicResolvedPromise(x, flag) {
    const obj = { value: x, self: null };
    const p = Promise.resolve(obj);
    obj.self = p;
    if (flag) {
        OSRExit();
        return obj;
    }
    return p.then(o => o.value + 20);
}
noInline(osrExitCyclicResolvedPromise);

// 6. Queue expansion past ring-buffer capacity in FTL
function expandQueue(n) {
    const arr = new Array(n);
    for (let i = 0; i < n; ++i)
        arr[i] = Promise.resolve(i).then(v => v + 1);
    return Promise.all(arr);
}
noInline(expandQueue);

let done = false;
const iterations = Math.min(testLoopCount, 10000);
(async function main() {
    for (let i = 0; i < iterations; ++i) {
        const p1 = chainPrimitive(i);
        const p2 = chainObject();
        const p3 = chainCatch(i);
        const p4 = osrExitWithSunkResolvedPromise(i, false);
        const p5 = osrExitSunkObjectInsideResolvedPromise(i, false);
        const p5b = osrExitCyclicResolvedPromise(i, false);
        if (i === iterations - 1) {
            shouldBe(await p1, iterations);
            shouldBe(await p2, 42);
            shouldBe(await p3, iterations - 1);
            shouldBe(await p4, (iterations - 1) * 2);
            shouldBe(await p5, iterations - 1 + 10);
            shouldBe(await p5b, iterations - 1 + 20);
        }
    }

    // Trigger OSR exit materialization of PhantomNewPromise with PromiseFulfilledValuePLoc
    const pExit1 = osrExitWithSunkResolvedPromise(123, true);
    shouldBe(pExit1 instanceof Promise, true);
    shouldBe(await pExit1, 123);

    const pExit2 = osrExitSunkObjectInsideResolvedPromise(77, true);
    shouldBe(pExit2 instanceof Promise, true);
    shouldBe((await pExit2).value, 77);

    const objExit3 = osrExitCyclicResolvedPromise(55, true);
    shouldBe(objExit3.value, 55);
    shouldBe(objExit3.self instanceof Promise, true);
    shouldBe(await objExit3.self, objExit3);

    // Queue expansion
    const expanded = await expandQueue(2048);
    shouldBe(expanded.length, 2048);
    shouldBe(expanded[0], 1);
    shouldBe(expanded[2047], 2048);

    // Invalidation: adding .then to Plain.prototype
    Plain.prototype.then = function(resolve) { resolve({ v: 999 }); };
    shouldBe(await chainObject(), 1000);

    done = true;
})();
drainMicrotasks();
shouldBe(done, true);
