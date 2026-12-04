//@ skip if not $jitTests
//@ runDefault("--preset=enhancedSecurity")
// Enhanced Security keeps the Baseline JIT but disables the DFG and FTL; the shell still exposes SharedArrayBuffer.

if (!$vm.useJIT())
    throw new Error("JIT should be enabled");
if ($vm.useDFGJIT())
    throw new Error("DFG JIT should be disabled");
if ($vm.useFTLJIT())
    throw new Error("FTL JIT should be disabled");
if (typeof SharedArrayBuffer !== "function")
    throw new Error("SharedArrayBuffer should be exposed");
