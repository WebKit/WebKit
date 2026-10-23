//@ skip if $secAccel4Removed
//@ requireOptions("--useConcurrentJIT=0")

import { readXFromImporter } from "./cyclic-module-closure-var-write-before-body-link/importer.js";

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("Expected " + expected + ", got " + actual);
}

export var x;
export function setX(value) { x = value; }
function readX() { return x; }

export let y = 1;
export function setY(value) { y = value; }
function readY() { return y; }

x = 1;
for (let i = 0; i < testLoopCount; i++) {
    readX();
    readXFromImporter();
    readY();
}

setX(2);
setY(2);
shouldBe(readX(), 2);
shouldBe(readXFromImporter(), 2);
shouldBe(readY(), 2);
