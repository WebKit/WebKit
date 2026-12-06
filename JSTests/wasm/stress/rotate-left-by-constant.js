import { instantiate } from "../wabt-wrapper.js"
import * as assert from "../assert.js"

let wat = `
(module
    (func (export "rotl64") (param $x i64) (result i64)
        (i64.xor
            (i64.xor (i64.rotl (local.get $x) (i64.const 13)) (i64.rotl (local.get $x) (i64.const 0)))
            (i64.xor (i64.rotl (local.get $x) (i64.const 64)) (i64.rotl (local.get $x) (i64.const -3)))))

    (func (export "rotl32") (param $x i32) (result i32)
        (i32.xor
            (i32.xor (i32.rotl (local.get $x) (i32.const 30)) (i32.rotl (local.get $x) (i32.const 0)))
            (i32.xor (i32.rotl (local.get $x) (i32.const 33)) (i32.rotl (local.get $x) (i32.const -1)))))
)
`

function rotl64(x, n) {
    n = BigInt(n & 63);
    x = BigInt.asUintN(64, x);
    return BigInt.asIntN(64, (x << n) | (x >> ((64n - n) & 63n)));
}

function rotl32(x, n) {
    n &= 31;
    return ((x << n) | (x >>> ((32 - n) & 31))) | 0;
}

async function test() {
    const instance = await instantiate(wat, {}, {})
    const { rotl64: wasmRotl64, rotl32: wasmRotl32 } = instance.exports

    for (let i = 0; i < wasmTestLoopCount; ++i) {
        let x = 0x0123456789abcdefn ^ BigInt(i);
        assert.eq(wasmRotl64(x), rotl64(x, 13) ^ rotl64(x, 0) ^ rotl64(x, 64) ^ rotl64(x, -3));
        let y = 0x89abcdef ^ i;
        assert.eq(wasmRotl32(y), rotl32(y, 30) ^ rotl32(y, 0) ^ rotl32(y, 33) ^ rotl32(y, -1));
    }
}

await assert.asyncTest(test())
