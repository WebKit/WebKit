//@ requireOptions("--useAwaitDictionary=1")

function shouldBe(actual, expected, message) {
    if (actual !== expected)
        throw new Error(`${message}: expected ${String(expected)} but got ${String(actual)}`);
}

function shouldThrow(func, expected, message) {
    let error;
    try {
        func();
    } catch (e) {
        error = e;
    }
    shouldBe(error, expected, message);
}

function createConstructor(resolve, reject) {
    return class {
        constructor(executor) { executor(resolve, reject); }
        static resolve(value) { return value; }
    };
}

function getElementFunctions(C, combinator, handler) {
    let functions = [];
    let promise = Promise.resolve();
    promise.then = (onFulfilled, onRejected) => { functions.push({ onFulfilled, onRejected }[handler]); };
    Promise[combinator].call(C, [promise, promise]);
    return functions;
}

const resolveResult = Symbol("resolveResult");
const rejectResult = Symbol("rejectResult");
const Returning = createConstructor(() => resolveResult, () => rejectResult);
const Throwing = createConstructor(() => { throw resolveResult; }, () => { throw rejectResult; });

for (let [combinator, handler, expected] of [
    ["all", "onFulfilled", resolveResult],
    ["allKeyed", "onFulfilled", resolveResult],
    ["allSettled", "onFulfilled", resolveResult],
    ["allSettled", "onRejected", resolveResult],
    ["allSettledKeyed", "onFulfilled", resolveResult],
    ["allSettledKeyed", "onRejected", resolveResult],
    ["any", "onRejected", rejectResult],
]) {
    let message = `${combinator} ${handler}`;

    // Only the call that settles the last remaining element returns the result.
    {
        let [first, second] = getElementFunctions(Returning, combinator, handler);
        shouldBe(second(1), undefined, message);
        shouldBe(second(1), undefined, message);
        shouldBe(first(0), expected, message);
        shouldBe(first(0), undefined, message);
    }

    {
        let [first, second] = getElementFunctions(Throwing, combinator, handler);
        shouldBe(first(0), undefined, message);
        shouldThrow(() => second(1), expected, message);
        shouldBe(second(1), undefined, message);
    }

    // The built-in resolving functions return undefined.
    for (let C of [Promise, class extends Promise { static resolve(value) { return value; } }]) {
        let [first, second] = getElementFunctions(C, combinator, handler);
        shouldBe(first(0), undefined, message);
        shouldBe(second(1), undefined, message);
    }

    // The result fulfills the promise returned by Promise.prototype.then.
    {
        let result;
        let promise = handler === "onFulfilled" ? Promise.resolve(0) : Promise.reject(0);
        Promise[combinator].call(Returning, [{
            then(onFulfilled, onRejected) {
                promise.then(onFulfilled, onRejected).then(value => { result = value; });
            }
        }]);
        drainMicrotasks();
        shouldBe(result, expected, message);
    }
}
