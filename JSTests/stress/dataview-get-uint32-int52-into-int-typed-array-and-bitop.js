//@ defaultNoEagerRun

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

// One function per typed array type, so that each store stays monomorphic.
function makeStoreWords(name) {
    const storeWords = new Function("view", "out", "offset", `// ${name}
        for (let i = 0; i < 4; i++, offset += 4)
            out[i] = view.getUint32(offset);
    `);
    noInline(storeWords);
    noOSRExitFuzzing(storeWords);
    return storeWords;
}

function xorWords(view, offset) {
    let x = 0;
    for (let i = 0; i < 4; i++, offset += 4)
        x ^= view.getUint32(offset, true);
    return x;
}
noInline(xorWords);
noOSRExitFuzzing(xorWords);

function orZero(view, offset) {
    return view.getUint32(offset) | 0;
}
noInline(orZero);
noOSRExitFuzzing(orZero);

function byteSwap32(word) {
    return ((word & 0xff) << 24) | ((word & 0xff00) << 8) | ((word >>> 8) & 0xff00) | (word >>> 24);
}

const buffer = new ArrayBuffer(16);
const view = new DataView(buffer);
const targets = [
    [new Uint32Array(4), (word) => word >>> 0, makeStoreWords("Uint32Array")],
    [new Int32Array(4), (word) => word | 0, makeStoreWords("Int32Array")],
    [new Uint16Array(4), (word) => word & 0xffff, makeStoreWords("Uint16Array")],
    [new Int8Array(4), (word) => (word << 24) >> 24, makeStoreWords("Int8Array")],
    [new Uint8ClampedArray(4), (word) => Math.min(word, 255), makeStoreWords("Uint8ClampedArray")],
];

function fill(words) {
    for (let i = 0; i < 4; i++)
        view.setUint32(i * 4, words[i]);
}

function check(words) {
    fill(words);
    for (const [target, convert, storeWords] of targets) {
        storeWords(view, target, 0);
        for (let i = 0; i < 4; i++)
            shouldBe(target[i], convert(words[i]));
    }

    let expectedXor = 0;
    for (let i = 0; i < 4; i++)
        expectedXor ^= byteSwap32(words[i]);
    shouldBe(xorWords(view, 0), expectedXor);
    shouldBe(orZero(view, 0), words[0] | 0);
}

const small = [0, 1, 2, 256];
const large = [0xdeadbeef, 0x80000000, 0xffffffff, 0x7fffffff];

for (let i = 0; i < testLoopCount; i++)
    check(small);
for (let i = 0; i < testLoopCount; i++)
    check(i & 1 ? large : small);

// Without LLInt inline caches, DataView.prototype.getUint32 is not linked for DFG inlining and compiles as a host call.
const options = jscOptions();
if (options.useJIT && options.useBaselineJIT && options.useDFGJIT && options.useLLIntICs && !options.useExecutableAllocationFuzz) {
    for (const [, , storeWords] of targets)
        shouldBe(numberOfDFGCompiles(storeWords) <= 1, true);
    shouldBe(numberOfDFGCompiles(xorWords) <= 1, true);
    shouldBe(numberOfDFGCompiles(orZero) <= 1, true);
}
