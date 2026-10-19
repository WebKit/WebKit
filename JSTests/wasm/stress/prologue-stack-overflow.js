//@ skip if $secAccel4Removed
import { test } from "./resources/prologue-stack-overflow.js";
import { test as testShapes } from "./resources/prologue-stack-overflow-shapes.js";
test();
testShapes();
