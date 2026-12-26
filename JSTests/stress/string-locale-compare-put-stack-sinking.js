function assert(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function inspectInlinedArgs(expectedA, expectedB) {
    assert(cmp.arguments.length, 3);
    assert(cmp.arguments[0], expectedA);
    assert(cmp.arguments[1], expectedB);
    assert(cmp.arguments[2], true);
    assert(wrap.arguments.length, 3);
    assert(wrap.arguments[0], expectedA);
    assert(wrap.arguments[1], expectedB);
    assert(wrap.arguments[2], true);
}
noInline(inspectInlinedArgs);

function cmp(a, b, inspect) {
    let r = a.localeCompare(b);
    if (inspect)
        inspectInlinedArgs(a, b);
    return r;
}

function wrap(a, b, inspect) {
    return cmp(a, b, inspect);
}

function search(arr, key, readArgs, inspect) {
    let total = 0;
    for (let i = 0; i < arr.length; ++i) {
        let r = wrap(key, arr[i], inspect);
        if (r === 0)
            total += i + 1;
        else if (r < 0)
            total -= 1;
        else
            total += 1;
    }
    if (readArgs)
        return arguments[1].length + total;
    return total;
}
noInline(search);

function makeRope(prefix, suffix) {
    return prefix + String(suffix);
}
noInline(makeRope);

const arr = ["foo0", "foo12", "foo123", "foo456", "foo789", "foo999"];
for (let i = 0; i < testLoopCount; ++i) {
    let inspect = (i & 255) === 0;
    assert(search(arr, "foo123", false, inspect), 2);
    assert(search(arr, "foo0", false, false), -4);
}
assert(search(arr, "foo123", true, false), 8);
assert(search(arr, "foo123", true, true), 8);

const ropeArr1 = ["foo0", "foo12", makeRope("foo", 123), "foo456", "foo789", "foo999"];
assert(search(ropeArr1, makeRope("foo", 123), false, false), 2);
const ropeArr2 = ["foo0", "foo12", makeRope("foo", 123), "foo456", "foo789", "foo999"];
assert(search(ropeArr2, makeRope("foo", 123), true, true), 8);
