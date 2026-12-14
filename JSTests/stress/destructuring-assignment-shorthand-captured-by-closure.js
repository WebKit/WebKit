function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function forOfLet() {
    let x = 1;
    (() => { for ({ x } of [{ x: 2 }]) { } })();
    return x;
}

function forInLet() {
    let x = 1;
    (() => { for ({ x } in { a: 1 }) { } })();
    return x;
}

function nestedInObject() {
    let x = 1;
    (() => { for ({ a: { x } } of [{ a: { x: 2 } }]) { } })();
    return x;
}

function nestedInArray() {
    let x = 1;
    (() => { for ([{ x }] of [[{ x: 2 }]]) { } })();
    return x;
}

function constTarget() {
    const x = 1;
    let error = null;
    try {
        (() => { for ({ x } of [{ x: 2 }]) { } })();
    } catch (e) {
        error = e;
    }
    return error instanceof TypeError && x === 1;
}

function afterDefaultValue() {
    let x = 1;
    (() => { let y; ({ y = 0, x } = { x: 2 }); })();
    return x;
}

function afterNestedDefaultValue() {
    let x = 1;
    (() => { let y; [{ y = 0 }, { x }] = [{}, { x: 2 }]; })();
    return x;
}

function forOfAfterDefaultValue() {
    let x = 1;
    (() => { let y; for ({ y = 0, x } of [{ x: 2 }]) { } })();
    return x;
}

var functionName = "global";
const namedFunctionExpression = function functionName() {
    (() => { for ({ functionName } of [{ functionName: "item" }]) { } })();
    return functionName;
};

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(forOfLet(), 2);
    shouldBe(forInLet(), undefined);
    shouldBe(nestedInObject(), 2);
    shouldBe(nestedInArray(), 2);
    shouldBe(constTarget(), true);
    shouldBe(afterDefaultValue(), 2);
    shouldBe(afterNestedDefaultValue(), 2);
    shouldBe(forOfAfterDefaultValue(), 2);
    shouldBe(namedFunctionExpression(), namedFunctionExpression);
    shouldBe(functionName, "global");
}
