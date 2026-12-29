//@ runDefault("--useEagerIIFEParsing=true", "--useDollarVM=1", "--useSourceProviderCache=true")

// Two full collections discard the source provider cache entries recorded when this script was
// parsed. A method compiled after that parses the functions nested in it instead of skipping them,
// so it allocates registers for the private names those functions use. An IIFE in the method, built
// eagerly then, must still pass the private name uses of the functions nested in it on to the
// method. `(0, function ...)` is not recognized as an IIFE, so it is parsed lazily.

var failures = [];

function check(description, actual, expected) {
    if (actual !== expected)
        failures.push(`${description}: expected ${expected}, got ${actual}`);
}

class C {
    #x = 1;
    #y = 2;
    nestedFunctionInIIFE() { return (function () { function inner(o) { return 0 && o.#x + o.#y; } return inner; })(); }
    nestedFunctionInFunction() { return (0, function () { function inner(o) { return 0 && o.#x + o.#y; } return inner; })(); }
    IIFEInIIFE(o) { return (function () { return (function () { return 0 && o.#x + o.#y; })(); })(); }
    IIFEInFunction(o) { return (0, function () { return (function () { return 0 && o.#x + o.#y; })(); })(); }
}

gc();
gc();

var c = new C();
c.nestedFunctionInIIFE();
c.nestedFunctionInFunction();
c.IIFEInIIFE(c);
c.IIFEInFunction(c);

check("function nested in an IIFE",
    $vm.numCalleeLocalsFor(C.prototype.nestedFunctionInIIFE), $vm.numCalleeLocalsFor(C.prototype.nestedFunctionInFunction));
check("IIFE nested in an IIFE",
    $vm.numCalleeLocalsFor(C.prototype.IIFEInIIFE), $vm.numCalleeLocalsFor(C.prototype.IIFEInFunction));

if (failures.length)
    throw new Error(failures.join("\n"));
