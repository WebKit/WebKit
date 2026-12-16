import { instantiate } from "../wabt-wrapper.js"
import * as assert from "../assert.js"

// One optimized function reaches the stack-capturing import from many call sites, some through inlined callees,
// so stack walks look up many return addresses of the same callee, more than its cache of recent lookups holds.
// Every capture must still report the frames of its own call site.
let wat = `
(module
    (import "env" "capture" (func $capture (param i32)))
    (func $leaf (param $k i32)
        (call $capture (local.get $k)))
    (func $middle (param $k i32)
        (call $leaf (local.get $k)))
    (func $main (export "main") (param $k i32)
        (block $b7 (block $b6 (block $b5 (block $b4 (block $b3 (block $b2 (block $b1 (block $b0
            (br_table $b0 $b1 $b2 $b3 $b4 $b5 $b6 $b7 (local.get $k)))
            (call $capture (local.get $k)) (return))
            (call $leaf (local.get $k)) (return))
            (call $middle (local.get $k)) (return))
            (call $capture (local.get $k)) (return))
            (call $leaf (local.get $k)) (return))
            (call $middle (local.get $k)) (return))
            (call $capture (local.get $k)) (return))
        (call $leaf (local.get $k)))
)
`;

// Function indices: 0 is the import, 1 is $leaf, 2 is $middle, 3 is $main.
const expectedFrames = [
    [3],
    [1, 3],
    [1, 2, 3],
    [3],
    [1, 3],
    [1, 2, 3],
    [3],
    [1, 3],
];

function wasmFrames(stack) {
    let frames = [];
    for (let line of stack.split("\n")) {
        let match = /wasm-function\[(\d+)\]/.exec(line);
        if (match)
            frames.push(Number(match[1]));
    }
    return frames;
}

async function test() {
    let captured = null;
    const instance = await instantiate(wat, { env: { capture(k) { captured = new Error().stack; } } }, {});
    const { main } = instance.exports;
    for (let i = 0; i < wasmTestLoopCount; ++i) {
        let k = (i * 5) % expectedFrames.length;
        captured = null;
        main(k);
        let frames = wasmFrames(captured);
        assert.eq(frames.join(), expectedFrames[k].join(), "frames for call site " + k);
    }
}

await assert.asyncTest(test());
