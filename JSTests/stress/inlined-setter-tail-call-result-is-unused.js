//@ skip if not $jitTests
//@ $skipModes << :lockdown
//@ $skipModes << :enhanced_security
//@ defaultNoEagerRun("--useConcurrentJIT=0")

class Box {
    constructor(value) {
        this._value = value;
        this.writes = 0;
    }
    store(v) {
        this.writes++;
        this._value = v;
        return this;
    }
    storeNoInline(v) {
        this.writes++;
        this._value = v;
        return this;
    }
    set value(v) {
        return this.store(v);
    }
    set valueNoInline(v) {
        return this.storeNoInline(v);
    }
    set valueVarargs(v) {
        return this.store.apply(this, arguments);
    }
    set valueVarargsNoInline(v) {
        return this.storeNoInline.apply(this, arguments);
    }
    get value() {
        return this._value;
    }
}
noInline(Box.prototype.storeNoInline);

function setValue(box, v) {
    box.value = v;
}
noInline(setValue);
noOSRExitFuzzing(setValue);

function setIndexed(box, key, v) {
    box[key] = v;
}
noInline(setIndexed);
noOSRExitFuzzing(setIndexed);

function setValueNoInline(box, v) {
    box.valueNoInline = v;
}
noInline(setValueNoInline);
noOSRExitFuzzing(setValueNoInline);

function setValueVarargs(box, v) {
    box.valueVarargs = v;
}
noInline(setValueVarargs);
noOSRExitFuzzing(setValueVarargs);

function setValueVarargsNoInline(box, v) {
    box.valueVarargsNoInline = v;
}
noInline(setValueVarargsNoInline);
noOSRExitFuzzing(setValueVarargsNoInline);

function compareHelper(a, b) {
    return a - b;
}

function compareHelperNoInline(a, b) {
    return a - b;
}
noInline(compareHelperNoInline);

function compareTail(a, b) {
    "use strict";
    return compareHelper(a, b);
}

function compareTailNoInline(a, b) {
    "use strict";
    return compareHelperNoInline(a, b);
}

function sortArray(arr) {
    arr.sort(compareTail);
}
noInline(sortArray);
noOSRExitFuzzing(sortArray);

function sortArrayNoInline(arr) {
    arr.sort(compareTailNoInline);
}
noInline(sortArrayNoInline);
noOSRExitFuzzing(sortArrayNoInline);

function sortArrayTail(arr) {
    "use strict";
    return arr.sort(compareTail);
}
noInline(sortArrayTail);
noOSRExitFuzzing(sortArrayTail);

function resetArray(arr) {
    arr[0] = 4;
    arr[1] = 2;
    arr[2] = 3;
    arr[3] = 1;
}

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

let box = new Box(0);
let arr = [4, 2, 3, 1];
for (let i = 0; i < testLoopCount; ++i) {
    setValue(box, i);
    shouldBe(box.value, i);
    setIndexed(box, "value", i + 1);
    shouldBe(box.value, i + 1);
    setValueNoInline(box, i + 2);
    shouldBe(box.value, i + 2);
    setValueVarargs(box, i + 3);
    shouldBe(box.value, i + 3);
    setValueVarargsNoInline(box, i + 4);
    shouldBe(box.value, i + 4);

    resetArray(arr);
    sortArray(arr);
    shouldBe(arr[0], 1);
    shouldBe(arr[3], 4);

    resetArray(arr);
    sortArrayNoInline(arr);
    shouldBe(arr[0], 1);
    shouldBe(arr[3], 4);

    resetArray(arr);
    shouldBe(sortArrayTail(arr), arr);
    shouldBe(arr[0], 1);
    shouldBe(arr[3], 4);
}
shouldBe(box.writes, testLoopCount * 5);

for (let fn of [setValue, setIndexed, setValueNoInline, setValueVarargs, setValueVarargsNoInline, sortArray, sortArrayNoInline, sortArrayTail]) {
    if (numberOfDFGCompiles(fn) > 1)
        throw new Error(fn.name + " was compiled " + numberOfDFGCompiles(fn) + " times");
}
