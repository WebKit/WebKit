//@ skip if $secAccel4Removed

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`Expected ${expected} but got ${actual}`);
}

var object = { getThis() { return this; } };

with (object)
    shouldBe(getThis(), object);

function inner() {
    with (object)
        return (() => getThis())();
}
shouldBe(inner(), object);

function sloppyThis() { return this; }
function strictThis() { "use strict"; return this; }
let lexicalSloppy = sloppyThis;
let lexicalStrict = strictThis;
shouldBe(sloppyThis(), globalThis);
shouldBe(strictThis(), undefined);
shouldBe(lexicalSloppy(), globalThis);
shouldBe(lexicalStrict(), undefined);

function closures() {
    let sloppy = sloppyThis;
    let strict = strictThis;
    return () => [sloppy(), strict()];
}
let [sloppyResult, strictResult] = closures()();
shouldBe(sloppyResult, globalThis);
shouldBe(strictResult, undefined);
