function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

const strings = ["Cocoa", "Matcha"];

{
    function test(object, argument) {
        const before = object.value;
        /oa/.test(argument);
        return object.value - before;
    }
    noInline(test);

    const object = { value: 0 };
    const increment = { toString() { object.value++; return "Cocoa"; } };
    const reshape = { toString() { delete object.value; return "Cocoa"; } };
    Object.setPrototypeOf(object, { value: -1 });
    for (let i = 0; i < testLoopCount; ++i)
        shouldBe(test(object, i & 1 ? increment : "Cocoa"), i & 1);
    object.value = 0;
    shouldBe(test(object, reshape), -1);
}

{
    function test(string, lastIndex) {
        const regExp = /oa/;
        regExp.lastIndex = lastIndex;
        return regExp.test(string);
    }
    noInline(test);

    for (let i = 0; i < testLoopCount; ++i)
        shouldBe(test(strings[i & 1], i), !(i & 1));

    let calls = 0;
    shouldBe(test("\u3042oa", { valueOf() { return ++calls; } }), true);
    shouldBe(calls, 1);
}

// This has to come last because compile() disables the inlining for the whole realm.
{
    let current;
    function test(argument) {
        const regExp = /oa/;
        current = regExp;
        return regExp.test(argument);
    }
    noInline(test);

    let calls = 0;
    const lastIndex = { valueOf() { return ++calls; } };
    const replaceLastIndex = { toString() { current.lastIndex = lastIndex; return "Cocoa"; } };
    for (let i = 0; i < testLoopCount; ++i) {
        calls = 0;
        shouldBe(test(i & 1 ? replaceLastIndex : "Cocoa"), true);
        shouldBe(calls, i & 1);
    }
    shouldBe(test({ toString() { current.compile("cha"); return "Matcha"; } }), true);
}
