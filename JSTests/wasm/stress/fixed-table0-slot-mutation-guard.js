import { compile } from "../wabt-wrapper.js";
import * as assert from "../assert.js";

const wat = `
(module
  (type $sig (func (param i32) (result i32)))
  (table $t (export "table") 3 funcref)
  (elem (i32.const 1) $f1 $f2)
  (elem $passive funcref (ref.func $f3))

  (func $f1 (export "f1") (param i32) (result i32)
    (i32.add (local.get 0) (i32.const 10)))
  (func $f2 (export "f2") (param i32) (result i32)
    (i32.add (local.get 0) (i32.const 20)))
  (func $f3 (export "f3") (param i32) (result i32)
    (i32.add (local.get 0) (i32.const 30)))

  (func (export "callIt") (param $idx i32) (param $x i32) (result i32)
    (call_indirect (type $sig) (local.get $x) (local.get $idx)))

  (func (export "tailCallIt") (param $idx i32) (param $x i32) (result i32)
    (return_call_indirect (type $sig) (local.get $x) (local.get $idx)))

  (func $tailCallee (param $idx i32) (param $x i32) (result i32)
    (return_call_indirect (type $sig) (local.get $x) (local.get $idx)))

  (func (export "inlinedTailCallIt") (param $idx i32) (param $x i32) (result i32)
    (i32.add (call $tailCallee (local.get $idx) (local.get $x)) (i32.const 1)))

  (func (export "wasmSet") (param $idx i32)
    (table.set $t (local.get $idx) (ref.func $f3)))

  (func (export "wasmCopy") (param $dst i32) (param $src i32)
    (table.copy $t $t (local.get $dst) (local.get $src) (i32.const 1)))

  (func (export "wasmFill") (param $dst i32) (param $len i32)
    (table.fill $t (local.get $dst) (ref.func $f3) (local.get $len)))

  (func (export "wasmInit") (param $dst i32)
    (table.init $t $passive (local.get $dst) (i32.const 0) (i32.const 1)))
)
`;

const watCross = `
(module
  (import "env" "table" (table $t 3 funcref))
  (elem (i32.const 1) $other)
  (func $other (param i32) (result i32)
    (i32.add (local.get 0) (i32.const 100)))
)
`;

async function test() {
    const mod = await compile(wat, { tail_call: true });
    const crossMod = await compile(watCross);

    // 1. JS grow + set past initial length keeps initial slots working, then JS set on initial slot invalidates.
    {
        const inst1 = new WebAssembly.Instance(mod);
        const inst2 = new WebAssembly.Instance(mod);
        const { table, callIt, f2, f3 } = inst1.exports;
        for (let i = 0; i < wasmTestLoopCount; ++i)
            assert.eq(callIt(1, i), i + 10);

        const newSlot = table.grow(1);
        table.set(newSlot, f3);
        assert.eq(callIt(1, 5), 15);
        assert.eq(callIt(newSlot, 5), 35);

        table.set(1, f2);
        assert.eq(callIt(1, 5), 25);
        assert.eq(inst2.exports.callIt(1, 5), 15);

        table.set(1, null);
        assert.throws(() => callIt(1, 5), WebAssembly.RuntimeError, "call_indirect to a signature that does not match");
    }

    // 2. Wasm table.set on an initial slot after OMG compilation.
    {
        const inst = new WebAssembly.Instance(mod);
        for (let i = 0; i < wasmTestLoopCount; ++i)
            assert.eq(inst.exports.callIt(1, i), i + 10);
        inst.exports.wasmSet(1);
        assert.eq(inst.exports.callIt(1, 7), 37);
    }

    // 3. Wasm table.copy on an initial slot after OMG compilation.
    {
        const inst = new WebAssembly.Instance(mod);
        for (let i = 0; i < wasmTestLoopCount; ++i)
            assert.eq(inst.exports.callIt(1, i), i + 10);
        inst.exports.wasmCopy(1, 2);
        assert.eq(inst.exports.callIt(1, 7), 27);
    }

    // 4. Wasm table.fill on an initial slot after OMG compilation.
    {
        const inst = new WebAssembly.Instance(mod);
        for (let i = 0; i < wasmTestLoopCount; ++i)
            assert.eq(inst.exports.callIt(1, i), i + 10);
        inst.exports.wasmFill(1, 1);
        assert.eq(inst.exports.callIt(1, 7), 37);
    }

    // 5. Wasm table.init on an initial slot after OMG compilation.
    {
        const inst = new WebAssembly.Instance(mod);
        for (let i = 0; i < wasmTestLoopCount; ++i)
            assert.eq(inst.exports.callIt(1, i), i + 10);
        inst.exports.wasmInit(1);
        assert.eq(inst.exports.callIt(1, 7), 37);
    }

    // 6. Cross-instance active element segment overwriting an exported table's initial slot.
    {
        const inst = new WebAssembly.Instance(mod);
        for (let i = 0; i < wasmTestLoopCount; ++i)
            assert.eq(inst.exports.callIt(1, i), i + 10);
        new WebAssembly.Instance(crossMod, { env: { table: inst.exports.table } });
        assert.eq(inst.exports.callIt(1, 7), 107);
    }

    // 7. return_call_indirect (both root tail call and inlined tail call) respects table 0 mutations.
    {
        const inst = new WebAssembly.Instance(mod);
        const { table, tailCallIt, inlinedTailCallIt, f2 } = inst.exports;
        for (let i = 0; i < wasmTestLoopCount; ++i) {
            assert.eq(tailCallIt(1, i), i + 10);
            assert.eq(inlinedTailCallIt(1, i), i + 11);
        }

        table.set(1, f2);
        assert.eq(tailCallIt(1, 5), 25);
        assert.eq(inlinedTailCallIt(1, 5), 26);

        table.set(1, null);
        assert.throws(() => tailCallIt(1, 5), WebAssembly.RuntimeError, "call_indirect to a signature that does not match");
        assert.throws(() => inlinedTailCallIt(1, 5), WebAssembly.RuntimeError, "call_indirect to a signature that does not match");
    }
}

await assert.asyncTest(test());
