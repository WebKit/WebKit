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

function sloppySetLastIndex(regExp, value) { regExp.lastIndex = value; }
noInline(sloppySetLastIndex);

function strictSetLastIndex(regExp, value) {
    'use strict';
    regExp.lastIndex = value;
}
noInline(strictSetLastIndex);

function getLastIndex(regExp) { return regExp.lastIndex; }
noInline(getLastIndex);

function setLength(array, value) { array.length = value; }
noInline(setLength);

function getLength(array) { return array.length; }
noInline(getLength);

for (let i = 0; i < testLoopCount; ++i) {
    const writable = /a/g;
    sloppySetLastIndex(writable, i);
    shouldBe(getLastIndex(writable), i);
    strictSetLastIndex(writable, i + 1);
    shouldBe(getLastIndex(writable), i + 1);

    const frozen = /a/g;
    frozen.lastIndex = 3;
    Object.defineProperty(frozen, 'lastIndex', { writable: false });
    sloppySetLastIndex(frozen, i);
    shouldBe(getLastIndex(frozen), 3);
    shouldThrowTypeError(() => strictSetLastIndex(frozen, i));
    shouldBe(getLastIndex(frozen), 3);

    const doubles = [1.5, 2.5, 3.5, 4.5, 5.5];
    setLength(doubles, 2);
    shouldBe(getLength(doubles), 2);
    shouldBe(doubles[1], 2.5);
    shouldBe(doubles[2], undefined);
    shouldBe(2 in doubles, false);
    setLength(doubles, 4);
    shouldBe(getLength(doubles), 4);
    shouldBe(doubles[3], undefined);
}
