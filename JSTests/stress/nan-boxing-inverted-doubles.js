function assert(cond, msg) {
    if (!cond)
        throw new Error(msg || "assertion failed");
}

function assertEq(a, b, msg) {
    if (!Object.is(a, b))
        throw new Error((msg || "assertEq failed") + ": got " + String(a) + ", expected " + String(b));
}

// 1. Warm up Double loads in arrays, object properties, and closures, then inject Int32, NaN, and non-numbers.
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

let dArr = [1.25, 2.5, 3.75, -0.0, 0.0, Infinity, -Infinity];
for (let i = 0; i < testLoopCount; i++) {
    assertEq(doubleLoadArray(dArr, 0), 2.75);
    assertEq(doubleLoadArray(dArr, 3), 1.5);
}
// Inject genuine NaN into Double array.
dArr[0] = NaN;
assertEq(Number.isNaN(doubleLoadArray(dArr, 0)), true);
// Inject Int32 into contiguous/mixed array and trigger BadType OSR exit + recovery.
let mixedArr = [1.25, 2.5, 3.75];
for (let i = 0; i < testLoopCount; i++)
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
delete mixedArr[0]; // Hole
assertEq(Number.isNaN(doubleLoadArray(mixedArr, 0)), true);

// Object property speculative FPR load warmup + Int32 + NaN + BadType OSR + repeated OSR.
let obj = { x: 1.5 };
for (let i = 0; i < testLoopCount; i++)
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

for (let i = 0; i < testLoopCount; i++)
    assertEq(doubleLoadMixed({ v: 1.5 }, { v: 2.5 }), 2.0);
assertEq(doubleLoadMixed({ v: 3 }, { v: 5 }), 4.0);
assertEq(Number.isNaN(doubleLoadMixed({ v: NaN }, { v: 1.0 })), true);
assertEq(doubleLoadMixed({ v: -0.0 }, { v: -0.0 }), -0.0);

// 2. Integer boundaries, signed zero, overflow, and bitwise operations.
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

const arithLoopCount = Math.max(1, Math.floor(testLoopCount / 20));
for (let iter = 0; iter < arithLoopCount; iter++) {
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

// 3. Strict equality, abstract equality, Object.is, relational ops across all type pairings.
const allTypes = [
    0, -0.0, 1, -1, 42, -2147483648, 2147483647,
    0.5, -0.5, 1.5, 2147483648, 4294967296, 1e-300, 1e300,
    Infinity, -Infinity, NaN,
    null, undefined, true, false,
    "", "0", "42", "hello", "hel" + "lo",
    0n, 1n, -1n, 42n, 123456789012345678901234567890n,
    Symbol("s"), {}, []
];

function strictEqFn(a, b) { return a === b; }
function strictNeqFn(a, b) { return a !== b; }
function strictEqJump(a, b) { if (a === b) return 1; return 0; }
function strictNeqJump(a, b) { if (a !== b) return 1; return 0; }
function truthyFn(a) { return a ? 1 : 0; }
function notFn(a) { return !a; }
noInline(strictEqFn); noInline(strictNeqFn); noInline(strictEqJump); noInline(strictNeqJump);
noInline(truthyFn); noInline(notFn);

const eqRounds = Math.max(1, Math.floor(testLoopCount / 2000));
for (let round = 0; round < eqRounds; round++) {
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
        }
    }
}

// 4. Map/Set hashing and lookup with +0, -0, 0, NaN, INT32_MIN/MAX, 2^32.
let m = new Map();
m.set(-0.0, "zero");
assertEq(m.get(0), "zero");
assertEq(m.get(+0.0), "zero");
assertEq(m.get(-0.0), "zero");
m.set(NaN, "nan");
assertEq(m.get(NaN), "nan");
assertEq(m.get(0 / 0), "nan");
for (let v of intBoundaries) {
    m.set(v, v);
    assertEq(m.get(v), v);
}
let s = new Set([-0.0, 0, NaN, Infinity, -Infinity, -2147483648, 2147483647]);
assertEq(s.size, 6);
assert(s.has(0) && s.has(-0.0) && s.has(NaN));

// 5. TypedArray / DataView: preserve raw bytes in memory, purify impure NaNs and sNaNs on JSValue read.
let ab = new ArrayBuffer(64);
let dv = new DataView(ab);
let f64 = new Float64Array(ab);
let u32 = new Uint32Array(ab);

const specialBitPatterns = [
    [0x00000000, 0x7ffe0000], // impure qNaN +
    [0xffffffff, 0x7fff0000], // impure qNaN +
    [0x12345678, 0xfffe0000], // impure qNaN -
    [0xdeadbeef, 0xffff0000], // impure qNaN -
    [0x00000001, 0x7ff60000], // sNaN that quiets to 0x7ffe
    [0xffffffff, 0x7ff70000], // sNaN that quiets to 0x7fff
    [0x00000001, 0xfff60000], // sNaN that quiets to 0xfffe
    [0xffffffff, 0xfff70000], // sNaN that quiets to 0xffff
    [0xffffffff, 0x7ffdffff], // pure qNaN boundary +
    [0xffffffff, 0xfffdffff], // pure qNaN boundary -
    [0x00000000, 0x00000000], // +0.0
    [0x00000000, 0x80000000], // -0.0
];

function readF64(arr, idx) { return arr[idx]; }
function readDV64(view, off) { return view.getFloat64(off, true); }
noInline(readF64); noInline(readDV64);

const typedArrayRounds = Math.max(1, Math.floor(testLoopCount / 10));
for (let round = 0; round < typedArrayRounds; round++) {
    for (let k = 0; k < specialBitPatterns.length; k++) {
        let [lo, hi] = specialBitPatterns[k];
        u32[0] = lo;
        u32[1] = hi;
        let v1 = readF64(f64, 0);
        let v2 = readDV64(dv, 0);
        // Raw bytes in buffer must remain untouched.
        assertEq(u32[0], lo);
        assertEq(u32[1], hi);
        if ((hi & 0x7ff00000) === 0x7ff00000 && ((hi & 0x000fffff) !== 0 || lo !== 0)) {
            assertEq(typeof v1, "number");
            assertEq(Number.isNaN(v1), true);
            assertEq(typeof v2, "number");
            assertEq(Number.isNaN(v2), true);
        } else if (hi === 0x80000000 && lo === 0) {
            assertEq(v1, -0.0);
            assertEq(v2, -0.0);
        } else {
            assertEq(v1, 0.0);
            assertEq(v2, 0.0);
        }
    }
}

// 6. GC stress with boxed values, mixed arrays, and high register pressure.
function highRegPressure(a, b, c, d, e, f, g, h) {
    let s0 = a + b, s1 = c + d, s2 = e + f, s3 = g + h;
    let s4 = s0 * 1.5 + s1, s5 = s2 * 2.5 + s3;
    let s6 = (s0 | 0) + (s1 | 0), s7 = (s2 | 0) ^ (s3 | 0);
    return (s4 + s5) + (s6 - s7);
}
noInline(highRegPressure);

let survivors = [];
for (let i = 0; i < testLoopCount; i++) {
    let r = highRegPressure(i, i + 1, 1.5, -0.5, -i, 2.25, 0, -0.0);
    if ((i & 63) === 0)
        survivors.push({ i, r, z: -0.0, n: NaN, arr: [i, r, -0.0, NaN, null, undefined, true, false] });
}
gc();
for (let entry of survivors) {
    assertEq(Object.is(entry.z, -0.0), true);
    assertEq(Number.isNaN(entry.n), true);
    assertEq(entry.arr[4], null);
    assertEq(entry.arr[5], undefined);
    assertEq(entry.arr[6], true);
    assertEq(entry.arr[7], false);
}

// 7. Wasm/JS boundary conversions (i32, f32, f64 including impure NaNs and -0.0).
if (typeof WebAssembly !== "undefined") {
    // Minimal module exporting:
    // (func (export "addI32") (param i32 i32) (result i32) local.get 0 local.get 1 i32.add)
    // (func (export "idF64") (param f64) (result f64) local.get 0)
    // (func (export "impureNaN") (result f64) f64.const -nan:0xf000000000001)
    // (func (export "impurePosNaN") (result f64) f64.const nan:0xe000000000001)
    const bytes = new Uint8Array([
        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
        // Type section (3 types: (i32,i32)->i32, (f64)->f64, ()->f64)
        0x01, 0x10, 0x03,
        0x60, 0x02, 0x7f, 0x7f, 0x01, 0x7f,
        0x60, 0x01, 0x7c, 0x01, 0x7c,
        0x60, 0x00, 0x01, 0x7c,
        // Function section (4 funcs: types 0, 1, 2, 2)
        0x03, 0x05, 0x04, 0x00, 0x01, 0x02, 0x02,
        // Export section
        0x07, 0x2d, 0x04,
        0x06, 0x61, 0x64, 0x64, 0x49, 0x33, 0x32, 0x00, 0x00,
        0x05, 0x69, 0x64, 0x46, 0x36, 0x34, 0x00, 0x01,
        0x09, 0x69, 0x6d, 0x70, 0x75, 0x72, 0x65, 0x4e, 0x61, 0x4e, 0x00, 0x02,
        0x0c, 0x69, 0x6d, 0x70, 0x75, 0x72, 0x65, 0x50, 0x6f, 0x73, 0x4e, 0x61, 0x4e, 0x00, 0x03,
        // Code section
        0x0a, 0x26, 0x04,
        0x07, 0x00, 0x20, 0x00, 0x20, 0x01, 0x6a, 0x0b,
        0x04, 0x00, 0x20, 0x00, 0x0b,
        0x0b, 0x00, 0x44, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0x0b,
        0x0b, 0x00, 0x44, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0xfe, 0x7f, 0x0b,
    ]);
    let inst = new WebAssembly.Instance(new WebAssembly.Module(bytes));
    let { addI32, idF64, impureNaN, impurePosNaN } = inst.exports;
    const wasmRounds = Math.max(1, Math.floor(testLoopCount / 4));
    for (let i = 0; i < wasmRounds; i++) {
        assertEq(addI32(i, -1), i - 1);
        assertEq(idF64(1.5), 1.5);
        assertEq(idF64(-0.0), -0.0);
        assertEq(idF64(0), 0);
        assertEq(Number.isNaN(idF64(NaN)), true);
        let n1 = impureNaN();
        let n2 = impurePosNaN();
        assertEq(typeof n1, "number");
        assertEq(Number.isNaN(n1), true);
        assertEq(typeof n2, "number");
        assertEq(Number.isNaN(n2), true);
    }
}
