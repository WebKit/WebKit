import { instantiate } from "../wabt-wrapper.js";
import * as assert from "../assert.js";

let wat = `
(module
    (import "env" "observe" (func $observe (param i32)))
    (global $done (mut i32) (i32.const 0))
    (global $initCount (mut i32) (i32.const 0))
    (global $bias (mut i32) (i32.const 0))
    (func $init
        (global.set $done (i32.const 1))
        (global.set $initCount (i32.add (global.get $initCount) (i32.const 1)))
        (global.set $bias (i32.add (global.get $bias) (i32.const 3)))
        (call $observe (global.get $initCount))
    )
    (func $clamp (param $x i32) (result i32)
        (if (i32.eqz (global.get $done))
            (then (call $init)))
        (if (i32.gt_s (local.get $x) (i32.const 1000))
            (then (return (i32.const 1000))))
        (local.get $x)
    )
    (func (export "sum") (param $n i32) (result i32)
        (local $i i32)
        (local $acc i32)
        (block $exit
            (loop $loop
                (br_if $exit (i32.ge_s (local.get $i) (local.get $n)))
                (local.set $acc (i32.add (local.get $acc)
                    (i32.add (call $clamp (i32.mul (local.get $i) (i32.const 7))) (global.get $bias))))
                (local.set $i (i32.add (local.get $i) (i32.const 1)))
                (br $loop)))
        (local.get $acc)
    )
    (func (export "reset")
        (global.set $done (i32.const 0)))
    (func (export "initCount") (result i32)
        (global.get $initCount))
)
`;

function expectedSum(n, bias) {
    let acc = 0;
    for (let i = 0; i < n; ++i)
        acc = (acc + Math.min(i * 7, 1000) + bias) | 0;
    return acc;
}

async function test() {
    let observed = [];
    const instance = await instantiate(wat, { env: { observe: (count) => observed.push(count) } });
    const { sum, reset, initCount } = instance.exports;

    let bias = 3;
    let expected = expectedSum(200, bias);
    for (let i = 0; i < 1000; ++i)
        assert.eq(sum(200), expected);
    assert.eq(initCount(), 1);

    // Take the guarded call again from code compiled after it had run only once.
    for (let round = 2; round <= 4; ++round) {
        reset();
        bias += 3;
        assert.eq(sum(200), expectedSum(200, bias));
        assert.eq(initCount(), round);
        expected = expectedSum(50, bias);
        for (let i = 0; i < 100; ++i)
            assert.eq(sum(50), expected);
    }
    assert.eq(observed.join(), "1,2,3,4");
}

await assert.asyncTest(test());
