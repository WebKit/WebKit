function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function capturedThroughBlocks() {
    let a = 1;
    var b = 10;
    const closures = [];
    if (a) {
        { { closures.push(() => a + b); } }
    }
    for (;;) {
        { closures.push(function () { return a * b; }); }
        break;
    }
    while (true) { { if (b) { closures.push(() => { { return b - a; } }); } } break; }
    a = 2;
    b = 20;
    return closures.map((f) => f());
}

function shadowedInInnerBlock() {
    let x = "outer";
    const closures = [];
    {
        { closures.push(() => x); }
        {
            let x = "inner";
            { closures.push(() => x); }
        }
        { closures.push(() => x); }
    }
    x = "outer2";
    return closures.map((f) => f()).join(",");
}

function arrowArgumentsThroughBlocks() {
    return (() => { { { return arguments[0] + arguments.length; } } })();
}

function catchParameterUsedInNestedBlock() {
    let result;
    try {
        throw 42;
    } catch (e) {
        { { result = () => e; } }
    }
    return result();
}

function evalInNestedBlock() {
    let v = 5;
    { { return eval("v + 1"); } }
}

function lazyInner() {
    let counter = 0;
    function inner() {
        { { if (counter < 100) { { counter++; } } } }
        return counter;
    }
    return inner;
}

function parameterDefaultWithBlocks(a, f = () => { { { return a; } } }) {
    a = "changed";
    return f();
}

function sloppyFunctionInBlock() {
    let y = 7;
    { { function g() { { return y; } } } }
    y = 8;
    return g();
}

class WithPrivate {
    #p = 3;
    m() {
        { { return () => { { return this.#p; } }; } }
    }
}

function arrowCandidateReverted() {
    let z = 1;
    const closure = ((a = (() => { { { return z; } } })) => a)();
    const r = (z);
    z = 100;
    return r + closure();
}

function emptyAndSequentialBlocks(flag) {
    let sum = 0;
    let factor = 2;
    {}
    { {} }
    if (flag) { sum += factor; }
    if (flag) { sum += factor; }
    if (flag) { sum += factor; }
    if (flag) { sum += factor; }
    if (flag) { sum += factor; }
    if (flag) { sum += factor; }
    if (flag) { sum += factor; }
    if (flag) { sum += factor; }
    const getter = () => { { return sum + factor; } };
    factor = 3;
    return getter();
}

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(capturedThroughBlocks().join(","), "22,40,18");
    shouldBe(shadowedInInnerBlock(), "outer2,inner,outer2");
    shouldBe(arrowArgumentsThroughBlocks(5, 6), 7);
    shouldBe(catchParameterUsedInNestedBlock(), 42);
    shouldBe(evalInNestedBlock(), 6);
    const inner = lazyInner();
    inner();
    shouldBe(inner(), 2);
    shouldBe(parameterDefaultWithBlocks("orig"), "changed");
    shouldBe(sloppyFunctionInBlock(), 8);
    shouldBe(new WithPrivate().m()(), 3);
    shouldBe(arrowCandidateReverted(), 101);
    shouldBe(emptyAndSequentialBlocks(true), 19);
}

for (let i = 0; i < 20; ++i) {
    const source = `
        function outer${i}() {
            let captured = ${i};
            { { if (captured >= 0) { { var f = () => { { return captured; } }; } } } }
            captured++;
            return f;
        }
        outer${i}()();
    `;
    shouldBe(eval(source), i + 1);
    shouldBe((0, eval)(source), i + 1);
}

{
    const blocks = "{ if (flag) { total += step; } }".repeat(200);
    const manyBlocksSource = `
        function manyBlocks(flag) {
            let total = 0;
            let step = 1;
            function inner() {
                ${blocks}
                return () => { { return total + step; } };
            }
            const fn = inner();
            step = 5;
            return fn();
        }
        manyBlocks(true);
    `;
    shouldBe(eval(manyBlocksSource), 205);
}

{
    const cachedArrowArgsSource = `
        function outerArrowArgs() {
            const make = () => {
                { { return arguments[0] + arguments[1]; } }
            };
            return make;
        }
        outerArrowArgs(10, 32)();
    `;
    shouldBe(eval(cachedArrowArgsSource), 42);
}

function shouldThrowSyntaxError(code) {
    let threw = false;
    try {
        new Function(code);
    } catch (e) {
        if (e instanceof SyntaxError)
            threw = true;
        else
            throw e;
    }
    shouldBe(threw, true);
}

shouldThrowSyntaxError("function outer() { function inner() { if (true) { var x = 1; } let x = 2; } }");
shouldThrowSyntaxError("function outer() { function inner() { let x = 2; if (true) { var x = 1; } } }");
shouldThrowSyntaxError("function outer() { function inner() { { var x = 1; let x = 2; } } }");
shouldThrowSyntaxError("function outer() { function inner() { try {} catch (e) { let e = 1; } } }");
shouldThrowSyntaxError("function outer() { function inner() { try {} catch ({ e }) { var e = 1; } } }");
shouldThrowSyntaxError("function outer() { function* inner(a) { let a = 1; } }");
shouldThrowSyntaxError("function outer() { 'use strict'; function inner(a, a) {} }");
shouldThrowSyntaxError("function outer() { function inner() { { let x = 1; let x = 2; } } }");
shouldThrowSyntaxError("function outer() { function inner() { { function f() {} let f = 1; } } }");
shouldThrowSyntaxError("function outer() { 'use strict'; function inner() { { function f() {} function f() {} } } }");

new Function("function outer() { function inner() { try {} catch (e) { var e = 1; } } }");
new Function("function outer() { function inner(a) { { var a = 1; } } }");
new Function("function outer() { function inner() { { function f() {} function f() {} } } }");
