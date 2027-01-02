//@ requireOptions("--forceGCSlowPaths=true")

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`Expected ${expected}, got ${actual}`);
}

let thenGetterCalls = 0;
const thenDescriptor = {
    get() {
        ++thenGetterCalls;
        return undefined;
    },
    configurable: true,
};

function addThen(object) {
    Object.defineProperty(object, "then", thenDescriptor);
}
noInline(addThen);

let escapedPromise = null;
let escapedValue = null;
function resolveThenAddThen(escape) {
    const object = { a: 1 };
    const promise = Promise.resolve(object);
    addThen(object);
    if (escape) {
        escapedPromise = promise;
        escapedValue = object;
    }
}
noInline(resolveThenAddThen);

for (let i = 0; i < testLoopCount; ++i)
    resolveThenAddThen((i & 7) === 0);

let fulfilledValue = null;
escapedPromise.then((value) => { fulfilledValue = value; });
drainMicrotasks();
shouldBe(fulfilledValue, escapedValue);
shouldBe(thenGetterCalls, 0);
