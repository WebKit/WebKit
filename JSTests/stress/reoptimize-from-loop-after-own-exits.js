//@ if $jitTests then defaultNoEagerRun(*NO_CJIT_OPTIONS) else skip end

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function makeState(variant) {
    let state = { a: 1 };
    if (variant & 1)
        state.extra1 = 0;
    if (variant & 2)
        state.extra2 = 0;
    state.b = 2;
    state.c = 3;
    state.total = 0;
    return state;
}

function run(state, count) {
    for (let i = 0; i < count; ++i)
        state.total += state.a + state.b + state.c + (i & 3);
    return state.total;
}
noInline(run);

let expected = 0;
for (let i = 0; i < 1000; ++i)
    expected += 6 + (i & 3);

for (let round = 0; round < 40; ++round) {
    let state = makeState(round & 3);
    shouldBe(run(state, 1000), expected);
    if (round & 4)
        state.later = round;
    shouldBe(run(state, 1000), expected * 2);
}

function readX(object, count) {
    let result = 0;
    for (let i = 0; i < count; ++i)
        result += object.x;
    return result;
}
noInline(readX);

let warmUpObject = { x: 1 };
for (let i = 0; i < testLoopCount * 10; ++i)
    shouldBe(readX(warmUpObject, 10), 10);
let otherShapeObject = { y: 0, x: 1 };
for (let i = 0; i < 4; ++i)
    shouldBe(readX(otherShapeObject, testLoopCount * 10), testLoopCount * 10);
shouldBe(reoptimizationRetryCount(readX), 0);

function* statements(program) {
    for (let i = 0; i < program.length; ++i)
        yield program[i].run(i);
}

let kinds = [
    { run(i) { return i; } },
    { extra: 1, run(i) { return i + this.extra; } },
    { a: 0, b: 0, run(i) { return i * 2; } },
];
for (let round = 0; round < 60; ++round) {
    let program = [];
    for (let i = 0; i < 300; ++i)
        program.push(kinds[(i + round) % Math.min(kinds.length, 1 + (round >> 4))]);
    let sum = 0;
    let expectedSum = 0;
    for (let value of statements(program))
        sum += value;
    for (let i = 0; i < program.length; ++i)
        expectedSum += program[i].run(i);
    shouldBe(sum, expectedSum);
}
