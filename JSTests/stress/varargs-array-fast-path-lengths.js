"use strict";

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

const receiver = { };
let expectedArguments;
let expectedNewTarget;

function checkArguments(actual, numPrefix) {
    shouldBe(actual.length, numPrefix + expectedArguments.length);
    for (let i = 0; i < expectedArguments.length; ++i)
        shouldBe(actual[numPrefix + i], expectedArguments[i]);
}
noInline(checkArguments);

function target() {
    shouldBe(this, receiver);
    checkArguments(arguments, 0);
}
noInline(target);
receiver.target = target;

function targetWithPrefix(first, second) {
    shouldBe(this, receiver);
    shouldBe(first, null);
    shouldBe(second, true);
    checkArguments(arguments, 2);
}
noInline(targetWithPrefix);
receiver.targetWithPrefix = targetWithPrefix;

function Base() {
    shouldBe(new.target, expectedNewTarget);
    checkArguments(arguments, 0);
}
noInline(Base);

class Derived extends Base {
    constructor(array) {
        super(...array);
    }
}
noInline(Derived);

const callers = [
    function (callee, thisValue, array) { callee.apply(thisValue, array); },
    function (callee, thisValue, array) { return callee.apply(thisValue, array); },
    function (callee, thisValue, array) { thisValue.target(...array); },
    function (callee, thisValue, array) { return thisValue.target(...array); },
    function (callee, thisValue, array) { thisValue.targetWithPrefix(null, true, ...array); },
    function (callee, thisValue, array) { expectedNewTarget = Base; new Base(...array); },
    function (callee, thisValue, array) { expectedNewTarget = Derived; new Derived(array); },
];
for (const caller of callers)
    noInline(caller);

const cases = [];
for (const length of [0, 1, 8, 9, 10, 63, 64, 65]) {
    const int32s = [0];
    const objects = [{ }];
    for (let i = 1; i < length; ++i) {
        int32s.push(i);
        objects.push({ });
    }
    int32s.length = length;
    objects.length = length;
    cases.push({ array: int32s, copy: int32s.slice() }, { array: objects, copy: objects.slice() });
}

for (let i = 0; i < testLoopCount; ++i) {
    const { array, copy } = cases[i % cases.length];
    expectedArguments = copy;
    for (const caller of callers)
        caller(target, receiver, array);
}
