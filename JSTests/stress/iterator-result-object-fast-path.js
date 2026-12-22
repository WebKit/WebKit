function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${String(actual)}, expected ${String(expected)}`);
}

function shouldBeArray(actual, expected) {
    shouldBe(actual.length, expected.length);
    for (let i = 0; i < expected.length; ++i)
        shouldBe(actual[i], expected[i]);
}

function shouldThrow(func, errorType) {
    let error;
    try {
        func();
    } catch (e) {
        error = e;
    }
    shouldBe(error instanceof errorType, true);
}

function createResult(value, done) {
    return { value, done };
}

function withGetter(object, name, get) {
    return Object.defineProperty(object, name, { get });
}

function without(object, name) {
    delete object[name];
    return object;
}

const otherGlobal = createGlobalObject();

function test(consume) {
    function collect(...results) {
        results.push(createResult("end", true));
        let index = 0;
        return consume(() => results[index++]);
    }

    shouldBeArray(collect(), []);
    shouldBeArray(collect(createResult(1, false), createResult("a", false), createResult(undefined, false)), [1, "a", undefined]);

    // "done" is not necessarily a boolean.
    for (let done of [undefined, null, 0, -0, NaN, "", 0n, makeMasquerader()])
        shouldBeArray(collect(createResult(1, done)), [1]);
    for (let done of [1, 0.5, "a", 1n, Symbol(), { }, otherGlobal.makeMasquerader()])
        shouldBeArray(collect(createResult(1, done)), []);

    // The shape can differ at each step.
    shouldBeArray(collect(
        createResult(1, false),
        { done: false, value: 2 },
        { value: 3 },
        { extra: true, value: 4, done: false },
        Object.create(createResult(5, false)),
        Object.freeze(createResult(6, false)),
        new otherGlobal.Set([7]).values().next(),
        createResult(8, false)
    ), [1, 2, 3, 4, 5, 6, 7, 8]);

    // Properties that were deleted or reconfigured.
    shouldBeArray(collect(without(createResult(1, false), "value")), [undefined]);
    shouldBeArray(collect(without(createResult(1, true), "done")), [1]);
    shouldBeArray(collect(withGetter(createResult(1, false), "value", () => 2)), [2]);
    shouldBeArray(collect(withGetter(createResult(1, true), "done", () => false)), [1]);

    for (let name of ["value", "done"])
        shouldThrow(() => collect(withGetter(createResult(1, false), name, () => { throw new RangeError; })), RangeError);

    for (let primitive of [undefined, null, false, 1, "a", 1n, Symbol()])
        shouldThrow(() => collect(primitive), TypeError);

    // "done" is read first, and "value" is not read once the iterator is done.
    let log = [];
    let handler = {
        get(target, name) {
            log.push(name);
            return target[name];
        }
    };
    shouldBeArray(collect(new Proxy(createResult(1, false), handler), new Proxy(createResult(2, true), handler)), [1]);
    shouldBeArray(log, ["done", "value", "done"]);

    // One object is reused for all steps, and changes its shape halfway.
    let count = 0;
    let reused = createResult(0, false);
    shouldBeArray(consume(() => {
        reused.value = ++count;
        reused.done = count > 3;
        return count === 3 ? withGetter(reused, "value", () => "getter") : reused;
    }), [1, 2, "getter"]);
}

test(next => Iterator.prototype.toArray.call({ next }));
test(next => Iterator.prototype.toArray.call({ next: new Proxy(next, { }) }));
test(next => [...new Set({ [Symbol.iterator]: () => ({ next }) })]);

// Result objects allocated by JIT code.
function* generator(count) {
    for (let i = 0; i < count; ++i)
        yield i;
}

let expected = Array.from({ length: testLoopCount }, (_, i) => i);
shouldBeArray(generator(testLoopCount).toArray(), expected);
shouldBeArray(expected.values().map(value => value).toArray(), expected);
