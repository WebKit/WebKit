"use strict";

function shouldBe(actual, expected, message) {
    if (!Object.is(actual, expected))
        throw new Error(`${message}: expected ${String(expected)} but got ${String(actual)}`);
}

function shouldBeInt32(actual, expected, message) {
    shouldBe(actual, expected, message);
    if (!isInt32(actual))
        throw new Error(`${message}: expected Int32 representation for ${String(actual)}`);
}
noDFG(shouldBeInt32);
noInline(shouldBeInt32);

function shouldNotBeInt32(actual, expected, message) {
    shouldBe(actual, expected, message);
    if (isInt32(actual))
        throw new Error(`${message}: expected non-Int32 representation for ${String(actual)}`);
}
noDFG(shouldNotBeInt32);
noInline(shouldNotBeInt32);

function clamp(input, min = Number.MIN_SAFE_INTEGER, max = Number.MAX_SAFE_INTEGER) {
    return Math.min(max, Math.max(min, input));
}

function* range(lowerbound, upperbound) {
    let lowerbound_ = clamp(lowerbound);
    let upperbound_ = clamp(upperbound);
    for (let i = lowerbound_; i <= upperbound_; i += 1)
        yield i;
}

function sumRange(lowerbound, upperbound, limit) {
    let sum = 0;
    let count = 0;
    for (let value of range(lowerbound, upperbound)) {
        sum += value % 7;
        if (++count === limit)
            break;
    }
    return sum;
}
noInline(sumRange);

function maxWith(bound, value) {
    return Math.max(bound, value);
}
noInline(maxWith);

function minWith(bound, value) {
    return Math.min(bound, value);
}
noInline(minWith);

function clampCaller(value) {
    return clamp(value);
}
noInline(clampCaller);

function maxWithSwapped(value, bound) {
    return Math.max(value, bound);
}
noInline(maxWithSwapped);

function minWithSwapped(value, bound) {
    return Math.min(value, bound);
}
noInline(minWithSwapped);

function constFoldedMinAcrossBlocks(flag, other) {
    let v = other ? "x" : Math.min(Number.MAX_SAFE_INTEGER, 5, 10);
    if (flag)
        return (v | 0) + (v & 0xff);
    return v;
}
noInline(constFoldedMinAcrossBlocks);

function constFoldedMaxAcrossBlocks(flag, other) {
    let v = other ? "x" : Math.max(Number.MIN_SAFE_INTEGER, -7, -20);
    if (flag)
        return (v | 0) + (v & 0xff);
    return v;
}
noInline(constFoldedMaxAcrossBlocks);

function isolatedMinNegZero(bound, value) {
    return Math.min(bound, value);
}
noInline(isolatedMinNegZero);

function isolatedMaxNegZero(bound, value) {
    return Math.max(bound, value);
}
noInline(isolatedMaxNegZero);

var globalStoredMax = 0;
const storeClosure = (() => {
    let closureStoredMin = 0;
    function store(obj, bound, a, b) {
        obj.min = Math.min(bound, a, b);
        closureStoredMin = Math.min(bound, a, b);
        globalStoredMax = Math.max(-bound, a, b);
    }
    noInline(store);
    return { store, get: () => closureStoredMin };
})();

function maxWithBooleanAndDouble(x) {
    return Math.max(Number.MIN_SAFE_INTEGER, x);
}
noInline(maxWithBooleanAndDouble);

const storeTarget = { min: 0 };

shouldBe(constFoldedMinAcrossBlocks(false, true), "x", "constFoldedMinAcrossBlocks warmup");
shouldBe(constFoldedMaxAcrossBlocks(false, true), "x", "constFoldedMaxAcrossBlocks warmup");

for (let i = 0; i < testLoopCount; ++i) {
    shouldBeInt32(sumRange(0, 20), 63, "sumRange(0, 20)");
    shouldBeInt32(sumRange(1, Infinity, 10), 27, "sumRange(1, Infinity)");

    let value = i % 1000 - 500;
    shouldBeInt32(clampCaller(value), value, "clamp(int)");
    shouldBeInt32(maxWith(-Infinity, value), value, "Math.max(-Infinity, int)");
    shouldBeInt32(minWith(Infinity, value), value, "Math.min(Infinity, int)");
    shouldBeInt32(maxWith(Number.MIN_SAFE_INTEGER, value), value, "Math.max(MIN_SAFE_INTEGER, int)");
    shouldBeInt32(minWith(Number.MAX_SAFE_INTEGER, value), value, "Math.min(MAX_SAFE_INTEGER, int)");
    shouldBeInt32(maxWithSwapped(value, -Infinity), value, "Math.max(int, -Infinity)");
    shouldBeInt32(minWithSwapped(value, Infinity), value, "Math.min(int, Infinity)");

    shouldBeInt32(constFoldedMinAcrossBlocks((i & 1) === 0, false), (i & 1) === 0 ? 10 : 5, "constFoldedMinAcrossBlocks");
    shouldBeInt32(constFoldedMaxAcrossBlocks((i & 1) === 0, false), (i & 1) === 0 ? 242 : -7, "constFoldedMaxAcrossBlocks");

    shouldBeInt32(isolatedMinNegZero(-0, -1), -1, "isolatedMinNegZero warmup");
    shouldBeInt32(isolatedMaxNegZero(-Infinity, value), value, "isolatedMaxNegZero warmup");

    storeClosure.store(storeTarget, Number.MAX_SAFE_INTEGER, value, value + 1);
    shouldBeInt32(storeTarget.min, value, "storeTarget.min");
    shouldBeInt32(storeClosure.get(), value, "closureStoredMin");
    shouldBeInt32(globalStoredMax, value + 1, "globalStoredMax");

    let mixed = i % 3 === 0 ? true : (i % 3 === 1 ? false : 1.5);
    if (mixed === 1.5)
        shouldNotBeInt32(maxWithBooleanAndDouble(mixed), 1.5, "maxWithBooleanAndDouble(1.5)");
    else
        shouldBeInt32(maxWithBooleanAndDouble(mixed), mixed ? 1 : 0, "maxWithBooleanAndDouble(bool)");

    if (i % 97 === 0) {
        shouldNotBeInt32(clampCaller(Infinity), Number.MAX_SAFE_INTEGER, "clamp(Infinity)");
        shouldNotBeInt32(clampCaller(-Infinity), Number.MIN_SAFE_INTEGER, "clamp(-Infinity)");
        shouldNotBeInt32(clampCaller(0.5), 0.5, "clamp(0.5)");
        shouldNotBeInt32(clampCaller(-0), -0, "clamp(-0)");
        shouldNotBeInt32(clampCaller(NaN), NaN, "clamp(NaN)");
        shouldNotBeInt32(maxWith(0.5, -3), 0.5, "Math.max(0.5, -3)");
        shouldNotBeInt32(minWith(-0.5, 3), -0.5, "Math.min(-0.5, 3)");
        shouldNotBeInt32(maxWith(-0, -3), -0, "Math.max(-0, -3)");
        shouldNotBeInt32(minWith(-0, 3), -0, "Math.min(-0, 3)");
        shouldNotBeInt32(maxWith(NaN, 3), NaN, "Math.max(NaN, 3)");
        shouldNotBeInt32(minWith(NaN, 3), NaN, "Math.min(NaN, 3)");
        shouldNotBeInt32(maxWith(undefined, 3), NaN, "Math.max(undefined, 3)");
        shouldNotBeInt32(minWith(undefined, 3), NaN, "Math.min(undefined, 3)");
        shouldBeInt32(minWith(2 ** 40, 3), 3, "Math.min(2 ** 40, 3)");
        shouldNotBeInt32(maxWith(-(2 ** 40), 2 ** 31), 2 ** 31, "Math.max(-(2 ** 40), 2 ** 31)");
        shouldNotBeInt32(maxWith(-(2 ** 40), 2 ** 32 + 5), 2 ** 32 + 5, "Math.max(-(2 ** 40), 2 ** 32 + 5)");
        shouldBeInt32(maxWith(-Infinity, -2147483648), -2147483648, "Math.max(-Infinity, INT32_MIN)");
        shouldBeInt32(minWith(Infinity, 2147483647), 2147483647, "Math.min(Infinity, INT32_MAX)");
        shouldNotBeInt32(maxWith(-Infinity, -2147483649), -2147483649, "Math.max(-Infinity, INT32_MIN - 1)");
        shouldBeInt32(maxWith(-Infinity, 0.5 + 0.5), 1, "Math.max(-Infinity, 0.5 + 0.5)");
        shouldNotBeInt32(maxWithSwapped(-3, 0.5), 0.5, "Math.max(-3, 0.5)");
        shouldBeInt32(maxWith(-0, 0), 0, "Math.max(-0, +0)");
        shouldNotBeInt32(minWith(-0, 0), -0, "Math.min(-0, +0)");
    }
}

for (let i = 0; i < 100; ++i) {
    shouldNotBeInt32(isolatedMinNegZero(-0, 1), -0, "isolatedMinNegZero(-0, 1) post-FTL");
    shouldNotBeInt32(isolatedMaxNegZero(-0, -3), -0, "isolatedMaxNegZero(-0, -3) post-FTL");
    shouldBeInt32(isolatedMinNegZero(-0, -1), -1, "isolatedMinNegZero(-0, -1) post-FTL");
    shouldBeInt32(isolatedMaxNegZero(-Infinity, 5), 5, "isolatedMaxNegZero(-Infinity, 5) post-FTL");
}
