function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`expected ${String(expected)} but got ${String(actual)}`);
}

function shouldThrow(func, errorType) {
    let error;
    try {
        func();
    } catch (e) {
        error = e;
    }
    if (!(error instanceof errorType))
        throw new Error(`expected ${errorType.name} but got ${String(error)}`);
}

function isSloppy(source) {
    // `with` is an early SyntaxError in strict mode code.
    new Function(`${source}\nwith ({}) { }`);
    Function(`(() => { ${source}\nwith ({}) { } })`);
    Function(`({ m() { ${source}\nwith ({}) { } } })`);
    Function(`(function* () { ${source}\nwith ({}) { } })`);
    Function(`(async function () { ${source}\nwith ({}) { } })`);

    // A "use strict" directive is an early SyntaxError with non-simple parameters.
    new Function("a = 1", source);

    // Programs and eval code. The tag is not callable, so these throw a TypeError only if they are parsed.
    shouldThrow(() => (0, eval)(`${source}\nwith ({}) { }`), TypeError);
    shouldThrow(() => eval(`${source}\nwith ({}) { }`), TypeError);
    shouldThrow(() => loadString(`${source}\nwith ({}) { }`), TypeError);
}

function isStrict(source) {
    shouldThrow(() => new Function(`${source}\nwith ({}) { }`), SyntaxError);
    shouldThrow(() => new Function("a = 1", source), SyntaxError);
    shouldThrow(() => (0, eval)(`${source}\nwith ({}) { }`), SyntaxError);
    shouldThrow(() => eval(`${source}\nwith ({}) { }`), SyntaxError);
}

for (const quote of ["'", '"']) {
    const useStrict = `${quote}use strict${quote}`;

    isSloppy(`${useStrict}\`x\`;`);
    isSloppy(`${useStrict} \`x\`;`);
    isSloppy(`${useStrict}\`\`;`);
    isSloppy(`${useStrict}\`a\${1}b\${2}c\`;`);
    isSloppy(`${useStrict}\`\${() => { }}\`;`);
    isSloppy(`${useStrict}\`x\`\`y\`;`);

    // No semicolon is inserted before a template literal.
    isSloppy(`${useStrict}\n\`x\`;`);
    isSloppy(`${useStrict} // comment\n\`x\`;`);

    // A tagged template also ends the directive prologue.
    isSloppy(`"a"\`x\`; ${useStrict};`);
    isSloppy(`"a"; ${useStrict}\`x\`;`);
    isSloppy(`"a"\n\`x\`; "b"; ${useStrict};`);

    // Real directives.
    isStrict(`${useStrict};`);
    isStrict(`${useStrict}; \`x\`;`);
    isStrict(`"a"; ${useStrict}; "b"\`x\`;`);
    isStrict(`${useStrict};\n"b"\`x\`;`);
}

// The function is really generated as a sloppy function.
let observedThis;
const sloppy = eval("(function (a = observedThis = this) { 'use strict'`x`; })");
for (let i = 0; i < testLoopCount; ++i) {
    observedThis = undefined;
    shouldThrow(() => sloppy.call(undefined), TypeError);
    shouldBe(observedThis, globalThis);
}

shouldThrow(eval("(function (a, a) { \"use strict\"\n`x`; })"), TypeError);
