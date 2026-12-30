// Out-of-bounds integer accesses on inlined arguments with constant elements must return undefined or inherit from Object.prototype.

function assertEq(actual, expected, message) {
    if (actual !== expected)
        throw new Error(message + ": got " + String(actual) + ", expected " + String(expected));
}

// Single constant argument, dynamic key.
{
    let key = 0;
    function callee() {
        const k = key;
        return [arguments[k], arguments.length];
    }
    function caller(k) {
        key = k;
        return callee("e0");
    }
    noInline(caller);

    for (let i = 0; i < testLoopCount; ++i) {
        const res = caller(0);
        assertEq(res[0], "e0", "single-arg warmup");
        assertEq(res[1], 1, "single-arg length");
    }

    for (const k of [-1, -2, -100, 1, 2, 10, "foo"]) {
        const res = caller(k);
        assertEq(res[0], undefined, "single-arg oob k=" + k);
        assertEq(res[1], 1, "single-arg oob length k=" + k);
    }
    assertEq(caller(0)[0], "e0", "single-arg in-bounds");
}

// Multiple identical constant arguments, dynamic key.
{
    let key = 0;
    function callee() {
        const k = key;
        return [arguments[k], arguments.length];
    }
    function caller(k) {
        key = k;
        return callee("e0", "e0");
    }
    noInline(caller);

    for (let i = 0; i < testLoopCount; ++i) {
        const res = caller(i & 1);
        assertEq(res[0], "e0", "multi-same warmup");
        assertEq(res[1], 2, "multi-same length");
    }

    for (const k of [-1, -2, -100, 2, 3, 10, "foo"]) {
        const res = caller(k);
        assertEq(res[0], undefined, "multi-same oob k=" + k);
        assertEq(res[1], 2, "multi-same oob length k=" + k);
    }
    assertEq(caller(0)[0], "e0", "multi-same k=0");
    assertEq(caller(1)[0], "e0", "multi-same k=1");
}

// Constant out-of-bounds positive and negative indices behind a branch.
{
    let key = 0;
    function callee() {
        return arguments[key];
    }
    function callerPos(flag) {
        key = flag ? 5 : 0;
        return callee("e0");
    }
    function callerNeg(flag) {
        key = flag ? -1 : 0;
        return callee("e0");
    }
    noInline(callerPos);
    noInline(callerNeg);

    for (let i = 0; i < testLoopCount; ++i) {
        assertEq(callerPos(false), "e0", "branch-pos warmup");
        assertEq(callerNeg(false), "e0", "branch-neg warmup");
    }

    assertEq(callerPos(true), undefined, "branch-pos oob");
    assertEq(callerNeg(true), undefined, "branch-neg oob");
}

// Repeated negative-index accesses after FTL compilation.
{
    let key = 0;
    function callee() {
        return arguments[key];
    }
    function caller(k) {
        key = k;
        return callee("e0");
    }
    noInline(caller);

    for (let i = 0; i < testLoopCount; ++i)
        assertEq(caller(0), "e0", "repeated-neg warmup");
    for (let i = 0; i < testLoopCount; ++i)
        assertEq(caller(-1), undefined, "repeated-neg oob");
    assertEq(caller(0), "e0", "repeated-neg in-bounds");
}

// Inlined varargs call.
{
    let key = 0;
    function callee() {
        return arguments[key];
    }
    function caller(arr, k) {
        key = k;
        return callee.apply(null, arr);
    }
    noInline(caller);

    for (let i = 0; i < testLoopCount; ++i)
        assertEq(caller(["e0"], 0), "e0", "varargs warmup");

    assertEq(caller(["e0"], -1), undefined, "varargs -1");
    assertEq(caller(["e0"], 1), undefined, "varargs 1");
    assertEq(caller([], 0), undefined, "varargs empty");
}

// Inherited properties on Object.prototype must not be bypassed.
{
    let key = 0;
    function callee() {
        return arguments[key];
    }
    function caller(k) {
        key = k;
        return callee("e0");
    }
    noInline(caller);

    for (let i = 0; i < testLoopCount; ++i)
        assertEq(caller(0), "e0", "proto warmup");

    let getterCalls = 0;
    Object.defineProperty(Object.prototype, 1, {
        configurable: true,
        get() {
            ++getterCalls;
            return "fromProtoGetter";
        }
    });
    Object.prototype[-1] = "fromProtoNeg";

    assertEq(caller(1), "fromProtoGetter", "proto getter k=1");
    assertEq(getterCalls, 1, "proto getter invoked");
    assertEq(caller(-1), "fromProtoNeg", "proto k=-1");
    assertEq(caller(0), "e0", "proto k=0");

    delete Object.prototype[1];
    delete Object.prototype[-1];
}
