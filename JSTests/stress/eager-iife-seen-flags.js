//@ runDefault("--useEagerIIFEParsing=true", "--useDollarVM=1", "--useSourceProviderCache=true")

// A function allocates a register for each private name it uses, but only if its parse sees a
// private name use, including one in a nested function body it parses. A lazy parse skips a nested
// function longer than 16 characters, from its parameter list to its closing brace, that the source
// provider cache recorded in an earlier parse. An eagerly parsed IIFE must see private name uses
// exactly when a lazy parse would. The expectations below assume the cache is enabled and survives
// until the functions are compiled. A full GC can discard it, so the test does not run in GC stress
// configurations.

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

var o, iifeWithShortBody, iifeWithLongBody;
class C {
    #x = 1;
    #y = 2;
    // Eagerly parsed during the initial parse, each containing an eagerly parsed IIFE.
    static [(function a() { iifeWithShortBody = a; (function(){0&&o.#x+o.#y})(); return "s"; })()]() { }
    static [(function a() { iifeWithLongBody = a; (function(){0&&o.#x+o.#y;                    })(); return "l"; })()]() { }
    // Parsed lazily, each containing an IIFE that is eagerly parsed then.
    methodWithShortBody() { return (function(){0&&o.#x+o.#y})(); }
    methodWithLongBody() { return (function(){0&&o.#x+o.#y;                    })(); }
}
var c = new C();
c.methodWithShortBody();
c.methodWithLongBody();

check("private names, enclosing IIFE parsed initially",
    $vm.numCalleeLocalsFor(iifeWithShortBody) - $vm.numCalleeLocalsFor(iifeWithLongBody), 2);
check("private names, enclosing function parsed lazily",
    $vm.numCalleeLocalsFor(C.prototype.methodWithShortBody) - $vm.numCalleeLocalsFor(C.prototype.methodWithLongBody), 2);

// A lazy parse of the enclosing function never records `arguments.length` in a nested body, so the
// declared `arguments` variable needs no arguments object.
var argumentsIIFE = (function a() { var arguments; (function () { return arguments.length; })(1); return a; })();
var argumentsNotIIFE = function a() { var arguments; (function () { return arguments.length; })(1); return a; };
argumentsNotIIFE();
check("arguments.length, enclosing IIFE parsed initially", bytecodeSize(argumentsIIFE), bytecodeSize(argumentsNotIIFE));

// A function nested in an IIFE that uses private names the IIFE does not use. A lazy parse of the
// IIFE skips the nested body, so the IIFE needs no private name registers. `(0, function ...)` is not
// recognized as an IIFE, so it is parsed lazily.
var iifeInField, functionExpressionInField, iifeInStaticBlock, functionExpressionInStaticBlock;
class D {
    #x = 1;
    #y = 2;
    a = (function a() { iifeInField = a; function nested() { return 0 && o.#x + o.#y;          } return 1; })();
    b = (0, function b() { functionExpressionInField = b; function nested() { return 0 && o.#x + o.#y;          } return 1; })();
    static {
        (function a() { iifeInStaticBlock = a; var nested = () => 0 && o.#x + o.#y;           })();
        (0, function b() { functionExpressionInStaticBlock = b; var nested = () => 0 && o.#x + o.#y;           })();
    }
}
new D();
check("private names of a nested function, IIFE in a field initializer",
    $vm.numCalleeLocalsFor(iifeInField), $vm.numCalleeLocalsFor(functionExpressionInField));
check("private names of a nested function, IIFE in a static block",
    $vm.numCalleeLocalsFor(iifeInStaticBlock), $vm.numCalleeLocalsFor(functionExpressionInStaticBlock));

// The initial parse reports undeclared private names only if it has seen a private name use,
// including one in a nested body that a lazy parse of an enclosing IIFE would skip.
function checkUndeclaredPrivateName(description, source) {
    try {
        eval(source);
    } catch (e) {
        if (!(e instanceof SyntaxError) || !e.message.includes("undeclared private name"))
            failures.push(`${description}: unexpected ${e}`);
        return;
    }
    failures.push(`${description}: no SyntaxError`);
}
checkUndeclaredPrivateName("undeclared private name, IIFE in IIFE",
    `(function () { (function () { 0 && o.#x;                    })(); })();`);
checkUndeclaredPrivateName("undeclared private name, IIFE in IIFE in IIFE",
    `(function () { (function () { (function () { 0 && o.#x;                    })(); })(); })();`);
checkUndeclaredPrivateName("undeclared private name, function in IIFE",
    `(function () { function nested() { 0 && o.#x;                    } })();`);
checkUndeclaredPrivateName("undeclared private name, function in IIFE in IIFE",
    `(function () { (function () { function nested() { 0 && o.#x;                    } })(); })();`);

if (failures.length)
    throw new Error(failures.join("\n"));
