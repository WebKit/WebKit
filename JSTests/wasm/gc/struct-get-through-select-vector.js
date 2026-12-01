//@ skip unless $isSIMDPlatform
//@ requireOptions("--useWasmSIMD=1")

import * as assert from "../assert.js";
import { instantiate } from "./wast-wrapper.js";

let m = instantiate(`
  (module
    (type $v (struct (field (mut v128))))

    (func (export "makeV") (param i32) (result (ref $v))
      (struct.new $v (i32x4.splat (local.get 0))))

    (func (export "vectorField") (param $a (ref null $v)) (param $b (ref null $v)) (param $c i32) (result i32)
      (i32x4.extract_lane 0
        (i32x4.add
          (i32x4.add (struct.get $v 0 (local.get $a)) (struct.get $v 0 (local.get $b)))
          (struct.get $v 0 (select (result (ref null $v)) (local.get $a) (local.get $b) (local.get $c))))))
  )
`);

let e = m.exports;
let a = e.makeV(1);
let b = e.makeV(3);
for (let i = 0; i < wasmTestLoopCount; ++i) {
  let c = i & 1;
  assert.eq(e.vectorField(a, b, c), 1 + 3 + (c ? 1 : 3));
}
