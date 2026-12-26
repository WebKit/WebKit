function shouldBe(actual, expected)
{
    if (actual !== expected)
        throw new Error(`bad value: ${String(actual)}, expected: ${String(expected)}`);
}

// Capturing the parameters makes `arguments` a ScopedArguments.
function scoped(a, b)
{
    (function () { return a + b; })();
    return arguments;
}

function direct(a, b)
{
    return arguments;
}

function count()
{
    return arguments.length;
}

// Each of these materializes length, callee, and @@iterator as own properties, without changing length.
const materializers = [
    args => { args.callee = 0; },
    args => { delete args.callee; },
    args => { args[Symbol.iterator] = Array.prototype.values; },
    args => { Object.defineProperty(args, "callee", { enumerable: true }); },
    args => { Object.defineProperty(args, "length", { writable: false }); },
    args => { Object.freeze(args); },
];

function test(create, materialize, values)
{
    let args = create(...values);
    shouldBe(args.length, values.length);
    materialize(args);
    shouldBe(args.length, values.length);
    shouldBe(Object.getOwnPropertyDescriptor(args, "length").value, values.length);
    shouldBe(Object.getOwnPropertyDescriptor(args, "length").enumerable, false);
    shouldBe([...args].join(), values.join());
    shouldBe(Array.prototype.slice.call(args).join(), values.join());
    shouldBe(Array.from(args).length, values.length);
    shouldBe(count.apply(null, args), values.length);
}

for (let create of [scoped, direct]) {
    for (let materialize of materializers) {
        for (let values of [[], [1], [1, 2], [1, 2, 3], [1, 2, 3, 4, 5]])
            test(create, materialize, values);
    }
}

// An overwritten length is kept.
{
    let args = scoped(1, 2, 3);
    args.length = 1;
    args.callee = 0;
    shouldBe(args.length, 1);
}
{
    let args = scoped(1, 2, 3);
    delete args.length;
    shouldBe(args.length, undefined);
}
