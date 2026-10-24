//@ skip if $secAccel4Removed
"use strict";
// A JS import with many results whose body ends in a proper tail call to a function with fewer
// arguments. The tail call returns to the wasm-to-JS stub with a different stack pointer, and the
// results returned in registers must still reach wasm intact. The results fill every wasm result
// register, so results spilled through a stale stack pointer would overwrite the stub's saved
// frame pointer and return address.
//
// (module
//   (type $t (func (param i32 i32 i32 i32 i32) (result i32 i32 i32 i32 i32 i32 i32 i32 f64 f64 f64 f64 f64 f64 f64 f64)))
//   (import "js" "m" (func $m (type $t)))
//   (func (export "c") (result i32 i32 i32 i32 i32 i32 i32 i32 f64 f64 f64 f64 f64 f64 f64 f64)
//     (call $m (i32.const 1) (i32.const 2) (i32.const 3) (i32.const 4) (i32.const 5))))
const bytes = new Uint8Array([0,97,115,109,1,0,0,0,1,44,2,96,5,127,127,127,127,127,16,127,127,127,127,127,127,127,127,124,124,124,124,124,124,124,124,96,0,16,127,127,127,127,127,127,127,127,124,124,124,124,124,124,124,124,2,8,1,2,106,115,1,109,0,0,3,2,1,1,7,5,1,1,99,0,1,10,16,1,14,0,65,1,65,2,65,3,65,4,65,5,16,0,11]);
const expected = [10, 11, 12, 13, 14, 15, 16, 17, 1.5, 2.5, 3.5, 4.5, 5.5, 6.5, 7.5, 8.5];
function makeResults() { return expected; }
noInline(makeResults);
const inst = new WebAssembly.Instance(new WebAssembly.Module(bytes), { js: { m(a, b, c, d, e) {
    return makeResults();
} } });
for (let i = 0; i < wasmTestLoopCount; i++) {
    const r = inst.exports.c();
    for (let j = 0; j < expected.length; j++) {
        if (r[j] !== expected[j])
            throw new Error("iteration " + i + ": got " + r.join());
    }
}
