function shouldThrowSyntaxError(source, run = (0, eval)) {
    let error = null;
    try {
        run(source);
    } catch (e) {
        error = e;
    }
    // checkModuleSyntax() throws a string.
    if (!String(error).startsWith("SyntaxError: Cannot modify '"))
        throw new Error(`Expected SyntaxError: ${source}, but got ${error}`);
}

function shouldParse(source) {
    (0, eval)(source);
}

for (const name of ["eval", "arguments"]) {
    for (const target of [name, `(${name})`, `((${name}))`]) {
        for (const loop of [`for (${target} of []);`, `for (${target} in {});`]) {
            shouldThrowSyntaxError(`"use strict"; ${loop}`);
            shouldThrowSyntaxError(`(function () { "use strict"; ${loop} })`);
            shouldThrowSyntaxError(`(function () { "use strict"; return () => { ${loop} } })`);
            shouldThrowSyntaxError(`(class { m() { ${loop} } })`);
            shouldThrowSyntaxError(loop, checkModuleSyntax);

            shouldParse(`(function () { ${loop} })`);
        }

        const loop = `for await (${target} of []);`;
        shouldThrowSyntaxError(`(async function () { "use strict"; ${loop} })`);
        shouldThrowSyntaxError(loop, checkModuleSyntax);

        shouldParse(`(async function () { ${loop} })`);
    }

    // Only a target that is the identifier itself is an error.
    for (const statement of [
        `for (${name}; false;);`,
        `for (${name}.x of []);`,
        `for (${name}[0] in {});`,
        `var o = {}; for (o.${name} of []);`,
        `var o = {}; for (o[${name}] in {});`,
        `var x; for (x of [${name}]);`,
        `var x; for (x in ${name});`,
        `${name}; for (var x of []);`,
        `${name}; var x; for ([x] of []);`,
        `var async; ${name}; for (async in {});`,
        `var x; for (x of []) ${name};`,
    ])
        shouldParse(`(function () { "use strict"; ${statement} })`);

    shouldParse(`(async function () { "use strict"; var async; ${name}; for await (async of []); })`);
}

// Sloppy mode still assigns to the target.
(function () {
    for (arguments of [42]);
    if (arguments !== 42)
        throw new Error(`bad value: ${arguments}`);
})();
