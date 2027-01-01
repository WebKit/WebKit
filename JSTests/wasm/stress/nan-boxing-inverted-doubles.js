function assertEq(a, b, msg) {
    if (!Object.is(a, b))
        throw new Error((msg || "assertEq failed") + ": got " + String(a) + ", expected " + String(b));
}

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

function uleb(n) {
    let out = [];
    do {
        let byte = n & 0x7f;
        n >>>= 7;
        if (n)
            byte |= 0x80;
        out.push(byte);
    } while (n);
    return out;
}

function wasmSection(id, payload) {
    return [id, ...uleb(payload.length), ...payload];
}

function wasmStr(s) {
    return [...uleb(s.length), ...Array.from(s, c => c.charCodeAt(0))];
}

function wasmBody(body) {
    return [...uleb(body.length + 1), 0, ...body];
}

function f32Const(bits) {
    return [0x43, bits & 0xff, (bits >>> 8) & 0xff, (bits >>> 16) & 0xff, (bits >>> 24) & 0xff];
}

function f64Const(lo, hi) {
    return [
        0x44,
        lo & 0xff, (lo >>> 8) & 0xff, (lo >>> 16) & 0xff, (lo >>> 24) & 0xff,
        hi & 0xff, (hi >>> 8) & 0xff, (hi >>> 16) & 0xff, (hi >>> 24) & 0xff,
    ];
}

const impureManyBody = [
    ...f32Const(0x7fb00000),
    ...f32Const(0xffffffff),
    ...f64Const(0x00000000, 0x7ffe0000),
    ...f64Const(0x00000001, 0xffff0000),
    ...f32Const(0x7fb00000),
    ...f32Const(0xffffffff),
    ...f64Const(0x00000000, 0x7ffe0000),
    ...f64Const(0x00000001, 0xffff0000),
    ...f32Const(0x7fb00000),
    ...f32Const(0xffffffff),
    ...f64Const(0x00000000, 0x7ffe0000),
    ...f64Const(0x00000001, 0xffff0000),
    0x10, 2,
    0x0b,
];

const bytes = new Uint8Array([
    0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
    ...wasmSection(1, [
        8,
        0x60, 2, 0x7f, 0x7f, 1, 0x7f,
        0x60, 1, 0x7c, 1, 0x7c,
        0x60, 0, 1, 0x7c,
        0x60, 1, 0x7d, 1, 0x7d,
        0x60, 0, 1, 0x7d,
        0x60, 3, 0x7f, 0x7d, 0x7c, 1, 0x7c,
        0x60, 3, 0x7f, 0x7d, 0x7c, 1, 0x7d,
        0x60, 12, 0x7d, 0x7d, 0x7c, 0x7c, 0x7d, 0x7d, 0x7c, 0x7c, 0x7d, 0x7d, 0x7c, 0x7c, 1, 0x7c,
    ]),
    ...wasmSection(2, [
        5,
        ...wasmStr("e"), ...wasmStr("cbF64"), 0x00, 5,
        ...wasmStr("e"), ...wasmStr("cbF32"), 0x00, 6,
        ...wasmStr("e"), ...wasmStr("cbManyNaN"), 0x00, 7,
        ...wasmStr("e"), ...wasmStr("cbIntToF64"), 0x00, 2,
        ...wasmStr("e"), ...wasmStr("cbIntToF32"), 0x00, 4,
    ]),
    ...wasmSection(3, [
        11, 0, 1, 2, 2, 3, 4, 5, 6, 2, 2, 4,
    ]),
    ...wasmSection(6, [
        4,
        0x7c, 1, ...f64Const(0x00000001, 0xffff0000), 0x0b,
        0x7c, 1, ...f64Const(0x00000000, 0x7ffe0000), 0x0b,
        0x7d, 1, ...f32Const(0x7fb00000), 0x0b,
        0x7d, 1, ...f32Const(0xffffffff), 0x0b,
    ]),
    ...wasmSection(7, [
        15,
        ...wasmStr("addI32"), 0x00, 5,
        ...wasmStr("idF64"), 0x00, 6,
        ...wasmStr("impureNaN"), 0x00, 7,
        ...wasmStr("impurePosNaN"), 0x00, 8,
        ...wasmStr("idF32"), 0x00, 9,
        ...wasmStr("impureF32NaN"), 0x00, 10,
        ...wasmStr("callJSF64"), 0x00, 11,
        ...wasmStr("callJSF32"), 0x00, 12,
        ...wasmStr("callJSImpureMany"), 0x00, 13,
        ...wasmStr("callJSIntToF64"), 0x00, 14,
        ...wasmStr("callJSIntToF32"), 0x00, 15,
        ...wasmStr("gF64Neg"), 0x03, 0,
        ...wasmStr("gF64Pos"), 0x03, 1,
        ...wasmStr("gF32SNaN"), 0x03, 2,
        ...wasmStr("gF32QNaN"), 0x03, 3,
    ]),
    ...wasmSection(10, [
        11,
        ...wasmBody([0x20, 0, 0x20, 1, 0x6a, 0x0b]),
        ...wasmBody([0x20, 0, 0x0b]),
        ...wasmBody([...f64Const(0x00000001, 0xffff0000), 0x0b]),
        ...wasmBody([...f64Const(0x00000001, 0x7ffe0000), 0x0b]),
        ...wasmBody([0x20, 0, 0x0b]),
        ...wasmBody([...f32Const(0x7fffffff), 0x0b]),
        ...wasmBody([0x20, 0, 0x20, 1, 0x20, 2, 0x10, 0, 0x0b]),
        ...wasmBody([0x20, 0, 0x20, 1, 0x20, 2, 0x10, 1, 0x0b]),
        ...wasmBody(impureManyBody),
        ...wasmBody([0x10, 3, 0x0b]),
        ...wasmBody([0x10, 4, 0x0b]),
    ]),
]);

let cbSeen = [];
let cbManySeen = [];
let nextIntReturn = 0;
let inst = new WebAssembly.Instance(new WebAssembly.Module(bytes), {
    e: {
        cbF64(i, f, d) {
            cbSeen[0] = i;
            cbSeen[1] = f;
            cbSeen[2] = d;
            return d;
        },
        cbF32(i, f, d) {
            cbSeen[0] = i;
            cbSeen[1] = f;
            cbSeen[2] = d;
            return d;
        },
        cbManyNaN(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11) {
            cbManySeen = [a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11];
            return a11;
        },
        cbIntToF64() {
            return nextIntReturn;
        },
        cbIntToF32() {
            return nextIntReturn;
        },
    }
});

let {
    addI32, idF64, impureNaN, impurePosNaN, idF32, impureF32NaN,
    callJSF64, callJSF32, callJSImpureMany, callJSIntToF64, callJSIntToF32,
    gF64Neg, gF64Pos, gF32SNaN, gF32QNaN,
} = inst.exports;

const rounds = Math.max(1, Math.floor(wasmTestLoopCount / 4));
for (let i = 0; i < rounds; i++) {
    assertEq(addI32(i, -1), i - 1);
    assertEq(idF64(1.5), 1.5);
    assertEq(idF64(-0.0), -0.0);
    assertEq(idF64(0), 0);
    assertCanonicalPureNaN(idF64(NaN), "idF64 NaN");
    assertCanonicalPureNaN(impureNaN(), "impureNaN");
    assertCanonicalPureNaN(impurePosNaN(), "impurePosNaN");
    assertEq(idF32(1.5), 1.5);
    assertEq(idF32(-0.0), -0.0);
    assertEq(idF32(0), 0);
    assertCanonicalPureNaN(idF32(NaN), "idF32 NaN");
    assertCanonicalPureNaN(impureF32NaN(), "impureF32NaN");

    assertEq(callJSF64(-7, -0.0, -0.0), -0.0);
    assertEq(cbSeen[0], -7);
    assertEq(cbSeen[1], -0.0);
    assertEq(cbSeen[2], -0.0);

    let rNaN = callJSF64(42, NaN, NaN);
    assertEq(cbSeen[0], 42);
    assertCanonicalPureNaN(cbSeen[1], "wasm->js f32 NaN");
    assertCanonicalPureNaN(cbSeen[2], "wasm->js f64 NaN");
    assertCanonicalPureNaN(rNaN, "wasm->js f64 return NaN");

    assertEq(callJSF32(11, 2.5, 3.5), 3.5);
    assertEq(callJSF32(11, -0.0, -0.0), -0.0);
    assertCanonicalPureNaN(callJSF32(11, NaN, NaN), "wasm->js f32 return NaN");

    let rMany = callJSImpureMany();
    assertCanonicalPureNaN(rMany, "cbManyNaN return");
    for (let j = 0; j < cbManySeen.length; j++)
        assertCanonicalPureNaN(cbManySeen[j], "cbManyNaN arg " + j);

    nextIntReturn = (i & 1) ? -123456 : 42;
    assertEq(callJSIntToF64(), nextIntReturn);
    assertEq(callJSIntToF32(), nextIntReturn);

    assertCanonicalPureNaN(gF64Neg.value, "gF64Neg");
    assertCanonicalPureNaN(gF64Pos.value, "gF64Pos");
    assertCanonicalPureNaN(gF32SNaN.value, "gF32SNaN");
    assertCanonicalPureNaN(gF32QNaN.value, "gF32QNaN");
}
