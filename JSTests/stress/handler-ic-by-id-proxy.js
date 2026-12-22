function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${String(actual)}, expected: ${String(expected)}`);
}

function shouldThrowTypeError(fn) {
    let threw = false;
    try {
        fn();
    } catch (e) {
        threw = e instanceof TypeError;
    }
    if (!threw)
        throw new Error("Expected TypeError");
}

let lastSetTarget, lastSetProp, lastSetValue, lastSetReceiver;
let lastGetReceiver;
let allowSet = true;

const target = { foo: 10, bar: 20 };
const proxy = new Proxy(target, {
    has(t, prop) {
        return prop === "foo" || prop in t;
    },
    get(t, prop, receiver) {
        lastGetReceiver = receiver;
        return t[prop];
    },
    set(t, prop, value, receiver) {
        lastSetTarget = t;
        lastSetProp = prop;
        lastSetValue = value;
        lastSetReceiver = receiver;
        if (!allowSet)
            return false;
        t[prop] = value;
        return true;
    },
});

function hasFoo(o) { return "foo" in o; }
function hasMissing(o) { return "missing" in o; }
function strictStore(o, v) { "use strict"; o.foo = v; }
function sloppyStore(o, v) { o.foo = v; }
noInline(hasFoo);
noInline(hasMissing);
noInline(strictStore);
noInline(sloppyStore);

class Derived {
    getSuperFoo() { return super.foo; }
}
Object.setPrototypeOf(Derived.prototype, proxy);
noInline(Derived.prototype.getSuperFoo);

const derived = new Derived;
const plain = { foo: 1 };

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(hasFoo(proxy), true);
    shouldBe(hasMissing(proxy), false);
    shouldBe(hasFoo(plain), true);

    strictStore(proxy, i);
    shouldBe(target.foo, i);
    shouldBe(lastSetTarget, target);
    shouldBe(lastSetProp, "foo");
    shouldBe(lastSetValue, i);
    shouldBe(lastSetReceiver, proxy);
    strictStore(plain, i);
    shouldBe(plain.foo, i);

    sloppyStore(proxy, i + 1);
    shouldBe(target.foo, i + 1);
    sloppyStore(plain, i + 1);
    shouldBe(plain.foo, i + 1);

    shouldBe(derived.getSuperFoo(), i + 1);
    shouldBe(lastGetReceiver, derived);
}

allowSet = false;
for (let i = 0; i < 100; ++i) {
    shouldThrowTypeError(() => strictStore(proxy, 999));
    sloppyStore(proxy, 999);
    shouldBe(lastSetValue, 999);
}
