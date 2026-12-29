//@ requireOptions("--useEagerIIFEParsing=true", "--useDollarVM=1")

// The parser parses some constructs twice: the left side of a destructuring assignment is first
// parsed as an expression, and arrow function parameters as a parenthesized expression, which the
// arrow function's own compilation parses again when it is called. Each parse that reaches an IIFE
// builds it, but only the tree of the parse whose code is generated gets generated, once, and the
// IIFE runs as usual.

var failures = [];

function check(description, source, expectedBuilt, expectedGenerated, expectedResult) {
    var builtBefore = $vm.iifeSuccessCount();
    var generatedBefore = $vm.eagerIIFEBytecodeCount();
    var result = eval(source);
    var built = $vm.iifeSuccessCount() - builtBefore;
    var generated = $vm.eagerIIFEBytecodeCount() - generatedBefore;
    if (built !== expectedBuilt)
        failures.push(`${description}: built ${built} IIFEs, expected ${expectedBuilt}`);
    if (generated !== expectedGenerated)
        failures.push(`${description}: generated ${generated} IIFEs, expected ${expectedGenerated}`);
    if (result !== expectedResult)
        failures.push(`${description}: result ${result}, expected ${expectedResult}`);
}

check("plain IIFE",
    `(function () { return 0; })()`, 1, 1, 0);
check("array destructuring",
    `var x; [x = (function () { return 1; })()] = []; x`, 2, 1, 1);
check("nested array destructuring",
    `var x; [[x = (function () { return 2; })()]] = [[]]; x`, 2, 1, 2);
check("arrow default parameter",
    `var f = (x = (function () { return 3; })()) => x; f()`, 2, 1, 3);
check("async arrow default parameter",
    `var out; var f = async (x = (function () { return 4; })()) => { out = x; }; f(); out`, 2, 1, 4);
check("nested arrow default parameters",
    `var f = (a = (b = (function () { return 5; })()) => b) => a(); f()`, 3, 1, 5);
check("in a lazily compiled function",
    `function h() {
        var x;
        [x = (function () { return 6; })()] = [];
        var g = (y = (function () { return x + 1; })()) => y;
        return g();
    }
    h()`, 4, 2, 7);

if (failures.length)
    throw new Error(failures.join("\n"));
