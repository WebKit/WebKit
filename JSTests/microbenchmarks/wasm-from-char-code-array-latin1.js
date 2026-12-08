//@ $skipModes << :lockdown
//@ skip if $addressBits <= 32
// Benchmarks strings made by the wasm:js-string fromCharCodeArray builtin from Latin-1 characters.
/*
(module
  (type $a (array (mut i16)))
  (import "wasm:js-string" "fromCharCodeArray" (func $from (param (ref null $a) i32 i32) (result (ref extern))))
  (import "wasm:js-string" "intoCharCodeArray" (func $into (param externref (ref null $a) i32) (result i32)))
  (import "wasm:js-string" "length" (func $length (param externref) (result i32)))
  (func (export "makeArray") (param $s externref) (result (ref $a))
    (local $arr (ref null $a))
    (local.set $arr (array.new_default $a (call $length (local.get $s))))
    (drop (call $into (local.get $s) (local.get $arr) (i32.const 0)))
    (ref.as_non_null (local.get $arr)))
  (func (export "makeString") (param $arr (ref null $a)) (result externref)
    (call $from (local.get $arr) (i32.const 0) (array.len (local.get $arr))))
)
*/
const moduleBytes = new Uint8Array([0,97,115,109,1,0,0,0,1,166,128,128,128,0,6,94,119,1,96,3,99,0,127,127,1,100,111,96,3,111,99,0,127,1,127,96,1,111,1,127,96,1,111,1,100,0,96,1,99,0,1,111,2,223,128,128,128,0,3,14,119,97,115,109,58,106,115,45,115,116,114,105,110,103,17,102,114,111,109,67,104,97,114,67,111,100,101,65,114,114,97,121,0,1,14,119,97,115,109,58,106,115,45,115,116,114,105,110,103,17,105,110,116,111,67,104,97,114,67,111,100,101,65,114,114,97,121,0,2,14,119,97,115,109,58,106,115,45,115,116,114,105,110,103,6,108,101,110,103,116,104,0,3,3,131,128,128,128,0,2,4,5,7,154,128,128,128,0,2,9,109,97,107,101,65,114,114,97,121,0,3,10,109,97,107,101,83,116,114,105,110,103,0,4,10,177,128,128,128,0,2,154,128,128,128,0,1,1,99,0,32,0,16,2,251,7,0,33,1,32,0,32,1,65,0,16,1,26,32,1,212,11,140,128,128,128,0,0,32,0,65,0,32,0,251,15,16,0,11]);

const module = new WebAssembly.Module(moduleBytes, { builtins: ['js-string'] });
const { makeArray, makeString } = new WebAssembly.Instance(module, {}).exports;

const length = 200;
let string = "";
for (let i = 0; i < length; ++i)
    string += String.fromCharCode(0x61 + i % 26);
const array = makeArray(string);

let count = 0;
for (let i = 0; i < 2e5; ++i) {
    if (makeString(array) === string)
        ++count;
}

if (count !== 2e5)
    throw new Error("Bad result: " + count);
