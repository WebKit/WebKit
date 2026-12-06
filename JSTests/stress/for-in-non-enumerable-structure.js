function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function readTrailing(object) {
    let sum = 0;
    for (let key in object)
        sum += object[key];
    return sum;
}
noInline(readTrailing);

function writeTrailingWritable(object, value) {
    for (let key in object)
        object[key] = value;
}
noInline(writeTrailingWritable);

function readArrayOnlyNonEnum(array) {
    let sum = 0;
    for (let key in array)
        sum += array[key];
    return sum;
}
noInline(readArrayOnlyNonEnum);

function readArrayNamedThenNonEnum(array) {
    let sum = 0;
    for (let key in array)
        sum += array[key];
    return sum;
}
noInline(readArrayNamedThenNonEnum);

function readTrailingNonEnumAccessor(object) {
    let sum = 0;
    for (let key in object)
        sum += object[key];
    return sum;
}
noInline(readTrailingNonEnumAccessor);

function writeTrailingNonEnumAccessor(object, value) {
    for (let key in object)
        object[key] = value;
}
noInline(writeTrailingNonEnumAccessor);

function keysAndValues(object) {
    let result = "";
    for (let key in object)
        result += key + "=" + object[key] + ",";
    return result;
}
noInline(keysAndValues);

function ownKeys(object) {
    let result = "";
    for (let key in object) {
        if (object.hasOwnProperty(key))
            result += key + ",";
    }
    return result;
}
noInline(ownKeys);

function inKeys(object) {
    let count = 0;
    for (let key in object) {
        if (key in object)
            ++count;
    }
    return count;
}
noInline(inKeys);

function writeAllSloppy(object, value) {
    for (let key in object)
        object[key] = value;
}
noInline(writeAllSloppy);

function writeAllStrict(object, value) {
    "use strict";
    for (let key in object)
        object[key] = value;
}
noInline(writeAllStrict);

function makeTrailingNonEnumerable() {
    let object = { a: 1, b: 2, c: 3 };
    Object.defineProperty(object, "__id", { value: 42 });
    return object;
}

function makeTrailingWritableNonEnumerable() {
    let object = { a: 1, b: 2, c: 3 };
    Object.defineProperty(object, "__id", { value: 42, writable: true });
    return object;
}

function makeLeadingNonEnumerable() {
    let object = {};
    Object.defineProperty(object, "hidden", { value: 0, writable: true });
    object.a = 1;
    object.b = 2;
    return object;
}

function makeMiddleNonEnumerable() {
    let object = { a: 1 };
    Object.defineProperty(object, "hidden", { value: 0, writable: true, configurable: true });
    object.b = 2;
    object.c = 3;
    return object;
}

function makeMiddleSymbol() {
    let object = { a: 1 };
    object[Symbol("s")] = 0;
    object.b = 2;
    return object;
}

function makeTrailingSymbol() {
    let object = { a: 1, b: 2 };
    object[Symbol("s")] = 0;
    return object;
}

function makeReusedDeletedOffset() {
    let object = { a: 1, b: 2, c: 3 };
    delete object.a;
    object.d = 4;
    return object;
}

function makeOutOfLine() {
    let object = {};
    for (let i = 0; i < 10; ++i)
        object["p" + i] = i;
    Object.defineProperty(object, "__id", { value: 42, writable: true });
    return object;
}

function makeArrayOnlyNonEnum() {
    let array = [10, 20, 30];
    Object.defineProperty(array, "__id", { value: 42 });
    return array;
}

function makeArrayNamedThenNonEnum() {
    let array = [10, 20, 30];
    array.x = 40;
    Object.defineProperty(array, "__id", { value: 42, writable: true });
    return array;
}

function makeArrayNonEnumThenNamed() {
    let array = [10, 20, 30];
    Object.defineProperty(array, "__id", { value: 42 });
    array.x = 40;
    return array;
}

function makeHoleyArrayWithNonEnum() {
    let array = [10, , 30];
    Object.defineProperty(array, "__id", { value: 42 });
    array.x = 40;
    return array;
}

function makePlainDenseIndexed() {
    let object = { 0: 10, 1: 20, a: 30, b: 40 };
    Object.defineProperty(object, "__id", { value: 42, writable: true });
    return object;
}

const sharedProto = { inherited: 9 };

function makeWithProtoMiddleNonEnum() {
    let object = Object.create(sharedProto);
    object.a = 1;
    Object.defineProperty(object, "__id", { value: 42 });
    object.b = 2;
    return object;
}

function makeWithProtoTrailingNonEnum() {
    let object = Object.create(sharedProto);
    object.a = 1;
    object.b = 2;
    Object.defineProperty(object, "__id", { value: 42, writable: true });
    return object;
}

function makeEnumAccessorWithTrailingNonEnum() {
    let object = { a: 1 };
    Object.defineProperty(object, "g", {
        get() { return this._g; },
        set(v) { this._g = v; },
        enumerable: true,
    });
    Object.defineProperty(object, "_g", { value: 10, writable: true, enumerable: false });
    Object.defineProperty(object, "__id", { value: 42, writable: true, enumerable: false });
    return object;
}

function makeTrailingNonEnumAccessor() {
    let object = { a: 1, b: 2, c: 3 };
    Object.defineProperty(object, "hiddenAccessor", {
        get() { throw new Error("unexpected getter call"); },
        set() { throw new Error("unexpected setter call"); },
        enumerable: false,
    });
    return object;
}

function makeEnumReadOnlyWithTrailingNonEnum() {
    let object = { a: 1, b: 2 };
    Object.defineProperty(object, "r", { value: 3, enumerable: true, writable: false });
    Object.defineProperty(object, "__id", { value: 42, writable: true, enumerable: false });
    return object;
}

let outOfLineExpected = "";
let outOfLineOwnExpected = "";
for (let i = 0; i < 10; ++i) {
    outOfLineExpected += "p" + i + "=" + i + ",";
    outOfLineOwnExpected += "p" + i + ",";
}

const trailingReadObj = makeTrailingNonEnumerable();
const trailingWritableObj = makeTrailingWritableNonEnumerable();
const arrayOnlyNonEnumObj = makeArrayOnlyNonEnum();
const arrayNamedThenNonEnumObj = makeArrayNamedThenNonEnum();
const trailingNonEnumAccessorReadObj = makeTrailingNonEnumAccessor();
const trailingNonEnumAccessorWriteObj = makeTrailingNonEnumAccessor();
const enumAccessorWriteObj = makeEnumAccessorWithTrailingNonEnum();
const enumReadOnlyWriteObj = makeEnumReadOnlyWithTrailingNonEnum();
const plainDenseIndexedWriteObj = makePlainDenseIndexed();
const arrayNamedThenNonEnumWriteObj = makeArrayNamedThenNonEnum();

const readCases = [
    [trailingReadObj, "a=1,b=2,c=3,", "a,b,c,", 3],
    [makeLeadingNonEnumerable(), "a=1,b=2,", "a,b,", 2],
    [makeMiddleNonEnumerable(), "a=1,b=2,c=3,", "a,b,c,", 3],
    [makeMiddleSymbol(), "a=1,b=2,", "a,b,", 2],
    [makeTrailingSymbol(), "a=1,b=2,", "a,b,", 2],
    [makeReusedDeletedOffset(), "b=2,c=3,d=4,", "b,c,d,", 3],
    [makeOutOfLine(), outOfLineExpected, outOfLineOwnExpected, 10],
    [arrayOnlyNonEnumObj, "0=10,1=20,2=30,", "0,1,2,", 3],
    [arrayNamedThenNonEnumObj, "0=10,1=20,2=30,x=40,", "0,1,2,x,", 4],
    [makeArrayNonEnumThenNamed(), "0=10,1=20,2=30,x=40,", "0,1,2,x,", 4],
    [makeHoleyArrayWithNonEnum(), "0=10,2=30,x=40,", "0,2,x,", 3],
    [makePlainDenseIndexed(), "0=10,1=20,a=30,b=40,", "0,1,a,b,", 4],
    [makeWithProtoMiddleNonEnum(), "a=1,b=2,inherited=9,", "a,b,", 3],
    [makeWithProtoTrailingNonEnum(), "a=1,b=2,inherited=9,", "a,b,", 3],
    [makeEnumAccessorWithTrailingNonEnum(), "a=1,g=10,", "a,g,", 2],
    [trailingNonEnumAccessorReadObj, "a=1,b=2,c=3,", "a,b,c,", 3],
    [makeEnumReadOnlyWithTrailingNonEnum(), "a=1,b=2,r=3,", "a,b,r,", 3],
];

const loopCount = Math.max(testLoopCount, readCases.length);
for (let i = 0; i < loopCount; ++i) {
    shouldBe(readTrailing(trailingReadObj), 6);
    writeTrailingWritable(trailingWritableObj, i);
    shouldBe(trailingWritableObj.a, i);
    shouldBe(trailingWritableObj.b, i);
    shouldBe(trailingWritableObj.c, i);
    shouldBe(trailingWritableObj.__id, 42);

    shouldBe(readArrayOnlyNonEnum(arrayOnlyNonEnumObj), 60);
    shouldBe(readArrayNamedThenNonEnum(arrayNamedThenNonEnumObj), 100);

    shouldBe(readTrailingNonEnumAccessor(trailingNonEnumAccessorReadObj), 6);
    writeTrailingNonEnumAccessor(trailingNonEnumAccessorWriteObj, i);
    shouldBe(trailingNonEnumAccessorWriteObj.a, i);
    shouldBe(trailingNonEnumAccessorWriteObj.b, i);
    shouldBe(trailingNonEnumAccessorWriteObj.c, i);

    writeAllSloppy(enumAccessorWriteObj, i);
    shouldBe(enumAccessorWriteObj.a, i);
    shouldBe(enumAccessorWriteObj._g, i);
    shouldBe(enumAccessorWriteObj.__id, 42);

    writeAllSloppy(enumReadOnlyWriteObj, i);
    shouldBe(enumReadOnlyWriteObj.a, i);
    shouldBe(enumReadOnlyWriteObj.b, i);
    shouldBe(enumReadOnlyWriteObj.r, 3);
    shouldBe(enumReadOnlyWriteObj.__id, 42);

    writeAllSloppy(plainDenseIndexedWriteObj, i);
    shouldBe(plainDenseIndexedWriteObj[0], i);
    shouldBe(plainDenseIndexedWriteObj[1], i);
    shouldBe(plainDenseIndexedWriteObj.a, i);
    shouldBe(plainDenseIndexedWriteObj.b, i);
    shouldBe(plainDenseIndexedWriteObj.__id, 42);

    writeAllSloppy(arrayNamedThenNonEnumWriteObj, i);
    shouldBe(arrayNamedThenNonEnumWriteObj[0], i);
    shouldBe(arrayNamedThenNonEnumWriteObj[1], i);
    shouldBe(arrayNamedThenNonEnumWriteObj[2], i);
    shouldBe(arrayNamedThenNonEnumWriteObj.x, i);
    shouldBe(arrayNamedThenNonEnumWriteObj.__id, 42);

    const [object, expected, expectedOwn, expectedIn] = readCases[i % readCases.length];
    shouldBe(keysAndValues(object), expected);
    shouldBe(ownKeys(object), expectedOwn);
    shouldBe(inKeys(object), expectedIn);
}

const mutationLoopCount = Math.min(testLoopCount, 500);
for (let i = 0; i < mutationLoopCount; ++i) {
    let threw = false;
    try {
        writeAllStrict(enumReadOnlyWriteObj, i);
    } catch (e) {
        threw = e instanceof TypeError;
    }
    shouldBe(threw, true);
    shouldBe(enumReadOnlyWriteObj.r, 3);

    let object = makeTrailingNonEnumerable();
    let seen = "";
    for (let key in object) {
        seen += key + ",";
        if (key === "a")
            delete object.b;
    }
    shouldBe(seen, "a,c,");

    object = makeTrailingNonEnumerable();
    seen = "";
    for (let key in object) {
        seen += key + "=" + object[key] + ",";
        if (key === "a")
            Object.defineProperty(object, "b", { enumerable: false });
    }
    shouldBe(seen, "a=1,c=3,");

    object = makeMiddleNonEnumerable();
    seen = "";
    for (let key in object) {
        seen += key + "=" + object[key] + ",";
        if (key === "a")
            Object.defineProperty(object, "hidden", { enumerable: true });
    }
    shouldBe(seen, "a=1,b=2,c=3,");
}
