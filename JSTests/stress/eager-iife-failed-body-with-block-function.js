//@ requireOptions("--useEagerIIFEParsing=true")

// A sloppy-mode function declared in a block inside an IIFE body is an Annex B.3.3 hoisting
// candidate. If the body then fails to parse, the parse must report the syntax error. Each case
// below is a syntax error.

function check(source) {
    try {
        eval(source);
    } catch (e) {
        if (e instanceof SyntaxError)
            return;
        throw new Error(`${JSON.stringify(source)}: expected SyntaxError, got ${e}`);
    }
    throw new Error(`${JSON.stringify(source)}: expected SyntaxError`);
}

// Parse fails after a block function declaration.
check(`(function () { { function f() { } } )`);
check(`!function () { { function f() { } } @`);
check(`(function () { if (1) { function f() { } } @ })`);
// A block function nested two IIFEs deep, inner IIFE fails.
check(`(function () { (function () { { function f() { } } ) })()`);
// Parse succeeds past the block function but fails at the end of input.
check(`(function () { { function f() { } }`);
