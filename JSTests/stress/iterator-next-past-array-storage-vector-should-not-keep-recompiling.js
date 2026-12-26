//@ skip if not $jitTests
//@ runDefault("--useConcurrentJIT=0", "--useFTLJIT=0", "--thresholdForJITAfterWarmUp=10", "--thresholdForOptimizeAfterWarmUp=100", "--osrExitCountForReoptimization=5")

function test(name, array, body, sites)
{
    const func = new Function("array", `/* ${name} */ ${body}`);
    noInline(func);
    for (let i = 0; i < testLoopCount; ++i) {
        const result = func(array);
        if (result !== "abc")
            throw new Error(`${name}: bad result: ${result}`);
    }
    // Each op_iterator_next causes at most one recompilation.
    if (numberOfDFGCompiles(func) > 1 + sites)
        throw new Error(`${name}: compiled ${numberOfDFGCompiles(func)} times`);
}

for (const { body, sites } of [
    { sites: 1, body: `let result = ""; for (const value of array) result += value; return result;` },
    { sites: 3, body: `const [a, b, c] = array; return a + b + c;` },
]) {
    test("template object", (strings => strings)`a${0}b${0}c`, body, sites);
    test("sealed", Object.seal(["a", "b", "c"]), body, sites);
    test("non-extensible", Object.preventExtensions(["a", "b", "c"]), body, sites);
}
