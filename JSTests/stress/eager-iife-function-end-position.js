//@ requireOptions("--useEagerIIFEParsing=true")

// An error thrown while disposing a `using` resource at the end of a function is reported at the
// end of that function. Eagerly parsed IIFEs must report the same position as lazily parsed ones.

var failures = [];

function checkPosition(description, error, expectedLine, expectedColumn) {
    var frame = error.stack.split("\n")[1];
    var match = frame.match(/:(\d+):(\d+)$/);
    if (!match) {
        failures.push(`${description}: cannot parse stack frame ${frame}`);
        return;
    }
    var position = `${match[1]}:${match[2]}`;
    if (position !== `${expectedLine}:${expectedColumn}`)
        failures.push(`${description}: expected ${expectedLine}:${expectedColumn}, got ${position}`);
}

function checkFunctionEndPosition(description, run, expectedLine, expectedColumn) {
    try {
        run();
        failures.push(`${description}: no exception`);
    } catch (e) {
        checkPosition(description, e, expectedLine, expectedColumn);
    }
}

function throwingResource() {
    return { [Symbol.dispose]() { throw new Error("dispose"); } };
}

try {
    (function () {
        using r = throwingResource();
        var y = 1;
    })();
    failures.push("top-level IIFE: no exception");
} catch (e) {
    checkPosition("top-level IIFE", e, 37, 6);
}

checkFunctionEndPosition("multi-line IIFE", () => {
    (function () {
        using r = throwingResource();
        var y = 1;
    })();
}, 47, 6);

checkFunctionEndPosition("single-line IIFE", () => {
    (function () { using r = throwingResource(); var y = 1; })();
}, 51, 62);

checkFunctionEndPosition("! IIFE", () => {
    !function () {
        using r = throwingResource();
        var y = 1;
    }();
}, 58, 6);

function enclosing() {
    (function () {
        using r = throwingResource();
        var y = 1;
    })();
}
checkFunctionEndPosition("IIFE in a lazily compiled function", enclosing, 65, 6);

if (failures.length)
    throw new Error(failures.join("\n"));
