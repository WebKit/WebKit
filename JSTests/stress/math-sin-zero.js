function shouldBe(actual, expected, message) {
    if (!Object.is(actual, expected))
        throw new Error(`${message}: expected ${expected} but got ${actual}`);
}

function sinVal(x) {
    return Math.sin(x);
}
noInline(sinVal);

function sinValKeepOperand(x, out) {
    let s = Math.sin(x);
    out[0] = s;
    out[1] = x;
}
noInline(sinValKeepOperand);

function sinValKeepDoubleOperand(a, b, out) {
    let x = a + b;
    let s = Math.sin(x);
    out[0] = s;
    out[1] = x;
}
noInline(sinValKeepDoubleOperand);

function sinValWithLiveValues(x, a, b, c, d) {
    let sum1 = a + b;
    let sum2 = c + d;
    let res = Math.sin(x);
    return res + sum1 + sum2;
}
noInline(sinValWithLiveValues);

function sinZeroOnly(x) {
    return Math.sin(x);
}
noInline(sinZeroOnly);

const inputs = [
    0.0,
    -0.0,
    1.0,
    -1.0,
    Math.PI,
    -Math.PI,
    Math.PI / 2,
    -Math.PI / 2,
    1e-300,
    -1e-300,
    Number.MIN_VALUE,
    -Number.MIN_VALUE,
    Infinity,
    -Infinity,
    NaN,
];

const expected = [
    0.0,
    -0.0,
    Math.sin(1.0),
    Math.sin(-1.0),
    Math.sin(Math.PI),
    Math.sin(-Math.PI),
    Math.sin(Math.PI / 2),
    Math.sin(-Math.PI / 2),
    1e-300,
    -1e-300,
    Number.MIN_VALUE,
    -Number.MIN_VALUE,
    NaN,
    NaN,
    NaN,
];

const out = [0, 0];

for (let iter = 0; iter < testLoopCount; ++iter) {
    let idx = iter % inputs.length;
    let input = inputs[idx];
    let exp = expected[idx];
    shouldBe(sinVal(input), exp, `sin(${input})`);
    sinValKeepOperand(input, out);
    shouldBe(out[0], exp, `sinKeepOperand result(${input})`);
    shouldBe(out[1], input, `sinKeepOperand input(${input})`);
    sinValKeepDoubleOperand(input, input === 0 ? input : 0.0, out);
    shouldBe(out[0], exp, `sinKeepDoubleOperand result(${input})`);
    shouldBe(out[1], input, `sinKeepDoubleOperand input(${input})`);
    shouldBe(sinValWithLiveValues(input, 1.5, 2.5, 3, 4), exp + 11.0, `sinWithLiveValues(${input})`);
    let zero = (iter & 1) ? -0.0 : 0.0;
    shouldBe(sinZeroOnly(zero), zero, `sinZeroOnly(${zero})`);
}
