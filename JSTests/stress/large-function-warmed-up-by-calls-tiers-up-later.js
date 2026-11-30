//@ requireOptions("--minimumBytecodeCostToScaleBaselineThresholdForCalls=300")

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

let straightLineBody = "let a = x | 0; let b = [];\n";
for (let i = 0; i < 200; ++i)
    straightLineBody += `a = (a * 31 + ${i}) | 0; b.push({ value: a, index: ${i} });\n`;
straightLineBody += "return a + b.length + b[b.length - 1].index;";
let straightLine = new Function("x", straightLineBody);

let withLoopBody = straightLineBody.replace("return a", "for (let i = 0; i < n; ++i) a = (a + i * x) | 0;\nreturn a");
let withLoop = new Function("x", "n", withLoopBody);

function expectedStraightLine(x) {
    let a = x | 0;
    for (let i = 0; i < 200; ++i)
        a = (a * 31 + i) | 0;
    return a + 200 + 199;
}

function expectedWithLoop(x, n) {
    let a = x | 0;
    for (let i = 0; i < 200; ++i)
        a = (a * 31 + i) | 0;
    for (let i = 0; i < n; ++i)
        a = (a + i * x) | 0;
    return a + 200 + 199;
}

for (let i = 0; i < testLoopCount / 10; ++i) {
    shouldBe(straightLine(i), expectedStraightLine(i));
    let n = (i % 7 == 0) ? 1000 : 2;
    shouldBe(withLoop(i, n), expectedWithLoop(i, n));
}
