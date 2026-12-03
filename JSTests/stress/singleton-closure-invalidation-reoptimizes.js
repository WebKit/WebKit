//@ if $jitTests then defaultNoEagerRun(*NO_CJIT_OPTIONS) else skip end

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function level1(a) {
    return function level2(b) {
        return function level3(c) {
            return function level4(d) {
                return function sum(array) {
                    let result = a + b + c + d;
                    for (let i = 0; i < array.length; ++i)
                        result += array[i];
                    return result;
                };
            };
        };
    };
}

let array = [];
for (let i = 0; i < 100; ++i)
    array.push(i);
let expected = 99 * 100 / 2 + 10;

let l2 = level1(1);
let l3 = l2(2);
let l4 = l3(3);
let sum = l4(4);

function compileAgain(compiles) {
    for (let i = 0; i < testLoopCount * 10 && numberOfDFGCompiles(sum) <= compiles; ++i)
        shouldBe(sum(array), expected);
    return numberOfDFGCompiles(sum);
}

let invalidations = [
    () => level1(1),
    () => l2(2),
    () => l3(3),
    () => l4(4),
];
let compiles = 0;
for (let invalidate of invalidations) {
    compiles = compileAgain(compiles);
    invalidate();
    if (numberOfDFGCompiles(sum) < compiles)
        throw new Error("numberOfDFGCompiles dropped from " + compiles + " to " + numberOfDFGCompiles(sum));
    compiles = numberOfDFGCompiles(sum);
}
compileAgain(compiles);
shouldBe(reoptimizationRetryCount(sum), 0);
