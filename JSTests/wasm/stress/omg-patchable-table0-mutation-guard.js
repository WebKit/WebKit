import { compile } from "../wabt-wrapper.js";
import { compile as compileGC } from "../gc/wast-wrapper.js";
import * as assert from "../assert.js";

const wat = `
(module
    (type $sig (func (param i32) (result i32)))
    (memory (export "mem") 1 1)
    (table $t (export "table") 5 funcref)
    (elem (i32.const 1) $f1 $f2 $f3 $f4)
    (elem $passive funcref (ref.func $f4))

    (func $f1 (export "f1") (param $x i32) (result i32)
        (i32.store (i32.const 8) (i32.add (local.get $x) (i32.const 10)))
        (i32.load (i32.const 8)))
    (func $f2 (export "f2") (param $x i32) (result i32)
        (i32.store (i32.const 8) (i32.add (local.get $x) (i32.const 20)))
        (i32.load (i32.const 8)))
    (func $f3 (export "f3") (param $x i32) (result i32)
        (i32.store (i32.const 8) (i32.add (local.get $x) (i32.const 30)))
        (i32.load (i32.const 8)))
    (func $f4 (export "f4") (param $x i32) (result i32)
        (i32.store (i32.const 8) (i32.add (local.get $x) (i32.const 40)))
        (i32.load (i32.const 8)))

    (func (export "dispatch") (param $slot i32) (param $x i32) (result i32)
        (call_indirect (type $sig) (local.get $x) (local.get $slot)))

    (func (export "dispatchSecond") (param $slot i32) (param $x i32) (result i32)
        (i32.add (call_indirect (type $sig) (local.get $x) (local.get $slot)) (i32.const 1)))

    (func (export "dispatchLate") (param $slot i32) (param $x i32) (result i32)
        (call_indirect (type $sig) (local.get $x) (local.get $slot)))

    (func (export "dispatchLoop") (param $count i32) (param $slot i32) (result i32)
        (local $i i32)
        (local $sum i32)
        (loop $l
            (if (i32.lt_s (local.get $i) (local.get $count))
                (then
                    (local.set $sum (i32.add (local.get $sum) (call_indirect (type $sig) (local.get $i) (local.get $slot))))
                    (local.set $i (i32.add (local.get $i) (i32.const 1)))
                    (br $l))))
        (local.get $sum))

    (func (export "wasmMutate") (param $slot i32)
        (table.set $t (local.get $slot) (ref.func $f4)))

    (func (export "wasmSetSame") (param $slot i32)
        (table.set $t (local.get $slot) (ref.func $f1)))

    (func (export "wasmInitMutate") (param $slot i32)
        (table.init $t $passive (local.get $slot) (i32.const 0) (i32.const 1)))
)
`;

const watInitExportsFailure = `
(module
    (import "env" "len" (global $len i32))
    (type $sig (func (param i32) (result i32)))
    (type $arr (array (mut i32)))
    (table $t (export "table") 3 funcref)
    (elem (i32.const 1) $f1 $f2)
    (global (ref $arr) (array.new_default $arr (global.get $len)))

    (func $f1 (export "f1") (type $sig)
        (i32.add (local.get 0) (i32.const 10)))
    (func $f2 (export "f2") (type $sig)
        (i32.add (local.get 0) (i32.const 20)))

    (func (export "dispatch") (param $slot i32) (param $x i32) (result i32)
        (call_indirect (type $sig) (local.get $x) (local.get $slot)))
)
`;

async function test() {
    const mod = await compile(wat);

    // Two instances share the same CalleeGroup; warm two OMG functions before mutating inst1's table 0.
    const inst1 = new WebAssembly.Instance(mod);
    const inst2 = new WebAssembly.Instance(mod);
    for (let i = 0; i < wasmTestLoopCount; ++i) {
        const s = (i % 3) + 1;
        assert.eq(inst1.exports.dispatch(s, i), i + s * 10);
        assert.eq(inst2.exports.dispatch(s, i), i + s * 10);
        assert.eq(inst1.exports.dispatchSecond(s, i), i + s * 10 + 1);
        assert.eq(inst2.exports.dispatchSecond(s, i), i + s * 10 + 1);
    }

    // Writing back the same function keeps results intact and must not break subsequent mutation.
    inst1.exports.table.set(1, inst1.exports.f1);
    inst1.exports.wasmSetSame(1);
    assert.eq(inst1.exports.dispatch(1, 5), 15);
    assert.eq(inst1.exports.dispatchSecond(1, 5), 16);

    inst1.exports.table.set(1, inst1.exports.f4);
    assert.eq(inst1.exports.dispatch(1, 5), 45);
    assert.eq(inst1.exports.dispatch(2, 5), 25);
    assert.eq(inst1.exports.dispatch(3, 5), 35);
    assert.eq(inst1.exports.dispatchSecond(1, 5), 46);
    assert.eq(inst1.exports.dispatchSecond(2, 5), 26);
    assert.eq(inst1.exports.dispatchSecond(3, 5), 36);
    assert.eq(inst2.exports.dispatch(1, 5), 15);
    assert.eq(inst2.exports.dispatchSecond(1, 5), 16);

    // Late OMG compile after table 0 was already mutated on the CalleeGroup.
    for (let i = 0; i < wasmTestLoopCount; ++i) {
        assert.eq(inst1.exports.dispatchLate(1, i), i + 40);
        assert.eq(inst2.exports.dispatchLate(1, i), i + 10);
    }

    // Fresh module: mutate via Wasm table.set and table.init after OMG compile.
    const mod2 = await compile(wat);
    const inst3 = new WebAssembly.Instance(mod2);
    for (let i = 0; i < wasmTestLoopCount; ++i)
        assert.eq(inst3.exports.dispatch((i % 3) + 1, i), i + ((i % 3) + 1) * 10);
    inst3.exports.wasmMutate(2);
    assert.eq(inst3.exports.dispatch(2, 7), 47);

    const mod3 = await compile(wat);
    const inst4 = new WebAssembly.Instance(mod3);
    for (let i = 0; i < wasmTestLoopCount; ++i)
        assert.eq(inst4.exports.dispatch((i % 3) + 1, i), i + ((i % 3) + 1) * 10);
    inst4.exports.wasmInitMutate(3);
    assert.eq(inst4.exports.dispatch(3, 9), 49);

    // Fresh module: loop OSR entry into OMG followed by table 0 mutation.
    const mod4 = await compile(wat);
    const inst5 = new WebAssembly.Instance(mod4);
    const expected = (n, offset) => (n * (n - 1)) / 2 + n * offset;
    assert.eq(inst5.exports.dispatchLoop(wasmTestLoopCount, 1), expected(wasmTestLoopCount, 10));
    inst5.exports.table.set(1, inst5.exports.f4);
    assert.eq(inst5.exports.dispatchLoop(10, 1), expected(10, 40));

    // initializeExports() failure after table 0 is created marks the shared CalleeGroup mutated.
    const modInitFail = compileGC(watInitExportsFailure);
    const instOk = new WebAssembly.Instance(modInitFail, {
        env: { len: new WebAssembly.Global({ value: "i32" }, 1) },
    });
    for (let i = 0; i < wasmTestLoopCount; ++i)
        assert.eq(instOk.exports.dispatch(1, i), i + 10);
    assert.throws(() => new WebAssembly.Instance(modInitFail, {
        env: { len: new WebAssembly.Global({ value: "i32" }, 0x7fffffff) },
    }), WebAssembly.RuntimeError, "couldn't evaluate constant expression");
    assert.eq(instOk.exports.dispatch(1, 5), 15);
    instOk.exports.table.set(1, instOk.exports.f2);
    assert.eq(instOk.exports.dispatch(1, 5), 25);
}

await assert.asyncTest(test());
