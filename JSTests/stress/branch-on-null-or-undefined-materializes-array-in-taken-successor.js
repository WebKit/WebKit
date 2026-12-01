function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function pack(value, escape) {
    if (value) {
        var a = new Array(1);
        a[0] = value;
        if (escape)
            return a;
    }
    return null;
}

for (let i = 0; i < 2e3; ++i)
    shouldBe(pack({}, true).length, 1);

function test(c, e) {
    return pack(c ? null : undefined, e);
}
noInline(test);

for (let i = 0; i < testLoopCount; ++i)
    shouldBe(test(i & 1, (i & 2) !== 0), null);
