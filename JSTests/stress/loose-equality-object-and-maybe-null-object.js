function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function notEqual(a, b) { return a != b; }
noInline(notEqual);
function equal(a, b) { return a == b; }
noInline(equal);
function branchy(a, b) {
    if (a == b)
        return 1;
    return 2;
}
noInline(branchy);
function same(a) { return a == a; }
noInline(same);

let o1 = { x: 1 };
let o2 = { x: 2 };
for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(notEqual(o1, o2), true);
    shouldBe(notEqual(o1, o1), false);
    shouldBe(equal(o1, o2), false);
    shouldBe(equal(o2, o2), true);
    shouldBe(branchy(o1, o1), 1);
    shouldBe(branchy(o1, o2), 2);
    shouldBe(same(o1), true);
}

// The right side becomes null or undefined after the functions are optimized for objects only.
for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(notEqual(o1, null), true);
    shouldBe(notEqual(o1, undefined), true);
    shouldBe(equal(o1, null), false);
    shouldBe(equal(o1, undefined), false);
    shouldBe(branchy(o1, null), 2);
    shouldBe(notEqual(o1, o1), false);
}

// Non-object, non-null values on the right, and null on the left.
shouldBe(notEqual(o1, 1), true);
shouldBe(equal(o1, "x"), false);
shouldBe(equal(null, o1), false);
shouldBe(equal(null, undefined), true);
shouldBe(same(null), true);
shouldBe(same(undefined), true);

// An object that masquerades as undefined is loosely equal to null.
let masquerader = makeMasquerader();
shouldBe(equal(masquerader, null), true);
shouldBe(equal(o1, masquerader), false);
shouldBe(notEqual(masquerader, undefined), false);
shouldBe(branchy(o1, masquerader), 2);
for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(equal(o1, masquerader), false);
    shouldBe(equal(masquerader, masquerader), true);
    shouldBe(same(masquerader), true);
    shouldBe(notEqual(o1, null), true);
}
