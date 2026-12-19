//@ runDefault("--useEagerIIFEParsing=true", "--useDollarVM=1", "--useSourceProviderCache=false")

// A function that declares `arguments` needs an arguments object if its own body reads
// `arguments.length`. A lazy parse of the function only syntax-checks nested function bodies, and
// a syntax check never records `arguments.length`. An eagerly parsed nested IIFE must not record it
// for the enclosing function either. With the source provider cache disabled, nested bodies are
// never skipped, so this does not depend on the length of the IIFE body.

var failures = [];

function bytecodeSize(fn) {
    var description = $vm.codeBlockFor(fn);
    var match = description.match(/, (\d+)(?: \([^)]*\))*\]$/);
    if (!match)
        throw new Error(`cannot parse code block description ${description}`);
    return parseInt(match[1]);
}

// `(0, function ...)` is not recognized as an IIFE, so it is parsed lazily.
function enclosingIIFE() { var arguments; (function () { return arguments.length; })(1); return 1; }
function enclosingFunctionExpression() { var arguments; (0, function () { return arguments.length; })(1); return 1; }
enclosingIIFE();
enclosingFunctionExpression();
if (bytecodeSize(enclosingIIFE) !== bytecodeSize(enclosingFunctionExpression))
    failures.push(`enclosing function parsed lazily: ${bytecodeSize(enclosingIIFE)} bytes, expected ${bytecodeSize(enclosingFunctionExpression)}`);

var outerIIFE = (function a() { var arguments; (function () { return arguments.length; })(1); return a; })();
var outerFunctionExpression = (0, function a() { var arguments; (0, function () { return arguments.length; })(1); return a; })();
if (bytecodeSize(outerIIFE) !== bytecodeSize(outerFunctionExpression))
    failures.push(`enclosing IIFE parsed initially: ${bytecodeSize(outerIIFE)} bytes, expected ${bytecodeSize(outerFunctionExpression)}`);

if (failures.length)
    throw new Error(failures.join("\n"));
