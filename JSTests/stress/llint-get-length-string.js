function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

function concat(a, b) {
    return a + b;
}
noInline(concat);

function resolve(string) {
    shouldBe(isRope(string), true);
    /^/.exec(string);
    shouldBe(isRope(string), false);
    return string;
}

const string8Bit = "abcdefghijklmnopqrstuvwxyz0123456789";
const string16Bit = "あいうえおabcdefghijklmnopqrstuvwxyz\u{1f600}";
shouldBe(is8BitString(string8Bit), true);
shouldBe(is8BitString(string16Bit), false);

let longestRope = "a";
for (let i = 0; i < 30; ++i)
    longestRope = concat(concat(longestRope, longestRope), "a");

const ropes = [
    [concat(string8Bit, string8Bit), 72],
    [concat(string8Bit, string16Bit), 69],
    [string8Bit + string16Bit + string8Bit, 105],
    [string8Bit.substring(1, 35), 34],
    [string16Bit.substring(1, 32), 31],
    [longestRope, 0x7fffffff],
];

const strings = [
    ["", 0],
    ["a", 1],
    [string8Bit, 36],
    [string16Bit, 33],
    [resolve(concat(string8Bit, string16Bit)), 69],
    ...ropes,
];

const others = [
    [Object.create({ length: 7 }), 7],
    [[1, 2, 3], 3],
    [[], 0],
    [{ length: "own" }, "own"],
    [new String(""), 0],
    [new String(string16Bit), 33],
    [new String(concat(string8Bit, string8Bit)), 72],
    [Symbol("symbol"), undefined],
    [1n << 64n, undefined],
    [42, undefined],
];

function check(getLength, [value, expected]) {
    shouldBe(getLength(value), expected);
}

// Use a fresh function for each non-string, so that strings reach the site in the LLInt with each kind of cache.
for (let i = 0; i < others.length; ++i) {
    const getLength = new Function(`value${i}`, `return value${i}.length;`);
    for (const string of strings) {
        check(getLength, others[i]);
        check(getLength, string);
    }
}

function getLength(value) {
    return value.length;
}
noInline(getLength);

for (let i = 0; i < testLoopCount; ++i)
    check(getLength, strings[i % strings.length]);

for (let i = 0; i < testLoopCount; ++i) {
    check(getLength, others[i % others.length]);
    check(getLength, strings[i % strings.length]);
}

for (const [rope] of ropes)
    shouldBe(isRope(rope), true);
