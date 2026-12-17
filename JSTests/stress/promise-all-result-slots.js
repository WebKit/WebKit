function shouldBe(actual, expected, message) {
    if (actual !== expected)
        throw new Error(`${message}: expected ${String(expected)} but got ${String(actual)}`);
}

function shouldBeArray(actual, expected, message) {
    shouldBe(Array.isArray(actual), true, `${message} isArray`);
    shouldBe(actual.length, expected.length, `${message} length`);
    for (let i = 0; i < expected.length; ++i) {
        shouldBe(Object.hasOwn(actual, i), true, `${message} has own ${i}`);
        shouldBe(actual[i], expected[i], `${message}[${i}]`);
    }
}

function shouldBeSettledArray(actual, expected, message) {
    shouldBe(Array.isArray(actual), true, `${message} isArray`);
    shouldBe(actual.length, expected.length, `${message} length`);
    for (let i = 0; i < expected.length; ++i) {
        shouldBe(Object.hasOwn(actual, i), true, `${message} has own ${i}`);
        shouldBe(actual[i].status, expected[i].status, `${message}[${i}].status`);
        if (expected[i].status === "fulfilled")
            shouldBe(actual[i].value, expected[i].value, `${message}[${i}].value`);
        else
            shouldBe(actual[i].reason, expected[i].reason, `${message}[${i}].reason`);
    }
}

class SubPromise extends Promise {}

let failure = null;
let pending = 0;
function expectAll(input, expected, message, Ctor = Promise) {
    ++pending;
    Ctor.all(input).then((values) => {
        shouldBeArray(values, expected, message);
        --pending;
    }).catch((error) => {
        failure ??= error;
    });
}

function expectRejection(input, expected, message, Ctor = Promise) {
    ++pending;
    Ctor.all(input).then(() => {
        throw new Error(`${message}: resolved`);
    }, (error) => {
        shouldBe(error, expected, message);
        --pending;
    }).catch((error) => {
        failure ??= error;
    });
}

function expectAllSettled(input, expected, message, Ctor = Promise) {
    ++pending;
    Ctor.allSettled(input).then((values) => {
        shouldBeSettledArray(values, expected, message);
        --pending;
    }).catch((error) => {
        failure ??= error;
    });
}

function expectAnyFulfilled(input, expected, message, Ctor = Promise) {
    ++pending;
    Ctor.any(input).then((value) => {
        shouldBe(value, expected, message);
        --pending;
    }).catch((error) => {
        failure ??= error;
    });
}

function expectAnyAggregate(input, expectedErrors, message, Ctor = Promise) {
    ++pending;
    Ctor.any(input).then(() => {
        throw new Error(`${message}: resolved`);
    }, (error) => {
        shouldBe(error instanceof AggregateError, true, `${message} is AggregateError`);
        shouldBeArray(error.errors, expectedErrors, `${message} errors`);
        --pending;
    }).catch((error) => {
        failure ??= error;
    });
}

function deferred() {
    let resolve, reject;
    const promise = new Promise((a, b) => { resolve = a; reject = b; });
    return { promise, resolve, reject };
}

for (let i = 0; i < Math.max(1, Math.floor(testLoopCount / 200)); ++i) {
    expectAll([], [], "empty");
    expectAll([1, 2, 3], [1, 2, 3], "values");
    expectAll([Promise.resolve(1), 2, Promise.resolve(3)], [1, 2, 3], "mixed");

    // Resolved in reverse order: every slot is stored by its own resolution.
    const ds = [deferred(), deferred(), deferred(), deferred()];
    expectAll(ds.map((d) => d.promise), [0, 1, 2, 3], "reverse");
    for (let j = ds.length; j--;)
        ds[j].resolve(j);

    // Only the last one resolves late.
    const late = deferred();
    expectAll([Promise.resolve("a"), "b", late.promise], ["a", "b", "c"], "late");
    late.resolve("c");

    // A thenable calling back synchronously from its own then().
    const syncThenable = { then(onFulfilled) { onFulfilled("sync"); } };
    expectAll([Promise.resolve(0), syncThenable, 2], [0, "sync", 2], "sync thenable");

    // User-overridden then() on a Promise instance runs synchronously in the combinator loop.
    const earlierPending = deferred();
    const doubleCallPromise = Promise.resolve();
    doubleCallPromise.then = function(onFulfilled) {
        onFulfilled("first");
        onFulfilled("second");
    };
    expectAll([earlierPending.promise, doubleCallPromise, Promise.resolve(undefined)], ["early", "first", undefined], "sync double-call then");
    earlierPending.resolve("early");

    const syncThenThrowError = new Error("sync then threw");
    const syncThenThrow = Promise.resolve();
    syncThenThrow.then = function(onFulfilled) {
        onFulfilled("ignored");
        throw syncThenThrowError;
    };
    expectRejection([deferred().promise, syncThenThrow], syncThenThrowError, "sync then throw");

    // A thenable calling back later, between plain promises.
    let callLater;
    const asyncThenable = { then(onFulfilled) { callLater = onFulfilled; } };
    expectAll([Promise.resolve(0), asyncThenable, Promise.resolve(2)], [0, "later", 2], "async thenable");
    Promise.resolve().then(() => callLater("later"));

    // Subclass slow paths (Promise.all, Promise.allSettled, Promise.any) and fast Promise.allSettled / Promise.any.
    for (const Ctor of [Promise, SubPromise]) {
        const subDs = [deferred(), deferred(), deferred()];
        const syncOverride = Ctor.resolve();
        syncOverride.then = function(onFulfilled) { onFulfilled("sync"); };
        expectAll([subDs[0].promise, syncOverride, subDs[1].promise, undefined, subDs[2].promise], [0, "sync", 1, undefined, 2], `${Ctor.name}.all reverse`, Ctor);
        for (let j = subDs.length; j--;)
            subDs[j].resolve(j);

        const settledDs = [deferred(), deferred(), deferred()];
        const doubleRejectPromise = Ctor.resolve();
        doubleRejectPromise.then = function(onFulfilled, onRejected) {
            onRejected("r1");
            onFulfilled("ignored");
            onRejected("r2");
        };
        expectAllSettled(
            [settledDs[0].promise, doubleRejectPromise, settledDs[1].promise, undefined, settledDs[2].promise],
            [
                { status: "fulfilled", value: "v0" },
                { status: "rejected", reason: "r1" },
                { status: "rejected", reason: undefined },
                { status: "fulfilled", value: undefined },
                { status: "fulfilled", value: "v2" },
            ],
            `${Ctor.name}.allSettled reverse`,
            Ctor
        );
        settledDs[2].resolve("v2");
        settledDs[1].reject(undefined);
        settledDs[0].resolve("v0");

        const anyRejectDs = [deferred(), deferred(), deferred()];
        const syncRejectPromise = Ctor.resolve();
        syncRejectPromise.then = function(_, onRejected) {
            onRejected("sync-reject");
            onRejected("ignored");
        };
        expectAnyAggregate(
            [anyRejectDs[0].promise, syncRejectPromise, anyRejectDs[1].promise, anyRejectDs[2].promise],
            ["e0", "sync-reject", undefined, "e2"],
            `${Ctor.name}.any all rejected`,
            Ctor
        );
        anyRejectDs[2].reject("e2");
        anyRejectDs[1].reject(undefined);
        anyRejectDs[0].reject("e0");

        const anyFulfillDs = [deferred(), deferred()];
        expectAnyFulfilled([anyFulfillDs[0].promise, anyFulfillDs[1].promise], "winner", `${Ctor.name}.any fulfilled`, Ctor);
        anyFulfillDs[1].resolve("winner");
        anyFulfillDs[0].reject("loser");
    }

    // Undefined values must still be present as own elements.
    expectAll([Promise.resolve(undefined), undefined, Promise.resolve()], [undefined, undefined, undefined], "undefined values");

    // Holes in the input read through the prototype chain.
    const holes = [Promise.resolve(0), , Promise.resolve(2)];
    expectAll(holes, [0, undefined, 2], "holes");

    // Own getter installed during fast-array iteration exercises forEachInFastArray's getIndex fallback.
    const getterInput = [null, , Promise.resolve(2)];
    const getterTrigger = Promise.resolve(0);
    getterTrigger.then = function(onFulfilled) {
        Object.defineProperty(getterInput, 1, {
            get() { return "from getter"; },
            configurable: true,
        });
        onFulfilled(0);
    };
    getterInput[0] = getterTrigger;
    expectAll(getterInput, [0, "from getter", 2], "fast array own getter");

    const throwingInput = [null, , Promise.resolve(2)];
    const throwingError = new Error("getter threw");
    const throwingTrigger = Promise.resolve(0);
    throwingTrigger.then = function(onFulfilled) {
        Object.defineProperty(throwingInput, 1, {
            get() { throw throwingError; },
            configurable: true,
        });
        onFulfilled(0);
    };
    throwingInput[0] = throwingTrigger;
    expectRejection(throwingInput, throwingError, "fast array throwing getter");

    // Sets are iterated without a length hint and grow past the initial vector capacity.
    const setDeferred = [];
    const setPromiseInputs = new Set();
    const setPromiseExpected = [];
    const setValueInputs = new Set();
    const setValueExpected = [];
    for (let j = 0; j < 16; ++j) {
        const d = deferred();
        setDeferred.push([d, j]);
        setPromiseInputs.add(d.promise);
        setPromiseExpected.push(j);
        setValueInputs.add(`v${j}`);
        setValueExpected.push(`v${j}`);
    }
    expectAll(setPromiseInputs, setPromiseExpected, "set promises growth");
    expectAll(setPromiseInputs, setPromiseExpected, "sub set promises growth", SubPromise);
    expectAll(setValueInputs, setValueExpected, "set values growth");
    expectAllSettled(setPromiseInputs, setPromiseExpected.map((value) => ({ status: "fulfilled", value })), "set allSettled growth");
    expectAllSettled(setPromiseInputs, setPromiseExpected.map((value) => ({ status: "fulfilled", value })), "sub set allSettled growth", SubPromise);
    for (let j = setDeferred.length; j--;)
        setDeferred[j][0].resolve(setDeferred[j][1]);

    const setAnyDeferred = [];
    const setAnyInputs = new Set();
    const setAnyExpected = [];
    for (let j = 0; j < 16; ++j) {
        const d = deferred();
        setAnyDeferred.push([d, `e${j}`]);
        setAnyInputs.add(d.promise);
        setAnyExpected.push(`e${j}`);
    }
    expectAnyAggregate(setAnyInputs, setAnyExpected, "set any growth");
    expectAnyAggregate(setAnyInputs, setAnyExpected, "sub set any growth", SubPromise);
    for (let j = setAnyDeferred.length; j--;)
        setAnyDeferred[j][0].reject(setAnyDeferred[j][1]);

    // A larger array, resolved out of order.
    const many = [];
    const expected = [];
    for (let j = 0; j < 64; ++j) {
        many.push(deferred());
        expected.push(j * 2);
    }
    expectAll(many.map((d) => d.promise), expected, "many");
    for (let j = 0; j < 64; j += 2)
        many[j].resolve(j * 2);
    for (let j = 1; j < 64; j += 2)
        many[j].resolve(j * 2);

    const rejected = deferred();
    expectRejection([Promise.resolve(1), rejected.promise, 3], "no", "rejection");
    rejected.reject("no");

    drainMicrotasks();
    if (failure)
        throw failure;
}

// Mutate Array.prototype[1] inside forEachInFastArray so the fast-array loop reads the prototype hole.
const protoHoleTrigger = Promise.resolve(0);
protoHoleTrigger.then = function(onFulfilled) {
    Array.prototype[1] = "from prototype";
    onFulfilled(0);
};
expectAll([protoHoleTrigger, , Promise.resolve(2)], [0, "from prototype", 2], "prototype hole mid-iteration");
drainMicrotasks();

expectAll([Promise.resolve(0), , Promise.resolve(2)], [0, "from prototype", 2], "prototype hole");
drainMicrotasks();
delete Array.prototype[1];

// Trigger haveABadTime() with pending deferred slots and mid-iteration via custom then(),
// then verify pending, mid-iteration, and subsequent combinator calls.
const pendingBadTime = deferred();
expectAll([pendingBadTime.promise, "b", Promise.resolve("c")], ["a", "b", "c"], "pending across haveABadTime");

const pendingSettledBadTime = deferred();
expectAllSettled(
    [pendingSettledBadTime.promise, Promise.resolve("c")],
    [{ status: "fulfilled", value: "a" }, { status: "fulfilled", value: "c" }],
    "allSettled pending across haveABadTime"
);

const pendingAnyBadTime = deferred();
expectAnyAggregate([pendingAnyBadTime.promise, Promise.reject("e1")], ["e0", "e1"], "any pending across haveABadTime");

const afterBadTimeSet = new Set();
const afterBadTimeExpected = [];
for (let j = 0; j < 12; ++j) {
    afterBadTimeSet.add(j % 2 === 0 ? Promise.resolve(j) : `v${j}`);
    afterBadTimeExpected.push(j % 2 === 0 ? j : `v${j}`);
}

const midBadTimePending = deferred();
const midBadTimeTrigger = Promise.resolve();
midBadTimeTrigger.then = function(onFulfilled) {
    Object.defineProperty(Array.prototype, 0, {
        get() { throw new Error("should not be called"); },
        set() { throw new Error("should not be called"); },
        configurable: true,
    });
    onFulfilled("mid");
};
const midBadTimeInputs = new Set([midBadTimePending.promise, midBadTimeTrigger]);
const midBadTimeExpected = ["first", "mid"];
for (let j = 2; j < 12; ++j) {
    midBadTimeInputs.add(j % 2 === 0 ? Promise.resolve(j) : `m${j}`);
    midBadTimeExpected.push(j % 2 === 0 ? j : `m${j}`);
}
expectAll(midBadTimeInputs, midBadTimeExpected, "haveABadTime mid-iteration");

const afterBadTime = deferred();
expectAll([afterBadTime.promise, "b", Promise.resolve("c")], ["a", "b", "c"], "after haveABadTime array");
expectAll([afterBadTime.promise, "b", Promise.resolve("c")], ["a", "b", "c"], "sub after haveABadTime array", SubPromise);
expectAll(afterBadTimeSet, afterBadTimeExpected, "after haveABadTime set");
expectAllSettled(afterBadTimeSet, afterBadTimeExpected.map((value) => ({ status: "fulfilled", value })), "after haveABadTime allSettled set");

const afterBadTimeAny = deferred();
expectAnyAggregate([afterBadTimeAny.promise, Promise.reject("r1")], ["r0", "r1"], "after haveABadTime any");

midBadTimePending.resolve("first");
pendingBadTime.resolve("a");
pendingSettledBadTime.resolve("a");
pendingAnyBadTime.reject("e0");
afterBadTime.resolve("a");
afterBadTimeAny.reject("r0");
drainMicrotasks();
delete Array.prototype[0];

if (failure)
    throw failure;
shouldBe(pending, 0, "pending");
