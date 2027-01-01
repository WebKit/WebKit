function shouldBe(actual, expected) {
    if (Number.isNaN(expected)) {
        if (!Number.isNaN(actual))
            throw new Error("expected NaN, got: " + actual);
        return;
    }
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function makeRope(s) {
    let r = "";
    for (let i = 0; i < s.length; ++i)
        r += s[i];
    return r;
}
noInline(makeRope);

function makeRope2(a, b) {
    return a + b;
}
noInline(makeRope2);

function makeRope3(a, b, c) {
    return `${a}${b}${c}`;
}
noInline(makeRope3);

function makeSubstringConcatRope(base, start, end, tail) {
    return base.substring(start, end) + tail;
}
noInline(makeSubstringConcatRope);

function parse10(s) {
    return parseInt(s, 10);
}
noInline(parse10);

function parseAuto(s) {
    return parseInt(s);
}
noInline(parseAuto);

function parseRadix(s, r) {
    return parseInt(s, r);
}
noInline(parseRadix);

const zeros62 = "0".repeat(62);
const zeros63 = "0".repeat(63);
const letters63 = "a".repeat(63);

for (let i = 0; i < testLoopCount; ++i) {
    // Non-numeric ropes early-rejected for radix 10 and auto radix.
    shouldBe(parse10(makeRope("readonly")), NaN);
    shouldBe(parse10(makeRope("/Subrs")), NaN);
    shouldBe(parse10(makeRope("RD")), NaN);
    shouldBe(parseAuto(makeRope("executeonly")), NaN);
    shouldBe(parseRadix(makeRope("abc"), 0), NaN);

    // Base-16 / base-36 must still parse leading letters.
    shouldBe(parseRadix(makeRope("ff"), 16), 255);
    shouldBe(parseRadix(makeRope("1z"), 36), 71);
    shouldBe(parseRadix(makeRope("zz"), 36), 1295);

    // Valid base-10 / auto-radix ropes: digits, signs, whitespace, hex prefix.
    shouldBe(parse10(makeRope("12345")), 12345);
    shouldBe(parse10(makeRope("-42")), -42);
    shouldBe(parse10(makeRope("+99")), 99);
    shouldBe(parse10(makeRope("  \t\n78")), 78);
    shouldBe(parse10(makeRope2("\t", "78")), 78);
    shouldBe(parse10(makeRope2("\n", "78")), 78);
    shouldBe(parse10(makeRope2("\r", "78")), 78);
    shouldBe(parse10(makeRope2("\v", "78")), 78);
    shouldBe(parse10(makeRope2("\f", "78")), 78);
    shouldBe(parse10(makeRope("\u00A055")), 55);
    shouldBe(parseAuto(makeRope("0x20")), 32);
    shouldBe(parse10(makeRope("0x20")), 0);
    shouldBe(parse10(makeRope("123abc")), 123);

    // Concat ropes whose fiber0 is a substring rope (length >= 3).
    shouldBe(parse10(makeSubstringConcatRope("xxx123", 3, 6, "4")), 1234);
    shouldBe(parse10(makeSubstringConcatRope("111abc", 3, 6, "d")), NaN);
    shouldBe(parse10(makeSubstringConcatRope("xxx\n12", 3, 6, "3")), 123);

    // 2-fiber and 3-fiber concat ropes with empty leading fibers.
    shouldBe(parse10(makeRope2("", "99")), 99);
    shouldBe(parse10(makeRope2("", "xyz")), NaN);
    shouldBe(parse10(makeRope3("", "", "42")), 42);
    shouldBe(parse10(makeRope3("", "", "abc")), NaN);
    shouldBe(parse10(makeRope3("", "7", "8")), 78);
    shouldBe(parse10(makeRope3("", "", "")), NaN);

    // Boundary lengths around maxLengthForStackCopy (64 vs 65).
    shouldBe(parse10(makeRope2(zeros62, "42")), 42);
    shouldBe(parse10(makeRope2(zeros63, "42")), 42);
    shouldBe(parse10(makeRope2(letters63, "b")), NaN);
    shouldBe(parse10(makeRope2(letters63, "bc")), NaN);

    // 16-bit ropes and leading non-ASCII whitespace (\uFEFF, \u2000).
    shouldBe(parse10(makeRope("\uFEFF12")), 12);
    shouldBe(parse10(makeRope("\u200034")), 34);
    shouldBe(parse10(makeRope("\u304212")), NaN);
}
