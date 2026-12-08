function check(actual, expected, what) {
    if (actual !== expected)
        throw new Error(what + ": expected " + String(expected) + " but got " + String(actual));
}

function checkThrows(fn, what) {
    let threw = false;
    try {
        fn();
    } catch (error) {
        threw = error instanceof TypeError;
    }
    if (!threw)
        throw new Error(what + ": expected a TypeError");
}

function makeArrays() {
    let withName = [1, 2];
    withName.name = "x";
    return {
        int32: Object.freeze([1, 2, 3]),
        double: Object.freeze([1.5, 2.5, 3.5]),
        contiguous: Object.freeze(["a", {}, null]),
        empty: Object.freeze([]),
        built: Object.freeze(Array.from({ length: 3 }, (_, i) => i * 2)),
        holes: Object.freeze([1, , 3]),
        withName: Object.freeze(withName),
    };
}

function read(array, index) {
    return array[index];
}
noInline(read);

function sloppyWrite(array, index, value) {
    array[index] = value;
}
noInline(sloppyWrite);

function strictWrite(array, index, value) {
    "use strict";
    array[index] = value;
}
noInline(strictWrite);

function sloppySetLength(array, length) {
    array.length = length;
}
noInline(sloppySetLength);

function checkFrozen(name, array, expected) {
    check(Object.isFrozen(array), true, name + " isFrozen");
    check(Object.isSealed(array), true, name + " isSealed");
    check(Object.isExtensible(array), false, name + " isExtensible");
    check(array.length, expected.length, name + " length");
    for (let i = 0; i < expected.length; ++i) {
        check(i in array, i in expected, name + " has " + i);
        check(array[i], expected[i], name + "[" + i + "]");
        if (i in expected) {
            let descriptor = Object.getOwnPropertyDescriptor(array, i);
            check(descriptor.writable, false, name + " writable " + i);
            check(descriptor.configurable, false, name + " configurable " + i);
            check(descriptor.enumerable, true, name + " enumerable " + i);
        }
    }
    check(Object.getOwnPropertyDescriptor(array, "length").writable, false, name + " length writable");
}

for (let iteration = 0; iteration < testLoopCount / 50; ++iteration) {
    let arrays = makeArrays();
    let expected = {
        int32: [1, 2, 3],
        double: [1.5, 2.5, 3.5],
        contiguous: ["a", arrays.contiguous[1], null],
        empty: [],
        built: [0, 2, 4],
        holes: [1, , 3],
        withName: [1, 2],
    };

    for (let name in arrays) {
        let array = arrays[name];
        let values = expected[name];

        for (let i = 0; i < values.length; ++i)
            check(read(array, i), values[i], name + " read " + i);
        check([...array].length, values.length, name + " spread length");
        check(array.slice().length, values.length, name + " slice length");
        check(array.indexOf(values[0]), values.length && (0 in values) ? 0 : -1, name + " indexOf");

        sloppyWrite(array, 0, 42);
        sloppyWrite(array, values.length + 5, 42);
        checkThrows(() => strictWrite(array, 0, 42), name + " strict write");
        checkThrows(() => strictWrite(array, values.length, 42), name + " strict append");
        sloppySetLength(array, 0);
        check(delete array[0], !(0 in values), name + " delete");
        checkThrows(() => array.push(1), name + " push");
        checkThrows(() => array.pop(), name + " pop");
        checkThrows(() => array.shift(), name + " shift");
        checkThrows(() => array.unshift(1), name + " unshift");
        checkThrows(() => array.splice(0, 1), name + " splice");
        if (values.length > 1) {
            checkThrows(() => array.reverse(), name + " reverse");
            checkThrows(() => array.sort(), name + " sort");
            checkThrows(() => array.copyWithin(0, 1), name + " copyWithin");
        }
        if (values.length)
            checkThrows(() => array.fill(0), name + " fill");
        checkThrows(() => Object.defineProperty(array, 0, { value: 42 }), name + " defineProperty");
        if (0 in values)
            Object.defineProperty(array, 0, { value: values[0] });
        check(Reflect.set(array, 0, 42), false, name + " Reflect.set");

        let copy = Array.from(array);
        copy[0] = 7;
        check(copy[0], 7, name + " copy is writable");

        checkFrozen(name, array, values);
    }
}

// The runtime rejects writes to a frozen array without touching its storage. Optimized code converts frozen
// arrays to ArrayStorage where it needs a writable shape, so keep these writes out of it.
function rejectWrites(array) {
    array[0] = 42;
    array[array.length + 5] = 42;
    array.length = 0;
    delete array[0];
    checkThrows(() => array.push(1), "push");
    checkThrows(() => array.pop(), "pop");
    checkThrows(() => array.shift(), "shift");
    checkThrows(() => array.unshift(1), "unshift");
    checkThrows(() => array.splice(0, 1), "splice");
    checkThrows(() => array.reverse(), "reverse");
    checkThrows(() => array.sort(), "sort");
    checkThrows(() => array.copyWithin(0, 1), "copyWithin");
    checkThrows(() => array.fill(0), "fill");
    checkThrows(() => Object.defineProperty(array, 0, { value: 42 }), "defineProperty");
    Object.defineProperty(array, 0, { value: array[0] });
}
noInline(rejectWrites);
noDFG(rejectWrites);

for (let iteration = 0; iteration < testLoopCount / 50; ++iteration) {
    for (let array of [Object.freeze([1, 2, 3]), Object.freeze([1.5, 2.5, 3.5]), Object.freeze(["a", {}, null])]) {
        let indexingMode = $vm.indexingMode(array);
        rejectWrites(array);
        check($vm.indexingMode(array), indexingMode, indexingMode + " after rejected writes");
    }
}

// Making a frozen array a prototype puts every array of the realm in a slower mode, so this comes last.
let arrays = makeArrays();
for (let name in arrays) {
    let indexingMode = $vm.indexingMode(arrays[name]);
    let child = Object.create(arrays[name]);
    sloppyWrite(child, 0, 42);
    check(Object.hasOwn(child, 0), !(0 in arrays[name]), name + " inherited read-only element");
    if (0 in arrays[name])
        checkThrows(() => strictWrite(child, 0, 42), name + " strict inherited read-only element");
    check($vm.indexingMode(arrays[name]), indexingMode, name + " prototype storage");
}
