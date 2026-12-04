import { instantiate } from "../wabt-wrapper.js";
import * as assert from "../assert.js";

let wat = `
(module
    (import "env" "importInit" (func $importInit (param i32) (result i32)))
    (import "env" "mayThrow" (func $mayThrow (param i32)))
    (import "env" "throwInit" (func $throwInit (param i32) (result i32)))
    (type $init (func (result i32)))
    (table 1 funcref)
    (elem (i32.const 0) $tableInit)
    (global $importDone (mut i32) (i32.const 0))
    (global $tableDone (mut i32) (i32.const 0))
    (global $tableCount (mut i32) (i32.const 0))
    (global $brSelector (mut i32) (i32.const 0))
    (global $brCount (mut i32) (i32.const 0))
    (global $cached (mut i32) (i32.const 0))
    (global $cachedValue (mut i32) (i32.const 0))
    (global $setupCount (mut i32) (i32.const 0))
    (global $throwDone (mut i32) (i32.const 0))

    (func $tableInit (result i32)
        (global.set $tableCount (i32.add (global.get $tableCount) (i32.const 1)))
        (global.get $tableCount))

    (func $brInit
        (global.set $brSelector (i32.const 1))
        (global.set $brCount (i32.add (global.get $brCount) (i32.const 1))))

    (func $setup
        (global.set $setupCount (i32.add (global.get $setupCount) (i32.const 1))))

    (func (export "importLoop") (param $n i32) (result i32)
        (local $i i32)
        (local $acc i32)
        (block $exit
            (loop $loop
                (br_if $exit (i32.ge_s (local.get $i) (local.get $n)))
                (if (i32.eqz (global.get $importDone))
                    (then (global.set $importDone (call $importInit (local.get $i)))))
                (local.set $acc (i32.add (local.get $acc) (i32.add (local.get $i) (global.get $importDone))))
                (local.set $i (i32.add (local.get $i) (i32.const 1)))
                (br $loop)))
        (local.get $acc))

    (func (export "tableLoop") (param $n i32) (result i32)
        (local $i i32)
        (local $acc i32)
        (block $exit
            (loop $loop
                (br_if $exit (i32.ge_s (local.get $i) (local.get $n)))
                (if (i32.eqz (global.get $tableDone))
                    (then (global.set $tableDone (call_indirect (type $init) (i32.const 0)))))
                (local.set $acc (i32.add (local.get $acc) (i32.add (local.get $i) (global.get $tableDone))))
                (local.set $i (i32.add (local.get $i) (i32.const 1)))
                (br $loop)))
        (local.get $acc))

    (func (export "brTableLoop") (param $n i32) (result i32)
        (local $i i32)
        (local $acc i32)
        (block $exit
            (loop $loop
                (br_if $exit (i32.ge_s (local.get $i) (local.get $n)))
                (block $join
                    (block $cold
                        (br_table $cold $join $cold (global.get $brSelector)))
                    (call $brInit))
                (local.set $acc (i32.add (local.get $acc) (i32.add (local.get $i) (global.get $brCount))))
                (local.set $i (i32.add (local.get $i) (i32.const 1)))
                (br $loop)))
        (local.get $acc))

    (func (export "setupThenLoop") (param $n i32) (result i32)
        (local $i i32)
        (local $acc i32)
        (block $compute
            (br_if $compute (i32.eqz (global.get $cached)))
            (return (global.get $cachedValue)))
        (call $setup)
        (block $exit
            (loop $loop
                (br_if $exit (i32.ge_s (local.get $i) (local.get $n)))
                (local.set $acc (i32.add (local.get $acc) (i32.mul (local.get $i) (global.get $setupCount))))
                (local.set $i (i32.add (local.get $i) (i32.const 1)))
                (br $loop)))
        (global.set $cached (i32.const 1))
        (global.set $cachedValue (local.get $acc))
        (local.get $acc))

    (func (export "throwLoop") (param $n i32) (result i32)
        (local $i i32)
        (local $acc i32)
        (block $exit
            (loop $loop
                (br_if $exit (i32.ge_s (local.get $i) (local.get $n)))
                (try
                    (do
                        (call $mayThrow (local.get $i))
                        (global.set $throwDone (call $throwInit (local.get $i))))
                    (catch_all))
                (local.set $acc (i32.add (local.get $acc) (i32.add (local.get $i) (global.get $throwDone))))
                (local.set $i (i32.add (local.get $i) (i32.const 1)))
                (br $loop)))
        (local.get $acc))

    (func (export "resetImport") (global.set $importDone (i32.const 0)))
    (func (export "resetTable") (global.set $tableDone (i32.const 0)))
    (func (export "resetBrTable") (param $selector i32) (global.set $brSelector (local.get $selector)))
    (func (export "resetSetup") (global.set $cached (i32.const 0)))
    (func (export "tableCount") (result i32) (global.get $tableCount))
    (func (export "brCount") (result i32) (global.get $brCount))
    (func (export "setupCount") (result i32) (global.get $setupCount))
)
`;

function expected(n, perIteration) {
    let acc = 0;
    for (let i = 0; i < n; ++i)
        acc = (acc + perIteration(i)) | 0;
    return acc;
}

async function test() {
    let importCalls = [];
    let letThrowInitThrough = true;
    let throwInitCalls = 0;
    const instance = await instantiate(wat, {
        env: {
            importInit(i) {
                importCalls.push(i);
                return importCalls.length;
            },
            mayThrow(i) {
                if (!letThrowInitThrough)
                    throw new Error("thrown");
                letThrowInitThrough = false;
            },
            throwInit(i) {
                return ++throwInitCalls;
            },
        },
    }, { exceptions: true });
    const exports = instance.exports;

    for (let i = 0; i < 1000; ++i)
        assert.eq(exports.importLoop(100), expected(100, (j) => j + 1));
    assert.eq(importCalls.join(), "0");
    for (let round = 2; round <= 4; ++round) {
        exports.resetImport();
        assert.eq(exports.importLoop(100), expected(100, (j) => j + round));
        assert.eq(importCalls.length, round);
    }

    for (let i = 0; i < 1000; ++i)
        assert.eq(exports.tableLoop(100), expected(100, (j) => j + 1));
    assert.eq(exports.tableCount(), 1);
    for (let round = 2; round <= 4; ++round) {
        exports.resetTable();
        assert.eq(exports.tableLoop(100), expected(100, (j) => j + round));
        assert.eq(exports.tableCount(), round);
    }

    for (let i = 0; i < 1000; ++i)
        assert.eq(exports.brTableLoop(100), expected(100, (j) => j + 1));
    assert.eq(exports.brCount(), 1);
    for (let round = 2; round <= 5; ++round) {
        exports.resetBrTable(round & 1 ? 0 : 2);
        assert.eq(exports.brTableLoop(100), expected(100, (j) => j + round));
        assert.eq(exports.brCount(), round);
    }

    const setupValue = expected(100, (j) => j);
    for (let i = 0; i < 100000; ++i)
        assert.eq(exports.setupThenLoop(100), setupValue);
    assert.eq(exports.setupCount(), 1);
    for (let round = 2; round <= 4; ++round) {
        exports.resetSetup();
        assert.eq(exports.setupThenLoop(10000), expected(10000, (j) => Math.imul(j, round)));
        assert.eq(exports.setupCount(), round);
    }

    assert.eq(exports.throwLoop(100), expected(100, (j) => j + 1));
    for (let i = 0; i < 1000; ++i)
        assert.eq(exports.throwLoop(100), expected(100, (j) => j + 1));
    assert.eq(throwInitCalls, 1);
    letThrowInitThrough = true;
    assert.eq(exports.throwLoop(100), expected(100, (j) => j + 2));
    assert.eq(throwInitCalls, 2);
}

await assert.asyncTest(test());
