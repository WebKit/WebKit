function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("Bad value: " + actual + ", expected: " + expected);
}

// Exercises TypedArray Gigacage untagging (Add(BitAnd(ptr, mask), basePtr)).
function sumViews(views, idx) {
    let acc = 0;
    for (let i = 0; i < views.length; i++)
        acc += views[i][idx];
    return acc;
}

const views = [];
for (let i = 0; i < 16; i++) {
    const ta = new Float32Array(8);
    for (let j = 0; j < 8; j++)
        ta[j] = i * 10 + j;
    views.push(ta);
}

for (let iter = 0; iter < testLoopCount; iter++) {
    const idx = iter & 7;
    shouldBe(sumViews(views, idx), 1200 + 16 * idx);
}
