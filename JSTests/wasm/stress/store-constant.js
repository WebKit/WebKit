import * as assert from "../assert.js";
import { instantiate } from "../gc/wast-wrapper.js";

// Stores of constant values, zero and nonzero, at every width and through each addressing form.

const m = instantiate(`
    (module
      (memory (export "memory") 2)
      (func (export "fill") (param i32 i32) (memory.fill (local.get 0) (i32.const 0xa5) (local.get 1)))
      (func (export "i32_store8ZeroFixed") (i32.store8 (i32.const 64) (i32.const 0)))
      (func (export "i32_store8ZeroAt") (param i32) (i32.store8 (local.get 0) (i32.const 0)))
      (func (export "i32_store8ZeroAtOffset") (param i32) (i32.store8 offset=70000 (local.get 0) (i32.const 0)))
      (func (export "i32_store8ConstFixed") (i32.store8 (i32.const 64) (i32.const 0x1234567f)))
      (func (export "i32_store8ConstAt") (param i32) (i32.store8 (local.get 0) (i32.const 0x1234567f)))
      (func (export "i32_store8ConstAtOffset") (param i32) (i32.store8 offset=70000 (local.get 0) (i32.const 0x1234567f)))
      (func (export "i32_store16ZeroFixed") (i32.store16 (i32.const 64) (i32.const 0)))
      (func (export "i32_store16ZeroAt") (param i32) (i32.store16 (local.get 0) (i32.const 0)))
      (func (export "i32_store16ZeroAtOffset") (param i32) (i32.store16 offset=70000 (local.get 0) (i32.const 0)))
      (func (export "i32_store16ConstFixed") (i32.store16 (i32.const 64) (i32.const 0x1234abcd)))
      (func (export "i32_store16ConstAt") (param i32) (i32.store16 (local.get 0) (i32.const 0x1234abcd)))
      (func (export "i32_store16ConstAtOffset") (param i32) (i32.store16 offset=70000 (local.get 0) (i32.const 0x1234abcd)))
      (func (export "i32_storeZeroFixed") (i32.store (i32.const 64) (i32.const 0)))
      (func (export "i32_storeZeroAt") (param i32) (i32.store (local.get 0) (i32.const 0)))
      (func (export "i32_storeZeroAtOffset") (param i32) (i32.store offset=70000 (local.get 0) (i32.const 0)))
      (func (export "i32_storeConstFixed") (i32.store (i32.const 64) (i32.const 0x12345678)))
      (func (export "i32_storeConstAt") (param i32) (i32.store (local.get 0) (i32.const 0x12345678)))
      (func (export "i32_storeConstAtOffset") (param i32) (i32.store offset=70000 (local.get 0) (i32.const 0x12345678)))
      (func (export "i64_store8ZeroFixed") (i64.store8 (i32.const 64) (i64.const 0)))
      (func (export "i64_store8ZeroAt") (param i32) (i64.store8 (local.get 0) (i64.const 0)))
      (func (export "i64_store8ZeroAtOffset") (param i32) (i64.store8 offset=70000 (local.get 0) (i64.const 0)))
      (func (export "i64_store8ConstFixed") (i64.store8 (i32.const 64) (i64.const 0x0123456789abcdef)))
      (func (export "i64_store8ConstAt") (param i32) (i64.store8 (local.get 0) (i64.const 0x0123456789abcdef)))
      (func (export "i64_store8ConstAtOffset") (param i32) (i64.store8 offset=70000 (local.get 0) (i64.const 0x0123456789abcdef)))
      (func (export "i64_store16ZeroFixed") (i64.store16 (i32.const 64) (i64.const 0)))
      (func (export "i64_store16ZeroAt") (param i32) (i64.store16 (local.get 0) (i64.const 0)))
      (func (export "i64_store16ZeroAtOffset") (param i32) (i64.store16 offset=70000 (local.get 0) (i64.const 0)))
      (func (export "i64_store16ConstFixed") (i64.store16 (i32.const 64) (i64.const 0x0123456789abcdef)))
      (func (export "i64_store16ConstAt") (param i32) (i64.store16 (local.get 0) (i64.const 0x0123456789abcdef)))
      (func (export "i64_store16ConstAtOffset") (param i32) (i64.store16 offset=70000 (local.get 0) (i64.const 0x0123456789abcdef)))
      (func (export "i64_store32ZeroFixed") (i64.store32 (i32.const 64) (i64.const 0)))
      (func (export "i64_store32ZeroAt") (param i32) (i64.store32 (local.get 0) (i64.const 0)))
      (func (export "i64_store32ZeroAtOffset") (param i32) (i64.store32 offset=70000 (local.get 0) (i64.const 0)))
      (func (export "i64_store32ConstFixed") (i64.store32 (i32.const 64) (i64.const 0x0123456789abcdef)))
      (func (export "i64_store32ConstAt") (param i32) (i64.store32 (local.get 0) (i64.const 0x0123456789abcdef)))
      (func (export "i64_store32ConstAtOffset") (param i32) (i64.store32 offset=70000 (local.get 0) (i64.const 0x0123456789abcdef)))
      (func (export "i64_storeZeroFixed") (i64.store (i32.const 64) (i64.const 0)))
      (func (export "i64_storeZeroAt") (param i32) (i64.store (local.get 0) (i64.const 0)))
      (func (export "i64_storeZeroAtOffset") (param i32) (i64.store offset=70000 (local.get 0) (i64.const 0)))
      (func (export "i64_storeConstFixed") (i64.store (i32.const 64) (i64.const 0x0123456789abcdef)))
      (func (export "i64_storeConstAt") (param i32) (i64.store (local.get 0) (i64.const 0x0123456789abcdef)))
      (func (export "i64_storeConstAtOffset") (param i32) (i64.store offset=70000 (local.get 0) (i64.const 0x0123456789abcdef)))
      (func (export "f32_storeZeroFixed") (f32.store (i32.const 64) (f32.const 0)))
      (func (export "f32_storeZeroAt") (param i32) (f32.store (local.get 0) (f32.const 0)))
      (func (export "f32_storeZeroAtOffset") (param i32) (f32.store offset=70000 (local.get 0) (f32.const 0)))
      (func (export "f32_storeConstFixed") (f32.store (i32.const 64) (f32.const 1.5)))
      (func (export "f32_storeConstAt") (param i32) (f32.store (local.get 0) (f32.const 1.5)))
      (func (export "f32_storeConstAtOffset") (param i32) (f32.store offset=70000 (local.get 0) (f32.const 1.5)))
      (func (export "f64_storeZeroFixed") (f64.store (i32.const 64) (f64.const 0)))
      (func (export "f64_storeZeroAt") (param i32) (f64.store (local.get 0) (f64.const 0)))
      (func (export "f64_storeZeroAtOffset") (param i32) (f64.store offset=70000 (local.get 0) (f64.const 0)))
      (func (export "f64_storeConstFixed") (f64.store (i32.const 64) (f64.const -2.25)))
      (func (export "f64_storeConstAt") (param i32) (f64.store (local.get 0) (f64.const -2.25)))
      (func (export "f64_storeConstAtOffset") (param i32) (f64.store offset=70000 (local.get 0) (f64.const -2.25)))
    )
`);

const view = new DataView(m.exports.memory.buffer);

function expectedBytes(type, size, value) {
    const buffer = new DataView(new ArrayBuffer(8));
    if (type === "f32")
        buffer.setFloat32(0, Number(value), true);
    else if (type === "f64")
        buffer.setFloat64(0, Number(value), true);
    else
        buffer.setBigUint64(0, BigInt(value), true);
    const bytes = [];
    for (let i = 0; i < size; ++i)
        bytes.push(buffer.getUint8(i));
    return bytes;
}

function check(address, bytes) {
    assert.eq(view.getUint8(address - 1), 0xa5);
    for (let i = 0; i < bytes.length; ++i)
        assert.eq(view.getUint8(address + i), bytes[i]);
    assert.eq(view.getUint8(address + bytes.length), 0xa5);
}

const cases = [
    ["i32_store8Zero", "i32", 1, "0"],
    ["i32_store8Const", "i32", 1, "0x1234567f"],
    ["i32_store16Zero", "i32", 2, "0"],
    ["i32_store16Const", "i32", 2, "0x1234abcd"],
    ["i32_storeZero", "i32", 4, "0"],
    ["i32_storeConst", "i32", 4, "0x12345678"],
    ["i64_store8Zero", "i64", 1, "0"],
    ["i64_store8Const", "i64", 1, "0x0123456789abcdef"],
    ["i64_store16Zero", "i64", 2, "0"],
    ["i64_store16Const", "i64", 2, "0x0123456789abcdef"],
    ["i64_store32Zero", "i64", 4, "0"],
    ["i64_store32Const", "i64", 4, "0x0123456789abcdef"],
    ["i64_storeZero", "i64", 8, "0"],
    ["i64_storeConst", "i64", 8, "0x0123456789abcdef"],
    ["f32_storeZero", "f32", 4, "0"],
    ["f32_storeConst", "f32", 4, "1.5"],
    ["f64_storeZero", "f64", 8, "0"],
    ["f64_storeConst", "f64", 8, "-2.25"],
];

for (let i = 0; i < wasmTestLoopCount; ++i) {
    for (const [name, type, size, value] of cases) {
        const bytes = expectedBytes(type, size, value);
        m.exports.fill(48, 48);
        m.exports[name + "Fixed"]();
        check(64, bytes);
        m.exports.fill(48, 48);
        m.exports[name + "At"](72);
        check(72, bytes);
        m.exports.fill(70048, 48);
        m.exports[name + "AtOffset"](80);
        check(70080, bytes);
    }
}

assert.throws(() => m.exports.i64_storeZeroAt(65536 * 2 - 7), WebAssembly.RuntimeError, "Out of bounds memory access");
assert.throws(() => m.exports.f64_storeConstAt(65536 * 2 - 7), WebAssembly.RuntimeError, "Out of bounds memory access");
