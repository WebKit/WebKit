//@ requireOptions("--useEagerIIFEParsing=true", "--useDollarVM=1")

// A function body can end at the end of the input instead of at a closing brace. The parse then
// fails, so an IIFE with such a body must not be built.

var failures = [];

function check(description, source, expectedBuilt) {
    var builtBefore = $vm.iifeSuccessCount();
    try {
        eval(source);
        failures.push(`${description}: no SyntaxError`);
    } catch (e) {
        if (!(e instanceof SyntaxError))
            failures.push(`${description}: unexpected ${e}`);
    }
    var built = $vm.iifeSuccessCount() - builtBefore;
    if (built !== expectedBuilt)
        failures.push(`${description}: built ${built} IIFEs, expected ${expectedBuilt}`);
}

check("( IIFE", `(function () { return 1;`, 0);
check("! IIFE", `!function () { return 1;`, 0);
check("IIFE in an IIFE", `(function () { (function () { return 1; `, 0);
// The nested IIFE is complete, and built before the parse fails.
check("IIFE containing an IIFE", `(function () { (function () { return 1; })();`, 1);

if (failures.length)
    throw new Error(failures.join("\n"));
