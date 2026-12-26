// The results must not depend on whether the getter is called from optimized code or after an OSR exit.

function shouldBe(actual, expected)
{
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

let count = 0;
function test(getIterable, getter, expected)
{
    const sum = new Function("iterable", `/* ${count++} */
        let result = 0;
        try {
            for (const value of iterable)
                result += value;
        } catch (error) {
            return result + error;
        }
        return result;`);
    noInline(sum);

    let iterable = null;
    let calls = 0;
    const array = Object.defineProperty([1, 2, 3], 1, {
        get() {
            ++calls;
            return iterable ? getter(iterable) : 2;
        }
    });
    for (let i = 0; i < testLoopCount; ++i)
        shouldBe(sum(getIterable(array)), 6);

    iterable = getIterable(array);
    shouldBe(sum(iterable), expected);
    shouldBe(calls, testLoopCount + 1);
    return iterable;
}

test(array => array, () => "x", "1x3");
test(array => array, () => { throw "error"; }, "1error");
test(array => array, array => { array.length = 0; return 2; }, 3);

// The iterator has already advanced when the getter runs.
test(array => array.values(), iterator => iterator.next().value, 4);
shouldBe(test(array => array.values(), () => { throw "error"; }, "1error").next().value, 3);
