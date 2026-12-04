function test(xs, count) {
    let acc = 0;
    for (let i = 0; i < count; i++)
        acc += xs[i & 63].toString().length;
    return acc;
}
noInline(test);

const xs = [];
for (let i = 0; i < 64; i++)
    xs.push(1760000000123456789n + BigInt(i) * 98765432111n);

const count = 3e5;
const result = test(xs, count);
if (result !== count * 19)
    throw new Error("bad result: " + result);
