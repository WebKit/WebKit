//@ if $jitTests then defaultNoEagerRun(*NO_CJIT_OPTIONS) else skip end

function test(n) {
    var a = 0;
    for (var i = 0; i < n; ++i)
        a += i;
    var o = { x: 1, y: 2 };
    var b = 0;
    for (var j = 0; j < n; ++j)
        b += o.x + j;
    var c = 0;
    for (var k = 0; k < n; ++k)
        c += (k & 1) + o.y;
    var d = 0;
    for (var m = 0; m < n; ++m)
        d += a + m;
    return a + b + c + d;
}
noInline(test);

function alwaysThrows(n) {
    var s = 0;
    for (var i = 0; i < n; ++i)
        s += i;
    return s + undefinedVariable.property;
}
noInline(alwaysThrows);

var n = testLoopCount * 2;
var a = n * (n - 1) / 2;
var expected = a + (n + a) + (n / 2 + 2 * n) + (a * n + a);
for (var i = 0; i < 40; ++i) {
    var result = test(n);
    if (result !== expected)
        throw new Error("bad result " + result + " expected " + expected);
}

for (var i = 0; i < 200; ++i) {
    var caught = false;
    try {
        alwaysThrows(testLoopCount / 10);
    } catch (e) {
        caught = e instanceof ReferenceError;
    }
    if (!caught)
        throw new Error("expected a ReferenceError");
}

if (reoptimizationRetryCount(test) > 1)
    throw new Error("backed off once per newly reached loop: " + reoptimizationRetryCount(test));
