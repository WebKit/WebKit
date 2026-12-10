function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("expected " + expected + " but got " + actual);
}

function atom(string) {
    return Object.keys({ [string]: 1 })[0];
}

function test(array, search, fromIndex) {
    return array.includes(search, fromIndex);
}
noInline(test);

let left = "ke";
let rope = left + "y1" + "-long-enough-to-be-a-rope";
let arrays = [
    [],
    [atom("key0"), atom("key1"), atom("key2")],
    [atom("key0"), , atom("key1"), undefined, null, 1, 1.5, {}, Symbol("key1")],
    [rope, "key0", left + "y2"],
    ["あ", atom("あい"), "a"],
    [1, 2, 3],
    [1.5, NaN, , 3],
    [, , ,],
];
let searches = [atom("key0"), atom("key1"), "key" + "2", left + "y1-long-enough-to-be-a-rope", "あ", "a", "", "1", "undefined", "missing"];

function expected(array, search, fromIndex) {
    for (let i = fromIndex < 0 ? Math.max(array.length + fromIndex, 0) : fromIndex; i < array.length; ++i) {
        if (array[i] === search)
            return true;
    }
    return false;
}

for (let i = 0; i < testLoopCount / 1000; ++i) {
    for (let array of arrays) {
        for (let search of searches) {
            for (let fromIndex of [0, 1, -1, -100, 100])
                shouldBe(test(array, search, fromIndex), expected(array, search, fromIndex));
        }
    }
}

// Evaluating fromIndex can shrink the array.
for (let search of ["x", atom("gone")]) {
    let array = [search, search, search];
    shouldBe(array.includes(search, { valueOf() { array.length = 0; return 0; } }), false);
}

// Holes are looked up in the prototype chain.
{
    let array = [, "b"];
    Object.setPrototypeOf(array, { __proto__: Array.prototype, 0: "fromPrototype" });
    shouldBe(array.includes("fromPrototype"), true);
}

// An identical string matches without being resolved. This rope is too long to resolve.
{
    let rope = "";
    let part = "\u3042";
    for (let i = 0; i < 31; ++i) {
        rope += part;
        if (i < 30)
            part += part;
    }
    shouldBe([{}, rope].includes(rope), true);
}
