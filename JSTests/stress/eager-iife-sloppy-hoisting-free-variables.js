//@ requireOptions("--useEagerIIFEParsing=true", "--useDollarVM=1")

// In sloppy mode, a function declared in a block is also bound by a var in the enclosing function
// (Annex B.3.3). A lazy parse of a function containing such an IIFE does not apply this rule to the
// IIFE, so it treats a use of the name before the block as a use of the outer variable, which is
// then captured. An eagerly parsed IIFE must leave the enclosing function the same.

var failures = [];

function check(description, actual, expected) {
    if (actual !== expected)
        failures.push(`${description}: expected ${expected}, got ${actual}`);
}

function bytecodeSize(fn) {
    var description = $vm.codeBlockFor(fn);
    var match = description.match(/, (\d+)(?: \([^)]*\))*\]$/);
    if (!match)
        throw new Error(`cannot parse code block description ${description}`);
    return parseInt(match[1]);
}

// The block declares `f` in the first function of each pair and `g` in the second. Either way a
// lazy parse sees `f` in the IIFE as the outer `f`.
function hoistedInLazyFunction() { var f = 1; (function () { f; { function f() { } } })(); return f; }
function notHoistedInLazyFunction() { var f = 1; (function () { f; { function g() { } } })(); return f; }
check("value, enclosing function parsed lazily", hoistedInLazyFunction(), 1);
notHoistedInLazyFunction();
check("enclosing function parsed lazily", bytecodeSize(hoistedInLazyFunction), bytecodeSize(notHoistedInLazyFunction));

var hoistedInIIFE = (function a() { var f = 1; (function () { f; { function f() { } } })(); return a; })();
var notHoistedInIIFE = (function a() { var f = 1; (function () { f; { function g() { } } })(); return a; })();
check("enclosing IIFE parsed initially", bytecodeSize(hoistedInIIFE), bytecodeSize(notHoistedInIIFE));

if (failures.length)
    throw new Error(failures.join("\n"));
