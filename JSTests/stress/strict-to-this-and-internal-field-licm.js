function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function opaqueSideEffect(i) {
    return i;
}
noInline(opaqueSideEffect);

function strictId() {
    "use strict";
    return this;
}

function strictToThisInLoop(val, n, flag) {
    let last;
    for (let i = 0; i < n; ++i) {
        opaqueSideEffect(i);
        if (flag)
            last = strictId.call(val);
    }
    return last;
}
noInline(strictToThisInLoop);

function strictIdStandalone() {
    "use strict";
    return this;
}
noInline(strictIdStandalone);

var globalStrictId = strictId;

function strictWithGlobalScope(obj, n) {
    let last;
    with (obj) {
        for (let i = 0; i < n; ++i)
            last = globalStrictId();
    }
    return last;
}
noInline(strictWithGlobalScope);

function strictWithLexicalScope(obj, n) {
    let localStrictId = strictId;
    function capture() {
        return localStrictId;
    }
    let last;
    with (obj) {
        for (let i = 0; i < n; ++i)
            last = localStrictId();
    }
    return last;
}
noInline(strictWithLexicalScope);

function strictTdzInLoop(branch, val, n) {
    let acc = 0;
    switch (branch) {
    case 0:
        let tdz = val;
    case 1:
        for (let i = 0; i < n; ++i) {
            if (branch === 0) {
                if (strictId.call(tdz))
                    acc++;
            }
        }
    }
    return acc;
}
noInline(strictTdzInLoop);

function sloppyToThis() {
    return this;
}

function sloppyToThisPairInLoop(val, n) {
    let first;
    let second;
    for (let i = 0; i < n; ++i) {
        opaqueSideEffect(i);
        let r = sloppyToThis.call(val);
        if (i === 0)
            first = r;
        else if (i === 1)
            second = r;
    }
    return [first, second];
}
noInline(sloppyToThisPairInLoop);

function* countGen(n) {
    for (let i = 0; i < n; ++i)
        yield i;
}

function sumGen(g) {
    let total = 0;
    for (const v of g)
        total += v;
    return total;
}
noInline(sumGen);

async function* asyncGenLoop(n) {
    let total = 0;
    for (let i = 0; i < n; ++i) {
        total += i;
        if (i === 0)
            yield total;
    }
    return total;
}

async function asyncFuncLoop(n) {
    let total = 0;
    for (let i = 0; i < n; ++i) {
        total += i;
        if (i === 0)
            await 0;
    }
    return total;
}

function sumArrayIter(it) {
    let total = 0;
    const next = it.next;
    while (true) {
        const res = next.call(it);
        if (res.done)
            break;
        total += res.value;
    }
    return total;
}
noInline(sumArrayIter);

function sumMapIter(it) {
    let total = 0;
    while (true) {
        const res = it.next();
        if (res.done)
            break;
        const pair = res.value;
        total += pair[0] + pair[1];
    }
    return total;
}
noInline(sumMapIter);

function sumSetIter(it) {
    let total = 0;
    while (true) {
        const res = it.next();
        if (res.done)
            break;
        total += res.value;
    }
    return total;
}
noInline(sumSetIter);

function sumStringIter(it) {
    let total = 0;
    while (true) {
        const res = it.next();
        if (res.done)
            break;
        total += res.value.charCodeAt(0);
    }
    return total;
}
noInline(sumStringIter);

const arrayIterNext = Array.prototype.values().next;

function guardedPlainObjectIter(it, flag, n) {
    let total = it.tag;
    for (let i = 0; i < n; ++i) {
        total += i;
        if (flag) {
            const res = arrayIterNext.call(it);
            if (!res.done)
                total += res.value;
        }
    }
    return total;
}
noInline(guardedPlainObjectIter);

function guardedProxyIter(it, flag, n) {
    let total = it.tag;
    for (let i = 0; i < n; ++i) {
        total += i;
        if (flag) {
            const res = arrayIterNext.call(it);
            if (!res.done)
                total += res.value;
        }
    }
    return total;
}
noInline(guardedProxyIter);

function guardedMismatchedIter(it, flag, n) {
    let total = it.tag;
    for (let i = 0; i < n; ++i) {
        total += i;
        if (flag) {
            const res = arrayIterNext.call(it);
            if (!res.done)
                total += res.value;
        }
    }
    return total;
}
noInline(guardedMismatchedIter);

const invariantRealm = createGlobalObject();
invariantRealm.noInline = noInline;
invariantRealm.eval(`
    function exhaustedArrayIterLoop(it, n) {
        let count = 0;
        const next = it.next;
        for (let i = 0; i < n; ++i) {
            if (next.call(it).done)
                count++;
        }
        return count;
    }
    noInline(exhaustedArrayIterLoop);

    function completedGeneratorLoop(g, n) {
        let count = 0;
        const next = g.next;
        for (let i = 0; i < n; ++i) {
            if (next.call(g).done)
                count++;
        }
        return count;
    }
    noInline(completedGeneratorLoop);

    function* makeCompletedGen() {
        return 1;
    }
`);
const exhaustedArrayIter = invariantRealm.eval("[].values()");
arrayIterNext.call(exhaustedArrayIter);
const completedGen = invariantRealm.makeCompletedGen();
const mainGenNext = (function* () {})().next;
mainGenNext.call(completedGen);

const frameSlotRealm = createGlobalObject();
frameSlotRealm.noInline = noInline;
frameSlotRealm.eval(`
    let doSaveFrameSlots = true;

    function* genWithFrameSlots(a) {
        let x = a + 1;
        while (doSaveFrameSlots)
            yield 0;
        return x;
    }

    function* genZeroFrameSlots() {
        return 1;
    }

    function guardedGeneratorFrameSlots(g, flag, n) {
        let total = g.tag;
        doSaveFrameSlots = false;
        for (let i = 0; i < n; ++i) {
            total += i;
            if (flag) {
                const res = g.next();
                if (typeof res.value === "number")
                    total += res.value;
            }
        }
        return total;
    }
    noInline(guardedGeneratorFrameSlots);

    var zeroSlotGen = genZeroFrameSlots();
    zeroSlotGen.tag = 3;
    var frameSlotGen = genWithFrameSlots(7);
    frameSlotGen.tag = 3;
    doSaveFrameSlots = true;
    for (let i = 0; i < 20; ++i)
        frameSlotGen.next();
`);
const zeroSlotGen = frameSlotRealm.zeroSlotGen;
const frameSlotGen = frameSlotRealm.frameSlotGen;
let frameSlotGenActive = true;

const sym = Symbol("strict");
const big = 1n << 100n;
const obj = {};
const globalHolder = { globalStrictId: strictId };
const localHolder = { localStrictId: strictId };
const arr = [1, 2, 3, 4, 5, 6, 7, 8];
const map = new Map([[1, 10], [2, 20], [3, 30], [4, 40], [5, 50], [6, 60]]);
const emptyMap = new Map();
const set = new Set([5, 10, 15, 20, 25, 30]);
const str = "abcdefgh";

const plainTagged = { tag: 1 };
const proxyTagged = new Proxy({ tag: 1 }, {});
const stringIterTagged = "ab"[Symbol.iterator]();
stringIterTagged.tag = 2;

const outerCount = testLoopCount;
const asyncCount = Math.min(testLoopCount, 80);
const strictValues = [undefined, null, 42, "hi", sym, big, obj, globalThis];

for (let i = 0; i < outerCount; ++i) {
    if ((i & 1) === 0) {
        const val = strictValues[(i >> 1) & 7];
        shouldBe(strictToThisInLoop(val, 6, (i & 15) !== 14), (i & 15) !== 14 ? val : undefined);
        shouldBe(strictIdStandalone(), undefined);
        shouldBe(strictIdStandalone.call(i & 2 ? globalThis : 42), i & 2 ? globalThis : 42);
        shouldBe(strictWithGlobalScope(i & 2 ? obj : globalHolder, 4), i & 2 ? undefined : globalHolder);
        shouldBe(strictWithLexicalScope(i & 2 ? obj : localHolder, 4), i & 2 ? undefined : localHolder);

        const tdzBranch = (i & 15) === 14 ? 1 : 0;
        shouldBe(strictTdzInLoop(tdzBranch, i & 2 ? 42 : obj, 8), tdzBranch === 0 ? 8 : 0);

        if ((i & 15) === 0) {
            shouldBe(sloppyToThis.call(null), globalThis);
            shouldBe(sloppyToThis.call(undefined), globalThis);
        }
        if (i & 2) {
            const numPair = sloppyToThisPairInLoop(42, 4);
            shouldBe(numPair[0] instanceof Number, true);
            shouldBe(numPair[1] instanceof Number, true);
            shouldBe(+numPair[0], 42);
            shouldBe(+numPair[1], 42);
            shouldBe(numPair[0] !== numPair[1], true);
        } else {
            const objPair = sloppyToThisPairInLoop(obj, 4);
            shouldBe(objPair[0], obj);
            shouldBe(objPair[1], obj);
        }

        shouldBe(sumGen(countGen(12)), 66);
        shouldBe(sumArrayIter(arr.values()), 36);
        shouldBe(sumMapIter((i & 31) === 30 ? emptyMap.entries() : map.entries()), (i & 31) === 30 ? 0 : 231);
        shouldBe(sumSetIter(set.values()), 105);
        shouldBe(sumStringIter(str[Symbol.iterator]()), 804);
        shouldBe(invariantRealm.exhaustedArrayIterLoop(exhaustedArrayIter, 6), 6);
        shouldBe(invariantRealm.completedGeneratorLoop(completedGen, 6), 6);

        if ((i & 7) === 0) {
            shouldBe(guardedPlainObjectIter(plainTagged, false, 6), 16);
            shouldBe(guardedProxyIter(proxyTagged, false, 6), 16);
            shouldBe(guardedMismatchedIter(stringIterTagged, false, 6), 17);
            shouldBe(frameSlotRealm.guardedGeneratorFrameSlots(zeroSlotGen, false, 6), 18);
        } else {
            const it1 = arr.values();
            it1.tag = 1;
            shouldBe(guardedPlainObjectIter(it1, true, 6), 37);
            const itP = arr.values();
            itP.tag = 1;
            shouldBe(guardedProxyIter(itP, true, 6), 37);
            const it2 = arr.values();
            it2.tag = 2;
            shouldBe(guardedMismatchedIter(it2, true, 6), 38);
            if (frameSlotGenActive) {
                shouldBe(frameSlotRealm.guardedGeneratorFrameSlots(frameSlotGen, true, 6), 26);
                frameSlotGenActive = false;
            } else
                shouldBe(frameSlotRealm.guardedGeneratorFrameSlots(frameSlotGen, true, 6), 18);
        }
    }
}

let asyncSum = 0;
let asyncDone = 0;
let asyncFuncSum = 0;
let asyncFuncDone = 0;
for (let i = 0; i < asyncCount; ++i) {
    const g = asyncGenLoop(1600);
    g.next();
    g.next().then((res) => {
        asyncSum += res.value;
        asyncDone++;
    });
    asyncFuncLoop(1600).then((res) => {
        asyncFuncSum += res;
        asyncFuncDone++;
    });
}
drainMicrotasks();
shouldBe(asyncDone, asyncCount);
shouldBe(asyncSum, asyncCount * 1279200);
shouldBe(asyncFuncDone, asyncCount);
shouldBe(asyncFuncSum, asyncCount * 1279200);
