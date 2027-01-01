function assert(cond, msg) {
    if (!cond)
        throw new Error(msg || "assertion failed");
}

function assertEq(a, b, msg) {
    if (!Object.is(a, b))
        throw new Error((msg || "assertEq failed") + ": got " + String(a) + ", expected " + String(b));
}

function doubleLoadArray(arr, i) {
    return arr[i] + 1.5;
}
noInline(doubleLoadArray);

function doubleLoadObj(o) {
    return o.x + 2.5;
}
noInline(doubleLoadObj);

function doubleLoadMixed(a, b) {
    return (a.v + b.v) * 0.5;
}
noInline(doubleLoadMixed);

const loopCount = Math.max(1, Math.floor(testLoopCount / 5));

let dArr = [1.25, 2.5, 3.75, -0.0, 0.0, Infinity, -Infinity];
for (let i = 0; i < loopCount; i++) {
    assertEq(doubleLoadArray(dArr, 0), 2.75);
    assertEq(doubleLoadArray(dArr, 3), 1.5);
}
dArr[0] = NaN;
assertEq(Number.isNaN(doubleLoadArray(dArr, 0)), true);

let mixedArr = [1.25, 2.5, 3.75];
for (let i = 0; i < loopCount; i++)
    assertEq(doubleLoadArray(mixedArr, 0), 2.75);
mixedArr[1] = 42;
assertEq(doubleLoadArray(mixedArr, 1), 43.5);
mixedArr[2] = -2147483648;
assertEq(doubleLoadArray(mixedArr, 2), -2147483646.5);
mixedArr[0] = "10";
assertEq(doubleLoadArray(mixedArr, 0), "101.5");
mixedArr[0] = undefined;
assertEq(Number.isNaN(doubleLoadArray(mixedArr, 0)), true);
mixedArr[0] = null;
assertEq(doubleLoadArray(mixedArr, 0), 1.5);
delete mixedArr[0];
assertEq(Number.isNaN(doubleLoadArray(mixedArr, 0)), true);

let obj = { x: 1.5 };
for (let i = 0; i < loopCount; i++)
    assertEq(doubleLoadObj(obj), 4.0);
obj.x = 7;
assertEq(doubleLoadObj(obj), 9.5);
obj.x = -0.0;
assertEq(doubleLoadObj(obj), 2.5);
obj.x = NaN;
assertEq(Number.isNaN(doubleLoadObj(obj)), true);
obj.x = -2147483648;
assertEq(doubleLoadObj(obj), -2147483645.5);
obj.x = 2147483647;
assertEq(doubleLoadObj(obj), 2147483649.5);
obj.x = false;
assertEq(doubleLoadObj(obj), 2.5);
obj.x = true;
assertEq(doubleLoadObj(obj), 3.5);
obj.x = { valueOf() { return 10; } };
assertEq(doubleLoadObj(obj), 12.5);

for (let i = 0; i < loopCount; i++)
    assertEq(doubleLoadMixed({ v: 1.5 }, { v: 2.5 }), 2.0);
assertEq(doubleLoadMixed({ v: 3 }, { v: 5 }), 4.0);
assertEq(Number.isNaN(doubleLoadMixed({ v: NaN }, { v: 1.0 })), true);
assertEq(doubleLoadMixed({ v: -0.0 }, { v: -0.0 }), -0.0);

const intBoundaries = [
    -2147483648, -2147483647, -65536, -65535, -2, -1, 0, 1, 2,
    65535, 65536, 2147483646, 2147483647,
    2147483648, -2147483649, 4294967295, 4294967296, -4294967296
];

function addOp(a, b) { return a + b; }
function subOp(a, b) { return a - b; }
function mulOp(a, b) { return a * b; }
function divOp(a, b) { return a / b; }
function modOp(a, b) { return a % b; }
function negOp(a) { return -a; }
function bitAndOp(a, b) { return a & b; }
function bitOrOp(a, b) { return a | b; }
function bitXorOp(a, b) { return a ^ b; }
function bitNotOp(a) { return ~a; }
noInline(addOp); noInline(subOp); noInline(mulOp); noInline(divOp); noInline(modOp);
noInline(negOp); noInline(bitAndOp); noInline(bitOrOp); noInline(bitXorOp); noInline(bitNotOp);

for (let iter = 0; iter < loopCount; iter++) {
    assertEq(addOp(2147483647, 1), 2147483648);
    assertEq(subOp(-2147483648, 1), -2147483649);
    assertEq(mulOp(-1, 0), -0.0);
    assertEq(mulOp(0, -1), -0.0);
    assertEq(mulOp(-2147483648, -1), 2147483648);
    assertEq(divOp(-2147483648, -1), 2147483648);
    assertEq(divOp(0, -1), -0.0);
    assertEq(modOp(-4, 2), -0.0);
    assertEq(modOp(-2147483648, -1), -0.0);
    assertEq(negOp(0), -0.0);
    assertEq(negOp(-0.0), 0);
    assertEq(negOp(-2147483648), 2147483648);
    assertEq(negOp(1.5), -1.5);
    assertEq(negOp(-1.5), 1.5);
    assertEq(bitAndOp(-1, 0x7fffffff), 0x7fffffff);
    assertEq(bitAndOp(1.5, 3), 1);
    assertEq(bitAndOp(3, -1.5), 3);
    assertEq(bitOrOp(0x40000000, -2147483648), -1073741824);
    assertEq(bitXorOp(-1, 0), -1);
    assertEq(bitNotOp(0), -1);
    assertEq(bitNotOp(-1), 0);
}

// Separate sites profiled as (Int32|Other), (Int32|Double), and (Int32|Double|Cell)
// target each FTL isInt32 / areNotBothInt32 lowering variant.
function checkInt32OrOther(a, b) {
    return (a | 0) + (b | 0);
}
function checkInt32OrDouble(a, b) {
    return a + b;
}
function checkInt32DoubleOrCell(a, b) {
    return a + b;
}
noInline(checkInt32OrOther);
noInline(checkInt32OrDouble);
noInline(checkInt32DoubleOrCell);

const boxObj3 = { valueOf() { return 3; } };
const boxObj4 = { valueOf() { return 4; } };
for (let i = 0; i < loopCount; i++) {
    assertEq(checkInt32OrOther(i & 1 ? 10 : null, i & 2 ? 20 : undefined), (i & 1 ? 10 : 0) + (i & 2 ? 20 : 0));
    assertEq(checkInt32OrDouble(i & 1 ? 10 : 1.5, i & 2 ? 20 : 2.5), (i & 1 ? 10 : 1.5) + (i & 2 ? 20 : 2.5));
    let mode = i % 3;
    if (mode === 0)
        assertEq(checkInt32DoubleOrCell(10, 20), 30);
    else if (mode === 1)
        assertEq(checkInt32DoubleOrCell(1.5, 2.5), 4.0);
    else
        assertEq(checkInt32DoubleOrCell(boxObj3, boxObj4), 7);
}

function makeDoubleBoxed(x) {
    let tmp = new Float64Array(1);
    tmp[0] = x;
    return tmp[0];
}
noInline(makeDoubleBoxed);

const doubleOne = makeDoubleBoxed(1.0);
const doubleIntMin = makeDoubleBoxed(-2147483648.0);
const doubleZero = makeDoubleBoxed(0.0);

const allTypes = [
    0, doubleZero, -0.0, 1, doubleOne, -1, -2147483648, doubleIntMin, 2147483647,
    0.5, 2147483648, 1e-300, Infinity, -Infinity, NaN,
    null, undefined, true, false,
    "", "hello", "hel" + "lo",
    0n, -1n, 123456789012345678901234567890n,
    Symbol("s"), {}, []
];

function strictEqFn(a, b) { return a === b; }
function strictNeqFn(a, b) { return a !== b; }
function strictEqJump(a, b) { if (a === b) return 1; return 0; }
function strictNeqJump(a, b) { if (a !== b) return 1; return 0; }
function abstractEqFn(a, b) { return a == b; }
function abstractNeqFn(a, b) { return a != b; }
function ltFn(a, b) { return a < b; }
function lteFn(a, b) { return a <= b; }
function gtFn(a, b) { return a > b; }
function gteFn(a, b) { return a >= b; }
function truthyFn(a) { return a ? 1 : 0; }
function notFn(a) { return !a; }
noInline(strictEqFn); noInline(strictNeqFn); noInline(strictEqJump); noInline(strictNeqJump);
noInline(abstractEqFn); noInline(abstractNeqFn);
noInline(ltFn); noInline(lteFn); noInline(gtFn); noInline(gteFn);
noInline(truthyFn); noInline(notFn);

const hardcodedStrictEqPairs = [
    [1, doubleOne, true],
    [doubleOne, 1, true],
    [0, doubleZero, true],
    [0, -0.0, true],
    [doubleZero, -0.0, true],
    [-2147483648, doubleIntMin, true],
    [doubleIntMin, -2147483648, true],
    [NaN, NaN, false],
    [1, 1.5, false],
    [null, undefined, false],
    [0, false, false],
    ["hello", "hel" + "lo", true],
];

const eqRounds = Math.max(1, Math.floor(testLoopCount / 4000));
for (let round = 0; round < eqRounds; round++) {
    for (let [a, b, expected] of hardcodedStrictEqPairs) {
        assertEq(strictEqFn(a, b), expected);
        assertEq(strictNeqFn(a, b), !expected);
        assertEq(strictEqJump(a, b), expected ? 1 : 0);
        assertEq(strictNeqJump(a, b), expected ? 0 : 1);
    }
    for (let i = 0; i < allTypes.length; i++) {
        let a = allTypes[i];
        assertEq(truthyFn(a), Boolean(a) ? 1 : 0, "truthy " + i);
        assertEq(notFn(a), !Boolean(a), "not " + i);
        for (let j = 0; j < allTypes.length; j++) {
            let b = allTypes[j];
            let expected;
            if (typeof a === "number" && typeof b === "number") {
                expected = !(Number.isNaN(a) || Number.isNaN(b)) && (a == b);
            } else if (typeof a === "string" && typeof b === "string") {
                expected = (a.length === b.length) && (a >= b && a <= b);
            } else if (typeof a === "bigint" && typeof b === "bigint") {
                expected = (a >= b && a <= b);
            } else {
                expected = Object.is(a, b);
            }
            assertEq(strictEqFn(a, b), expected, "=== " + i + "," + j);
            assertEq(strictNeqFn(a, b), !expected, "!== " + i + "," + j);
            assertEq(strictEqJump(a, b), expected ? 1 : 0, "j=== " + i + "," + j);
            assertEq(strictNeqJump(a, b), expected ? 0 : 1, "j!== " + i + "," + j);
            assertEq(abstractEqFn(a, b), a == b, "== " + i + "," + j);
            assertEq(abstractNeqFn(a, b), a != b, "!= " + i + "," + j);
            if (typeof a !== "symbol" && typeof b !== "symbol") {
                assertEq(ltFn(a, b), a < b, "< " + i + "," + j);
                assertEq(lteFn(a, b), a <= b, "<= " + i + "," + j);
                assertEq(gtFn(a, b), a > b, "> " + i + "," + j);
                assertEq(gteFn(a, b), a >= b, ">= " + i + "," + j);
            }
        }
    }
}

let m = new Map();
m.set(-0.0, "zero");
assertEq(m.get(0), "zero");
assertEq(m.get(+0.0), "zero");
assertEq(m.get(doubleZero), "zero");
assertEq(m.get(-0.0), "zero");
m.set(NaN, "nan");
assertEq(m.get(NaN), "nan");
assertEq(m.get(0 / 0), "nan");
for (let v of intBoundaries) {
    m.set(v, v);
    assertEq(m.get(v), v);
}
assertEq(m.get(doubleOne), 1);
assertEq(m.get(doubleIntMin), -2147483648);
m.set(doubleOne, "one");
assertEq(m.get(1), "one");
let s = new Set([-0.0, 0, doubleZero, 1, doubleOne, NaN, Infinity, -Infinity, -2147483648, doubleIntMin, 2147483647]);
assertEq(s.size, 7);
assert(s.has(0) && s.has(-0.0) && s.has(doubleZero) && s.has(1) && s.has(doubleOne) && s.has(doubleIntMin) && s.has(NaN));

let ab = new ArrayBuffer(64);
let dv = new DataView(ab);
let f64 = new Float64Array(ab);
let f32 = new Float32Array(ab);
let u32 = new Uint32Array(ab);

let scratchAB = new ArrayBuffer(8);
let scratchF64 = new Float64Array(scratchAB);
let scratchU32 = new Uint32Array(scratchAB);
function assertCanonicalPureNaN(v, msg) {
    assertEq(typeof v, "number", msg);
    assertEq(Number.isNaN(v), true, msg);
    scratchF64[0] = v;
    assertEq(scratchU32[0], 0x00000000, msg + " low word");
    assertEq(scratchU32[1], 0x7ff80000, msg + " high word");
}

function assertSignedCanonicalPureNaN(v, msg) {
    assertEq(typeof v, "number", msg);
    assertEq(Number.isNaN(v), true, msg);
    scratchF64[0] = v;
    assertEq(scratchU32[0], 0x00000000, msg + " low word");
    assertEq(scratchU32[1] & 0x7fffffff, 0x7ff80000, msg + " high word");
}

const specialBitPatterns = [
    [0x00000000, 0x7ffe0000],
    [0xffffffff, 0x7fff0000],
    [0x12345678, 0xfffe0000],
    [0xdeadbeef, 0xffff0000],
    [0x00000001, 0x7ff60000],
    [0xffffffff, 0x7ff70000],
    [0x00000001, 0xfff60000],
    [0xffffffff, 0xfff70000],
    [0xffffffff, 0x7ffdffff],
    [0xffffffff, 0xfffdffff],
    [0x00000000, 0x00000000],
    [0x00000000, 0x80000000],
];

const specialF32Patterns = [
    0x7ff00000,
    0x7fb00000,
    0x7fffffff,
    0xfff00000,
    0xffb00000,
    0xffffffff,
];

function readF64(arr, idx) { return arr[idx]; }
function readDV64(view, off) { return view.getFloat64(off, true); }
function readF32(arr, idx) { return arr[idx]; }
function readDV32(view, off) { return view.getFloat32(off, true); }
function readF64Mul1(arr, idx) { return arr[idx] * 1; }
function readF64Add0(arr, idx) { return arr[idx] + 0; }
function readF64Neg(arr, idx) { return -arr[idx]; }
function readF64Abs(arr, idx) { return Math.abs(arr[idx]); }
noInline(readF64); noInline(readDV64);
noInline(readF32); noInline(readDV32);
noInline(readF64Mul1); noInline(readF64Add0); noInline(readF64Neg); noInline(readF64Abs);

const typedArrayRounds = Math.max(1, Math.floor(testLoopCount / 60));
for (let round = 0; round < typedArrayRounds; round++) {
    for (let k = 0; k < specialBitPatterns.length; k++) {
        let [lo, hi] = specialBitPatterns[k];
        u32[0] = lo;
        u32[1] = hi;
        let v1 = readF64(f64, 0);
        let v2 = readDV64(dv, 0);
        let vMul = readF64Mul1(f64, 0);
        let vAdd = readF64Add0(f64, 0);
        let vNeg = readF64Neg(f64, 0);
        let vAbs = readF64Abs(f64, 0);
        assertEq(u32[0], lo);
        assertEq(u32[1], hi);
        if ((hi & 0x7ff00000) === 0x7ff00000 && ((hi & 0x000fffff) !== 0 || lo !== 0)) {
            assertCanonicalPureNaN(v1, "f64 " + k);
            assertCanonicalPureNaN(v2, "dv64 " + k);
            assertCanonicalPureNaN(vMul, "f64 mul " + k);
            assertCanonicalPureNaN(vAdd, "f64 add " + k);
            assertSignedCanonicalPureNaN(vNeg, "f64 neg " + k);
            assertCanonicalPureNaN(vAbs, "f64 abs " + k);
        } else if (hi === 0x80000000 && lo === 0) {
            assertEq(v1, -0.0);
            assertEq(v2, -0.0);
            assertEq(vMul, -0.0);
            assertEq(vAdd, 0.0);
            assertEq(vNeg, 0.0);
            assertEq(vAbs, 0.0);
        } else {
            assertEq(v1, 0.0);
            assertEq(v2, 0.0);
            assertEq(vMul, 0.0);
            assertEq(vAdd, 0.0);
            assertEq(vNeg, -0.0);
            assertEq(vAbs, 0.0);
        }
    }
    for (let k = 0; k < specialF32Patterns.length; k++) {
        let bits = specialF32Patterns[k];
        u32[0] = bits;
        let v1 = readF32(f32, 0);
        let v2 = readDV32(dv, 0);
        assertEq(u32[0], bits);
        assertCanonicalPureNaN(v1, "f32 " + k);
        assertCanonicalPureNaN(v2, "dv32 " + k);
    }
}

function highRegPressure(a, b, c, d, e, f, g, h) {
    let s0 = a + b, s1 = c + d, s2 = e + f, s3 = g + h;
    let s4 = s0 * 1.5 + s1, s5 = s2 * 2.5 + s3;
    let s6 = (s0 | 0) + (s1 | 0), s7 = (s2 | 0) ^ (s3 | 0);
    return (s4 + s5) + (s6 - s7);
}
noInline(highRegPressure);

function expectedRegPressure(i) {
    return (0.5 * i + 8.125) + (2 * i + 2 - Math.trunc(2.25 - i));
}

let survivors = [];
for (let i = 0; i < loopCount; i++) {
    let r = highRegPressure(i, i + 1, 1.5, -0.5, -i, 2.25, 0, -0.0);
    assertEq(r, expectedRegPressure(i));
    if ((i & 63) === 0)
        survivors.push({ i, r, z: -0.0, n: NaN, arr: [i, r, -0.0, NaN, null, undefined, true, false] });
}
gc();
for (let entry of survivors) {
    assertEq(entry.r, expectedRegPressure(entry.i));
    assertEq(Object.is(entry.z, -0.0), true);
    assertEq(Number.isNaN(entry.n), true);
    assertEq(entry.arr[0], entry.i);
    assertEq(entry.arr[1], entry.r);
    assertEq(entry.arr[2], -0.0);
    assertEq(Number.isNaN(entry.arr[3]), true);
    assertEq(entry.arr[4], null);
    assertEq(entry.arr[5], undefined);
    assertEq(entry.arr[6], true);
    assertEq(entry.arr[7], false);
}

function enumerateLargeIndexed(obj) {
    let sum = 0;
    let ownCount = 0;
    for (let k in obj) {
        if (k in obj)
            sum += obj[k];
        if (Object.prototype.hasOwnProperty.call(obj, k))
            ownCount++;
        obj[k] = obj[k];
    }
    return sum + ownCount;
}
noInline(enumerateLargeIndexed);

let largeIndexedObj = { a: 1, b: 2 };
largeIndexedObj[0x80000000] = 10;
largeIndexedObj[0x80000001] = 20;
const enumRounds = Math.max(1, Math.floor(testLoopCount / 10));
for (let i = 0; i < enumRounds; i++)
    assertEq(enumerateLargeIndexed(largeIndexedObj), 37);
