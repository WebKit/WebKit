function shouldBe(actual, expected, message) {
    if (actual !== expected)
        throw new Error(message + ": expected " + expected + " but got " + actual);
}

function viaIf(value) { if (value) return true; return false; }
function viaNot(value) { if (!value) return false; return true; }
function viaAnd(value) { return (value && 1) === 1; }
function viaOr(value) { return (value || 0) !== 0; }
function viaLoop(value) { let count = 0; while (value) { ++count; value = false; } return !!count; }
noInline(viaIf);
noInline(viaNot);
noInline(viaAnd);
noInline(viaOr);
noInline(viaLoop);

let truthy = [
    true, 1, -1, 2, 4, 6, 7, 8, 10, 12, 14, 0x7fffffff, -0x80000000, 0x100000000, 0.5, -0.5, Infinity, -Infinity,
    "a", "0", "false", {}, [], function() { }, Symbol("s"), 1n, -1n, new Boolean(false), new Number(0), new String(""),
];
let falsy = [false, 0, -0, 0.0, NaN, null, undefined, "", 0n];
if (typeof makeMasquerader === "function")
    falsy.push(makeMasquerader());

let tests = [viaIf, viaNot, viaAnd, viaOr, viaLoop];
for (let i = 0; i < testLoopCount; ++i) {
    let test = tests[i % tests.length];
    for (let value of truthy)
        shouldBe(test(value), true, test.name + " of truthy #" + truthy.indexOf(value));
    for (let value of falsy)
        shouldBe(test(value), false, test.name + " of falsy #" + falsy.indexOf(value));
}
