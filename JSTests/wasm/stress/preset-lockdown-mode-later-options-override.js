//@ skip if !$isWasmPlatform
//@ runDefault("--preset=lockdownMode", "--useWasm=true", "--allowSharedArrayBuffer=true", "--alwaysUseSharedArrayBuffer=true")
// Options after --preset override it, and the preset's other options still apply.

if (typeof WebAssembly !== "object")
    throw new Error("WebAssembly should be exposed");
if (typeof SharedArrayBuffer !== "function")
    throw new Error("SharedArrayBuffer should be exposed");
if ($vm.useJIT())
    throw new Error("JIT should be disabled");
