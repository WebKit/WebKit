function shouldBe(actual, expected) {
    if (!Object.is(actual, expected))
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function clamp(input, min = Number.MIN_SAFE_INTEGER, max = Number.MAX_SAFE_INTEGER) {
    return Math.min(max, Math.max(min, input));
}

function clampInt32(x) {
    return clamp(x | 0);
}

function clampExactInt32BoundsAsDoubles(x) {
    return Math.min(2147483647.0, Math.max(-2147483648.0, x | 0));
}
noInline(clampExactInt32BoundsAsDoubles);

function maxBoundInsideInt32(x) {
    return Math.max(-2147483647.5, x | 0);
}
noInline(maxBoundInsideInt32);

function minBoundInsideInt32(x) {
    return Math.min(2147483646.5, x | 0);
}
noInline(minBoundInsideInt32);

function maxBoundInsideInt32Swapped(x) {
    return Math.max(x | 0, 0.5);
}
noInline(maxBoundInsideInt32Swapped);

function clampInfBounds(x) {
    return Math.min(Infinity, Math.max(-Infinity, x | 0));
}

function maxNaNBound(x) {
    return Math.max(NaN, x | 0);
}
noInline(maxNaNBound);

function minNaNBound(x) {
    return Math.min(x | 0, NaN);
}
noInline(minNaNBound);

function clampMixed(x) {
    return clamp(x);
}

function* rangeGen(lo, hi, step = 1) {
    let fixedStep = clamp(lo < hi ? (step > 0 ? step : -step) : step > 0 ? -step : step);
    let lo_ = clamp(lo);
    let hi_ = clamp(hi);
    for (let i = lo_; lo_ < hi_ ? i <= hi_ : i >= hi_; i += fixedStep)
        yield i;
}

function sumRange(lo, hi) {
    let s = 0;
    for (const v of rangeGen(lo, hi))
        s += v;
    return s;
}

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(clampInt32(0), 0);
    shouldBe(clampInt32(42), 42);
    shouldBe(clampInt32(-42), -42);
    shouldBe(clampInt32(2147483647), 2147483647);
    shouldBe(clampInt32(-2147483648), -2147483648);

    shouldBe(clampExactInt32BoundsAsDoubles(i), i);
    shouldBe(clampExactInt32BoundsAsDoubles(2147483647), 2147483647);
    shouldBe(clampExactInt32BoundsAsDoubles(-2147483648), -2147483648);

    shouldBe(maxBoundInsideInt32(i), i);
    shouldBe(maxBoundInsideInt32(-2147483648), -2147483647.5);
    shouldBe(minBoundInsideInt32(i), i);
    shouldBe(minBoundInsideInt32(2147483647), 2147483646.5);
    shouldBe(maxBoundInsideInt32Swapped(i + 1), i + 1);
    shouldBe(maxBoundInsideInt32Swapped(-1 - i), 0.5);

    shouldBe(clampInfBounds(-2147483648), -2147483648);
    shouldBe(clampInfBounds(2147483647), 2147483647);

    shouldBe(maxNaNBound(i), NaN);
    shouldBe(minNaNBound(i), NaN);
    shouldBe(clampMixed(i & 1023), i & 1023);
    shouldBe(sumRange(1, 10), 55);
}

shouldBe(clampMixed(-0), -0);
shouldBe(clampMixed(NaN), NaN);
shouldBe(clampMixed(0.5), 0.5);
shouldBe(clampMixed(Infinity), Number.MAX_SAFE_INTEGER);
shouldBe(clampMixed(-Infinity), Number.MIN_SAFE_INTEGER);
shouldBe(clampMixed(2 ** 40), 2 ** 40);
shouldBe(clampMixed(-(2 ** 40)), -(2 ** 40));
