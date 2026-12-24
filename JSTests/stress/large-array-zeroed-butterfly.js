function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`Expected ${expected}, got ${actual}`);
}

function verifyHoles(array, start, end) {
    for (let i = start; i < end; i++) {
        if (i in array)
            throw new Error(`Expected hole at index ${i}`);
        if (array[i] !== undefined)
            throw new Error(`Expected undefined at index ${i}, got ${array[i]}`);
    }
}

const evenObject = { tag: "even" };

function makeLargeUndecided(n) {
    return new Array(n);
}
noInline(makeLargeUndecided);

function makeLargeInt32(n, sparse) {
    const a = new Array(n);
    if (sparse) {
        a[n - 1] = 42;
        return a;
    }
    for (let i = 0; i < n; i++)
        a[i] = i + 1;
    return a;
}
noInline(makeLargeInt32);

function makeLargeContiguous(n, sparse) {
    const a = new Array(n);
    if (sparse) {
        a[n - 1] = "tail";
        return a;
    }
    for (let i = 0; i < n; i++)
        a[i] = i & 1 ? "odd" : evenObject;
    return a;
}
noInline(makeLargeContiguous);

function makeLargeDouble(n, sparse) {
    const a = new Array(n);
    if (sparse) {
        a[n - 1] = 1.5;
        return a;
    }
    for (let i = 0; i < n; i++)
        a[i] = i + 0.5;
    return a;
}
noInline(makeLargeDouble);

function dirtyLargeBuffers(n) {
    const intArr = makeLargeInt32(n, false);
    shouldBe(intArr.length, n);
    shouldBe(intArr[0], 1);
    shouldBe(intArr[n - 1], n);

    const contArr = makeLargeContiguous(n, false);
    shouldBe(contArr.length, n);
    shouldBe(contArr[0], evenObject);
    shouldBe(contArr[1], "odd");

    const dblArr = makeLargeDouble(n, false);
    shouldBe(dblArr.length, n);
    shouldBe(dblArr[0], 0.5);
    shouldBe(dblArr[n - 1], n - 0.5);
}

const trainRounds = Math.max(2, Math.min(12, Math.floor(testLoopCount / 800)));
const verifyRounds = Math.max(1, Math.min(3, Math.floor(testLoopCount / 3000)));

// Train per-site ArrayAllocationProfiles and tier up helpers with large non-zero fills.
for (let round = 0; round < trainRounds; round++) {
    dirtyLargeBuffers(16384);
    if (round === (trainRounds >> 1))
        fullGC();
}

// Verify every hole is empty on both fresh and recycled dirty large allocations.
for (let round = 0; round < verifyRounds; round++) {
    dirtyLargeBuffers(16384);
    dirtyLargeBuffers(20000);
    fullGC();

    const intSparse = makeLargeInt32(16384, true);
    shouldBe(intSparse.length, 16384);
    shouldBe(intSparse[16383], 42);
    verifyHoles(intSparse, 0, 16383);

    const contSparse = makeLargeContiguous(16384, true);
    shouldBe(contSparse.length, 16384);
    shouldBe(contSparse[16383], "tail");
    const retainedObject = { live: round + 1 };
    contSparse[100] = retainedObject;
    verifyHoles(contSparse, 0, 100);
    verifyHoles(contSparse, 101, 16383);

    const dblSparse = makeLargeDouble(16384, true);
    shouldBe(dblSparse.length, 16384);
    shouldBe(dblSparse[16383], 1.5);
    verifyHoles(dblSparse, 0, 16383);

    const undecided = makeLargeUndecided(20000);
    shouldBe(undecided.length, 20000);
    verifyHoles(undecided, 0, 20000);

    // Retain a zeroed large ArrayWithContiguous butterfly with live objects and holes across GC.
    fullGC();
    shouldBe(contSparse[100], retainedObject);
    shouldBe(contSparse[100].live, round + 1);
    shouldBe(contSparse[16383], "tail");
    verifyHoles(contSparse, 0, 100);
    verifyHoles(contSparse, 101, 16383);
}
