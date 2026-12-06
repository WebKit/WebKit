//@ runDefaultWasm("-m", "--useWasmIPInt=1", "--useExecutableAllocationFuzz=true", "--fireExecutableAllocationFuzzRandomly=true", "--fireExecutableAllocationFuzzRandomlyProbability=1")

import { instantiate } from "../wabt-wrapper.js";
import * as assert from "../assert.js";

// Every executable allocation that may fail does, so the module gets no entry gates and has to run in the interpreter.
const wat = `
(module
  (type $binary (func (param i32 i32) (result i32)))
  (table 2 funcref)
  (elem (i32.const 0) $add $sub)
  (func $add (type $binary) (i32.add (local.get 0) (local.get 1)))
  (func $sub (type $binary) (i32.sub (local.get 0) (local.get 1)))
  (func (export "run") (param $n i32) (result i32)
    (local $i i32)
    (local $acc i32)
    (block $done
      (loop $loop
        (br_if $done (i32.ge_u (local.get $i) (local.get $n)))
        (local.set $acc (call $add (local.get $acc) (local.get $i)))
        (local.set $acc (call_indirect (type $binary) (local.get $acc) (i32.const 1) (i32.and (local.get $i) (i32.const 1))))
        (local.set $i (i32.add (local.get $i) (i32.const 1)))
        (br $loop)))
    (local.get $acc))
)
`;

function expected(n) {
    let acc = 0;
    for (let i = 0; i < n; ++i) {
        acc = (acc + i) | 0;
        acc = (i & 1) ? (acc - 1) | 0 : (acc + 1) | 0;
    }
    return acc;
}

async function test() {
    const instance = await instantiate(wat);
    const { run } = instance.exports;
    for (let i = 0; i < wasmTestLoopCount; ++i)
        assert.eq(run(i % 64), expected(i % 64));
}

assert.asyncTest(test());
