//@ requireOptions("--useEagerIIFEParsing=true")

// The instance field initializer of a class declared directly in an IIFE is created with the IIFE's
// source, so its source starts where the IIFE's does. It must compile as the class's initializer
// when the IIFE was built eagerly, including in an enclosing function compiled for both call and
// construct.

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

function makeBase(run) {
    if (run) {
        return (function () {
            class Foo { x = 42; }
            return Foo;
        })();
    }
}
var Foo = makeBase(true);
new makeBase(false);
check("base class field", () => new Foo().x, 42);

function makeDerived(run) {
    if (run) {
        return (function (a, b) {
            class Base { constructor() { this.base = 1; } }
            class Derived extends Base { #p = 2; x = 42; getP() { return this.#p; } }
            var args = arguments;
            return Derived;
        })(1, 2);
    }
}
var Derived = makeDerived(true);
new makeDerived(false);
check("derived class field", () => new Derived().x, 42);
check("derived class private field", () => new Derived().getP(), 2);
check("base constructor of derived class", () => new Derived().base, 1);

if (failures.length)
    throw new Error(failures.join("\n"));
