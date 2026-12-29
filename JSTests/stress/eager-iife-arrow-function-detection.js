//@ requireOptions("--useEagerIIFEParsing=true", "--useDollarVM=1")

function assertCounts({detected, succeeded}, src) {
    const initialDetected = $vm.iifeDetectionCount();
    const initialSucceeded = $vm.iifeSuccessCount();
    eval(src);
    const actualDetected = $vm.iifeDetectionCount() - initialDetected;
    const actualSucceeded = $vm.iifeSuccessCount() - initialSucceeded;
    if (actualDetected !== detected || actualSucceeded !== succeeded)
        throw new Error(`${JSON.stringify(src)}: expected {detected:${detected}, succeeded:${succeeded}}, got {detected:${actualDetected}, succeeded:${actualSucceeded}}`);
}

// === Arrow function IIFEs with a block body are built eagerly. ===

assertCounts({detected: 1, succeeded: 1}, "(() => { return 1; })();");
assertCounts({detected: 1, succeeded: 1}, "(() => { return 2; }).call(this);");
assertCounts({detected: 1, succeeded: 1}, "(x => { return x; })(3);");
assertCounts({detected: 1, succeeded: 1}, "((x, y) => { return x + y; })(1, 2);");
assertCounts({detected: 1, succeeded: 1}, "(({ a }, [b], ...c) => { return a + b + c.length; })({ a: 1 }, [2], 3, 4);");
assertCounts({detected: 1, succeeded: 1}, "(() => {})();");
assertCounts({detected: 1, succeeded: 1}, "(() => { 'use strict'; return 4; })();");

// Parsing the parameters as an expression first must not hide that the arrow function starts a
// parenthesized expression.
assertCounts({detected: 1, succeeded: 1}, "((a = (1)) => { return a; })();");
assertCounts({detected: 1, succeeded: 1}, "((a = (() => 5)) => { return a(); })();");


// === Not built: expression bodies, async arrow functions, arrow functions not at the start of
// a parenthesized expression. ===

assertCounts({detected: 0, succeeded: 0}, "(() => 6)();");
assertCounts({detected: 0, succeeded: 0}, "(x => ({ x }))(7);");
assertCounts({detected: 0, succeeded: 0}, "(async () => { return 8; })();");
assertCounts({detected: 0, succeeded: 0}, "function callWith(fn) { return fn(); } callWith(() => { return 9; });");
assertCounts({detected: 0, succeeded: 0}, "var f = () => { return 10; }; f();");
assertCounts({detected: 0, succeeded: 0}, "(0, () => { return 11; })();");


// === Nesting. ===

assertCounts({detected: 2, succeeded: 2}, "(() => { return (() => { return 12; })(); })();");
assertCounts({detected: 2, succeeded: 2}, "(() => { return (function() { return 13; })(); })();");
assertCounts({detected: 2, succeeded: 2}, "(function() { return (() => { return 14; })(); })();");


// === In a lazily compiled function: the syntax-checking parse of the script does not detect
// arrow function IIFEs; compiling the function builds it. ===

assertCounts({detected: 1, succeeded: 1}, "function outer() { return (() => { var unused = 0; return 15; })(); } outer();");
