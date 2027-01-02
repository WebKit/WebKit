function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}
noInline(shouldBe);

const receiver = { };
let holeIndex;
let expectedLength;

function target() {
    shouldBe(this, receiver);
    shouldBe(arguments.length, expectedLength);
    for (let i = 0; i < arguments.length; ++i) {
        if (i !== holeIndex && arguments[i] !== i)
            throw new Error(`bad argument ${i}: ${arguments[i]}`);
    }
    return arguments[holeIndex];
}
noInline(target);

function apply(callee, thisValue, array, live) {
    const before = live + 1;
    const result = callee.apply(thisValue, array);
    shouldBe(before - live, 1);
    return result;
}
noInline(apply);

function tailApply(callee, thisValue, array) {
    "use strict";
    return callee.apply(thisValue, array);
}
noInline(tailApply);

function applyAndCatch(callee, thisValue, array, live) {
    const before = live + 1;
    try {
        return callee.apply(thisValue, array);
    } catch (error) {
        shouldBe(before - live, 1);
        return error;
    }
}
noInline(applyAndCatch);

function create(length, hole, prototype) {
    const array = [];
    for (let i = 0; i < length; ++i)
        array.push(i);
    if (prototype)
        Object.setPrototypeOf(array, prototype);
    delete array[hole];
    return { array, hole, value: prototype?.[hole] };
}

const withElements = [];
for (let i = 0; i < 64; ++i)
    withElements.push("inherited" + i);

const cases = [];
for (const [length, hole] of [[1, 0], [9, 0], [9, 4], [9, 8], [64, 0], [64, 31], [64, 63]])
    cases.push(create(length, hole), create(length, hole, withElements));

for (let i = 0; i < testLoopCount; ++i) {
    const { array, hole, value } = cases[i % cases.length];
    holeIndex = hole;
    expectedLength = array.length;
    shouldBe(apply(target, receiver, array, i), value);
    shouldBe(tailApply(target, receiver, array), value);
    shouldBe(applyAndCatch(target, receiver, array, i), value);
}

function thrower() {
    throw target.apply(this, arguments);
}
noInline(thrower);

for (const { array, hole, value } of cases) {
    holeIndex = hole;
    expectedLength = array.length;
    shouldBe(applyAndCatch(thrower, receiver, array, 0), value);
}
