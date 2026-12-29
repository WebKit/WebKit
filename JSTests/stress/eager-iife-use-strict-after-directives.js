//@ requireOptions("--useEagerIIFEParsing=true", "--useDollarVM=1", "--forceDebuggerBytecodeGeneration=1")

// When "use strict" follows other directives, the parser restarts the directive prologue in strict
// mode. An eagerly parsed IIFE goes through that restart, unlike a lazily parsed function, so its
// directives before "use strict" must still appear only once in the tree. Each statement gets a
// debugger hook, so duplicated directives make the bytecode larger. A hook at the same position as
// the previous one is not emitted, so each case needs two directives before "use strict".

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

// Each IIFE is compared with an identical function that is not immediately invoked.

var iife = (function f() { "a"; "b"; "use strict"; var x = 1; return f; })();
var notIIFE = function f() { "a"; "b"; "use strict"; var x = 1; return f; };
checkSameSize("single-line IIFE", $vm.codeBlockFor(iife), $vm.codeBlockFor(notIIFE()));

var iife2 = (function g() {
    'a';
    "b";
    "use strict";
    return g;
})();
var notIIFE2 = function g() {
    'a';
    "b";
    "use strict";
    return g;
};
checkSameSize("multi-line IIFE", $vm.codeBlockFor(iife2), $vm.codeBlockFor(notIIFE2()));

var bangResult;
!function h() { "a"; "b"; "use strict"; bangResult = h; }();
var notBang = function h() { "a"; "b"; "use strict"; bangResult = h; };
var bangIIFE = bangResult;
notBang();
checkSameSize("! IIFE", $vm.codeBlockFor(bangIIFE), $vm.codeBlockFor(bangResult));

function enclosing() { return (function k() { "a"; "b"; "use strict"; return k; })(); }
var notEnclosed = function k() { "a"; "b"; "use strict"; return k; };
checkSameSize("IIFE in a lazily compiled function", $vm.codeBlockFor(enclosing()), $vm.codeBlockFor(notEnclosed()));

if (failures.length)
    throw new Error(failures.join("\n"));
