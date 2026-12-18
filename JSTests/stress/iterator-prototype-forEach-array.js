function shouldBe(a, b, testname) {
    if (a !== b)
        throw new Error(`${testname}: Expected ${b} but got ${a}`);
}

function shouldThrow(caseName, fn, expectedErrorCtor, expectedErrorMessage) {
    if (!caseName)
        throw new Error(`must specify test case name`);

    const expected = `${expectedErrorCtor.name}(${expectedErrorMessage})`;
    try {
        fn();
        throw new Error(`${caseName}: Expected to throw ${expected}, but succeeded`);
    } catch (e) {
        const actual = `${e.name}(${e.message})`;
        if (!(e instanceof expectedErrorCtor) || e.message !== expectedErrorMessage)
            throw new Error(`${caseName}: Expected ${expected} but got ${actual}`);
    }
}

class ExpectedError extends Error {
    constructor(...args) {
        super(...args);
        this.name = new.target.name;
    }
}

function test(arrayIterator, cb) {
    return Iterator.prototype.forEach.call(arrayIterator, cb);
}

// Basic values() iteration (Int32, Double, Contiguous)
{
    for (const [kind, array] of [["int32", [1, 2, 3, 4, 5]], ["double", [1.5, 2.5, 3.5]], ["contiguous", ["a", "b", "c"]]]) {
        let called = 0;
        const values = [];
        const indices = [];
        test(array.values(), (v, i) => {
            called++;
            values.push(v);
            indices.push(i);
        });
        shouldBe(called, array.length, `values ${kind} called`);
        shouldBe(values.join(","), array.join(","), `values ${kind} values`);
        shouldBe(indices.join(","), array.map((_, i) => i).join(","), `values ${kind} indices`);
    }
}

// keys() iteration
{
    const array = ["x", "y", "z"];
    const values = [];
    const indices = [];
    test(array.keys(), (v, i) => {
        values.push(v);
        indices.push(i);
    });
    shouldBe(values.join(","), "0,1,2", "keys values");
    shouldBe(indices.join(","), "0,1,2", "keys indices");
}

// entries() iteration
{
    const array = ["x", "y", "z"];
    const values = [];
    const indices = [];
    test(array.entries(), (v, i) => {
        values.push(`${v[0]}:${v[1]}`);
        indices.push(i);
    });
    shouldBe(values.join(","), "0:x,1:y,2:z", "entries values");
    shouldBe(indices.join(","), "0,1,2", "entries indices");
}

// Empty array
{
    let called = 0;
    test([].values(), () => { called++; });
    test([].keys(), () => { called++; });
    test([].entries(), () => { called++; });
    shouldBe(called, 0, "empty array called");
}

// Partially consumed and already exhausted iterator
{
    const array = [10, 20, 30, 40];
    const iter = array.values();
    shouldBe(iter.next().value, 10, "partially consumed first value");

    const values = [];
    const indices = [];
    test(iter, (v, i) => {
        values.push(v);
        indices.push(i);
    });
    shouldBe(values.join(","), "20,30,40", "partially consumed remaining values");
    shouldBe(indices.join(","), "0,1,2", "partially consumed indices");

    // Exhausted iterator should not invoke callback
    let called = 0;
    test(iter, () => { called++; });
    shouldBe(called, 0, "exhausted iterator called");
}

// Sparse array with holes
{
    const array = [1, , 3, , 5];
    const values = [];
    test(array.values(), (v) => { values.push(v); });
    shouldBe(values.length, 5, "sparse array length");
    shouldBe(values[0], 1, "sparse array[0]");
    shouldBe(values[1], undefined, "sparse array[1]");
    shouldBe(values[2], 3, "sparse array[2]");
    shouldBe(values[3], undefined, "sparse array[3]");
    shouldBe(values[4], 5, "sparse array[4]");
}

// Array with element getter (and throwing getter)
{
    const array = [1, 2, 3];
    let getterCalls = 0;
    Object.defineProperty(array, 1, {
        get() {
            getterCalls++;
            return 20;
        }
    });
    const values = [];
    test(array.values(), (v) => { values.push(v); });
    shouldBe(getterCalls, 1, "getter calls");
    shouldBe(values.join(","), "1,20,3", "getter values");

    const throwingArray = [1, 2, 3];
    Object.defineProperty(throwingArray, 1, {
        get() {
            throw new ExpectedError("getter error");
        }
    });
    const seen = [];
    shouldThrow("throwing getter", () => {
        test(throwingArray.values(), (v) => { seen.push(v); });
    }, ExpectedError, "getter error");
    shouldBe(seen.join(","), "1", "throwing getter seen");
}

// Array mutated during iteration (push and shrink)
{
    const growing = [1, 2];
    const seenGrowing = [];
    test(growing.values(), (v) => {
        seenGrowing.push(v);
        if (v === 2)
            growing.push(3);
    });
    shouldBe(seenGrowing.join(","), "1,2,3", "growing array seen");

    const shrinking = [1, 2, 3, 4];
    const seenShrinking = [];
    test(shrinking.values(), (v) => {
        seenShrinking.push(v);
        if (v === 2)
            shrinking.length = 2;
    });
    shouldBe(seenShrinking.join(","), "1,2", "shrinking array seen");
}

// Derived Array subclass
{
    class DerivedArray extends Array {}
    const derived = new DerivedArray(1, 2, 3);
    const values = [];
    test(derived.values(), (v) => { values.push(v); });
    shouldBe(values.join(","), "1,2,3", "derived array values");
}

// Non-JSArray iteratedObject (falls back from isJSArray guard)
{
    const arrayLike = { length: 3, 0: "a", 1: "b", 2: "c" };
    const values = [];
    test(Array.prototype.values.call(arrayLike), (v) => { values.push(v); });
    shouldBe(values.join(","), "a,b,c", "array-like values");

    const typed = new Uint8Array([10, 20, 30]);
    const typedValues = [];
    test(typed.values(), (v) => { typedValues.push(v); });
    shouldBe(typedValues.join(","), "10,20,30", "typed array values");

    const strValues = [];
    test(Array.prototype.values.call("xyz"), (v) => { strValues.push(v); });
    shouldBe(strValues.join(","), "x,y,z", "string values");
}

// Non-JS (bound) callback to cover the non-CachedCall path
{
    const array = [1, 2, 3];
    const seen = [];
    const cb = function (v, i) {
        seen.push(`${this.prefix}${i}:${v}`);
    }.bind({ prefix: "#" });
    test(array.values(), cb);
    shouldBe(seen.join(","), "#0:1,#1:2,#2:3", "bound callback seen");
}

// Custom own "next" property and custom prototype on JSArrayIterator (must bypass fast path)
{
    const iter = [1, 2, 3].values();
    let count = 0;
    iter.next = () => {
        if (count++ >= 2)
            return { value: undefined, done: true };
        return { value: count * 100, done: false };
    };
    const values = [];
    test(iter, (v) => { values.push(v); });
    shouldBe(values.join(","), "100,200", "own next values");
}

{
    const iter = [1, 2, 3].values();
    let count = 0;
    const customProto = Object.create(Object.getPrototypeOf(iter));
    customProto.next = () => {
        if (count++ >= 2)
            return { value: undefined, done: true };
        return { value: count * 10, done: false };
    };
    Object.setPrototypeOf(iter, customProto);
    const values = [];
    test(iter, (v) => { values.push(v); });
    shouldBe(values.join(","), "10,20", "custom prototype values");
}

// Repeat to exercise JIT tiers
for (let i = 0; i < 1e3; ++i) {
    const arr = [i, i + 1, i + 2];
    let sum = 0;
    test(arr.values(), (v) => { sum += v; });
    shouldBe(sum, 3 * i + 3, `JIT loop ${i}`);
}
