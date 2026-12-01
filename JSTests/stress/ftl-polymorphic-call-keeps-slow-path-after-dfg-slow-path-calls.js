//@ $skipModes << :ftl_eager << :ftl_eager_no_cjit
// Eager FTL compiles on the early callee set before the later callees run, or fails JIT allocations at random.

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function a(x) { return x + 1; }
function b(x) { return x + 2; }
function c(x) { return x + 3; }
function d(x) { return x + 4; }
function e(x) { return x + 5; }
function f(x) { return x + 6; }
function rare(x) { return x + 100; }

function drive(callees) {
    let sum = 0;
    for (let i = 0; i < callees.length; ++i)
        sum += callees[i](i);
    return sum;
}
noInline(drive);

function expected(callees) {
    let sum = 0;
    for (let i = 0; i < callees.length; ++i)
        sum += callees[i](i) | 0;
    return sum;
}
noDFG(expected);

function makeList(callees) {
    let list = [];
    for (let i = 0; i < 200; ++i)
        list.push(callees[i % callees.length]);
    return list;
}

// The DFG compiles the call for the first two callees and sees the others only through its slow path,
// and the last callee shows up only after the FTL has compiled.
let early = makeList([a, b]);
let later = makeList([a, b, c, d, e, f]);
let withRare = later.slice();
withRare[150] = rare;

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

// Growing past maxPolymorphicCallVariantListSize after the DFG compiles turns the merged FTL status virtual.
function g(x) { return x + 7; }
function h(x) { return x + 8; }
function k(x) { return x + 9; }

function driveMegamorphic(callees) {
    let sum = 0;
    for (let i = 0; i < callees.length; ++i)
        sum += callees[i](i);
    return sum;
}
noInline(driveMegamorphic);

let four = makeList([a, b, c, d]);
let nine = makeList([a, b, c, d, e, f, g, h, k]);
let expectedFour = expected(four);
let expectedNine = expected(nine);
for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(driveMegamorphic(four), expectedFour);
    if (numberOfDFGCompiles(driveMegamorphic))
        break;
}
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(driveMegamorphic(nine), expectedNine);
shouldBe(reoptimizationRetryCount(driveMegamorphic), 0);
