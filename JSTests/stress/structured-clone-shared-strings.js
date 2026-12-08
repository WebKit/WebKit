function shouldBe(actual, expected)
{
    if (actual !== expected)
        throw new Error(`Expected ${String(expected)} but got ${String(actual)}`);
}

function makeStrings(i)
{
    return {
        latin1: "latin1-" + (i % 3),
        wide: "\u3042\u3044\u3046-" + (i % 3),
        empty: "",
        long: "x".repeat(10000) + (i % 2),
    };
}

// Duplicated strings round-trip and compare equal to the originals.
{
    let source = [];
    for (let i = 0; i < 50; ++i)
        source.push(makeStrings(i));
    let clone = structuredClone(source);
    shouldBe(clone.length, source.length);
    for (let i = 0; i < source.length; ++i) {
        for (let key of Object.keys(source[i]))
            shouldBe(clone[i][key], source[i][key]);
    }
}

// Property names, Map/Set entries, String objects, RegExp and Error messages all go through the string pool.
{
    let source = {
        "\u3042key": "value",
        plain: new String("boxed"),
        map: new Map([["k", "v"], ["k2", "v"]]),
        set: new Set(["a", "b", "a"]),
        regexp: /pattern/gi,
        error: new RangeError("message"),
        array: ["same", "same", "same"],
    };
    let clone = structuredClone(source);
    shouldBe(clone["\u3042key"], "value");
    shouldBe(clone.plain.valueOf(), "boxed");
    shouldBe(clone.map.get("k"), "v");
    shouldBe(clone.map.get("k2"), "v");
    shouldBe(clone.set.size, 2);
    shouldBe(clone.set.has("b"), true);
    shouldBe(clone.regexp.source, "pattern");
    shouldBe(clone.regexp.flags, "gi");
    shouldBe(clone.error instanceof RangeError, true);
    shouldBe(clone.error.message, "message");
    shouldBe(clone.array.join(), "same,same,same");
}

// The clone must not alias the original: mutating it leaves the source untouched.
{
    let source = { a: "abc" };
    let clone = structuredClone(source);
    clone.a += "d";
    shouldBe(source.a, "abc");
    shouldBe(clone.a, "abcd");
}

// Rope strings and substrings.
{
    let rope = "left-" + "right-".repeat(100);
    let sub = rope.substring(3, 50);
    let clone = structuredClone({ rope, sub });
    shouldBe(clone.rope, rope);
    shouldBe(clone.sub, sub);
}
