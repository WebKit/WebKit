function assert(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

const recursive = async function named(n) {
    await 0;
    if (n)
        return named(n - 1);
    return named;
};

const notReferenced = async function unused(a) {
    await 0;
    return a + 1;
};

const viaEval = async function evaluated(a) {
    await 0;
    return eval("evaluated");
};

const generator = function* gen(a) {
    yield gen;
    yield a;
};

const arrowInside = async function outer(a) {
    await 0;
    return (() => outer)();
};

const sloppyBodyAssignment = Function(`return async function self(a) { await 0; self = 42; return self; };`)();
const nested = async function n(a) { await 0; return (function () { return function () { return n; }; })()(); };
const generatorArrow = function* gg(a) { yield (() => { return { k: gg }; })().k; };
const asyncGenerator = async function* ag(a) { await 0; yield ag; };
const defaultParameterClosure = async function q(a = () => q) { await 0; return a(); };

let shorthandTarget = "outer";
const shorthandForOf = async function shorthandTarget(a) {
    await 0;
    for ({ shorthandTarget } of [{ shorthandTarget: "item" }]) { }
};
let generatorShorthandTarget = "outer";
const generatorShorthandForOf = function* generatorShorthandTarget(a) {
    for ({ generatorShorthandTarget } of [{ generatorShorthandTarget: "item" }]) { }
};
let shorthandAfterDefaultTarget = "outer";
const shorthandAfterDefault = async function shorthandAfterDefaultTarget(a) {
    await 0;
    let other;
    ({ other = 0, shorthandAfterDefaultTarget } = { shorthandAfterDefaultTarget: "item" });
};

const asyncDefaultParameter = async function p(a = p) { await 0; return a; };
const generatorDefaultParameter = function* g(a = g) { yield a; };
const asyncGeneratorDefaultParameter = async function* h(a = h) { yield a; };
const sloppyDefaultParameterAssignment = async function s(a = (s = 1, s)) { await 0; return a; };
const strictDefaultParameterAssignment = (function () {
    "use strict";
    return async function t(a = (t = 1)) { await 0; return a; };
})();

let results = [];
async function driver() {
    for (let i = 0; i < testLoopCount; ++i) {
        assert(await recursive(2), recursive);
        assert(await notReferenced(i), i + 1);
        assert(await viaEval(i), viaEval);
        assert(await arrowInside(i), arrowInside);
        let iterator = generator(i);
        assert(iterator.next().value, generator);
        assert(iterator.next().value, i);

        assert(await sloppyBodyAssignment(i), sloppyBodyAssignment);
        assert(await nested(i), nested);
        assert(generatorArrow(i).next().value, generatorArrow);
        assert((await asyncGenerator(i).next()).value, asyncGenerator);
        assert(await defaultParameterClosure(), defaultParameterClosure);
        await shorthandForOf(i);
        assert(shorthandTarget, "outer");
        generatorShorthandForOf(i).next();
        assert(generatorShorthandTarget, "outer");
        await shorthandAfterDefault(i);
        assert(shorthandAfterDefaultTarget, "outer");

        assert(await asyncDefaultParameter(), asyncDefaultParameter);
        assert(generatorDefaultParameter().next().value, generatorDefaultParameter);
        assert((await asyncGeneratorDefaultParameter().next()).value, asyncGeneratorDefaultParameter);
        assert(await sloppyDefaultParameterAssignment(), sloppyDefaultParameterAssignment);
        let error = null;
        try {
            await strictDefaultParameterAssignment();
        } catch (e) {
            error = e;
        }
        assert(error instanceof TypeError, true);
    }
    results.push("done");
}

driver().catch((error) => { print(String(error)); $vm.abort(); });
drainMicrotasks();
assert(results.length, 1);
