function eqZero(a) { return a === 0; }
function neqZero(a) { return 0 !== a; }
function jeqHalf(a) { if (a === 0.5) return 1; return 0; }
function jneqZero(a) { if (0 !== a) return 1; return 0; }
function eqBig(a) { return a === 1000000000000000000000000000000n; }
function neqBig(a) { return 1000000000000000000000000000000n !== a; }
function jeqBig(a) { if (a === 1000000000000000000000000000000n) return 1; return 0; }
function jneqBig(a) { if (1000000000000000000000000000000n !== a) return 1; return 0; }
noInline(eqZero);
noInline(neqZero);
noInline(jeqHalf);
noInline(jneqZero);
noInline(eqBig);
noInline(neqBig);
noInline(jeqBig);
noInline(jneqBig);

function shouldBe(actual, expected, what) {
    if (actual !== expected)
        throw new Error(what + ": expected " + expected + " but got " + actual);
}

let object = { };

let cases = [
    [0, true, false, false],
    [-0, true, false, false],
    [1, false, false, false],
    [0.5, false, true, false],
    [NaN, false, false, false],
    ["0", false, false, false],
    ["0.5", false, false, false],
    [object, false, false, false],
    [undefined, false, false, false],
    [null, false, false, false],
    [false, false, false, false],
    [0n, false, false, false],
    [10n ** 30n, false, false, true],
    [10n ** 30n + 1n, false, false, false],
    ["1000000000000000000000000000000", false, false, false],
];

for (let i = 0; i < testLoopCount; ++i) {
    for (let [value, isZero, isHalf, isBig] of cases) {
        shouldBe(eqZero(value), isZero, "eqZero");
        shouldBe(neqZero(value), !isZero, "neqZero");
        shouldBe(jeqHalf(value), isHalf ? 1 : 0, "jeqHalf");
        shouldBe(jneqZero(value), isZero ? 0 : 1, "jneqZero");
        shouldBe(eqBig(value), isBig, "eqBig");
        shouldBe(neqBig(value), !isBig, "neqBig");
        shouldBe(jeqBig(value), isBig ? 1 : 0, "jeqBig");
        shouldBe(jneqBig(value), isBig ? 0 : 1, "jneqBig");
    }
}
