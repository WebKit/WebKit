import { instantiate } from "../wabt-wrapper.js";
import * as assert from "../assert.js";

let wat = `
(module
    (import "js" "f64" (func $f64 (param f64)))
    (import "js" "f32" (func $f32 (param f32)))
    (import "js" "many" (func $many (param f64 f64 f64 f64 f64 f64 f64 f64 f64 f64 f64 f64)))

    (func (export "passF64") (param $bits i64)
        (call $f64 (f64.reinterpret_i64 (local.get $bits))))

    (func (export "passF32") (param $bits i32)
        (call $f32 (f32.reinterpret_i32 (local.get $bits))))

    (func (export "passMany") (param $bits i64)
        (local $d f64)
        (local.set $d (f64.reinterpret_i64 (local.get $bits)))
        (call $many (local.get $d) (local.get $d) (local.get $d) (local.get $d)
                    (local.get $d) (local.get $d) (local.get $d) (local.get $d)
                    (local.get $d) (local.get $d) (local.get $d) (local.get $d)))

    (func (export "returnF64") (param $bits i64) (result f64)
        (f64.reinterpret_i64 (local.get $bits)))
)
`;

const f64Patterns = [
    0x7ffe000000000000n,
    0x7ffe000000000001n,
    0x7fff000000000000n,
    0x7fffffffffffffffn,
    0xfffe000000000000n,
    0xfffe000000000001n,
    0xffff000000000000n,
    0xffff800000001234n,
    0xffffffffffffffffn,
    0x7ff6000000000001n,
    0x7ff7ffffffffffffn,
    0xfff6000000000001n,
    0xfff7ffffffffffffn,
    0x7ffdffffffffffffn,
    0xfffdffffffffffffn,
    0x7ff8000000000000n,
].map(bits => BigInt.asIntN(64, bits));

const f32Patterns = [
    0x7ff00000,
    0x7fffffff,
    0x7fbfffff,
    0xfff00000,
    0xffffffff,
    0xffbfffff,
    0x7fc00000,
    0x7f800001,
].map(bits => bits | 0);

function checkNaN(value) {
    if (typeof value !== "number")
        throw new Error("Expected a number, got " + typeof value);
    if (!Number.isNaN(value))
        throw new Error("Expected NaN, got " + value);
    if (!Number.isNaN(value + 1))
        throw new Error("Expected NaN arithmetic");
}

async function test() {
    let calls = 0;
    const imports = {
        js: {
            f64(value) {
                checkNaN(value);
                calls++;
            },
            f32(value) {
                checkNaN(value);
                calls++;
            },
            many(...values) {
                assert.eq(values.length, 12);
                for (let value of values)
                    checkNaN(value);
                calls++;
            },
        },
    };

    const instance = await instantiate(wat, imports);
    const { passF64, passF32, passMany, returnF64 } = instance.exports;

    let expectedCalls = 0;
    for (let i = 0; i < wasmTestLoopCount; ++i) {
        for (let bits of f64Patterns) {
            passF64(bits);
            passMany(bits);
            checkNaN(returnF64(bits));
            expectedCalls += 2;
        }
        for (let bits of f32Patterns) {
            passF32(bits);
            expectedCalls++;
        }
    }
    assert.eq(calls, expectedCalls);
}

await assert.asyncTest(test());
