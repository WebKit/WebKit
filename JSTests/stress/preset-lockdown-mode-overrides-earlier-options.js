//@ runDefault("--useWasm=true", "--allowSharedArrayBuffer=true", "--alwaysUseSharedArrayBuffer=true", "--preset=lockdownMode")
// --preset overrides options before it.

if (typeof WebAssembly !== "undefined")
    throw new Error("WebAssembly should not be exposed");
if (typeof SharedArrayBuffer !== "undefined")
    throw new Error("SharedArrayBuffer should not be exposed");
