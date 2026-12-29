//@ requireOptions("--useEagerIIFEParsing=true", "--useDollarVM=1", "--validateBytecode=true")

// Some parses only inspect the resulting tree: syntax checks, and validation of builtins and
// default class constructors, which happens with bytecode validation and in debug builds. No code
// is generated from their trees, so IIFEs must not be eagerly built in them, which would be wasted
// work. Builtin sources and default constructor sources are parenthesized function expressions,
// which look like IIFEs.
//
// This file must not contain IIFEs, so that any eagerly parsed IIFE comes from those parses.

var failures = [];

function checkNoEagerIIFEs(description) {
    var count = $vm.iifeSuccessCount();
    if (count !== 0)
        failures.push(`${description}: ${count} IIFEs were eagerly parsed`);
}

checkNoEagerIIFEs("after startup");

class Derived extends Array { }
new Derived();
checkNoEagerIIFEs("after creating a default derived constructor");

var settled = false;
Promise.resolve(1).then(value => { settled = value === 1; });
drainMicrotasks();
if (!settled)
    failures.push("promise builtins did not run");
checkNoEagerIIFEs("after running promise builtins");

$vm.createBuiltin("(function (a) { return a + 1; })");
checkNoEagerIIFEs("after creating a builtin");

checkScriptSyntax("(function () { var x = 1; return x; })();");
checkNoEagerIIFEs("after checking script syntax");

checkModuleSyntax("export const x = (function () { var y = 1; return y; })();");
checkNoEagerIIFEs("after checking module syntax");

if (failures.length)
    throw new Error(failures.join("\n"));
