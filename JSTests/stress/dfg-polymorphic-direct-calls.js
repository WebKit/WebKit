function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function A(v) { this.v = v; }
A.prototype.execute = function () { return this.v + 1; };
A.prototype.arity = function (a, b, c) { return (a | 0) + (b | 0) + (c | 0); };

function B(v) { this.v = v; this.w = 2; }
B.prototype.execute = function () { return this.v * this.w; };
B.prototype.arity = function () { return arguments.length; };

function C(v) { this.v = v; this.z = 3; }
C.prototype.execute = function () { if (this.v === 13) throw new Error("thirteen"); return -this.v; };
C.prototype.arity = function (a) { return a; };

function callExecute(o) { return o.execute(); }
noInline(callExecute);

function callArity(o) { return o.arity(1, 2); }
noInline(callArity);

function construct(F, v) { return new F(v); }
noInline(construct);

var objects = [new A(1), new B(2), new C(3)];
var executeResults = [2, 4, -3];
var arityResults = [3, 2, 1];
var constructors = [A, B, C];

for (var i = 0; i < testLoopCount; ++i) {
    var index = i % objects.length;
    shouldBe(callExecute(objects[index]), executeResults[index]);
    shouldBe(callArity(objects[index]), arityResults[index]);
    var constructed = construct(constructors[index], i);
    shouldBe(constructed instanceof constructors[index], true);
    shouldBe(constructed.v, i);
}

// A callee the compiled switch did not see goes through the generic call.
var d = { execute() { return "d"; }, arity(a, b) { return a * 10 + b; } };
function D(v) { this.v = v + 100; }
for (var i = 0; i < testLoopCount; ++i) {
    var index = i % objects.length;
    shouldBe(callExecute(objects[index]), executeResults[index]);
    shouldBe(callExecute(d), "d");
    shouldBe(callArity(d), 12);
    shouldBe(construct(D, i).v, i + 100);
    shouldBe(construct(constructors[index], i).v, i);
}

// Exceptions from a directly called callee.
var c13 = new C(13);
for (var i = 0; i < testLoopCount; ++i) {
    var caught = null;
    try {
        callExecute(i % 2 ? c13 : objects[i % objects.length]);
    } catch (e) {
        caught = e;
    }
    if (i % 2)
        shouldBe(String(caught), "Error: thirteen");
    else
        shouldBe(caught, null);
}

// Replacing a method changes the callee.
A.prototype.execute = function () { return "replaced"; };
for (var i = 0; i < testLoopCount; ++i) {
    var index = i % objects.length;
    shouldBe(callExecute(objects[index]), index == 0 ? "replaced" : executeResults[index]);
}

// Non-function callees still throw.
var bad = { execute: 42 };
for (var i = 0; i < 100; ++i) {
    var caught = null;
    try {
        callExecute(bad);
    } catch (e) {
        caught = e;
    }
    shouldBe(caught instanceof TypeError, true);
}

// UntypedUse in SwitchCell sends non-cell callees to the generic fallback.
function callMaybe(f) {
    try {
        return f();
    } catch (e) {
        return -1;
    }
}
noInline(callMaybe);

function f1() { return 1; }
function f2() { return 2; }
var maybeCallees = [f1, f2, f1, f2, undefined, 42];
var maybeExpected = [1, 2, 1, 2, -1, -1];
for (var i = 0; i < testLoopCount; ++i) {
    var index = i % maybeCallees.length;
    shouldBe(callMaybe(maybeCallees[index]), maybeExpected[index]);
}
