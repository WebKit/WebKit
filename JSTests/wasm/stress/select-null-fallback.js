import { instantiate } from "../wabt-wrapper.js"
import * as assert from "../assert.js"

let wat = `
(module
    (func (export "positive") (param $i i32) (param $b i32) (result i32)
        (local $x i32)
        (local.set $x (select
            (i32.add (i32.mul (i32.and (local.get $i) (i32.const 0xff)) (i32.const 3)) (i32.const 0x100669))
            (i32.const 0)
            (i32.lt_u (i32.and (local.get $i) (i32.const 0xff)) (i32.const 64))))
        (select (local.get $x) (local.get $b) (local.get $x)))

    (func (export "negative") (param $i i32) (param $b i32) (result i32)
        (local $x i32)
        (local.set $x (select
            (i32.sub (i32.const -1) (i32.and (local.get $i) (i32.const 0xff)))
            (i32.const 0)
            (i32.and (local.get $i) (i32.const 0x100))))
        (select (local.get $x) (local.get $b) (local.get $x)))

    (func (export "mayBeZeroLow") (param $i i32) (param $b i32) (result i32)
        (local $x i32)
        (local.set $x (select
            (i32.mul (i32.and (local.get $i) (i32.const 0xff)) (i32.const 3))
            (i32.const 0)
            (i32.lt_u (i32.and (local.get $i) (i32.const 0xff)) (i32.const 64))))
        (select (local.get $x) (local.get $b) (local.get $x)))

    (func (export "mayBeZeroHigh") (param $i i32) (param $b i32) (result i32)
        (local $x i32)
        (local.set $x (select
            (i32.sub (i32.and (local.get $i) (i32.const 0xff)) (i32.const 255))
            (i32.const 0)
            (i32.and (local.get $i) (i32.const 0x100))))
        (select (local.get $x) (local.get $b) (local.get $x)))

    (func (export "mirrored") (param $i i32) (param $b i32) (result i32)
        (local $x i32)
        (local.set $x (select
            (i32.const 0)
            (i32.add (i32.mul (i32.and (local.get $i) (i32.const 0xff)) (i32.const 3)) (i32.const 0x100669))
            (i32.lt_u (i32.and (local.get $i) (i32.const 0xff)) (i32.const 64))))
        (select (local.get $x) (local.get $b) (local.get $x)))

    (func (export "mirroredMayBeZero") (param $i i32) (param $b i32) (result i32)
        (local $x i32)
        (local.set $x (select
            (i32.const 0)
            (i32.mul (i32.and (local.get $i) (i32.const 0xff)) (i32.const 3))
            (i32.and (local.get $i) (i32.const 0x100))))
        (select (local.get $x) (local.get $b) (local.get $x)))

    (func (export "eqz") (param $i i32) (param $b i32) (result i32)
        (local $x i32)
        (local.set $x (select
            (i32.sub (i32.const -1) (i32.and (local.get $i) (i32.const 0xff)))
            (i32.const 0)
            (i32.eqz (i32.and (local.get $i) (i32.const 0x100)))))
        (select (local.get $x) (local.get $b) (local.get $x)))

    (func (export "eqzMayBeZero") (param $i i32) (param $b i32) (result i32)
        (local $x i32)
        (local.set $x (select
            (i32.sub (i32.and (local.get $i) (i32.const 0xff)) (i32.const 255))
            (i32.const 0)
            (i32.eqz (i32.and (local.get $i) (i32.const 0x100)))))
        (select (local.get $x) (local.get $b) (local.get $x)))
)
`

function fallback(x, b) {
    return (x ? x : b) | 0;
}

async function test() {
    const instance = await instantiate(wat, {}, {})
    const { positive, negative, mayBeZeroLow, mayBeZeroHigh, mirrored, mirroredMayBeZero, eqz, eqzMayBeZero } = instance.exports
    const indexes = [0, 1, 63, 64, 254, 255, 256, 0x1ff, -1, 0x80000000 | 0];
    const defaults = [0x1017e0, 0, -1, 7];

    for (let i = 0; i < wasmTestLoopCount; ++i) {
        let b = defaults[i % defaults.length];
        for (let index of indexes) {
            let masked = index & 0xff;
            let below64 = masked < 64;
            let bit = index & 0x100;
            assert.eq(positive(index, b), fallback(below64 ? masked * 3 + 0x100669 : 0, b));
            assert.eq(negative(index, b), fallback(bit ? -1 - masked : 0, b));
            assert.eq(mayBeZeroLow(index, b), fallback(below64 ? masked * 3 : 0, b));
            assert.eq(mayBeZeroHigh(index, b), fallback(bit ? masked - 255 : 0, b));
            assert.eq(mirrored(index, b), fallback(below64 ? 0 : masked * 3 + 0x100669, b));
            assert.eq(mirroredMayBeZero(index, b), fallback(bit ? 0 : masked * 3, b));
            assert.eq(eqz(index, b), fallback(!bit ? -1 - masked : 0, b));
            assert.eq(eqzMayBeZero(index, b), fallback(!bit ? masked - 255 : 0, b));
        }
    }
}

await assert.asyncTest(test())
