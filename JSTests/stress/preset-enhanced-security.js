//@ skip if not $jitTests
//@ runDefault("--preset=enhancedSecurity")
// Enhanced Security keeps the Baseline JIT but disables the DFG, FTL, RegExp, and OMG JITs; the shell still exposes SharedArrayBuffer.
// The FTL check only has teeth when run by hand: run-jsc-stress-tests already passes --useFTLJIT=false.

if (!$vm.useJIT())
    throw new Error("JIT should be enabled");
if ($vm.useDFGJIT())
    throw new Error("DFG JIT should be disabled");
if ($vm.useFTLJIT())
    throw new Error("FTL JIT should be disabled");
if ($vm.useRegExpJIT())
    throw new Error("RegExp JIT should be disabled");
if ($vm.useOMGJIT())
    throw new Error("OMG JIT should be disabled");
if (typeof SharedArrayBuffer !== "function")
    throw new Error("SharedArrayBuffer should be exposed");
