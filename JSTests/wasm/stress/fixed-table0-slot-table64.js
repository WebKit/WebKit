//@ skip if $addressBits <= 32
import { compile } from "../wabt-wrapper.js";
import * as assert from "../assert.js";

const wat = `
(module
  (type $sig (func (param i32) (result i32)))
  (table $t (export "table") i64 3 funcref)
  (elem (i64.const 1) $f1 $f2)

  (func $f1 (export "f1") (param i32) (result i32)
    (i32.add (local.get 0) (i32.const 10)))
  (func $f2 (export "f2") (param i32) (result i32)
    (i32.add (local.get 0) (i32.const 20)))

  (func (export "callIt") (param $idx i64) (param $x i32) (result i32)
    (call_indirect (type $sig) (local.get $x) (local.get $idx)))

  (func (export "tailCallIt") (param $idx i64) (param $x i32) (result i32)
    (return_call_indirect (type $sig) (local.get $x) (local.get $idx)))
)
`;

async function test() {
    const mod = await compile(wat, { memory64: true, tail_call: true });
    const inst = new WebAssembly.Instance(mod);
    const { table, callIt, tailCallIt, f2 } = inst.exports;

    for (let i = 0; i < wasmTestLoopCount; ++i) {
        assert.eq(callIt(1n, i), i + 10);
        assert.eq(tailCallIt(1n, i), i + 10);
    }

    assert.throws(() => callIt((1n << 32n) + 1n, 5), WebAssembly.RuntimeError, "Out of bounds call_indirect");
    assert.throws(() => tailCallIt((1n << 32n) + 1n, 5), WebAssembly.RuntimeError, "Out of bounds call_indirect");

    table.set(1n, f2);
    assert.eq(callIt(1n, 5), 25);
    assert.eq(tailCallIt(1n, 5), 25);

    table.set(1n, null);
    assert.throws(() => callIt(1n, 5), WebAssembly.RuntimeError, "call_indirect to a signature that does not match");
    assert.throws(() => tailCallIt(1n, 5), WebAssembly.RuntimeError, "call_indirect to a signature that does not match");
}

await assert.asyncTest(test());
