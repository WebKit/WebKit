//@ requireOptions("--wasmInstructionCacheBarrierGatherMicroseconds=50", "--thresholdForBBQOptimizeAfterWarmUp=10", "--thresholdForOMGOptimizeAfterWarmUp=300")
import { instantiate } from "../wabt-wrapper.js"
import * as assert from "../assert.js"

const functionCount = 16;

let functions = `(func $f0 (param i32) (result i32) (local.get 0))\n`;
for (let i = 1; i < functionCount; ++i)
    functions += `(func $f${i} (export "f${i}") (param i32) (result i32) (i32.add (call $f${i - 1} (local.get 0)) (i32.const ${i})))\n`;

const wat = `(module ${functions})`;

async function test() {
    const instance = await instantiate(wat, {});
    const exports = instance.exports;
    for (let iteration = 0; iteration < wasmTestLoopCount / 10; ++iteration) {
        for (let i = 1; i < functionCount; ++i) {
            const expected = iteration + (i * (i + 1)) / 2;
            assert.eq(exports[`f${i}`](iteration), expected);
        }
    }
}

await assert.asyncTest(test());
