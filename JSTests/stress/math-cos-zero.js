function shouldBe(actual, expected, message) {
    if (!Object.is(actual, expected))
        throw new Error(`${message}: expected ${expected} but got ${actual}`);
}

function cosVal(x) {
    return Math.cos(x);
}
noInline(cosVal);

function cosValKeepOperand(x, out) {
    let c = Math.cos(x);
    out[0] = c;
    out[1] = x;
}
noInline(cosValKeepOperand);

function cosValWithLiveValues(x, a, b, c, d) {
    let sum1 = a + b;
    let sum2 = c + d;
    let res = Math.cos(x);
    return res + sum1 + sum2;
}
noInline(cosValWithLiveValues);

const inputs = [
    0.0,
    -0.0,
    1.0,
    -1.0,
    Math.PI,
    -Math.PI,
    Math.PI / 2,
    1e-300,
    -1e-300,
    Number.MIN_VALUE,
    -Number.MIN_VALUE,
    Infinity,
    -Infinity,
    NaN,
];

const expected = [
    1.0,
    1.0,
    Math.cos(1.0),
    Math.cos(-1.0),
    Math.cos(Math.PI),
    Math.cos(-Math.PI),
    Math.cos(Math.PI / 2),
    1.0,
    1.0,
    1.0,
    1.0,
    NaN,
    NaN,
    NaN,
];

const out = [0, 0];

for (let iter = 0; iter < testLoopCount; ++iter) {
    let idx = iter % inputs.length;
    let input = inputs[idx];
    let exp = expected[idx];
    shouldBe(cosVal(input), exp, `cos(${input})`);
    cosValKeepOperand(input, out);
    shouldBe(out[0], exp, `cosKeepOperand result(${input})`);
    shouldBe(out[1], input, `cosKeepOperand input(${input})`);
    shouldBe(cosValWithLiveValues(input, 1.5, 2.5, 3, 4), exp + 11.0, `cosWithLiveValues(${input})`);
}
