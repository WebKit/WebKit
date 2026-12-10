function test(i) {
    const object = Object.defineProperty({ a: i }, "b", { value: 1, configurable: true });
    delete object.b;
    return object.a;
}
noInline(test);

let sum = 0;
for (let i = 0; i < 2e5; ++i)
    sum += test(i);
if (sum !== 19999900000)
    throw new Error("bad sum: " + sum);
