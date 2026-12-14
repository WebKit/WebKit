function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function A() { this.x = 1; }
A.prototype.execute = function () { return this.x; };
A.prototype.kind = "A";

function B() { this.y = 2; this.x = 10; }
B.prototype.execute = function () { return this.y; };
B.prototype.kind = "B";

function C() {
    this.a0 = 0; this.a1 = 1; this.a2 = 2; this.a3 = 3; this.a4 = 4; this.a5 = 5; this.a6 = 6; this.a7 = 7;
    this.x = 100;
}
C.prototype.execute = function () { return this.x; };
C.prototype.kind = "C";

function D() { this.kind = "own"; this.x = 1000; }
D.prototype.execute = function () { return this.x * 2; };

function getX(o) { return o.x; }
noInline(getX);
noFTL(getX);

function getKind(o) { return o.kind; }
noInline(getKind);
noFTL(getKind);

function callExecute(o) { return o.execute(); }
noInline(callExecute);
noFTL(callExecute);

var objects = [new A, new B, new C, new D];
var expectedX = [1, 10, 100, 1000];
var expectedKind = ["A", "B", "C", "own"];
var expectedExecute = [1, 2, 100, 2000];

for (var i = 0; i < testLoopCount; ++i) {
    var index = i % objects.length;
    shouldBe(getX(objects[index]), expectedX[index]);
    shouldBe(getKind(objects[index]), expectedKind[index]);
    shouldBe(callExecute(objects[index]), expectedExecute[index]);
}

// Structures that were not seen while compiling go through the inline cache.
var others = [{ x: 7, kind: "E", execute() { return 7; } }, { kind: "F", execute() { return 8; } }];
var othersX = [7, undefined];
var othersKind = ["E", "F"];
for (var i = 0; i < testLoopCount; ++i) {
    var index = i % objects.length;
    shouldBe(getX(objects[index]), expectedX[index]);
    shouldBe(getKind(objects[index]), expectedKind[index]);
    var otherIndex = i % others.length;
    shouldBe(getX(others[otherIndex]), othersX[otherIndex]);
    shouldBe(getKind(others[otherIndex]), othersKind[otherIndex]);
    shouldBe(callExecute(others[otherIndex]), otherIndex + 7);
}

// Changing a prototype property that a compiled case loaded from must be observed.
B.prototype.kind = "B2";
A.prototype.execute = function () { return -this.x; };
for (var i = 0; i < testLoopCount; ++i) {
    var index = i % objects.length;
    shouldBe(getKind(objects[index]), index == 1 ? "B2" : expectedKind[index]);
    shouldBe(callExecute(objects[index]), index == 0 ? -1 : expectedExecute[index]);
}

// Shadowing a prototype property on the instance changes its structure.
var b = new B;
b.kind = "shadow";
for (var i = 0; i < testLoopCount; ++i) {
    shouldBe(getKind(b), "shadow");
    shouldBe(getKind(objects[i % objects.length]), (i % objects.length) == 1 ? "B2" : expectedKind[i % objects.length]);
}

// Deleting the prototype property makes the load undefined.
delete C.prototype.kind;
for (var i = 0; i < testLoopCount; ++i)
    shouldBe(getKind(objects[2]), undefined);

// Non-cell and primitive fallbacks run in separate helpers so they do not strip inline cases above.
function getXWithNonCell(o) { return o.x; }
noInline(getXWithNonCell);
noFTL(getXWithNonCell);

function getKindWithNonCell(o) { return o.kind; }
noInline(getKindWithNonCell);
noFTL(getKindWithNonCell);

var nonCellOthers = [{ x: 7, kind: "E" }, "string", 42];
var nonCellOthersX = [7, undefined, undefined];
var nonCellOthersKind = ["E", undefined, undefined];
for (var i = 0; i < testLoopCount; ++i) {
    var index = i % objects.length;
    shouldBe(getXWithNonCell(objects[index]), expectedX[index]);
    shouldBe(getKindWithNonCell(objects[index]), index == 1 ? "B2" : (index == 2 ? undefined : expectedKind[index]));
}
for (var i = 0; i < testLoopCount; ++i) {
    var index = i % nonCellOthers.length;
    shouldBe(getXWithNonCell(nonCellOthers[index]), nonCellOthersX[index]);
    shouldBe(getKindWithNonCell(nonCellOthers[index]), nonCellOthersKind[index]);
}

// Own and prototype out-of-line offsets exercise the butterfly load path in emitInlineCasesForGetById.
var oolOwn = {};
for (var i = 0; i < 16; ++i)
    oolOwn["p" + i] = i;
oolOwn.x = 100;

var oolProto = {};
for (var i = 0; i < 16; ++i)
    oolProto["p" + i] = i;
oolProto.x = 200;
var oolFromProto = Object.create(oolProto);

function getOutOfLineX(o) { return o.x; }
noInline(getOutOfLineX);
noFTL(getOutOfLineX);

var oolObjects = [{ x: 1 }, oolOwn, oolFromProto];
var oolExpected = [1, 100, 201];
for (var i = 0; i < 20; ++i) {
    shouldBe(getOutOfLineX(oolObjects[0]), 1);
    shouldBe(getOutOfLineX(oolObjects[1]), 100);
    shouldBe(getOutOfLineX(oolFromProto), 200);
}
oolProto.x = 201;
for (var i = 0; i < testLoopCount; ++i) {
    var index = i % oolObjects.length;
    shouldBe(getOutOfLineX(oolObjects[index]), oolExpected[index]);
}
oolProto.x = 300;
for (var i = 0; i < testLoopCount; ++i) {
    var index = i % oolObjects.length;
    shouldBe(getOutOfLineX(oolObjects[index]), index == 2 ? 300 : oolExpected[index]);
}

// Bailing out on an ineligible intrinsic variant must not leak watchpoints from earlier variants.
var byteLengthProto = { byteLength: 7 };
var byteLengthObj = Object.create(byteLengthProto);
var int32Array = new Int32Array(4);

function getByteLength(o) { return o.byteLength; }
noInline(getByteLength);
noFTL(getByteLength);

for (var i = 0; i < testLoopCount; ++i) {
    shouldBe(getByteLength(int32Array), 16);
    shouldBe(getByteLength(byteLengthObj), 7);
    if (i >= 100 && numberOfDFGCompiles(getByteLength))
        break;
}
var byteLengthCompiles = numberOfDFGCompiles(getByteLength);
byteLengthProto.byteLength = 9;
for (var i = 0; i < testLoopCount; ++i)
    shouldBe(getByteLength(int32Array), 16);
shouldBe(numberOfDFGCompiles(getByteLength), byteLengthCompiles);
