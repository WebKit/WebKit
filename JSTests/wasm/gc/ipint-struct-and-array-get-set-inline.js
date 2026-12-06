//@ requireOptions("--useWasmIPInt=1", "--useBBQJIT=0", "--useOMGJIT=0")

import * as assert from "../assert.js";
import { instantiate } from "./wast-wrapper.js";

let wat = `
    (module
        (type $Cell (struct (field i32)))
        (type $S (struct
            (field $a (mut i32))
            (field $b (mut i64))
            (field $c (mut f32))
            (field $d (mut f64))
            (field $e (mut i8))
            (field $f (mut i16))
            (field $g (mut (ref null $Cell)))
            (field $h (mut externref))))

        (func (export "make") (result (ref $S))
            (struct.new_default $S))

        (func (export "set") (param $s (ref null $S)) (param $i i32)
            (struct.set $S $a (local.get $s) (local.get $i))
            (struct.set $S $b (local.get $s) (i64.mul (i64.extend_i32_s (local.get $i)) (i64.const 0x100000001)))
            (struct.set $S $c (local.get $s) (f32.convert_i32_s (local.get $i)))
            (struct.set $S $d (local.get $s) (f64.div (f64.convert_i32_s (local.get $i)) (f64.const 4)))
            (struct.set $S $e (local.get $s) (local.get $i))
            (struct.set $S $f (local.get $s) (local.get $i))
            (struct.set $S $g (local.get $s) (struct.new $Cell (local.get $i))))

        (func (export "setExtern") (param $s (ref $S)) (param $x externref)
            (struct.set $S $h (local.get $s) (local.get $x)))

        (func (export "a") (param $s (ref null $S)) (result i32) (struct.get $S $a (local.get $s)))
        (func (export "b") (param $s (ref $S)) (result i64) (struct.get $S $b (local.get $s)))
        (func (export "c") (param $s (ref $S)) (result f32) (struct.get $S $c (local.get $s)))
        (func (export "d") (param $s (ref $S)) (result f64) (struct.get $S $d (local.get $s)))
        (func (export "e") (param $s (ref $S)) (result i32) (struct.get_s $S $e (local.get $s)))
        (func (export "f") (param $s (ref $S)) (result i32) (struct.get_u $S $f (local.get $s)))
        (func (export "g") (param $s (ref $S)) (result i32) (struct.get $Cell 0 (struct.get $S $g (local.get $s))))
        (func (export "h") (param $s (ref $S)) (result externref) (struct.get $S $h (local.get $s)))
    )
`

let instance = await instantiate(wat, {});
let { make, set, setExtern, a, b, c, d, e, f, g, h } = instance.exports;

let s = make();
assert.eq(a(s), 0);
assert.eq(b(s), 0n);
assert.eq(c(s), 0);
assert.eq(d(s), 0);
assert.eq(h(s), null);

for (let i = -50; i < 200; ++i) {
    set(s, i);
    assert.eq(a(s), i);
    assert.eq(b(s), BigInt(i) * 0x100000001n);
    assert.eq(c(s), i);
    assert.eq(d(s), i / 4);
    assert.eq(e(s), (i << 24) >> 24);
    assert.eq(f(s), i & 0xffff);
    assert.eq(g(s), i);
    let object = { i };
    setExtern(s, object);
    assert.eq(h(s), object);
}

assert.throws(() => a(null), WebAssembly.RuntimeError, "access to a null reference");
assert.throws(() => set(null, 1), WebAssembly.RuntimeError, "access to a null reference");

let arrayWat = `
    (module
        (type $I32 (array (mut i32)))
        (type $I64 (array (mut i64)))
        (type $F32 (array (mut f32)))
        (type $F64 (array (mut f64)))
        (type $I8 (array (mut i8)))
        (type $Ext (array (mut externref)))

        (global $i32 (mut (ref null $I32)) (ref.null $I32))
        (global $i64 (mut (ref null $I64)) (ref.null $I64))
        (global $f32 (mut (ref null $F32)) (ref.null $F32))
        (global $f64 (mut (ref null $F64)) (ref.null $F64))
        (global $i8 (mut (ref null $I8)) (ref.null $I8))
        (global $ext (mut (ref null $Ext)) (ref.null $Ext))

        (func (export "make") (param $n i32)
            (global.set $i32 (array.new_default $I32 (local.get $n)))
            (global.set $i64 (array.new_default $I64 (local.get $n)))
            (global.set $f32 (array.new_default $F32 (local.get $n)))
            (global.set $f64 (array.new_default $F64 (local.get $n)))
            (global.set $i8 (array.new_default $I8 (local.get $n)))
            (global.set $ext (array.new_default $Ext (local.get $n))))

        (func (export "set") (param $i i32) (param $v i32)
            (array.set $I32 (global.get $i32) (local.get $i) (local.get $v))
            (array.set $I64 (global.get $i64) (local.get $i) (i64.mul (i64.extend_i32_s (local.get $v)) (i64.const 0x100000001)))
            (array.set $F32 (global.get $f32) (local.get $i) (f32.convert_i32_s (local.get $v)))
            (array.set $F64 (global.get $f64) (local.get $i) (f64.div (f64.convert_i32_s (local.get $v)) (f64.const 4)))
            (array.set $I8 (global.get $i8) (local.get $i) (local.get $v)))
        (func (export "setExt") (param $i i32) (param $x externref)
            (array.set $Ext (global.get $ext) (local.get $i) (local.get $x)))

        (func (export "a") (param $i i32) (result i32) (array.get $I32 (global.get $i32) (local.get $i)))
        (func (export "b") (param $i i32) (result i64) (array.get $I64 (global.get $i64) (local.get $i)))
        (func (export "c") (param $i i32) (result f32) (array.get $F32 (global.get $f32) (local.get $i)))
        (func (export "d") (param $i i32) (result f64) (array.get $F64 (global.get $f64) (local.get $i)))
        (func (export "e") (param $i i32) (result i32) (array.get_s $I8 (global.get $i8) (local.get $i)))
        (func (export "x") (param $i i32) (result externref) (array.get $Ext (global.get $ext) (local.get $i)))
        (func (export "clear") (global.set $i32 (ref.null $I32)))
    )
`

{
    let instance = await instantiate(arrayWat, {});
    let { make, set, setExt, a, b, c, d, e, x, clear } = instance.exports;
    const n = 37;
    make(n);
    for (let round = 0; round < 3; ++round) {
        for (let i = 0; i < n; ++i) {
            let v = (i * 7919 + round * 13) - 100;
            set(i, v);
            let object = { v };
            setExt(i, object);
            assert.eq(a(i), v);
            assert.eq(b(i), BigInt(v) * 0x100000001n);
            assert.eq(c(i), v);
            assert.eq(d(i), v / 4);
            assert.eq(e(i), (v << 24) >> 24);
            assert.eq(x(i), object);
        }
    }
    for (let index of [n, n + 1, 0x7fffffff, -1]) {
        assert.throws(() => a(index), WebAssembly.RuntimeError, "Out of bounds array.get");
        assert.throws(() => b(index), WebAssembly.RuntimeError, "Out of bounds array.get");
        assert.throws(() => set(index, 1), WebAssembly.RuntimeError, "Out of bounds array.set");
    }
    clear();
    assert.throws(() => a(0), WebAssembly.RuntimeError, "access to a null reference");
    assert.throws(() => set(0, 1), WebAssembly.RuntimeError, "access to a null reference");
}

{
    let instance = await instantiate(`
        (module
            (type $Base (sub (struct (field $a (mut i32)) (field $b (mut i64)))))
            (type $Sub (sub $Base (struct (field $a (mut i32)) (field $b (mut i64)) (field $pad (mut i8)) (field $c (mut f64)))))

            (func (export "makeBase") (result (ref $Base)) (struct.new $Base (i32.const 1) (i64.const 2)))
            (func (export "makeSub") (result (ref $Base)) (struct.new $Sub (i32.const 3) (i64.const 4) (i32.const 5) (f64.const 6.5)))
            (func (export "getA") (param $s (ref $Base)) (result i32) (struct.get $Base $a (local.get $s)))
            (func (export "getB") (param $s (ref $Base)) (result i64) (struct.get $Base $b (local.get $s)))
            (func (export "setA") (param $s (ref $Base)) (param $v i32) (struct.set $Base $a (local.get $s) (local.get $v)))
            (func (export "setB") (param $s (ref $Base)) (param $v i64) (struct.set $Base $b (local.get $s) (local.get $v)))
            (func (export "getSubC") (param $s (ref $Base)) (result f64) (struct.get $Sub $c (ref.cast (ref $Sub) (local.get $s))))
            (func (export "setSubC") (param $s (ref $Base)) (param $v f64) (struct.set $Sub $c (ref.cast (ref $Sub) (local.get $s)) (local.get $v)))
        )
    `, {});
    let { makeBase, makeSub, getA, getB, setA, setB, getSubC, setSubC } = instance.exports;

    let base = makeBase();
    let sub = makeSub();
    for (let i = 0; i < 100; ++i) {
        for (let s of [base, sub]) {
            setA(s, i);
            setB(s, BigInt(i) << 40n);
            assert.eq(getA(s), i);
            assert.eq(getB(s), BigInt(i) << 40n);
        }
        setSubC(sub, i + 0.5);
        assert.eq(getSubC(sub), i + 0.5);
        assert.eq(getA(sub), i);
    }
}

{
    let instance = await instantiate(`
        (module
            (type $A (array (mut i64)))
            (global $a (mut (ref null $A)) (ref.null $A))
            (func (export "make") (param $n i32) (global.set $a (array.new $A (i64.const -1) (local.get $n))))
            (func (export "set") (param $i i32) (param $v i64) (array.set $A (global.get $a) (local.get $i) (local.get $v)))
            (func (export "get") (param $i i32) (result i64) (array.get $A (global.get $a) (local.get $i)))
        )
    `, {});
    let { make, set, get } = instance.exports;

    const n = 4096;
    make(n);
    for (let i = 0; i < n; i += 97) {
        assert.eq(get(i), -1n);
        set(i, BigInt(i) * 0x100000001n);
        assert.eq(get(i), BigInt(i) * 0x100000001n);
    }
    assert.eq(get(n - 1), -1n);
    set(n - 1, 42n);
    assert.eq(get(n - 1), 42n);
    assert.throws(() => get(n), WebAssembly.RuntimeError, "Out of bounds array.get");
    assert.throws(() => set(n, 0n), WebAssembly.RuntimeError, "Out of bounds array.set");
}
