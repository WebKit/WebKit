import { instantiate } from "../wabt-wrapper.js"
import * as assert from "../assert.js"

function functions(prefix) {
    return `
    (type $sig (func (param i32) (result i32)))
    (func $f0 (type $sig) (i32.add (local.get 0) (i32.const ${prefix}00)))
    (func $f1 (type $sig) (i32.add (local.get 0) (i32.const ${prefix}10)))
    (func $f2 (type $sig) (i32.add (local.get 0) (i32.const ${prefix}20)))
    (func $other (param i32 i32) (result i32) (local.get 0))
    (func (export "call") (param $index i32) (param $x i32) (result i32)
        (call_indirect (type $sig) (local.get $x) (local.get $index)))
    (func (export "callWrongSignature") (param $index i32) (result i32)
        (call_indirect (param i32 i32) (result i32) (i32.const 1) (i32.const 2) (local.get $index)))`;
}

let fixedTable = `
(module
    ${functions(1)}
    (table 7 funcref)
    (elem (i32.const 0) $f0 $f1 $f2 $other $f2)
)
`;

let exportedTable = `
(module
    ${functions(2)}
    (table (export "table") 4 funcref)
    (elem (i32.const 0) $f0 $f1 $f2)
    (func (export "f2") (param i32) (result i32) (call $f2 (local.get 0)))
    (elem declare func $f2)
)
`;

function tableSetInCode(prefix, elements) {
    return `
(module
    ${functions(prefix)}
    (table 4 funcref)
    (elem (i32.const 0) ${elements})
    (elem declare func $f2)
    (func (export "setSlot") (param $index i32)
        (table.set (local.get $index) (ref.func $f2)))
)
`;
}

function warm(call, base, slots) {
    for (let i = 0; i < wasmTestLoopCount; ++i) {
        for (let slot of slots)
            assert.eq(call(slot, i), i + base + [0, 10, 20, 0, 20][slot]);
    }
}

async function test() {
    {
        const { call, callWrongSignature } = (await instantiate(fixedTable, {}, { reference_types: true })).exports;
        warm(call, 100, [0, 1]);
        assert.eq(call(2, 5), 125);
        assert.eq(call(4, 5), 125);
        assert.throws(() => call(5, 1), WebAssembly.RuntimeError, "call_indirect to a signature that does not match");
        assert.throws(() => call(7, 1), WebAssembly.RuntimeError, "Out of bounds call_indirect");
        assert.throws(() => call(3, 1), WebAssembly.RuntimeError, "call_indirect to a signature that does not match");
        assert.eq(callWrongSignature(3), 1);
        warm(call, 100, [2, 4]);
    }
    {
        const { call, table, f2 } = (await instantiate(exportedTable, {}, { reference_types: true })).exports;
        warm(call, 200, [0, 1]);
        table.set(1, f2);
        assert.eq(call(1, 1), 221);
        assert.eq(call(0, 1), 201);
    }
    for (const [prefix, elements, slots] of [
        [3, "$f0 $f1 $f2 $f0", [0, 1, 3]],
        [4, "$f0 $f1 $f2", [0, 1]],
    ]) {
        const base = prefix * 100;
        const { call, setSlot } = (await instantiate(tableSetInCode(prefix, elements), {}, { reference_types: true })).exports;
        warm(call, base, slots);
        setSlot(1);
        assert.eq(call(1, 1), base + 21);
        assert.eq(call(0, 1), base + 1);
    }
}

await assert.asyncTest(test())
