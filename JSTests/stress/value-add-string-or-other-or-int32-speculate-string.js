function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error('bad value: ' + actual + ' expected: ' + expected);
}

function addStringOrOther(doAdd, a, b) {
    if (doAdd)
        return a + b;
    return 0;
}
noInline(addStringOrOther);

function addStringOrInt32(doAdd, a, b) {
    if (doAdd)
        return a + b;
    return 0;
}
noInline(addStringOrInt32);

function addMixed(doAdd, a, b) {
    if (doAdd)
        return a + b;
    return 0;
}
noInline(addMixed);

var lefts = ['a', 'b'];
var rights = ['c', 'd'];
var sums = ['ac', 'bc', 'ad', 'bd'];
var others = [null, undefined];
for (var i = 0; i < testLoopCount; ++i) {
    var a = lefts[i & 1];
    var b = rights[(i >> 1) & 1];
    var expected = sums[i & 3];
    shouldBe(addStringOrOther(true, a, b), expected);
    shouldBe(addStringOrOther(false, others[i & 1], others[(i >> 1) & 1]), 0);
    shouldBe(addStringOrInt32(true, a, b), expected);
    shouldBe(addStringOrInt32(false, i, i + 1), 0);
    shouldBe(addMixed(true, a, b), expected);
    shouldBe(addMixed(false, null, i), 0);
}

shouldBe(addStringOrOther(true, 's', null), 'snull');
shouldBe(addStringOrOther(true, 's', undefined), 'sundefined');
shouldBe(addStringOrOther(true, null, null), 0);
shouldBe(addStringOrOther(true, undefined, 's'), 'undefineds');
shouldBe(addStringOrOther(true, 's', 3), 's3');
shouldBe(addStringOrInt32(true, 1, 2), 3);
shouldBe(addStringOrInt32(true, 's', 2), 's2');
shouldBe(addStringOrInt32(true, 1, 's'), '1s');
shouldBe(addMixed(true, null, 'y'), 'nully');
shouldBe(addMixed(true, null, 2), 2);
shouldBe(addMixed(true, 's', 2), 's2');

var mixedLefts = ['a', null, 'b', 3];
var mixedRights = ['c', 'd', null, 4];
var mixedSums = ['ac', 'nulld', 'bnull', 7];
for (var i = 0; i < testLoopCount; ++i)
    shouldBe(addMixed(true, mixedLefts[i & 3], mixedRights[i & 3]), mixedSums[i & 3]);
