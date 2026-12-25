//@ skip if not $jitTests
//@ $skipModes << :no_cjit_validate_phases
//@ $skipModes << :enhanced_security
// A call that has only ever thrown has no profiled result. Optimized code that exits before every such
// call never runs and never fills the profile, so it keeps exiting after each recompile.

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function assertDFGCompilesBounded(fn, name) {
    if (typeof numberOfDFGCompiles === "function" && $vm.useJIT() && numberOfDFGCompiles(fn) > 4)
        throw new Error(name + " recompiled " + numberOfDFGCompiles(fn) + " times");
}

let shouldThrow = true;
function consume(token) {
    if (shouldThrow)
        throw new SyntaxError("unexpected " + token);
    return token + "!";
}
noInline(consume);

function parsePreIncrement(token) {
    let result = consume(token);
    return result.length;
}
noInline(parsePreIncrement);

function backtrackingScope(token) {
    try {
        return parsePreIncrement(token);
    } catch (e) {
        return -1;
    }
}
noInline(backtrackingScope);

for (let i = 0; i < testLoopCount * 10; ++i)
    shouldBe(backtrackingScope("x"), -1);

shouldThrow = false;
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(backtrackingScope("++"), 3);

shouldThrow = true;
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(backtrackingScope("y"), -1);

assertDFGCompilesBounded(parsePreIncrement, "parsePreIncrement");

// Host functions that only ever threw must keep ForceOSRExit so intrinsics do not reshape arguments before throwing.
function pushToFrozen(array, value) {
    return array.push(value);
}
noInline(pushToFrozen);

{
    let frozen = Object.freeze([1, 2, 3]);
    let initialMode = $vm.indexingMode(frozen);
    for (let i = 0; i < testLoopCount; ++i) {
        let threw = false;
        try {
            pushToFrozen(frozen, "x");
        } catch (e) {
            threw = e instanceof TypeError;
        }
        shouldBe(threw, true);
    }
    shouldBe($vm.indexingMode(frozen), initialMode);
}

// Polymorphic all-JS throwing call site should not recompile repeatedly.
let polyShouldThrow = true;
function polyThrowA(token) {
    if (polyShouldThrow)
        throw new SyntaxError("a:" + token);
    return token.length + 1;
}
noInline(polyThrowA);

function polyThrowB(token) {
    if (polyShouldThrow)
        throw new SyntaxError("b:" + token);
    return token.length + 2;
}
noInline(polyThrowB);

function callPolyJS(fn, token) {
    let result = fn(token);
    return result + 10;
}
noInline(callPolyJS);

function callPolyJSWrapper(fn, token) {
    try {
        return callPolyJS(fn, token);
    } catch (e) {
        return -1;
    }
}
noInline(callPolyJSWrapper);

for (let i = 0; i < testLoopCount; ++i)
    shouldBe(callPolyJSWrapper((i & 1) ? polyThrowA : polyThrowB, "x"), -1);

polyShouldThrow = false;
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(callPolyJSWrapper((i & 1) ? polyThrowA : polyThrowB, "xx"), (i & 1) ? 13 : 14);

polyShouldThrow = true;
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(callPolyJSWrapper((i & 1) ? polyThrowA : polyThrowB, "y"), -1);

assertDFGCompilesBounded(callPolyJS, "callPolyJS");

// Polymorphic mixed JS + host throwing call site must keep ForceOSRExit.
function alwaysThrowsJS(value) {
    throw new TypeError("js:" + value);
}
noInline(alwaysThrowsJS);

function callMixed(receiver, value) {
    return receiver.push(value);
}
noInline(callMixed);

{
    let frozen = Object.freeze([1, 2, 3]);
    let initialMode = $vm.indexingMode(frozen);
    let jsObj = { push: alwaysThrowsJS };

    for (let i = 0; i < testLoopCount; ++i) {
        let threw = false;
        try {
            callMixed((i & 1) ? jsObj : frozen, "x");
        } catch (e) {
            threw = e instanceof TypeError;
        }
        shouldBe(threw, true);
    }
    shouldBe($vm.indexingMode(frozen), initialMode);
}

// Statically refined constant host callee inside an inlined helper whose Baseline IC only saw a throwing JS callee.
function inlinedHelper(guard, obj, value) {
    guard();
    return obj.m(value);
}

function noopGuard() { }
noInline(noopGuard);

let triggerRefined = false;
function refinedGuard() {
    if (!triggerRefined)
        throw new Error("skip");
}
noInline(refinedGuard);

{
    let frozen = Object.freeze([1, 2, 3]);
    let initialMode = $vm.indexingMode(frozen);
    let jsHolder = [1, 2, 3];
    jsHolder.m = alwaysThrowsJS;
    let boundPush = Array.prototype.push.bind(frozen);
    let hostHolder = [1, 2, 3];
    hostHolder.m = boundPush;

    for (let i = 0; i < testLoopCount; ++i) {
        try {
            inlinedHelper(noopGuard, jsHolder, "x");
        } catch (e) { }
    }

    function outerRefined(guard) {
        try {
            return inlinedHelper(guard, hostHolder, "x");
        } catch (e) {
            return -1;
        }
    }
    noInline(outerRefined);

    for (let i = 0; i < testLoopCount; ++i)
        shouldBe(outerRefined(refinedGuard), -1);

    triggerRefined = true;
    for (let i = 0; i < testLoopCount; ++i)
        shouldBe(outerRefined(refinedGuard), -1);

    shouldBe($vm.indexingMode(frozen), initialMode);
}

// Throwing JS call merged into a hot typed variable and unprofiled op_add that later returns a value.
let mergeShouldThrow = true;
function maybeThrowInt(x) {
    if (mergeShouldThrow)
        throw new Error("merge");
    return x + 1;
}
noInline(maybeThrowInt);

function hotMergedAdd(flag, x) {
    let value = x + 1;
    if (flag)
        value = maybeThrowInt(x);
    return value + 2;
}
noInline(hotMergedAdd);

{
    let sum = 0;
    for (let i = 0; i < testLoopCount; ++i) {
        if ((i & 7) === 0) {
            try {
                hotMergedAdd(true, i);
            } catch (e) { }
        } else
            sum += hotMergedAdd(false, i);
    }
    mergeShouldThrow = false;
    for (let i = 0; i < testLoopCount; ++i)
        shouldBe(hotMergedAdd(true, i), i + 3);
    shouldBe(sum > 0, true);
}
