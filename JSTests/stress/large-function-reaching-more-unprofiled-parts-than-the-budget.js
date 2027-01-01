//@ $skipModes << :lockdown
//@ if $jitTests then defaultNoEagerRun(*NO_CJIT_OPTIONS) else skip end

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

// A large function that keeps reaching parts it had not run when it was optimized,
// more times than reoptimizations for that reason are left uncounted.
function makePart(prefix, count) {
    let body = "";
    for (let i = 0; i < count; ++i)
        body += `acc = (acc + o.${prefix}${i % 4} * ${i + 1}) % 1000003;\n`;
    return body;
}

const parts = 5;
let source = "var acc = 0;\n" + "for (var i = 0; i < n; ++i) {\n" + makePart("a", 40);
for (let part = 1; part <= parts; ++part)
    source += `if (stage >= ${part}) {\n` + makePart("p" + part + "_", 30) + "}\n";
source += "}\n" + "return acc;";
let test = new Function("o", "n", "stage", source);

let object = { };
for (let i = 0; i < 4; ++i) {
    object["a" + i] = i + 1;
    for (let part = 1; part <= parts; ++part)
        object["p" + part + "_" + i] = part * 10 + i + 0.5;
}

let compiles = 0;
for (let stage = 0; stage <= parts; ++stage) {
    let expected = test({ ...object }, 2, stage);
    for (let i = 0; i < testLoopCount && numberOfDFGCompiles(test) <= compiles; ++i)
        shouldBe(test(object, 2, stage), expected);
    compiles = numberOfDFGCompiles(test);
}

let retries = reoptimizationRetryCount(test);
if (compiles - retries < 2)
    throw new Error("backed off for most newly reached parts: " + compiles + " compiles, retry count " + retries);
if (!retries)
    throw new Error("never backed off after the budget ran out: " + compiles + " compiles");
