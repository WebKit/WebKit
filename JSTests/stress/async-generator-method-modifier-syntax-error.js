function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`expected ${expected} but got ${actual}`);
}

function shouldThrowSyntaxError(source) {
    let error = null;
    try {
        (0, eval)(source);
    } catch (e) {
        error = e;
    }
    if (!(error instanceof SyntaxError))
        throw new Error(`expected a SyntaxError for: ${source}`);
}

for (const modifier of ["*", "async", "async *"]) {
    for (const expression of [
        `{ ${modifier} a: 1 }`,
        `{ ${modifier} "a": 1 }`,
        `{ ${modifier} if: 1 }`,
        `{ ${modifier} get: 1 }`,
        `{ ${modifier} async: 1 }`,
        `{ ${modifier} __proto__: null }`,
        `class { ${modifier} async a() { } }`,
        `class { ${modifier} async *a() { } }`,
        `class { ${modifier} async #a() { } }`,
        `class { ${modifier} async ["a"]() { } }`,
        `class { static ${modifier} async a() { } }`,
    ]) {
        shouldThrowSyntaxError(`(${expression});`);
        shouldThrowSyntaxError(`function f() { (${expression}); }`);
    }
}

// These are still valid.
const AsyncGeneratorFunction = (async function* () { }).constructor;
for (const name of ["a", "if", "get", "async"]) {
    shouldBe(eval(`({ async *${name}() { } })`)[name].constructor, AsyncGeneratorFunction);
    shouldBe(eval(`(class { async *${name}() { } })`).prototype[name].constructor, AsyncGeneratorFunction);
    shouldBe(eval(`(class { static async *${name}() { } })`)[name].constructor, AsyncGeneratorFunction);
}
shouldBe({ async *a() { }, async: 1 }.async, 1);
shouldBe(class { async *a() { } async b() { } }.prototype.b.constructor.name, "AsyncFunction");
