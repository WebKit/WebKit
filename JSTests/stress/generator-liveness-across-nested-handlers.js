function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

const innerError = { message: "inner" };
const outerError = { message: "outer" };

function* nested(n) {
    let a = n, b = n * 2, c = n * 3;
    try {
        a = yield a;
        try {
            b = yield b;
            if (b === -1)
                throw innerError;
            c = yield c;
        } catch (e) {
            c = (yield e.message) + a;
        } finally {
            b = (yield b) + c;
        }
        if (a === -2)
            throw outerError;
    } catch (e) {
        a = (yield e.message) + b;
    } finally {
        yield a + b + c;
    }
    return a * 100 + b * 10 + c;
}

function drive(n, inputs) {
    let g = nested(n);
    let out = [];
    let r = g.next();
    for (let i = 0; !r.done; ++i) {
        out.push(r.value);
        r = g.next(inputs[i]);
    }
    out.push(r.value);
    return out.join(",");
}

async function* walk(items) {
    for (let item of items) {
        let label = "item" + item;
        try {
            if (item % 3 === 0)
                throw label;
            yield label;
        } catch (e) {
            yield "caught " + e;
        } finally {
            label = label + "!";
        }
        yield label;
    }
}

async function consume(items) {
    let out = [];
    try {
        for await (let value of walk(items))
            out.push(value);
    } finally {
        out.push("end");
    }
    return out.join(",");
}

function implicitThrowBeforeOverwrite(obj, fallback) {
    let x = fallback;
    let out = 0;
    try {
        x = obj.prop;
        out = x + 1;
    } catch (e) {
        out = x * 10;
    } finally {
        out += x;
    }
    return out;
}

function maybeThrow(shouldThrow) {
    if (shouldThrow)
        throw "boom";
    return 42;
}
noInline(maybeThrow);

function overwriteAfterCallThrow(shouldThrow, initial) {
    let x = initial;
    try {
        x = maybeThrow(shouldThrow);
        return x + 1;
    } catch (e) {
        return x + 100;
    }
}

function* yieldBeforeOverwrite(initial) {
    let saved = initial;
    let extra = initial * 2;
    let result = 0;
    try {
        yield 1;
        saved = 999;
        extra = 888;
        result = saved + extra;
    } catch (e) {
        result = saved * 10 + extra;
    } finally {
        result += saved;
    }
    return result;
}

const okObj = { prop: 3 };
const iterations = Math.max(1, Math.floor(testLoopCount / 4));
const asyncRuns = Math.max(1, Math.min(100, Math.floor(testLoopCount / 100)));
let asyncResults = [];
let asyncError = null;

for (let i = 0; i < iterations; ++i) {
    shouldBe(drive(1, [5, 6, 7, 8, 9]), "1,2,3,6,27,657");
    if ((i & 7) === 0) {
        shouldBe(drive(1, [5, -1, 4, 0, 0]), "1,2,inner,-1,23,599");
        shouldBe(drive(1, [-2, 6, 7, 8, 1, 0]), "1,2,3,6,outer,38,1757");
    }

    shouldBe(implicitThrowBeforeOverwrite(okObj, 7), 7);
    if ((i & 15) === 0)
        shouldBe(implicitThrowBeforeOverwrite(null, 7), 77);
    shouldBe(overwriteAfterCallThrow(false, 7), 43);
    if ((i & 7) === 0)
        shouldBe(overwriteAfterCallThrow(true, 7), 107);

    let g1 = yieldBeforeOverwrite(5);
    shouldBe(g1.next().value, 1);
    shouldBe(g1.next().value, 2886);

    if ((i & 7) === 0) {
        let g2 = yieldBeforeOverwrite(5);
        shouldBe(g2.next().value, 1);
        shouldBe(g2.throw("abort").value, 65);
    }

    if (i < asyncRuns) {
        consume([1, 2, 3]).then(
            (value) => asyncResults.push(value),
            (e) => { asyncError = e; }
        );
    }
}
drainMicrotasks();
if (asyncError)
    throw asyncError;
shouldBe(asyncResults.length, asyncRuns);
for (let value of asyncResults)
    shouldBe(value, "item1,item1!,item2,item2!,caught item3,item3!,end");
