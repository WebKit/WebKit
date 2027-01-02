function shouldBe(actual, expected, index) {
    if (actual !== expected)
        throw new Error(`bad value for case ${index}: ${actual}, expected ${expected}`);
}

function not(value) {
    return !value;
}

function notNot(value) {
    return !!value;
}

function notInPlace(value) {
    value = !value;
    return value;
}

function concat(a, b) {
    return a + b;
}

const otherGlobal = createGlobalObject();
const otherNot = otherGlobal.eval(`(${not})`);

for (const func of [not, notNot, notInPlace, otherNot]) {
    noInline(func);
    noDFG(func);
}

const masquerader = makeMasquerader();
const otherMasquerader = otherGlobal.makeMasquerader();

const falsey = [false, undefined, null, 0, -0, NaN, "", concat("", ""), "abc".slice(3), 0n, 2n ** 64n - 2n ** 64n, masquerader];
const truthy = [true, 1, -1, 0.5, Number.MIN_VALUE, -Infinity, "0", "\u3042", concat("a".repeat(32), "b".repeat(32)), 1n, -(2n ** 64n), Symbol(), {}, [], not, new Boolean(false), new String(""), new Proxy(masquerader, {}), otherMasquerader];
const values = [...falsey, ...truthy];

for (let i = 0; i < testLoopCount; ++i) {
    const index = i % values.length;
    const value = values[index];
    shouldBe(not(value), index < falsey.length, index);
    shouldBe(notNot(value), index >= falsey.length, index);
    shouldBe(notInPlace(value), index < falsey.length, index);

    // An object masquerades as undefined only in its own realm.
    shouldBe(otherNot(masquerader), false, "masquerader");
    shouldBe(otherNot(otherMasquerader), true, "otherMasquerader");
}
