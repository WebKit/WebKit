function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function shouldThrowTypeError(fn) {
    let caught = null;
    try {
        fn();
    } catch (error) {
        caught = error;
    }
    if (!(caught instanceof TypeError))
        throw new Error("expected TypeError, got: " + caught);
}

const sentinel = { };

const generatorPrototype = Object.getPrototypeOf(function* () { }());
shouldBe(generatorPrototype.next.name, "next");
shouldBe(generatorPrototype.next.length, 1);
shouldBe(generatorPrototype.return.name, "return");
shouldBe(generatorPrototype.return.length, 1);
shouldBe(generatorPrototype.throw.name, "throw");
shouldBe(generatorPrototype.throw.length, 1);
shouldThrowTypeError(() => generatorPrototype.next.call({}));
shouldThrowTypeError(() => generatorPrototype.return.call({}));
shouldThrowTypeError(() => generatorPrototype.throw.call({}));

const iteratorHelperPrototype = Object.getPrototypeOf(Iterator.from([]).map(x => x));
shouldBe(iteratorHelperPrototype.next.name, "next");
shouldBe(iteratorHelperPrototype.next.length, 0);
shouldBe(iteratorHelperPrototype.return.name, "return");
shouldBe(iteratorHelperPrototype.return.length, 0);
shouldThrowTypeError(() => iteratorHelperPrototype.next.call({}));
shouldThrowTypeError(() => iteratorHelperPrototype.return.call({}));

function* countUp(n) {
    for (let i = 0; i < n; ++i)
        yield i;
}

function* countDown(n) {
    for (let i = n; i-- > 0;)
        yield i;
}

function* countByTwo(n) {
    for (let i = 0; i < n; ++i)
        yield i * 2;
}

function* throwsAfter(n) {
    for (let i = 0; i < n; ++i)
        yield i;
    throw sentinel;
}

function* yieldInFinally() {
    try {
        yield 1;
    } finally {
        yield 7;
    }
}

function* catchAndYield() {
    try {
        yield 1;
    } catch (error) {
        yield error;
    }
    return 9;
}

function* trackExecution(events) {
    events.push("start");
    try {
        yield 1;
    } finally {
        events.push("finally");
    }
}

function* echo() {
    let received = 0;
    while (true) {
        let value = yield received;
        if (value === undefined)
            return received;
        received += value;
    }
}

function sum(iterable) {
    let result = 0;
    for (let value of iterable)
        result += value;
    return result;
}

function earlyBreakSum(iterable) {
    let result = 0;
    for (let value of iterable) {
        result += value;
        if (value >= 1)
            break;
    }
    return result;
}

function destructureFirst(iterable) {
    const [first] = iterable;
    return first;
}

function* delegateAll(generators) {
    for (let generator of generators)
        yield* generator;
}

function* mapAll(source, fn) {
    for (let value of source)
        yield fn(value);
}

function* takeTwoAndRethrow(source) {
    let taken = 0;
    for (let value of source) {
        if (++taken > 2)
            return value;
        yield value;
    }
}

function sumWithThrow(n) {
    let result = 0;
    try {
        for (let value of throwsAfter(n))
            result += value;
    } catch (error) {
        shouldBe(error, sentinel);
        return result + 1000;
    }
    throw new Error("expected an exception");
}

for (let i = 0; i < testLoopCount; ++i) {
    let n = (i & 7) + 1;
    shouldBe(sum(countUp(n)), n * (n - 1) / 2);
    shouldBe(sum(i & 1 ? countDown(n) : countUp(n)), n * (n - 1) / 2);
    shouldBe(sum(delegateAll([countUp(n), countDown(n)])), n * (n - 1));
    shouldBe(sumWithThrow(n), n * (n - 1) / 2 + 1000);
    shouldBe(sum(mapAll(i & 1 ? countDown(n) : countUp(n), value => value * 2)), n * (n - 1));
    shouldBe(sum(mapAll(mapAll(countUp(n), value => value + 1), value => value * 3)), 3 * n * (n + 1) / 2);
    shouldBe(sum(takeTwoAndRethrow(countUp(n + 2))), 1);
    shouldBe(earlyBreakSum(countUp(n + 2)), 1);
    shouldBe(destructureFirst(countUp(n + 2)), 0);
    shouldBe(sum(countUp(n + 2).take(2)), 1);
    shouldBe(earlyBreakSum(countUp(n + 2).map(value => value + 1)), 1);
    let caughtFromPipeline = null;
    try {
        sum(mapAll(throwsAfter(n), value => value));
    } catch (error) {
        caughtFromPipeline = error;
    }
    shouldBe(caughtFromPipeline, sentinel);

    let generator = echo();
    shouldBe(generator.next().value, 0);
    shouldBe(generator.next(2).value, 2);
    shouldBe(generator.next(3).value, 5);
    let result = generator.next();
    shouldBe(result.done, true);
    shouldBe(result.value, 5);
    shouldBe(generator.next().done, true);

    generator = countUp(n);
    shouldBe(generator.next().value, 0);
    result = generator.return(42);
    shouldBe(result.done, true);
    shouldBe(result.value, 42);
    result = generator.return(99);
    shouldBe(result.done, true);
    shouldBe(result.value, 99);
    shouldBe(generator.next().done, true);

    generator = yieldInFinally();
    result = generator.next();
    shouldBe(result.done, false);
    shouldBe(result.value, 1);
    result = generator.return(42);
    shouldBe(result.done, false);
    shouldBe(result.value, 7);
    result = generator.next();
    shouldBe(result.done, true);
    shouldBe(result.value, 42);
    shouldBe(generator.next().done, true);

    generator = catchAndYield();
    result = generator.next();
    shouldBe(result.done, false);
    shouldBe(result.value, 1);
    result = generator.throw(sentinel);
    shouldBe(result.done, false);
    shouldBe(result.value, sentinel);
    result = generator.next();
    shouldBe(result.done, true);
    shouldBe(result.value, 9);

    let events = [];
    generator = trackExecution(events);
    result = generator.return(42);
    shouldBe(result.done, true);
    shouldBe(result.value, 42);
    shouldBe(events.length, 0);
    result = generator.next();
    shouldBe(result.done, true);
    shouldBe(result.value, undefined);

    events = [];
    generator = trackExecution(events);
    let caught = null;
    try {
        generator.throw(sentinel);
    } catch (error) {
        caught = error;
    }
    shouldBe(caught, sentinel);
    shouldBe(events.length, 0);
    result = generator.next();
    shouldBe(result.done, true);
    shouldBe(result.value, undefined);

    generator = countDown(n);
    generator.next();
    caught = null;
    try {
        generator.throw(sentinel);
    } catch (error) {
        caught = error;
    }
    shouldBe(caught, sentinel);
    shouldBe(generator.next().done, true);
    caught = null;
    try {
        generator.throw(sentinel);
    } catch (error) {
        caught = error;
    }
    shouldBe(caught, sentinel);

    generator = throwsAfter(1);
    shouldBe(generator.next().value, 0);
    caught = null;
    try {
        generator.next();
    } catch (error) {
        caught = error;
    }
    shouldBe(caught, sentinel);
    result = generator.next();
    shouldBe(result.done, true);
    shouldBe(result.value, undefined);

    let helper = countUp(n).map(value => value * 2);
    shouldBe(sum(helper), n * (n - 1));
    result = helper.next();
    shouldBe(result.done, true);
    shouldBe(result.value, undefined);
    result = helper.return();
    shouldBe(result.done, true);
    shouldBe(result.value, undefined);

    let closedUnderlying = false;
    let customIterator = Iterator.from({
        next() { return { value: 1, done: false }; },
        return() { closedUnderlying = true; return { value: undefined, done: true }; }
    });
    let initHelper = customIterator.map(value => value + 1);
    result = initHelper.return();
    shouldBe(result.done, true);
    shouldBe(result.value, undefined);
    shouldBe(closedUnderlying, true);

    closedUnderlying = false;
    let midHelper = Iterator.from({
        next() { return { value: 1, done: false }; },
        return() { closedUnderlying = true; return { value: undefined, done: true }; }
    }).map(value => value + 1);
    result = midHelper.next();
    shouldBe(result.done, false);
    shouldBe(result.value, 2);
    result = midHelper.return();
    shouldBe(result.done, true);
    shouldBe(result.value, undefined);
    shouldBe(closedUnderlying, true);
    shouldBe(midHelper.next().done, true);

    let throwingCloseCalls = 0;
    let throwingInitHelper = Iterator.from({
        next() { return { value: 1, done: false }; },
        return() { ++throwingCloseCalls; throw sentinel; }
    }).map(value => value + 1);
    caught = null;
    try {
        throwingInitHelper.return();
    } catch (error) {
        caught = error;
    }
    shouldBe(caught, sentinel);
    shouldBe(throwingCloseCalls, 1);
    result = throwingInitHelper.next();
    shouldBe(result.done, true);
    shouldBe(result.value, undefined);
    result = throwingInitHelper.return();
    shouldBe(result.done, true);
    shouldBe(throwingCloseCalls, 1);

    if (!(i & 15)) {
        let nonObjectCloseCalls = 0;
        let nonObjectInitHelper = Iterator.from({
            next() { return { value: 1, done: false }; },
            return() { ++nonObjectCloseCalls; return 42; }
        }).map(value => value + 1);
        shouldThrowTypeError(() => nonObjectInitHelper.return());
        shouldBe(nonObjectCloseCalls, 1);
        result = nonObjectInitHelper.next();
        shouldBe(result.done, true);
        shouldBe(result.value, undefined);
        result = nonObjectInitHelper.return();
        shouldBe(result.done, true);
        shouldBe(nonObjectCloseCalls, 1);

        let reentrantHelperCaughtNext = false;
        let reentrantHelperCaughtReturn = false;
        let reentrantHelper = countUp(2).map(value => {
            try {
                reentrantHelper.next();
            } catch (error) {
                reentrantHelperCaughtNext = error instanceof TypeError;
            }
            try {
                reentrantHelper.return();
            } catch (error) {
                reentrantHelperCaughtReturn = error instanceof TypeError;
            }
            return value;
        });
        shouldBe(reentrantHelper.next().value, 0);
        shouldBe(reentrantHelperCaughtNext, true);
        shouldBe(reentrantHelperCaughtReturn, true);

        function* reentrant() {
            let caughtNext = null;
            try {
                self.next();
            } catch (error) {
                caughtNext = error;
            }
            let caughtReturn = null;
            try {
                self.return(1);
            } catch (error) {
                caughtReturn = error;
            }
            let caughtThrow = null;
            try {
                self.throw(sentinel);
            } catch (error) {
                caughtThrow = error;
            }
            yield caughtNext instanceof TypeError && caughtReturn instanceof TypeError && caughtThrow instanceof TypeError;
        }
        let self = reentrant();
        shouldBe(self.next().value, true);
    }
}

for (let i = 0; i < 100; ++i) {
    let n = (i & 7) + 1;
    shouldBe(sum(countByTwo(n)), n * (n - 1));
    shouldBe(sum(delegateAll([countUp(n), countDown(n), countByTwo(n)])), 2 * n * (n - 1));
}
