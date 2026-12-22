function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function shouldThrow(func, expected) {
    let error = null;
    try {
        func();
    } catch (e) {
        error = e;
    }
    if (error !== expected)
        throw new Error("bad error: " + error);
}

function* simple(state, a) {
    state.count += a;
}

function* withFinally(state) {
    try {
        state.count++;
    } finally {
        state.finallyCount++;
    }
}

function* returnsValue(a, b) {
    if (a > b)
        return a;
    return b;
}

function* throwsError(error) {
    throw error;
}

async function noAwait(state, a) {
    state.count += a;
    return a * 2;
}

async function* asyncGeneratorNoSuspend(a) {
    return a + 1;
}

function* delegating(state) {
    let value = yield* returnsValue(1, 2);
    yield value;
    yield* simple(state, 10);
    return yield* returnsValue(9, 3);
}

const sentinel = { };

for (let i = 0; i < testLoopCount; ++i) {
    let state = { count: 0, finallyCount: 0 };

    let generator = simple(state, 2);
    let result = generator.next();
    shouldBe(result.done, true);
    shouldBe(result.value, undefined);
    shouldBe(state.count, 2);
    result = generator.next();
    shouldBe(result.done, true);
    shouldBe(state.count, 2);

    generator = simple(state, 3);
    result = generator.return(42);
    shouldBe(result.done, true);
    shouldBe(result.value, 42);
    shouldBe(state.count, 2);
    shouldBe(generator.next().done, true);
    shouldBe(state.count, 2);

    generator = simple(state, 4);
    shouldThrow(() => generator.throw(sentinel), sentinel);
    shouldBe(state.count, 2);
    shouldBe(generator.next().done, true);

    generator = withFinally(state);
    shouldBe(generator.next().done, true);
    shouldBe(state.count, 3);
    shouldBe(state.finallyCount, 1);
    generator = withFinally(state);
    shouldBe(generator.return(7).value, 7);
    shouldBe(state.count, 3);
    shouldBe(state.finallyCount, 1);

    result = returnsValue(i, 5).next();
    shouldBe(result.done, true);
    shouldBe(result.value, i > 5 ? i : 5);

    generator = throwsError(sentinel);
    shouldThrow(() => generator.next(), sentinel);
    shouldBe(generator.next().done, true);

    let collected = [];
    for (let value of simple(state, 1))
        collected.push(value);
    shouldBe(collected.length, 0);
    shouldBe(state.count, 4);

    generator = delegating(state);
    result = generator.next();
    shouldBe(result.value, 2);
    shouldBe(result.done, false);
    result = generator.next();
    shouldBe(result.value, 9);
    shouldBe(result.done, true);
    shouldBe(state.count, 14);

    noAwait(state, 5).then(value => shouldBe(value, 10));
    shouldBe(state.count, 19);

    let asyncGenerator = asyncGeneratorNoSuspend(i);
    asyncGenerator.next().then(result => {
        shouldBe(result.done, true);
        shouldBe(result.value, i + 1);
    });
}
drainMicrotasks();
