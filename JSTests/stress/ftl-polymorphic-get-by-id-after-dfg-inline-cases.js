//@ $skipModes << :ftl_eager << :ftl_eager_no_cjit
// Eager FTL compiles on the early structure set before the later structures run, or fails JIT allocations at random.

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

let s0 = { x: 1 };
let s1 = { a: 0, x: 2 };
let s2 = { a: 0, b: 0, x: 3 };
let s3 = { a: 0, b: 0, c: 0, x: 4 };
let s4 = { a: 0, b: 0, c: 0, d: 0, x: 5 };
let s5 = { a: 0, b: 0, c: 0, d: 0, e: 0, x: 6 };
let rare = { rare: 0, x: 100 };

function drive(objects) {
    let sum = 0;
    for (let i = 0; i < objects.length; ++i)
        sum += objects[i].x;
    return sum;
}
noInline(drive);

function expected(objects) {
    let sum = 0;
    for (let i = 0; i < objects.length; ++i)
        sum += objects[i].x | 0;
    return sum;
}
noDFG(expected);

function makeList(objects) {
    let list = [];
    for (let i = 0; i < 100; ++i)
        list.push(objects[i % objects.length]);
    return list;
}

// DFG compiles inline cases for the first two structures and sees the rest only in its inline cache,
// and the seventh structure arrives after FTL has compiled.
let early = makeList([s0, s1]);
let later = makeList([s0, s1, s2, s3, s4, s5]);
let withRare = later.slice();
withRare[75] = rare;

let expectedEarly = expected(early);
let expectedLater = expected(later);
let expectedWithRare = expected(withRare);

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(drive(early), expectedEarly);
    if (numberOfDFGCompiles(drive))
        break;
}
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(drive(later), expectedLater);
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(drive(withRare), expectedWithRare);
shouldBe(reoptimizationRetryCount(drive), 0);

// Settled growth merges DFG inline cases with the fallback IC into a Simple MultiGetByOffset in FTL.
function driveMerged(objects) {
    let sum = 0;
    for (let i = 0; i < objects.length; ++i)
        sum += objects[i].x;
    return sum;
}
noInline(driveMerged);

let mergedThree = makeList([s0, s1, s2]);
let expectedMergedThree = expected(mergedThree);
for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(driveMerged(early), expectedEarly);
    if (numberOfDFGCompiles(driveMerged))
        break;
}
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(driveMerged(mergedThree), expectedMergedThree);
shouldBe(reoptimizationRetryCount(driveMerged), 0);

// A non-simple fallback IC variant (getter) downgrades the merged status so FTL preserves getter side effects.
function driveGetter(objects) {
    let sum = 0;
    for (let i = 0; i < objects.length; ++i)
        sum += objects[i].x;
    return sum;
}
noInline(driveGetter);

let getterCalls = 0;
let getterObj = { get x() { ++getterCalls; return 50; } };
let withGetter = makeList([s0, s1, getterObj]);
let getterCountPerCall = 0;
let expectedWithGetter = 0;
for (let i = 0; i < withGetter.length; ++i) {
    if (withGetter[i] === getterObj) {
        ++getterCountPerCall;
        expectedWithGetter += 50;
    } else
        expectedWithGetter += withGetter[i].x;
}
for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(driveGetter(early), expectedEarly);
    if (numberOfDFGCompiles(driveGetter))
        break;
}
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(driveGetter(withGetter), expectedWithGetter);
shouldBe(getterCalls, getterCountPerCall * testLoopCount);

// Growing past maxAccessVariantListSize after DFG compiles keeps an IC in FTL.
function driveMegamorphic(objects) {
    let sum = 0;
    for (let i = 0; i < objects.length; ++i)
        sum += objects[i].x;
    return sum;
}
noInline(driveMegamorphic);

let m0 = { x: 1, m0: 0 };
let m1 = { x: 2, m1: 0 };
let m2 = { x: 3, m2: 0 };
let m3 = { x: 4, m3: 0 };
let m4 = { x: 5, m4: 0 };
let m5 = { n0: 0, x: 6 };
let m6 = { n1: 0, x: 7 };
let m7 = { n2: 0, x: 8 };
let m8 = { n3: 0, x: 9 };

let five = makeList([m0, m1, m2, m5, m6]);
let nine = makeList([m0, m1, m2, m3, m4, m5, m6, m7, m8]);
let nineWithRare = nine.slice();
nineWithRare[75] = rare;
let expectedFive = expected(five);
let expectedNine = expected(nine);
let expectedNineWithRare = expected(nineWithRare);
for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(driveMegamorphic(five), expectedFive);
    if (numberOfDFGCompiles(driveMegamorphic))
        break;
}
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(driveMegamorphic(nine), expectedNine);
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(driveMegamorphic(nineWithRare), expectedNineWithRare);
shouldBe(reoptimizationRetryCount(driveMegamorphic), 0);

// Inlined polymorphic GetById keeps its own polyvariant IC in DFG so FTL sees only structures passed by the caller.
function P1() { }
P1.prototype.x = 2;
let p1 = new P1;

function readX(o) {
    return o.x;
}
function warmHelper() {
    let sum = 0;
    for (let i = 0; i < 100; ++i)
        sum += readX(i % 2 ? s0 : p1);
    return sum;
}
noInline(warmHelper);
warmHelper();

function callerWithInlinedGet(list) {
    let sum = 0;
    for (let i = 0; i < list.length; ++i)
        sum += readX(list[i]);
    return sum;
}
noInline(callerWithInlinedGet);

let callerEarly = makeList([s0, s2]);
let expectedCallerEarly = expected(callerEarly);
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(callerWithInlinedGet(callerEarly), expectedCallerEarly);
let callerCompiles = numberOfDFGCompiles(callerWithInlinedGet);
P1.prototype.x = 99;
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(callerWithInlinedGet(callerEarly), expectedCallerEarly);
shouldBe(numberOfDFGCompiles(callerWithInlinedGet), callerCompiles);
shouldBe(reoptimizationRetryCount(callerWithInlinedGet), 0);
