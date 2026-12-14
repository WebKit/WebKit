const strings = ["x0", "x1", "x2", "x3"];

function appendInt32(array, count) {
    for (let i = 0; i < count; ++i)
        array[i] = i;
    return array;
}
noInline(appendInt32);

function appendDouble(array, count) {
    for (let i = 0; i < count; ++i)
        array[i] = 0.5 + i;
    return array;
}
noInline(appendDouble);

function appendContiguous(array, count) {
    for (let i = 0; i < count; ++i)
        array[i] = strings[i & 3];
    return array;
}
noInline(appendContiguous);

function check(array, count, expected, fullCheck) {
    if (array.length !== count)
        throw new Error("bad length: " + array.length + " expected: " + count);
    if (fullCheck) {
        for (let i = 0; i < count; ++i) {
            if (array[i] !== expected(i))
                throw new Error("bad element " + i + ": " + array[i]);
        }
        for (let i = count; i < count + 70; ++i) {
            if (i in array || array[i] !== undefined)
                throw new Error("element past the end at " + i);
        }
    } else {
        if (array[count - 1] !== expected(count - 1))
            throw new Error("bad last element: " + array[count - 1]);
        if (count in array || array[count] !== undefined)
            throw new Error("element past the end at " + count);
    }
}

function expectedInt32(i) {
    return i;
}

function expectedDouble(i) {
    return 0.5 + i;
}

function expectedContiguous(i) {
    return strings[i & 3];
}

const counts = [60, 3, 44, 1, 52, 200];
for (let iteration = 0; iteration < testLoopCount; ++iteration) {
    const count = counts[iteration % counts.length];
    const fullCheck = iteration < 18 || !(iteration % 13);

    let int32Array = [0].slice(1);
    appendInt32(int32Array, count);
    check(int32Array, count, expectedInt32, fullCheck);
    int32Array.push(-1);
    if (int32Array.length !== count + 1 || int32Array[count] !== -1)
        throw new Error("bad int32 push after append");

    let doubleArray = [0.5].slice(1);
    appendDouble(doubleArray, count);
    check(doubleArray, count, expectedDouble, fullCheck);
    doubleArray.push(-1);
    if (doubleArray.length !== count + 1 || doubleArray[count] !== -1)
        throw new Error("bad double push after append");

    let contiguousArray = ["x"].slice(1);
    appendContiguous(contiguousArray, count);
    check(contiguousArray, count, expectedContiguous, fullCheck);
    contiguousArray.push(-1);
    if (contiguousArray.length !== count + 1 || contiguousArray[count] !== -1)
        throw new Error("bad contiguous push after append");
}
