// Regression test for the JSArrayIterator fast path in forEachInIteratorProtocol.
// When the callback passed to Iterator.prototype.forEach throws, the iterator's
// "return" method (IteratorClose) must be invoked, including for JSArrayIterators
// with an own "return" property or a dynamically added "return" property.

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

// Array values iterator with own "return": callback throws -> return must be called.
{
    const array = ["a", "b", "c"];
    const iterator = array.values();
    let returnCalled = 0;
    let returnThisValue = null;
    iterator.return = function () {
        ++returnCalled;
        returnThisValue = this;
        return { done: true, value: undefined };
    };
    shouldThrow("values with own return", () => {
        iterator.forEach(() => { throw new ExpectedError("callback error"); });
    }, ExpectedError, "callback error");
    shouldBe(returnCalled, 1, "values with own return: returnCalled");
    shouldBe(returnThisValue, iterator, "values with own return: returnThisValue");
}

// Array keys iterator with own "return".
{
    const array = ["a", "b"];
    const iterator = array.keys();
    let returnCalled = 0;
    iterator.return = function () {
        ++returnCalled;
        return { done: true, value: undefined };
    };
    shouldThrow("keys with own return", () => {
        iterator.forEach(() => { throw new ExpectedError("callback error"); });
    }, ExpectedError, "callback error");
    shouldBe(returnCalled, 1, "keys with own return: returnCalled");
}

// Array entries iterator with own "return".
{
    const array = ["a", "b"];
    const iterator = array.entries();
    let returnCalled = 0;
    iterator.return = function () {
        ++returnCalled;
        return { done: true, value: undefined };
    };
    shouldThrow("entries with own return", () => {
        iterator.forEach(() => { throw new ExpectedError("callback error"); });
    }, ExpectedError, "callback error");
    shouldBe(returnCalled, 1, "entries with own return: returnCalled");
}

// The callback throws after consuming some elements: return is called once,
// and iteration stops at the throwing element.
{
    const array = [1, 2, 3];
    const iterator = array.values();
    let returnCalled = 0;
    iterator.return = function () {
        ++returnCalled;
        return { done: true, value: undefined };
    };
    const seen = [];
    shouldThrow("throw after consuming some elements", () => {
        iterator.forEach((value) => {
            seen.push(value);
            if (value === 2)
                throw new ExpectedError("stop");
        });
    }, ExpectedError, "stop");
    shouldBe(seen.join(","), "1,2", "throw after consuming some elements: seen");
    shouldBe(returnCalled, 1, "throw after consuming some elements: returnCalled");
}

// Fast path where own "return" is defined dynamically inside the callback before throwing.
{
    const array = [1, 2, 3];
    const iterator = array.values();
    let returnCalled = 0;
    const seen = [];
    shouldThrow("dynamic own return", () => {
        iterator.forEach((value) => {
            seen.push(value);
            if (value === 2) {
                iterator.return = function () {
                    ++returnCalled;
                    return { done: true, value: undefined };
                };
                throw new ExpectedError("dynamic return");
            }
        });
    }, ExpectedError, "dynamic return");
    shouldBe(seen.join(","), "1,2", "dynamic own return: seen");
    shouldBe(returnCalled, 1, "dynamic own return: returnCalled");
}

// When both the callback and "return" throw, the callback's exception wins.
{
    const array = [1, 2, 3];
    const iterator = array.values();
    let returnCalled = 0;
    iterator.return = function () {
        ++returnCalled;
        throw new Error("return error");
    };
    shouldThrow("callback and return both throw", () => {
        iterator.forEach(() => { throw new ExpectedError("callback error"); });
    }, ExpectedError, "callback error");
    shouldBe(returnCalled, 1, "callback and return both throw: returnCalled");
}

// "return" is not called when iteration completes normally.
{
    const array = ["a", "b"];
    const iterator = array.values();
    let returnCalled = 0;
    iterator.return = function () {
        ++returnCalled;
        return { done: true, value: undefined };
    };
    const seen = [];
    iterator.forEach((value) => { seen.push(value); });
    shouldBe(seen.join(","), "a,b", "normal completion: seen");
    shouldBe(returnCalled, 0, "normal completion: returnCalled");
}

// "return" is NOT called when an element getter throws during IteratorStepValue.
{
    const array = [1, 2, 3];
    Object.defineProperty(array, 1, {
        get() {
            throw new ExpectedError("getter error");
        }
    });
    const iterator = array.values();
    let returnCalled = 0;
    iterator.return = function () {
        ++returnCalled;
        return { done: true, value: undefined };
    };
    const seen = [];
    shouldThrow("throwing element getter", () => {
        iterator.forEach((value) => { seen.push(value); });
    }, ExpectedError, "getter error");
    shouldBe(seen.join(","), "1", "throwing element getter: seen");
    shouldBe(returnCalled, 0, "throwing element getter: returnCalled");
}

// Non-JS (bound) callback to cover the non-CachedCall path.
{
    const array = ["a", "b"];
    const iterator = array.values();
    let returnCalled = 0;
    iterator.return = function () {
        ++returnCalled;
        return { done: true, value: undefined };
    };
    const callback = function () { throw new ExpectedError(this.message); }.bind({ message: "bound callback error" });
    shouldThrow("bound callback throws", () => {
        iterator.forEach(callback);
    }, ExpectedError, "bound callback error");
    shouldBe(returnCalled, 1, "bound callback throws: returnCalled");
}

// Fast path without own "return" still works and propagates exceptions.
{
    const array = [1, 2, 3];
    const seen = [];
    shouldThrow("without own return", () => {
        array.values().forEach((value) => {
            seen.push(value);
            if (value === 2)
                throw new ExpectedError("no return");
        });
    }, ExpectedError, "no return");
    shouldBe(seen.join(","), "1,2", "without own return: seen");
}

// Repeat to make sure JIT tiers behave the same.
for (let i = 0; i < 1e3; ++i) {
    const array = [i, i + 1];
    const iterator = array.values();
    let returnCalled = 0;
    iterator.return = function () {
        ++returnCalled;
        return { done: true, value: undefined };
    };
    shouldThrow(`JIT loop ${i}`, () => {
        iterator.forEach(() => { throw new ExpectedError("loop error"); });
    }, ExpectedError, "loop error");
    shouldBe(returnCalled, 1, `JIT loop ${i}: returnCalled`);
}

// Prototype "return" on %ArrayIteratorPrototype% (placed last since it invalidates the watchpoint).
{
    const arrayIteratorPrototype = Object.getPrototypeOf([].values());
    let returnCalled = 0;
    arrayIteratorPrototype.return = function () {
        ++returnCalled;
        return { done: true, value: undefined };
    };
    const array = [1, 2, 3];
    shouldThrow("prototype return", () => {
        array.values().forEach(() => { throw new ExpectedError("proto return error"); });
    }, ExpectedError, "proto return error");
    shouldBe(returnCalled, 1, "prototype return: returnCalled");
}
