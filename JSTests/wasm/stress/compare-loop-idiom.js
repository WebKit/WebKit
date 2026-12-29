// Exercises the recognition of loops that compare two ranges of linear memory one byte per
// iteration, which OMG compiles as a scan of eight bytes at a time instead. The scan is only
// faithful to the loop when both ranges are in bounds, so every case here is checked against a
// JavaScript model of the loop itself: the result is the exact difference of the first
// mismatching byte pair, the loop leaves its pointer, counter and byte locals at specific values,
// and a compare that would read off the end of memory traps.

import { instantiate } from "../wabt-wrapper.js";
import * as assert from "../assert.js";

const PAGE = 65536;

const WINDOW_BEGIN = 512;
const WINDOW_END = 3072;

function compareLoopBody(firstAdvanced, secondAdvanced, skipZeroGuard = false)
{
    const zeroGuard = skipZeroGuard ? "" : `
            local.get 2
            i32.eqz
            br_if 0`;
    return `
        block${zeroGuard}
            loop
                local.get 0
                i32.load8_u
                local.tee 4
                local.get 1
                i32.load8_u
                local.tee 5
                i32.eq
                if
                    local.get ${firstAdvanced}
                    i32.const 1
                    i32.add
                    local.set ${firstAdvanced}
                    local.get ${secondAdvanced}
                    i32.const 1
                    i32.add
                    local.set ${secondAdvanced}
                    local.get 2
                    i32.const 1
                    i32.sub
                    local.tee 2
                    br_if 1
                    br 2
                end
            end
            local.get 4
            local.get 5
            i32.sub
            local.set 3
        end`;
}

function compareFunction(name, prologue, skipZeroGuard = false)
{
    return `
    (func (export "${name}") (param i32 i32 i32) (result i32)
        (local i32 i32 i32)
        ${prologue}
        ${compareLoopBody(1, 0, skipZeroGuard)}
        local.get 0
        global.set $a
        local.get 1
        global.set $b
        local.get 2
        global.set $n
        local.get 4
        global.set $ca
        local.get 5
        global.set $cb
        local.get 3)
    `;
}

let wat = `
(module
    (memory (export "mem") 1)
    (global $a (mut i32) (i32.const 0))
    (global $b (mut i32) (i32.const 0))
    (global $n (mut i32) (i32.const 0))
    (global $ca (mut i32) (i32.const 0))
    (global $cb (mut i32) (i32.const 0))

    ${compareFunction("compare", "")}
    ${compareFunction("compare40", "i32.const 40 local.set 2")}
    ${compareFunction("compareUnchecked", "", true)}

    (func $callee (param i32 i32 i32) (result i32)
        (local i32 i32 i32)
        ${compareLoopBody(0, 1)}
        local.get 3)

    ;; Large enough for OMG's small-function inlining budget to inline $callee.
    (func (export "inlined") (param i32 i32 i32) (result i32)
        local.get 0
        local.get 1
        local.get 2
        call $callee
        i32.const 1000
        i32.mul
        local.get 0
        i32.add
        local.get 0
        i32.sub
        local.get 1
        i32.add
        local.get 1
        i32.sub)

    (func (export "readA") (result i32) global.get $a)
    (func (export "readB") (result i32) global.get $b)
    (func (export "readN") (result i32) global.get $n)
    (func (export "readCA") (result i32) global.get $ca)
    (func (export "readCB") (result i32) global.get $cb)
)
`;

function access(i)
{
    if (i < 0 || i >= PAGE)
        throw new RangeError("out of bounds");
    return i;
}

function modelCompare(memory, a, b, n)
{
    let result = 0;
    let ca = 0;
    let cb = 0;
    if (n) {
        for (;;) {
            ca = memory[access(a)];
            cb = memory[access(b)];
            if (ca !== cb) {
                result = ca - cb;
                break;
            }
            a = (a + 1) | 0;
            b = (b + 1) | 0;
            n = (n - 1) | 0;
            if (!n)
                break;
        }
    }
    return [result, a, b, n, ca, cb];
}

const lengths = [1, 2, 3, 7, 8, 9, 15, 16, 17, 24, 31, 32, 33, 63, 64, 127, 128, 129, 300];
const mismatchAt = [-1, 0, 1, 5, 7, 8, 13, 15, 16, 17, 23, 31, 32, 62, 63, 64, 128];

async function test()
{
    const instance = await instantiate(wat, {}, {});
    const { compare, compare40, compareUnchecked, inlined, readA, readB, readN, readCA, readCB, mem } = instance.exports;
    const memory = new Uint8Array(mem.buffer);
    const expected = new Uint8Array(PAGE);
    const memory32 = new Uint32Array(mem.buffer);
    const expected32 = new Uint32Array(expected.buffer);

    function seedWindow()
    {
        memory.set(expected.subarray(WINDOW_BEGIN, WINDOW_END), WINDOW_BEGIN);
    }

    function seedEverything()
    {
        for (let i = 0; i < PAGE; ++i)
            memory[i] = expected[i] = (i * 31 + 7) & 0xff;
    }

    function assertMemoryMatches(begin, end)
    {
        for (let i = begin >>> 2, limit = end >>> 2; i < limit; ++i)
            assert.eq(memory32[i], expected32[i], "memory differs near index " + (i * 4));
    }

    function readState()
    {
        return [readA(), readB(), readN(), readCA(), readCB()];
    }

    function check(a, b, n)
    {
        const model = modelCompare(expected, a, b, n);
        assert.eq(compare(a, b, n) | 0, model[0]);
        if (n)
            assert.eq(readState(), model.slice(1));
        else
            assert.eq(readState().slice(0, 3), model.slice(1, 4));
        assert.eq(inlined(a, b, n) | 0, model[0] * 1000);
    }

    function checkEveryCase()
    {
        for (const n of lengths) {
            for (const mismatch of mismatchAt) {
                if (mismatch >= n)
                    continue;
                for (const flip of mismatch < 0 ? [0] : [0x5a, 0x01, 0x80, 0xff]) {
                    for (let i = 0; i < n; ++i)
                        expected[2000 + i] = expected[1000 + i] = (i * 13 + 5) & 0xff;
                    if (mismatch >= 0)
                        expected[2000 + mismatch] ^= flip;
                    // Differing sentinel bytes right after both ranges catch over-reads past count.
                    expected[1000 + n] = 0x11;
                    expected[2000 + n] = 0x22;
                    seedWindow();
                    check(1000, 2000, n);
                    check(2000, 1000, n);
                }
            }
            check(1000, 1000, n);
            check(1000, 1001, n);
        }
        check(1000, 2000, 0);
        assertMemoryMatches(WINDOW_BEGIN, WINDOW_END);
    }

    function check40()
    {
        for (const mismatch of [-1, 0, 1, 13, 39]) {
            for (let i = 0; i < 40; ++i)
                expected[2000 + i] = expected[1000 + i] = (i * 13 + 5) & 0xff;
            if (mismatch >= 0)
                expected[2000 + mismatch] ^= 0x5a;
            seedWindow();
            const model = modelCompare(expected, 1000, 2000, 40);
            assert.eq(compare40(1000, 2000, 0) | 0, model[0]);
            assert.eq(readState(), model.slice(1));
        }
    }

    seedEverything();
    for (let repeat = 0; repeat < 2; ++repeat) {
        checkEveryCase();
        check40();
        for (let i = 0; i < wasmTestLoopCount; ++i) {
            compare(1000, 2000, 64);
            compare40(1000, 2000, 0);
            compareUnchecked(1000, 2000, 64);
            inlined(1000, 2000, 64);
        }
    }
    checkEveryCase();
    check40();

    // Entering the matched loop directly with count == 0 must fall back to the do-while loop.
    seedEverything();
    memory[1000] = expected[1000] = 0x10;
    memory[2000] = expected[2000] = 0x35;
    assert.eq(compareUnchecked(1000, 2000, 0) | 0, 0x10 - 0x35);
    assert.eq(readState(), [1000, 2000, 0, 0x10, 0x35]);
    memory.fill(0x42, PAGE - 16);
    assert.throws(() => compareUnchecked(PAGE - 8, PAGE - 16, 0), WebAssembly.RuntimeError, "Out of bounds memory access");

    function assertTraps(a, b, n)
    {
        seedEverything();
        memory.fill(0x42, PAGE - 64);
        expected.fill(0x42, PAGE - 64);
        assert.throws(() => modelCompare(expected, a, b, n), RangeError, "out of bounds");
        assert.throws(() => compare(a, b, n), WebAssembly.RuntimeError, "Out of bounds memory access");
        assert.throws(() => inlined(a, b, n), WebAssembly.RuntimeError, "Out of bounds memory access");
    }
    assertTraps(PAGE - 10, PAGE - 20, 40);
    assertTraps(PAGE - 20, PAGE - 10, 40);
    assertTraps(-1, 1000, 1);

    // An out-of-bounds length that mismatches at an earlier in-bounds byte must not trap.
    seedEverything();
    memory.fill(0x42, PAGE - 64);
    expected.fill(0x42, PAGE - 64);
    memory[PAGE - 6] = expected[PAGE - 6] = 0x99;
    for (const [a, b, n] of [[PAGE - 10, PAGE - 20, 40], [PAGE - 20, PAGE - 10, 40]]) {
        const model = modelCompare(expected, a, b, n);
        assert.eq(compare(a, b, n), model[0]);
        assert.eq(readState(), model.slice(1));
        assert.eq(inlined(a, b, n), model[0] * 1000);
    }

    seedEverything();
    memory.fill(0x42, PAGE - 64);
    expected.fill(0x42, PAGE - 64);
    for (const [a, b, n] of [
        [PAGE - 40, PAGE - 64, 24],
        [PAGE - 24, PAGE - 64, 24],
        [PAGE - 11, PAGE - 64, 11],
        [PAGE - 64, PAGE - 11, 11],
        [PAGE - 8, PAGE - 64, 8],
        [PAGE - 64, PAGE - 8, 8],
        [PAGE - 3, PAGE - 64, 3],
        [PAGE - 64, PAGE - 3, 3],
        [PAGE - 1, PAGE - 40, 1],
        [PAGE - 40, PAGE - 1, 1],
    ]) {
        const model = modelCompare(expected, a, b, n);
        assert.eq(compare(a, b, n), model[0]);
        assert.eq(readState(), model.slice(1));
        assert.eq(inlined(a, b, n), model[0] * 1000);
    }
    memory[PAGE - 1] = expected[PAGE - 1] = 0x43;
    for (const [a, b, n] of [
        [PAGE - 24, PAGE - 64, 24],
        [PAGE - 64, PAGE - 24, 24],
        [PAGE - 11, PAGE - 64, 11],
        [PAGE - 64, PAGE - 11, 11],
        [PAGE - 3, PAGE - 64, 3],
        [PAGE - 64, PAGE - 3, 3],
        [PAGE - 1, PAGE - 40, 1],
        [PAGE - 40, PAGE - 1, 1],
    ]) {
        const model = modelCompare(expected, a, b, n);
        assert.eq(compare(a, b, n), model[0]);
        assert.eq(readState(), model.slice(1));
        assert.eq(inlined(a, b, n), model[0] * 1000);
    }
}

await assert.asyncTest(test());
