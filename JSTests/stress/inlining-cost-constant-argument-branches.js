function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

var array = [];
for (var i = 0; i < 64; ++i)
    array.push(i + 0.5);

function selectByStrictEquality(mode, x) {
    var result = 0;
    if (mode === 0) {
        for (var i = 0; i < x.length; ++i)
            result += x[i] * 2;
        for (var i = 0; i < x.length; ++i)
            result -= x[i] / 3;
        for (var i = 0; i < x.length; ++i)
            result += x[i] % 5;
        return result;
    }
    for (var i = 0; i < x.length; ++i)
        result += x[i];
    return result;
}

function selectByTruthiness(flag, x) {
    var result = 0;
    if (flag) {
        for (var i = 0; i < x.length; ++i)
            result += x[i] * x[i];
        for (var i = 0; i < x.length; ++i)
            result -= x[i] / 7;
        for (var i = 0; i < x.length; ++i)
            result += x[i] % 3;
        return result;
    }
    for (var i = 0; i < x.length; ++i)
        result -= x[i];
    return result;
}

function selectByMissingArgument(x, optional) {
    var result = 0;
    if (optional == null) {
        for (var i = 0; i < x.length; ++i)
            result += x[i];
        return result;
    }
    for (var i = 0; i < x.length; ++i)
        result += x[i] * optional;
    for (var i = 0; i < x.length; ++i)
        result -= x[i] / optional;
    for (var i = 0; i < x.length; ++i)
        result += x[i] % optional;
    return result;
}

function overwritesArgument(mode, x) {
    var result = 0;
    mode = x.length > 10 ? 0 : mode;
    if (mode === 1) {
        for (var i = 0; i < x.length; ++i)
            result -= x[i];
        return result;
    }
    for (var i = 0; i < x.length; ++i)
        result += x[i] * 2;
    for (var i = 0; i < x.length; ++i)
        result -= x[i] / 3;
    for (var i = 0; i < x.length; ++i)
        result += x[i] % 5;
    return result;
}

var sum = 0;
var sumOfSquares = 0;
for (var i = 0; i < array.length; ++i) {
    sum += array[i];
    sumOfSquares += array[i] * array[i];
}

var expectedStrict = selectByStrictEquality(0, array);
var expectedTruthy = selectByTruthiness(true, array);
var expectedOptional = selectByMissingArgument(array, 3);
var expectedOverwrite = overwritesArgument(1, array);

function test() {
    shouldBe(selectByStrictEquality(1, array), sum);
    shouldBe(selectByStrictEquality(0, array), expectedStrict);
    shouldBe(selectByTruthiness(0, array), -sum);
    shouldBe(selectByTruthiness(true, array), expectedTruthy);
    shouldBe(selectByMissingArgument(array), sum);
    shouldBe(selectByMissingArgument(array, null), sum);
    shouldBe(selectByMissingArgument(array, 3), expectedOptional);
    shouldBe(overwritesArgument(1, array), expectedOverwrite);
}
noInline(test);

for (var i = 0; i < testLoopCount; ++i)
    test();
