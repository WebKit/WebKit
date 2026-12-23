function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("expected " + expected + " but got " + actual);
}

const count = 200;

function allocateBystanders() {
    const bystanders = [];
    for (let i = 0; i < count * 4; i++) {
        const buffer = new ArrayBuffer(8);
        bystanders.push(new Uint8Array(buffer), new Int8Array(buffer));
    }
    return bystanders;
}

function checkBystanders(bystanders) {
    for (const view of bystanders)
        shouldBe(view.length, 8);
}

function createBuffersWithTwoViewsEach(kept) {
    const buffers = [];
    for (let i = 0; i < count; i++) {
        const buffer = new ArrayBuffer(16);
        const first = new Uint8Array(buffer);
        const second = new Int8Array(buffer);
        if (i % 3 === 0)
            kept.push(first);
        else if (i % 3 === 2)
            kept.push(second);
        buffers.push(buffer);
    }
    return buffers;
}

function testSomeInlineViewsDie() {
    const kept = [];
    const buffers = createBuffersWithTwoViewsEach(kept);
    fullGC();
    const bystanders = allocateBystanders();
    for (let i = 0; i < count; i++) {
        kept.push(new Uint16Array(buffers[i]));
        if (i & 1)
            kept.push(new Int16Array(buffers[i]));
        buffers[i].transfer();
    }
    for (const view of kept)
        shouldBe(view.length, 0);
    checkBystanders(bystanders);
}

function createBuffersWithFourViewsEach(kept) {
    const buffers = [];
    for (let i = 0; i < count; i++) {
        const buffer = new ArrayBuffer(16);
        const keepBuffer = i % 5 !== 0;
        const keptViews = keepBuffer ? (i % 5) - 1 : 0;
        for (let j = 0; j < 4; j++) {
            const view = new Uint8Array(buffer, j, 4);
            if (j < keptViews)
                kept.push(view);
        }
        if (keepBuffer)
            buffers.push(buffer);
    }
    return buffers;
}

function testViewsAddedAfterManyViewsDie() {
    const kept = [];
    const buffers = createBuffersWithFourViewsEach(kept);
    fullGC();
    const bystanders = allocateBystanders();
    for (let i = 0; i < buffers.length; i++) {
        const views = 1 + (i % 4);
        for (let j = 0; j < views; j++)
            kept.push(new Int8Array(buffers[i], j, 4));
        buffers[i].transfer();
    }
    for (const view of kept)
        shouldBe(view.length, 0);
    checkBystanders(bystanders);
}

function createBuffersFromDyingTypedArrays() {
    const kept = [];
    for (let i = 0; i < count; i++) {
        const buffer = new Uint8Array(16).buffer;
        kept.push({ buffer, view: new Uint8Array(buffer, 1, 4) });
    }
    return kept;
}

function testFirstReferenceDies() {
    const kept = createBuffersFromDyingTypedArrays();
    edenGC();
    fullGC();
    const bystanders = allocateBystanders();
    for (const { buffer, view } of kept) {
        const added = new Int8Array(buffer, 2, 4);
        buffer.transfer();
        shouldBe(view.length, 0);
        shouldBe(added.length, 0);
    }
    checkBystanders(bystanders);
}

testSomeInlineViewsDie();
testViewsAddedAfterManyViewsDie();
testFirstReferenceDies();
