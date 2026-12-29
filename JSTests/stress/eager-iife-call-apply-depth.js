//@ requireOptions("--useEagerIIFEParsing=true", "--useDollarVM=1")

// The bytecode for x.call(...) and x.apply(...) depends on how deeply such calls are nested in
// their arguments. Calls inside a function in the arguments do not count, so an IIFE in the
// arguments must not change the enclosing call's bytecode, whether or not the IIFE body contains
// nested calls. Each case compares an IIFE with nested calls to one with plain calls.

var failures = [];

function bytecodeSize(codeBlockDescription) {
    var match = codeBlockDescription.match(/, (\d+)(?: \([^)]*\))*\]$/);
    if (!match)
        throw new Error(`cannot parse code block description ${codeBlockDescription}`);
    return parseInt(match[1]);
}

function checkSameSize(description, actual, expected) {
    var actualSize = bytecodeSize(actual);
    var expectedSize = bytecodeSize(expected);
    if (actualSize !== expectedSize)
        failures.push(`${description}: expected bytecode size ${expectedSize}, got ${actualSize}`);
}

function f() { return 1; }
function g() { return 1; }

function callWithNestedCalls() {
    return f.call(null, (function () { return f.call(null, f.call(null, f.call(null, 1))); })());
}
function callWithPlainCalls() {
    return f.call(null, (function () { return g(null, g(null, g(null, 1))); })());
}
callWithNestedCalls();
callWithPlainCalls();
checkSameSize(".call", $vm.codeBlockFor(callWithNestedCalls), $vm.codeBlockFor(callWithPlainCalls));

function applyWithNestedCalls() {
    return f.apply(null, [(function () { return f.apply(null, [f.apply(null, [f.apply(null, [1])])]); })()]);
}
function applyWithPlainCalls() {
    return f.apply(null, [(function () { return g(null, [g(null, [g(null, [1])])]); })()]);
}
applyWithNestedCalls();
applyWithPlainCalls();
checkSameSize(".apply", $vm.codeBlockFor(applyWithNestedCalls), $vm.codeBlockFor(applyWithPlainCalls));

var evalWithNestedCalls = eval('f.call(null, (function () { return f.call(null, f.call(null, f.call(null, 1))); })()); $vm.codeBlockFor($vm.codeBlockForFrame(0))');
var evalWithPlainCalls = eval('f.call(null, (function () { return g(null, g(null, g(null, 1))); })()); $vm.codeBlockFor($vm.codeBlockForFrame(0))');
checkSameSize("eval code", evalWithNestedCalls, evalWithPlainCalls);

if (failures.length)
    throw new Error(failures.join("\n"));
