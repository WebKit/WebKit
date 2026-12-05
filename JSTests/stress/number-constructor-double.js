//@ skip if not $jitTests
//@ $skipModes << :lockdown
//@ defaultNoEagerRun

function assert(actual, expected) {
    if (actual !== expected)
        throw new Error("Expected " + expected + " but got " + actual);
}

function numberConstant() {
    return Number(1234567.89);
}
noInline(numberConstant);

function numberNegZero() {
    return Number(-0);
}
noInline(numberNegZero);

function numberInt(value) {
    return Number(value);
}
noInline(numberInt);

function numberDouble(value) {
    return Number(value);
}
noInline(numberDouble);

function numberNaN() {
    return Number(NaN);
}
noInline(numberNaN);

if (!jscOptions().useExecutableAllocationFuzz) {
    for (var i = 0; i < testLoopCount; i++) {
        assert(numberConstant(), 1234567.89);
        if (!Object.is(numberNegZero(), -0))
            throw new Error("Number(-0) was not -0");
        assert(numberInt(5), 5);
        assert(numberDouble(1.5), 1.5);
        if (!Object.is(numberNaN(), NaN))
            throw new Error("Number(NaN) was not NaN");
    }

    if (numberOfDFGCompiles(numberConstant) > 1)
        throw new Error("Number(non-integer) recompiled " + numberOfDFGCompiles(numberConstant) + " times");
    if (numberOfDFGCompiles(numberNegZero) > 1)
        throw new Error("Number(-0) recompiled " + numberOfDFGCompiles(numberNegZero) + " times");
    if (numberOfDFGCompiles(numberInt) > 1)
        throw new Error("Number(int) recompiled " + numberOfDFGCompiles(numberInt) + " times");
    if (numberOfDFGCompiles(numberDouble) > 1)
        throw new Error("Number(double) recompiled " + numberOfDFGCompiles(numberDouble) + " times");
    if (numberOfDFGCompiles(numberNaN) > 1)
        throw new Error("Number(NaN) recompiled " + numberOfDFGCompiles(numberNaN) + " times");
}
