function eq(a, b) { return a === b; }
function neq(a, b) { return a !== b; }
function jeq(a, b) { if (a === b) return 1; return 0; }
function jneq(a, b) { if (a !== b) return 1; return 0; }
function makeRope(a, b) { return a + b; }
noInline(eq);
noInline(neq);
noInline(jeq);
noInline(jneq);
noInline(makeRope);

function shouldBe(actual, expected, what) {
    if (actual !== expected)
        throw new Error(what + ": expected " + expected + " but got " + actual);
}

let atomA = "alpha";
let atomB = "beta";
let atomA2 = ["al", "pha"].join("");
let nonAtomA = ("alp" + String.fromCharCode(104)) + "a";
let rope = atomA + atomB;
let ropeSame = "alphabeta";
let bigint1 = 10n ** 30n;
let bigint2 = 10n ** 30n;
let object = { };

// Object.keys returns a new JSString cell that shares the atom StringImpl of the literal.
let key = "gamma";
let holder = { };
holder[key] = 1;
let keyFromKeys = Object.keys(holder)[0];

let cases = [
    [atomA, atomA, true],
    [atomA, atomB, false],
    [atomA, atomA2, true],
    [atomA, nonAtomA, true],
    [nonAtomA, atomA, true],
    [atomB, nonAtomA, false],
    [keyFromKeys, key, true],
    [key, keyFromKeys, true],
    [keyFromKeys, atomB, false],
    [rope, ropeSame, true],
    [ropeSame, rope, true],
    [atomA, rope, false],
    [bigint1, bigint2, true],
    [bigint1, atomA, false],
    [atomA, bigint1, false],
    [atomA, object, false],
    [object, object, true],
    [atomA, 1, false],
    ["", "", true],
    ["", atomA, false],
];

for (let i = 0; i < testLoopCount; ++i) {
    for (let [a, b, expected] of cases) {
        shouldBe(eq(a, b), expected, "eq");
        shouldBe(neq(a, b), !expected, "neq");
        shouldBe(jeq(a, b), expected ? 1 : 0, "jeq");
        shouldBe(jneq(a, b), expected ? 0 : 1, "jneq");
    }
    // Comparing a rope with an equal-length string flattens it, so every call needs a new rope.
    shouldBe(eq(makeRope(atomA, atomB), ropeSame), true, "eq rope lhs");
    shouldBe(eq(ropeSame, makeRope(atomA, atomB)), true, "eq rope rhs");
    shouldBe(neq(makeRope(atomA, atomB), atomA), true, "neq rope lhs");
    shouldBe(neq(atomA, makeRope(atomA, atomB)), true, "neq rope rhs");
    shouldBe(jeq(makeRope(atomA, atomB), atomA), 0, "jeq rope lhs");
    shouldBe(jeq(atomA, makeRope(atomA, atomB)), 0, "jeq rope rhs");
    shouldBe(jneq(makeRope(atomA, atomB), ropeSame), 0, "jneq rope lhs");
    shouldBe(jneq(ropeSame, makeRope(atomA, atomB)), 0, "jneq rope rhs");
}
