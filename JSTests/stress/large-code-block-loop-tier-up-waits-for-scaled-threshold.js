//@ requireOptions("--minimumInstructionsSizeToScaleBaselineThresholdForLoops=1000")

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

// A code block above minimumInstructionsSizeToScaleBaselineThresholdForLoops whose loop reaches the Baseline JIT threshold
// first waits for the size-scaled threshold; a loop that keeps running must still tier up and compute the same result.
let body = "let a = x | 0; let b = [];\n";
for (let i = 0; i < 200; ++i)
    body += `a = (a * 31 + ${i}) | 0; b.push({ value: a, index: ${i} });\n`;
body += "for (let i = 0; i < n; ++i) a = (a + i * x) | 0;\n";
body += "return a + b.length + b[b.length - 1].index;";
let large = new Function("x", "n", body);

function expected(x, n) {
    let a = x | 0;
    for (let i = 0; i < 200; ++i)
        a = (a * 31 + i) | 0;
    for (let i = 0; i < n; ++i)
        a = (a + i * x) | 0;
    return a + 200 + 199;
}

// One long-running call (the loop reaches the threshold, is delayed, then keeps running past the scaled threshold),
// followed by many calls with short and long loops.
shouldBe(large(3, 1000000), expected(3, 1000000));
for (let i = 0; i < testLoopCount / 10; ++i) {
    let n = (i % 7 == 0) ? 1000 : 2;
    shouldBe(large(i, n), expected(i, n));
}
