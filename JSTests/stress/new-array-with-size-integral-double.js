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

function make(size) {
    return new Array(size);
}
noInline(make);

function makeAfterOverflow(size) {
    return new Array(size);
}
noInline(makeAfterOverflow);

function makeMixed(size) {
    return new Array(size);
}
noInline(makeMixed);

class SubArray extends Array {
    constructor(size) {
        super(size);
    }
}

function makeInlineDouble(x) {
    return new Array(x + 0.5 + 0.5);
}
noInline(makeInlineDouble);

function makeSub(size) {
    return new SubArray(size);
}
noInline(makeSub);

function makeSubInlineDouble(i) {
    return new SubArray((i % 7) + 0.5 + 0.5);
}
noInline(makeSubInlineDouble);

const ArrayCtor = Array;
function makeViaCtor(size) {
    return ArrayCtor(size);
}
noInline(makeViaCtor);

function doubleSize(i) {
    return (i % 7) + 0.5 + 0.5;
}
noInline(doubleSize);

function checkNonNumericElements(fn) {
    for (let value of ["3", true, false, null, undefined]) {
        let array = fn(value);
        shouldBe(array.length, 1);
        shouldBe(array[0], value);
    }
}

checkNonNumericElements(makeMixed);

function checkArray(array, expected) {
    if (array.length !== expected || 0 in array)
        throw new Error("bad array: length=" + array.length + ", expected=" + expected);
}

for (let i = 0; i < testLoopCount; ++i) {
    let expected = (i % 7) + 1;
    let size = doubleSize(i);

    checkArray(make(size), expected);
    checkArray(makeAfterOverflow(size), expected);
    checkArray(makeMixed(size), expected);
    checkArray(makeInlineDouble(i % 7), expected);

    let a4 = makeSub(size);
    if (!(a4 instanceof SubArray))
        throw new Error("expected SubArray");
    checkArray(a4, expected);

    let a5 = makeSubInlineDouble(i);
    if (!(a5 instanceof SubArray))
        throw new Error("expected SubArray");
    checkArray(a5, expected);

    checkArray(makeViaCtor(size), expected);
}

if (!jscOptions().useExecutableAllocationFuzz) {
    shouldBe(numberOfDFGCompiles(make) <= 2, true);
    shouldBe(numberOfDFGCompiles(makeMixed) <= 2, true);
    shouldBe(numberOfDFGCompiles(makeInlineDouble) <= 2, true);
    shouldBe(numberOfDFGCompiles(makeSub) <= 2, true);
    shouldBe(numberOfDFGCompiles(makeSubInlineDouble) <= 2, true);
    shouldBe(numberOfDFGCompiles(makeViaCtor) <= 2, true);
}

function callOverflow() {
    makeAfterOverflow(2.5);
}
for (let i = 0; i < 120; ++i)
    shouldThrowRangeError(callOverflow);

let compilesAfterOverflow = numberOfDFGCompiles(makeAfterOverflow);
for (let i = 0; i < testLoopCount; ++i) {
    if (makeAfterOverflow(doubleSize(i)).length !== (i % 7) + 1)
        throw new Error("bad length after overflow");
}
if (!jscOptions().useExecutableAllocationFuzz)
    shouldBe(numberOfDFGCompiles(makeAfterOverflow) - compilesAfterOverflow <= 2, true);

shouldBe(make(-0).length, 0);
shouldBe(make(4294967295.0).length, 4294967295);
shouldBe(make(2147483648.0).length, 2147483648);
shouldThrowRangeError(() => make(2.5));
shouldThrowRangeError(() => make(-1.0));
shouldThrowRangeError(() => make(4294967296.0));
shouldThrowRangeError(() => make(-4294967296.0));
shouldThrowRangeError(() => make(NaN));
shouldThrowRangeError(() => make(Infinity));
shouldBe(make(3).length, 3);
checkNonNumericElements(make);
checkNonNumericElements(makeMixed);

shouldBe(makeInlineDouble(-1.0).length, 0);
shouldThrowRangeError(() => makeInlineDouble(1.5));
shouldThrowRangeError(() => makeInlineDouble(-2.0));
shouldThrowRangeError(() => makeInlineDouble(NaN));
shouldThrowRangeError(() => makeInlineDouble(Infinity));

shouldBe(makeSub(-0).length, 0);
shouldBe(makeSub(1000.0).length, 1000);
shouldBe(makeSub(100000.0).length, 100000);
shouldThrowRangeError(() => makeSub(2.5));
shouldThrowRangeError(() => makeSub(-1.0));
shouldThrowRangeError(() => makeSub(4294967296.0));
shouldThrowRangeError(() => makeSub(NaN));
shouldThrowRangeError(() => makeSub(Infinity));
shouldBe(makeSub(3).length, 3);
checkNonNumericElements(makeSub);

checkNonNumericElements(makeViaCtor);
