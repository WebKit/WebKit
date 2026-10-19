//@ skip if $secAccel4Removed
import * as assert from "../assert.js";
import { vecSection, str, bigModuleBytes, callNearStackLimit } from "./resources/prologue-stack-overflow.js";

const MAX_FRAMES_ABOVE_DEEPEST = 64;

// (import "m" "f" (func (result i32))) (func (export "callF") (result i32) (call 0))
function callerModuleBytes() {
    return new Uint8Array([
        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
        ...vecSection(1, [[0x60, 0x00, 0x01, 0x7f]]),
        ...vecSection(2, [[...str("m"), ...str("f"), 0x00, 0x00]]),
        ...vecSection(3, [[0x00]]),
        ...vecSection(7, [[...str("callF"), 0x00, 0x01]]),
        ...vecSection(10, [[0x04, 0x00, 0x10, 0x00, 0x0b]]),
    ]);
}

const other = createGlobalObject();
const { wide } = new other.WebAssembly.Instance(new other.WebAssembly.Module(bigModuleBytes())).exports;
// Compile wide while there is stack left to compile it with.
wide();

let k = 0;
let overflows = 0;
const { callF } = new WebAssembly.Instance(new WebAssembly.Module(callerModuleBytes()), {
    m: {
        f() {
            const { error, intact } = callNearStackLimit(wide, k);
            assert.truthy(intact, `k=${k}: values live across the call were clobbered`);
            if (error) {
                assert.truthy(error instanceof other.RangeError, `k=${k}: ${error}`);
                ++overflows;
            }
            return Symbol();
        },
    },
}).exports;

for (k = 0; k <= MAX_FRAMES_ABOVE_DEEPEST; ++k) {
    // After wide's overflow is caught in JS, the wasm caller's instance is back, so converting f's result throws in the caller's realm.
    assert.throws(() => callF(), TypeError, "Cannot convert a symbol to a number");
}
assert.truthy(overflows, "wide never overflowed");
