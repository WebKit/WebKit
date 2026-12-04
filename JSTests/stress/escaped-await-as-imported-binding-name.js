function shouldThrowModuleSyntaxError(source, expected) {
    let error;
    try {
        checkModuleSyntax(source);
    } catch (e) {
        error = e;
    }
    if (String(error) !== expected)
        throw new Error(`\`${source}\`: expected ${expected} but got ${String(error)}`);
}

for (let name of ["await", "aw\\u0061it", "\\u{61}wait"]) {
    for (let source of [
        `import ${name} from "foo";`,
        `import ${name}, { x } from "foo";`,
        `import ${name}, * as x from "foo";`,
        `import x, * as ${name} from "foo";`,
        `import * as ${name} from "foo";`,
        `import { x as ${name} } from "foo";`,
        `import { "x" as ${name} } from "foo";`,
    ])
        shouldThrowModuleSyntaxError(source, "SyntaxError: Cannot use 'await' as an imported binding name.:1");
}

checkModuleSyntax(`import { await as x } from "foo";`);
checkModuleSyntax(`import { "await" as x } from "foo";`);
checkModuleSyntax(`import \\u0061waits from "foo";`);
