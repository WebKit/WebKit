function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`expected ${String(expected)} but got ${String(actual)}`);
}

function shouldThrow(func, expected) {
    let error;
    try {
        func();
    } catch (e) {
        error = e;
    }
    shouldBe(String(error), expected);
}

function defineGetter(get) {
    const key = Symbol();
    Object.defineProperty(Object.prototype, key, { get });
    return key;
}

function returnThis() {
    "use strict";
    return this;
}

const missing = Symbol();
const receiver = defineGetter(returnThis);
const throws = defineGetter(() => { throw new Error("getter"); });

function get(base, key) {
    return base[key];
}
noInline(get);

const home = {
    get(key) {
        "use strict";
        return super[key];
    }
};
noInline(home.get);

const nullHome = {
    __proto__: null,
    get(key) {
        return super[key];
    }
};
noInline(nullHome.get);

const proxy = new Proxy({}, { get(target, key) { return key; } });
const bases = [1, 1.5, true, "string", 1n, Symbol(), {}, [0]];

function test(base) {
    shouldBe(get(base, missing), undefined);
    shouldBe(get(base, receiver), base);
    // Fresh Symbols make the inline cache give up.
    shouldBe(home.get.call(base, Symbol()), undefined);
    shouldBe(home.get.call(base, receiver), base);
}
noInline(test);

function testUncommonCases() {
    const uncachedReceiver = defineGetter(returnThis);
    for (const base of bases) {
        shouldBe(get(base, uncachedReceiver), base);
        shouldBe(home.get.call(base, uncachedReceiver), base);
        // A Symbol must not be confused with its description.
        shouldBe(get(base, Symbol("0")), undefined);
        shouldBe(get(base, Symbol("length")), undefined);
        shouldThrow(() => get(base, throws), "Error: getter");
        shouldThrow(() => home.get.call(base, throws), "Error: getter");
    }
    shouldBe(get("string", Symbol.iterator), String.prototype[Symbol.iterator]);
    for (const key of [Symbol(), Symbol.for("registered"), Symbol.iterator])
        shouldBe(get(proxy, key), key);
    shouldThrow(() => get(null, missing), "TypeError: null is not an object (evaluating 'base[key]')");
    shouldThrow(() => get(undefined, missing), "TypeError: undefined is not an object (evaluating 'base[key]')");
    shouldThrow(() => nullHome.get(missing), "TypeError: null is not an object (evaluating 'super[key]')");
}

testUncommonCases();
for (let i = 0; i < testLoopCount; ++i)
    test(bases[i % bases.length]);
testUncommonCases();
