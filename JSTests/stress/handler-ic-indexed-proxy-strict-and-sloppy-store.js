function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error('bad value: ' + actual + ', expected: ' + expected);
}

function shouldThrowTypeError(func) {
    let error;
    try {
        func();
    } catch (e) {
        error = e;
    }
    if (!(error instanceof TypeError))
        throw new Error('not thrown TypeError: ' + error);
}

let setCount = 0;
const proxy = new Proxy([], {
    set(target, key, value) {
        ++setCount;
        return false;
    }
});

function sloppyStore(object, index, value) {
    object[index] = value;
}
noInline(sloppyStore);

function strictStore(object, index, value) {
    'use strict';
    object[index] = value;
}
noInline(strictStore);

function load(object, index) { return object[index]; }
noInline(load);

function has(object, index) { return index in object; }
noInline(has);

for (let i = 0; i < testLoopCount; ++i) {
    const index = i & 7;
    sloppyStore(proxy, index, i);
    shouldThrowTypeError(() => strictStore(proxy, index, i));
    shouldBe(load(proxy, index), undefined);
    shouldBe(has(proxy, index), false);
}
shouldBe(setCount, testLoopCount * 2);
