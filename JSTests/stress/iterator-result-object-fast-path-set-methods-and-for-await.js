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

function settle(promise) {
    let outcome = () => { throw new Error("not settled"); };
    promise.then(value => { outcome = () => value; }, error => { outcome = () => { throw error; }; });
    drainMicrotasks();
    return outcome();
}

function createIterator(result) {
    let results = [result, createResult("end", true)];
    return { next: () => results.shift() };
}

// The size is 0 so that every method iterates over keys() instead of calling has().
function setLike(iterator) {
    return {
        size: 0,
        has() { throw new Error("has should not be called"); },
        keys: () => iterator,
    };
}

function callSetMethod(name, values, result) {
    return new Set(values)[name](setLike(createIterator(result)));
}

async function collect(iterable) {
    let values = [];
    for await (let value of iterable)
        values.push(value);
    return values;
}

function forAwait(result) {
    return settle(collect({ [Symbol.iterator]: () => createIterator(result) }));
}

async function* delegate(iterator) {
    return yield* { [Symbol.iterator]: () => iterator };
}

function callThroughYieldStar(name, result) {
    let results = [createResult("first", false), result];
    let method = () => results.shift();
    let generator = delegate({ next: method, [name]: method });
    shouldBe(settle(generator.next()).value, "first");
    return settle(generator[name]());
}

// Keep the test fast in configurations that compile eagerly.
for (let helper of [shouldBe, shouldBeArray, shouldThrow, settle, createIterator, setLike, callSetMethod, forAwait, callThroughYieldStar, test, testErrorsAndOrder])
    noDFG(helper);

const otherGlobal = createGlobalObject();
const setMethods = ["difference", "symmetricDifference", "isSupersetOf", "isDisjointFrom"];
const iteratorMethods = ["next", "return", "throw"];

function test(result, value, done) {
    for (let name of ["difference", "symmetricDifference"])
        shouldBeArray([...callSetMethod(name, [value, "other"], result)], done ? [value, "other"] : ["other"]);
    shouldBe(callSetMethod("isSupersetOf", [value], result), true);
    shouldBe(callSetMethod("isSupersetOf", ["other"], result), done);
    shouldBe(callSetMethod("isDisjointFrom", [value], result), done);
    shouldBe(callSetMethod("isDisjointFrom", ["other"], result), true);

    shouldBeArray(forAwait(result), done ? [] : [value]);
    for (let name of iteratorMethods) {
        let actual = callThroughYieldStar(name, result);
        shouldBe(actual.value, value);
        shouldBe(actual.done, done);
    }
}

// "done" is not necessarily a boolean.
for (let done of [false, undefined, 0, "", makeMasquerader()])
    test(createResult(42, done), 42, false);
for (let done of [true, 1, "a", { }, otherGlobal.makeMasquerader()])
    test(createResult(42, done), 42, true);

// Results with a different shape.
for (let done of [false, true]) {
    test({ done, value: 42 }, 42, done);
    test(Object.create(createResult(42, done)), 42, done);
    test(withGetter(createResult(1, done), "value", () => 42), 42, done);
    test(withGetter(createResult(42, !done), "done", () => done), 42, done);
}
test(without(createResult(42, false), "value"), undefined, false);
test(without(createResult(42, true), "done"), 42, false);
test(new otherGlobal.Set([42]).values().next(), 42, false);

function testErrorsAndOrder(consume, expectedReadsWhenDone) {
    for (let name of ["value", "done"])
        shouldThrow(() => consume(withGetter(createResult(42, false), name, () => { throw new RangeError; })), RangeError);

    for (let primitive of [undefined, 1, "a"])
        shouldThrow(() => consume(primitive), TypeError);

    for (let done of [false, true]) {
        let reads = [];
        consume(new Proxy(createResult(42, done), {
            get(target, name) {
                reads.push(name);
                return target[name];
            }
        }));
        shouldBeArray(reads, done ? expectedReadsWhenDone : ["done", "value"]);
    }
}

// Once the iterator is done, Set methods do not read "value", but the async-from-sync iterator does.
for (let name of setMethods)
    testErrorsAndOrder(result => callSetMethod(name, [42], result), ["done"]);
testErrorsAndOrder(forAwait, ["done", "value"]);
for (let name of iteratorMethods)
    testErrorsAndOrder(result => callThroughYieldStar(name, result), ["done", "value"]);

// Result objects allocated by JIT code.
function* range(count) {
    for (let i = 0; i < count; ++i)
        yield i;
}

let expected = Array.from({ length: testLoopCount }, (_, i) => i);
let set = new Set(expected);
shouldBe(set.difference(setLike(range(testLoopCount))).size, 0);
shouldBe(set.symmetricDifference(setLike(range(testLoopCount))).size, 0);
shouldBe(set.isSupersetOf(setLike(range(testLoopCount))), true);
shouldBe(new Set([testLoopCount - 1]).isDisjointFrom(setLike(range(testLoopCount))), false);
shouldBeArray(settle(collect(range(testLoopCount))), expected);
