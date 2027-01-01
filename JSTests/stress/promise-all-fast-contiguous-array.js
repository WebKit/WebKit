function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`Expected ${expected}, got ${actual}`);
}

let done = false;
(async function main() {
    // 1. Empty array
    const empty = await Promise.all([]);
    shouldBe(Array.isArray(empty), true);
    shouldBe(empty.length, 0);

    // 2. All pending plain promises resolved out of order (primitives + objects)
    const resolvers = [];
    const pending = [];
    for (let i = 0; i < 64; ++i) {
        pending.push(new Promise(r => { resolvers.push(r); }));
    }
    const allPending = Promise.all(pending);
    for (let i = 63; i >= 0; --i)
        resolvers[i](i % 2 === 0 ? i : { idx: i });
    const resPending = await allPending;
    shouldBe(resPending.length, 64);
    for (let i = 0; i < 64; ++i) {
        if (i % 2 === 0)
            shouldBe(resPending[i], i);
        else
            shouldBe(resPending[i].idx, i);
    }

    // 3. Mixed: prefix of pending plain promises, then fulfilled, primitive, thenable, shared promise
    let rA, rB, rShared;
    const pA = new Promise(r => { rA = r; });
    const pB = new Promise(r => { rB = r; });
    const pShared = new Promise(r => { rShared = r; });
    let sharedSide = 0;
    pShared.then(v => { sharedSide = v; });
    const thenable = { then(resolve) { resolve("thenable-val"); } };
    const allMixed = Promise.all([pA, pB, Promise.resolve(3), 4, thenable, pShared]);
    rB(2);
    rA(1);
    rShared(6);
    const resMixed = await allMixed;
    shouldBe(resMixed.length, 6);
    shouldBe(resMixed[0], 1);
    shouldBe(resMixed[1], 2);
    shouldBe(resMixed[2], 3);
    shouldBe(resMixed[3], 4);
    shouldBe(resMixed[4], "thenable-val");
    shouldBe(resMixed[5], 6);
    shouldBe(sharedSide, 6);

    // 4. Sparse array with hole after pending prefix
    let rH;
    const sparse = new Array(3);
    sparse[0] = new Promise(r => { rH = r; });
    sparse[2] = Promise.resolve(99);
    const allSparse = Promise.all(sparse);
    rH(11);
    const resSparse = await allSparse;
    shouldBe(resSparse.length, 3);
    shouldBe(resSparse[0], 11);
    shouldBe(resSparse[1], undefined);
    shouldBe(resSparse[2], 99);

    // 5. Rejection mid-way after pending prefix
    let rOk, rejErr;
    const pOk = new Promise(r => { rOk = r; });
    const pErr = new Promise((_, rej) => { rejErr = rej; });
    const allRej = Promise.all([pOk, pErr]);
    rOk(1);
    rejErr("boom");
    let caught = null;
    try {
        await allRej;
    } catch (e) {
        caught = e;
    }
    shouldBe(caught, "boom");

    // 6. Exception from getter installed mid-iteration after pending prefix must reject returned promise
    let rG;
    const arrWithGetter = new Array(3);
    arrWithGetter[0] = new Promise(r => { rG = r; });
    const getterTrigger = Promise.resolve(0);
    getterTrigger.then = function(onFulfilled) {
        Object.defineProperty(arrWithGetter, 2, {
            get() { throw new TypeError("getter-boom"); },
            configurable: true,
        });
        onFulfilled(2);
    };
    arrWithGetter[1] = getterTrigger;
    const allGetter = Promise.all(arrWithGetter);
    rG(1);
    let getterCaught = null;
    try {
        await allGetter;
    } catch (e) {
        getterCaught = e.message;
    }
    shouldBe(getterCaught, "getter-boom");

    // 7. Inline reaction bitmask bailouts reached directly in the fast prefix loop
    {
        let r0, rOne;
        const p0 = new Promise(r => { r0 = r; });
        const pOne = new Promise(r => { rOne = r; });
        let oneSide = 0;
        pOne.then(v => { oneSide = v; });
        const allOne = Promise.all([p0, pOne]);
        r0(10);
        rOne(20);
        const resOne = await allOne;
        shouldBe(resOne.length, 2);
        shouldBe(resOne[0], 10);
        shouldBe(resOne[1], 20);
        shouldBe(oneSide, 20);
    }

    {
        let r0, rTwo;
        const p0 = new Promise(r => { r0 = r; });
        const pTwo = new Promise(r => { rTwo = r; });
        let side1 = 0;
        let side2 = 0;
        pTwo.then(v => { side1 = v; });
        pTwo.then(v => { side2 = v * 2; });
        const allTwo = Promise.all([p0, pTwo]);
        r0(10);
        rTwo(30);
        const resTwo = await allTwo;
        shouldBe(resTwo.length, 2);
        shouldBe(resTwo[0], 10);
        shouldBe(resTwo[1], 30);
        shouldBe(side1, 30);
        shouldBe(side2, 60);
    }

    {
        let r0, rAwaited;
        const p0 = new Promise(r => { r0 = r; });
        const pAwaited = new Promise(r => { rAwaited = r; });
        let asyncResult = 0;
        const waiter = (async () => {
            asyncResult = await pAwaited;
        })();
        const allAwaited = Promise.all([p0, pAwaited]);
        r0(10);
        rAwaited(40);
        const resAwaited = await allAwaited;
        await waiter;
        shouldBe(resAwaited.length, 2);
        shouldBe(resAwaited[0], 10);
        shouldBe(resAwaited[1], 40);
        shouldBe(asyncResult, 40);
    }

    {
        let rDup;
        const pDup = new Promise(r => { rDup = r; });
        const allDup = Promise.all([pDup, pDup]);
        rDup(50);
        const resDup = await allDup;
        shouldBe(resDup.length, 2);
        shouldBe(resDup[0], 50);
        shouldBe(resDup[1], 50);
    }

    // 8. Large contiguous array (like doxbee-promise)
    const large = new Array(2000);
    for (let i = 0; i < 2000; ++i)
        large[i] = Promise.resolve(undefined).then(() => i);
    const resLarge = await Promise.all(large);
    shouldBe(resLarge.length, 2000);
    shouldBe(resLarge[0], 0);
    shouldBe(resLarge[1999], 1999);

    done = true;
})();
drainMicrotasks();
shouldBe(done, true);
