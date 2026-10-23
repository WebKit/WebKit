//@ skip if $secAccel4Removed

$vm.enableDebuggerModeWhenIdle();
await new Promise(resolve => setTimeout(resolve, 0));
await import("./top-level-await-debugger-mode-code-regeneration-disable/child.js");
