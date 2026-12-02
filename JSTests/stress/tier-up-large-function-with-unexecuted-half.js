//@ if $jitTests then defaultNoEagerRun(*NO_CJIT_OPTIONS) else skip end

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

// A large function whose second half has not run when it is first optimized, so its
// value profile coverage stops growing well below the desired rate.
function makeBody(prefix, count) {
    let body = "";
    for (let i = 0; i < count; ++i)
        body += `acc = (acc + o.${prefix}${i % 8} * ${i + 1}) % 1000003;\n`;
    return body;
}

let source = "var acc = 0;\n" + "for (var i = 0; i < n; ++i) {\n" + makeBody("a", 120)
    + "if (useSecondHalf) {\n" + makeBody("b", 120) + "}\n" + "}\n" + "return acc;";
let test = new Function("o", "n", "useSecondHalf", source);

let object = { };
for (let i = 0; i < 8; ++i) {
    object["a" + i] = i + 1;
    object["b" + i] = i + 0.5;
}

let reference = test(object, 3, false);
for (let i = 0; i < testLoopCount / 4; ++i)
    shouldBe(test(object, 3, false), reference);

let referenceWithSecondHalf = test({ ...object }, 3, true);
for (let i = 0; i < testLoopCount / 4; ++i)
    shouldBe(test(object, 3, true), referenceWithSecondHalf);

if (numberOfDFGCompiles(test) < 2 || reoptimizationRetryCount(test))
    throw new Error("expected one uncounted recompile, got " + numberOfDFGCompiles(test) + " compiles and a retry count of " + reoptimizationRetryCount(test));
