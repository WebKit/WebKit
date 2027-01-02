//@ skip if not $jitTests
//@ $skipModes << :lockdown

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + ", expected: " + expected);
}

function shouldThrowRangeError(func) {
    let error = null;
    try {
        func();
    } catch (e) {
        error = e;
    }
    if (!(error instanceof RangeError))
        throw new Error("expected RangeError, got: " + error);
}

function makeInt52(size) {
    return new Array(fiatInt52(size));
}
noInline(makeInt52);

function makeLargeUInt32(i) {
    return new Array(2147483648.0 + (i & 3));
}
noInline(makeLargeUInt32);

class SubArray extends Array {
    constructor(size) {
        super(size);
    }
}

function makeSubInt52(size) {
    return new SubArray(fiatInt52(size));
}
noInline(makeSubInt52);

function makeConstantDouble() {
    return new Array(2.5 + 2.5);
}
noInline(makeConstantDouble);

function checkArray(array, expected) {
    if (array.length !== expected || 0 in array)
        throw new Error("bad array: length=" + array.length + ", expected=" + expected);
}

for (let i = 0; i < testLoopCount; ++i) {
    let expected = (i % 7) + 1;
    checkArray(makeInt52(expected), expected);
    if ((i & 1) === 0)
        checkArray(makeLargeUInt32(i), 2147483648 + (i & 3));

    let sub = makeSubInt52(expected);
    if (!(sub instanceof SubArray))
        throw new Error("expected SubArray");
    checkArray(sub, expected);

    checkArray(makeConstantDouble(), 5);
}

if (!jscOptions().useExecutableAllocationFuzz) {
    shouldBe(numberOfDFGCompiles(makeInt52) <= 2, true);
    shouldBe(numberOfDFGCompiles(makeLargeUInt32) <= 2, true);
    shouldBe(numberOfDFGCompiles(makeSubInt52) <= 2, true);
    shouldBe(numberOfDFGCompiles(makeConstantDouble) <= 2, true);
}

shouldBe(makeInt52(-0).length, 0);
shouldBe(makeInt52(2147483648).length, 2147483648);
shouldBe(makeInt52(4294967295).length, 4294967295);
shouldThrowRangeError(() => makeInt52(4294967296));
shouldThrowRangeError(() => makeInt52(-1));
shouldThrowRangeError(() => makeInt52(-4294967296));

shouldBe(makeSubInt52(1000).length, 1000);
shouldBe(makeSubInt52(100000).length, 100000);
shouldThrowRangeError(() => makeSubInt52(4294967296));
shouldThrowRangeError(() => makeSubInt52(-1));

Object.defineProperty(Array.prototype, 0, {
    set() { }
});

function makeBadTime(size) {
    return new Array(fiatInt52(size));
}
noInline(makeBadTime);

for (let i = 0; i < testLoopCount; ++i) {
    let expected = (i % 7) + 1;
    let array = makeBadTime(expected);
    if (array.length !== expected)
        throw new Error("bad length: " + array.length);
}
shouldBe(Object.hasOwn(makeBadTime(1), 0), false);
shouldBe(makeBadTime(-0).length, 0);
shouldBe(makeBadTime(2147483648).length, 2147483648);
shouldBe(makeBadTime(4294967295).length, 4294967295);
shouldThrowRangeError(() => makeBadTime(4294967296));
shouldThrowRangeError(() => makeBadTime(-1));
shouldThrowRangeError(() => makeBadTime(2.5));
