//@ if $jitTests then defaultNoEagerRun(*NO_CJIT_OPTIONS) else skip end

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

// A large function whose parts start running one after another, each after the
// function has been optimized without having seen it.
function makePart(prefix, count) {
    let body = "";
    for (let i = 0; i < count; ++i)
        body += `acc = (acc + o.${prefix}${i % 4} * ${i + 1}) % 1000003;\n`;
    return body;
}

let source = "var acc = 0;\n" + "for (var i = 0; i < n; ++i) {\n" + makePart("a", 60);
for (let part = 1; part <= 3; ++part)
    source += `if (stage >= ${part}) {\n` + makePart("p" + part + "_", 40) + "}\n";
source += "}\n" + "return acc;";
let test = new Function("o", "n", "stage", source);

let object = { };
for (let i = 0; i < 4; ++i) {
    object["a" + i] = i + 1;
    for (let part = 1; part <= 3; ++part)
        object["p" + part + "_" + i] = part * 10 + i + 0.5;
}

for (let stage = 0; stage <= 3; ++stage) {
    let expected = test({ ...object }, 2, stage);
    for (let i = 0; i < testLoopCount / 4; ++i)
        shouldBe(test(object, 2, stage), expected);
}

if (reoptimizationRetryCount(test) > 1)
    throw new Error("backed off once per newly reached part: " + reoptimizationRetryCount(test));
