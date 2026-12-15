//@ requireOptions("--useEagerIIFEParsing=true", "--useDollarVM=1")

// The bytecode of an eagerly built IIFE is generated when the code containing it is generated, before
// the IIFE runs, because the tree lives only as long as the parse that built it. These cases check
// which IIFEs get their bytecode that way, and that the code behaves as it does when the bytecode is
// generated at the first call.

function assert(condition, message) {
    if (!condition)
        throw new Error(message);
}

function counts(src) {
    const built = $vm.iifeSuccessCount();
    const generated = $vm.eagerIIFEBytecodeCount();
    const result = (0, eval)(src);
    return { built: $vm.iifeSuccessCount() - built, generated: $vm.eagerIIFEBytecodeCount() - generated, result };
}

function assertCounts(src, built, generated, result) {
    const actual = counts(src);
    assert(actual.built === built && actual.generated === generated,
        `${JSON.stringify(src)}: expected {built:${built}, generated:${generated}}, got {built:${actual.built}, generated:${actual.generated}}`);
    if (result !== undefined)
        assert(actual.result === result, `${JSON.stringify(src)}: expected result ${result}, got ${actual.result}`);
}

// A top-level IIFE, and IIFEs nested in it, are generated with the code that contains them.
assertCounts("(function() { return 1; })();", 1, 1, 1);
assertCounts("(function() { return (function() { return 2; })(); })();", 2, 2, 2);
assertCounts("(function() { return !function() { return 3; }(); })();", 2, 2, false);
assertCounts("(() => { return (() => { return 4; })(); })();", 2, 2, 4);
assertCounts("var t; t = 0, function() { t = 5; }(), t;", 1, 1, 5);

// A parenthesized function that is never called is built and generated too.
assertCounts("var f = (function() { return 6; }); 0;", 1, 1, 0);

// An IIFE in a function that has not run is neither built nor generated until that function is
// compiled.
{
    const before = counts("var g = function() { return (function() { return 7; })(); }; 0;");
    assert(before.built === 0 && before.generated === 0, `g: expected nothing before the call, got ${JSON.stringify(before)}`);
    const builtBeforeCall = $vm.iifeSuccessCount();
    const generatedBeforeCall = $vm.eagerIIFEBytecodeCount();
    assert(g() === 7, "g() should return 7");
    assert($vm.iifeSuccessCount() - builtBeforeCall === 1, "g's IIFE should be built when g is compiled");
    assert($vm.eagerIIFEBytecodeCount() - generatedBeforeCall === 1, "g's IIFE should be generated when g is compiled");
}

// Variables of the enclosing code are still in their temporal dead zone when the IIFE runs before
// their declaration.
assertCounts(`
    (function() {
        let caught = false;
        (function() { try { later; } catch (e) { caught = e instanceof ReferenceError; } })();
        let later = 1;
        return caught && later === 1;
    })();
`, 2, 2, true);

// An IIFE after the declaration reads the variable.
assertCounts(`
    (function() {
        const value = 8;
        return (function() { return value; })();
    })();
`, 2, 2, 8);

// Arrow IIFEs see the enclosing `this` and `arguments`.
assertCounts(`
    (function() {
        return (() => { return this.x + arguments[0]; })();
    }).call({ x: 9 }, 1);
`, 2, 2, 10);

// An arrow IIFE in a method reads the class's private names and calls super. The class is in eval
// code, which the on-disk bytecode cache does not store, so even in the bytecode-cache test mode the
// method is compiled when it is called.
{
    const Derived = (0, eval)(`
        class Base { base() { return 11; } }
        class Derived extends Base {
            #secret = 12;
            method() { return (() => { return this.#secret + super.base(); })(); }
        }
        Derived;
    `);
    const generated = $vm.eagerIIFEBytecodeCount();
    assert(new Derived().method() === 23, "private names and super in an arrow IIFE");
    assert($vm.eagerIIFEBytecodeCount() - generated === 1, "the arrow IIFE should be generated when the method is compiled");
}

// Deeply nested IIFEs produce the right result, including when the stack is too short to generate
// all of them with the outermost one. The depth is what a 1.5 MB stack allows in a debug build
// whether or not the IIFEs are built eagerly.
{
    let src = "0";
    for (let i = 0; i < 100; ++i)
        src = `(function() { return 1 + ${src}; })()`;
    assert(eval(src) === 100, "deeply nested IIFEs");
}
