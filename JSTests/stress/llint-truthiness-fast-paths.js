//@ runDefault("--useJIT=false")

// Compares every bytecode that tests truthiness or nullness with the expected result, for every kind of value
// that LLInt handles inline or leaves to a slow path.

function not(x) { return !x; }
function jfalse(x) { if (x) return true; return false; }
function jtrue(x) { if (!x) return false; return true; }
function or(x) { return (x || marker) !== marker; }
function and(x) { return (x && marker) === marker; }
function loopCondition(x) { let count = 0; do { if (++count === 2) return true; } while (x); return false; }

function equalNull(x) { if (x == null) return true; return false; }
function notEqualNull(x) { if (x != null) return true; return false; }
function equalNullOr(x, y) { if (x == null || y) return true; return false; }
function notEqualNullOr(x, y) { if (x != null || y) return true; return false; }

const marker = { };
const otherRealm = createGlobalObject();

function makeRope(a, b) { return a + b; }
noInline(makeRope);

function addDoubles(a, b) { return a + b; }
noInline(addDoubles);

// [name, value, truthy, equal to null]
const cases = [
    ["undefined", undefined, false, true],
    ["null", null, false, true],
    ["true", true, true, false],
    ["false", false, false, false],

    ["0", 0, false, false],
    ["1", 1, true, false],
    ["-1", -1, true, false],
    ["2", 2, true, false],
    ["INT32_MAX", 0x7fffffff, true, false],
    ["INT32_MIN", -0x80000000, true, false],

    ["-0", -0, false, false],
    ["0 represented as a double", addDoubles(0.5, -0.5), false, false],
    ["NaN", NaN, false, false],
    ["negative NaN", -NaN, false, false],
    ["0.5", 0.5, true, false],
    ["-0.5", -0.5, true, false],
    ["MIN_VALUE", Number.MIN_VALUE, true, false],
    ["-MIN_VALUE", -Number.MIN_VALUE, true, false],
    ["MAX_VALUE", Number.MAX_VALUE, true, false],
    ["Infinity", Infinity, true, false],
    ["-Infinity", -Infinity, true, false],
    ["2 ** 32", 2 ** 32, true, false],

    ["empty string", "", false, false],
    ["'0'", "0", true, false],
    ["'false'", "false", true, false],
    ["string", "hello", true, false],
    ["substring", "hello world foo".substring(1, 12), true, false],
    ["16-bit string", "\u3042\u3044", true, false],

    ["0n", 0n, false, false],
    ["-0n", -0n, false, false],
    ["1n", 1n, true, false],
    ["-1n", -1n, true, false],
    ["2n ** 100n", 2n ** 100n, true, false],

    ["Symbol()", Symbol(), true, false],
    ["Symbol.iterator", Symbol.iterator, true, false],

    ["object", { }, true, false],
    ["array", [], true, false],
    ["function", function () { }, true, false],
    ["new Boolean(false)", new Boolean(false), true, false],
    ["new String('')", new String(""), true, false],
    ["Proxy", new Proxy({ }, { }), true, false],

    ["masquerader", makeMasquerader(), false, true],
    ["masquerader of another realm", otherRealm.makeMasquerader(), true, false],
];

function check(name, operation, actual, expected) {
    if (actual !== expected)
        throw new Error(`${operation}(${name}): expected ${expected} but got ${actual}`);
}

function test(name, value, truthy, isNull) {
    check(name, "Boolean", Boolean(value), truthy);
    check(name, "not", not(value), !truthy);
    check(name, "jfalse", jfalse(value), truthy);
    check(name, "jtrue", jtrue(value), truthy);
    check(name, "or", or(value), truthy);
    check(name, "and", and(value), truthy);
    check(name, "loopCondition", loopCondition(value), truthy);

    check(name, "equalNull", equalNull(value), isNull);
    check(name, "notEqualNull", notEqualNull(value), !isNull);
    check(name, "equalNullOr", equalNullOr(value, false), isNull);
    check(name, "notEqualNullOr", notEqualNullOr(value, false), !isNull);
}

for (let i = 0; i < 200; ++i) {
    for (const [name, value, truthy, isNull] of cases)
        test(name, value, truthy, isNull);

    const rope = makeRope("this string is long enough to be a rope ", i);
    if (!isRope(rope))
        throw new Error("expected a rope");
    test("rope", rope, true, false);
    if (!isRope(rope))
        throw new Error("testing truthiness should not resolve the rope");
}

// op_not on constant strings and BigInts.
check("constants", "not", [!"", !"a", !0n, !1n].join(), "true,false,true,false");
