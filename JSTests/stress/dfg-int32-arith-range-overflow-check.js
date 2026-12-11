function shouldBe(actual, expected, message) {
    if (!Object.is(actual, expected))
        throw new Error(`${message}: expected ${expected} but got ${actual}`);
}

function exact(op, a, b) {
    let x = BigInt(a), y = BigInt(b);
    switch (op) {
    case "+": return Number(x + y);
    case "-": return Number(x - y);
    case "*": return (a < 0 && b === 0) || (a === 0 && b < 0) ? -0 : Number(x * y);
    }
}

function maskTimesShift(x, y) {
    let a = x & 0x3fff;
    let b = y >> 14;
    return a * b;
}
noInline(maskTimesShift);

function maskTimesMask(x, y) {
    return (x & 0xffff) * (y & 0xffff);
}
noInline(maskTimesMask);

function shiftTimesShift(x, y) {
    return (x >> 14) * (y >> 14);
}
noInline(shiftTimesShift);

function urshiftPlusUrshift(x, y) {
    return (x >>> 1) + (y >>> 1);
}
noInline(urshiftPlusUrshift);

function urshiftTimesUrshift(x, y) {
    return (x >>> 17) * (y >>> 17);
}
noInline(urshiftTimesUrshift);

function lshiftSumFits(x, y) {
    return ((x & 0xff) << 22) + ((y & 0xff) << 22);
}
noInline(lshiftSumFits);

function lshiftSumOverflows(x, y) {
    return ((x & 0xff) << 23) + ((y & 0xff) << 23);
}
noInline(lshiftSumOverflows);

function shiftMinusShift(x, y) {
    return (x >> 1) - (y >> 1);
}
noInline(shiftMinusShift);

function zeroShiftSum(x, y) {
    return (x >> 0) + (y >> 0);
}
noInline(zeroShiftSum);

function negativeZero(x, y) {
    return 1 / ((x & 0xff) * (y >> 20));
}
noInline(negativeZero);

// The DFG speculates that holder.value is an int32 and folds away the second write to a, but OSR
// entry at the loop can still bring in that write's value.
function loopAfterPrunedDefinition(x, holder, n) {
    let s = holder.value;
    let a = (x & 0xff) + (s & 0);
    if (typeof s === "string")
        a = x | 0;
    let result = 0;
    for (let i = 0; i < n; ++i)
        result = a * 0x10000;
    return result;
}
noInline(loopAfterPrunedDefinition);

let intHolder = { value: 0 };
let stringHolder = { value: "string" };

let values = [0, 1, -1, 0x3fff, 0x4000, 0xffff, 0x10000, 0x7fffffff, -0x80000000, 0x12345678, -0x12345678, 0x55555555, -0x2aaaaaab];

for (let i = 0; i < testLoopCount; ++i) {
    let x = values[i % values.length];
    let y = values[(i * 7 + 3) % values.length];
    shouldBe(maskTimesShift(x, y), exact("*", x & 0x3fff, y >> 14), "maskTimesShift");
    shouldBe(maskTimesMask(x, y), exact("*", x & 0xffff, y & 0xffff), "maskTimesMask");
    shouldBe(urshiftTimesUrshift(x, y), exact("*", x >>> 17, y >>> 17), "urshiftTimesUrshift");
    shouldBe(lshiftSumFits(x, y), exact("+", (x & 0xff) << 22, (y & 0xff) << 22), "lshiftSumFits");
    shouldBe(shiftMinusShift(x, y), exact("-", x >> 1, y >> 1), "shiftMinusShift");
    let expectedNegativeZero = 1 / ((x & 0xff) * (y >> 20));
    shouldBe(negativeZero(x, y), expectedNegativeZero, "negativeZero");
    shouldBe(loopAfterPrunedDefinition(x, intHolder, 10), exact("*", x & 0xff, 0x10000), "loopAfterPrunedDefinition");
}

// Warm up with results that fit in int32 so the DFG compiles Int32 arithmetic whose overflow
// check must stay, then overflow.
for (let i = 0; i < testLoopCount; ++i) {
    let x = i & 0x3f;
    let y = (i >> 6) & 0x3f;
    shouldBe(shiftTimesShift(x << 14, y << 14), exact("*", x, y), "shiftTimesShift");
    shouldBe(urshiftPlusUrshift(x, y), exact("+", x >>> 1, y >>> 1), "urshiftPlusUrshift");
    shouldBe(lshiftSumOverflows(x, y), exact("+", x << 23, y << 23), "lshiftSumOverflows");
    shouldBe(zeroShiftSum(x, y), exact("+", x, y), "zeroShiftSum");
}
for (let i = 0; i < 4; ++i) {
    shouldBe(shiftTimesShift(-0x80000000, -0x80000000), 2 ** 34, "shiftTimesShift");
    shouldBe(urshiftPlusUrshift(-1, -1), 0xfffffffe, "urshiftPlusUrshift");
    shouldBe(lshiftSumOverflows(0x80, 0x80), 0x80000000, "lshiftSumOverflows");
    shouldBe(zeroShiftSum(0x7fffffff, 1), 0x80000000, "zeroShiftSum");
}

shouldBe(negativeZero(0x100, -0x80000000), -Infinity, "negativeZero");
for (let i = 0; i < 4; ++i) {
    shouldBe(loopAfterPrunedDefinition(0x7fffffff, stringHolder, testLoopCount * 10), 0x7fffffff * 0x10000, "loopAfterPrunedDefinition");
    shouldBe(loopAfterPrunedDefinition(-0x80000000, stringHolder, testLoopCount * 10), -0x80000000 * 0x10000, "loopAfterPrunedDefinition");
}
