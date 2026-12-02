function sumOfSquares(values) {
    let sum = 0;
    for (let i = 0; i < values.length; ++i)
        sum += values[i] * values[i];
    return sum;
}
noInline(sumOfSquares);

function lastOfEach(rows) {
    let result = 0;
    for (let i = 0; i < rows.length; ++i)
        result += rows[i][rows[i].length - 1];
    return result;
}
noInline(lastOfEach);

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

let doubles = [];
for (let i = 0; i < 100; ++i)
    doubles.push(i + 0.5);
let ints = [];
for (let i = 0; i < 100; ++i)
    ints.push(i);
let rows = [];
for (let i = 0; i < 50; ++i)
    rows.push(i & 1 ? [i] : [0, i]);

let expectedDoubles = sumOfSquares(doubles.slice());
let expectedInts = sumOfSquares(ints.slice());
let expectedRows = 0;
for (let i = 0; i < 50; ++i)
    expectedRows += i;

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(lastOfEach(rows), expectedRows);
    if (i < testLoopCount / 2)
        shouldBe(sumOfSquares(doubles.slice()), expectedDoubles);
    else {
        let copy = ints.slice();
        shouldBe(sumOfSquares(copy), expectedInts);
        copy[3] = 3.5;
        shouldBe(sumOfSquares(copy), expectedInts - 9 + 12.25);
        let literal = [1, 2, 3];
        literal[0] = 0.5;
        shouldBe(literal[0] + literal[2], 3.5);
    }
}
