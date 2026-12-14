function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function swapWithNext(array, i, takeNull) {
    var swap = null;
    if (!takeNull)
        swap = i + 1;
    if (swap !== null) {
        var tmp = array[i];
        array[i] = array[swap];
        array[swap] = tmp;
    }
    return swap;
}
noInline(swapWithNext);

function storeAt(array, index, value) {
    array[index] = value;
    return array[index];
}
noInline(storeAt);

var array = [];
for (var i = 0; i < 16; ++i)
    array.push({ i });

for (var n = 0; n < testLoopCount; ++n) {
    var i = n & 7;
    var before = array[i];
    shouldBe(swapWithNext(array, i, false), i + 1);
    shouldBe(array[i + 1], before);
    shouldBe(swapWithNext(array, i, true), null);
}

var holder = [1, 2, 3];
for (var n = 0; n < testLoopCount; ++n) {
    var index = (n % 100) === 99 ? ((n & 256) ? null : undefined) : n % 3;
    var value = { n };
    shouldBe(storeAt(holder, index, value), value);
    if (index === null)
        shouldBe(holder["null"], value);
    else if (index === undefined)
        shouldBe(holder["undefined"], value);
    else
        shouldBe(holder[index], value);
}
shouldBe(holder.length, 3);

function charAtOrNull(string, i, takeNull) {
    var index = null;
    if (!takeNull)
        index = i;
    return string[index];
}
noInline(charAtOrNull);

function typedArrayLoadOrNull(typedArray, i, takeNull) {
    var index = null;
    if (!takeNull)
        index = i;
    return typedArray[index];
}
noInline(typedArrayLoadOrNull);

function typedArrayStoreOrNull(typedArray, i, value, takeNull) {
    var index = null;
    if (!takeNull)
        index = i;
    typedArray[index] = value;
}
noInline(typedArrayStoreOrNull);

function loadMaybeOutOfBounds(array, i, takeNull) {
    var index = null;
    if (!takeNull)
        index = i;
    return array[index];
}
noInline(loadMaybeOutOfBounds);

function objectWithKey(i, takeNull) {
    var key = null;
    if (!takeNull)
        key = i;
    return { [key]: i };
}
noInline(objectWithKey);

var string = "abcdef";
var typedArray = new Float64Array(8);
var small = [10, 20, 30];
for (var n = 0; n < testLoopCount; ++n) {
    var takeNull = (n % 97) === 96;
    var i = n % 6;

    shouldBe(charAtOrNull(string, i, takeNull), takeNull ? undefined : string[i]);

    typedArrayStoreOrNull(typedArray, i, n, takeNull);
    if (takeNull)
        shouldBe(typedArray["null"], n);
    else
        shouldBe(typedArray[i], n);
    shouldBe(typedArrayLoadOrNull(typedArray, i, takeNull), n);

    var j = (n % 5) === 4 ? 100 : n % 3;
    shouldBe(loadMaybeOutOfBounds(small, j, takeNull), takeNull ? undefined : small[j]);

    var object = objectWithKey(i, takeNull);
    shouldBe(object[takeNull ? "null" : i], i);
}
shouldBe(typedArray.length, 8);
