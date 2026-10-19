//@ skip if $secAccel4Removed
//@ skip if !$isWasmPlatform
//@ run("wasm-no-wasm-jit", *FTL_OPTIONS, "--useBBQJIT=0", "--useOMGJIT=0", "--watchdog=1", "--watchdog-exception-ok")
//@ run("wasm-no-jit", *FTL_OPTIONS, "--useJIT=0", "--useWasm=1", "--watchdog=1", "--watchdog-exception-ok") if $addressBits > 32

// (module (func $fib (export "fib") (param i32) (result i32) (if (result i32) (i32.lt_u (local.get 0) (i32.const 2)) (then (local.get 0)) (else (i32.add (call $fib (i32.sub (local.get 0) (i32.const 1))) (call $fib (i32.sub (local.get 0) (i32.const 2))))))))
const { fib } = new WebAssembly.Instance(new WebAssembly.Module(new Uint8Array([
    0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x01, 0x06, 0x01, 0x60, 0x01, 0x7f, 0x01,
    0x7f, 0x03, 0x02, 0x01, 0x00, 0x07, 0x07, 0x01, 0x03, 0x66, 0x69, 0x62, 0x00, 0x00, 0x0a,
    0x1e, 0x01, 0x1c, 0x00, 0x20, 0x00, 0x41, 0x02, 0x49, 0x04, 0x7f, 0x20, 0x00, 0x05, 0x20,
    0x00, 0x41, 0x01, 0x6b, 0x10, 0x00, 0x20, 0x00, 0x41, 0x02, 0x6b, 0x10, 0x00, 0x6a, 0x0b,
    0x0b,
]))).exports;

if (fib(10) !== 55)
    throw new Error(`fib(10) is ${fib(10)}`);
// fib has no loops, so only a prologue's trap check can raise the watchdog's termination, which must end the script long before fib(40) returns.
fib(40);
throw new Error("fib(40) returned without being terminated");
