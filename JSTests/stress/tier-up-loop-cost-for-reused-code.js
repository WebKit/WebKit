function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

const source = `
function loop(n) {
    let acc = 0;
    for (let i = 0; i < n; ++i) {
        if (i & 1)
            acc += i;
        else
            acc ^= i;
        for (let j = 0; j < 3; ++j)
            acc = (acc + j) | 0;
    }
    return acc;
}
var result = 0;
for (let i = 0; i < ${testLoopCount}; ++i)
    result = loop(100);
`;

let expected;
for (let i = 0; i < 4; ++i) {
    const realm = runString(source);
    if (expected === undefined)
        expected = realm.result;
    shouldBe(realm.result, expected);
}
