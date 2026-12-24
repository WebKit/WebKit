// Arrow function IIFEs that use the bindings arrow functions take from their enclosing code, in
// the contexts where those bindings differ. The same results are expected whether or not the
// IIFEs are built eagerly.

var failures = [];

function check(description, compute, expected) {
    try {
        var actual = compute();
        if (actual !== expected)
            failures.push(`${description}: expected ${expected}, got ${actual}`);
    } catch (e) {
        failures.push(`${description}: threw ${e}`);
    }
}

var receiver = { value: 1, get() { return (() => { return this.value; })(); } };
check("this in a method", () => receiver.get(), 1);

function argumentsOfEnclosing(a, b) {
    return (() => { return arguments.length + arguments[1]; })();
}
check("arguments of the enclosing function", () => argumentsOfEnclosing(1, 10), 12);

function newTargetOfEnclosing() {
    return (() => { return new.target === newTargetOfEnclosing; })();
}
check("new.target of the enclosing function", () => { var o = new newTargetOfEnclosing(); return o instanceof newTargetOfEnclosing; }, true);
check("new.target without new", () => newTargetOfEnclosing(), false);

class Base {
    constructor() { this.fromBase = 2; }
    method() { return 3; }
}
class Derived extends Base {
    constructor() {
        (() => { super(); })();
        this.fromDerived = (() => { return this.fromBase + 1; })();
    }
    method() { return (() => { return super.method() * 2; })(); }
    field = (() => { return this.fromBase * 10; })();
    static staticField = (() => { return this.name; })();
}
check("super() in a derived constructor", () => new Derived().fromDerived, 3);
check("super property in a method", () => new Derived().method(), 6);
check("this in an instance field initializer", () => new Derived().field, 20);
check("this in a static field initializer", () => Derived.staticField, "Derived");

function directEval(x) {
    return (() => { var y = 1; return eval("x + y"); })();
}
check("direct eval", () => directEval(4), 5);

function sloppyFunctionDeclarations() {
    return (() => { { function inner() { return 7; } } return typeof inner === "function" ? inner() : -1; })();
}
check("sloppy-mode function declaration in a block", () => sloppyFunctionDeclarations(), 7);

check("strict mode", () => (() => { "use strict"; try { undeclaredStrictVariable = 1; return false; } catch { return true; } })(), true);

check("closures capturing IIFE variables", () => {
    var getters = (() => { var a = 1, b = 2; return [() => a, () => b]; })();
    return getters[0]() + getters[1]();
}, 3);

check("parameters", () => (({ a, b = 2 }, [c, ...d], e = a + c, ...f) => { return a + b + c + d.length + e + f.length; })({ a: 1 }, [3, 4, 5], undefined, 6, 7), 1 + 2 + 3 + 2 + 4 + 2);

check("parameter default capturing a parameter", () => ((x, f = () => x) => { var x = 2; return f() + x; })(1), 3);

function* generator() {
    yield (() => { return 8; })();
}
check("in a generator", () => generator().next().value, 8);

var asyncResult;
async function asyncFunction() {
    var value = await 9;
    asyncResult = (() => { return value; })();
}
asyncFunction();
drainMicrotasks();
check("in an async function", () => asyncResult, 9);

check("nested arrow functions using this", () => ({ v: 11, f() { return (() => { return (() => { return this.v; })(); })(); } }).f(), 11);

check("arrow function IIFE used twice", () => {
    var results = [];
    for (var i = 0; i < 3; ++i)
        results.push((() => { return i * 2; })());
    return results.join();
}, "0,2,4");

check("the function's toString", () => (() => { return (() => { return 1; }).toString(); })(), "() => { return 1; }");

check("an IIFE in a lazily compiled function", () => {
    function lazy() { return (() => { var unused = 0; return 12; })(); }
    return lazy() + lazy();
}, 24);

if (failures.length)
    throw new Error(failures.join("\n"));
