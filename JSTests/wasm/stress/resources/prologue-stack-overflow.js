import * as assert from "../../assert.js";

export const NARGS = 1000; // Wasm::maxFunctionParams.
const MAX_FRAMES_ABOVE_DEEPEST = 256;
const FRAMES_ABOVE_DEEPEST_FOR_BIG_OVERFLOW = 4;
// Without the JIT there is no FTL caller, so the canary can only check that something overflowed.
export const EXPECT_FTL_CALLER = jscOptions().useJIT;

export function uleb(n) {
    const out = [];
    do {
        const b = n & 0x7f;
        n >>>= 7;
        out.push(n ? (b | 0x80) : b);
    } while (n);
    return out;
}

export function vecSection(id, items) {
    const body = [...uleb(items.length), ...items.flat()];
    return [id, ...uleb(body.length), ...body];
}

export function str(s) {
    return [...uleb(s.length), ...[...s].map(c => c.charCodeAt(0))];
}

// (func $sink (param i64 x NARGS)) (func (export "big") (call $sink (i64.const 0) x NARGS)) (func (export "wide") (param i32 x NARGS))
export function bigModuleBytes() {
    const I32 = 0x7f;
    const I64 = 0x7e;
    const sinkType = [0x60, ...uleb(NARGS), ...new Array(NARGS).fill(I64), 0x00];
    const bigType = [0x60, 0x00, 0x00];
    const wideType = [0x60, ...uleb(NARGS), ...new Array(NARGS).fill(I32), 0x00];
    const sinkBody = [0x00, 0x0b];
    const bigBody = [0x00, ...new Array(NARGS).fill([0x42, 0x00]).flat(), 0x10, 0x00, 0x0b];
    const wideBody = [0x00, 0x0b];
    return new Uint8Array([
        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
        ...vecSection(1, [sinkType, bigType, wideType]),
        ...vecSection(3, [[0x00], [0x01], [0x02]]),
        ...vecSection(7, [
            [0x03, 0x62, 0x69, 0x67, 0x00, 0x01], // "big", func 1
            [0x04, 0x77, 0x69, 0x64, 0x65, 0x00, 0x02], // "wide", func 2
        ]),
        ...vecSection(10, [
            [...uleb(sinkBody.length), ...sinkBody],
            [...uleb(bigBody.length), ...bigBody],
            [...uleb(wideBody.length), ...wideBody],
        ]),
    ]);
}

export function callNearStackLimit(f, framesAboveDeepest) {
    let height = -1;
    let result = null;
    function recurse(a, b, c, d) {
        try {
            recurse(a + 1, b + 2, c + 3, d + 4);
        } catch (e) {
            if (!(e instanceof RangeError))
                throw e;
        }
        if (++height !== framesAboveDeepest)
            return;
        const x = a * 7, y = b * 11, z = c * 13, w = d * 17;
        let error = null;
        try {
            f();
        } catch (e) {
            error = e;
        }
        const intact = x === a * 7 && y === b * 11 && z === c * 13 && w === d * 17 && b === 2 * a && c === 3 * a && d === 4 * a;
        result = { error, intact };
    }
    recurse(0, 0, 0, 0);
    return result;
}

// Calls f at every height up to MAX_FRAMES_ABOVE_DEEPEST frames above the deepest point of one JS recursion, then
// checks each call. Outcomes are recorded first, so that nothing the checks do can run out of stack.
function sweep(f, check) {
    const size = MAX_FRAMES_ABOVE_DEEPEST + 1;
    const errors = new Array(size).fill(null);
    const results = new Array(size).fill(undefined);
    const intact = new Uint8Array(size);
    let height = -1;
    function recurse(a, b, c, d) {
        try {
            recurse(a + 1, b + 2, c + 3, d + 4);
        } catch (e) {
            if (!(e instanceof RangeError))
                throw e;
        }
        if (++height >= size)
            return;
        const x = a * 7, y = b * 11, z = c * 13, w = d * 17;
        try {
            results[height] = f();
        } catch (e) {
            errors[height] = e;
        }
        intact[height] = x === a * 7 && y === b * 11 && z === c * 13 && w === d * 17 && b === 2 * a && c === 3 * a && d === 4 * a;
    }
    recurse(0, 0, 0, 0);

    for (let k = 0; k < size; ++k) {
        const error = errors[k];
        assert.truthy(intact[k], `k=${k}: values live across the call were clobbered`);
        if (error)
            assert.truthy(error instanceof RangeError, `k=${k}: ${error}`);
        check(k, error, error ? error.stack.split("\n") : null, results[k]);
    }
}

export let caught = null;
export let inFTL = false;

// Kept out of DFG and FTL, so its catch reloads every callee save from the entry frame buffer and returns them to its FTL caller.
function catchAll(f) {
    try {
        f();
    } catch (e) {
        caught = e;
        return 1;
    }
    return 0;
}
noInline(catchAll);
noDFG(catchAll);
noFTL(catchAll);

// More values live across the call than there are callee saves, so FTL fills every callee save it can allocate.
function liveAcrossCall(f, o) {
    const v0 = o.v0 | 0, v1 = o.v1 | 0, v2 = o.v2 | 0, v3 = o.v3 | 0, v4 = o.v4 | 0, v5 = o.v5 | 0, v6 = o.v6 | 0, v7 = o.v7 | 0;
    const v8 = o.v8 | 0, v9 = o.v9 | 0, v10 = o.v10 | 0, v11 = o.v11 | 0, v12 = o.v12 | 0, v13 = o.v13 | 0, v14 = o.v14 | 0, v15 = o.v15 | 0;
    const threw = catchAll(f);
    inFTL = $vm.ftlTrue();
    const intact = v0 === (o.v0 | 0) && v1 === (o.v1 | 0) && v2 === (o.v2 | 0) && v3 === (o.v3 | 0)
        && v4 === (o.v4 | 0) && v5 === (o.v5 | 0) && v6 === (o.v6 | 0) && v7 === (o.v7 | 0)
        && v8 === (o.v8 | 0) && v9 === (o.v9 | 0) && v10 === (o.v10 | 0) && v11 === (o.v11 | 0)
        && v12 === (o.v12 | 0) && v13 === (o.v13 | 0) && v14 === (o.v14 | 0) && v15 === (o.v15 | 0);
    return intact ? threw : -1;
}
noInline(liveAcrossCall);

const values = {};
for (let i = 0; i < 16; ++i)
    values["v" + i] = i * 1000 + 7;

export const CLOBBERED = -1;
export const RETURNED = 0;
export const THREW = 1;

// Returns CLOBBERED if a value live across the call was clobbered, THREW if f threw into caught, and RETURNED otherwise.
export function callFromFTLCaller(f) {
    return liveAcrossCall(f, values);
}

// Tiers liveAcrossCall up to FTL through probe, which also compiles probe while there is stack left to compile it with.
export function warmUpFTLCaller(probe) {
    const warmUpError = new RangeError("warm-up");
    const returns = () => { };
    const throws = () => { throw warmUpError; };
    // With concurrent JIT, the FTL code may only be installed after testLoopCount calls.
    for (let i = 0; i < testLoopCount || (EXPECT_FTL_CALLER && !inFTL && i < 100 * testLoopCount); ++i)
        probe(i & 1 ? throws : returns);
}

function sweepUnderFTLCaller(...functions) {
    let target = null;
    const probe = () => {
        caught = null;
        inFTL = false;
        const result = callFromFTLCaller(target);
        return { result, caught, inFTL };
    };
    warmUpFTLCaller(f => {
        target = f;
        probe();
    });

    for (const f of functions) {
        target = f;
        let overflows = 0;
        sweep(probe, (k, error, frames, outcome) => {
            // Without an outcome, liveAcrossCall itself overflowed.
            if (!outcome)
                return;
            // A callee save the overflowing prologue failed to restore surfaces in FTL code as a clobbered value or a crash.
            assert.truthy(outcome.result >= 0, `k=${k}: a value live across the call was clobbered`);
            if (outcome.result) {
                assert.truthy(outcome.caught instanceof RangeError, `k=${k}: ${outcome.caught}`);
                if (outcome.inFTL || !EXPECT_FTL_CALLER)
                    ++overflows;
            }
        });
        assert.truthy(overflows, "no overflow was caught under liveAcrossCall in FTL");
    }
}

export function test() {
    const { big, wide } = new WebAssembly.Instance(new WebAssembly.Module(bigModuleBytes())).exports;
    // Compile these while there is stack left to compile them with.
    big();
    wide();

    sweep(big, (k, error, frames) => {
        // $sink's body is empty, so it can only throw from its prologue.
        if (error)
            assert.falsy(/^\d+@wasm-function\[0\]/.test(frames[0]), `k=${k}: ${frames[0]}`);
        if (k === FRAMES_ABOVE_DEEPEST_FOR_BIG_OVERFLOW) {
            assert.truthy(error instanceof RangeError, `k=${k}: big fit; lower FRAMES_ABOVE_DEEPEST_FOR_BIG_OVERFLOW`);
            // A prologue that overflows is zombified, so the stack starts at its caller.
            assert.truthy(frames[0].startsWith("recurse@") && frames[0] !== frames[1], frames[0]);
        }
    });

    sweep(wide, (k, error, frames) => {
        // Neither the JS-to-wasm wrapper nor wide's empty-body prologue may be the top frame.
        if (error)
            assert.truthy(frames[0].startsWith("recurse@") && frames[0] !== frames[1], `k=${k}: ${frames[0]}`);
        if (k === 0)
            assert.truthy(error instanceof RangeError, `k=${k}: wide fit`);
    });

    sweepUnderFTLCaller(big, wide);

    big();
}
