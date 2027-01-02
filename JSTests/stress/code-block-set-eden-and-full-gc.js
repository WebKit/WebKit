//@ requireOptions("--thresholdForGlobalLexicalBindingEpoch=2")

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${String(actual)} !== ${String(expected)}`);
}
noInline(shouldBe);

globalA = 1;
globalB = 2;
globalC = 3;

function readA() {
    return globalA;
}
noInline(readA);

function readB() {
    return globalB;
}
noInline(readB);

function readC() {
    return globalC;
}
noInline(readC);

function allocateAndExecuteThrowawayCodeBlocks(count, hotIterations) {
    const indirectEval = eval;
    for (let i = 0; i < count; ++i) {
        const fn = new Function("x", `return x + ${i};`);
        shouldBe(fn(1), 1 + i);
        if (hotIterations > 0 && i < 4) {
            for (let j = 0; j < hotIterations; ++j)
                shouldBe(fn(j), j + i);
        }
        if ((i & 7) === 0) {
            const evalFn = indirectEval(`(function(x) { return x + ${i}; })`);
            shouldBe(evalFn(2), 2 + i);
        }
    }
}
noInline(allocateAndExecuteThrowawayCodeBlocks);

function createOldGenerationCodeBlocks() {
    let survivors = [];
    for (let i = 0; i < 64; ++i) {
        const fn = new Function("x", `return x + ${i + 1000};`);
        shouldBe(fn(1), i + 1001);
        survivors.push(fn);
    }
    edenGC();
    shouldBe(survivors[0](1), 1001);
}
noInline(createOldGenerationCodeBlocks);

const warmupCount = Math.min(testLoopCount, 2000);
for (let i = 0; i < warmupCount; ++i) {
    shouldBe(readA(), 1);
    shouldBe(readB(), 2);
    shouldBe(readC(), 3);
}

edenGC();

allocateAndExecuteThrowawayCodeBlocks(64, Math.min(testLoopCount, 400));
edenGC();
allocateAndExecuteThrowawayCodeBlocks(64, 0);

$.evalScript("const globalA = 101;");
for (let i = 0; i < 100; ++i)
    shouldBe(readA(), 101);

createOldGenerationCodeBlocks();
gc();
allocateAndExecuteThrowawayCodeBlocks(64, 0);

$.evalScript("const globalB = 202;");
for (let i = 0; i < 100; ++i) {
    shouldBe(readA(), 101);
    shouldBe(readB(), 202);
}

allocateAndExecuteThrowawayCodeBlocks(300, 0);
gc();
edenGC();
allocateAndExecuteThrowawayCodeBlocks(64, 0);

$.evalScript("const globalC = 303;");
for (let i = 0; i < 100; ++i) {
    shouldBe(readA(), 101);
    shouldBe(readB(), 202);
    shouldBe(readC(), 303);
}
