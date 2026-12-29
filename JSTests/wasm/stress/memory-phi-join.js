//@ runDefaultWasm("-m", "--useConcurrentJIT=0", "--thresholdForOMGOptimizeAfterWarmUp=0", "--thresholdForBBQOptimizeAfterWarmUp=0", "--wasmOMGOptimizationLevel=2")

// `branch` keeps the store and a br_if in one block. `above` puts the
// store in the block before the branch. `long` has enough ifs to put
// its loop past the cap that refuses a memory Phi. Each load has to
// see the word that was stored. The diamond and the short loop stay
// under that cap.

import { instantiate } from "../gc/wast-wrapper.js"
import * as assert from "../assert.js"

const longIfCount = 40;

function longIfs() {
    let text = "";
    for (let i = 0; i < longIfCount; ++i) {
        text += `
            (if (local.get $flag)
                (then (local.set $acc (i32.add (local.get $acc) (i32.const 1))))
                (else (local.set $acc (i32.add (local.get $acc) (i32.const 2)))))`;
    }
    return text;
}

const wat = `
(module
    (memory 1)

    (func (export "diamond") (param $which i32) (result i32)
        (if (local.get $which)
            (then (i32.store (i32.const 0) (i32.const 11)))
            (else (i32.store (i32.const 0) (i32.const 22))))
        (i32.load (i32.const 0)))

    (func (export "small") (param $n i32) (result i32)
        (local $v i32)
        (i32.store (i32.const 0) (i32.const 1))
        (loop $head
            (local.set $v (i32.load (i32.const 0)))
            (if (local.get $n)
                (then
                    (i32.store (i32.const 0) (i32.add (local.get $v) (i32.const 1)))
                    (local.set $n (i32.sub (local.get $n) (i32.const 1)))
                    (br $head))))
        (local.get $v))

    (func (export "branch") (param $n i32) (result i32)
        (local $v i32)
        (i32.store (i32.const 0) (i32.const 1))
        (loop $head
            (local.set $v (i32.load (i32.const 0)))
            (i32.store (i32.const 0) (i32.add (local.get $v) (i32.const 1)))
            (local.set $n (i32.sub (local.get $n) (i32.const 1)))
            (br_if $head (local.get $n)))
        (local.get $v))

    (func (export "above") (param $n i32) (result i32)
        (local $v i32)
        (i32.store (i32.const 0) (i32.const 1))
        (loop $head
            (local.set $v (i32.load (i32.const 0)))
            (if (local.get $n)
                (then
                    (i32.store (i32.const 0) (i32.add (local.get $v) (i32.const 1)))
                    (local.set $n (i32.sub (local.get $n) (i32.const 1)))
                    (block (br $head)))))
        (local.get $v))

    (func (export "long") (param $n i32) (param $flag i32) (result i32)
        (local $v i32)
        (local $acc i32)
        (i32.store (i32.const 0) (i32.const 1))
        (loop $head
            (local.set $v (i32.load (i32.const 0)))
            ${longIfs()}
            (if (local.get $n)
                (then
                    (i32.store (i32.const 0) (i32.add (local.get $v) (i32.const 1)))
                    (local.set $n (i32.sub (local.get $n) (i32.const 1)))
                    (br $head))))
        (i32.or (i32.shl (local.get $acc) (i32.const 16)) (local.get $v)))
)
`;

function pack(steps, flag) {
    let acc = 0;
    for (let i = 0; i < steps; ++i)
        acc += flag ? 1 : 2;
    return (acc << 16) | 5;
}

async function test() {
    const instance = await instantiate(wat);
    const { diamond, small, branch, above, long } = instance.exports;
    const loops = (typeof wasmTestLoopCount === "number") ? wasmTestLoopCount : 20;
    const longFlag = pack(longIfCount * 5, 1);
    const longOther = pack(longIfCount * 5, 0);

    for (let i = 0; i < loops; ++i) {
        assert.eq(diamond(1), 11);
        assert.eq(diamond(0), 22);
        assert.eq(small(4), 5);
        assert.eq(branch(5), 5);
        assert.eq(above(4), 5);
        assert.eq(long(4, 1), longFlag);
        assert.eq(long(4, 0), longOther);
    }
}

await assert.asyncTest(test());
