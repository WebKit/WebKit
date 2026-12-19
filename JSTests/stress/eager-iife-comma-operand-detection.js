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

function a() { }
function b() { }

// === A function expression among the operands of a comma expression in an expression statement,
// whose values are discarded, is built eagerly. ===

assertCounts({detected: 1, succeeded: 1}, "a(), function() { return 1; }();");
assertCounts({detected: 2, succeeded: 2}, "a(), function() { return 2; }(), function() { return 3; }(), b();");
assertCounts({detected: 1, succeeded: 1}, "(a(), b()), function() { return 4; }();");
assertCounts({detected: 1, succeeded: 1}, "a(), function() { return 5; }.call(this);");

// TypeScript enums, as minifiers combine them.
assertCounts({detected: 2, succeeded: 2}, "var E, F; !function(e) { e[e.A = 0] = 'A'; }(E || (E = {})), function(e) { e[e.B = 0] = 'B'; }(F || (F = {}));");


// === Not built: comma expressions whose value is used, and other lists. ===

assertCounts({detected: 0, succeeded: 0}, "var x = (0, function() { return 6; }); x();");
assertCounts({detected: 0, succeeded: 0}, "var y; y = (a(), function() { return 7; });");
assertCounts({detected: 0, succeeded: 0}, "function z() { return a(), function() { return 8; }; } z();");
assertCounts({detected: 0, succeeded: 0}, "a(1, function() { return 9; });");
assertCounts({detected: 0, succeeded: 0}, "var arr = [a, function() { return 10; }];");
assertCounts({detected: 0, succeeded: 0}, "var p = 1, q = function() { return 11; }();");
assertCounts({detected: 0, succeeded: 0}, "for (var i = 0; i < 1; ++i, function() { return 12; }()) { }");


// === In a lazily compiled function: the syntax-checking parse of the script does not detect
// these; compiling the function builds it. ===

assertCounts({detected: 1, succeeded: 1}, "function outer() { a(), function() { var unused = 0; return 13; }(); } outer();");
