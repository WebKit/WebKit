//@ skip if not $jitTests
//@ runDefault("--useConcurrentJIT=0", "--useFTLJIT=0")

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

function test(expectedCompiles, func, ...cases) {
    noInline(func);
    for (let i = 0; i < testLoopCount; ++i) {
        let [search, expected] = cases[i % cases.length];
        shouldBe(func("a1b1", search), expected);
    }
    let compiles = numberOfDFGCompiles(func);
    if (compiles !== expectedCompiles)
        throw new Error(`${func} was compiled ${compiles} times, expected ${expectedCompiles}`);
}
noDFG(test);

// Only one type reaches the call, so the speculation holds.
test(1, (string, search = "1") => string.replace(search, "x"), [undefined, "axb1"]);
test(1, (string, search = "1") => string.replaceAll(search, "x"), [undefined, "axbx"]);
test(1, (string, search = /1/) => string.replace(search, "x"), [undefined, "axb1"]);
test(1, (string, search = /1/g) => string.replaceAll(search, "x"), [undefined, "axbx"]);
test(1, (string, search = /1/) => string.replace(search, () => "x"), [undefined, "axb1"]);
test(1, (string, search) => search ? string.replace(search, "x") : string, ["1", "axb1"], [null, "a1b1"]);
test(1, (string, search) => search ? string.replace(search, "x") : string, [/1/, "axb1"], [false, "a1b1"]);
test(1, (string, [search, replacement]) => string.replace(search, replacement), [[/1/, "x"], "axb1"]);

// The speculation fails, and the second compilation emits a normal call.
test(2, (string, search) => string.replace(search, "x"), [1, "axb1"]);
test(2, (string, search) => string.replace(search, "y"), ["1", "ayb1"], [/b/, "a1y1"]);
test(2, (string, search) => string.replaceAll(search, "x"), ["1", "axbx"], [/b/g, "a1x1"]);
test(2, (string) => string.replace(1, "x"), [undefined, "axb1"]);
