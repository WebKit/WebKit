// Function expressions called among the operands of a comma expression in an expression statement.
// The same results are expected whether or not they are built eagerly.

var failures = [];

function check(description, compute, expected) {
    try {
        var actual = compute();
        if (actual !== expected)
            failures.push(`${description}: expected ${expected}, got ${actual}`);
    } catch (e) {
        failures.push(`${description}: threw ${e}`);
    }
}

function sequence() {
    var r = 0;
    (r = 1), function() { r += 10; }(), function(x) { r += x; }(100);
    return r;
}
check("operands run in order", sequence, 111);

function enums() {
    var Color, Shape;
    !function(e) { e[e.Red = 0] = "Red"; e[e.Green = 1] = "Green"; }(Color || (Color = {})), function(e) { e[e.Circle = 3] = "Circle"; }(Shape || (Shape = {}));
    return Color.Green + Shape.Circle + Color[0] + Shape[3];
}
check("TypeScript enums", enums, "4RedCircle");

function argumentsAndThis() {
    var result;
    0, function() { result = arguments.length + (this === undefined ? "strict" : "sloppy"); }(1, 2);
    return result;
}
check("arguments and this in a sloppy function", argumentsAndThis, "2sloppy");

function strictThis() {
    "use strict";
    var result;
    0, function() { result = this; }();
    return result;
}
check("this in a strict function", strictThis, undefined);

function closures() {
    var getters = [];
    getters.push(1), function() { var hidden = 5; getters.push(() => hidden); }();
    return getters[1]() + getters[0];
}
check("closures", closures, 6);

function sloppyFunctionInBlock() {
    var result;
    0, function() { { function inner() { return 7; } } result = inner(); }();
    return result;
}
check("sloppy-mode function declaration in a block", sloppyFunctionInBlock, 7);

function lastOperandValueDiscarded() {
    var calls = 0;
    calls++, function() { calls++; }();
    return calls;
}
check("last operand", lastOperandValueDiscarded, 2);

if (failures.length)
    throw new Error(failures.join("\n"));
