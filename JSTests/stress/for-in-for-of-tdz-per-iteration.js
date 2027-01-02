// Each iteration of a for-in or for-of loop has a new environment, so a variable declared in the loop head is
// uninitialized until the iteration assigns it, and must never expose the value of the previous iteration.

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${String(actual)}, expected: ${String(expected)}`);
}

function shouldThrowReferenceError(func, name) {
    let error = null;
    try {
        func();
    } catch (e) {
        error = e;
    }
    if (!(error instanceof ReferenceError))
        throw new Error(`${func.name}: expected a ReferenceError, got: ${String(error)}`);
    shouldBe(error.message.includes(name), true);
}

let iterations = 0;

// Only the last element needs the default value, so only the last iteration can throw.
const arrays = [[1, 2], [3, 4], [undefined, undefined]];
const laterArrays = [[1, 2], [3, 4], [undefined, 6]];
const objects = [{ a: 1, b: 2 }, { a: 3, b: 4 }, { b: 6 }];

function arrayPatternRefersToItself() {
    for (let [a = a] of arrays)
        ++iterations;
}

function constArrayPatternRefersToItself() {
    for (const [a = a] of arrays)
        ++iterations;
}

function arrayPatternRefersToLaterBinding() {
    for (let [a = b, b] of laterArrays)
        ++iterations;
}

function objectPatternRefersToItself() {
    for (let { a = a } of objects)
        ++iterations;
}

function objectPatternRefersToLaterBinding() {
    for (const { a = b, b } of objects)
        ++iterations;
}

function nestedPatternRefersToLaterBinding() {
    for (let [{ x: [a = b] }, b] of [[{ x: [1] }, 2], [{ x: [3] }, 4], [{ x: [] }, 6]])
        ++iterations;
}

function computedKeyRefersToItself() {
    let n = 0;
    for (let { [n++ < 2 ? "a" : a]: a } of objects)
        ++iterations;
}

function computedKeyRefersToLaterBinding() {
    let n = 0;
    for (let { [n++ < 2 ? "a" : b]: a, b } of objects)
        ++iterations;
}

function typeofRefersToLaterBinding() {
    for (let [a = typeof b, b] of laterArrays)
        ++iterations;
}

function assignmentToLaterBinding() {
    for (let [a = (b = 1), b] of laterArrays)
        ++iterations;
}

function capturedByBody() {
    let functions = [];
    for (let [a = b, b] of laterArrays) {
        functions.push(() => a + b);
        ++iterations;
    }
}

function capturedByDefaultValue() {
    for (let [a = (() => b)(), b] of laterArrays)
        ++iterations;
}

function onlyOneBindingIsCaptured() {
    let functions = [];
    for (let [a = b, b, c = 0] of laterArrays) {
        functions.push(() => c);
        ++iterations;
    }
}

function directEval() {
    for (let [a = eval("b"), b] of laterArrays)
        ++iterations;
}

function continueStatement() {
    for (let [a = b, b] of laterArrays) {
        ++iterations;
        if (a)
            continue;
        throw new Error("unreachable");
    }
}

function forIn() {
    for (let [a, b = b] in { ab: 1, cd: 2, e: 3 })
        ++iterations;
}

function forInRefersToLaterBinding() {
    let n = 0;
    for (const { [n++ < 2 ? "length" : "missing"]: a = length, length } in { ab: 1, cd: 2, e: 3 })
        ++iterations;
}

function forInCaptured() {
    let functions = [];
    for (let [a, b = b] in { ab: 1, cd: 2, e: 3 }) {
        functions.push(() => b);
        ++iterations;
    }
}

function insideGenerator() {
    function* generator() {
        for (let [a = b, b] of laterArrays)
            yield ++iterations;
    }
    for (let value of generator()) { }
}

const functions = [
    [arrayPatternRefersToItself, "a"],
    [constArrayPatternRefersToItself, "a"],
    [arrayPatternRefersToLaterBinding, "b"],
    [objectPatternRefersToItself, "a"],
    [objectPatternRefersToLaterBinding, "b"],
    [nestedPatternRefersToLaterBinding, "b"],
    [computedKeyRefersToItself, "a"],
    [computedKeyRefersToLaterBinding, "b"],
    [typeofRefersToLaterBinding, "b"],
    [assignmentToLaterBinding, "b"],
    [capturedByBody, "b"],
    [capturedByDefaultValue, "b"],
    [onlyOneBindingIsCaptured, "b"],
    [directEval, "b"],
    [continueStatement, "b"],
    [forIn, "b"],
    [forInRefersToLaterBinding, "length"],
    [forInCaptured, "b"],
    [insideGenerator, "b"],
];

for (let i = 0; i < testLoopCount / 10; ++i) {
    for (const [func, name] of functions) {
        iterations = 0;
        shouldThrowReferenceError(func, name);
        shouldBe(iterations, 2);
    }
}

// The iterator is closed when the default value throws.
{
    let closed = 0;
    const iterable = {
        [Symbol.iterator]() {
            let i = 0;
            return {
                next() { return { value: laterArrays[i++], done: false }; },
                return() { ++closed; return {}; },
            };
        }
    };
    shouldThrowReferenceError(function closesIterator() {
        for (let [a = b, b] of iterable) { }
    }, "b");
    shouldBe(closed, 1);
}

// Valid references keep working, and closures keep the environment of their own iteration.
function validReferences() {
    let result = "";
    let functions = [];
    for (let [a, b = a, c = () => a + b] of [[1, 2], [3], [5, 6]]) {
        functions.push(c, () => ++a);
        result += `${a}${b}`;
    }
    for (let i = 0; i < functions.length; i += 2)
        result += `,${functions[i]()},${functions[i + 1]()},${functions[i]()}`;
    for (const { length, [length - 1]: last = length } in { ab: 1, cde: 2 })
        result += `,${length}${last}`;
    for (let [a, b = 0] of [[1, 2], [3]])
        result += `,${a}${b}`;
    return result;
}
for (let i = 0; i < testLoopCount / 10; ++i)
    shouldBe(validReferences(), "123356,3,2,4,6,4,7,11,6,12,2b,3e,12,30");

// An iterator can call a closure of the previous iteration, which still sees that iteration's variable.
{
    let getter;
    let seen = [];
    const iterable = {
        *[Symbol.iterator]() {
            yield [1];
            seen.push(getter());
            yield [2];
            seen.push(getter());
        }
    };
    for (const [x] of iterable)
        getter = () => x;
    shouldBe(seen.join(), "1,2");
}

let asyncError = null;
let asyncIterations = 0;
(async function () {
    for await (let [a = b, b] of laterArrays)
        ++asyncIterations;
})().catch(e => { asyncError = e; });
drainMicrotasks();
shouldBe(asyncError instanceof ReferenceError, true);
shouldBe(asyncIterations, 2);
