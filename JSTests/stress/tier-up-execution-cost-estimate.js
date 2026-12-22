function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

function dispatch(n) {
    let acc = 0;
    for (let i = 0; i < n; ++i) {
        switch (i & 15) {
        case 0: acc += 1; break;
        case 1: acc ^= i; break;
        case 2: acc = (acc * 3) | 0; break;
        case 3: acc -= 7; break;
        case 4: acc += i * 2; break;
        case 5: acc = acc >>> 1; break;
        case 6: acc += 11; break;
        case 7: acc ^= 0x55; break;
        case 8: acc = (acc + i) | 0; break;
        case 9: acc -= i; break;
        case 10: acc += 3; break;
        case 11: acc = (acc * 5) | 0; break;
        case 12: acc ^= i << 2; break;
        case 13: acc += 13; break;
        case 14: acc -= 1; break;
        default: acc = acc | 1; break;
        }
    }
    return acc;
}

function dispatchString(n) {
    const names = ["add", "sub", "mul", "xor", "shift", "nop"];
    let acc = 1;
    for (let i = 0; i < n; ++i) {
        switch (names[i % names.length]) {
        case "add": acc += i; break;
        case "sub": acc -= 3; break;
        case "mul": acc = (acc * 7) | 0; break;
        case "xor": acc ^= i; break;
        case "shift": acc = acc >> 1; break;
        default: break;
        }
    }
    return acc;
}

function nested(n) {
    let acc = 0;
    outer: for (let i = 0; i < n; ++i) {
        for (let j = 0; j < 8; ++j) {
            if (j === 5 && (i & 3) === 0)
                continue outer;
            if (j === 6 && (i & 7) === 1)
                break outer;
            acc += (i ^ j) & 7;
        }
        let k = 0;
        do {
            acc += k;
        } while (++k < (i & 3));
    }
    return acc;
}

function earlyExit(n) {
    let i = 0;
    while (true) {
        if (i === n)
            return i * 2;
        if (i > 1000000)
            break;
        ++i;
    }
    return -1;
}

function exceptions(n) {
    let acc = 0;
    for (let i = 0; i < n; ++i) {
        try {
            if (i % 5 === 0)
                throw i;
            acc += 1;
        } catch (e) {
            acc += e & 3;
        } finally {
            if (i % 7 === 0)
                acc += 2;
        }
    }
    return acc;
}

function forInOf(object, array) {
    let acc = 0;
    for (let key in object)
        acc += object[key];
    for (let value of array) {
        if (value & 1)
            continue;
        acc += value;
    }
    return acc;
}

function* generator(n) {
    for (let i = 0; i < n; ++i) {
        if (i & 1)
            yield i;
        else {
            for (let j = 0; j < 3; ++j)
                yield i + j;
        }
    }
}

function sumGenerator(n) {
    let acc = 0;
    for (let value of generator(n))
        acc += value;
    return acc;
}

let asyncResults = [];
async function asyncLoop(n) {
    let acc = 0;
    for (let i = 0; i < n; ++i) {
        if (i % 3 === 0)
            acc += await i;
        else
            acc += i;
    }
    return acc;
}

function straightLine(a, b) {
    let x = a + b;
    let y = a * b;
    let z = x ^ y;
    if (z & 1)
        z = z + a;
    else
        z = z - b;
    return a ? (b ? x + y + z : x - z) : y + z;
}

const object = { a: 1, b: 2, c: 3, d: 4 };
const array = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10];

const expected = {
    dispatch: dispatch(200),
    dispatchString: dispatchString(200),
    nested: nested(100),
    earlyExit: earlyExit(50),
    exceptions: exceptions(100),
    forInOf: forInOf(object, array),
    sumGenerator: sumGenerator(20),
    straightLine: straightLine(3, 4),
};

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(dispatch(200), expected.dispatch);
    shouldBe(dispatchString(200), expected.dispatchString);
    shouldBe(nested(100), expected.nested);
    shouldBe(earlyExit(50), expected.earlyExit);
    shouldBe(exceptions(100), expected.exceptions);
    shouldBe(forInOf(object, array), expected.forInOf);
    shouldBe(sumGenerator(20), expected.sumGenerator);
    shouldBe(straightLine(3, 4), expected.straightLine);
    if (i < 100)
        asyncLoop(30).then((value) => asyncResults.push(value));
}

drainMicrotasks();
shouldBe(asyncResults.length, Math.min(testLoopCount, 100));
for (let value of asyncResults)
    shouldBe(value, asyncResults[0]);
