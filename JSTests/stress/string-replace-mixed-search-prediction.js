function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

class CustomRegExp extends RegExp {
    [Symbol.replace]() { return "subclass"; }
}

function test(func) {
    noInline(func);
    for (let i = 0; i < testLoopCount; ++i)
        shouldBe(func("a1null", undefined), "x1null");

    shouldBe(func("a1null", Object.assign(/1/g, { exec: () => null })), "a1null");
    shouldBe(func("a1null", new CustomRegExp("1", "g")), "subclass");
    shouldBe(func("a1null", { [Symbol.replace]: () => 42 }), 42);
    shouldBe(func("a1null", null), "a1x");
    shouldBe(func("a1null", 1), "axnull");
    shouldBe(func("a1null", "1"), "axnull");
    shouldBe(func("a1null", /1/g), "axnull");
}
noDFG(test);

test((string, search = "a") => string.replace(search, "x"));
test((string, search = "a") => string.replaceAll(search, "x"));
test((string, search = /a/) => string.replace(search, "x"));
test((string, search = /a/g) => string.replaceAll(search, () => "x"));
