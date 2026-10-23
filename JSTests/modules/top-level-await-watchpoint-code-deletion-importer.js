//@ skip if $secAccel4Removed

import { readX } from "./top-level-await-watchpoint-code-deletion-importer/reader.js";

export let x = 1;

$vm.deleteAllCodeWhenIdle();
await new Promise(resolve => setTimeout(resolve, 0));

for (let i = 0; i < testLoopCount; i++)
    readX();

x = 2;
if (readX() !== 2)
    throw new Error("Expected 2, got " + readX());
