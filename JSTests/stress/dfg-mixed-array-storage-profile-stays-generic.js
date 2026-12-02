// The loops take their length as an argument because reading array.length is a separate access, with its own
// array profile, which this test does not cover.
function sum(array, length) {
    let result = 0;
    for (let i = 0; i < length; ++i)
        result += array[i] ?? 0;
    return result;
}
noInline(sum);

function fill(array, length, value) {
    for (let i = 0; i < length; ++i)
        array[i] = value;
}
noInline(fill);

function sumForOf(array) {
    let result = 0;
    for (let value of array)
        result += value ?? 0;
    return result;
}
noInline(sumForOf);

let prototypeWithGetter = [];
Object.defineProperty(prototypeWithGetter, 0, { get() { return 5; } });

function makeStorage() {
    let array = new Array(140).fill(2);
    array.shift();
    array.length = 4;
    return array;
}

let int32 = [1, 2, 3, 4];
let doubles = [0.5, 1.5, 2.5];
let contiguous = [1, 2, 3, null];
let undecided = new Array(4);
let storage = makeStorage();
let slowPut = [, 1, 1];
Object.setPrototypeOf(slowPut, prototypeWithGetter);

let iteratedInt32 = [1, 2, 3, 4];
let iteratedStorage = makeStorage();

function check(actual, expected, what) {
    if (actual !== expected)
        throw new Error(what + ": expected " + expected + " but got " + actual);
}

for (let i = 0; i < testLoopCount; ++i) {
    let value = 1 + (i & 1);
    fill(int32, 4, value);
    fill(doubles, 3, value + 0.5);
    fill(contiguous, 3, value);
    fill(storage, 4, value);

    check(sum(int32, 4), 4 * value, "sum(int32)");
    check(sum(doubles, 3), 3 * (value + 0.5), "sum(doubles)");
    check(sum(contiguous, 4), 3 * value, "sum(contiguous)");
    check(sum(undecided, 4), 0, "sum(undecided)");
    check(sum(storage, 4), 4 * value, "sum(storage)");
    check(sum(slowPut, 3), 7, "sum(slowPut)");

    check(sumForOf(iteratedInt32), 10, "sumForOf(iteratedInt32)");
    check(sumForOf(iteratedStorage), 8, "sumForOf(iteratedStorage)");
}

// When every array starts out as ArrayStorage (for example in Lockdown Mode), there is no conversion to observe.
let vectorArraysExist = !$vm.indexingMode([1, 2]).includes("ArrayStorage");
let unconverted = [["int32", int32], ["doubles", doubles], ["contiguous", contiguous], ["undecided", undecided]];
for (let [name, array] of vectorArraysExist ? unconverted : []) {
    if ($vm.indexingMode(array).includes("ArrayStorage"))
        throw new Error(name + " was converted to " + $vm.indexingMode(array));
}
