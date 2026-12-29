// Exercises the recognition of loops that copy linear memory one 1, 2, 4 or 8 byte element per
// iteration until a pointer reaches an end pointer, which OMG compiles as a bulk memory copy instead.
// The bulk form is only faithful to the loop for some inputs, so every case is checked against a
// JavaScript model of the loop itself: the loop always runs once, stops past the end when the
// distance is not a multiple of the element size, replicates elements when the regions overlap the
// wrong way, and traps when it runs off the end of memory.

import { instantiate } from "../wabt-wrapper.js";
import * as assert from "../assert.js";

const PAGE = 65536;
const WINDOW_BEGIN = 512;
const WINDOW_END = 2048;

const golden = new Uint8Array(PAGE);
for (let i = 0; i < PAGE; ++i)
    golden[i] = (i * 31 + 7) & 0xff;

const accesses = {
    1: ["i32.load8_u", "i32.store8"],
    2: ["i32.load16_u", "i32.store16"],
    4: ["i32.load", "i32.store"],
    8: ["i64.load", "i64.store"],
};

// do { mem[d] = mem[s]; s += w; d += w; } while (d <u e), or the same comparing s when the
// destination is advanced first.
function copyFunction(name, width, comparesSource, alignment = "")
{
    const [load, store] = accesses[width];
    const [first, second] = comparesSource ? [0, 1] : [1, 0];
    return `
    (func (export "${name}") (param i32 i32 i32)
        loop
            local.get 0
            local.get 1
            ${load} ${alignment}
            ${store} ${alignment}
            local.get ${first}
            i32.const ${width}
            i32.add
            local.set ${first}
            local.get ${second}
            i32.const ${width}
            i32.add
            local.tee ${second}
            local.get 2
            i32.lt_u
            br_if 0
        end
        local.get 0
        global.set $d
        local.get 1
        global.set $s
        local.get 2
        global.set $e)`;
}

const functions = [
    { name: "copy1", width: 1, comparesSource: false },
    { name: "copy2", width: 2, comparesSource: false },
    { name: "copy4", width: 4, comparesSource: false },
    { name: "copy8", width: 8, comparesSource: false },
    { name: "copy4BySource", width: 4, comparesSource: true },
    { name: "copy4Unaligned", width: 4, comparesSource: false, alignment: "align=1" },
];

let wat = `
(module
    (memory (export "mem") 1)
    (global $d (mut i32) (i32.const 0))
    (global $s (mut i32) (i32.const 0))
    (global $e (mut i32) (i32.const 0))
    ${functions.map(f => copyFunction(f.name, f.width, f.comparesSource, f.alignment)).join("\n")}
    (func (export "countedCopy4") (param i32 i32 i32)
        loop
            local.get 0
            local.get 1
            i32.load
            i32.store
            local.get 0
            i32.const 4
            i32.add
            local.set 0
            local.get 1
            i32.const 4
            i32.add
            local.set 1
            local.get 2
            i32.const 1
            i32.sub
            local.tee 2
            br_if 0
        end
        local.get 0
        global.set $d
        local.get 1
        global.set $s
        local.get 2
        global.set $e)
    (func (export "readD") (result i32) global.get $d)
    (func (export "readS") (result i32) global.get $s)
    (func (export "readE") (result i32) global.get $e)
)
`;

function checkAccess(address, width)
{
    if (address + width > PAGE)
        throw new RangeError("out of bounds");
}

function modelCopy(memory, width, comparesSource, d, s, e)
{
    do {
        checkAccess(s, width);
        checkAccess(d, width);
        memory.copyWithin(d, s, s + width);
        s = (s + width) >>> 0;
        d = (d + width) >>> 0;
    } while ((comparesSource ? s : d) < e);
    return [d | 0, s | 0];
}

async function test()
{
    const instance = await instantiate(wat, {}, {});
    const { mem, countedCopy4, readD, readS, readE } = instance.exports;
    const memory = new Uint8Array(mem.buffer);
    const expected = new Uint8Array(PAGE);
    const goldenWindow = golden.subarray(WINDOW_BEGIN, WINDOW_END);

    function seedWindow()
    {
        memory.set(goldenWindow, WINDOW_BEGIN);
        expected.set(goldenWindow, WINDOW_BEGIN);
    }

    function assertMemoryMatches(begin, end)
    {
        let i = begin;
        while (i < end && memory[i] === expected[i])
            ++i;
        assert.eq(i, end, "memory differs at index " + i);
    }

    function runCase({ name, width, comparesSource }, d, s, e)
    {
        seedWindow();
        instance.exports[name](d, s, e);
        assert.eq(modelCopy(expected, width, comparesSource, d, s, e), [readD(), readS()]);
        assert.eq(readE(), e | 0);
        assertMemoryMatches(WINDOW_BEGIN, WINDOW_END);
    }

    function checkCountedCopy4()
    {
        for (const n of [1, 16, 80]) {
            seedWindow();
            countedCopy4(1000, 1500, n);
            expected.copyWithin(1000, 1500, 1500 + n * 4);
            assert.eq([readD(), readS(), readE()], [1000 + n * 4, 1500 + n * 4, 0]);
            assertMemoryMatches(WINDOW_BEGIN, WINDOW_END);
        }
    }

    // Copies of 256 bytes and more go through the bulk copy; shorter ones stay in the loop.
    function checkEveryCase()
    {
        for (const f of functions) {
            const w = f.width;
            for (const k of [1, 33, 256 / w, Math.ceil(300 / w)]) {
                for (const [d, s] of [[1000, 1600], [1600, 1000], [1000, 1001], [1001, 1000], [1000, 1000 + w * k], [1000 + w * k, 1000], [1000, 1000]]) {
                    const compared = f.comparesSource ? s : d;
                    for (const extra of [0, -1, 1])
                        runCase(f, d, s, compared + w * k + extra);
                }
            }
            // An end at or below the start still runs the loop once.
            for (const e of [1000, 999, 0])
                runCase(f, 1000, 2000, e);
        }
        checkCountedCopy4();
    }

    for (let repeat = 0; repeat < 2; ++repeat) {
        checkEveryCase();
        for (let i = 0; i < wasmTestLoopCount; ++i) {
            for (const { name, width, comparesSource } of functions)
                instance.exports[name](1000, 2000, (comparesSource ? 2000 : 1000) + width * 16);
            countedCopy4(1000, 1500, 16);
        }
    }
    checkEveryCase();

    // Runs off the end of memory, in the destination or in the source, must trap.
    for (const { name, width, comparesSource } of functions) {
        for (const length of [width * 8, 512]) {
            for (const [d, s] of [[PAGE - length / 2, 0], [0, PAGE - length / 2]]) {
                memory.set(golden);
                expected.set(golden);
                const e = (comparesSource ? s : d) + length;
                assert.throws(() => modelCopy(expected, width, comparesSource, d, s, e), RangeError, "out of bounds");
                assert.throws(() => instance.exports[name](d, s, e), WebAssembly.RuntimeError, "Out of bounds memory access");
            }

            // Right up against the end of memory is in bounds.
            memory.set(golden);
            expected.set(golden);
            const d = PAGE - length;
            const e = comparesSource ? length : PAGE;
            instance.exports[name](d, 0, e);
            assert.eq(modelCopy(expected, width, comparesSource, d, 0, e), [readD(), readS()]);
            assert.eq(readE(), e | 0);
            assertMemoryMatches(0, PAGE);
        }
    }
}

await assert.asyncTest(test());
