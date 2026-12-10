function shouldMatch(source, matching, notMatching) {
    let regExp = new RegExp(`^${source}$`, "v");
    for (let string of matching) {
        if (!regExp.test(string))
            throw new Error(`${regExp} should match ${JSON.stringify(string)}`);
    }
    for (let string of notMatching) {
        if (regExp.test(string))
            throw new Error(`${regExp} should not match ${JSON.stringify(string)}`);
    }
}

function shouldThrowSyntaxError(source) {
    let error;
    try {
        new RegExp(source, "v");
    } catch (e) {
        error = e;
    }
    if (!(error instanceof SyntaxError))
        throw new Error(`/${source}/v should throw a SyntaxError but got ${error}`);
}

// A set operation in a nested class does not depend on what precedes the nested class.
shouldMatch("[\\d[a&&\\p{L}]]", ["1", "a"], ["b", "&"]);
shouldMatch("[\\p{Lu}[a--b]]", ["A", "a"], ["b", "-"]);
shouldMatch("[a-z[A--B]]", ["a", "z", "A"], ["B", "-"]);
shouldMatch("[[a][b--c]]", ["a", "b"], ["c", "-"]);
shouldMatch("[\\q{xy}[b--c]]", ["xy", "b"], ["c", "x"]);
shouldMatch("[\\d[^a&&\\p{L}]]", ["1", "b"], ["a"]);
shouldMatch("[\\d[[a][b--c]]]", ["1", "a", "b"], ["c"]);
shouldMatch("[\\w--[a--b]]", ["b", "c"], ["a"]);
shouldMatch("[\\w&&[a--b]]", ["a"], ["b", "c"]);

// Unions and empty classes.
shouldMatch("[\\d[ab]c]", ["1", "a", "b", "c"], ["d"]);
shouldMatch("[\\d[]]", ["1"], ["a"]);
shouldMatch("[\\d[\\-a]]", ["1", "-", "a"], ["b"]);

// A set operator in a nested class needs an operand on each side.
for (let prefix of ["", "a", "\\d", "a-z", "[a]", "\\q{xy}", "a--", "\\d&&"]) {
    shouldThrowSyntaxError(`[${prefix}[--a]]`);
    shouldThrowSyntaxError(`[${prefix}[&&a]]`);
    shouldThrowSyntaxError(`[${prefix}[a--]]`);
    shouldThrowSyntaxError(`[${prefix}[a&&]]`);
    shouldThrowSyntaxError(`[${prefix}[\\w--]]`);
    shouldThrowSyntaxError(`[${prefix}[-a]]`);
    shouldThrowSyntaxError(`[${prefix}[-]]`);
}
